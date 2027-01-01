// SPDX-FileCopyrightText: 2027 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "SshProxyHelper.h"

#include <QCoreApplication>
#include <QHostAddress>
#include <QRegularExpression>
#include <QSocketNotifier>
#include <QTcpSocket>
#include <QUrl>

#include <cerrno>
#include <cstdio>
#include <cstring>
#ifndef Q_OS_WIN
#include <fcntl.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace
{
constexpr int HandshakeTimeoutMs = 15000;
constexpr qsizetype MaxHttpResponse = 65536;
constexpr qint64 MaxPendingToProxy = 1024 * 1024;

bool validHost(const QString &host)
{
    static const QRegularExpression pattern(QStringLiteral("\\A(?:[a-zA-Z0-9_][a-zA-Z0-9_.-]{0,253}|[a-fA-F0-9:]{2,45})\\z"));
    return !host.isEmpty() && pattern.match(host).hasMatch() && !host.contains(QStringLiteral(":::"));
}

QString authorityHost(const QString &host)
{
    return host.contains(QLatin1Char(':')) ? QLatin1Char('[') + host + QLatin1Char(']') : host;
}

bool writeSocket(QTcpSocket &socket, const QByteArray &bytes)
{
    if (socket.write(bytes) != bytes.size()) return false;
    return socket.waitForBytesWritten(HandshakeTimeoutMs);
}

bool readSocket(QTcpSocket &socket, qsizetype size, QByteArray &result)
{
    result.clear();
    while (result.size() < size) {
        if (socket.bytesAvailable() == 0 && !socket.waitForReadyRead(HandshakeTimeoutMs)) return false;
        result += socket.read(size - result.size());
    }
    return true;
}

bool openHttpTunnel(QTcpSocket &socket, const QString &host, quint16 port, QByteArray &initialData, QString &error)
{
    const auto authority = authorityHost(host) + QLatin1Char(':') + QString::number(port);
    const auto request = QByteArrayLiteral("CONNECT ") + authority.toLatin1()
        + QByteArrayLiteral(" HTTP/1.1\r\nHost: ") + authority.toLatin1()
        + QByteArrayLiteral("\r\nProxy-Connection: Keep-Alive\r\n\r\n");
    if (!writeSocket(socket, request)) {
        error = QStringLiteral("Could not write the HTTP CONNECT request.");
        return false;
    }
    QByteArray response;
    qsizetype end = -1;
    while ((end = response.indexOf(QByteArrayLiteral("\r\n\r\n"))) < 0) {
        if (response.size() >= MaxHttpResponse || (socket.bytesAvailable() == 0 && !socket.waitForReadyRead(HandshakeTimeoutMs))) {
            error = QStringLiteral("The HTTP proxy did not return a complete CONNECT response.");
            return false;
        }
        const auto remaining = MaxHttpResponse + 4 - response.size();
        response += socket.read(qMin<qint64>(qMin<qint64>(socket.bytesAvailable(), 4096), remaining));
    }
    const auto firstLine = response.left(response.indexOf(QByteArrayLiteral("\r\n")));
    static const QRegularExpression status(QStringLiteral("\\AHTTP/1\\.[01] 200(?:[ \\t].*)?\\z"));
    if (!status.match(QString::fromLatin1(firstLine)).hasMatch()) {
        error = QStringLiteral("The HTTP proxy refused the CONNECT request.");
        return false;
    }
    initialData = response.mid(end + 4);
    return true;
}

bool openSocks5Tunnel(QTcpSocket &socket, const QString &host, quint16 port, QByteArray &initialData, QString &error)
{
    if (!writeSocket(socket, QByteArray::fromHex("050100"))) {
        error = QStringLiteral("Could not send the SOCKS5 greeting.");
        return false;
    }
    QByteArray reply;
    if (!readSocket(socket, 2, reply) || reply.at(0) != 5 || reply.at(1) != 0) {
        error = QStringLiteral("The SOCKS5 proxy requires unsupported authentication or rejected the greeting.");
        return false;
    }

    QByteArray request = QByteArray::fromHex("050100");
    QHostAddress address;
    if (address.setAddress(host)) {
        if (address.protocol() == QAbstractSocket::IPv4Protocol) {
            request.append(char(1));
            const auto value = address.toIPv4Address();
            request.append(char((value >> 24) & 0xff));
            request.append(char((value >> 16) & 0xff));
            request.append(char((value >> 8) & 0xff));
            request.append(char(value & 0xff));
        } else {
            request.append(char(4));
            const auto bytes = address.toIPv6Address();
            request.append(reinterpret_cast<const char *>(bytes.c), 16);
        }
    } else {
        const auto domain = QUrl::toAce(host);
        if (domain.isEmpty() || domain.size() > 255) {
            error = QStringLiteral("The destination cannot be encoded for the SOCKS5 proxy.");
            return false;
        }
        request.append(char(3));
        request.append(char(domain.size()));
        request.append(domain);
    }
    request.append(char((port >> 8) & 0xff));
    request.append(char(port & 0xff));
    if (!writeSocket(socket, request) || !readSocket(socket, 4, reply)) {
        error = QStringLiteral("The SOCKS5 proxy did not return a connection response.");
        return false;
    }
    if (reply.at(0) != 5 || reply.at(1) != 0) {
        error = QStringLiteral("The SOCKS5 proxy refused the destination connection.");
        return false;
    }
    qsizetype addressSize = 0;
    if (reply.at(3) == 1) addressSize = 4;
    else if (reply.at(3) == 4) addressSize = 16;
    else if (reply.at(3) == 3) {
        if (!readSocket(socket, 1, reply)) {
            error = QStringLiteral("The SOCKS5 proxy returned a truncated address.");
            return false;
        }
        addressSize = quint8(reply.at(0));
    } else {
        error = QStringLiteral("The SOCKS5 proxy returned an invalid address type.");
        return false;
    }
    if (!readSocket(socket, addressSize + 2, initialData)) {
        error = QStringLiteral("The SOCKS5 proxy returned a truncated connection response.");
        return false;
    }
    initialData.clear();
    return true;
}

#ifndef Q_OS_WIN
bool writeStdout(const QByteArray &bytes)
{
    qsizetype offset = 0;
    while (offset < bytes.size()) {
        const auto written = ::write(STDOUT_FILENO, bytes.constData() + offset, size_t(bytes.size() - offset));
        if (written > 0) offset += written;
        else if (written < 0 && errno == EINTR) continue;
        else return false;
    }
    return true;
}
#endif
}

namespace Kwi::SshProxyHelper
{
int run(const QStringList &arguments)
{
#ifdef Q_OS_WIN
    Q_UNUSED(arguments)
    std::fputs("kwiNG proxy routing is not available on this platform.\n", stderr);
    return 2;
#else
    if (arguments.size() != 12 || arguments.at(1) != QLatin1String("--kwing-internal-ssh-proxy")) {
        std::fputs("Invalid internal proxy command.\n", stderr);
        return 2;
    }
    QString type, proxyHost, targetHost;
    int proxyPort = 0, targetPort = 0;
    for (qsizetype i = 2; i + 1 < arguments.size(); i += 2) {
        const auto key = arguments.at(i);
        const auto value = arguments.at(i + 1);
        if (key == QLatin1String("--type")) type = value;
        else if (key == QLatin1String("--proxy-host")) proxyHost = value;
        else if (key == QLatin1String("--proxy-port")) proxyPort = value.toInt();
        else if (key == QLatin1String("--target-host")) targetHost = value;
        else if (key == QLatin1String("--target-port")) targetPort = value.toInt();
        else {
            std::fputs("Invalid internal proxy command.\n", stderr);
            return 2;
        }
    }
    if ((type != QLatin1String("http") && type != QLatin1String("socks5")) || !validHost(proxyHost)
        || proxyPort < 1 || proxyPort > 65535 || !validHost(targetHost) || targetPort < 1 || targetPort > 65535) {
        std::fputs("Invalid internal proxy endpoint.\n", stderr);
        return 2;
    }

    QTcpSocket socket;
    socket.connectToHost(proxyHost, quint16(proxyPort));
    if (!socket.waitForConnected(HandshakeTimeoutMs)) {
        std::fputs("Could not connect to the configured SSH proxy.\n", stderr);
        return 1;
    }
    QByteArray initialData;
    QString error;
    const bool connected = type == QLatin1String("http")
        ? openHttpTunnel(socket, targetHost, quint16(targetPort), initialData, error)
        : openSocks5Tunnel(socket, targetHost, quint16(targetPort), initialData, error);
    if (!connected) {
        std::fprintf(stderr, "%s\n", error.toUtf8().constData());
        return 1;
    }
    if (!initialData.isEmpty() && !writeStdout(initialData)) return 1;

    const int oldFlags = fcntl(STDIN_FILENO, F_GETFL, 0);
    if (oldFlags < 0 || fcntl(STDIN_FILENO, F_SETFL, oldFlags | O_NONBLOCK) < 0) {
        std::fputs("Could not prepare the SSH proxy input stream.\n", stderr);
        return 1;
    }
    auto *app = QCoreApplication::instance();
    if (!app) return 2;
    QSocketNotifier input(STDIN_FILENO, QSocketNotifier::Read, app);
    bool inputEnded = false;
    bool failed = false;
    QObject::connect(&input, &QSocketNotifier::activated, app, [&] {
        if (inputEnded) return;
        char buffer[16384];
        for (;;) {
            const auto count = ::read(STDIN_FILENO, buffer, sizeof(buffer));
            if (count > 0) {
                if (socket.write(buffer, count) != count) {
                    failed = true;
                    app->quit();
                    return;
                }
                if (socket.bytesToWrite() >= MaxPendingToProxy) {
                    input.setEnabled(false);
                    return;
                }
            } else if (count == 0) {
                inputEnded = true;
                input.setEnabled(false);
                ::shutdown(int(socket.socketDescriptor()), SHUT_WR);
                return;
            } else if (errno == EINTR) continue;
            else if (errno == EAGAIN || errno == EWOULDBLOCK) return;
            else {
                failed = true;
                app->quit();
                return;
            }
        }
    });
    QObject::connect(&socket, &QTcpSocket::bytesWritten, app, [&](qint64) {
        if (!inputEnded && !input.isEnabled() && socket.bytesToWrite() < MaxPendingToProxy / 2) input.setEnabled(true);
    });
    QObject::connect(&socket, &QTcpSocket::readyRead, app, [&] {
        if (!writeStdout(socket.readAll())) {
            failed = true;
            app->quit();
        }
    });
    QObject::connect(&socket, &QTcpSocket::disconnected, app, &QCoreApplication::quit);
    QObject::connect(&socket, &QTcpSocket::errorOccurred, app, [&](QAbstractSocket::SocketError errorCode) {
        if (errorCode != QAbstractSocket::RemoteHostClosedError) {
            failed = true;
            app->quit();
        }
    });
    if (socket.bytesAvailable() > 0 && !writeStdout(socket.readAll())) {
        fcntl(STDIN_FILENO, F_SETFL, oldFlags);
        return 1;
    }
    if (socket.state() != QAbstractSocket::ConnectedState) {
        fcntl(STDIN_FILENO, F_SETFL, oldFlags);
        return failed ? 1 : 0;
    }
    const int result = app->exec();
    fcntl(STDIN_FILENO, F_SETFL, oldFlags);
    return failed ? 1 : result;
#endif
}
}
