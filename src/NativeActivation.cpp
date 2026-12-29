// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "NativeActivation.h"
#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalSocket>
#include <QStandardPaths>
#include <QThread>
#include <QTimer>
#include <QVariant>
#ifdef Q_OS_MACOS
#include <sys/socket.h>
#include <unistd.h>
#endif
namespace Kwi {
namespace {
constexpr qsizetype Limit=64*1024;
constexpr qsizetype AutomationLimit = 1024 * 1024;
bool localUser(QLocalSocket *socket){
#ifdef Q_OS_MACOS
    // macOS does not enforce Unix socket file mode in all circumstances.
    // Authenticate the actual kernel-reported peer UID.
    uid_t uid{};gid_t gid{};
    return getpeereid(static_cast<int>(socket->socketDescriptor()),&uid,&gid)==0&&uid==geteuid();
#else
    // Windows restricts the named pipe to this user via UserAccessOption.
    Q_UNUSED(socket);return true;
#endif
}
}
NativeActivation::NativeActivation(QObject *parent):QObject(parent){
    m_server.setSocketOptions(QLocalServer::UserAccessOption);
    m_server.setMaxPendingConnections(8);
    connect(&m_server,&QLocalServer::newConnection,this,&NativeActivation::accept);
}
NativeActivation::Role NativeActivation::prepare(){
    const auto dir=QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    if(dir.isEmpty()||!QDir().mkpath(dir))return Role::Unavailable;
    const auto canonical=QFileInfo(dir).canonicalFilePath();
    if(canonical.isEmpty())return Role::Unavailable;
    m_name=QStringLiteral("kwing-native-")+QString::fromLatin1(QCryptographicHash::hash(canonical.toUtf8(),QCryptographicHash::Sha256).toHex().left(32));
    m_lock=std::make_unique<QLockFile>(QDir(canonical).filePath(QStringLiteral("native-activation.lock")));
    m_lock->setStaleLockTime(0);
    if(!m_lock->tryLock(0))return m_lock->error()==QLockFile::LockFailedError?Role::Secondary:Role::Unavailable;
    // Remove a stale endpoint only once this process holds the user-specific lock.
    QLocalServer::removeServer(m_name);
    if(!m_server.listen(m_name)){m_lock->unlock();return Role::Unavailable;}
    return Role::Primary;
}
int NativeActivation::forward(const QStringList &arguments,const QString &directory){
    if(m_name.isEmpty()||arguments.size()>128)return 2;
    QJsonArray args;for(const auto &arg:arguments)args.append(arg);
    auto frame=QJsonDocument(QJsonObject{{QStringLiteral("version"),1},{QStringLiteral("arguments"),args},{QStringLiteral("directory"),directory}}).toJson(QJsonDocument::Compact)+'\n';
    if(frame.size()>Limit)return 2;
    QLocalSocket socket;
    for(int i=0;i<20;++i){
        socket.abort();socket.connectToServer(m_name);
        if(socket.waitForConnected(250))break;
        QThread::msleep(100);
    }
    if(socket.state()!=QLocalSocket::ConnectedState||!localUser(&socket)||socket.write(frame)!=frame.size())return 1;
    if(socket.bytesToWrite()&&!socket.waitForBytesWritten(3000))return 1;
    if(!socket.canReadLine()&&!socket.waitForReadyRead(10000))return 1;
    const auto response=socket.readLine(16).trimmed();
    if(response=="0")return 0;
    if(response=="2")return 2;
    return 1;
}
std::optional<QJsonObject> NativeActivation::forwardAutomation(const QString &operation,
                                                               const QString &sessionId,
                                                               const QString &authorizationToken)
{
    const bool list = operation == QLatin1String("listSessions") && sessionId.isEmpty();
    const bool focus = operation == QLatin1String("focusSession");
    const bool preview = operation == QLatin1String("previewFocusSession");
    const bool capabilities = operation == QLatin1String("getCapabilities") && sessionId.isEmpty();
    if (m_name.isEmpty() || (!list && !focus && !preview && !capabilities) || sessionId.size() > 128 || sessionId.contains(QChar::Null)
        || authorizationToken.size() > 128 || authorizationToken.contains(QChar::Null) || (!focus && !authorizationToken.isEmpty()))
        return std::nullopt;
    QJsonObject request{{QStringLiteral("version"), 2},
                        {QStringLiteral("type"), QStringLiteral("automation")},
                        {QStringLiteral("operation"), operation},
                        {QStringLiteral("sessionId"), sessionId},
                        {QStringLiteral("authorizationToken"), authorizationToken}};
    const auto frame = QJsonDocument(request).toJson(QJsonDocument::Compact) + '\n';
    QLocalSocket socket;
    for (int i = 0; i < 20; ++i) {
        socket.abort();
        socket.connectToServer(m_name);
        if (socket.waitForConnected(250))
            break;
        QThread::msleep(100);
    }
    if (socket.state() != QLocalSocket::ConnectedState || !localUser(&socket) || socket.write(frame) != frame.size())
        return std::nullopt;
    if (socket.bytesToWrite() && !socket.waitForBytesWritten(3000))
        return std::nullopt;
    while (!socket.canReadLine()) {
        if (socket.bytesAvailable() > AutomationLimit || !socket.waitForReadyRead(10000))
            return std::nullopt;
    }
    const auto line = socket.readLine(AutomationLimit + 1);
    if (line.size() > AutomationLimit || !line.endsWith('\n'))
        return std::nullopt;
    const auto response = QJsonDocument::fromJson(line).object();
    if (response.value(QStringLiteral("version")).toInt() != 2)
        return std::nullopt;
    if (response.value(QStringLiteral("result")).isObject())
        return response.value(QStringLiteral("result")).toObject();
    const auto error = response.value(QStringLiteral("error")).toString();
    if (!error.isEmpty())
        return QJsonObject{{QStringLiteral("schemaVersion"), 1}, {QStringLiteral("ok"), false}, {QStringLiteral("code"), error}};
    return std::nullopt;
}
std::optional<QJsonObject> NativeActivation::subscribeAutomationSessions(QLocalSocket &socket)
{
    if (m_name.isEmpty())
        return std::nullopt;
    socket.abort();
    socket.connectToServer(m_name);
    if (!socket.waitForConnected(3000) || !localUser(&socket))
        return std::nullopt;
    const auto frame = QJsonDocument(QJsonObject{{QStringLiteral("version"), 2},
                                                 {QStringLiteral("type"), QStringLiteral("automation")},
                                                 {QStringLiteral("operation"), QStringLiteral("subscribeSessions")},
                                                 {QStringLiteral("sessionId"), QString{}}})
                           .toJson(QJsonDocument::Compact)
        + '\n';
    if (socket.write(frame) != frame.size() || (socket.bytesToWrite() && !socket.waitForBytesWritten(3000)))
        return std::nullopt;
    while (!socket.canReadLine()) {
        if (socket.bytesAvailable() > AutomationLimit || !socket.waitForReadyRead(10000))
            return std::nullopt;
    }
    const auto line = socket.readLine(AutomationLimit + 1);
    if (line.size() > AutomationLimit || !line.endsWith('\n'))
        return std::nullopt;
    const auto response = QJsonDocument::fromJson(line).object();
    if (response.value(QStringLiteral("version")).toInt() != 2 || response.value(QStringLiteral("type")).toString() != QLatin1String("snapshot")
        || !response.value(QStringLiteral("event")).isObject())
        return std::nullopt;
    return response.value(QStringLiteral("event")).toObject();
}

void NativeActivation::publishAutomationEvent(const QJsonObject &event)
{
    auto line = QJsonDocument(QJsonObject{{QStringLiteral("version"), 2}, {QStringLiteral("type"), QStringLiteral("event")}, {QStringLiteral("event"), event}})
                    .toJson(QJsonDocument::Compact);
    line.append('\n');
    for (auto it = m_sessionSubscribers.begin(); it != m_sessionSubscribers.end();) {
        auto *socket = *it;
        if (!socket || socket->state() != QLocalSocket::ConnectedState || line.size() > AutomationLimit
            || socket->bytesToWrite() + line.size() > AutomationLimit || socket->write(line) != line.size()) {
            if (socket)
                socket->abort();
            it = m_sessionSubscribers.erase(it);
            continue;
        }
        ++it;
    }
}

void NativeActivation::accept(){
    while(m_server.hasPendingConnections()){
        auto *socket=m_server.nextPendingConnection();
        if(!localUser(socket)){socket->abort();socket->deleteLater();continue;}
        socket->setReadBufferSize(Limit+1);
        connect(socket,&QLocalSocket::disconnected,socket,&QObject::deleteLater);
        QTimer::singleShot(4000, socket, [socket] {
            if (!socket->property("subscribed").toBool() && socket->state() != QLocalSocket::UnconnectedState)
                socket->abort();
        });
        const auto handle=[this,socket]{
            if(!socket->canReadLine()){
                if(socket->bytesAvailable()>=Limit)socket->abort();
                return;
            }
            if(socket->property("handled").toBool()){socket->abort();return;}
            socket->setProperty("handled",true);
            const auto line=socket->readLine(Limit+1);
            QByteArray response = QByteArrayLiteral("2\n");
            bool keepOpen = false;
            if(line.size()<=Limit&&line.endsWith('\n')){
                const auto obj=QJsonDocument::fromJson(line).object();
                if (obj.value(QStringLiteral("version")).toInt() == 1) {
                    const auto values = obj.value(QStringLiteral("arguments")).toArray();
                    const auto directory = obj.value(QStringLiteral("directory")).toString();
                    QStringList args;
                    bool valid = !values.isEmpty() && values.size() <= 128 && QDir::isAbsolutePath(directory) && !directory.contains(QChar::Null);
                    for (const auto &value : values) {
                        if (!value.isString() || value.toString().contains(QChar::Null)) {
                            valid = false;
                            break;
                        }
                        args.append(value.toString());
                    }
                    const int result = valid && m_handler ? m_handler(args, directory) : 2;
                    response = QByteArray::number(result) + '\n';
                } else if (obj.value(QStringLiteral("version")).toInt() == 2 && obj.value(QStringLiteral("type")).toString() == QLatin1String("automation")) {
                    const auto operation = obj.value(QStringLiteral("operation")).toString();
                    const auto sessionId = obj.value(QStringLiteral("sessionId")).toString();
                    const auto authorizationToken = obj.value(QStringLiteral("authorizationToken")).toString();
                    const bool subscription = operation == QLatin1String("subscribeSessions") && sessionId.isEmpty();
                    const bool request = (operation == QLatin1String("listSessions") && sessionId.isEmpty())
                        || operation == QLatin1String("focusSession") || operation == QLatin1String("previewFocusSession")
                        || (operation == QLatin1String("getCapabilities") && sessionId.isEmpty());
                    const bool valid = (subscription || request) && sessionId.size() <= 128 && !sessionId.contains(QChar::Null)
                        && authorizationToken.size() <= 128 && !authorizationToken.contains(QChar::Null)
                        && (operation == QLatin1String("focusSession") || authorizationToken.isEmpty()) && obj.value(QStringLiteral("sessionId")).isString()
                        && (!obj.contains(QStringLiteral("authorizationToken")) || obj.value(QStringLiteral("authorizationToken")).isString());
                    if (valid && m_automationHandler) {
                        if (subscription) {
                            const auto event = m_automationHandler(operation, sessionId, authorizationToken);
                            response = QJsonDocument(QJsonObject{{QStringLiteral("version"), 2},
                                                                 {QStringLiteral("type"), QStringLiteral("snapshot")},
                                                                 {QStringLiteral("event"), event}})
                                           .toJson(QJsonDocument::Compact)
                                + '\n';
                            if (response.size() > AutomationLimit) {
                                response = QByteArrayLiteral("{\"version\":2,\"error\":\"result_too_large\"}\n");
                            } else {
                                keepOpen = true;
                                socket->setProperty("subscribed", true);
                                m_sessionSubscribers.append(socket);
                                connect(socket, &QLocalSocket::disconnected, this, [this, socket] {
                                    m_sessionSubscribers.removeAll(socket);
                                });
                            }
                        } else {
                            const auto result = m_automationHandler(operation, sessionId, authorizationToken);
                            response =
                                QJsonDocument(QJsonObject{{QStringLiteral("version"), 2}, {QStringLiteral("result"), result}}).toJson(QJsonDocument::Compact)
                                + '\n';
                            if (response.size() > AutomationLimit)
                                response = QByteArrayLiteral("{\"version\":2,\"error\":\"result_too_large\"}\n");
                        }
                    } else {
                        response = QByteArrayLiteral("{\"version\":2,\"error\":\"automation_unavailable\"}\n");
                    }
                }
            }
            socket->write(response);
            socket->flush();
            if (!keepOpen)
                socket->disconnectFromServer();
        };
        connect(socket,&QLocalSocket::readyRead,this,handle);
        if(socket->bytesAvailable())handle();
    }
}
}
