// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "ManagedTunnels.h"
#include "WorkflowStore.h"
#include <KLocalizedString>
#include <QDir>
#include <QFileInfo>
#include <QFile>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTimer>
#include <QUuid>
#include <algorithm>

namespace Kwi
{
namespace
{
constexpr int MaxTunnels = 8;
constexpr int MaxEntries = 16;
constexpr qsizetype MaxDiagnostic = 4096;
enum class State { Connecting, Forwarding, Established, Retrying, Stopping, Stopped, Failed };
bool running(State state)
{
    return state != State::Stopped && state != State::Failed;
}
QString label(State state)
{
    switch (state) {
    case State::Connecting: return i18n("Authenticating");
    case State::Forwarding: return i18n("Requesting forwarding");
    case State::Established: return i18n("Forward established");
    case State::Retrying: return i18n("Reconnecting");
    case State::Stopping: return i18n("Stopping");
    case State::Stopped: return i18n("Stopped");
    case State::Failed: return i18n("Failed");
    }
    return {};
}
}
struct ManagedTunnels::Entry : QObject {
    Entry(QObject *parent) : QObject(parent), runtime(QDir::temp().filePath(QStringLiteral("kwi-ssh-XXXXXX"))) {}
    ~Entry() override
    {
        // Don't leave an owned master or control process alive at window teardown.
        for (auto *process : {&control, &master}) {
            if (process->state() != QProcess::NotRunning) {
                process->kill();
                process->waitForFinished(500);
            }
        }
    }
    QString id, type, destination, target, socket, binary, reason;
    QByteArray diagnostic;
    QStringList forwarding, masterArguments;
    int port{}, targetPort{};
    State state{State::Connecting};
    bool intentionalStop{false}, reconnect{}, wasEstablished{};
    int retries{};
    QTemporaryDir runtime;
    QProcess master, control;
    QTimer poll, deadline, retry;
};
ManagedTunnels::ManagedTunnels(QObject *parent) : QObject(parent) {}
ManagedTunnels::~ManagedTunnels()
{
    for (auto *entry : m_entries) {
        entry->master.disconnect(this);
        entry->control.disconnect(this);
        entry->poll.stop();
        entry->deadline.stop();
        entry->retry.stop();
        delete entry;
    }
}

QStringList ManagedTunnels::forwardArguments(const QString &type, int listenPort, const QString &target, int targetPort)
{
    if (listenPort < 1 || listenPort > 65535) return {};
    const auto listen = QStringLiteral("127.0.0.1:") + QString::number(listenPort);
    if (type == QLatin1String("socks")) return {QStringLiteral("-D"), listen};
    if ((type != QLatin1String("local") && type != QLatin1String("reverse"))
        || targetPort < 1 || targetPort > 65535 || !WorkflowStore::validDestination(target) || target.contains(QLatin1Char('@'))) return {};
    const auto host = target.contains(QLatin1Char(':')) ? QLatin1Char('[') + target + QLatin1Char(']') : target;
    return {type == QLatin1String("reverse") ? QStringLiteral("-R") : QStringLiteral("-L"),
        listen + QLatin1Char(':') + host + QLatin1Char(':') + QString::number(targetPort)};
}

bool ManagedTunnels::available() const { return !QStandardPaths::findExecutable(QStringLiteral("ssh")).isEmpty(); }
int ManagedTunnels::activeCount() const
{
    return static_cast<int>(std::ranges::count_if(m_entries, [](auto *entry) {
        return running(entry->state) || entry->master.state() != QProcess::NotRunning || entry->control.state() != QProcess::NotRunning;
    }));
}
QVariantList ManagedTunnels::entries() const
{
    QVariantList out;
    for (auto *entry : m_entries) {
        const bool busy = running(entry->state) || entry->master.state() != QProcess::NotRunning || entry->control.state() != QProcess::NotRunning;
        out.append(QVariantMap{{QStringLiteral("id"), entry->id}, {QStringLiteral("type"), entry->type},
            {QStringLiteral("destination"), entry->destination}, {QStringLiteral("port"), entry->port},
            {QStringLiteral("target"), entry->target}, {QStringLiteral("targetPort"), entry->targetPort},
            {QStringLiteral("state"), label(entry->state)}, {QStringLiteral("busy"), busy},
            {QStringLiteral("established"), entry->state == State::Established}, {QStringLiteral("stopping"), entry->state == State::Stopping},
            {QStringLiteral("reconnect"), entry->reconnect}, {QStringLiteral("retries"), entry->retries}, {QStringLiteral("reason"), entry->reason}, {QStringLiteral("diagnostic"), QString::fromUtf8(entry->diagnostic)}});
    }
    return out;
}
ManagedTunnels::Entry *ManagedTunnels::find(const QString &id) const
{
    const auto it = std::ranges::find_if(m_entries, [&](auto *entry) { return entry->id == id; });
    return it != m_entries.end() ? *it : nullptr;
}
bool ManagedTunnels::reject(const QString &message)
{
    m_error = message;
    Q_EMIT changed();
    return false;
}

bool ManagedTunnels::start(const QString &type, const QString &destination, int listenPort,
                           const QString &target, int targetPort, bool reverseAccepted)
{
    return startWithReconnect(type,destination,listenPort,target,targetPort,reverseAccepted,false);
}
bool ManagedTunnels::startWithReconnect(const QString &type,const QString &destination,int listenPort,
    const QString &target,int targetPort,bool reverseAccepted,bool reconnect,const QString &user,int sshPort,const QString &jumpHost,
    const QString &identityFile,const QString &proxyType,const QString &proxyHost,int proxyPort)
{
    const auto args = forwardArguments(type, listenPort, target, targetPort);
    if (args.isEmpty() || !WorkflowStore::validSshProfile(destination, user, sshPort, jumpHost)
        || (!proxyType.isEmpty() && !WorkflowStore::sshProxyHelperAvailable())
        || (!identityFile.isEmpty() && WorkflowStore::canonicalSshIdentityFilePath(identityFile).isEmpty()))
        return reject(i18n("Check the destination, target, ports and saved identity file."));
    if (type == QLatin1String("reverse") && !reverseAccepted) return reject(i18n("Review reverse-forward exposure first."));
    if (activeCount() >= MaxTunnels || m_entries.size() >= MaxEntries) return reject(i18n("Stop or remove existing tunnels first."));
    for (auto *entry : m_entries) {
        if (running(entry->state) && entry->port == listenPort
            && ((type != QLatin1String("reverse") && entry->type != QLatin1String("reverse"))
                || (type == QLatin1String("reverse") && entry->type == type && entry->destination == destination)))
            return reject(i18n("This listen port is already requested by another managed tunnel."));
    }
    const auto binary = QStandardPaths::findExecutable(QStringLiteral("ssh"));
    if (binary.isEmpty()) return reject(i18n("OpenSSH is not installed."));
    auto *entry = new Entry(this);
    entry->socket = entry->runtime.filePath(QStringLiteral("master"));
    if (!entry->runtime.isValid() || entry->socket.toLocal8Bit().size() > 95 || entry->socket.contains(QLatin1Char('%'))) {
        delete entry;
        return reject(i18n("Cannot create a private SSH control-socket directory."));
    }
    entry->id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    entry->type = type;
    entry->destination = destination;
    entry->port = listenPort;
    entry->target = type == QLatin1String("socks") ? QString{} : target;
    entry->targetPort = type == QLatin1String("socks") ? 0 : targetPort;
    entry->binary = binary;
    entry->forwarding = args;
    entry->reconnect = reconnect;
    entry->retry.setSingleShot(true);
    connect(&entry->retry,&QTimer::timeout,this,[this,entry]{ if(entry->state==State::Retrying&&!entry->intentionalStop)startMaster(entry); });
    m_entries.prepend(entry);
    m_error.clear();
    for (auto *process : {&entry->master, &entry->control}) {
        process->setProcessChannelMode(QProcess::MergedChannels);
        connect(process, &QProcess::readyRead, this, [entry, process] {
            entry->diagnostic += process->readAll();
            if (entry->diagnostic.size() > MaxDiagnostic) entry->diagnostic = entry->diagnostic.right(MaxDiagnostic);
        });
    }
    entry->poll.setInterval(150);
    connect(&entry->poll, &QTimer::timeout, this, [this, entry] {
        if (entry->state == State::Connecting && QFileInfo::exists(entry->socket)) requestForward(entry);
    });
    entry->deadline.setSingleShot(true);
    connect(&entry->deadline, &QTimer::timeout, this, [this, entry] {
        if (entry->state == State::Stopping) {
            entry->control.kill();
            entry->master.kill();
        } else fail(entry, i18n("Timed out waiting for authentication or forwarding."));
    });
    connect(&entry->master, &QProcess::errorOccurred, this, [this, entry](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) fail(entry, i18n("Could not start OpenSSH."));
    });
    connect(&entry->master, &QProcess::finished, this, [this, entry](int code, QProcess::ExitStatus status) {
        if (!entry->intentionalStop && entry->state != State::Failed)
            fail(entry, i18n("The SSH master exited (status %1). Check the host key, agent, route and server policy.", status == QProcess::NormalExit ? code : -1));
        finish(entry);
    });
    connect(&entry->control, &QProcess::errorOccurred, this, [this, entry](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) fail(entry, i18n("Could not start the forwarding control request."));
    });
    connect(&entry->control, &QProcess::finished, this, [this, entry](int code, QProcess::ExitStatus status) {
        if (entry->state == State::Forwarding) {
            if (code == 0 && status == QProcess::NormalExit && entry->master.state() == QProcess::Running) {
                entry->state = State::Established;
                entry->wasEstablished = true;
                entry->reason.clear();
                entry->deadline.stop();
                Q_EMIT changed();
            } else fail(entry, i18n("The SSH client rejected the forward. Check the listener port and forwarding permissions."));
        }
        finish(entry);
    });
    // The user's Host/ProxyJump/identity configuration may resolve the route.
    // Override inherited forwarding, commands, prompts, persistence and agent forwarding.
    entry->masterArguments = {QStringLiteral("-M"), QStringLiteral("-N"), QStringLiteral("-T"), QStringLiteral("-n"),
        QStringLiteral("-S"), entry->socket,
        QStringLiteral("-o"), QStringLiteral("ControlPersist=no"), QStringLiteral("-o"), QStringLiteral("ForkAfterAuthentication=no"),
        QStringLiteral("-o"), QStringLiteral("BatchMode=yes"), QStringLiteral("-o"), QStringLiteral("StrictHostKeyChecking=yes"),
        QStringLiteral("-o"), QStringLiteral("ExitOnForwardFailure=yes"), QStringLiteral("-o"), QStringLiteral("ClearAllForwardings=yes"),
        QStringLiteral("-o"), QStringLiteral("RemoteCommand=none"), QStringLiteral("-o"), QStringLiteral("PermitLocalCommand=no"),
        QStringLiteral("-o"), QStringLiteral("ForwardAgent=no"), QStringLiteral("-o"), QStringLiteral("ForwardX11=no"),
        QStringLiteral("-o"), QStringLiteral("GatewayPorts=no"), QStringLiteral("-o"), QStringLiteral("RequestTTY=no"),
        QStringLiteral("-o"), QStringLiteral("Tunnel=no"), QStringLiteral("-o"), QStringLiteral("UpdateHostKeys=no"),
        QStringLiteral("-o"), QStringLiteral("ConnectTimeout=15"), QStringLiteral("-o"), QStringLiteral("ServerAliveInterval=15"),
        QStringLiteral("-o"), QStringLiteral("ServerAliveCountMax=3")};
    const auto profileArguments = WorkflowStore::sshProfileArguments(destination, user, sshPort, jumpHost, {}, identityFile,
        proxyType, proxyHost, proxyPort);
    if (!proxyType.isEmpty() && profileArguments.isEmpty()) {
        m_entries.removeOne(entry);
        delete entry;
        return reject(i18n("Could not build the selected HTTP or SOCKS5 proxy route."));
    }
    entry->masterArguments.append(profileArguments);
    entry->masterArguments.append(destination);
    startMaster(entry);
    return true;
}
void ManagedTunnels::startMaster(Entry *entry)
{
    // Reuse only this instance's reviewed configuration and private socket.
    // Never rerun a terminal command or change authentication/host-key policy.
    if(entry->master.state()!=QProcess::NotRunning||entry->control.state()!=QProcess::NotRunning)return;
    if(QFileInfo::exists(entry->socket)&&!QFile::remove(entry->socket)){
        entry->state=State::Failed;entry->reason=i18n("Cannot remove the retired private SSH socket.");Q_EMIT changed();return;
    }
    entry->state=State::Connecting;entry->diagnostic.clear();
    entry->master.start(entry->binary,entry->masterArguments,QIODevice::ReadOnly);
    entry->poll.start();entry->deadline.start(30000);Q_EMIT changed();
}
void ManagedTunnels::requestForward(Entry *entry)
{
    entry->poll.stop();
    entry->state = State::Forwarding;
    // Only the already-authenticated private socket is addressed. -O never falls
    // back to a network connection; do not load config with unrelated forwarding rules.
    QStringList args{QStringLiteral("-F"), QStringLiteral("/dev/null"), QStringLiteral("-S"), entry->socket,
        QStringLiteral("-O"), QStringLiteral("forward"), QStringLiteral("-o"), QStringLiteral("ExitOnForwardFailure=yes")};
    args.append(entry->forwarding);
    args.append(entry->destination);
    entry->control.start(entry->binary, args, QIODevice::ReadOnly);
    Q_EMIT changed();
}
void ManagedTunnels::fail(Entry *entry, const QString &message)
{
    if (entry->intentionalStop || entry->state == State::Failed) { finish(entry); return; }
    entry->state = State::Failed;
    entry->reason = message;
    entry->poll.stop();
    entry->deadline.stop();
    if (entry->control.state() != QProcess::NotRunning) entry->control.kill();
    if (entry->master.state() != QProcess::NotRunning) entry->master.kill();
    finish(entry);
    Q_EMIT changed();
}
void ManagedTunnels::finish(Entry *entry)
{
    if (entry->master.state() == QProcess::NotRunning && entry->control.state() == QProcess::NotRunning) {
        entry->deadline.stop();
        entry->poll.stop();
        if (entry->intentionalStop) entry->state = State::Stopped;
        else if(entry->state==State::Failed&&entry->reconnect&&entry->wasEstablished&&entry->retries<3){
            const int delay=2<<entry->retries++;
            entry->state=State::Retrying;
            entry->reason=i18n("Retrying the same trusted forward in %1 seconds (%2 of 3).",delay,entry->retries);
            entry->retry.start(delay*1000);
        }
        Q_EMIT changed();
    }
}
bool ManagedTunnels::stop(const QString &id)
{
    auto *entry = find(id);
    if (!entry || !running(entry->state)) return false;
    entry->state = State::Stopping;
    entry->intentionalStop = true;
    entry->retry.stop();
    entry->reason.clear();
    entry->poll.stop();
    entry->deadline.start(1500);
    if (entry->control.state() != QProcess::NotRunning) entry->control.kill();
    if (entry->master.state() != QProcess::NotRunning) entry->master.terminate();
    finish(entry);
    Q_EMIT changed();
    return true;
}
bool ManagedTunnels::forget(const QString &id)
{
    auto *entry = find(id);
    if (!entry || running(entry->state) || entry->master.state() != QProcess::NotRunning || entry->control.state() != QProcess::NotRunning) return false;
    m_entries.removeOne(entry);
    entry->deleteLater();
    Q_EMIT changed();
    return true;
}
}
