// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "settings/ConfigSync_p.h"

#include <KConfig>
#include <KConfigGroup>
#include <QByteArray>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusReply>
#include <QDir>
#include <QFile>
#include <QIODevice>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QObject>
#include <QProcess>
#include <QProcessEnvironment>
#include <QScopeGuard>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QStringLiteral>
#include <QTemporaryDir>
#include <QTest>
#include <QUrl>
#include <QUuid>
#include <QVariantMap>
#include <memory>
#include <utility>

namespace
{
QByteArray readFile(const QString &path)
{
    QFile file{path};

    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
}

QStringList captureCommand(const QString &path, const QStringList &arguments = {})
{
    return QStringList{QStringLiteral("-e"),
                       QStringLiteral("/bin/sh"),
                       QStringLiteral("-c"),
                       QStringLiteral("output=$1; shift; printf '%s\\0' \"$PWD\" \"$@\" > \"$output\""),
                       QStringLiteral("capture"),
                       path}
    + arguments;
}

QByteArray capturedFields(const QString &directory, const QStringList &arguments = {})
{
    QByteArray result{directory.toUtf8()};
    result += '\0';

    for (const auto &argument : arguments) {
        result += argument.toUtf8();
        result += '\0';
    }

    return result;
}
}

class AutomationEventReceiver final : public QObject
{
    Q_OBJECT

public Q_SLOTS:
    void capture(QVariantMap event)
    {
        ++count;
        last = event;
    }

public:
    int count{0};
    QVariantMap last;
};

class LegacyAutomation final : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "io.github.snapetech_org.kwing.Automation1")

public:
    explicit LegacyAutomation(QString sessionId)
        : m_sessionId{std::move(sessionId)}
    {
    }

public Q_SLOTS:
    Q_SCRIPTABLE QVariantList ListSessions() const
    {
        return {QVariantMap{{QStringLiteral("sessionId"), m_sessionId},
                            {QStringLiteral("windowIndex"), 0},
                            {QStringLiteral("tabIndex"), 0},
                            {QStringLiteral("paneIndex"), 0},
                            {QStringLiteral("selected"), true}}};
    }

    Q_SCRIPTABLE bool FocusSession(const QString &sessionId) const
    {
        return sessionId == m_sessionId;
    }

private:
    QString m_sessionId;
};

class CliTest : public QObject
{
    Q_OBJECT

public:
    using QObject::QObject;

private Q_SLOTS:
    void init();
    void cleanup();
    void literalArgumentsAndWorkingDirectory();
    void forwardingAndCommandLineErrors();
    void invalidRemoteProjectOptions();
    void reviewClippingActionsCannotTargetOtherPanes();
    void invalidSplitOptions_data();
    void invalidSplitOptions();
    void splitWithoutInstance();
    void forwardsSplitRequests();

private:
    void prepare(QProcess &process);
    std::unique_ptr<QTemporaryDir> m_directory;
    QProcessEnvironment m_environment;
    QProcess m_primary;
};

void CliTest::init()
{
    m_directory = std::make_unique<QTemporaryDir>(QDir{QDir::tempPath()}.canonicalPath() + QStringLiteral("/clitest-XXXXXX"));
    QVERIFY(m_directory->isValid());
    m_environment = QProcessEnvironment::systemEnvironment();

    for (const auto *kind : {"CONFIG", "DATA", "CACHE", "STATE"}) {
        const QString name{QString::fromLatin1(kind)};
        const QString path{m_directory->filePath(name)};
        QVERIFY(QDir{}.mkpath(path));
        m_environment.insert(QStringLiteral("XDG_%1_HOME").arg(name), path);
    }

    const QString presetDirectory{m_directory->filePath(QStringLiteral("DATA/kwi/presets"))};
    QVERIFY(QDir{}.mkpath(presetDirectory));
    const QString presetFile{presetDirectory + QStringLiteral("/shell.preset")};
    KConfig preset{presetFile, KConfig::SimpleConfig};
    KConfigGroup general{&preset, QStringLiteral("General")};
    general.writeEntry("Format", QStringLiteral("KwiLaunchPreset"));
    general.writeEntry("Version", 1);
    general.writeEntry("Name", QStringLiteral("Test shell"));
    KConfigGroup launch{&preset, QStringLiteral("Launch")};
    launch.writeEntry("Command", QStringList{QStringLiteral("/bin/sh"), QStringLiteral("-i")});
    launch.writeEntry("Environment", QStringList{QStringLiteral("ENV="), QStringLiteral("BASH_ENV=")});
    QVERIFY(Kwi::syncConfig(preset));
    KConfig settings{m_directory->filePath(QStringLiteral("CONFIG/kwingterminalrc")), KConfig::SimpleConfig};
    KConfigGroup{&settings, QStringLiteral("Presets")}.writeEntry("DefaultPreset", QUrl::fromLocalFile(presetFile).toString());
    QVERIFY(Kwi::syncConfig(settings));

    m_environment.insert(QStringLiteral("SHELL"), QStringLiteral("/bin/sh"));
    m_environment.insert(QStringLiteral("ENV"), QString{});
    m_environment.insert(QStringLiteral("BASH_ENV"), QString{});
    m_environment.insert(QStringLiteral("KWI_SESSION_ID"), QStringLiteral("inherited-parent"));
    prepare(m_primary);
}

void CliTest::cleanup()
{
    if (m_primary.state() != QProcess::NotRunning) {
        m_primary.terminate();

        if (!m_primary.waitForFinished(5000)) {
            m_primary.kill();
            QVERIFY(m_primary.waitForFinished(5000));
            QFAIL("Kwi did not terminate.");
        }
    }
}

void CliTest::prepare(QProcess &process)
{
    process.setProgram(QStringLiteral(KWI_EXECUTABLE_PATH));
    process.setProcessEnvironment(m_environment);
    process.setWorkingDirectory(m_directory->path());
}

// The launched child receives literal arguments and the directory resolved from the caller's path.
void CliTest::literalArgumentsAndWorkingDirectory()
{
    const QString directory{m_directory->filePath(QStringLiteral("project with spaces"))};
    QVERIFY(QDir{}.mkpath(directory));
    const QString output{m_directory->filePath(QStringLiteral("literal-arguments"))};
    const QStringList arguments{QStringLiteral("--version"),
                                QStringLiteral("--hold"),
                                QStringLiteral("--new-tab"),
                                QStringLiteral("--split"),
                                QStringLiteral("--target"),
                                QStringLiteral("--tab-title"),
                                QStringLiteral("child title"),
                                QStringLiteral("--"),
                                QStringLiteral("-e"),
                                QString{},
                                QStringLiteral("日本語"),
                                QStringLiteral("argument with spaces"),
                                QStringLiteral("$(touch should-not-exist)"),
                                QStringLiteral("semi;colon")};
    m_primary.setArguments(QStringList{QStringLiteral("--workdir"), QStringLiteral("project with spaces")} + captureCommand(output, arguments));
    m_primary.start();
    QVERIFY2(m_primary.waitForFinished(10000), qPrintable(m_primary.errorString()));
    QCOMPARE(m_primary.exitStatus(), QProcess::NormalExit);
    QCOMPARE(m_primary.exitCode(), 0);
    QCOMPARE(readFile(output), capturedFields(directory, arguments));
    QVERIFY(!QFile::exists(QDir{directory}.filePath(QStringLiteral("should-not-exist"))));
}

// A second invocation forwards its command and directory while handling help and invalid arguments locally.
void CliTest::forwardingAndCommandLineErrors()
{
    const QString firstOutput{m_directory->filePath(QStringLiteral("first-command"))};
    m_primary.setArguments(QStringList{QStringLiteral("--hold")} + captureCommand(firstOutput, {QStringLiteral("first")}));
    m_primary.start();
    QTRY_COMPARE(readFile(firstOutput), capturedFields(m_directory->path(), {QStringLiteral("first")}));
    QCOMPARE(m_primary.state(), QProcess::Running);

    const QString callerDirectory{m_directory->filePath(QStringLiteral("second caller"))};
    QVERIFY(QDir{}.mkpath(callerDirectory));
    const QString nextOutput{m_directory->filePath(QStringLiteral("forwarded-command"))};
    QProcess forwarded;
    prepare(forwarded);
    forwarded.setWorkingDirectory(callerDirectory);
    forwarded.setArguments(QStringList{QStringLiteral("--new-tab"), QStringLiteral("--hold")} + captureCommand(nextOutput, {QStringLiteral("forwarded")}));
    forwarded.start();
    QVERIFY2(forwarded.waitForFinished(10000), qPrintable(forwarded.errorString()));
    QCOMPARE(forwarded.exitStatus(), QProcess::NormalExit);
    QCOMPARE(forwarded.exitCode(), 0);
    QTRY_COMPARE(readFile(nextOutput), capturedFields(callerDirectory, {QStringLiteral("forwarded")}));
    QCOMPARE(m_primary.state(), QProcess::Running);

    for (const auto &arguments : {QStringList{QStringLiteral("--help")},
                                  QStringList{QStringLiteral("--help-all")},
                                  QStringList{QStringLiteral("-h")},
                                  QStringList{QStringLiteral("--version")},
                                  QStringList{QStringLiteral("-v")},
                                  QStringList{QStringLiteral("--author")},
                                  QStringList{QStringLiteral("--license")},
                                  QStringList{QStringLiteral("-e")},
                                  QStringList{QStringLiteral("--preset"), QString{}}}) {
        const bool informational{arguments.first() == QStringLiteral("--help") || arguments.first() == QStringLiteral("--help-all")
                                 || arguments.first() == QStringLiteral("-h") || arguments.first() == QStringLiteral("--version")
                                 || arguments.first() == QStringLiteral("-v") || arguments.first() == QStringLiteral("--author")
                                 || arguments.first() == QStringLiteral("--license")};
        QProcess command;
        prepare(command);
        auto environment = m_environment;
        environment.remove(QStringLiteral("QT_LOGGING_TO_CONSOLE"));
        environment.remove(QStringLiteral("QT_FORCE_STDERR_LOGGING"));
        environment.remove(QStringLiteral("QT_ASSUME_STDERR_HAS_CONSOLE"));
        if (informational) {
            environment.remove(QStringLiteral("DISPLAY"));
            environment.remove(QStringLiteral("WAYLAND_DISPLAY"));
            environment.remove(QStringLiteral("QT_QPA_PLATFORM"));
        }
        command.setProcessEnvironment(environment);
        command.setArguments(arguments);
        command.start();
        QVERIFY2(command.waitForFinished(10000), qPrintable(command.errorString()));
        QCOMPARE(command.exitStatus(), QProcess::NormalExit);
        QCOMPARE(command.exitCode(), informational ? 0 : 2);

        if (informational) {
            QVERIFY(!command.readAllStandardOutput().isEmpty());
        } else {
            const QByteArray errorOutput{command.readAllStandardError()};
            const QByteArray option{arguments.first().toUtf8() + ' '};
            QVERIFY2(errorOutput.contains(option), errorOutput.constData());
        }

        QCOMPARE(m_primary.state(), QProcess::Running);
    }
}

void CliTest::invalidRemoteProjectOptions()
{
    for(const QStringList &arguments:QList<QStringList>{
        {QStringLiteral("--ssh-project"),QStringLiteral("alias")},
        {QStringLiteral("--remote-workdir"),QStringLiteral("/project")},
        {QStringLiteral("--ssh-project=-oBad"),QStringLiteral("--remote-workdir"),QStringLiteral("/project")},
        {QStringLiteral("--ssh-project"),QStringLiteral("alias"),QStringLiteral("--remote-workdir"),QStringLiteral("relative")},
        {QStringLiteral("--ssh-project"),QStringLiteral("alias"),QStringLiteral("--remote-workdir"),QStringLiteral("/project"),QStringLiteral("--preset"),QStringLiteral("Test shell")},
        {QStringLiteral("--ssh-project"),QStringLiteral("alias"),QStringLiteral("--remote-workdir"),QStringLiteral("/project"),QStringLiteral("-e"),QStringLiteral("/bin/true")},
        {QStringLiteral("--wsl-project"),QStringLiteral("Ubuntu")},
        {QStringLiteral("--wsl-project"),QStringLiteral("Ubuntu"),QStringLiteral("--remote-workdir"),QStringLiteral("/project"),QStringLiteral("--ssh-project"),QStringLiteral("alias")},
        {QStringLiteral("--container-project"),QStringLiteral("0123456789ab"),QStringLiteral("--remote-workdir"),QStringLiteral("/project")},
        {QStringLiteral("--container-project"),QStringLiteral("--help"),QStringLiteral("--remote-workdir"),QStringLiteral("/project"),QStringLiteral("--container-runtime"),QStringLiteral("docker"),QStringLiteral("--container-context"),QStringLiteral("default")},
        {QStringLiteral("--container-project"),QStringLiteral("0123456789ab"),QStringLiteral("--remote-workdir"),QStringLiteral("/project"),QStringLiteral("--container-runtime"),QStringLiteral("docker"),QStringLiteral("--container-context=--host")}
    }){
        QProcess process;prepare(process);process.setArguments(arguments);process.start();
        QVERIFY(process.waitForFinished(10000));QCOMPARE(process.exitCode(),2);
    }
}

void CliTest::reviewClippingActionsCannotTargetOtherPanes()
{
    const auto target = QUuid::createUuid().toString(QUuid::WithoutBraces);
    const QList<QStringList> requests{
        {QStringLiteral("--workgroup-review-add-clipping"), QStringLiteral("--target"), target,
         QStringLiteral("--clipping-detail"), QStringLiteral("finding")},
        {QStringLiteral("--workgroup-review-delete-clipping"), QStringLiteral("finding-id"),
         QStringLiteral("--target"), target}};
    for (const auto &arguments : requests) {
        m_primary.setArguments(arguments);
        m_primary.start();
        QVERIFY2(m_primary.waitForFinished(10000), qPrintable(m_primary.errorString()));
        QCOMPARE(m_primary.exitCode(), 2);
        QVERIFY(!m_primary.readAllStandardError().isEmpty());
    }
}

void CliTest::invalidSplitOptions_data()
{
    QTest::addColumn<QStringList>("arguments");
    const QString target{QUuid::createUuid().toString(QUuid::WithoutBraces)};
    QTest::newRow("missing-target") << QStringList{QStringLiteral("--split"), QStringLiteral("right")};
    QTest::newRow("missing-direction") << QStringList{QStringLiteral("--target"), target};
    QTest::newRow("unknown-direction") << QStringList{QStringLiteral("--split"), QStringLiteral("diagonal"), QStringLiteral("--target"), target};
    QTest::newRow("empty-direction") << QStringList{QStringLiteral("--split"), QString{}, QStringLiteral("--target"), target};
    QTest::newRow("invalid-target") << QStringList{QStringLiteral("--split"),
                                                   QStringLiteral("right"),
                                                   QStringLiteral("--target"),
                                                   QStringLiteral("not-a-uuid")};
    QTest::newRow("empty-target") << QStringList{QStringLiteral("--split"), QStringLiteral("right"), QStringLiteral("--target"), QString{}};
    QTest::newRow("null-target") << QStringList{QStringLiteral("--split"), QStringLiteral("right"), QStringLiteral("--target"), QUuid{}.toString()};

    for (const auto *option : {"--new-tab", "--fullscreen", "--tab-title"}) {
        QStringList arguments{QStringLiteral("--split"), QStringLiteral("right"), QStringLiteral("--target"), target, QString::fromLatin1(option)};

        if (QByteArray{option} == "--tab-title") {
            arguments.append(QStringLiteral("Title"));
        }

        QTest::newRow(option) << arguments;
    }
}

// Invalid split options fail before launching a terminal command.
void CliTest::invalidSplitOptions()
{
    QFETCH(QStringList, arguments);
    const QString output{m_directory->filePath(QStringLiteral("unexpected-command"))};
    m_primary.setArguments(arguments + captureCommand(output));
    m_primary.start();
    QVERIFY2(m_primary.waitForFinished(10000), qPrintable(m_primary.errorString()));
    QCOMPARE(m_primary.exitStatus(), QProcess::NormalExit);
    QCOMPARE(m_primary.exitCode(), 2);
    QVERIFY(!QFile::exists(output));
}

// A split request without a running instance fails without launching its command.
void CliTest::splitWithoutInstance()
{
    const QString output{m_directory->filePath(QStringLiteral("unexpected-command"))};
    m_primary.setArguments(QStringList{QStringLiteral("--split"), QStringLiteral("right"), QStringLiteral("--target"), QUuid::createUuid().toString()}
                           + captureCommand(output));
    m_primary.start();
    QVERIFY2(m_primary.waitForFinished(10000), qPrintable(m_primary.errorString()));
    QCOMPARE(m_primary.exitStatus(), QProcess::NormalExit);
    QCOMPARE(m_primary.exitCode(), 1);
    QVERIFY(!QFile::exists(output));

    QProcess listClient;
    prepare(listClient);
    listClient.setArguments({QStringLiteral("--list-sessions")});
    listClient.start();
    QVERIFY2(listClient.waitForFinished(10000), qPrintable(listClient.errorString()));
    QCOMPARE(listClient.exitCode(), 1);
    const auto unavailableDocument = QJsonDocument::fromJson(listClient.readAllStandardOutput());
    QVERIFY(unavailableDocument.isObject());
    QCOMPARE(unavailableDocument.object().value(QStringLiteral("schemaVersion")).toInt(), 1);
    QCOMPARE(unavailableDocument.object().value(QStringLiteral("code")).toString(), QStringLiteral("service_unavailable"));

    QProcess watchClient;
    prepare(watchClient);
    watchClient.setArguments({QStringLiteral("--watch-sessions")});
    watchClient.start();
    QVERIFY2(watchClient.waitForFinished(10000), qPrintable(watchClient.errorString()));
    QCOMPARE(watchClient.exitCode(), 1);
    const auto unavailableWatch = QJsonDocument::fromJson(watchClient.readAllStandardOutput()).object();
    QCOMPARE(unavailableWatch.value(QStringLiteral("code")).toString(), QStringLiteral("service_unavailable"));

    QProcess conflictingClient;
    prepare(conflictingClient);
    conflictingClient.setArguments({QStringLiteral("--list-sessions"), QStringLiteral("--execute"), QStringLiteral("/bin/true")});
    conflictingClient.start();
    QVERIFY2(conflictingClient.waitForFinished(10000), qPrintable(conflictingClient.errorString()));
    QCOMPARE(conflictingClient.exitCode(), 2);
    QVERIFY(conflictingClient.readAllStandardError().contains("cannot be combined"));

    QProcess conflictingWatchClient;
    prepare(conflictingWatchClient);
    conflictingWatchClient.setArguments({QStringLiteral("--watch-sessions"), QStringLiteral("--list-sessions")});
    conflictingWatchClient.start();
    QVERIFY2(conflictingWatchClient.waitForFinished(10000), qPrintable(conflictingWatchClient.errorString()));
    QCOMPARE(conflictingWatchClient.exitCode(), 2);
    QVERIFY(conflictingWatchClient.readAllStandardError().contains("cannot be combined"));

    const QString legacyId{QUuid::createUuid().toString(QUuid::WithoutBraces)};
    LegacyAutomation legacy{legacyId};
    auto bus = QDBusConnection::sessionBus();
    const QString serviceName{QStringLiteral("io.github.snapetech_org.kwing")};
    const QString objectPath{QStringLiteral("/io/github/snapetech_org/kwing/Automation")};
    QVERIFY(bus.registerService(serviceName));
    const auto releaseService = qScopeGuard([&] {
        bus.unregisterService(serviceName);
    });
    QVERIFY(bus.registerObject(objectPath, &legacy, QDBusConnection::ExportScriptableSlots));
    const auto releaseObject = qScopeGuard([&] {
        bus.unregisterObject(objectPath);
    });

    QProcess legacyListClient;
    prepare(legacyListClient);
    legacyListClient.setArguments({QStringLiteral("--list-sessions")});
    legacyListClient.start();
    QTRY_COMPARE_WITH_TIMEOUT(legacyListClient.state(), QProcess::NotRunning, 10000);
    QCOMPARE(legacyListClient.exitCode(), 0);
    const auto legacyList = QJsonDocument::fromJson(legacyListClient.readAllStandardOutput()).object();
    QCOMPARE(legacyList.value(QStringLiteral("schemaVersion")).toInt(), 1);
    QCOMPARE(legacyList.value(QStringLiteral("revision")).toInt(), 0);
    QCOMPARE(legacyList.value(QStringLiteral("sessions")).toArray().size(), 1);
    QCOMPARE(legacyList.value(QStringLiteral("sessions")).toArray().at(0).toObject().value(QStringLiteral("sessionId")).toString(), legacyId);

    QProcess legacyFocusClient;
    prepare(legacyFocusClient);
    legacyFocusClient.setArguments({QStringLiteral("--focus-session"), legacyId});
    legacyFocusClient.start();
    QTRY_COMPARE_WITH_TIMEOUT(legacyFocusClient.state(), QProcess::NotRunning, 10000);
    QCOMPARE(legacyFocusClient.exitCode(), 0);
    const auto legacyFocus = QJsonDocument::fromJson(legacyFocusClient.readAllStandardOutput()).object();
    QCOMPARE(legacyFocus.value(QStringLiteral("code")).toString(), QStringLiteral("focused"));
    QCOMPARE(legacyFocus.value(QStringLiteral("sessionId")).toString(), legacyId);
}

// Forwarded split requests to an existing instance preserve their target, arguments and caller directory.
void CliTest::forwardsSplitRequests()
{
    KConfig settings{m_directory->filePath(QStringLiteral("CONFIG/kwingterminalrc")), KConfig::SimpleConfig};
    KConfigGroup{&settings, QStringLiteral("Behavior")}.writeEntry("OpenNewInstancesInTabs", true);
    QVERIFY(Kwi::syncConfig(settings));
    const QString targetOutput{m_directory->filePath(QStringLiteral("target-id"))};
    m_primary.setArguments({QStringLiteral("--hold"),
                            QStringLiteral("-e"),
                            QStringLiteral("/bin/sh"),
                            QStringLiteral("-c"),
                            QStringLiteral("printf '%s' \"$KWI_SESSION_ID\" > \"$1\""),
                            QStringLiteral("capture"),
                            targetOutput});
    m_primary.start();
    QTRY_VERIFY(!readFile(targetOutput).isEmpty());
    const QString target{QString::fromUtf8(readFile(targetOutput))};
    QVERIFY(!QUuid{target}.isNull());
    QCOMPARE(m_primary.state(), QProcess::Running);

    QDBusInterface automation{QStringLiteral("io.github.snapetech_org.kwing"),
                              QStringLiteral("/io/github/snapetech_org/kwing/Automation"),
                              QStringLiteral("io.github.snapetech_org.kwing.Automation1")};
    const QDBusReply<QVariantList> initialSessions{automation.call(QStringLiteral("ListSessions"))};
    QVERIFY2(initialSessions.isValid(), qPrintable(initialSessions.error().message()));
    QCOMPARE(initialSessions.value().size(), 1);
    const auto initial = qdbus_cast<QVariantMap>(initialSessions.value().constFirst());
    QCOMPARE(initial.value(QStringLiteral("sessionId")).toString(), target);
    QCOMPARE(initial.value(QStringLiteral("windowIndex")), QVariant{0});
    QCOMPARE(initial.value(QStringLiteral("tabIndex")), QVariant{0});
    QCOMPARE(initial.value(QStringLiteral("paneIndex")), QVariant{0});
    QCOMPARE(initial.value(QStringLiteral("selected")), QVariant{true});
    QCOMPARE(initial.size(), 5);

    QProcess watchClient;
    prepare(watchClient);
    watchClient.setArguments({QStringLiteral("--watch-sessions")});
    watchClient.start();
    QTRY_VERIFY_WITH_TIMEOUT(watchClient.canReadLine(), 10000);
    const auto initialWatch = QJsonDocument::fromJson(watchClient.readLine()).object();
    QCOMPARE(initialWatch.value(QStringLiteral("eventType")).toString(), QStringLiteral("sessionSnapshotChanged"));
    QCOMPARE(initialWatch.value(QStringLiteral("revision")).toInt(), 0);
    QCOMPARE(initialWatch.value(QStringLiteral("sessions")).toArray().size(), 1);
    QCOMPARE(initialWatch.value(QStringLiteral("sessions")).toArray().at(0).toObject().value(QStringLiteral("sessionId")).toString(), target);

    QProcess listClient;
    prepare(listClient);
    listClient.setArguments({QStringLiteral("--list-sessions")});
    listClient.start();
    QVERIFY2(listClient.waitForFinished(10000), qPrintable(listClient.errorString()));
    QCOMPARE(listClient.exitCode(), 0);
    const auto listDocument = QJsonDocument::fromJson(listClient.readAllStandardOutput());
    QVERIFY(listDocument.isObject());
    QCOMPARE(listDocument.object().value(QStringLiteral("schemaVersion")).toInt(), 1);
    QVERIFY(listDocument.object().value(QStringLiteral("ok")).toBool());
    QCOMPARE(listDocument.object().value(QStringLiteral("revision")).toInt(), 0);
    const auto cliSessions = listDocument.object().value(QStringLiteral("sessions")).toArray();
    QCOMPARE(cliSessions.size(), 1);
    QCOMPARE(cliSessions.at(0).toObject().value(QStringLiteral("sessionId")).toString(), target);

    const QDBusReply<QVariantMap> capabilities{automation.call(QStringLiteral("GetCapabilities"))};
    QVERIFY2(capabilities.isValid(), qPrintable(capabilities.error().message()));
    QCOMPARE(capabilities.value().value(QStringLiteral("schemaVersion")).toInt(), 1);
    QCOMPARE(capabilities.value().value(QStringLiteral("interface")).toString(), QStringLiteral("io.github.snapetech_org.kwing.Automation1"));
    const auto authorization = qdbus_cast<QVariantMap>(capabilities.value().value(QStringLiteral("authorization")).value<QDBusArgument>());
    QCOMPARE(authorization.value(QStringLiteral("perOperationGrants")).toBool(), false);
    const auto cliContract = qdbus_cast<QVariantMap>(capabilities.value().value(QStringLiteral("cli")).value<QDBusArgument>());
    QCOMPARE(cliContract.value(QStringLiteral("schemaVersion")).toInt(), 1);
    QCOMPARE(cliContract.value(QStringLiteral("encoding")).toString(), QStringLiteral("JSON"));
    QCOMPARE(cliContract.value(QStringLiteral("watchSessions")).toString(), QStringLiteral("kwing --watch-sessions"));
    QVERIFY(cliContract.value(QStringLiteral("reviewAddWorkgroupClipping")).toString()
                .startsWith(QStringLiteral("kwing --workgroup-review-add-clipping")));
    QVERIFY(cliContract.value(QStringLiteral("reviewDeleteWorkgroupClipping")).toString()
                .startsWith(QStringLiteral("kwing --workgroup-review-delete-clipping")));
    const auto events = qdbus_cast<QVariantMap>(capabilities.value().value(QStringLiteral("events")).value<QDBusArgument>());
    QCOMPARE(events.value(QStringLiteral("subscriptions")).toBool(), true);
    QCOMPARE(events.value(QStringLiteral("signal")).toString(), QStringLiteral("SessionsChanged(a{sv})"));
    const auto cancellation = qdbus_cast<QVariantMap>(capabilities.value().value(QStringLiteral("cancellation")).value<QDBusArgument>());
    QCOMPARE(cancellation.value(QStringLiteral("supported")).toBool(), false);
    QSet<QString> operationNames;
    const auto operations = qdbus_cast<QVariantList>(capabilities.value().value(QStringLiteral("operations")).value<QDBusArgument>());
    for (const auto &entry : operations) {
        operationNames.insert(qdbus_cast<QVariantMap>(entry.value<QDBusArgument>()).value(QStringLiteral("name")).toString());
    }
    QVERIFY(operationNames.contains(QStringLiteral("GetSessionsSnapshot")));
    QVERIFY(operationNames.contains(QStringLiteral("FocusSessionResult")));
    QVERIFY(operationNames.contains(QStringLiteral("WorkgroupClippingAction")));

    const QDBusReply<QVariantMap> clippingOutsideWorkgroup{automation.call(QStringLiteral("WorkgroupClippingAction"),
                                                                            QStringLiteral("addClipping"), target,
                                                                            QStringLiteral("Code Review Comment"), QStringLiteral("Review"),
                                                                            QStringLiteral("Finding"), QString{})};
    QVERIFY2(clippingOutsideWorkgroup.isValid(), qPrintable(clippingOutsideWorkgroup.error().message()));
    QCOMPARE(clippingOutsideWorkgroup.value().value(QStringLiteral("code")).toString(), QStringLiteral("not_in_workgroup"));

    QProcess clippingClient;
    prepare(clippingClient);
    clippingClient.setArguments({QStringLiteral("--add-workgroup-clipping"), QStringLiteral("--target"), target,
                                 QStringLiteral("--clipping-type"), QStringLiteral("Code Review Comment"),
                                 QStringLiteral("--clipping-title"), QStringLiteral("Review"),
                                 QStringLiteral("--clipping-detail"), QStringLiteral("Finding")});
    clippingClient.start();
    QVERIFY2(clippingClient.waitForFinished(10000), qPrintable(clippingClient.errorString()));
    QCOMPARE(clippingClient.exitCode(), 1);
    const auto clippingResult = QJsonDocument::fromJson(clippingClient.readAllStandardOutput()).object();
    QCOMPARE(clippingResult.value(QStringLiteral("code")).toString(), QStringLiteral("not_in_workgroup"));
    QCOMPARE(clippingResult.value(QStringLiteral("sessionId")).toString(), target);

    const QDBusReply<QVariantMap> snapshot{automation.call(QStringLiteral("GetSessionsSnapshot"))};
    QVERIFY2(snapshot.isValid(), qPrintable(snapshot.error().message()));
    QCOMPARE(snapshot.value().value(QStringLiteral("schemaVersion")).toInt(), 1);
    QCOMPARE(snapshot.value().value(QStringLiteral("revision")).toULongLong(), 0ULL);
    QCOMPARE(snapshot.value().value(QStringLiteral("privatePanes")).toString(), QStringLiteral("omitted"));
    const auto snapshotSessions = qdbus_cast<QVariantList>(snapshot.value().value(QStringLiteral("sessions")).value<QDBusArgument>());
    QCOMPARE(snapshotSessions.size(), 1);
    const QDBusReply<QVariantMap> typedFocus{automation.call(QStringLiteral("FocusSessionResult"), target)};
    QVERIFY2(typedFocus.isValid(), qPrintable(typedFocus.error().message()));
    QCOMPARE(typedFocus.value().value(QStringLiteral("code")).toString(), QStringLiteral("focused"));
    QCOMPARE(typedFocus.value().value(QStringLiteral("sessionId")).toString(), target);
    QVERIFY(typedFocus.value().value(QStringLiteral("paneSelected")).toBool());
    QVERIFY(typedFocus.value().value(QStringLiteral("windowActivationRequested")).toBool());

    QProcess focusClient;
    prepare(focusClient);
    focusClient.setArguments({QStringLiteral("--focus-session"), target});
    focusClient.start();
    QVERIFY2(focusClient.waitForFinished(10000), qPrintable(focusClient.errorString()));
    QCOMPARE(focusClient.exitCode(), 0);
    const auto focusDocument = QJsonDocument::fromJson(focusClient.readAllStandardOutput());
    QVERIFY(focusDocument.isObject());
    QCOMPARE(focusDocument.object().value(QStringLiteral("schemaVersion")).toInt(), 1);
    QCOMPARE(focusDocument.object().value(QStringLiteral("code")).toString(), QStringLiteral("focused"));
    QCOMPARE(focusDocument.object().value(QStringLiteral("sessionId")).toString(), target);

    QProcess invalidFocusClient;
    prepare(invalidFocusClient);
    invalidFocusClient.setArguments({QStringLiteral("--focus-session"), QStringLiteral("not-a-uuid")});
    invalidFocusClient.start();
    QVERIFY2(invalidFocusClient.waitForFinished(10000), qPrintable(invalidFocusClient.errorString()));
    QCOMPARE(invalidFocusClient.exitCode(), 1);
    const auto invalidFocusDocument = QJsonDocument::fromJson(invalidFocusClient.readAllStandardOutput());
    QVERIFY(invalidFocusDocument.isObject());
    QCOMPARE(invalidFocusDocument.object().value(QStringLiteral("code")).toString(), QStringLiteral("invalid_id"));

    QProcess unavailableFocusClient;
    prepare(unavailableFocusClient);
    unavailableFocusClient.setArguments({QStringLiteral("--focus-session"), QUuid::createUuid().toString(QUuid::WithoutBraces)});
    unavailableFocusClient.start();
    QVERIFY2(unavailableFocusClient.waitForFinished(10000), qPrintable(unavailableFocusClient.errorString()));
    QCOMPARE(unavailableFocusClient.exitCode(), 1);
    const auto unavailableFocusDocument = QJsonDocument::fromJson(unavailableFocusClient.readAllStandardOutput());
    QVERIFY(unavailableFocusDocument.isObject());
    QCOMPARE(unavailableFocusDocument.object().value(QStringLiteral("code")).toString(), QStringLiteral("unavailable"));

    const QDBusReply<QVariantMap> invalidTypedFocus{automation.call(QStringLiteral("FocusSessionResult"), QStringLiteral("not-a-uuid"))};
    QVERIFY(invalidTypedFocus.isValid());
    QCOMPARE(invalidTypedFocus.value().value(QStringLiteral("code")).toString(), QStringLiteral("invalid_id"));

    const QString callerDirectory{m_directory->filePath(QStringLiteral("split caller"))};
    QVERIFY(QDir{}.mkpath(callerDirectory));
    const QStringList childArguments{QStringLiteral("--split"), QStringLiteral("--target"), QStringLiteral("argument with spaces")};
    auto bus = QDBusConnection::sessionBus();
    AutomationEventReceiver eventReceiver;
    QVERIFY(bus.connect(QStringLiteral("io.github.snapetech_org.kwing"),
                        QStringLiteral("/io/github/snapetech_org/kwing/Automation"),
                        QStringLiteral("io.github.snapetech_org.kwing.Automation1"),
                        QStringLiteral("SessionsChanged"),
                        &eventReceiver,
                        SLOT(capture(QVariantMap))));
    int eventsAfterUnsubscribe = 0;

    int directionIndex = 0;
    for (const auto *direction : {"right", "below", "left", "above"}) {
        const QString output{m_directory->filePath(QString::fromLatin1(direction))};
        QProcess request;
        prepare(request);
        request.setWorkingDirectory(callerDirectory);
        request.setArguments(
            QStringList{QStringLiteral("--split"), QString::fromLatin1(direction), QStringLiteral("--target"), target, QStringLiteral("--hold")}
            + captureCommand(output, childArguments));
        request.start();
        QVERIFY2(request.waitForFinished(10000), qPrintable(request.errorString()));
        QCOMPARE(request.exitStatus(), QProcess::NormalExit);
        QCOMPARE(request.exitCode(), 0);
        QTRY_COMPARE(readFile(output), capturedFields(callerDirectory, childArguments));
        QCOMPARE(m_primary.state(), QProcess::Running);
        if (directionIndex++ == 0) {
            QTRY_COMPARE(eventReceiver.count, 1);
            QCOMPARE(eventReceiver.last.value(QStringLiteral("schemaVersion")).toInt(), 1);
            QCOMPARE(eventReceiver.last.value(QStringLiteral("eventType")).toString(), QStringLiteral("sessionSnapshotChanged"));
            QCOMPARE(eventReceiver.last.value(QStringLiteral("revision")).toULongLong(), 1ULL);
            const auto eventSessions = qdbus_cast<QVariantList>(eventReceiver.last.value(QStringLiteral("sessions")).value<QDBusArgument>());
            QCOMPARE(eventSessions.size(), 2);
            QTRY_VERIFY_WITH_TIMEOUT(watchClient.canReadLine(), 10000);
            const auto liveWatch = QJsonDocument::fromJson(watchClient.readLine()).object();
            QCOMPARE(liveWatch.value(QStringLiteral("eventType")).toString(), QStringLiteral("sessionSnapshotChanged"));
            QCOMPARE(liveWatch.value(QStringLiteral("revision")).toInt(), 1);
            QCOMPARE(liveWatch.value(QStringLiteral("sessions")).toArray().size(), 2);
            watchClient.terminate();
            QVERIFY(watchClient.waitForFinished(5000));
            QVERIFY(bus.disconnect(QStringLiteral("io.github.snapetech_org.kwing"),
                                   QStringLiteral("/io/github/snapetech_org/kwing/Automation"),
                                   QStringLiteral("io.github.snapetech_org.kwing.Automation1"),
                                   QStringLiteral("SessionsChanged"),
                                   &eventReceiver,
                                   SLOT(capture(QVariantMap))));
            eventsAfterUnsubscribe = eventReceiver.count;
        }
    }

    QTest::qWait(100);
    QCOMPARE(eventReceiver.count, eventsAfterUnsubscribe);

    const QString rejectedOutput{m_directory->filePath(QStringLiteral("unknown-target"))};
    QProcess rejected;
    prepare(rejected);
    rejected.setArguments(QStringList{QStringLiteral("--split"), QStringLiteral("right"), QStringLiteral("--target"), QUuid::createUuid().toString()}
                          + captureCommand(rejectedOutput));
    rejected.start();
    QVERIFY2(rejected.waitForFinished(10000), qPrintable(rejected.errorString()));
    QCOMPARE(rejected.exitStatus(), QProcess::NormalExit);
    QCOMPARE(rejected.exitCode(), 1);
    QVERIFY(!QFile::exists(rejectedOutput));
    QCOMPARE(m_primary.state(), QProcess::Running);

    const QDBusReply<QVariantList> splitSessions{automation.call(QStringLiteral("ListSessions"))};
    QVERIFY2(splitSessions.isValid(), qPrintable(splitSessions.error().message()));
    QCOMPARE(splitSessions.value().size(), 5);
    const QDBusReply<bool> missing{automation.call(QStringLiteral("FocusSession"), QUuid::createUuid().toString())};
    QVERIFY(missing.isValid());
    QVERIFY(!missing.value());
    const QDBusReply<QVariantMap> unavailableTypedFocus{automation.call(QStringLiteral("FocusSessionResult"), QUuid::createUuid().toString())};
    QVERIFY(unavailableTypedFocus.isValid());
    QCOMPARE(unavailableTypedFocus.value().value(QStringLiteral("code")).toString(), QStringLiteral("unavailable"));
    const QDBusReply<bool> focused{automation.call(QStringLiteral("FocusSession"), target)};
    QVERIFY(focused.isValid());
    QVERIFY(focused.value());

    const QDBusReply<QVariantList> updated{automation.call(QStringLiteral("ListSessions"))};
    QVERIFY2(updated.isValid(), qPrintable(updated.error().message()));
    QStringList selectedSessions;
    for (const auto &entry : updated.value()) {
        const auto pane = qdbus_cast<QVariantMap>(entry);
        if (pane.value(QStringLiteral("selected")).toBool()) {
            selectedSessions.append(pane.value(QStringLiteral("sessionId")).toString());
        }
    }
    QCOMPARE(selectedSessions, QStringList{target});
}

QTEST_GUILESS_MAIN(CliTest)

#include "clitest.moc"
