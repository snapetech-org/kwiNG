// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "DesktopIntegration.h"
#include "TabModel.h"
#include "TerminalAutomation.h"
#include "TerminalSession.h"
#include "WindowManager.h"
#include "WorkflowStore.h"
#include "kwi-config.h"
#include "kwi-version.h"
#include "settings/TerminalPaletteModel.h"
#include "settings/TerminalPresets.h"
#include "settings/TerminalSettings.h"
#include "StartupTrace.h"
#include "SshProxyHelper.h"

#include <KAboutData>
#include <KColorSchemeManager>
#include <KConfigGroup>
#if defined(Q_OS_WIN) || defined(Q_OS_MACOS)
#include "NativeActivation.h"
#else
#include <KDBusService>
#endif
#include <KLocalizedString>
#include <KSharedConfig>
#include <KirigamiAppDefaults>
#include <QApplication>
#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#ifdef KWI_EMBEDDED_CLOUD_WEB
#include <QtWebEngineQuick>
#endif
#include <QDir>
#include <QLatin1Char>
#include <QLatin1String>
#include <QQuickWindow>
#include <QString>
#include <QStringList>
#include <QUuid>
#if !defined(Q_OS_WIN) && !defined(Q_OS_MACOS)
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusReply>
#endif
#include <chrono>
#include <cstring>
#include <cstdio>
#include <memory>
#include <optional>
#include <utility>

namespace
{
[[nodiscard]] std::optional<Qt::Edge> splitEdge(const QString &direction)
{
    if (direction == QLatin1String("right")) {
        return Qt::RightEdge;
    }

    if (direction == QLatin1String("below")) {
        return Qt::BottomEdge;
    }

    if (direction == QLatin1String("left")) {
        return Qt::LeftEdge;
    }

    if (direction == QLatin1String("above")) {
        return Qt::TopEdge;
    }

    return std::nullopt;
}

[[nodiscard]] QString commandLineError(const QCommandLineParser &parser)
{
    const auto command = parser.positionalArguments();

    const bool sshProject=parser.isSet(QStringLiteral("ssh-project"));
    const bool wslProject=parser.isSet(QStringLiteral("wsl-project"));
    const bool containerProject=parser.isSet(QStringLiteral("container-project"));
    const bool remoteDir=parser.isSet(QStringLiteral("remote-workdir"));
    const bool containerContext=parser.isSet(QStringLiteral("container-context"));
    const bool containerRuntime=parser.isSet(QStringLiteral("container-runtime"));
    if(sshProject||wslProject||containerProject||remoteDir||containerContext||containerRuntime){
        const int transports=int(sshProject)+int(wslProject)+int(containerProject);
        if(transports!=1||!remoteDir||containerContext!=containerProject||containerRuntime!=containerProject
            ||!command.isEmpty()||parser.isSet(QStringLiteral("execute"))||parser.isSet(QStringLiteral("workdir"))
            ||parser.isSet(QStringLiteral("preset"))||parser.isSet(QStringLiteral("summon"))
            ||parser.isSet(QStringLiteral("split"))||parser.isSet(QStringLiteral("target")))
            return i18n("Specify one reviewed remote project transport with --remote-workdir; containers need an explicit runtime and context. Other command, preset, local directory and split options cannot be combined.");
        const auto directory=parser.value(QStringLiteral("remote-workdir"));
        if(sshProject&&Kwi::WorkflowStore::remoteProjectCommand(parser.value(QStringLiteral("ssh-project")),directory).isEmpty())
            return i18n("Invalid SSH project destination or POSIX directory.");
        if(wslProject){
#ifndef Q_OS_WIN
            return i18n("WSL project terminals require the native Windows application.");
#else
            if(Kwi::WorkflowStore::wslProjectCommand(parser.value(QStringLiteral("wsl-project")),directory).isEmpty())
                return i18n("Invalid WSL distribution or POSIX directory.");
#endif
        }
        if(containerProject&&Kwi::WorkflowStore::containerProjectCommand(parser.value(QStringLiteral("container-runtime")),
            parser.value(QStringLiteral("container-context")),parser.value(QStringLiteral("container-project")),directory).isEmpty())
            return i18n("Invalid container runtime, connection, container ID or POSIX directory.");
    }
    if (parser.isSet(QStringLiteral("summon")) && (!command.isEmpty() || parser.isSet(QStringLiteral("execute"))
        || parser.isSet(QStringLiteral("workdir")) || parser.isSet(QStringLiteral("preset")) || parser.isSet(QStringLiteral("hold"))
        || parser.isSet(QStringLiteral("new-tab")) || parser.isSet(QStringLiteral("fullscreen"))
        || parser.isSet(QStringLiteral("split")) || parser.isSet(QStringLiteral("target")) || parser.isSet(QStringLiteral("tab-title")))) {
        return i18n("--summon is a standalone quick terminal action and cannot launch a command or be combined with other launch options.");
    }
    if (parser.isSet(QStringLiteral("execute")) && (command.isEmpty() || command.constFirst().isEmpty())) {
        return i18n("-e requires a program.");
    }

    const bool addClipping{parser.isSet(QStringLiteral("add-workgroup-clipping"))};
    const bool deleteClipping{parser.isSet(QStringLiteral("delete-workgroup-clipping"))};
    const bool archiveClippings{parser.isSet(QStringLiteral("archive-workgroup-clippings"))};
    const bool reviewAddClipping{parser.isSet(QStringLiteral("workgroup-review-add-clipping"))};
    const bool reviewDeleteClipping{parser.isSet(QStringLiteral("workgroup-review-delete-clipping"))};
    const int clippingActions = static_cast<int>(addClipping) + static_cast<int>(deleteClipping) + static_cast<int>(archiveClippings)
        + static_cast<int>(reviewAddClipping) + static_cast<int>(reviewDeleteClipping);
    if (clippingActions > 1) return i18n("Choose only one Workgroup Clippings action.");
    if ((reviewAddClipping || reviewDeleteClipping) && parser.isSet(QStringLiteral("target")))
        return i18n("Review-only Workgroup Clippings actions always use the current session.");
    if (clippingActions > 0) {
        bool invalidPayload{false};
        if (addClipping || reviewAddClipping) {
            invalidPayload = parser.value(QStringLiteral("clipping-detail")).trimmed().isEmpty();
        } else if (deleteClipping || reviewDeleteClipping) {
            const auto clippingId = reviewDeleteClipping ? parser.value(QStringLiteral("workgroup-review-delete-clipping"))
                                                         : parser.value(QStringLiteral("delete-workgroup-clipping"));
            invalidPayload = clippingId.trimmed().isEmpty()
                || parser.isSet(QStringLiteral("clipping-type")) || parser.isSet(QStringLiteral("clipping-title"))
                || parser.isSet(QStringLiteral("clipping-detail"));
        } else {
            invalidPayload = parser.isSet(QStringLiteral("clipping-type")) || parser.isSet(QStringLiteral("clipping-title"))
                || parser.isSet(QStringLiteral("clipping-detail"));
        }
        if (invalidPayload) return i18n("Workgroup Clippings actions require a detail for add, an ID for delete, or no extra fields for archive.");
        if (!command.isEmpty() || parser.isSet(QStringLiteral("execute")) || parser.isSet(QStringLiteral("workdir")) || parser.isSet(QStringLiteral("preset"))
            || parser.isSet(QStringLiteral("hold")) || parser.isSet(QStringLiteral("new-tab")) || parser.isSet(QStringLiteral("fullscreen"))
            || parser.isSet(QStringLiteral("summon")) || parser.isSet(QStringLiteral("split")) || parser.isSet(QStringLiteral("tab-title"))
            || parser.isSet(QStringLiteral("ssh-project")) || parser.isSet(QStringLiteral("wsl-project")) || parser.isSet(QStringLiteral("container-project"))
            || parser.isSet(QStringLiteral("remote-workdir")) || parser.isSet(QStringLiteral("list-sessions")) || parser.isSet(QStringLiteral("focus-session"))
            || parser.isSet(QStringLiteral("watch-sessions"))) {
            return i18n("Workgroup Clippings actions cannot be combined with terminal launch options or session queries.");
        }
    } else if (parser.isSet(QStringLiteral("clipping-type")) || parser.isSet(QStringLiteral("clipping-title"))
               || parser.isSet(QStringLiteral("clipping-detail"))) {
        return i18n("--clipping-type, --clipping-title and --clipping-detail require a Workgroup Clippings add action.");
    }

    const bool listSessions{parser.isSet(QStringLiteral("list-sessions"))};
    const bool focusSession{parser.isSet(QStringLiteral("focus-session"))};
    const bool watchSessions{parser.isSet(QStringLiteral("watch-sessions"))};
    if (listSessions || focusSession || watchSessions) {
        if (static_cast<int>(listSessions) + static_cast<int>(focusSession) + static_cast<int>(watchSessions) > 1) {
            return i18n("--list-sessions, --focus-session, and --watch-sessions cannot be combined.");
        }
        if (!command.isEmpty() || parser.isSet(QStringLiteral("execute")) || parser.isSet(QStringLiteral("workdir")) || parser.isSet(QStringLiteral("preset"))
            || parser.isSet(QStringLiteral("hold")) || parser.isSet(QStringLiteral("new-tab")) || parser.isSet(QStringLiteral("fullscreen"))
            || parser.isSet(QStringLiteral("summon")) || parser.isSet(QStringLiteral("split")) || parser.isSet(QStringLiteral("target"))
            || parser.isSet(QStringLiteral("tab-title")) || parser.isSet(QStringLiteral("ssh-project")) || parser.isSet(QStringLiteral("wsl-project"))
            || parser.isSet(QStringLiteral("container-project")) || parser.isSet(QStringLiteral("remote-workdir"))) {
            return i18n("Automation queries cannot be combined with terminal launch options.");
        }
    }

    if (parser.isSet(QStringLiteral("preset")) && parser.value(QStringLiteral("preset")).isEmpty()) {
        return i18n("--preset requires a preset name.");
    }

    const bool split{parser.isSet(QStringLiteral("split"))};
    const bool target{parser.isSet(QStringLiteral("target"))};

    if (split && !target) {
        return i18n("--split requires --target.");
    }

    if (target && !split && clippingActions == 0) {
        return i18n("--target requires --split.");
    }

    if (split) {
        if (!splitEdge(parser.value(QStringLiteral("split")))) {
            return i18n("Unknown split direction: %1.", parser.value(QStringLiteral("split")));
        }

        if (QUuid::fromString(parser.value(QStringLiteral("target"))).isNull()) {
            return i18n("--target requires a valid session ID.");
        }

        if (parser.isSet(QStringLiteral("new-tab")) || parser.isSet(QStringLiteral("fullscreen")) || parser.isSet(QStringLiteral("tab-title"))) {
            return i18n("--split cannot be combined with --new-tab, --fullscreen, or --tab-title.");
        }
    }

    return {};
}

void addInstalledQmlImportPath()
{
    const QString installPath{QStringLiteral(KWI_QML_IMPORT_DIR)};
    if (installPath.isEmpty() || !QDir(installPath).exists()) {
        return;
    }

    const QByteArray existing{qgetenv("QML_IMPORT_PATH")};
    const auto paths = QString::fromLocal8Bit(existing).split(QDir::listSeparator(), Qt::SkipEmptyParts);
    if (paths.contains(QDir::cleanPath(installPath))) {
        return;
    }

    QByteArray updated{QDir::toNativeSeparators(installPath).toLocal8Bit()};
    if (!existing.isEmpty()) {
        updated += QDir::listSeparator().toLatin1();
        updated += existing;
    }
    qputenv("QML_IMPORT_PATH", updated);
}

[[nodiscard]] Kwi::LaunchOptions launchOptions(const QCommandLineParser &parser, const QString &callerDirectory)
{
    Kwi::LaunchOptions options{};

    auto command = parser.positionalArguments();

    if (!command.isEmpty()) {
        options.launch.command = std::move(command);
    }

    const QString directory{parser.value(QStringLiteral("workdir"))};

    if (!directory.isEmpty()) {
        options.launch.directory = QDir(callerDirectory).absoluteFilePath(directory);
    }

    options.launch.contextDirectory = callerDirectory;
    options.presetName = parser.value(QStringLiteral("preset"));
    if(parser.isSet(QStringLiteral("remote-workdir"))){
        const auto directory=parser.value(QStringLiteral("remote-workdir"));
        if(parser.isSet(QStringLiteral("ssh-project")))
            options.launch.command=Kwi::WorkflowStore::remoteProjectCommand(parser.value(QStringLiteral("ssh-project")),directory);
        else if(parser.isSet(QStringLiteral("wsl-project")))
            options.launch.command=Kwi::WorkflowStore::wslProjectCommand(parser.value(QStringLiteral("wsl-project")),directory);
        else
            options.launch.command=Kwi::WorkflowStore::containerProjectCommand(parser.value(QStringLiteral("container-runtime")),
                parser.value(QStringLiteral("container-context")),parser.value(QStringLiteral("container-project")),directory);
        options.launch.container=QString{};
        options.presetName=Kwi::TerminalPresets::builtinPresetName();
        options.hold=true;
    }
    options.title = parser.value(QStringLiteral("tab-title"));
    options.hold = options.hold || parser.isSet(QStringLiteral("hold"));
    options.newTab = parser.isSet(QStringLiteral("new-tab"));
    options.fullscreen = parser.isSet(QStringLiteral("fullscreen"));
    options.quickTerminal = parser.isSet(QStringLiteral("summon"));
    options.splitEdge = splitEdge(parser.value(QStringLiteral("split")));
    options.targetId = QUuid::fromString(parser.value(QStringLiteral("target")));

    return options;
}

void writeJson(const QJsonObject &object)
{
    const auto bytes = QJsonDocument{object}.toJson(QJsonDocument::Compact);
    std::fwrite(bytes.constData(), 1, static_cast<size_t>(bytes.size()), stdout);
    std::fputc('\n', stdout);
    std::fflush(stdout);
}

#if !defined(Q_OS_WIN) && !defined(Q_OS_MACOS)
QVariantList decodeSessionRows(const QVariant &value)
{
    if (value.metaType().id() == qMetaTypeId<QDBusArgument>()) {
        return qdbus_cast<QVariantList>(value.value<QDBusArgument>());
    }
    return value.toList();
}

QVariantMap decodeSessionRow(const QVariant &value)
{
    if (value.metaType().id() == qMetaTypeId<QDBusArgument>()) {
        return qdbus_cast<QVariantMap>(value.value<QDBusArgument>());
    }
    return value.toMap();
}

QJsonObject sessionSnapshotJson(quint64 revision, const QVariantList &rows)
{
    QJsonArray sessions;
    for (const auto &row : rows) {
        sessions.append(QJsonObject::fromVariantMap(decodeSessionRow(row)));
    }
    return {{QStringLiteral("schemaVersion"), 1},
            {QStringLiteral("eventType"), QStringLiteral("sessionSnapshotChanged")},
            {QStringLiteral("revision"), static_cast<qint64>(revision)},
            {QStringLiteral("sessions"), sessions}};
}

class SessionChangeReceiver final : public QObject
{
    Q_OBJECT

public:
    void arm(quint64 revision)
    {
        m_revision = revision;
        m_armed = true;
        QList<QVariantMap> pending;
        pending.swap(m_pending);
        for (const auto &event : pending) {
            deliver(event);
        }
    }

public Q_SLOTS:
    void capture(QVariantMap event)
    {
        if (m_armed) {
            deliver(event);
        } else {
            m_pending.append(std::move(event));
        }
    }

private:
    void deliver(const QVariantMap &event)
    {
        const auto revision = event.value(QStringLiteral("revision")).toULongLong();
        if (revision <= m_revision) {
            return;
        }
        m_revision = revision;
        writeJson(sessionSnapshotJson(revision, decodeSessionRows(event.value(QStringLiteral("sessions")))));
    }

    quint64 m_revision{0};
    bool m_armed{false};
    QList<QVariantMap> m_pending;
};
#endif

int runAutomationQuery(const QCommandLineParser &parser)
{
    QString clippingOperation;
    if (parser.isSet(QStringLiteral("add-workgroup-clipping")) || parser.isSet(QStringLiteral("workgroup-review-add-clipping")))
        clippingOperation = QStringLiteral("addClipping");
    else if (parser.isSet(QStringLiteral("delete-workgroup-clipping"))) clippingOperation = QStringLiteral("deleteClipping");
    else if (parser.isSet(QStringLiteral("workgroup-review-delete-clipping"))) clippingOperation = QStringLiteral("deleteClipping");
    else if (parser.isSet(QStringLiteral("archive-workgroup-clippings"))) clippingOperation = QStringLiteral("archiveClippings");
    const auto sessionId = parser.value(QStringLiteral("target")).isEmpty()
        ? qEnvironmentVariable("KWI_SESSION_ID") : parser.value(QStringLiteral("target"));
    const auto type = clippingOperation == QLatin1String("addClipping") && parser.value(QStringLiteral("clipping-type")).isEmpty()
        ? QStringLiteral("Note") : parser.value(QStringLiteral("clipping-type"));
    const auto title = parser.value(QStringLiteral("clipping-title"));
    const auto detail = parser.value(QStringLiteral("clipping-detail"));
    const auto clippingId = parser.isSet(QStringLiteral("workgroup-review-delete-clipping"))
        ? parser.value(QStringLiteral("workgroup-review-delete-clipping")) : parser.value(QStringLiteral("delete-workgroup-clipping"));
#if defined(Q_OS_WIN) || defined(Q_OS_MACOS)
    Kwi::NativeActivation client;
    if (parser.isSet(QStringLiteral("watch-sessions"))) {
        if (client.prepare() == Kwi::NativeActivation::Role::Secondary) {
            QLocalSocket socket;
            if (const auto snapshot = client.subscribeAutomationSessions(socket)) {
                writeJson(*snapshot);
                while (socket.state() == QLocalSocket::ConnectedState) {
                    if (!socket.canReadLine() && !socket.waitForReadyRead(-1)) {
                        break;
                    }
                    const auto line = socket.readLine(1024 * 1024 + 1);
                    if (line.size() > 1024 * 1024 || !line.endsWith('\n')) {
                        return 1;
                    }
                    const auto frame = QJsonDocument::fromJson(line).object();
                    const auto event = frame.value(QStringLiteral("event"));
                    if (frame.value(QStringLiteral("version")).toInt() != 2 || frame.value(QStringLiteral("type")).toString() != QLatin1String("event")
                        || !event.isObject()) {
                        return 1;
                    }
                    writeJson(event.toObject());
                }
                return 0;
            }
        }
        writeJson({{QStringLiteral("schemaVersion"), 1},
                   {QStringLiteral("ok"), false},
                   {QStringLiteral("code"), QStringLiteral("service_unavailable")},
                   {QStringLiteral("message"), QStringLiteral("No running kwiNG automation service is available.")}});
        return 1;
    }
    const auto operation = !clippingOperation.isEmpty() ? clippingOperation
        : parser.isSet(QStringLiteral("list-sessions")) ? QStringLiteral("listSessions") : QStringLiteral("focusSession");
    if (client.prepare() == Kwi::NativeActivation::Role::Secondary) {
        const auto target = clippingOperation.isEmpty() ? parser.value(QStringLiteral("focus-session")) : sessionId;
        if (const auto result = client.forwardAutomation(operation, target, type, title, detail, clippingId)) {
            writeJson(*result);
            return result->value(QStringLiteral("ok")).toBool() ? 0 : 1;
        }
    }
    writeJson({{QStringLiteral("schemaVersion"), 1},
               {QStringLiteral("ok"), false},
               {QStringLiteral("code"), QStringLiteral("service_unavailable")},
               {QStringLiteral("message"), QStringLiteral("No running kwiNG automation service is available.")}});
    return 1;
#else
    QDBusInterface automation{QStringLiteral("io.github.snapetech_org.kwing"),
                              QStringLiteral("/io/github/snapetech_org/kwing/Automation"),
                              QStringLiteral("io.github.snapetech_org.kwing.Automation1")};
    if (!clippingOperation.isEmpty()) {
        const QDBusReply<QVariantMap> reply{automation.call(QStringLiteral("WorkgroupClippingAction"), clippingOperation,
                                                            sessionId, type, title, detail, clippingId)};
        if (!reply.isValid()) {
            writeJson({{QStringLiteral("schemaVersion"), 1}, {QStringLiteral("ok"), false},
                       {QStringLiteral("code"), QStringLiteral("service_unavailable")},
                       {QStringLiteral("message"), reply.error().message()}});
            return 1;
        }
        writeJson(QJsonObject::fromVariantMap(reply.value()));
        return reply.value().value(QStringLiteral("ok")).toBool() ? 0 : 1;
    }
    if (parser.isSet(QStringLiteral("watch-sessions"))) {
        const auto service = QStringLiteral("io.github.snapetech_org.kwing");
        const auto path = QStringLiteral("/io/github/snapetech_org/kwing/Automation");
        const auto interface = QStringLiteral("io.github.snapetech_org.kwing.Automation1");
        SessionChangeReceiver receiver;
        auto bus = QDBusConnection::sessionBus();
        if (!bus.connect(service, path, interface, QStringLiteral("SessionsChanged"), &receiver, SLOT(capture(QVariantMap)))) {
            writeJson({{QStringLiteral("schemaVersion"), 1},
                       {QStringLiteral("ok"), false},
                       {QStringLiteral("code"), QStringLiteral("service_unavailable")},
                       {QStringLiteral("message"), bus.lastError().message()}});
            return 1;
        }

        const QDBusReply<QVariantMap> snapshot{automation.call(QStringLiteral("GetSessionsSnapshot"))};
        const QDBusReply<QVariantList> legacy{automation.call(QStringLiteral("ListSessions"))};
        if (!snapshot.isValid() || !legacy.isValid()) {
            writeJson({{QStringLiteral("schemaVersion"), 1},
                       {QStringLiteral("ok"), false},
                       {QStringLiteral("code"), QStringLiteral("service_unavailable")},
                       {QStringLiteral("message"), snapshot.isValid() ? legacy.error().message() : snapshot.error().message()}});
            return 1;
        }

        const auto revision = snapshot.value().value(QStringLiteral("revision")).toULongLong();
        writeJson(sessionSnapshotJson(revision, legacy.value()));
        QEventLoop loop;
        receiver.arm(revision);
        return loop.exec();
    }
    if (parser.isSet(QStringLiteral("list-sessions"))) {
        QJsonArray sessions;
        qint64 revision = 0;
        const QDBusReply<QVariantMap> snapshot{automation.call(QStringLiteral("GetSessionsSnapshot"))};
        if (snapshot.isValid()) {
            revision = snapshot.value().value(QStringLiteral("revision")).toLongLong();
        }

        // The legacy method has a flat array-of-maps signature that Qt decodes
        // consistently. Keep using it for rows; the snapshot supplies revision.
        const QDBusReply<QVariantList> legacy{automation.call(QStringLiteral("ListSessions"))};
        if (!legacy.isValid()) {
            writeJson({{QStringLiteral("schemaVersion"), 1},
                       {QStringLiteral("ok"), false},
                       {QStringLiteral("code"), QStringLiteral("service_unavailable")},
                       {QStringLiteral("message"), legacy.error().message()}});
            return 1;
        }
        for (const auto &entry : legacy.value()) {
            sessions.append(QJsonObject::fromVariantMap(qdbus_cast<QVariantMap>(entry)));
        }

        writeJson({{QStringLiteral("schemaVersion"), 1},
                   {QStringLiteral("ok"), true},
                   {QStringLiteral("revision"), revision},
                   {QStringLiteral("sessions"), sessions}});
        return 0;
    }

    const auto requestedId = parser.value(QStringLiteral("focus-session"));
    const QUuid parsedId{requestedId};
    if (parsedId.isNull()) {
        writeJson({{QStringLiteral("schemaVersion"), 1},
                   {QStringLiteral("ok"), false},
                   {QStringLiteral("code"), QStringLiteral("invalid_id")},
                   {QStringLiteral("sessionId"), QString{}}});
        return 1;
    }
    const auto stableId = parsedId.toString(QUuid::WithoutBraces);
    const QDBusReply<QVariantMap> reply{automation.call(QStringLiteral("FocusSessionResult"), stableId)};
    if (reply.isValid()) {
        writeJson(QJsonObject::fromVariantMap(reply.value()));
        return reply.value().value(QStringLiteral("ok")).toBool() ? 0 : 1;
    }

    // Preserve the versioned CLI contract when it talks to an older running instance.
    const QDBusReply<bool> legacy{automation.call(QStringLiteral("FocusSession"), stableId)};
    if (!legacy.isValid()) {
        writeJson({{QStringLiteral("schemaVersion"), 1},
                   {QStringLiteral("ok"), false},
                   {QStringLiteral("code"), QStringLiteral("service_unavailable")},
                   {QStringLiteral("message"), legacy.error().message()}});
        return 1;
    }

    const bool focused = legacy.value();
    writeJson(
        {{QStringLiteral("schemaVersion"), 1},
         {QStringLiteral("ok"), focused},
         {QStringLiteral("code"), focused ? QStringLiteral("focused") : QStringLiteral("unavailable")},
         {QStringLiteral("sessionId"), stableId},
         {QStringLiteral("paneSelected"), focused},
         {QStringLiteral("windowActivationRequested"), focused},
         {QStringLiteral("message"),
          focused ? QStringLiteral("Pane selected; window activation requested.") : QStringLiteral("Pane is unavailable, private, or no longer exists.")}});
    return focused ? 0 : 1;
#endif
}

[[nodiscard]] KAboutData applicationAboutData()
{
    KAboutData about{QStringLiteral(KWI_EXECUTABLE),
                     QStringLiteral(KWI_DISPLAY_NAME),
                     QStringLiteral(KWI_VERSION_STRING),
                     i18n("SnapeTech’s terminal for desktop workflows"),
                     KAboutLicense::GPL_V2,
                     i18n("© 2026 Kwi contributors and SnapeTech contributors")};
    about.addLicense(KAboutLicense::GPL_V3);
    about.addLicenseTextFile(QStringLiteral(":/kwi/licenses/LicenseRef-KDE-Accepted-GPL.txt"));
    about.addComponent(i18n("Ghostty"), {}, QStringLiteral(KWI_GHOSTTY_VERSION), QStringLiteral("https://ghostty.org"), KAboutLicense::MIT);
    about.setTranslator(i18nc("NAME OF TRANSLATORS", "Your names"), i18nc("EMAIL OF TRANSLATORS", "Your emails"));
    about.setOrganizationDomain(QByteArrayLiteral(KWI_ORGANIZATION_DOMAIN));
    about.setDesktopFileName(QStringLiteral(KWI_APP_ID));
    const QString projectUrl{QStringLiteral("https://github.com/snapetech-org/kwiNG")};
    about.setHomepage(projectUrl);
    about.setBugAddress((projectUrl + QStringLiteral("/issues")).toUtf8());
    about.setUrl(KAboutData::VCSBrowser, projectUrl);
    about.setUrl(KAboutData::Contribute, projectUrl + QStringLiteral("#contributing"));
    about.addCredit(i18n("SnapeTech contributors"), i18n("kwiNG development and maintenance"), {}, projectUrl);
    return about;
}

void setupCommandLineParser(KAboutData &about, QCommandLineParser &parser)
{
    about.setupCommandLine(&parser);
    parser.setApplicationDescription(about.shortDescription());
    parser.setOptionsAfterPositionalArgumentsMode(QCommandLineParser::ParseAsPositionalArguments);
    parser.addOption({QStringLiteral("workdir"), i18n("Start in this directory."), i18nc("@info:shell command-line argument", "directory")});
    parser.addOption(
        {QStringLiteral("ssh-project"), i18n("Open an explicitly selected SSH project using the installed OpenSSH client."), QStringLiteral("destination")});
    parser.addOption({QStringLiteral("wsl-project"), i18n("Open a reviewed WSL distribution project (Windows only)."), QStringLiteral("distribution")});
    parser.addOption({QStringLiteral("container-project"), i18n("Open a reviewed running container by exact hexadecimal ID."), QStringLiteral("id")});
    parser.addOption({QStringLiteral("container-runtime"), i18n("Explicit container runtime: docker or podman."), QStringLiteral("runtime")});
    parser.addOption({QStringLiteral("container-context"),
                      i18n("Explicit Docker context or Podman connection (local on Linux for local Podman)."),
                      QStringLiteral("context")});
    parser.addOption(
        {QStringLiteral("remote-workdir"), i18n("Absolute POSIX directory for a reviewed SSH, WSL or container project."), QStringLiteral("directory")});
    parser.addOption({QStringLiteral("preset"), i18n("Start with this terminal preset."), i18nc("@info:shell command-line argument", "name")});
    parser.addOption({{QStringLiteral("hold"), QStringLiteral("noclose")}, i18n("Keep the terminal open after its command exits.")});
    parser.addOption({QStringLiteral("new-tab"), i18n("Open a tab in the most recently active window.")});
    parser.addOption({QStringLiteral("summon"), i18n("Show or minimize a dedicated quick terminal window without restarting its sessions.")});
    parser.addOption({QStringLiteral("fullscreen"), i18n("Open the window in full screen.")});
    parser.addOption({QStringLiteral("split"),
                      i18n("Split the target pane (%1).", QStringLiteral("right, below, left, above")),
                      i18nc("@info:shell command-line argument", "direction")});
    parser.addOption({QStringLiteral("target"),
                      i18n("Target the pane identified by %1.", QStringLiteral("KWI_SESSION_ID")),
                      i18nc("@info:shell command-line argument", "id")});
    parser.addOption({QStringLiteral("list-sessions"), i18n("Print a versioned JSON snapshot of public panes and exit.")});
    parser.addOption({QStringLiteral("watch-sessions"), i18n("Print the current public panes and stream changes as JSON lines.")});
    parser.addOption({QStringLiteral("focus-session"),
                      i18n("Focus a pane by session ID and print the versioned JSON result."),
                      i18nc("@info:shell command-line argument", "id")});
    parser.addOption({QStringLiteral("add-workgroup-clipping"), i18n("Add a clipping to the active Workgroup for the target pane.")});
    parser.addOption({QStringLiteral("delete-workgroup-clipping"),
                      i18n("Delete a live Workgroup clipping by ID."), i18nc("@info:shell command-line argument", "id")});
    parser.addOption({QStringLiteral("workgroup-review-add-clipping"),
                      i18n("Add a clipping from a Code Review session without allowing a different target pane.")});
    parser.addOption({QStringLiteral("workgroup-review-delete-clipping"),
                      i18n("Delete a clipping from a Code Review session without allowing a different target pane."),
                      i18nc("@info:shell command-line argument", "id")});
    parser.addOption({QStringLiteral("archive-workgroup-clippings"), i18n("Archive and clear the live Workgroup clipping list.")});
    parser.addOption({QStringLiteral("clipping-type"), i18n("Set the clipping type for --add-workgroup-clipping (defaults to Note)."), QStringLiteral("type")});
    parser.addOption({QStringLiteral("clipping-title"), i18n("Set the title for --add-workgroup-clipping."), QStringLiteral("title")});
    parser.addOption({QStringLiteral("clipping-detail"), i18n("Set the body for --add-workgroup-clipping."), QStringLiteral("text")});
    parser.addOption(
        {{QStringLiteral("T"), QStringLiteral("tab-title")}, i18n("Set the initial tab title."), i18nc("@info:shell command-line argument", "title")});
    parser.addOption({{QStringLiteral("e"), QStringLiteral("execute")}, i18n("Run the specified program.")});
    parser.addPositionalArgument(i18nc("@info:shell command-line argument", "program"),
                                 i18n("Optional program and its arguments."),
                                 i18nc("@info:shell command-line syntax", "[program [arguments…]]"));
}

[[nodiscard]] bool isHeadlessInformationRequest(int argc, char **argv)
{
    if (argc != 2) {
        return false;
    }

    const QString argument{QString::fromLocal8Bit(argv[1])};
    return argument == QLatin1String("--help") || argument == QLatin1String("--help-all") || argument == QLatin1String("-h")
        || argument == QLatin1String("--version") || argument == QLatin1String("-v") || argument == QLatin1String("--author")
        || argument == QLatin1String("--license");
}

int runHeadlessInformationRequest(int argc, char **argv)
{
    QCoreApplication app{argc, argv};
    QCoreApplication::setApplicationName(QStringLiteral(KWI_EXECUTABLE));
    QCoreApplication::setOrganizationDomain(QStringLiteral(KWI_ORGANIZATION_DOMAIN));
    KLocalizedString::setApplicationDomain("kwi");

    KAboutData about{applicationAboutData()};
    KAboutData::setApplicationData(about);
    QCommandLineParser parser{};
    setupCommandLineParser(about, parser);
    parser.process(app);
    about.processCommandLine(&parser);
    return 0;
}
}

int main(int argc, char **argv)
{
    if (argc > 1 && std::strcmp(argv[1], "--kwing-internal-ssh-proxy") == 0) {
        QCoreApplication app{argc, argv};
        return Kwi::SshProxyHelper::run(app.arguments());
    }
    if (isHeadlessInformationRequest(argc, argv)) {
        return runHeadlessInformationRequest(argc, argv);
    }

    QElapsedTimer startupTimer;
    startupTimer.start();
    const bool startupTracing{Kwi::StartupTrace::enabled()};
    const auto traceStartup = [&](const char *phase) {
        if (!startupTracing) {
            return;
        }
        Kwi::StartupTrace::elapsed(phase, startupTimer.nsecsElapsed());
    };
    traceStartup("process-entry");

    // Qt Quick sizes each window's texture atlas after the window, but kwi only puts small icons into it.
    // Qt reads the variables whenever it creates a window, so they stay set.
    // Hardcode the size until Qt has a better solution (QTBUG-150581).
    qputenv("QSG_ATLAS_WIDTH", "512");
    qputenv("QSG_ATLAS_HEIGHT", "512");

#ifdef Q_OS_MACOS
    // The terminal protocol and tmux both require physical Control. Standard
    // Qt editing shortcuts in text fields still use Command.
    QCoreApplication::setAttribute(Qt::AA_MacDontSwapCtrlAndMeta);
#endif
    QQuickWindow::setDefaultAlphaBuffer(true);
    traceStartup("quick-defaults");
#ifdef KWI_EMBEDDED_CLOUD_WEB
    QtWebEngineQuick::initialize();
    traceStartup("web-engine");
#endif
    QApplication app{argc, argv};
    traceStartup("qapplication");
    addInstalledQmlImportPath();
    KirigamiAppDefaults::apply(&app);
    QCoreApplication::setApplicationName(QStringLiteral(KWI_EXECUTABLE));
    QCoreApplication::setOrganizationDomain(QStringLiteral(KWI_ORGANIZATION_DOMAIN));
    QGuiApplication::setDesktopFileName(QStringLiteral(KWI_APP_ID));

    const KConfigGroup appearance{KSharedConfig::openConfig(), QStringLiteral("UiSettings")};
    if (!appearance.hasKey("ColorScheme")) {
        KColorSchemeManager::instance()->activateSchemeId(QStringLiteral("Chocula"));
    }
    traceStartup("kde-defaults-and-scheme");

    Kwi::DesktopIntegration::initializeApplicationIcon();
    KLocalizedString::setApplicationDomain("kwi");

    KAboutData about{applicationAboutData()};
    KAboutData::setApplicationData(about);

    QCommandLineParser parser{};
    setupCommandLineParser(about, parser);

    // Handle help/version before forwarding to a running instance.
    parser.process(app);
    about.processCommandLine(&parser);
    traceStartup("command-line-ready");
    const QString error{commandLineError(parser)};

    if (!error.isEmpty()) {
        QCommandLineParser::showMessageAndExit(QCommandLineParser::MessageType::Error, error + QLatin1Char{'\n'}, 2);
    }

    if (parser.isSet(QStringLiteral("list-sessions")) || parser.isSet(QStringLiteral("focus-session")) || parser.isSet(QStringLiteral("watch-sessions"))
        || parser.isSet(QStringLiteral("add-workgroup-clipping")) || parser.isSet(QStringLiteral("delete-workgroup-clipping"))
        || parser.isSet(QStringLiteral("workgroup-review-add-clipping")) || parser.isSet(QStringLiteral("workgroup-review-delete-clipping"))
        || parser.isSet(QStringLiteral("archive-workgroup-clippings"))) {
        return runAutomationQuery(parser);
    }

    auto initialOptions = launchOptions(parser, QDir::currentPath());
    initialOptions.startup = true;
#if defined(Q_OS_WIN) || defined(Q_OS_MACOS)
    Kwi::NativeActivation service;
    const auto role=service.prepare();
    if(role==Kwi::NativeActivation::Role::Secondary)return service.forward(app.arguments(),QDir::currentPath());
    if(role==Kwi::NativeActivation::Role::Unavailable)return 1;
#else
    KDBusService service{KDBusService::Unique | KDBusService::NoExitOnFailure};
#endif
    traceStartup("activation-service-ready");

    QElapsedTimer startupPhase;
    if (startupTracing) {
        startupPhase.start();
    }
    Kwi::TerminalSettings settings{};
    if (startupTracing) {
        Kwi::StartupTrace::duration("terminal-settings-ready", startupPhase.nsecsElapsed());
        startupPhase.restart();
    }
    Kwi::TerminalPresets presets{&settings};
    if (startupTracing) {
        Kwi::StartupTrace::duration("terminal-presets-ready", startupPhase.nsecsElapsed());
        startupPhase.restart();
    }
    Kwi::TerminalPaletteModel palettes{&settings};
    if (startupTracing) {
        Kwi::StartupTrace::duration("terminal-palettes-ready", startupPhase.nsecsElapsed());
        startupPhase.restart();
    }
    Kwi::WindowManager windows{&settings, &presets, &palettes};
    if (startupTracing) {
        Kwi::StartupTrace::duration("window-manager-constructed", startupPhase.nsecsElapsed());
    }
    traceStartup("window-manager-ready");

    const auto handleActivation=[&](const QStringList &arguments,const QString &directory) {
        if(!parser.parse(arguments)||!commandLineError(parser).isEmpty())return 2;
        const QString cwd{directory.isEmpty()?QDir::homePath():directory};
        auto options=launchOptions(parser,cwd);
        if(!options.splitEdge)options.newTab=options.newTab||settings.openNewInstancesInTabs();
        return windows.launch(options)?0:1;
    };
#if defined(Q_OS_WIN) || defined(Q_OS_MACOS)
    service.setHandler(handleActivation);
#else
    QObject::connect(&service,&KDBusService::activateRequested,&windows,
        [&](const QStringList &arguments,const QString &directory){service.setExitValue(handleActivation(arguments,directory));},
        Qt::DirectConnection);
#endif

    auto *initialWindow = windows.launch(initialOptions);
    if (!initialWindow) {
        return 1;
    }
    traceStartup("initial-window-and-session-ready");

    const QByteArray promptTraceSetting{qgetenv("KWI_FIRST_PROMPT_TRACE")};
    const bool promptTracing{startupTracing && !promptTraceSetting.isEmpty() && promptTraceSetting != "0"};
    if (promptTracing) {
        auto *model = windows.sessions(initialWindow);
        auto *session = model ? model->currentSession() : nullptr;
        if (session) {
            struct PromptTraceState {
                const QByteArray promptMarker{"KWI_FIRST_PROMPT_READY>"};
                const QByteArray inputResponseMarker{"KWI_FIRST_INPUT_OK"};
                QByteArray pendingPromptOutput;
                QByteArray pendingInputOutput;
                QElapsedTimer timer;
                bool promptObserved{false};
                bool frameLogged{false};
                bool inputResponseLogged{false};
            };
            const auto promptState{std::make_shared<PromptTraceState>()};
            QObject::connect(session, &Kwi::Session::outputChunkReceived, &app, [promptState, &traceStartup, initialWindow](const QByteArray &bytes) {
                if (!promptState->promptObserved) {
                    promptState->pendingPromptOutput.append(bytes);
                    if (promptState->pendingPromptOutput.contains(promptState->promptMarker)) {
                        promptState->promptObserved = true;
                        promptState->timer.start();
                        traceStartup("first-prompt");
                        const auto promptWallTimeUs{
                            std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::system_clock::now().time_since_epoch()).count()};
                        Kwi::StartupTrace::timestamp("first-prompt", static_cast<qint64>(promptWallTimeUs));
                        // Make the next-frame measurement independent of unrelated future invalidations.
                        initialWindow->update();
                    } else if (promptState->pendingPromptOutput.size() >= promptState->promptMarker.size()) {
                        promptState->pendingPromptOutput.remove(
                            0, promptState->pendingPromptOutput.size() - promptState->promptMarker.size() + 1);
                    }
                }
                if (promptState->promptObserved && !promptState->inputResponseLogged) {
                    promptState->pendingInputOutput.append(bytes);
                    if (promptState->pendingInputOutput.contains(promptState->inputResponseMarker)) {
                        promptState->inputResponseLogged = true;
                        traceStartup("first-input-response");
                        Kwi::StartupTrace::duration("first-prompt-to-input-response", promptState->timer.nsecsElapsed());
                    } else if (promptState->pendingInputOutput.size() >= promptState->inputResponseMarker.size()) {
                        promptState->pendingInputOutput.remove(
                            0, promptState->pendingInputOutput.size() - promptState->inputResponseMarker.size() + 1);
                    }
                }
            });
            QObject::connect(initialWindow, &QQuickWindow::frameSwapped, &app, [promptState] {
                if (!promptState->promptObserved || promptState->frameLogged) {
                    return;
                }
                promptState->frameLogged = true;
                Kwi::StartupTrace::duration("first-prompt-to-frame", promptState->timer.nsecsElapsed());
            });
        }
    }

    bool firstFrameLogged{false};
    if (startupTracing) {
        for (auto *window : QGuiApplication::allWindows()) {
            auto *quickWindow{qobject_cast<QQuickWindow *>(window)};
            if (!quickWindow) {
                continue;
            }
            QObject::connect(quickWindow, &QQuickWindow::frameSwapped, &app, [&]() {
                if (firstFrameLogged) {
                    return;
                }
                firstFrameLogged = true;
                traceStartup("first-frame");
            }, Qt::SingleShotConnection);
        }
    }

    Kwi::TerminalAutomation automation{windows};
#if defined(Q_OS_WIN) || defined(Q_OS_MACOS)
    service.setAutomationHandler([&automation](const QString &operation, const QString &sessionId, const QString &type,
                                                const QString &title, const QString &detail, const QString &clippingId) {
        if (operation == QLatin1String("getCapabilities")) {
            auto result = automation.GetCapabilities();
            result.insert(QStringLiteral("transport"), QStringLiteral("per-user native activation"));
            return QJsonObject::fromVariantMap(result);
        }
        if (operation == QLatin1String("listSessions")) {
            auto result = automation.GetSessionsSnapshot();
            result.remove(QStringLiteral("privatePanes"));
            result.insert(QStringLiteral("ok"), true);
            return QJsonObject::fromVariantMap(result);
        }
        if (operation == QLatin1String("subscribeSessions")) {
            auto result = automation.GetSessionsSnapshot();
            result.remove(QStringLiteral("privatePanes"));
            result.insert(QStringLiteral("eventType"), QStringLiteral("sessionSnapshotChanged"));
            return QJsonObject::fromVariantMap(result);
        }
        if (operation == QLatin1String("focusSession")) {
            return QJsonObject::fromVariantMap(automation.FocusSessionResult(sessionId));
        }
        if (operation == QLatin1String("addClipping") || operation == QLatin1String("deleteClipping")
            || operation == QLatin1String("archiveClippings")) {
            return QJsonObject::fromVariantMap(automation.WorkgroupClippingAction(operation, sessionId, type, title, detail, clippingId));
        }
        return QJsonObject{{QStringLiteral("schemaVersion"), 1},
                           {QStringLiteral("ok"), false},
                           {QStringLiteral("code"), QStringLiteral("invalid_operation")}};
    });
    QObject::connect(&automation, &Kwi::TerminalAutomation::SessionsChanged, &service, [&service](const QVariantMap &event) {
        service.publishAutomationEvent(QJsonObject::fromVariantMap(event));
    });
#else
    if (service.isRegistered()) {
        automation.exportOnSessionBus();
    }
#endif

    traceStartup("event-loop-start");
    return app.exec();
}

#if !defined(Q_OS_WIN) && !defined(Q_OS_MACOS)
#include "main.moc"
#endif
