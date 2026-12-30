// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "ManagedTunnels.h"
#include "settings/OpenSshConfigImport_p.h"
#include "WorkflowStore.h"
#include <KLocalizedString>
#include <QDir>
#include <QFileInfo>
#include <QFile>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTimer>
#include <QRegularExpression>
#include <QUuid>
#include <algorithm>
#include <optional>

namespace Kwi
{
namespace
{
constexpr int MaxTunnels = 8;
constexpr int MaxEntries = 16;
constexpr qsizetype MaxDiagnostic = 4096;
constexpr qsizetype MaxConfigBytes = 1024 * 1024;
enum class State { Connecting, Forwarding, Established, Retrying, Stopping, Stopped, Failed };

struct ForwardRecipe
{
    QString type;
    int listenPort{};
    QString target;
    int targetPort{};
};

bool validPort(const QString &value, int &port)
{
    bool ok = false;
    port = value.toInt(&ok);
    return ok && port >= 1 && port <= 65535;
}

bool safeLoopbackBind(const QString &bind)
{
    return bind.isEmpty() || bind.compare(QLatin1String("localhost"), Qt::CaseInsensitive) == 0
        || bind == QLatin1String("127.0.0.1") || bind == QLatin1String("[::1]");
}

std::optional<ForwardRecipe> openSshForward(const QString &option, const QString &specification)
{
    if (option == QLatin1String("-D")) {
        static const QRegularExpression dynamicPattern(
            QStringLiteral("\\A(?:(localhost|127\\.0\\.0\\.1|\\[::1\\]):)?([0-9]{1,5})\\z"),
            QRegularExpression::CaseInsensitiveOption);
        const auto match = dynamicPattern.match(specification);
        int listenPort = 0;
        if (!match.hasMatch() || !validPort(match.captured(2), listenPort)) return std::nullopt;
        return ForwardRecipe{QStringLiteral("socks"), listenPort, {}, 0};
    }

    static const QRegularExpression forwardPattern(
        QStringLiteral("\\A(?:(localhost|127\\.0\\.0\\.1|\\[::1\\]):)?([0-9]{1,5}):"
                       "(\\[[0-9A-Fa-f:.]+\\]|[A-Za-z0-9_.-]{1,253}):([0-9]{1,5})\\z"),
        QRegularExpression::CaseInsensitiveOption);
    const auto match = forwardPattern.match(specification);
    int listenPort = 0;
    int targetPort = 0;
    auto target = match.captured(3);
    if (!match.hasMatch() || !safeLoopbackBind(match.captured(1))
        || !validPort(match.captured(2), listenPort) || !validPort(match.captured(4), targetPort)) return std::nullopt;
    if (target.startsWith(QLatin1Char('[')) && target.endsWith(QLatin1Char(']'))) target = target.mid(1, target.size() - 2);
    if (!WorkflowStore::validDestination(target) || target.contains(QLatin1Char('@'))) return std::nullopt;
    return ForwardRecipe{option == QLatin1String("-R") ? QStringLiteral("reverse") : QStringLiteral("local"),
                         listenPort, target, targetPort};
}

QByteArray readOpenSshConfig(const QUrl &url)
{
    if (!url.isLocalFile()) return {};
    const QFileInfo info(url.toLocalFile());
    if (!info.isFile() || info.isSymLink() || info.size() < 0 || info.size() > MaxConfigBytes) return {};
    QFile file(info.absoluteFilePath());
    if (!file.open(QIODevice::ReadOnly)) return {};
    const auto bytes = file.read(MaxConfigBytes + 1);
    return file.error() == QFileDevice::NoError && bytes.size() <= MaxConfigBytes ? bytes : QByteArray{};
}

QList<QPair<QString, ForwardRecipe>> openSshForwards(const OpenSshConfigImport &host, QStringList *omitted)
{
    QList<QPair<QString, ForwardRecipe>> result;
    const auto &arguments = host.launch.command;
    int ordinal = 0;
    for (qsizetype index = 0; index < arguments.size(); ++index) {
        const auto option = arguments.at(index);
        if (option != QLatin1String("-L") && option != QLatin1String("-R") && option != QLatin1String("-D")) continue;
        if (index + 1 >= arguments.size()) {
            if (omitted) omitted->append(i18n("OpenSSH forward without a value was skipped."));
            continue;
        }
        const auto recipe = openSshForward(option, arguments.at(++index));
        if (!recipe) {
            if (omitted) omitted->append(i18n("An OpenSSH forward was skipped because it is not a supported loopback TCP rule."));
            continue;
        }
        result.append({QStringLiteral("forward-%1").arg(ordinal++), *recipe});
    }
    return result;
}

QStringList safeOpenSshTransportArguments(const OpenSshConfigImport &host)
{
    const auto &source = host.launch.command;
    if (source.size() < 2 || source.first() != QLatin1String("ssh")) return {};
    QStringList result{QStringLiteral("-F"), QProcess::nullDevice()};
    for (qsizetype index = 1; index + 1 < source.size(); ++index) {
        const auto option = source.at(index);
        if (option == QLatin1String("-F") || option == QLatin1String("-L")
            || option == QLatin1String("-R") || option == QLatin1String("-D")) {
            ++index;
            continue;
        }
        if (option == QLatin1String("-A") || option == QLatin1String("-X") || option == QLatin1String("-Y")) continue;
        if (option == QLatin1String("-C")) {
            result.append(option);
            continue;
        }
        if (option == QLatin1String("-p") || option == QLatin1String("-l") || option == QLatin1String("-i")
            || option == QLatin1String("-J") || option == QLatin1String("-o")) {
            if (index + 1 >= source.size() - 1) return {};
            result << option << source.at(++index);
        }
    }
    return result;
}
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
    QStringList forwarding, masterArguments, transportArguments;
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
QVariantList ManagedTunnels::recipes() const
{
    return WorkflowStore::tunnelRecipes();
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
    const QString &target,int targetPort,bool reverseAccepted,bool reconnect)
{
    return startWithTransport(type, destination, listenPort, target, targetPort, reverseAccepted, reconnect, {});
}

bool ManagedTunnels::startWithTransport(const QString &type, const QString &destination, int listenPort,
                                        const QString &target, int targetPort, bool reverseAccepted, bool reconnect,
                                        const QStringList &transportArguments)
{
    const auto args = forwardArguments(type, listenPort, target, targetPort);
    if (args.isEmpty() || !WorkflowStore::validDestination(destination)) return reject(i18n("Check the destination, target and port numbers."));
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
    entry->transportArguments = transportArguments;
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
    entry->masterArguments.append(entry->transportArguments);
    entry->masterArguments.append(destination);
    startMaster(entry);
    return true;
}

bool ManagedTunnels::saveRecipe(const QString &name, const QString &type, const QString &destination, int listenPort,
                                const QString &target, int targetPort, bool reconnect, const QString &revision)
{
    const auto args = forwardArguments(type, listenPort, target, targetPort);
    if (!WorkflowStore::validName(name) || args.isEmpty() || !WorkflowStore::validDestination(destination))
        return reject(i18n("Check the recipe name, SSH destination and forwarding ports."));
    const auto savedTarget = type == QLatin1String("socks") ? QString{} : target;
    const int savedTargetPort = type == QLatin1String("socks") ? 0 : targetPort;
    if (!WorkflowStore::saveTunnelRecipe(name, type, destination, listenPort, savedTarget, savedTargetPort, reconnect, revision))
        return reject(i18n("The recipe could not be saved. Review its values or reload it before updating."));
    m_error.clear();
    Q_EMIT changed();
    return true;
}

bool ManagedTunnels::removeRecipe(const QString &name, const QString &revision)
{
    if (!WorkflowStore::removeTunnelRecipe(name, revision))
        return reject(i18n("The recipe changed or could not be removed. Review it again."));
    m_error.clear();
    Q_EMIT changed();
    return true;
}

bool ManagedTunnels::startRecipe(const QString &name, bool reverseAccepted)
{
    const auto saved = WorkflowStore::tunnelRecipes();
    const auto recipe = std::find_if(saved.cbegin(), saved.cend(), [&name](const QVariant &entry) {
        return entry.toMap().value(QStringLiteral("name")).toString() == name;
    });
    if (recipe == saved.cend()) return reject(i18n("The saved tunnel recipe no longer exists."));
    const auto value = recipe->toMap();
    const auto sourcePath = value.value(QStringLiteral("sourcePath")).toString();
    QString routeDestination = value.value(QStringLiteral("destination")).toString();
    QStringList transportArguments;
    if (!sourcePath.isEmpty()) {
        const auto bytes = readOpenSshConfig(QUrl::fromLocalFile(sourcePath));
        const auto imports = bytes.isEmpty() ? std::nullopt : parseOpenSshConfigImport(bytes, sourcePath);
        if (!imports || imports->isEmpty())
            return reject(i18n("The OpenSSH source config cannot be read. Review this tunnel recipe again."));
        if (imports->constFirst().sourceRevision != value.value(QStringLiteral("sourceRevision")).toString())
            return reject(i18n("The OpenSSH source config changed. Review this tunnel recipe again."));
        const auto host = std::find_if(imports->cbegin(), imports->cend(), [&routeDestination](const OpenSshConfigImport &candidate) {
            return candidate.alias == routeDestination;
        });
        if (host == imports->cend() || host->launch.command.isEmpty())
            return reject(i18n("The imported OpenSSH host is no longer available."));
        transportArguments = safeOpenSshTransportArguments(*host);
        if (transportArguments.isEmpty())
            return reject(i18n("The imported OpenSSH route could not be resolved safely."));
        routeDestination = host->launch.command.constLast();
    }
    return startWithTransport(value.value(QStringLiteral("type")).toString(), routeDestination,
                              value.value(QStringLiteral("listenPort")).toInt(), value.value(QStringLiteral("target")).toString(),
                              value.value(QStringLiteral("targetPort")).toInt(), reverseAccepted,
                              value.value(QStringLiteral("reconnect")).toBool(), transportArguments);
}

QVariantMap ManagedTunnels::reviewOpenSshForwards(const QUrl &url, const QString &profileId) const
{
    const auto bytes = readOpenSshConfig(url);
    const auto imports = bytes.isEmpty() ? std::nullopt : parseOpenSshConfigImport(bytes, url.toLocalFile());
    if (!imports || imports->isEmpty())
        return {{QStringLiteral("valid"), false}, {QStringLiteral("sourceFormat"), QStringLiteral("OpenSSH")}};
    QVariantList profiles;
    for (const auto &host : *imports)
        profiles.append(QVariantMap{{QStringLiteral("id"), host.alias}, {QStringLiteral("name"), host.alias}});
    const auto host = std::find_if(imports->cbegin(), imports->cend(), [&profileId](const OpenSshConfigImport &candidate) {
        return candidate.alias == profileId;
    });
    if (profileId.isEmpty() || host == imports->cend())
        return {{QStringLiteral("valid"), false}, {QStringLiteral("sourceFormat"), QStringLiteral("OpenSSH")},
                {QStringLiteral("profiles"), profiles}, {QStringLiteral("revision"), imports->constFirst().sourceRevision}};
    QStringList omitted = host->omittedFields;
    const auto forwards = openSshForwards(*host, &omitted);
    QVariantList choices;
    for (const auto &[id, forward] : forwards) {
        const QString kind = forward.type == QLatin1String("socks") ? i18n("SOCKS")
            : forward.type == QLatin1String("reverse") ? i18n("reverse") : i18n("local");
        const QString name = forward.type == QLatin1String("socks")
            ? i18n("%1 · SOCKS %2", host->alias, forward.listenPort)
            : i18n("%1 · %2 %3", host->alias, kind, forward.listenPort);
        choices.append(QVariantMap{{QStringLiteral("id"), id}, {QStringLiteral("type"), forward.type},
            {QStringLiteral("listenPort"), forward.listenPort}, {QStringLiteral("target"), forward.target},
            {QStringLiteral("targetPort"), forward.targetPort}, {QStringLiteral("suggestedName"), name}});
    }
    return {{QStringLiteral("valid"), true}, {QStringLiteral("sourceFormat"), QStringLiteral("OpenSSH")},
            {QStringLiteral("profileId"), host->alias}, {QStringLiteral("profiles"), profiles},
            {QStringLiteral("forwards"), choices}, {QStringLiteral("omittedFields"), omitted},
            {QStringLiteral("routeDetails"), host->routeDetails}, {QStringLiteral("routeLimitations"), host->routeLimitations},
            {QStringLiteral("revision"), host->sourceRevision}, {QStringLiteral("sourceFile"), url.toLocalFile()}};
}

bool ManagedTunnels::saveReviewedOpenSshForward(const QUrl &url, const QString &revision, const QString &profileId,
                                                const QString &forwardId, const QString &name)
{
    const auto bytes = readOpenSshConfig(url);
    const auto imports = bytes.isEmpty() ? std::nullopt : parseOpenSshConfigImport(bytes, url.toLocalFile());
    if (!imports || imports->isEmpty() || revision.isEmpty() || imports->constFirst().sourceRevision != revision)
        return reject(i18n("The OpenSSH config changed or cannot be read. Review the forwards again."));
    const auto host = std::find_if(imports->cbegin(), imports->cend(), [&profileId](const OpenSshConfigImport &candidate) {
        return candidate.alias == profileId;
    });
    if (host == imports->cend()) return reject(i18n("The selected OpenSSH host no longer exists."));
    const auto forwards = openSshForwards(*host, nullptr);
    const auto forward = std::find_if(forwards.cbegin(), forwards.cend(), [&forwardId](const auto &candidate) {
        return candidate.first == forwardId;
    });
    if (forward == forwards.cend()) return reject(i18n("The selected OpenSSH forward is not supported."));
    if (!WorkflowStore::saveTunnelRecipe(name, forward->second.type, host->alias, forward->second.listenPort,
                                         forward->second.target, forward->second.targetPort, false, {},
                                         QFileInfo(url.toLocalFile()).absoluteFilePath(), host->sourceRevision))
        return reject(i18n("The recipe could not be saved. Check its name or load the existing recipe before updating."));
    m_error.clear();
    Q_EMIT changed();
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
    QStringList args{QStringLiteral("-F"), QProcess::nullDevice(), QStringLiteral("-S"), entry->socket,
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
