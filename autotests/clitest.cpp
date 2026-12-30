// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "settings/ConfigSync_p.h"
#include "settings/AutomationGrantStore.h"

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
    void invalidSplitOptions_data();
    void invalidSplitOptions();
    void invalidTitlePolicy_data();
    void invalidTitlePolicy();
    void splitWithoutInstance();
    void forwardsSplitRequests();

private:
    void prepare(QProcess &process);
    std::unique_ptr<QTemporaryDir> m_directory;
    QProcessEnvironment m_environment;
    QProcess m_primary;
    QString m_focusGrantToken;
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

    Kwi::AutomationGrantStore automationGrants{m_directory->filePath(QStringLiteral("CONFIG/kwingautomationrc"))};
    const auto focusGrant = automationGrants.createGrant(QStringLiteral("CLI test"), {QStringLiteral("focusSession")});
    QVERIFY(focusGrant.value(QStringLiteral("ok")).toBool());
    m_focusGrantToken = focusGrant.value(QStringLiteral("token")).toString();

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
    forwarded.setArguments(QStringList{QStringLiteral("--new-tab"),
                                       QStringLiteral("--hold"),
                                       QStringLiteral("--title-policy"),
                                       QStringLiteral("suppress")}
                           + captureCommand(nextOutput, {QStringLiteral("forwarded")}));
    forwarded.start();
    QVERIFY2(forwarded.waitForFinished(10000), qPrintable(forwarded.errorString()));
    QCOMPARE(forwarded.exitStatus(), QProcess::NormalExit);
    QCOMPARE(forwarded.exitCode(), 0);
    QTRY_COMPARE(readFile(nextOutput), capturedFields(callerDirectory, {QStringLiteral("forwarded")}));
    QCOMPARE(m_primary.state(), QProcess::Running);

    for (const auto &arguments : {QStringList{QStringLiteral("--help")},
                                  QStringList{QStringLiteral("--version")},
                                  QStringList{QStringLiteral("-e")},
                                  QStringList{QStringLiteral("--preset"), QString{}}}) {
        QProcess command;
        prepare(command);
        auto environment = m_environment;
        environment.remove(QStringLiteral("QT_LOGGING_TO_CONSOLE"));
        environment.remove(QStringLiteral("QT_FORCE_STDERR_LOGGING"));
        environment.remove(QStringLiteral("QT_ASSUME_STDERR_HAS_CONSOLE"));
        command.setProcessEnvironment(environment);
        command.setArguments(arguments);
        command.start();
        QVERIFY2(command.waitForFinished(10000), qPrintable(command.errorString()));
        QCOMPARE(command.exitStatus(), QProcess::NormalExit);
        const bool informational{arguments.first() == QStringLiteral("--help") || arguments.first() == QStringLiteral("--version")};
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

void CliTest::invalidTitlePolicy_data()
{
    QTest::addColumn<QStringList>("arguments");
    QTest::newRow("unknown") << QStringList{QStringLiteral("--title-policy"), QStringLiteral("sometimes")};
    QTest::newRow("empty") << QStringList{QStringLiteral("--title-policy"), QString{}};
}

// The title policy parser rejects unknown and empty action overrides before launch.
void CliTest::invalidTitlePolicy()
{
    QFETCH(QStringList, arguments);
    const QString output{m_directory->filePath(QStringLiteral("unexpected-title-policy-command"))};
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

    QProcess unavailablePreviewClient;
    prepare(unavailablePreviewClient);
    unavailablePreviewClient.setArguments({QStringLiteral("--preview-focus-session"), QUuid::createUuid().toString(QUuid::WithoutBraces)});
    unavailablePreviewClient.start();
    QVERIFY2(unavailablePreviewClient.waitForFinished(10000), qPrintable(unavailablePreviewClient.errorString()));
    QCOMPARE(unavailablePreviewClient.exitCode(), 1);
    const auto unavailablePreview = QJsonDocument::fromJson(unavailablePreviewClient.readAllStandardOutput()).object();
    QCOMPARE(unavailablePreview.value(QStringLiteral("code")).toString(), QStringLiteral("service_unavailable"));

    QProcess unavailableCapabilitiesClient;
    prepare(unavailableCapabilitiesClient);
    unavailableCapabilitiesClient.setArguments({QStringLiteral("--automation-capabilities")});
    unavailableCapabilitiesClient.start();
    QVERIFY2(unavailableCapabilitiesClient.waitForFinished(10000), qPrintable(unavailableCapabilitiesClient.errorString()));
    QCOMPARE(unavailableCapabilitiesClient.exitCode(), 1);
    const auto unavailableCapabilities = QJsonDocument::fromJson(unavailableCapabilitiesClient.readAllStandardOutput()).object();
    QCOMPARE(unavailableCapabilities.value(QStringLiteral("code")).toString(), QStringLiteral("service_unavailable"));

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

    QProcess conflictingCapabilitiesClient;
    prepare(conflictingCapabilitiesClient);
    conflictingCapabilitiesClient.setArguments({QStringLiteral("--automation-capabilities"), QStringLiteral("--list-sessions")});
    conflictingCapabilitiesClient.start();
    QVERIFY2(conflictingCapabilitiesClient.waitForFinished(10000), qPrintable(conflictingCapabilitiesClient.errorString()));
    QCOMPARE(conflictingCapabilitiesClient.exitCode(), 2);
    QVERIFY(conflictingCapabilitiesClient.readAllStandardError().contains("cannot be combined"));

    QProcess conflictingPreviewClient;
    prepare(conflictingPreviewClient);
    conflictingPreviewClient.setArguments({QStringLiteral("--preview-focus-session"), QUuid::createUuid().toString(), QStringLiteral("--list-sessions")});
    conflictingPreviewClient.start();
    QVERIFY2(conflictingPreviewClient.waitForFinished(10000), qPrintable(conflictingPreviewClient.errorString()));
    QCOMPARE(conflictingPreviewClient.exitCode(), 2);
    QVERIFY(conflictingPreviewClient.readAllStandardError().contains("cannot be combined"));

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
    QCOMPARE(legacyFocusClient.exitCode(), 1);
    const auto legacyFocus = QJsonDocument::fromJson(legacyFocusClient.readAllStandardOutput()).object();
    QCOMPARE(legacyFocus.value(QStringLiteral("code")).toString(), QStringLiteral("unsupported_operation"));

    QProcess legacyPreviewClient;
    prepare(legacyPreviewClient);
    legacyPreviewClient.setArguments({QStringLiteral("--preview-focus-session"), legacyId});
    legacyPreviewClient.start();
    QTRY_COMPARE_WITH_TIMEOUT(legacyPreviewClient.state(), QProcess::NotRunning, 10000);
    QCOMPARE(legacyPreviewClient.exitCode(), 1);
    const auto legacyPreview = QJsonDocument::fromJson(legacyPreviewClient.readAllStandardOutput()).object();
    QCOMPARE(legacyPreview.value(QStringLiteral("code")).toString(), QStringLiteral("unsupported_operation"));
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
    QCOMPARE(initial.size(), 9);
    QVERIFY(initial.contains(QStringLiteral("title")));
    QVERIFY(initial.contains(QStringLiteral("cwd")));
    QVERIFY(initial.value(QStringLiteral("columns")).toInt() > 0);
    QVERIFY(initial.value(QStringLiteral("rows")).toInt() > 0);

    QProcess watchClient;
    prepare(watchClient);
    watchClient.setArguments({QStringLiteral("--watch-sessions")});
    watchClient.start();
    QTRY_VERIFY_WITH_TIMEOUT(watchClient.canReadLine(), 10000);
    const auto initialWatch = QJsonDocument::fromJson(watchClient.readLine()).object();
    QCOMPARE(initialWatch.value(QStringLiteral("eventType")).toString(), QStringLiteral("sessionSnapshotChanged"));
    const auto initialWatchRevision = initialWatch.value(QStringLiteral("revision")).toInteger();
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
    auto currentRevision = listDocument.object().value(QStringLiteral("revision")).toInteger();
    QVERIFY(currentRevision >= initialWatchRevision);
    const auto cliSessions = listDocument.object().value(QStringLiteral("sessions")).toArray();
    QCOMPARE(cliSessions.size(), 1);
    QCOMPARE(cliSessions.at(0).toObject().value(QStringLiteral("sessionId")).toString(), target);

    const QDBusReply<QVariantMap> capabilities{automation.call(QStringLiteral("GetCapabilities"))};
    QVERIFY2(capabilities.isValid(), qPrintable(capabilities.error().message()));
    QCOMPARE(capabilities.value().value(QStringLiteral("schemaVersion")).toInt(), 1);
    QCOMPARE(capabilities.value().value(QStringLiteral("interface")).toString(), QStringLiteral("io.github.snapetech_org.kwing.Automation1"));
    const auto authorization = qdbus_cast<QVariantMap>(capabilities.value().value(QStringLiteral("authorization")).value<QDBusArgument>());
    QCOMPARE(authorization.value(QStringLiteral("perOperationGrants")).toBool(), true);
    QCOMPARE(authorization.value(QStringLiteral("grantManagement")).toString(), QStringLiteral("Settings → Automation"));
    const auto cliContract = qdbus_cast<QVariantMap>(capabilities.value().value(QStringLiteral("cli")).value<QDBusArgument>());
    QCOMPARE(cliContract.value(QStringLiteral("schemaVersion")).toInt(), 1);
    QCOMPARE(cliContract.value(QStringLiteral("encoding")).toString(), QStringLiteral("JSON"));
    QCOMPARE(cliContract.value(QStringLiteral("watchSessions")).toString(), QStringLiteral("kwing --watch-sessions"));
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
    QVERIFY(operationNames.contains(QStringLiteral("PreviewFocusSession")));
    QVERIFY(operationNames.contains(QStringLiteral("FocusSessionResult")));
    QVERIFY(operationNames.contains(QStringLiteral("FocusSessionAuthorizedResult")));

    QProcess capabilityClient;
    prepare(capabilityClient);
    capabilityClient.setArguments({QStringLiteral("--automation-capabilities")});
    capabilityClient.start();
    QVERIFY2(capabilityClient.waitForFinished(10000), qPrintable(capabilityClient.errorString()));
    QCOMPARE(capabilityClient.exitCode(), 0);
    const auto capabilityDocument = QJsonDocument::fromJson(capabilityClient.readAllStandardOutput()).object();
    QCOMPARE(capabilityDocument.value(QStringLiteral("schemaVersion")).toInt(), 1);
    QCOMPARE(capabilityDocument.value(QStringLiteral("transport")).toString(), QStringLiteral("D-Bus session bus"));
    const auto capabilityAuthorization = capabilityDocument.value(QStringLiteral("authorization")).toObject();
    QCOMPARE(capabilityAuthorization.value(QStringLiteral("perOperationGrants")).toBool(), true);
    QCOMPARE(capabilityAuthorization.value(QStringLiteral("grantManagement")).toString(), QStringLiteral("Settings → Automation"));
    QVERIFY(capabilityAuthorization.value(QStringLiteral("boundary")).toString().contains(QStringLiteral("desktop user session")));
    QCOMPARE(capabilityDocument.value(QStringLiteral("events")).toObject().value(QStringLiteral("subscriptions")).toBool(), true);
    const auto capabilityCli = capabilityDocument.value(QStringLiteral("cli")).toObject();
    QCOMPARE(capabilityCli.value(QStringLiteral("capabilities")).toString(), QStringLiteral("kwing --automation-capabilities"));
    QCOMPARE(capabilityCli.value(QStringLiteral("previewFocusSession")).toString(), QStringLiteral("kwing --preview-focus-session <session-id>"));
    QCOMPARE(capabilityCli.value(QStringLiteral("focusSession")).toString(),
             QStringLiteral("kwing --focus-session <session-id> (requires KWING_AUTOMATION_TOKEN)"));
    const auto capabilityOperations = capabilityDocument.value(QStringLiteral("operations")).toArray();
    QVERIFY(capabilityOperations.size() >= 6);
    QVERIFY(capabilityOperations.first().toObject().contains(QStringLiteral("arguments")));

    const QDBusReply<QVariantMap> snapshot{automation.call(QStringLiteral("GetSessionsSnapshot"))};
    QVERIFY2(snapshot.isValid(), qPrintable(snapshot.error().message()));
    QCOMPARE(snapshot.value().value(QStringLiteral("schemaVersion")).toInt(), 1);
    QVERIFY(snapshot.value().value(QStringLiteral("revision")).toULongLong() >= static_cast<quint64>(currentRevision));
    currentRevision = static_cast<qint64>(snapshot.value().value(QStringLiteral("revision")).toULongLong());
    QCOMPARE(snapshot.value().value(QStringLiteral("privatePanes")).toString(), QStringLiteral("omitted"));
    const auto snapshotSessions = qdbus_cast<QVariantList>(snapshot.value().value(QStringLiteral("sessions")).value<QDBusArgument>());
    QCOMPARE(snapshotSessions.size(), 1);
    const QDBusReply<QVariantMap> preview{automation.call(QStringLiteral("PreviewFocusSession"), target)};
    QVERIFY2(preview.isValid(), qPrintable(preview.error().message()));
    QCOMPARE(preview.value().value(QStringLiteral("code")).toString(), QStringLiteral("ready"));
    QCOMPARE(preview.value().value(QStringLiteral("sessionId")).toString(), target);
    QVERIFY(preview.value().value(QStringLiteral("dryRun")).toBool());
    QVERIFY(preview.value().value(QStringLiteral("wouldSelectPane")).toBool());
    QVERIFY(preview.value().value(QStringLiteral("wouldRequestWindowActivation")).toBool());
    const QDBusReply<QVariantMap> invalidPreview{automation.call(QStringLiteral("PreviewFocusSession"), QStringLiteral("not-a-uuid"))};
    QVERIFY(invalidPreview.isValid());
    QCOMPARE(invalidPreview.value().value(QStringLiteral("code")).toString(), QStringLiteral("invalid_id"));
    QVERIFY(invalidPreview.value().value(QStringLiteral("dryRun")).toBool());
    QVERIFY(!invalidPreview.value().value(QStringLiteral("wouldSelectPane")).toBool());
    const QDBusReply<QVariantMap> unavailablePreview{automation.call(QStringLiteral("PreviewFocusSession"), QUuid::createUuid().toString())};
    QVERIFY(unavailablePreview.isValid());
    QCOMPARE(unavailablePreview.value().value(QStringLiteral("code")).toString(), QStringLiteral("unavailable"));
    const QDBusReply<QVariantMap> typedFocus{automation.call(QStringLiteral("FocusSessionAuthorizedResult"), target, m_focusGrantToken)};
    QVERIFY2(typedFocus.isValid(), qPrintable(typedFocus.error().message()));
    QCOMPARE(typedFocus.value().value(QStringLiteral("code")).toString(), QStringLiteral("focused"));
    QCOMPARE(typedFocus.value().value(QStringLiteral("sessionId")).toString(), target);
    QVERIFY(typedFocus.value().value(QStringLiteral("paneSelected")).toBool());
    QVERIFY(typedFocus.value().value(QStringLiteral("windowActivationRequested")).toBool());

    QProcess unauthorizedFocusClient;
    prepare(unauthorizedFocusClient);
    unauthorizedFocusClient.setArguments({QStringLiteral("--focus-session"), target});
    unauthorizedFocusClient.start();
    QVERIFY2(unauthorizedFocusClient.waitForFinished(10000), qPrintable(unauthorizedFocusClient.errorString()));
    QCOMPARE(unauthorizedFocusClient.exitCode(), 1);
    QCOMPARE(QJsonDocument::fromJson(unauthorizedFocusClient.readAllStandardOutput()).object().value(QStringLiteral("code")).toString(),
             QStringLiteral("authorization_required"));

    QProcess focusClient;
    prepare(focusClient);
    auto authorizedEnvironment = m_environment;
    authorizedEnvironment.insert(QStringLiteral("KWING_AUTOMATION_TOKEN"), m_focusGrantToken);
    focusClient.setProcessEnvironment(authorizedEnvironment);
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
    invalidFocusClient.setProcessEnvironment(authorizedEnvironment);
    invalidFocusClient.setArguments({QStringLiteral("--focus-session"), QStringLiteral("not-a-uuid")});
    invalidFocusClient.start();
    QVERIFY2(invalidFocusClient.waitForFinished(10000), qPrintable(invalidFocusClient.errorString()));
    QCOMPARE(invalidFocusClient.exitCode(), 1);
    const auto invalidFocusDocument = QJsonDocument::fromJson(invalidFocusClient.readAllStandardOutput());
    QVERIFY(invalidFocusDocument.isObject());
    QCOMPARE(invalidFocusDocument.object().value(QStringLiteral("code")).toString(), QStringLiteral("invalid_id"));

    QProcess invalidPreviewClient;
    prepare(invalidPreviewClient);
    invalidPreviewClient.setArguments({QStringLiteral("--preview-focus-session"), QStringLiteral("not-a-uuid")});
    invalidPreviewClient.start();
    QVERIFY2(invalidPreviewClient.waitForFinished(10000), qPrintable(invalidPreviewClient.errorString()));
    QCOMPARE(invalidPreviewClient.exitCode(), 1);
    const auto invalidPreviewDocument = QJsonDocument::fromJson(invalidPreviewClient.readAllStandardOutput()).object();
    QCOMPARE(invalidPreviewDocument.value(QStringLiteral("code")).toString(), QStringLiteral("invalid_id"));
    QVERIFY(invalidPreviewDocument.value(QStringLiteral("dryRun")).toBool());

    QProcess unavailableFocusClient;
    prepare(unavailableFocusClient);
    unavailableFocusClient.setProcessEnvironment(authorizedEnvironment);
    unavailableFocusClient.setArguments({QStringLiteral("--focus-session"), QUuid::createUuid().toString(QUuid::WithoutBraces)});
    unavailableFocusClient.start();
    QVERIFY2(unavailableFocusClient.waitForFinished(10000), qPrintable(unavailableFocusClient.errorString()));
    QCOMPARE(unavailableFocusClient.exitCode(), 1);
    const auto unavailableFocusDocument = QJsonDocument::fromJson(unavailableFocusClient.readAllStandardOutput());
    QVERIFY(unavailableFocusDocument.isObject());
    QCOMPARE(unavailableFocusDocument.object().value(QStringLiteral("code")).toString(), QStringLiteral("unavailable"));

    QProcess unavailablePreviewClient;
    prepare(unavailablePreviewClient);
    unavailablePreviewClient.setArguments({QStringLiteral("--preview-focus-session"), QUuid::createUuid().toString(QUuid::WithoutBraces)});
    unavailablePreviewClient.start();
    QVERIFY2(unavailablePreviewClient.waitForFinished(10000), qPrintable(unavailablePreviewClient.errorString()));
    QCOMPARE(unavailablePreviewClient.exitCode(), 1);
    const auto unavailablePreviewDocument = QJsonDocument::fromJson(unavailablePreviewClient.readAllStandardOutput()).object();
    QCOMPARE(unavailablePreviewDocument.value(QStringLiteral("code")).toString(), QStringLiteral("unavailable"));
    QVERIFY(unavailablePreviewDocument.value(QStringLiteral("dryRun")).toBool());

    const QDBusReply<QVariantMap> unauthorizedTypedFocus{automation.call(QStringLiteral("FocusSessionResult"), target)};
    QVERIFY(unauthorizedTypedFocus.isValid());
    QCOMPARE(unauthorizedTypedFocus.value().value(QStringLiteral("code")).toString(), QStringLiteral("authorization_required"));
    const QDBusReply<QVariantMap> invalidTypedFocus{automation.call(QStringLiteral("FocusSessionAuthorizedResult"), QStringLiteral("not-a-uuid"), m_focusGrantToken)};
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
            QTRY_VERIFY_WITH_TIMEOUT(eventReceiver.count >= 1
                                         && static_cast<qint64>(eventReceiver.last.value(QStringLiteral("revision")).toULongLong()) > currentRevision
                                         && qdbus_cast<QVariantList>(eventReceiver.last.value(QStringLiteral("sessions")).value<QDBusArgument>()).size() == 2,
                                     10000);
            QCOMPARE(eventReceiver.last.value(QStringLiteral("schemaVersion")).toInt(), 1);
            QCOMPARE(eventReceiver.last.value(QStringLiteral("eventType")).toString(), QStringLiteral("sessionSnapshotChanged"));
            QVERIFY(static_cast<qint64>(eventReceiver.last.value(QStringLiteral("revision")).toULongLong()) > currentRevision);
            const auto eventSessions = qdbus_cast<QVariantList>(eventReceiver.last.value(QStringLiteral("sessions")).value<QDBusArgument>());
            QCOMPARE(eventSessions.size(), 2);
            QJsonObject liveWatch;
            QTRY_VERIFY_WITH_TIMEOUT(([&watchClient, &liveWatch, currentRevision] {
                while (watchClient.canReadLine()) {
                    const auto candidate = QJsonDocument::fromJson(watchClient.readLine()).object();
                    if (candidate.value(QStringLiteral("revision")).toInteger() > currentRevision
                        && candidate.value(QStringLiteral("sessions")).toArray().size() == 2) {
                        liveWatch = candidate;
                        return true;
                    }
                }
                return false;
            })(), 10000);
            QCOMPARE(liveWatch.value(QStringLiteral("eventType")).toString(), QStringLiteral("sessionSnapshotChanged"));
            QVERIFY(liveWatch.value(QStringLiteral("revision")).toInteger() > currentRevision);
            QCOMPARE(liveWatch.value(QStringLiteral("sessions")).toArray().size(), 2);
            watchClient.terminate();
            QVERIFY(watchClient.waitForFinished(5000));
            QVERIFY(bus.disconnect(QStringLiteral("io.github.snapetech_org.kwing"),
                                   QStringLiteral("/io/github/snapetech_org/kwing/Automation"),
                                   QStringLiteral("io.github.snapetech_org.kwing.Automation1"),
                                   QStringLiteral("SessionsChanged"),
                                   &eventReceiver,
                                   SLOT(capture(QVariantMap))));
            // Let any D-Bus signal queued before disconnect reach the receiver
            // before measuring whether later split requests remain unsubscribed.
            QTest::qWait(100);
            eventsAfterUnsubscribe = eventReceiver.count;
        }
    }

    QTest::qWait(100);
    QCOMPARE(eventReceiver.count, eventsAfterUnsubscribe);

    const QDBusReply<QVariantList> panesBeforePreview{automation.call(QStringLiteral("ListSessions"))};
    QVERIFY(panesBeforePreview.isValid());
    QString otherPane;
    for (const auto &entry : panesBeforePreview.value()) {
        const auto pane = qdbus_cast<QVariantMap>(entry);
        const auto id = pane.value(QStringLiteral("sessionId")).toString();
        if (id != target) {
            otherPane = id;
            break;
        }
    }
    QVERIFY(!otherPane.isEmpty());
    const QDBusReply<QVariantMap> selectOtherPane{automation.call(QStringLiteral("FocusSessionAuthorizedResult"), otherPane, m_focusGrantToken)};
    QVERIFY(selectOtherPane.isValid());
    QVERIFY(selectOtherPane.value().value(QStringLiteral("ok")).toBool());

    auto selectedPanes = [&automation] {
        const QDBusReply<QVariantList> rows{automation.call(QStringLiteral("ListSessions"))};
        QStringList selected;
        if (!rows.isValid())
            return selected;
        for (const auto &entry : rows.value()) {
            const auto pane = qdbus_cast<QVariantMap>(entry);
            if (pane.value(QStringLiteral("selected")).toBool())
                selected.append(pane.value(QStringLiteral("sessionId")).toString());
        }
        return selected;
    };
    const auto selectedBeforePreview = selectedPanes();
    QCOMPARE(selectedBeforePreview, QStringList{otherPane});

    QProcess previewClient;
    prepare(previewClient);
    previewClient.setArguments({QStringLiteral("--preview-focus-session"), target});
    previewClient.start();
    QVERIFY2(previewClient.waitForFinished(10000), qPrintable(previewClient.errorString()));
    QCOMPARE(previewClient.exitCode(), 0);
    const auto previewDocument = QJsonDocument::fromJson(previewClient.readAllStandardOutput()).object();
    QCOMPARE(previewDocument.value(QStringLiteral("code")).toString(), QStringLiteral("ready"));
    QCOMPARE(previewDocument.value(QStringLiteral("sessionId")).toString(), target);
    QVERIFY(previewDocument.value(QStringLiteral("dryRun")).toBool());
    QVERIFY(previewDocument.value(QStringLiteral("wouldSelectPane")).toBool());
    QVERIFY(previewDocument.value(QStringLiteral("wouldRequestWindowActivation")).toBool());
    QVERIFY(previewDocument.value(QStringLiteral("revision")).toInt() > 0);
    QCOMPARE(selectedPanes(), selectedBeforePreview);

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
    QCOMPARE(unavailableTypedFocus.value().value(QStringLiteral("code")).toString(), QStringLiteral("authorization_required"));
    const QDBusReply<QVariantMap> unavailableGrantedFocus{
        automation.call(QStringLiteral("FocusSessionAuthorizedResult"), QUuid::createUuid().toString(), m_focusGrantToken)};
    QVERIFY(unavailableGrantedFocus.isValid());
    QCOMPARE(unavailableGrantedFocus.value().value(QStringLiteral("code")).toString(), QStringLiteral("unavailable"));
    const QDBusReply<bool> focused{automation.call(QStringLiteral("FocusSession"), target)};
    QVERIFY(focused.isValid());
    QVERIFY(!focused.value());
    const QDBusReply<QVariantMap> grantedFocus{automation.call(QStringLiteral("FocusSessionAuthorizedResult"), target, m_focusGrantToken)};
    QVERIFY(grantedFocus.isValid());
    QVERIFY(grantedFocus.value().value(QStringLiteral("ok")).toBool());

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
