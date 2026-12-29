// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "NativeActivation.h"
#include <QCoreApplication>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalSocket>
#include <QProcess>
#include <QStandardPaths>
#include <QTest>
#include <QUuid>
#include <cstdio>
using namespace Kwi;
class ActivationTest : public QObject {
    Q_OBJECT
private Q_SLOTS:
    void exactForwarding(){
        QCoreApplication::setApplicationName(QStringLiteral("kwing-activation-test-")+QUuid::createUuid().toString(QUuid::WithoutBraces));
        NativeActivation primary;
        QCOMPARE(primary.prepare(),NativeActivation::Role::Primary);
        QStringList received;QString directory;
        primary.setHandler([&](const QStringList &args,const QString &cwd){received=args;directory=cwd;return 2;});
        QProcess child;
        child.start(QCoreApplication::applicationFilePath(),{QStringLiteral("--sender"),QCoreApplication::applicationName(),QStringLiteral("a spaced argument"),QStringLiteral("quote\" and \\"),QString{}});
        QTRY_COMPARE_WITH_TIMEOUT(child.state(),QProcess::NotRunning,15000);
        QCOMPARE(child.exitStatus(),QProcess::NormalExit);
        QCOMPARE(child.exitCode(),2);
        QCOMPARE(received,QStringList({QStringLiteral("kwing"),QStringLiteral("a spaced argument"),QStringLiteral("quote\" and \\"),QString{}}));
        QCOMPARE(directory,QDir::currentPath());
    }
    void automationRoundTrip()
    {
        const auto appName = QStringLiteral("kwing-automation-test-") + QUuid::createUuid().toString(QUuid::WithoutBraces);
        QCoreApplication::setApplicationName(appName);
        NativeActivation primary;
        QCOMPARE(primary.prepare(), NativeActivation::Role::Primary);
        const auto paneId = QUuid::createUuid().toString(QUuid::WithoutBraces);
        primary.setAutomationHandler([paneId](const QString &operation, const QString &sessionId, const QString &token) {
            if (operation == QLatin1String("getCapabilities"))
                return QJsonObject{{QStringLiteral("schemaVersion"), 1},
                                   {QStringLiteral("transport"), QStringLiteral("per-user native activation socket")},
                                   {QStringLiteral("operations"), QJsonArray{QStringLiteral("getCapabilities"),
                                                                            QStringLiteral("listSessions"),
                                                                            QStringLiteral("previewFocusSession"),
                                                                            QStringLiteral("focusSession")}}};
            if (operation == QLatin1String("listSessions"))
                return QJsonObject{{QStringLiteral("schemaVersion"), 1},
                                   {QStringLiteral("ok"), true},
                                   {QStringLiteral("revision"), 7},
                                   {QStringLiteral("sessions"), QJsonArray{QJsonObject{{QStringLiteral("sessionId"), paneId}}}}};
            if (operation == QLatin1String("subscribeSessions"))
                return QJsonObject{{QStringLiteral("schemaVersion"), 1},
                                   {QStringLiteral("eventType"), QStringLiteral("sessionSnapshotChanged")},
                                   {QStringLiteral("revision"), 7},
                                   {QStringLiteral("sessions"), QJsonArray{QJsonObject{{QStringLiteral("sessionId"), paneId}}}}};
            if (operation == QLatin1String("previewFocusSession"))
                return QJsonObject{{QStringLiteral("schemaVersion"), 1},
                                   {QStringLiteral("ok"), sessionId == paneId},
                                   {QStringLiteral("code"), sessionId == paneId ? QStringLiteral("ready") : QStringLiteral("unavailable")},
                                   {QStringLiteral("sessionId"), sessionId},
                                   {QStringLiteral("dryRun"), true},
                                   {QStringLiteral("wouldSelectPane"), sessionId == paneId},
                                   {QStringLiteral("wouldRequestWindowActivation"), sessionId == paneId}};
            if (token != QLatin1String("focus-token"))
                return QJsonObject{{QStringLiteral("schemaVersion"), 1},
                                   {QStringLiteral("ok"), false},
                                   {QStringLiteral("code"), QStringLiteral("authorization_required")}};
            return QJsonObject{{QStringLiteral("schemaVersion"), 1},
                               {QStringLiteral("ok"), sessionId == paneId},
                               {QStringLiteral("code"), sessionId == paneId ? QStringLiteral("focused") : QStringLiteral("unavailable")},
                               {QStringLiteral("sessionId"), sessionId}};
        });

        QProcess listClient;
        listClient.start(QCoreApplication::applicationFilePath(), {QStringLiteral("--automation-sender"), appName, QStringLiteral("listSessions"), QString{}});
        QTRY_COMPARE_WITH_TIMEOUT(listClient.state(), QProcess::NotRunning, 15000);
        QCOMPARE(listClient.exitCode(), 0);
        const auto listResult = QJsonDocument::fromJson(listClient.readAllStandardOutput()).object();
        QCOMPARE(listResult.value(QStringLiteral("revision")).toInt(), 7);
        QCOMPARE(listResult.value(QStringLiteral("sessions")).toArray().size(), 1);

        QProcess capabilitiesClient;
        capabilitiesClient.start(QCoreApplication::applicationFilePath(),
                                 {QStringLiteral("--automation-sender"), appName, QStringLiteral("getCapabilities"), QString{}});
        QTRY_COMPARE_WITH_TIMEOUT(capabilitiesClient.state(), QProcess::NotRunning, 15000);
        QCOMPARE(capabilitiesClient.exitCode(), 0);
        const auto capabilities = QJsonDocument::fromJson(capabilitiesClient.readAllStandardOutput()).object();
        QCOMPARE(capabilities.value(QStringLiteral("transport")).toString(), QStringLiteral("per-user native activation socket"));
        QCOMPARE(capabilities.value(QStringLiteral("operations")).toArray().size(), 4);
        QVERIFY(!primary.forwardAutomation(QStringLiteral("getCapabilities"), paneId).has_value());

        QProcess previewClient;
        previewClient.start(QCoreApplication::applicationFilePath(),
                            {QStringLiteral("--automation-sender"), appName, QStringLiteral("previewFocusSession"), paneId});
        QTRY_COMPARE_WITH_TIMEOUT(previewClient.state(), QProcess::NotRunning, 15000);
        QCOMPARE(previewClient.exitCode(), 0);
        const auto previewResult = QJsonDocument::fromJson(previewClient.readAllStandardOutput()).object();
        QCOMPARE(previewResult.value(QStringLiteral("code")).toString(), QStringLiteral("ready"));
        QVERIFY(previewResult.value(QStringLiteral("dryRun")).toBool());
        QVERIFY(previewResult.value(QStringLiteral("wouldSelectPane")).toBool());
        QVERIFY(previewResult.value(QStringLiteral("wouldRequestWindowActivation")).toBool());

        QProcess focusClient;
        focusClient.start(QCoreApplication::applicationFilePath(),
                          {QStringLiteral("--automation-sender"), appName, QStringLiteral("focusSession"), paneId, QStringLiteral("focus-token")});
        QTRY_COMPARE_WITH_TIMEOUT(focusClient.state(), QProcess::NotRunning, 15000);
        QCOMPARE(focusClient.exitCode(), 0);
        const auto focusResult = QJsonDocument::fromJson(focusClient.readAllStandardOutput()).object();
        QCOMPARE(focusResult.value(QStringLiteral("code")).toString(), QStringLiteral("focused"));
        QCOMPARE(focusResult.value(QStringLiteral("sessionId")).toString(), paneId);

        QProcess unauthorizedFocusClient;
        unauthorizedFocusClient.start(QCoreApplication::applicationFilePath(),
                                      {QStringLiteral("--automation-sender"), appName, QStringLiteral("focusSession"), paneId});
        QTRY_COMPARE_WITH_TIMEOUT(unauthorizedFocusClient.state(), QProcess::NotRunning, 15000);
        QCOMPARE(unauthorizedFocusClient.exitCode(), 1);
        const auto unauthorizedResult = QJsonDocument::fromJson(unauthorizedFocusClient.readAllStandardOutput()).object();
        QCOMPARE(unauthorizedResult.value(QStringLiteral("code")).toString(), QStringLiteral("authorization_required"));

        QProcess unavailableFocusClient;
        unavailableFocusClient.start(
            QCoreApplication::applicationFilePath(),
            {QStringLiteral("--automation-sender"),
             appName,
             QStringLiteral("focusSession"),
             QUuid::createUuid().toString(QUuid::WithoutBraces),
             QStringLiteral("focus-token")});
        QTRY_COMPARE_WITH_TIMEOUT(unavailableFocusClient.state(), QProcess::NotRunning, 15000);
        QCOMPARE(unavailableFocusClient.exitCode(), 1);
        const auto unavailableResult = QJsonDocument::fromJson(unavailableFocusClient.readAllStandardOutput()).object();
        QCOMPARE(unavailableResult.value(QStringLiteral("code")).toString(), QStringLiteral("unavailable"));
        QVERIFY(!primary.forwardAutomation(QStringLiteral("unknownOperation")));

        QProcess eventClient;
        eventClient.start(QCoreApplication::applicationFilePath(), {QStringLiteral("--automation-subscriber"), appName});
        QTRY_VERIFY_WITH_TIMEOUT(eventClient.canReadLine(), 15000);
        const auto initialSnapshot = QJsonDocument::fromJson(eventClient.readLine()).object();
        QCOMPARE(initialSnapshot.value(QStringLiteral("revision")).toInt(), 7);
        primary.publishAutomationEvent(QJsonObject{{QStringLiteral("schemaVersion"), 1},
                                                   {QStringLiteral("eventType"), QStringLiteral("sessionSnapshotChanged")},
                                                   {QStringLiteral("revision"), 8},
                                                   {QStringLiteral("sessions"), QJsonArray{QJsonObject{{QStringLiteral("sessionId"), paneId}}}}});
        QTRY_COMPARE_WITH_TIMEOUT(eventClient.state(), QProcess::NotRunning, 15000);
        QCOMPARE(eventClient.exitCode(), 0);
        const auto eventFrame = QJsonDocument::fromJson(eventClient.readAllStandardOutput()).object();
        QCOMPARE(eventFrame.value(QStringLiteral("type")).toString(), QStringLiteral("event"));
        QCOMPARE(eventFrame.value(QStringLiteral("event")).toObject().value(QStringLiteral("revision")).toInt(), 8);

        primary.setAutomationHandler([](const QString &, const QString &, const QString &) {
            return QJsonObject{{QStringLiteral("schemaVersion"), 1},
                               {QStringLiteral("ok"), true},
                               {QStringLiteral("payload"), QString(1024 * 1024, QLatin1Char{'x'})}};
        });
        QProcess oversizedClient;
        oversizedClient.start(QCoreApplication::applicationFilePath(),
                              {QStringLiteral("--automation-sender"), appName, QStringLiteral("listSessions"), QString{}});
        QTRY_COMPARE_WITH_TIMEOUT(oversizedClient.state(), QProcess::NotRunning, 15000);
        QCOMPARE(oversizedClient.exitCode(), 1);
        const auto oversizedResult = QJsonDocument::fromJson(oversizedClient.readAllStandardOutput()).object();
        QCOMPARE(oversizedResult.value(QStringLiteral("code")).toString(), QStringLiteral("result_too_large"));
    }
};
int main(int argc,char **argv){
    QCoreApplication app(argc,argv);QStandardPaths::setTestModeEnabled(true);
    const auto args=app.arguments();
    if(args.size()==6&&args[1]==QLatin1String("--sender")){
        QCoreApplication::setApplicationName(args[2]);NativeActivation secondary;
        if(secondary.prepare()!=NativeActivation::Role::Secondary)return 9;
        return secondary.forward({QStringLiteral("kwing"),args[3],args[4],args[5]},QDir::currentPath());
    }
    if ((args.size() == 5 || args.size() == 6) && args[1] == QLatin1String("--automation-sender")) {
        QCoreApplication::setApplicationName(args[2]);
        NativeActivation secondary;
        if (secondary.prepare() != NativeActivation::Role::Secondary)
            return 9;
        const auto result = secondary.forwardAutomation(args[3], args[4], args.value(5));
        if (!result)
            return 8;
        auto output = QJsonDocument(*result).toJson(QJsonDocument::Compact);
        output.append('\n');
        std::fwrite(output.constData(), 1, static_cast<size_t>(output.size()), stdout);
        if (args[3] == QLatin1String("getCapabilities"))
            return 0;
        return result->value(QStringLiteral("ok")).toBool() ? 0 : 1;
    }
    if (args.size() == 3 && args[1] == QLatin1String("--automation-subscriber")) {
        QCoreApplication::setApplicationName(args[2]);
        NativeActivation secondary;
        if (secondary.prepare() != NativeActivation::Role::Secondary)
            return 9;
        QLocalSocket subscription;
        const auto snapshot = secondary.subscribeAutomationSessions(subscription);
        if (!snapshot)
            return 8;
        auto initial = QJsonDocument(*snapshot).toJson(QJsonDocument::Compact);
        initial.append('\n');
        std::fwrite(initial.constData(), 1, static_cast<size_t>(initial.size()), stdout);
        std::fflush(stdout);
        if (!subscription.waitForReadyRead(10000))
            return 7;
        const auto event = subscription.readLine();
        std::fwrite(event.constData(), 1, static_cast<size_t>(event.size()), stdout);
        std::fflush(stdout);
        return event.isEmpty() ? 6 : 0;
    }
    ActivationTest test;return QTest::qExec(&test,argc,argv);
}
#include "nativeactivationtest.moc"
