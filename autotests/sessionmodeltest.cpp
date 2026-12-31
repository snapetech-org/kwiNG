// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "PaneNode.h"
#include "Session.h"
#include "TabModel.h"
#include "WorkflowStore.h"
#include "RunbookRunner.h"
#include "RecordingStore.h"
#include "ReplayBuffer.h"
#include "LocalFiles.h"
#include "LocalSystem.h"
#include "ManagedTunnels.h"
#include "RemoteFiles.h"
#include "CommandTimeline.h"
#include "RemoteSystem.h"
#include "SshAgent.h"
#include "CredentialVault.h"
#include "ProjectTools.h"
#include "TmuxControl.h"
#include <QKeyEvent>
#include <QDateTime>
#include "SandboxExtension.h"
#include "SessionShare.h"
#include "ShareFrame.h"
#include <Frame.h>
#include "TeamSyncClient.h"
#include "ProfileSync.h"
#include "AccountProfileSync.h"
#include "TerminalSession.h"
#include "TerminalTab.h"
#include "settings/LaunchSettings.h"
#include "settings/TerminalPresets.h"
#include "settings/TerminalSettings.h"

#include <KLocalizedString>
#include <KShell>
#include <QAbstractItemModelTester>
#include <QDir>
#include <QClipboard>
#include <QCryptographicHash>
#include <QStandardPaths>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QFileInfo>
#include <QGuiApplication>
#include <QLatin1String>
#include <QObject>
#include <QPointer>
#include <QProcess>
#include <QProcessEnvironment>
#include <QUrl>
#include <QUuid>
#include <QSignalSpy>
#include <QScopeGuard>
#include <QSettings>
#include <QSslConfiguration>
#include <QSslCertificate>
#include <QNetworkProxy>
#include <QStringList>
#include <QStringLiteral>
#include <QTemporaryDir>
#include <QTemporaryFile>
#include <QTcpServer>
#include <QTest>
#include <QTimer>
#include <cstdlib>
#include <memory>
#include <algorithm>
#include <signal.h>

using namespace Kwi;

class TabModelTest : public QObject
{
    Q_OBJECT

public:
    using QObject::QObject;

private Q_SLOTS:
    void initTestCase();
    void closesAsynchronously();
    void holdsExitedSession();
    void paneLookupUsesStableIdentity();
    void desktopWallpaperRequirementTracksPresets();
    void tabOrganizationAndSafeReopen();
    void managedTunnelLifecycle();
    void managedTunnelRecipes();
    void remoteFileUrlAndQueuePolicy();
    void commandTimelineSemantics();
    void commandCompletionAttention();
    void eventOutputWatches();
    void outputWatchStopProcessing();
    void outputWatchUserVariables();
    void foregroundJobEventWatches();
    void sessionEndedOutputWatch();
    void remoteSystemSnapshotPolicy();
    void liveRemoteWorkflows();
    void sshAgentPolicy();
    void liveSshAgentLifecycle();
    void credentialVaultPolicy();
    void credentialVaultProviderOutcomes();
    void liveCredentialVault();
    void projectIntegrationPolicy();
    void liveProjectProviders();
    void tmuxControlPolicy();
    void liveTmuxControl();
    void sandboxExtensionPolicy();
    void liveSandboxExtension();
    void teamRelayPolicy();
    void continuousProfileSync();
    void liveTeamRelayClient();
    void liveAccountProfileSync();
    void savedAccountPolicy();
    void liveRememberedAccount();
    void sessionSharingPolicy();
    void workflowStoreAndDraftPolicy();
    void sixelPreferenceAppliesToExistingSessions();
    void workspaceReviewAndRestore();
    void workspaceRestoresStackedPresentation();
    void workspaceCrashRecovery();
    void crossPaneSearchAndOneShotWatch();
    void groupInputPreflight();
    void groupInputSubmit();
    void groupInputKeyboardBroadcast();
    void groupInputRemoteKeyboardBroadcast();
    void recordingPrivacyAndReplay();
    void indexedReplayCheckpoints();
    void recordingRedactionExport();
    void marksAndExitWatch();
    void outputRulePrivacyAndCooldown();
    void workflowImportReview();
    void sshHostGroupsAndSavedRoute();
    void defaultKnownHostStoreInventory();
    void knownHostTrustInventoryAndRemoval();
    void runbookExecutionRecovery();
    void runbookGraphRollback();
    void runbookParametersAndParallel();
    void localSystemSnapshot();
    void localFileReviewAndConflict();
    void keepsActiveTabWhenRemovingAnother();
    void closesOtherAndFollowingTabsPreservingPins();

    void confirmsForegroundWork();
    void confirmsMultipleTabsBeforeClosingWindow();
    void confirmsDirectCommandAndClosesIdleShell();

    void preservesLaunchErrors();
    void preservesCrashedSession_data();
    void preservesCrashedSession();

    void removesNaturallyExitedSession_data();
    void removesNaturallyExitedSession();
    void inheritsWorkingDirectory();
    void moveAndLastUsedPreserveIdentity();
    void closesMixedPaneStates_data();
    void closesMixedPaneStates();
    void confirmsAllPanesInTab();
    void closingPaneKeepsSiblingRunning();
    void transfersRunningPane();

private:
    QString m_shellPreset;
};

void TabModelTest::initTestCase()
{
    TerminalSettings settings;
    TerminalPresets presets{&settings};
    QVERIFY(presets.savePreset(
        QStringLiteral("Test shell"),
        {.command = {QStringLiteral("/bin/sh"), QStringLiteral("-i")}, .environment = {QStringLiteral("ENV="), QStringLiteral("BASH_ENV=")}}));
    const auto preset = presets.preset(QStringLiteral("Test shell"));
    QVERIFY(preset);
    m_shellPreset = preset->id;
}

// Closing a tab finishes asynchronously after terminating a child that ignores HUP and TERM.
void TabModelTest::closesAsynchronously()
{
    TerminalSettings settings;
    settings.setDefaultPreset(m_shellPreset);
    settings.setConfirmCloseRunning(false);
    TerminalPresets presets{&settings};
    TabModel model{&settings, &presets};

    QSignalSpy closed{&model, &TabModel::allClosed};
    model.launchTab(
        {.command = QStringList{QStringLiteral("/bin/sh"), QStringLiteral("-c"), QStringLiteral("trap '' HUP TERM; printf 'READY\\n'; while :; do :; done")},
         .directory = QDir::tempPath()},
        {},
        false);
    QPointer<TerminalSession> session = model.currentSession();
    QSignalSpy exited{session, &TerminalSession::exited};
    connect(session, &TerminalSession::exited, this, [session] {
        QCOMPARE(session->state(), Session::State::Exited);
        QVERIFY(session->errorString().isEmpty());
    });
    QTRY_VERIFY_WITH_TIMEOUT(session->historyText().contains(QStringLiteral("READY")), 5000);
    model.closeTab(0);
    QCOMPARE(model.count(), 0);
    QVERIFY(session);
    QCOMPARE(closed.size(), 0);
    QTRY_COMPARE_WITH_TIMEOUT(closed.size(), 1, 5000);
    QCOMPARE(exited.size(), 1);
    QCOMPARE(exited.first().first().toInt(), 128 + SIGKILL);
    QTRY_VERIFY(session.isNull());
}

// A held tab retains its child's exit status and output until the user closes it.
void TabModelTest::recordingPrivacyAndReplay()
{
    TerminalSettings settings;
    settings.setDefaultPreset(m_shellPreset);
    TerminalPresets presets{&settings};
    TabModel model{&settings, &presets};
    QVERIFY(model.launchTab({.directory = QDir::tempPath()}));
    auto *session = model.currentSession();
    QTRY_COMPARE(session->state(), Session::State::Running);
    const auto before = RecordingStore::entries().size();
    session->setPrivatePane(true);
    QVERIFY(!session->startRecording());
    session->setPrivatePane(false);
    QVERIFY(session->startRecording());
    QVERIFY(session->recording());
    session->feed("BEFORE_PAUSE\r\n");
    session->pauseRecording(true);
    QVERIFY(session->recordingPaused());
    session->feed("NOT_RECORDED\r\n");
    session->pauseRecording(false);
    session->feed("AFTER_RESUME\r\n");
    session->setPrivatePane(true);
    QVERIFY(!session->recording());
    QVERIFY(!session->startRecording());
    const auto files = RecordingStore::entries();
    QCOMPARE(files.size(), before + 1);
    const auto id = files.first().toMap().value(QStringLiteral("id")).toString();
    RecordingStore::Recording data;
    QVERIFY(RecordingStore::read(id, data));
    QByteArray bytes;
    for (const auto &event : data.events) {
        bytes += event.output;
    }
    QVERIFY(bytes.contains("BEFORE_PAUSE"));
    QVERIFY(bytes.contains("AFTER_RESUME"));
    QVERIFY(!bytes.contains("NOT_RECORDED"));
    QVERIFY(!RecordingStore::read(QStringLiteral("../invalid"), data));
    RecordingPlayback player;
    QVERIFY(player.load(id));
    player.seek(player.duration());
    QTRY_VERIFY(!player.busy());
    QVERIFY(player.text().contains(QStringLiteral("AFTER_RESUME")));
    QVERIFY(!player.text().contains(QStringLiteral("NOT_RECORDED")));
    QVERIFY(player.hasScreen());QVERIFY(player.screen().width()>0);
    player.setSpeed(2.0);QCOMPARE(player.speed(),2.0);
    player.setSpeed(17.0);QCOMPARE(player.speed(),2.0);
    player.seek(0);QTRY_VERIFY(!player.busy());QVERIFY(player.hasScreen());
    QTemporaryDir castDir;
    QVERIFY(castDir.isValid());
    const auto castUrl=QUrl::fromLocalFile(castDir.filePath(QStringLiteral("visual.cast")));
    QVERIFY(!player.exportPortableRecording(id,castUrl,false));
    QVERIFY(player.exportPortableRecording(id,castUrl,true));
    QVERIFY(!player.exportPortableRecording(id,castUrl,true));
    QFile castFile(castUrl.toLocalFile());
    QVERIFY(castFile.open(QIODevice::ReadOnly));
    const QByteArray castBytes=castFile.readAll();
    const auto castHeader=QJsonDocument::fromJson(castBytes.left(castBytes.indexOf('\n'))).object();
    QCOMPARE(castHeader.value(QStringLiteral("version")).toInt(),3);
    QCOMPARE(castHeader.value(QStringLiteral("term")).toObject().value(QStringLiteral("cols")).toInt(),80);
    QCOMPARE(castHeader.value(QStringLiteral("term")).toObject().value(QStringLiteral("rows")).toInt(),24);
    QVERIFY(!castBytes.contains("NOT_RECORDED"));
    castFile.close();
    const auto castV2Url=QUrl::fromLocalFile(castDir.filePath(QStringLiteral("visual-v2.cast")));
    QVERIFY(player.exportPortableRecording(id,castV2Url,true,2));
    QFile castV2File(castV2Url.toLocalFile());
    QVERIFY(castV2File.open(QIODevice::ReadOnly));
    const auto castV2Header=QJsonDocument::fromJson(castV2File.readLine()).object();
    QCOMPARE(castV2Header.value(QStringLiteral("version")).toInt(),2);
    QCOMPARE(castV2Header.value(QStringLiteral("width")).toInt(),80);
    QCOMPARE(castV2Header.value(QStringLiteral("height")).toInt(),24);
    castV2File.close();
    const int beforeCastImport=RecordingStore::entries().size();
    QVERIFY(!player.importPortableRecording(castUrl,false));
    QVERIFY(player.importPortableRecording(castUrl,true));
    QCOMPARE(RecordingStore::entries().size(),beforeCastImport+1);
    QString importedId;
    for(const auto &entry:RecordingStore::entries()){
        const auto candidate=entry.toMap().value(QStringLiteral("id")).toString();
        if(candidate!=id){importedId=candidate;break;}
    }
    QVERIFY(!importedId.isEmpty());
    RecordingStore::Recording imported;
    QVERIFY(RecordingStore::read(importedId,imported));
    QVERIFY(!imported.wallClock);
    QByteArray importedBytes;
    for(const auto &event:imported.events)importedBytes+=event.output;
    QVERIFY(importedBytes.contains("AFTER_RESUME"));
    QVERIFY(!importedBytes.contains("NOT_RECORDED"));
    QVERIFY(player.load(importedId));
    player.seek(player.duration());
    QTRY_VERIFY(!player.busy());
    QVERIFY(player.text().contains(QStringLiteral("AFTER_RESUME")));

    const auto sampleUrl=QUrl::fromLocalFile(castDir.filePath(QStringLiteral("input-and-resize.cast")));
    QFile sample(sampleUrl.toLocalFile());
    QVERIFY(sample.open(QIODevice::WriteOnly));
    const QByteArray sampleData="{\"version\":2,\"width\":80,\"height\":24}\n[0.1,\"o\",\"PORTABLE_OK\\r\\n\"]\n[0.15,\"i\",\"INPUT_SECRET\"]\n[0.2,\"r\",\"90x30\"]\n[0.25,\"m\",\"chapter\"]\n";
    QCOMPARE(sample.write(sampleData),qint64(sampleData.size()));
    sample.close();
    const int beforeSampleImport=RecordingStore::entries().size();
    QVERIFY(player.importPortableRecording(sampleUrl,true));
    QCOMPARE(RecordingStore::entries().size(),beforeSampleImport+1);
    QString sampleId;
    for(const auto &entry:RecordingStore::entries()){
        const auto candidate=entry.toMap().value(QStringLiteral("id")).toString();
        if(candidate!=id&&candidate!=importedId){sampleId=candidate;break;}
    }
    QVERIFY(!sampleId.isEmpty());
    QVERIFY(RecordingStore::read(sampleId,imported));
    QCOMPARE(imported.duration,qint64(250));
    QVERIFY(std::any_of(imported.events.cbegin(),imported.events.cend(),[](const auto &event){return event.grid==QSize(90,30);}));
    importedBytes.clear();
    for(const auto &event:imported.events)importedBytes+=event.output;
    QVERIFY(importedBytes.contains("PORTABLE_OK"));
    QVERIFY(!importedBytes.contains("INPUT_SECRET"));
    const auto v3Url=QUrl::fromLocalFile(castDir.filePath(QStringLiteral("current-asciicast.cast")));
    QFile v3File(v3Url.toLocalFile());
    QVERIFY(v3File.open(QIODevice::WriteOnly));
    const QByteArray v3Data="{\"version\":3,\"term\":{\"cols\":80,\"rows\":24}}\n# v3 comments are ignored\n[0.1,\"o\",\"V3_PORTABLE_OK\\r\\n\"]\n[0.05,\"i\",\"V3_INPUT_SECRET\"]\n[0.05,\"r\",\"96x32\"]\n[0.1,\"m\",\"chapter\"]\n[0.0,\"x\",\"0\"]\n";
    QCOMPARE(v3File.write(v3Data),qint64(v3Data.size()));
    v3File.close();
    const int beforeV3Import=RecordingStore::entries().size();
    QVERIFY(player.importPortableRecording(v3Url,true));
    QCOMPARE(RecordingStore::entries().size(),beforeV3Import+1);
    QString v3Id;
    for(const auto &entry:RecordingStore::entries()){
        const auto candidate=entry.toMap().value(QStringLiteral("id")).toString();
        if(candidate!=id&&candidate!=importedId&&candidate!=sampleId){v3Id=candidate;break;}
    }
    QVERIFY(!v3Id.isEmpty());
    QVERIFY(RecordingStore::read(v3Id,imported));
    QCOMPARE(imported.duration,qint64(300));
    QVERIFY(std::any_of(imported.events.cbegin(),imported.events.cend(),[](const auto &event){return event.grid==QSize(96,32);}));
    QVERIFY(std::any_of(imported.events.cbegin(),imported.events.cend(),[](const auto &event){return event.marker&&event.markerLabel==QStringLiteral("chapter");}));
    QVERIFY(std::any_of(imported.events.cbegin(),imported.events.cend(),[](const auto &event){return event.exitStatus==QStringLiteral("0");}));
    importedBytes.clear();
    for(const auto &event:imported.events)importedBytes+=event.output;
    QVERIFY(importedBytes.contains("V3_PORTABLE_OK"));
    QVERIFY(!importedBytes.contains("V3_INPUT_SECRET"));
    QVERIFY(player.load(v3Id));
    QCOMPARE(player.markers().size(),1);
    QVERIFY(!player.markersTruncated());
    QCOMPARE(player.markers().first().toMap().value(QStringLiteral("label")).toString(),QStringLiteral("chapter"));
    player.seek(player.markers().first().toMap().value(QStringLiteral("time")).toLongLong());
    QTRY_VERIFY(!player.busy());
    const auto v3RoundTripUrl=QUrl::fromLocalFile(castDir.filePath(QStringLiteral("v3-roundtrip.cast")));
    QVERIFY(player.exportPortableRecording(v3Id,v3RoundTripUrl,true,3));
    QFile v3RoundTrip(v3RoundTripUrl.toLocalFile());
    QVERIFY(v3RoundTrip.open(QIODevice::ReadOnly));
    const auto v3RoundTripBytes=v3RoundTrip.readAll();
    QVERIFY(v3RoundTripBytes.contains("\"x\",\"0\""));
    QVERIFY(v3RoundTripBytes.contains("\"m\",\"chapter\""));
    const int beforeV2RoundTrip=RecordingStore::entries().size();
    QVERIFY(player.importPortableRecording(castV2Url,true));
    QCOMPARE(RecordingStore::entries().size(),beforeV2RoundTrip+1);
    QString v2RoundTripId;
    for(const auto &entry:RecordingStore::entries()){
        const auto candidate=entry.toMap().value(QStringLiteral("id")).toString();
        if(candidate!=id&&candidate!=importedId&&candidate!=sampleId&&candidate!=v3Id){v2RoundTripId=candidate;break;}
    }
    QVERIFY(!v2RoundTripId.isEmpty());
    QVERIFY(RecordingStore::read(v2RoundTripId,imported));
    importedBytes.clear();
    for(const auto &event:imported.events)importedBytes+=event.output;
    QVERIFY(importedBytes.contains("AFTER_RESUME"));
    const auto badCastUrl=QUrl::fromLocalFile(castDir.filePath(QStringLiteral("bad.cast")));
    QFile badCast(badCastUrl.toLocalFile());
    QVERIFY(badCast.open(QIODevice::WriteOnly));
    const QByteArray badData="{\"version\":2,\"width\":80,\"height\":24}\n[0.2,\"o\",\"later\"]\n[0.1,\"o\",\"earlier\"]\n";
    QCOMPARE(badCast.write(badData),qint64(badData.size()));
    badCast.close();
    const int beforeBadImport=RecordingStore::entries().size();
    QVERIFY(!player.importPortableRecording(badCastUrl,true));
    QCOMPARE(RecordingStore::entries().size(),beforeBadImport);
    QVERIFY(RecordingStore::remove(importedId));
    QVERIFY(RecordingStore::remove(sampleId));
    QVERIFY(RecordingStore::remove(v3Id));
    QVERIFY(RecordingStore::remove(v2RoundTripId));
    RecordingStore::Writer splitUtf8Writer;
    QVERIFY(splitUtf8Writer.start(QSize(80,24)));
    QVERIFY(splitUtf8Writer.appendAt(1,QByteArray::fromHex("e2")));
    QVERIFY(splitUtf8Writer.appendAt(2,QByteArray::fromHex("82ac")));
    QVERIFY(splitUtf8Writer.finish());
    const auto splitUtf8Id=splitUtf8Writer.id();
    const auto splitUtf8Url=QUrl::fromLocalFile(castDir.filePath(QStringLiteral("split-utf8.cast")));
    QVERIFY(player.exportPortableRecording(splitUtf8Id,splitUtf8Url,true));
    QFile splitUtf8File(splitUtf8Url.toLocalFile());
    QVERIFY(splitUtf8File.open(QIODevice::ReadOnly));
    QVERIFY(splitUtf8File.readLine().endsWith('\n'));
    const auto splitUtf8Event=QJsonDocument::fromJson(splitUtf8File.readLine()).array();
    QCOMPARE(splitUtf8Event.at(1).toString(),QStringLiteral("o"));
    QCOMPARE(splitUtf8Event.at(2).toString(),QString::fromUtf8("€"));
    QVERIFY(RecordingStore::remove(splitUtf8Id));
    player.clear();QVERIFY(!player.hasScreen());
    QVERIFY(RecordingStore::remove(id));
    QVERIFY(!session->startTimestampedLog(true)); // still private
    session->setPrivatePane(false);
    QVERIFY(!session->startTimestampedLog(false));
    QVERIFY(session->startTimestampedLog(true));
    session->feed("TIMESTAMPED\r\n");
    session->pauseRecording(true);
    session->feed("SECRET_PAUSE\r\n");
    session->stopRecording();
    const auto log=RecordingStore::entries().first().toMap();
    QVERIFY(log.value(QStringLiteral("wallClock")).toBool());
    const auto logId=log.value(QStringLiteral("id")).toString();
    QVERIFY(RecordingStore::read(logId,data));
    QVERIFY(data.wallClock);
    QVERIFY(!data.events.isEmpty());
    for(const auto &event:data.events)if(!event.output.isEmpty()){
        QVERIFY(QDateTime::fromString(event.receivedUtc,Qt::ISODateWithMs).isValid());
        QVERIFY(!event.output.contains("SECRET_PAUSE"));
    }
    QTemporaryDir logDir;
    QVERIFY(logDir.isValid());
    const auto output=QUrl::fromLocalFile(logDir.filePath(QStringLiteral("output.jsonl")));
    QVERIFY(!player.exportLiveLog(logId,output,false));
    QVERIFY(player.exportLiveLog(logId,output,true));
    QVERIFY(!player.exportLiveLog(logId,output,true));
    QFile exported(output.toLocalFile());
    QVERIFY(exported.open(QIODevice::ReadOnly));
    const auto json=exported.readAll();
    QVERIFY(json.contains("receivedUtc"));
    QVERIFY(json.contains(QByteArray("TIMESTAMPED\r\n").toBase64()));
    QVERIFY(!json.contains(QByteArray("SECRET_PAUSE\r\n").toBase64()));
    QVERIFY(RecordingStore::remove(logId));
    QVERIFY(!session->startRotatingLog(9,true));
    QVERIFY(!session->startRotatingLog(2,false));
    // Full-sized packet rotation must not duplicate chunks or lose the event
    // that crossed a segment boundary. Use the actual bounded file writer.
    RecordingStore::Writer writer;
    QVERIFY(!writer.start(QSize(80,24),false,0));
    QVERIFY(writer.start(QSize(80,24),true,2));
    QByteArray payload;
    for(int i=0;i<150;++i)payload.append(QByteArray(65536,'A'));
    QVERIFY(writer.append(payload));
    QCOMPARE(writer.segment(),2);
    QVERIFY(writer.resize(QSize(100,30)));
    QVERIFY(writer.finish());
    QCOMPARE(writer.savedSegments(),2);
    const auto rotated=RecordingStore::entries();
    QCOMPARE(rotated.size(),before+2);
    QByteArray recovered[2];
    QString ids[2];
    QString group;
    for(const auto &entry:rotated){
        const auto row=entry.toMap();
        if(row.value(QStringLiteral("group")).toString().isEmpty())continue;
        const auto segment=row.value(QStringLiteral("segment")).toInt();
        QVERIFY(segment>=1&&segment<=2);
        QVERIFY(RecordingStore::read(row.value(QStringLiteral("id")).toString(),data));
        if(group.isEmpty())group=data.group;
        QCOMPARE(data.group,group);
        QCOMPARE(data.segment,segment);
        for(const auto &event:data.events)recovered[segment-1]+=event.output;
        ids[segment-1]=row.value(QStringLiteral("id")).toString();
    }
    QVERIFY(!group.isEmpty());
    QCOMPARE(recovered[0]+recovered[1],payload);
    QVERIFY(player.load(ids[0])); // timestamped log segments remain individually replayable
    QVERIFY(player.loaded());
    player.clear();
    const auto combined=QUrl::fromLocalFile(logDir.filePath(QStringLiteral("combined.jsonl")));
    QVERIFY(!player.exportLogSegments({ids[1],ids[0]},combined,true));
    QVERIFY(!QFileInfo::exists(combined.toLocalFile()));
    QVERIFY(player.exportLogSegments({ids[0],ids[1]},combined,true));
    QFile combinedFile(combined.toLocalFile());
    QVERIFY(combinedFile.open(QIODevice::ReadOnly));
    const auto combinedHeader=combinedFile.readLine();
    QVERIFY(combinedHeader.contains("\"version\":2"));
    QVERIFY(combinedHeader.contains("\"segments\":2"));
    QVERIFY(RecordingStore::remove(ids[0]));
    QVERIFY(RecordingStore::remove(ids[1]));

    RecordingStore::Writer visualWriter;
    QVERIFY(visualWriter.start(QSize(80,24),false,2));
    QVERIFY(visualWriter.append(payload));
    QCOMPARE(visualWriter.segment(),2);
    QVERIFY(visualWriter.resize(QSize(100,30)));
    QVERIFY(visualWriter.finish());
    QString visualIds[2];
    QString visualGroup;
    for(const auto &entry:RecordingStore::entries()){
        const auto row=entry.toMap();
        const auto candidateGroup=row.value(QStringLiteral("group")).toString();
        if(candidateGroup.isEmpty())continue;
        RecordingStore::Recording candidate;
        QVERIFY(RecordingStore::read(row.value(QStringLiteral("id")).toString(),candidate));
        if(candidate.wallClock)continue;
        if(visualGroup.isEmpty())visualGroup=candidate.group;
        if(candidate.group!=visualGroup)continue;
        QVERIFY(candidate.segment>=1&&candidate.segment<=2);
        visualIds[candidate.segment-1]=row.value(QStringLiteral("id")).toString();
    }
    QVERIFY(!visualGroup.isEmpty());
    QVERIFY(!visualIds[0].isEmpty());
    QVERIFY(!visualIds[1].isEmpty());
    QVERIFY(RecordingStore::readCapture(visualIds[0],data));
    QVERIFY(data.captureComplete);
    QCOMPARE(data.captureSegments,2);
    QByteArray captureOutput;
    for(const auto &event:data.events)captureOutput+=event.output;
    QCOMPARE(captureOutput,payload);
    QVERIFY(player.load(visualIds[1])); // selecting either segment opens the complete visual capture
    QVERIFY(player.error().isEmpty());
    player.seek(player.duration());
    QTRY_VERIFY(!player.busy());
    QVERIFY(player.text().contains(QStringLiteral("AAAA")));
    const auto captureCast=QUrl::fromLocalFile(logDir.filePath(QStringLiteral("rotated-capture.cast")));
    QVERIFY(player.exportPortableRecording(visualIds[1],captureCast,true));
    QFile captureCastFile(captureCast.toLocalFile());
    QVERIFY(captureCastFile.open(QIODevice::ReadOnly));
    const auto captureHeader=QJsonDocument::fromJson(captureCastFile.readLine()).object();
    QCOMPARE(captureHeader.value(QStringLiteral("version")).toInt(),3);
    QByteArray exportedCaptureOutput;
    while(!captureCastFile.atEnd()){
        const auto captureEvent=QJsonDocument::fromJson(captureCastFile.readLine()).array();
        if(captureEvent.size()==3&&captureEvent.at(1).toString()==QStringLiteral("o"))
            exportedCaptureOutput+=captureEvent.at(2).toString().toUtf8();
    }
    QCOMPARE(exportedCaptureOutput,payload);
    QVERIFY(player.importPortableRecording(captureCast,true));
    QString importedCaptureId;
    for(const auto &entry:RecordingStore::entries()){
        const auto row=entry.toMap();
        if(row.value(QStringLiteral("group")).toString().isEmpty()
           ||row.value(QStringLiteral("group")).toString()==visualGroup||row.value(QStringLiteral("wallClock")).toBool())continue;
        importedCaptureId=row.value(QStringLiteral("id")).toString();
        break;
    }
    QVERIFY(!importedCaptureId.isEmpty());
    QVERIFY(RecordingStore::readCapture(importedCaptureId,data));
    QVERIFY(data.captureComplete);
    QByteArray importedCaptureOutput;
    for(const auto &event:data.events)importedCaptureOutput+=event.output;
    QCOMPARE(importedCaptureOutput,payload);
    player.clear();
    QVERIFY(RecordingStore::remove(visualIds[0]));
    QVERIFY(RecordingStore::remove(visualIds[1]));
    for(const auto &entry:RecordingStore::entries()){
        const auto row=entry.toMap();
        if(row.value(QStringLiteral("group")).toString()==data.group)
            QVERIFY(RecordingStore::remove(row.value(QStringLiteral("id")).toString()));
    }

}

void TabModelTest::localSystemSnapshot()
{
    const auto snapshot = LocalSystem::snapshot(QDir::tempPath());
    QVERIFY(!snapshot.value(QStringLiteral("os")).toString().isEmpty());
    QVERIFY(!snapshot.value(QStringLiteral("summary")).toString().isEmpty());
    QVERIFY(snapshot.value(QStringLiteral("diskValid")).toBool());
    const double diskUsed = snapshot.value(QStringLiteral("diskUsed")).toDouble();
    QVERIFY(diskUsed >= 0.0 && diskUsed <= 1.0);
#ifdef Q_OS_LINUX
    if (snapshot.value(QStringLiteral("processAvailable")).toBool()) {
        const auto processes = snapshot.value(QStringLiteral("processes")).toList();
        QVERIFY(processes.size() <= 512);
        for (const auto &entry : processes) {
            const auto process = entry.toMap();
            QVERIFY(process.value(QStringLiteral("pid")).toLongLong() > 0);
            QVERIFY(!process.contains(QStringLiteral("command")));
            QVERIFY(!process.contains(QStringLiteral("environment")));
        }
    }
#endif
}

void TabModelTest::localFileReviewAndConflict()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("sample.txt"));
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    QCOMPARE(file.write("first\r\nsecond\r\n"), 15);
    file.close();
    const auto listed = LocalFiles::list(dir.path(), false);
    QVERIFY(listed.value(QStringLiteral("ok")).toBool());
    QCOMPARE(listed.value(QStringLiteral("entries")).toList().size(), 1);
    const auto reviewed = LocalFiles::preview(path);
    QVERIFY(reviewed.value(QStringLiteral("ok")).toBool());
    QVERIFY(reviewed.value(QStringLiteral("editable")).toBool());
    QCOMPARE(reviewed.value(QStringLiteral("text")).toString(), QStringLiteral("first\nsecond\n"));
    const auto rev = reviewed.value(QStringLiteral("revision")).toString();
    QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    QCOMPARE(file.write("external"), 8);
    file.close();
    QVERIFY(!LocalFiles::save(path, rev, QStringLiteral("new")).value(QStringLiteral("ok")).toBool());
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), QByteArray("external"));
    file.close();
    const auto updated = LocalFiles::preview(path);
    QVERIFY(LocalFiles::save(path, updated.value(QStringLiteral("revision")).toString(), QStringLiteral("reviewed\n")).value(QStringLiteral("ok")).toBool());
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), QByteArray("reviewed\n"));
    file.close();
    const QString link = dir.filePath(QStringLiteral("link.txt"));
    QVERIFY(QFile::link(path, link));
    QVERIFY(!LocalFiles::preview(link).value(QStringLiteral("ok")).toBool());
    QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    QCOMPARE(file.write(QByteArray("a\0b", 3)), 3);
    file.close();
    QVERIFY(!LocalFiles::preview(path).value(QStringLiteral("ok")).toBool());
}

void TabModelTest::indexedReplayCheckpoints()
{
    RecordingStore::Writer writer;
    QVERIFY(writer.start(QSize(80, 24)));
    for (int index = 0; index < 240; ++index) {
        const qint64 time = qint64(index) * 100;
        if (time == 9500)
            QVERIFY(writer.resizeAt(time, QSize(96, 30)));
        QVERIFY(writer.appendAt(time, QByteArray("line-") + QByteArray::number(index).rightJustified(3, '0') + "\r\n"));
    }
    QVERIFY(writer.finish());
    const QString id = writer.id();
    const auto cleanup = qScopeGuard([&] { (void)RecordingStore::remove(id); });

    RecordingPlayback indexed;
    QVERIFY(indexed.load(id));
    indexed.seek(indexed.duration());
    QTRY_VERIFY_WITH_TIMEOUT(!indexed.busy(), 5000);
    QVERIFY(indexed.checkpointCount() >= 2);

    indexed.seek(14500);
    QTRY_VERIFY_WITH_TIMEOUT(!indexed.busy(), 5000);
    QCOMPARE(indexed.position(), qint64(14500));
    QVERIFY(indexed.text().contains(QStringLiteral("line-144")));

    RecordingPlayback cleanReplay;
    QVERIFY(cleanReplay.load(id));
    cleanReplay.seek(14500);
    QTRY_VERIFY_WITH_TIMEOUT(!cleanReplay.busy(), 5000);
    QCOMPARE(indexed.text(), cleanReplay.text());
    QVERIFY(indexed.screen() == cleanReplay.screen());
}

void TabModelTest::recordingRedactionExport()
{
    RecordingStore::Writer writer;
    QVERIFY(writer.start(QSize(80, 24)));
    QVERIFY(writer.appendAt(1000, QByteArray("token=sec")));
    QVERIFY(writer.appendAt(1010, QByteArray("ret-123\r\n")));
    QVERIFY(writer.markerAt(1050, QStringLiteral("reviewed checkpoint")));
    QVERIFY(writer.resizeAt(1100, QSize(90, 30)));
    QVERIFY(writer.appendAt(1200, QByteArray("safe output\r\n")));
    QVERIFY(writer.finish());
    const QString id = writer.id();
    const auto cleanup = qScopeGuard([&] { (void)RecordingStore::remove(id); });

    RecordingStore::Recording original;
    QVERIFY(RecordingStore::read(id, original));
    const QStringList terms{QStringLiteral("secret-123")};
    RecordingPlayback player;
    const auto preview = player.previewRedactedPortableRecording(id, terms);
    QVERIFY(preview.value(QStringLiteral("valid")).toBool());
    QCOMPARE(preview.value(QStringLiteral("replacements")).toInt(), 1);
    QVERIFY(!preview.value(QStringLiteral("preview")).toString().contains(QStringLiteral("secret-123")));
    QVERIFY(preview.value(QStringLiteral("preview")).toString().contains(QStringLiteral("[REDACTED]")));
    const QString revision = preview.value(QStringLiteral("revision")).toString();
    QVERIFY(!revision.isEmpty());

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const auto staleUrl = QUrl::fromLocalFile(dir.filePath(QStringLiteral("stale.cast")));
    QVERIFY(!player.exportRedactedPortableRecording(id, staleUrl, true, 3, {QStringLiteral("different")}, revision));
    QVERIFY(!QFileInfo::exists(staleUrl.toLocalFile()));

    const auto destination = QUrl::fromLocalFile(dir.filePath(QStringLiteral("redacted.cast")));
    QVERIFY(player.exportRedactedPortableRecording(id, destination, true, 3, terms, revision));
    QFile file(destination.toLocalFile());
    QVERIFY(file.open(QIODevice::ReadOnly));
    const auto header = QJsonDocument::fromJson(file.readLine()).object();
    QCOMPARE(header.value(QStringLiteral("version")).toInt(), 3);
    QByteArray exportedOutput;
    bool markerPreserved{};
    bool resizePreserved{};
    while (!file.atEnd()) {
        const auto event = QJsonDocument::fromJson(file.readLine()).array();
        if (event.size() != 3)
            continue;
        const auto code = event.at(1).toString();
        if (code == QStringLiteral("o"))
            exportedOutput += event.at(2).toString().toUtf8();
        else if (code == QStringLiteral("m"))
            markerPreserved = event.at(2).toString() == QStringLiteral("reviewed checkpoint");
        else if (code == QStringLiteral("r"))
            resizePreserved = event.at(2).toString() == QStringLiteral("90x30");
    }
    QVERIFY(exportedOutput.contains("[REDACTED]"));
    QVERIFY(!exportedOutput.contains("secret-123"));
    QVERIFY(exportedOutput.contains("safe output"));
    QVERIFY(markerPreserved);
    QVERIFY(resizePreserved);

    RecordingStore::Recording after;
    QVERIFY(RecordingStore::read(id, after));
    QCOMPARE(after.events.size(), original.events.size());
    for (qsizetype index = 0; index < original.events.size(); ++index)
        QCOMPARE(after.events[index].output, original.events[index].output);
}

void TabModelTest::workflowImportReview()
{
    using namespace WorkflowStore;
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const auto url = QUrl::fromLocalFile(dir.filePath(QStringLiteral("portable.json")));
    const auto name = QStringLiteral("Portable example");
    QVERIFY(saveSnippet(name, QStringLiteral("original {{path}}"), QStringLiteral("Release"), {QStringLiteral("shell"), QStringLiteral("git")}));
    QVERIFY(exportFile(Kind::Snippets, url));
    QVERIFY(saveSnippet(name, QStringLiteral("new local"), QStringLiteral("Local"), {QStringLiteral("draft")}));
    auto review = reviewImport(Kind::Snippets, url);
    QVERIFY(review.value(QStringLiteral("valid")).toBool());
    QCOMPARE(review.value(QStringLiteral("entries")).toList().first().toMap().value(QStringLiteral("status")).toString(), QStringLiteral("conflict"));
    auto revision = review.value(QStringLiteral("revision")).toString();
    QVERIFY(!importFile(Kind::Snippets, url, revision, {name}, false));
    QCOMPARE(entries(Kind::Snippets).first().toMap().value(QStringLiteral("value")).toString(), QStringLiteral("new local"));
    QVERIFY(!reviewImport(Kind::Hosts, url).value(QStringLiteral("valid")).toBool());
    QVERIFY(saveSnippet(name, QStringLiteral("external local change"), QStringLiteral("Other"), {QStringLiteral("changed")}));
    QVERIFY(!importFile(Kind::Snippets, url, revision, {name}, true));
    review = reviewImport(Kind::Snippets, url);
    revision = review.value(QStringLiteral("revision")).toString();
    QVERIFY(importFile(Kind::Snippets, url, revision, {name}, true));
    const auto restored = entries(Kind::Snippets).first().toMap();
    QCOMPARE(restored.value(QStringLiteral("value")).toString(), QStringLiteral("original {{path}}"));
    QCOMPARE(restored.value(QStringLiteral("group")).toString(), QStringLiteral("Release"));
    QCOMPARE(restored.value(QStringLiteral("tags")).toStringList(), QStringList({QStringLiteral("shell"), QStringLiteral("git")}));
    QVERIFY(!saveSnippet(name, QStringLiteral("invalid tags"), QStringLiteral("Release"),
        {QStringLiteral("duplicate"), QStringLiteral("DUPLICATE")}));
    QVERIFY(!saveSnippet(name, QStringLiteral("invalid group"), QString(65, QLatin1Char('g')), {}));
    QVERIFY(remove(Kind::Snippets, name));
    review = reviewImport(Kind::Snippets, url);
    QVERIFY(importFile(Kind::Snippets, url, review.value(QStringLiteral("revision")).toString(), {name}, false));
    QVERIFY(remove(Kind::Snippets, name));
}

void TabModelTest::sshHostGroupsAndSavedRoute()
{
    using namespace WorkflowStore;
    const auto suffix = QUuid::createUuid().toString(QUuid::WithoutBraces);
    const auto parent = QStringLiteral("Parity-") + suffix;
    const auto child = parent + QStringLiteral("/West");
    const auto host = QStringLiteral("Parity host ") + suffix;
    const auto explicitHost = QStringLiteral("Explicit user host ") + suffix;
    const auto hostPortOverride = QStringLiteral("Per-host port override ") + suffix;
    const QString identityFile = QStringLiteral("/tmp/kwing-fixture-identity");
    const QString certificateFile = QStringLiteral("/tmp/kwing-fixture-identity-cert.pub");
    const auto cleanup = qScopeGuard([&] {
        Q_UNUSED(remove(Kind::Hosts, host));
        Q_UNUSED(remove(Kind::Hosts, explicitHost));
        Q_UNUSED(remove(Kind::Hosts, hostPortOverride));
        Q_UNUSED(saveHostGroup(child, {}, 0, {}));
        Q_UNUSED(saveHostGroup(parent, {}, 0, {}));
    });

    QVERIFY(saveHostGroup(parent, QStringLiteral("team-user"), 2200, QStringLiteral("edge-gateway")));
    QVERIFY(saveHostGroup(child, {}, 2222, {}));
    QVERIFY(saveHost(host, QStringLiteral("app-west.example"), child,
                     {QStringLiteral("production"), QStringLiteral("database")},
                     identityFile, certificateFile, QStringLiteral("SSH_AUTH_SOCK")));
    QVERIFY(!saveHost(host, QStringLiteral("app-west.example"), child,
                      {QStringLiteral("duplicate"), QStringLiteral("DUPLICATE")}));
    QVERIFY(!saveHost(host, QStringLiteral("app-west.example"), child, {}, QStringLiteral("relative-key")));

    const auto listed = entries(Kind::Hosts);
    const auto saved = std::find_if(listed.cbegin(), listed.cend(), [&host](const QVariant &item) {
        return item.toMap().value(QStringLiteral("name")).toString() == host;
    });
    QVERIFY(saved != listed.cend());
    QCOMPARE(saved->toMap().value(QStringLiteral("group")).toString(), child);
    QCOMPARE(saved->toMap().value(QStringLiteral("tags")).toStringList(),
             QStringList({QStringLiteral("production"), QStringLiteral("database")}));
    QCOMPARE(saved->toMap().value(QStringLiteral("identityFile")).toString(), identityFile);
    QCOMPARE(saved->toMap().value(QStringLiteral("certificateFile")).toString(), certificateFile);
    QCOMPARE(saved->toMap().value(QStringLiteral("identityAgent")).toString(), QStringLiteral("SSH_AUTH_SOCK"));

    const auto inherited = hostGroupSettings(child);
    QCOMPARE(inherited.value(QStringLiteral("user")).toString(), QStringLiteral("team-user"));
    QCOMPARE(inherited.value(QStringLiteral("userSource")).toString(), parent);
    QCOMPARE(inherited.value(QStringLiteral("port")).toInt(), 2222);
    QCOMPARE(inherited.value(QStringLiteral("portSource")).toString(), child);
    QCOMPARE(inherited.value(QStringLiteral("jumpHost")).toString(), QStringLiteral("edge-gateway"));
    QCOMPARE(inherited.value(QStringLiteral("jumpSource")).toString(), parent);
    QCOMPARE(savedSshCommand(host, false),
             (QStringList{QStringLiteral("ssh"), QStringLiteral("-i"), identityFile,
                          QStringLiteral("-o"), QStringLiteral("IdentitiesOnly=yes"),
                          QStringLiteral("-o"), QStringLiteral("CertificateFile=%1").arg(certificateFile),
                          QStringLiteral("-o"), QStringLiteral("IdentityAgent=SSH_AUTH_SOCK"),
                          QStringLiteral("-l"), QStringLiteral("team-user"),
                          QStringLiteral("-p"), QStringLiteral("2222"), QStringLiteral("-J"),
                          QStringLiteral("edge-gateway"), QStringLiteral("app-west.example")}));
    const auto reconnect = savedSshCommand(host, true);
    QVERIFY(reconnect.size() > 8);
    QCOMPARE(reconnect.first(), QStringLiteral("ssh"));
    QCOMPARE(reconnect.last(), QStringLiteral("app-west.example"));
    QVERIFY(reconnect.contains(QStringLiteral("-tt")));
    QVERIFY(reconnect.contains(QStringLiteral("StrictHostKeyChecking=yes")));
    QVERIFY(saveHost(explicitHost, QStringLiteral("named-user@app-west.example"), child, {}));
    const auto explicitCommand = savedSshCommand(explicitHost, false);
    QVERIFY(!explicitCommand.contains(QStringLiteral("-l")));
    QVERIFY(explicitCommand.contains(QStringLiteral("named-user@app-west.example")));

    QVERIFY(saveHost(hostPortOverride, QStringLiteral("special-port.example"), child, {}, {}, {}, {}, 2209));
    const auto portCommand = savedSshCommand(hostPortOverride, false);
    QVERIFY(!saveHost(hostPortOverride, QStringLiteral("would-overwrite.example"), child, {}, {}, {}, {}, 2223, false));
    QCOMPARE(savedSshCommand(hostPortOverride, false), portCommand);
    QCOMPARE(portCommand, (QStringList{QStringLiteral("ssh"), QStringLiteral("-l"), QStringLiteral("team-user"),
        QStringLiteral("-p"), QStringLiteral("2209"), QStringLiteral("-J"), QStringLiteral("edge-gateway"),
        QStringLiteral("special-port.example")}));
    QVERIFY(!saveHost(hostPortOverride, QStringLiteral("special-port.example"), child, {}, {}, {}, {}, 65536));
    QVERIFY(!saveHost(hostPortOverride, QStringLiteral("special-port.example"), child, {}, {}, {}, {}, -1));
    const auto hostsWithPort = entries(Kind::Hosts);
    const auto hostWithPort = std::find_if(hostsWithPort.cbegin(), hostsWithPort.cend(),
        [&hostPortOverride](const QVariant &item) { return item.toMap().value(QStringLiteral("name")).toString() == hostPortOverride; });
    QVERIFY(hostWithPort != hostsWithPort.cend());
    QCOMPARE(hostWithPort->toMap().value(QStringLiteral("port")).toInt(), 2209);
    const auto portPortable = portableEntry(Kind::Hosts, hostPortOverride);
    QVERIFY(!portPortable.isEmpty());
    QVERIFY(portPortable.contains("\"port\":2209"));
    QVERIFY(remove(Kind::Hosts, hostPortOverride));
    const auto portReview = reviewImportBytes(Kind::Hosts, portPortable);
    QVERIFY(portReview.value(QStringLiteral("valid")).toBool());
    QVERIFY(importBytes(Kind::Hosts, portPortable, portReview.value(QStringLiteral("revision")).toString(),
                        {hostPortOverride}, false));
    QCOMPARE(savedSshCommand(hostPortOverride, false), portCommand);

    QCOMPARE(savedRemoteCommand(host, QStringLiteral("sftp"), 0, {}, 0),
             (QStringList{QStringLiteral("sftp"), QStringLiteral("-i"), identityFile,
                          QStringLiteral("-o"), QStringLiteral("IdentitiesOnly=yes"),
                          QStringLiteral("-o"), QStringLiteral("CertificateFile=%1").arg(certificateFile),
                          QStringLiteral("-o"), QStringLiteral("IdentityAgent=SSH_AUTH_SOCK"),
                          QStringLiteral("-P"), QStringLiteral("2222"), QStringLiteral("-J"),
                          QStringLiteral("edge-gateway"), QStringLiteral("team-user@app-west.example")}));
    const auto mosh = savedRemoteCommand(host, QStringLiteral("mosh"), 0, {}, 0);
    QCOMPARE(mosh.size(), 3);
    QCOMPARE(mosh.first(), QStringLiteral("mosh"));
    QCOMPARE(mosh.last(), QStringLiteral("app-west.example"));
    QCOMPARE(mosh.at(1), QStringLiteral("--ssh='ssh' '-i' '%1' '-o' 'IdentitiesOnly=yes' '-o' 'CertificateFile=%2' "
                                       "'-o' 'IdentityAgent=SSH_AUTH_SOCK' '-l' 'team-user' '-p' '2222' '-J' 'edge-gateway'")
                           .arg(identityFile, certificateFile));
    const auto forward = savedRemoteCommand(host, QStringLiteral("forward"), 8080,
                                            QStringLiteral("127.0.0.1"), 8443);
    QCOMPARE(forward, (QStringList{QStringLiteral("ssh"), QStringLiteral("-N"), QStringLiteral("-T"),
                                   QStringLiteral("-o"), QStringLiteral("ExitOnForwardFailure=yes"),
                                   QStringLiteral("-L"), QStringLiteral("127.0.0.1:8080:127.0.0.1:8443"),
                                   QStringLiteral("-i"), identityFile, QStringLiteral("-o"),
                                   QStringLiteral("IdentitiesOnly=yes"), QStringLiteral("-o"),
                                   QStringLiteral("CertificateFile=%1").arg(certificateFile), QStringLiteral("-o"),
                                   QStringLiteral("IdentityAgent=SSH_AUTH_SOCK"), QStringLiteral("-l"),
                                   QStringLiteral("team-user"), QStringLiteral("-p"), QStringLiteral("2222"),
                                   QStringLiteral("-J"), QStringLiteral("edge-gateway"), QStringLiteral("app-west.example")}));
    const auto socks = savedRemoteCommand(host, QStringLiteral("socks"), 9050, {}, 0);
    QCOMPARE(socks, (QStringList{QStringLiteral("ssh"), QStringLiteral("-N"), QStringLiteral("-T"),
                                 QStringLiteral("-o"), QStringLiteral("ExitOnForwardFailure=yes"),
                                 QStringLiteral("-D"), QStringLiteral("127.0.0.1:9050"),
                                 QStringLiteral("-i"), identityFile, QStringLiteral("-o"),
                                 QStringLiteral("IdentitiesOnly=yes"), QStringLiteral("-o"),
                                 QStringLiteral("CertificateFile=%1").arg(certificateFile), QStringLiteral("-o"),
                                 QStringLiteral("IdentityAgent=SSH_AUTH_SOCK"), QStringLiteral("-l"),
                                 QStringLiteral("team-user"), QStringLiteral("-p"), QStringLiteral("2222"),
                                 QStringLiteral("-J"), QStringLiteral("edge-gateway"), QStringLiteral("app-west.example")}));
    QVERIFY(savedRemoteCommand(host, QStringLiteral("telnet"), 0, {}, 0).isEmpty());
    QVERIFY(savedRemoteCommand(host, QStringLiteral("socks"), 0, {}, 0).isEmpty());
    const auto explicitSftp = savedRemoteCommand(explicitHost, QStringLiteral("sftp"), 0, {}, 0);
    QVERIFY(!explicitSftp.contains(QStringLiteral("-l")));
    QCOMPARE(explicitSftp.last(), QStringLiteral("named-user@app-west.example"));

    const QString trickyIdentity = QStringLiteral("/tmp/keys/team key/it's-key.pub");
    QVERIFY(saveHost(host, QStringLiteral("app-west.example"), child, {}, trickyIdentity,
                     certificateFile, QStringLiteral("SSH_AUTH_SOCK")));
    const auto quotedMosh = savedRemoteCommand(host, QStringLiteral("mosh"), 0, {}, 0);
    QVERIFY(quotedMosh.at(1).contains(QStringLiteral("'/tmp/keys/team key/it'\\''s-key.pub'")));
    QVERIFY(saveHost(host, QStringLiteral("app-west.example"), child,
                     {QStringLiteral("production"), QStringLiteral("database")},
                     identityFile, certificateFile, QStringLiteral("SSH_AUTH_SOCK")));

    const auto portable = portableEntry(Kind::Hosts, host);
    QVERIFY(!portable.isEmpty());
    QVERIFY(portable.contains("\"localAuthenticationOmitted\":true"));
    QVERIFY(!portable.contains(identityFile.toUtf8()));
    QVERIFY(!portable.contains(certificateFile.toUtf8()));
    QVERIFY(!portable.contains("SSH_AUTH_SOCK"));
    QTemporaryDir exportDirectory;
    QVERIFY(exportDirectory.isValid());
    const auto exportUrl = QUrl::fromLocalFile(exportDirectory.filePath(QStringLiteral("hosts.json")));
    QVERIFY(exportFile(Kind::Hosts, exportUrl));
    QFile exportedHosts(exportUrl.toLocalFile());
    QVERIFY(exportedHosts.open(QIODevice::ReadOnly));
    const auto exportedBytes = exportedHosts.readAll();
    QVERIFY(exportedBytes.contains("localAuthenticationOmitted"));
    QVERIFY(!exportedBytes.contains(identityFile.toUtf8()));
    QVERIFY(!exportedBytes.contains(certificateFile.toUtf8()));
    QVERIFY(saveHost(host, QStringLiteral("app-west.example"), child,
                     {QStringLiteral("production"), QStringLiteral("database")},
                     QStringLiteral("/tmp/local-rotated-key"), {}, QStringLiteral("none")));
    auto localReview = reviewImportBytes(Kind::Hosts, portable);
    QVERIFY(localReview.value(QStringLiteral("valid")).toBool());
    QCOMPARE(localReview.value(QStringLiteral("entries")).toList().first().toMap().value(QStringLiteral("status")).toString(),
             QStringLiteral("same"));
    QVERIFY(localReview.value(QStringLiteral("entries")).toList().first().toMap().value(QStringLiteral("localAuthenticationOmitted")).toBool());
    QVERIFY(importBytes(Kind::Hosts, portable, localReview.value(QStringLiteral("revision")).toString(), {host}, false));
    const auto afterPortableUpdate = entries(Kind::Hosts);
    const auto keptProfile = std::find_if(afterPortableUpdate.cbegin(), afterPortableUpdate.cend(), [&host](const QVariant &item) {
        return item.toMap().value(QStringLiteral("name")).toString() == host;
    });
    QVERIFY(keptProfile != afterPortableUpdate.cend());
    QCOMPARE(keptProfile->toMap().value(QStringLiteral("identityFile")).toString(), QStringLiteral("/tmp/local-rotated-key"));
    QCOMPARE(keptProfile->toMap().value(QStringLiteral("identityAgent")).toString(), QStringLiteral("none"));
    QCOMPARE(remove(Kind::Hosts, host), true);
    QVERIFY(saveHostGroup(child, QStringLiteral("local-user"), 2201, QStringLiteral("local-gateway")));
    auto review = reviewImportBytes(Kind::Hosts, portable);
    QVERIFY(review.value(QStringLiteral("valid")).toBool());
    const auto row = review.value(QStringLiteral("entries")).toList().first().toMap();
    QCOMPARE(row.value(QStringLiteral("status")).toString(), QStringLiteral("conflict"));
    QVERIFY(row.value(QStringLiteral("groupSettingsConflict")).toBool());
    const auto revision = review.value(QStringLiteral("revision")).toString();
    QVERIFY(!importBytes(Kind::Hosts, portable, revision, {host}, false));
    review = reviewImportBytes(Kind::Hosts, portable);
    QVERIFY(importBytes(Kind::Hosts, portable, review.value(QStringLiteral("revision")).toString(), {host}, true));

    const auto restoredEntries = entries(Kind::Hosts);
    const auto restoredHost = std::find_if(restoredEntries.cbegin(), restoredEntries.cend(), [&host](const QVariant &item) {
        return item.toMap().value(QStringLiteral("name")).toString() == host;
    });
    QVERIFY(restoredHost != restoredEntries.cend());
    QCOMPARE(restoredHost->toMap().value(QStringLiteral("group")).toString(), child);
    QCOMPARE(restoredHost->toMap().value(QStringLiteral("tags")).toStringList(),
             QStringList({QStringLiteral("production"), QStringLiteral("database")}));
    QCOMPARE(restoredHost->toMap().value(QStringLiteral("identityFile")).toString(), QString{});
    const auto restoredSettings = hostGroupSettings(child);
    QCOMPARE(restoredSettings.value(QStringLiteral("user")).toString(), QStringLiteral("team-user"));
    QCOMPARE(restoredSettings.value(QStringLiteral("port")).toInt(), 2222);
    QCOMPARE(restoredSettings.value(QStringLiteral("jumpHost")).toString(), QStringLiteral("edge-gateway"));
}

void TabModelTest::defaultKnownHostStoreInventory()
{
    if (QStandardPaths::findExecutable(QStringLiteral("ssh")).isEmpty()) QSKIP("OpenSSH ssh is unavailable");
    const auto stores = WorkflowStore::defaultKnownHostFiles();
    QVERIFY(!stores.isEmpty());
    QSet<QString> scopes;
    QSet<QString> paths;
    for (const auto &item : stores) {
        const auto store = item.toMap();
        const auto scope = store.value(QStringLiteral("scope")).toString();
        const auto path = store.value(QStringLiteral("path")).toString();
        QVERIFY(scope == QLatin1String("user") || scope == QLatin1String("global"));
        QVERIFY(QDir::isAbsolutePath(path));
        QVERIFY(!paths.contains(scope + QLatin1Char('\n') + path));
        paths.insert(scope + QLatin1Char('\n') + path);
        scopes.insert(scope);
    }
    QVERIFY(scopes.contains(QStringLiteral("user")));
    QVERIFY(scopes.contains(QStringLiteral("global")));
}

void TabModelTest::knownHostTrustInventoryAndRemoval()
{
    const auto sshKeygen = QStandardPaths::findExecutable(QStringLiteral("ssh-keygen"));
    if (sshKeygen.isEmpty()) QSKIP("OpenSSH ssh-keygen is unavailable");
    QTemporaryDir fixture;
    QVERIFY(fixture.isValid());
    const auto keyFile = fixture.filePath(QStringLiteral("fixture-key"));
    const auto knownHosts = fixture.filePath(QStringLiteral("known_hosts"));
    QProcess generate;
    generate.start(sshKeygen, {QStringLiteral("-q"), QStringLiteral("-t"), QStringLiteral("ed25519"),
                              QStringLiteral("-N"), QString{}, QStringLiteral("-f"), keyFile});
    QVERIFY(generate.waitForStarted(1000));
    QVERIFY(generate.waitForFinished(5000));
    QCOMPARE(generate.exitStatus(), QProcess::NormalExit);
    QCOMPARE(generate.exitCode(), 0);
    QFile publicKeyFile(keyFile + QStringLiteral(".pub"));
    QVERIFY(publicKeyFile.open(QIODevice::ReadOnly));
    const auto publicKey = QString::fromUtf8(publicKeyFile.readAll()).simplified().split(QLatin1Char(' '));
    QVERIFY(publicKey.size() >= 2);
    QFile knownHostsFile(knownHosts);
    QVERIFY(knownHostsFile.open(QIODevice::WriteOnly));
    const auto hostLine = QStringLiteral("[fixture.example]:2222 %1 %2 local-fixture\n").arg(publicKey.at(0), publicKey.at(1)).toUtf8();
    QCOMPARE(knownHostsFile.write(hostLine), hostLine.size());
    knownHostsFile.close();

    auto review = WorkflowStore::knownHostKeyReview(QStringLiteral("user@fixture.example"), 2222, knownHosts);
    QVERIFY(review.value(QStringLiteral("valid")).toBool());
    QCOMPARE(review.value(QStringLiteral("status")).toString(), QStringLiteral("trusted"));
    QCOMPARE(review.value(QStringLiteral("target")).toString(), QStringLiteral("[fixture.example]:2222"));
    auto keys = review.value(QStringLiteral("keys")).toList();
    QCOMPARE(keys.size(), 1);
    QCOMPARE(keys.first().toMap().value(QStringLiteral("type")).toString(), QStringLiteral("ssh-ed25519"));
    QVERIFY(keys.first().toMap().value(QStringLiteral("fingerprint")).toString().startsWith(QStringLiteral("SHA256:")));

    const auto customKnownHosts = fixture.filePath(QStringLiteral("custom-known-hosts"));
    QFile customKnownHostsFile(customKnownHosts);
    QVERIFY(customKnownHostsFile.open(QIODevice::WriteOnly));
    const auto aliasLine = QStringLiteral("[vault-route]:2222 %1 %2 selected-store\n").arg(publicKey.at(0), publicKey.at(1)).toUtf8();
    QCOMPARE(customKnownHostsFile.write(aliasLine), aliasLine.size());
    customKnownHostsFile.close();
    auto aliasReview = WorkflowStore::knownHostKeyReview(QStringLiteral("user@fixture.example"), 2222,
                                                         customKnownHosts, QStringLiteral("vault-route"));
    QVERIFY(aliasReview.value(QStringLiteral("valid")).toBool());
    QCOMPARE(aliasReview.value(QStringLiteral("target")).toString(), QStringLiteral("[vault-route]:2222"));
    QCOMPARE(aliasReview.value(QStringLiteral("keys")).toList().size(), 1);
    const auto aliasRevision = aliasReview.value(QStringLiteral("revision")).toString();
    QVERIFY(WorkflowStore::removeKnownHostKeys(QStringLiteral("user@fixture.example"), 2222,
                                               aliasRevision, true, customKnownHosts, QStringLiteral("vault-route")));
    QVERIFY(QFileInfo::exists(customKnownHosts + QStringLiteral(".old")));
    QVERIFY(!WorkflowStore::knownHostKeyReview(QStringLiteral("user@fixture.example"), 2222,
                                               customKnownHosts, QStringLiteral("bad alias")).value(QStringLiteral("valid")).toBool());

    QProcess hashHosts;
    hashHosts.start(sshKeygen, {QStringLiteral("-H"), QStringLiteral("-f"), knownHosts});
    QVERIFY(hashHosts.waitForStarted(1000));
    QVERIFY(hashHosts.waitForFinished(5000));
    QCOMPARE(hashHosts.exitStatus(), QProcess::NormalExit);
    QCOMPARE(hashHosts.exitCode(), 0);
    QVERIFY(QFile::remove(knownHosts + QStringLiteral(".old")));
    review = WorkflowStore::knownHostKeyReview(QStringLiteral("user@fixture.example"), 2222, knownHosts);
    QVERIFY(review.value(QStringLiteral("valid")).toBool());
    QCOMPARE(review.value(QStringLiteral("status")).toString(), QStringLiteral("trusted"));
    QCOMPARE(review.value(QStringLiteral("keys")).toList().size(), 1);
    const auto staleRevision = review.value(QStringLiteral("revision")).toString();

    QVERIFY(knownHostsFile.open(QIODevice::Append));
    const QByteArray concurrentEdit{"# concurrent local edit\n"};
    QCOMPARE(knownHostsFile.write(concurrentEdit), concurrentEdit.size());
    knownHostsFile.close();
    QVERIFY(!WorkflowStore::removeKnownHostKeys(QStringLiteral("user@fixture.example"), 2222,
                                                staleRevision, true, knownHosts));
    review = WorkflowStore::knownHostKeyReview(QStringLiteral("user@fixture.example"), 2222, knownHosts);
    const auto currentRevision = review.value(QStringLiteral("revision")).toString();
    QVERIFY(!WorkflowStore::removeKnownHostKeys(QStringLiteral("user@fixture.example"), 2222,
                                                currentRevision, false, knownHosts));
    QVERIFY(WorkflowStore::removeKnownHostKeys(QStringLiteral("user@fixture.example"), 2222,
                                               currentRevision, true, knownHosts));
    QVERIFY(QFileInfo::exists(knownHosts + QStringLiteral(".old")));
    review = WorkflowStore::knownHostKeyReview(QStringLiteral("user@fixture.example"), 2222, knownHosts);
    QVERIFY(review.value(QStringLiteral("valid")).toBool());
    QCOMPARE(review.value(QStringLiteral("status")).toString(), QStringLiteral("unknown"));
}

void TabModelTest::runbookExecutionRecovery()
{
    TerminalSettings settings;
    settings.setDefaultPreset(m_shellPreset);
    TerminalPresets presets{&settings};
    TabModel model{&settings,&presets};
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QVERIFY(model.launchTab({.directory=dir.path()}));
    QTRY_COMPARE(model.currentSession()->state(),Session::State::Running);
    const auto step=[](const QString &kind,const QString &text){
        return QVariantMap{{QStringLiteral("label"),kind},{QStringLiteral("kind"),kind},{QStringLiteral("text"),text}};
    };
    const auto name=QStringLiteral("Runbook execution ")+QUuid::createUuid().toString(QUuid::WithoutBraces);
    const QVariantList steps{step(QStringLiteral("command"),QStringLiteral("printf 'runbook-ok'; exit 0")),
        step(QStringLiteral("wait"),QStringLiteral("1")),step(QStringLiteral("command"),QStringLiteral("exit 7")),
        step(QStringLiteral("note"),QStringLiteral("Inspect result")),step(QStringLiteral("draft"),QStringLiteral("printf '%s' {{value}}"))};
    QVERIFY(!model.saveMacroRecipe(name,{step(QStringLiteral("wait"),QStringLiteral("3601"))},{}));
    QVERIFY(!model.saveMacroRecipe(name,{step(QStringLiteral("wait"),QStringLiteral("0"))},{}));
    QVERIFY(model.saveMacroRecipe(name,steps,{}));
    const auto recipes=model.macroRecipes();
    const auto found=std::find_if(recipes.cbegin(),recipes.cend(),[&](const QVariant &v){return v.toMap().value(QStringLiteral("name")).toString()==name;});
    QVERIFY(found!=recipes.cend());
    const auto revision=found->toMap().value(QStringLiteral("revision")).toString();
    RunbookRunner runner, other;
    runner.setModel(&model);other.setModel(&model);
    QVERIFY(!runner.open(name,revision,dir.path(),false));
    QVERIFY(runner.open(name,revision,dir.path(),true));
    QVERIFY(!other.open(name,revision,dir.path(),true));
    QCOMPARE(runner.nextIndex(),0);
    QVERIFY(!runner.perform(false));
    QCOMPARE(model.count(),1);
    QVERIFY(runner.runSequence(true));
    QTRY_VERIFY_WITH_TIMEOUT(!runner.running()&&!runner.sequence(),15000);
    QCOMPARE(runner.nextIndex(),2);
    QCOMPARE(runner.steps().at(0).toMap().value(QStringLiteral("state")).toString(),QStringLiteral("done"));
    QCOMPARE(runner.steps().at(1).toMap().value(QStringLiteral("state")).toString(),QStringLiteral("done"));
    QCOMPARE(runner.steps().at(2).toMap().value(QStringLiteral("exitCode")).toInt(),7);
    QCOMPARE(runner.steps().at(2).toMap().value(QStringLiteral("state")).toString(),QStringLiteral("failed"));
    QCOMPARE(model.count(),3);
    QVERIFY(!runner.resolve(QStringLiteral("retry"),false));
    QVERIFY(runner.resolve(QStringLiteral("skip"),true));
    QVERIFY(runner.perform(true)); // acknowledge note
    QSignalSpy drafts(&runner,&RunbookRunner::draftRequested);
    QVERIFY(runner.perform(true));
    QCOMPARE(drafts.count(),1);
    QCOMPARE(runner.steps().at(4).toMap().value(QStringLiteral("state")).toString(),QStringLiteral("awaiting"));
    QVERIFY(runner.release());
    QVERIFY(other.open(name,revision,dir.path(),true)); // unresolved draft cannot replay silently
    QCOMPARE(other.steps().at(4).toMap().value(QStringLiteral("state")).toString(),QStringLiteral("uncertain"));
    QVERIFY(!other.perform(true));
    model.currentSession()->setPrivatePane(true);
    QVERIFY(other.steps().isEmpty());
    QVERIFY(!other.resolve(QStringLiteral("done"),true));
    model.currentSession()->setPrivatePane(false);
    QVERIFY(other.resolve(QStringLiteral("done"),true));
    QCOMPARE(other.nextIndex(),-1);
    QCOMPARE(model.count(),3);
    QVERIFY(other.release());
    const auto checkpoint=other.checkpoint(name);
    QVERIFY(checkpoint.value(QStringLiteral("valid")).toBool());
    QVERIFY(!other.discard(name,QStringLiteral("stale"),true));
    QVERIFY(other.discard(name,checkpoint.value(QStringLiteral("token")).toString(),true));
    QVERIFY(model.removeMacroRecipe(name,revision));

    const auto timerName=name+QStringLiteral(" timer");
    QVERIFY(model.saveMacroRecipe(timerName,{step(QStringLiteral("wait"),QStringLiteral("10"))},{}));
    const auto timerRecipes=model.macroRecipes();
    const auto timerRecipe=std::find_if(timerRecipes.cbegin(),timerRecipes.cend(),[&](const QVariant &v){return v.toMap().value(QStringLiteral("name")).toString()==timerName;});
    QVERIFY(timerRecipe!=timerRecipes.cend());
    const auto timerRevision=timerRecipe->toMap().value(QStringLiteral("revision")).toString();
    {
        RunbookRunner interrupted;
        interrupted.setModel(&model);
        QVERIFY(interrupted.open(timerName,timerRevision,dir.path(),true));
        QVERIFY(interrupted.perform(true));
        QVERIFY(interrupted.running());
        QVERIFY(!interrupted.release());
    } // simulate UI/process owner disappearing during a committed timer step
    QVERIFY(other.open(timerName,timerRevision,dir.path(),true));
    QCOMPARE(other.steps().first().toMap().value(QStringLiteral("state")).toString(),QStringLiteral("uncertain"));
    QVERIFY(other.resolve(QStringLiteral("retry"),true));
    QVERIFY(other.perform(true));
    QVERIFY(other.stop(true));
    QCOMPARE(other.steps().first().toMap().value(QStringLiteral("state")).toString(),QStringLiteral("uncertain"));
    QVERIFY(other.resolve(QStringLiteral("skip"),true));
    QVERIFY(other.release());
    const auto root=QDir(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)+QStringLiteral("/runbook-progress"));
    const auto basename=QString::fromLatin1(QCryptographicHash::hash(timerName.toUtf8(),QCryptographicHash::Sha256).toHex())+QStringLiteral(".json");
    QFile broken(root.filePath(basename));
    QVERIFY(broken.open(QIODevice::WriteOnly|QIODevice::Truncate));
    QCOMPARE(broken.write("malformed journal"),qint64(17));
    broken.close();
    QVERIFY(!other.open(timerName,timerRevision,dir.path(),true));
    const auto invalid=other.checkpoint(timerName);
    QVERIFY(invalid.value(QStringLiteral("exists")).toBool());
    QVERIFY(!invalid.value(QStringLiteral("valid")).toBool());
    QVERIFY(!other.discard(timerName,invalid.value(QStringLiteral("token")).toString(),false));
    QVERIFY(other.discard(timerName,invalid.value(QStringLiteral("token")).toString(),true));
    QVERIFY(!other.checkpoint(timerName).value(QStringLiteral("exists")).toBool());
    const auto archives=root.entryList({basename+QStringLiteral(".unreadable-*")},QDir::Files);
    QCOMPARE(archives.size(),1);
    QVERIFY(QFile::remove(root.filePath(archives.first())));
    QVERIFY(model.removeMacroRecipe(timerName,timerRevision));
}

void TabModelTest::runbookParametersAndParallel()
{
#ifdef Q_OS_WIN
    QSKIP("This fixture uses POSIX shell commands; Windows environment launch is covered separately.");
#endif
    TerminalSettings settings;
    settings.setDefaultPreset(m_shellPreset);
    TerminalPresets presets{&settings};TabModel model{&settings,&presets};
    QTemporaryDir dir;QVERIFY(dir.isValid());
    QVERIFY(model.launchTab({.directory=dir.path()}));
    QTRY_COMPARE(model.currentSession()->state(),Session::State::Running);
    const bool inheritedInputPresent=qEnvironmentVariableIsSet("KWI_INPUT_UNDECLARED");
    const auto inheritedInput=qgetenv("KWI_INPUT_UNDECLARED");
    const auto restoreInput=qScopeGuard([&]{
        if(inheritedInputPresent)qputenv("KWI_INPUT_UNDECLARED",inheritedInput);
        else qunsetenv("KWI_INPUT_UNDECLARED");
    });
    QVERIFY(qputenv("KWI_INPUT_UNDECLARED","stale-parent-input"));
    const auto step=[](const QString &id,const QString &kind,const QString &text,const QStringList &requiresSteps){
        return QVariantMap{{QStringLiteral("id"),id},{QStringLiteral("label"),id},{QStringLiteral("kind"),kind},
            {QStringLiteral("text"),text},{QStringLiteral("requires"),requiresSteps}};
    };
    auto slow=step(QStringLiteral("slow"),QStringLiteral("wait"),QStringLiteral("2"),{});
    auto fast=step(QStringLiteral("fast"),QStringLiteral("command"),QStringLiteral("test \"$KWI_INPUT_COUNT\" = 42 && test \"$KWI_INPUT_CONFIRM\" = true && test -d \"$KWI_INPUT_TARGET\" && test -z \"${KWI_INPUT_UNDECLARED+x}\" && printf '%s' \"$KWI_INPUT_VALUE\" > result"),{});
    const QVariantMap declarations{{QStringLiteral("VALUE"),QStringLiteral("text")},{QStringLiteral("COUNT"),QStringLiteral("integer")},
        {QStringLiteral("CONFIRM"),QStringLiteral("boolean")},{QStringLiteral("TARGET"),QStringLiteral("path")}};
    fast.insert(QStringLiteral("inputs"),declarations);
    fast.insert(QStringLiteral("rollback"),QStringLiteral("printf '%s' \"$KWI_INPUT_VALUE\" > undone"));
    auto join=step(QStringLiteral("join"),QStringLiteral("command"),QStringLiteral("test -f result && test -z \"${KWI_INPUT_VALUE+x}\" && exit 1; exit 7"),{QStringLiteral("slow"),QStringLiteral("fast")});
    join.insert(QStringLiteral("successExitCodes"),QVariantList{0,1});
    join.insert(QStringLiteral("rollback"),QStringLiteral("touch must-not-compensate"));
    const QString name=QStringLiteral("Bound parallel run ")+QUuid::createUuid().toString(QUuid::WithoutBraces);
    auto invalid=fast;invalid.insert(QStringLiteral("inputs"),QVariantMap{{QStringLiteral("VALUE"),QStringLiteral("raw")}});
    QVERIFY(!model.saveMacroRecipe(name,{slow,invalid,join},{}));
    invalid=join;invalid.insert(QStringLiteral("inputs"),QVariantMap{{QStringLiteral("VALUE"),QStringLiteral("integer")}});
    QVERIFY(!model.saveMacroRecipe(name,{slow,fast,invalid},{}));
    invalid=join;invalid.insert(QStringLiteral("successExitCodes"),QVariantList{0,0});
    QVERIFY(!model.saveMacroRecipe(name,{slow,fast,invalid},{}));
    invalid=join;invalid.insert(QStringLiteral("successExitCodes"),QVariantList{256});
    QVERIFY(!model.saveMacroRecipe(name,{slow,fast,invalid},{}));
    QVERIFY(model.saveMacroRecipe(name,{slow,fast,join},{}));
    QString revision;
    for(const auto &entry:model.macroRecipes())if(entry.toMap().value(QStringLiteral("name")).toString()==name)
        revision=entry.toMap().value(QStringLiteral("revision")).toString();
    QVERIFY(!revision.isEmpty());
    RunbookRunner runner;runner.setModel(&model);
    QCOMPARE(runner.inputs(name,revision),declarations);
    QVERIFY(!runner.open(name,revision,dir.path(),true));
    const QString literal=QStringLiteral("literal '; touch injected; # $(touch injected)");
    const QVariantMap values{{QStringLiteral("VALUE"),literal},{QStringLiteral("COUNT"),QStringLiteral("42")},
        {QStringLiteral("CONFIRM"),QStringLiteral("true")},{QStringLiteral("TARGET"),dir.path()}};
    for(const auto &invalidValue:{qMakePair(QStringLiteral("COUNT"),QVariant(QStringLiteral("042"))),
            qMakePair(QStringLiteral("COUNT"),QVariant(42)),qMakePair(QStringLiteral("CONFIRM"),QVariant(QStringLiteral("1"))),
            qMakePair(QStringLiteral("TARGET"),QVariant(QStringLiteral("relative"))),qMakePair(QStringLiteral("TARGET"),QVariant(QStringLiteral(":/resource")))}){
        auto wrong=values;wrong.insert(invalidValue.first,invalidValue.second);
        QVERIFY(!runner.openWithInputs(name,revision,dir.path(),wrong,true));
    }
    QVERIFY(runner.openWithInputs(name,revision,dir.path(),values,true));
    QVERIFY(runner.parallelAvailable());
    QVERIFY(!runner.runParallel(5,true));
    QVERIFY(!runner.runParallel(2,false));
    QVERIFY(runner.runParallel(2,true));
    QCOMPARE(runner.activeCount(),2);
    QTRY_COMPARE_WITH_TIMEOUT(runner.steps().at(1).toMap().value(QStringLiteral("state")).toString(),QStringLiteral("done"),10000);
    QVERIFY(runner.checkpoint(name).value(QStringLiteral("valid")).toBool());
    QTRY_VERIFY_WITH_TIMEOUT(!runner.running()&&!runner.sequence(),15000);
    QCOMPARE(runner.nextIndex(),-1);
    QFile result(dir.filePath(QStringLiteral("result")));QVERIFY(result.open(QIODevice::ReadOnly));QCOMPARE(result.readAll(),literal.toUtf8());
    QVERIFY(!QFileInfo::exists(dir.filePath(QStringLiteral("injected"))));
    QVERIFY(runner.release());
    auto checkpoint=runner.checkpoint(name);
    QCOMPARE(checkpoint.value(QStringLiteral("version")).toInt(),3);
    QVERIFY(!QJsonDocument::fromVariant(checkpoint).toJson().contains(literal.toUtf8()));
    auto wrong=values;wrong.insert(QStringLiteral("VALUE"),QStringLiteral("wrong"));
    QVERIFY(!runner.openWithInputs(name,revision,dir.path(),wrong,true));
    QVERIFY(runner.openWithInputs(name,revision,dir.path(),values,true));
    QCOMPARE(runner.steps().last().toMap().value(QStringLiteral("exitCode")).toInt(),1);
    QCOMPARE(runner.rollbackPreview().size(),1);
    QVERIFY(runner.beginRollback(true));
    QVERIFY(!runner.parallelAvailable());
    QVERIFY(runner.runSequence(true));
    QTRY_VERIFY_WITH_TIMEOUT(!runner.running()&&!runner.sequence(),10000);
    QVERIFY(!QFileInfo::exists(dir.filePath(QStringLiteral("must-not-compensate"))));
    QFile undone(dir.filePath(QStringLiteral("undone")));QVERIFY(undone.open(QIODevice::ReadOnly));QCOMPARE(undone.readAll(),literal.toUtf8());
    QVERIFY(runner.release());
    QVERIFY(runner.discard(name,runner.checkpoint(name).value(QStringLiteral("token")).toString(),true));
    QVERIFY(model.removeMacroRecipe(name,revision));

    // Persist a sparse wave, then destroy its owner while a delay is still
    // running. Recovery must retain the later success and never replay.
    const QString recovery=name+QStringLiteral(" recovery");
    auto longDelay=slow;longDelay.insert(QStringLiteral("text"),QStringLiteral("15"));
    auto immediate=step(QStringLiteral("immediate"),QStringLiteral("command"),QStringLiteral("test -z \"${KWI_INPUT_UNDECLARED+x}\""),{});
    QVERIFY(model.saveMacroRecipe(recovery,{longDelay,immediate},{}));
    for(const auto &entry:model.macroRecipes())if(entry.toMap().value(QStringLiteral("name")).toString()==recovery)
        revision=entry.toMap().value(QStringLiteral("revision")).toString();
    {
        RunbookRunner interrupted;interrupted.setModel(&model);
        QVERIFY(interrupted.open(recovery,revision,dir.path(),true));
        QVERIFY(interrupted.runParallel(2,true));
        QTRY_COMPARE_WITH_TIMEOUT(interrupted.steps().at(1).toMap().value(QStringLiteral("state")).toString(),QStringLiteral("done"),10000);
        QCOMPARE(interrupted.steps().first().toMap().value(QStringLiteral("state")).toString(),QStringLiteral("running"));
    }
    QVERIFY(runner.open(recovery,revision,dir.path(),true));
    QCOMPARE(runner.steps().first().toMap().value(QStringLiteral("state")).toString(),QStringLiteral("uncertain"));
    QCOMPARE(runner.steps().at(1).toMap().value(QStringLiteral("state")).toString(),QStringLiteral("done"));
    QVERIFY(!runner.perform(true));
    QVERIFY(runner.resolve(QStringLiteral("skip"),true));
    QCOMPARE(runner.nextIndex(),-1);
    QVERIFY(runner.release());
    QVERIFY(runner.discard(recovery,runner.checkpoint(recovery).value(QStringLiteral("token")).toString(),true));
    QVERIFY(model.removeMacroRecipe(recovery,revision));

    // An early failure must pause future waves, while a parallel wait is
    // allowed to finish. Explicit stop marks every active step uncertain.
    const QString failed=name+QStringLiteral(" failure");
    auto failure=step(QStringLiteral("failure"),QStringLiteral("command"),QStringLiteral("exit 7"),{});
    auto forbidden=step(QStringLiteral("forbidden"),QStringLiteral("command"),QStringLiteral("touch must-not-run"),{});
    QVERIFY(model.saveMacroRecipe(failed,{slow,failure,forbidden},{}));
    for(const auto &entry:model.macroRecipes())if(entry.toMap().value(QStringLiteral("name")).toString()==failed)
        revision=entry.toMap().value(QStringLiteral("revision")).toString();
    QVERIFY(runner.open(failed,revision,dir.path(),true));
    QVERIFY(runner.runParallel(2,true));
    QTRY_VERIFY_WITH_TIMEOUT(!runner.running()&&!runner.sequence(),10000);
    QCOMPARE(runner.steps().at(1).toMap().value(QStringLiteral("exitCode")).toInt(),7);
    QCOMPARE(runner.steps().at(2).toMap().value(QStringLiteral("state")).toString(),QStringLiteral("pending"));
    QVERIFY(!QFileInfo::exists(dir.filePath(QStringLiteral("must-not-run"))));
    QVERIFY(runner.release());
    QVERIFY(runner.discard(failed,runner.checkpoint(failed).value(QStringLiteral("token")).toString(),true));
    QVERIFY(model.removeMacroRecipe(failed,revision));
    const QString stopped=name+QStringLiteral(" stop");
    auto secondDelay=longDelay;secondDelay.insert(QStringLiteral("id"),QStringLiteral("second"));secondDelay.insert(QStringLiteral("label"),QStringLiteral("second"));
    QVERIFY(model.saveMacroRecipe(stopped,{longDelay,secondDelay},{}));
    for(const auto &entry:model.macroRecipes())if(entry.toMap().value(QStringLiteral("name")).toString()==stopped)
        revision=entry.toMap().value(QStringLiteral("revision")).toString();
    QVERIFY(runner.open(stopped,revision,dir.path(),true));
    QVERIFY(runner.runParallel(2,true));
    QVERIFY(!runner.stop(false));
    QCOMPARE(runner.activeCount(),2);
    QVERIFY(runner.stop(true));
    QVERIFY(!runner.running()&&!runner.sequence());
    for(const auto &entry:runner.steps())QCOMPARE(entry.toMap().value(QStringLiteral("state")).toString(),QStringLiteral("uncertain"));
    QVERIFY(runner.release());
    QVERIFY(runner.discard(stopped,runner.checkpoint(stopped).value(QStringLiteral("token")).toString(),true));
    QVERIFY(model.removeMacroRecipe(stopped,revision));
}

void TabModelTest::runbookGraphRollback()
{
    TerminalSettings settings;
    settings.setDefaultPreset(m_shellPreset);
    TerminalPresets presets{&settings};
    TabModel model{&settings,&presets};
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QVERIFY(model.launchTab({.directory=dir.path()}));
    QTRY_COMPARE(model.currentSession()->state(),Session::State::Running);
    const auto step=[](const QString &id,const QStringList &requiresIds,const QString &text,const QString &undo=QString{}){
        QVariantMap row{{QStringLiteral("id"),id},{QStringLiteral("label"),id},{QStringLiteral("kind"),QStringLiteral("command")},
            {QStringLiteral("text"),text},{QStringLiteral("requires"),requiresIds}};
        if(!undo.isEmpty())row.insert(QStringLiteral("rollback"),undo);
        return row;
    };
    const auto root=step(QStringLiteral("root"),{},QStringLiteral("printf A >> result"),QStringLiteral("printf a >> result"));
    const auto child=step(QStringLiteral("child"),{QStringLiteral("root")},QStringLiteral("printf B >> result"),QStringLiteral("printf b >> result"));
    const auto fail=step(QStringLiteral("fail"),{QStringLiteral("child")},QStringLiteral("exit 9"),QStringLiteral("printf X >> result"));
    const auto blocked=step(QStringLiteral("blocked"),{QStringLiteral("fail")},QStringLiteral("printf X >> result"));
    const auto independent=step(QStringLiteral("independent"),{},QStringLiteral("printf C >> result"));
    const QVariantList all{child,root,fail,blocked,independent};
    const QString name=QStringLiteral("Dependency runbook ")+QUuid::createUuid().toString(QUuid::WithoutBraces);
    auto cycle=root;cycle.insert(QStringLiteral("requires"),QStringList{QStringLiteral("child")});
    QVERIFY(!model.saveMacroRecipe(name,{child,cycle},{}));
    QVERIFY(!model.saveMacroRecipe(name,{child},{}));
    QVERIFY(!model.saveMacroRecipe(name,{root,root},{}));
    auto duplicate=child;duplicate.insert(QStringLiteral("requires"),QStringList{QStringLiteral("root"),QStringLiteral("root")});
    QVERIFY(!model.saveMacroRecipe(name,{root,duplicate},{}));
    QVERIFY(model.saveMacroRecipe(name,all,{}));
    const auto recipes=model.macroRecipes();
    const auto found=std::find_if(recipes.cbegin(),recipes.cend(),[&](const QVariant &v){return v.toMap().value(QStringLiteral("name")).toString()==name;});
    QVERIFY(found!=recipes.cend());
    const auto revision=found->toMap().value(QStringLiteral("revision")).toString();
    RunbookRunner runner;
    runner.setModel(&model);
    QVERIFY(runner.open(name,revision,dir.path(),true));
    QCOMPARE(runner.steps().first().toMap().value(QStringLiteral("id")).toString(),QStringLiteral("root"));
    QVERIFY(runner.runSequence(true));
    QTRY_VERIFY_WITH_TIMEOUT(!runner.running()&&!runner.sequence(),15000);
    QCOMPARE(runner.nextIndex(),2);
    QCOMPARE(runner.steps().at(2).toMap().value(QStringLiteral("exitCode")).toInt(),9);
    QVERIFY(runner.rollbackPreview().isEmpty()); // inspect the failed operation first
    QVERIFY(runner.resolve(QStringLiteral("skip"),true));
    QCOMPARE(runner.steps().at(3).toMap().value(QStringLiteral("state")).toString(),QStringLiteral("blocked"));
    QVERIFY(!runner.perform(true));
    QVERIFY(!runner.resolve(QStringLiteral("done"),true));
    QVERIFY(runner.resolve(QStringLiteral("skip"),true));
    QVERIFY(runner.perform(true));
    QTRY_VERIFY_WITH_TIMEOUT(!runner.running(),10000);
    QCOMPARE(runner.nextIndex(),-1);
    const auto plan=runner.rollbackPreview();
    QCOMPARE(plan.size(),2);
    QCOMPARE(plan.first().toMap().value(QStringLiteral("label")).toString(),QStringLiteral("child"));
    QVERIFY(!runner.beginRollback(false));
    QVERIFY(runner.beginRollback(true));
    QVERIFY(runner.rollingBack());
    QCOMPARE(runner.nextIndex(),0);
    QVERIFY(runner.perform(true));
    QTRY_VERIFY_WITH_TIMEOUT(!runner.running(),10000);
    QCOMPARE(runner.nextIndex(),1);
    QVERIFY(runner.release());
    QVERIFY(runner.open(name,revision,dir.path(),true));
    QVERIFY(runner.rollingBack());
    QCOMPARE(runner.nextIndex(),1);
    QVERIFY(!runner.beginRollback(true));
    QVERIFY(runner.runSequence(true));
    QTRY_VERIFY_WITH_TIMEOUT(!runner.running()&&!runner.sequence(),10000);
    QCOMPARE(runner.nextIndex(),-1);
    QFile result(dir.filePath(QStringLiteral("result")));
    QVERIFY(result.open(QIODevice::ReadOnly));
    QCOMPARE(result.readAll(),QByteArray("ABCba"));
    QVERIFY(runner.release());
    const auto checkpoint=runner.checkpoint(name);
    QCOMPARE(checkpoint.value(QStringLiteral("version")).toInt(),2);
    QVERIFY(runner.discard(name,checkpoint.value(QStringLiteral("token")).toString(),true));
    QVERIFY(model.removeMacroRecipe(name,revision));
    const QString timeoutName=name+QStringLiteral(" timeout");
    auto timed=step(QStringLiteral("timed"),{},QStringLiteral("exec sleep 8"),QStringLiteral("printf X >> result"));
    timed.insert(QStringLiteral("timeoutSeconds"),0);
    QVERIFY(!model.saveMacroRecipe(timeoutName,{timed},{}));
    timed.insert(QStringLiteral("timeoutSeconds"),1);
    QVERIFY(model.saveMacroRecipe(timeoutName,{timed},{}));
    QString timeoutRevision;
    for(const auto &recipe:model.macroRecipes())if(recipe.toMap().value(QStringLiteral("name")).toString()==timeoutName)
        timeoutRevision=recipe.toMap().value(QStringLiteral("revision")).toString();
    QVERIFY(!timeoutRevision.isEmpty());
    QVERIFY(runner.open(timeoutName,timeoutRevision,dir.path(),true));
    QVERIFY(runner.runSequence(true));
    QTRY_VERIFY_WITH_TIMEOUT(!runner.running()&&!runner.sequence(),10000);
    QCOMPARE(runner.steps().first().toMap().value(QStringLiteral("state")).toString(),QStringLiteral("uncertain"));
    QVERIFY(runner.rollbackPreview().isEmpty());
    QVERIFY(!runner.perform(true));
    QVERIFY(runner.resolve(QStringLiteral("done"),true));
    QVERIFY(runner.rollbackPreview().isEmpty()); // manual resolution is not observed successful exit
    QVERIFY(runner.release());
    QVERIFY(runner.discard(timeoutName,runner.checkpoint(timeoutName).value(QStringLiteral("token")).toString(),true));
    QVERIFY(model.removeMacroRecipe(timeoutName,timeoutRevision));
}

void TabModelTest::outputRulePrivacyAndCooldown()
{
    TerminalSettings settings;
    settings.setDefaultPreset(m_shellPreset);
    TerminalPresets presets{&settings};
    TabModel model{&settings, &presets};
    QVERIFY(model.launchTab({.directory = QDir::tempPath()}));
    auto *session = model.currentSession();
    QTRY_COMPARE(session->state(), Session::State::Running);
    const auto recipeName=QStringLiteral("Reusable alert");
    const auto phrase=QStringLiteral("MATCH");
    QVERIFY(!session->saveOutputWatchRecipe(recipeName, QStringLiteral("bad\nphrase"), false, {}));
    QVERIFY(session->saveOutputWatchRecipe(recipeName, phrase, false, {}));
    auto watchRecipes=session->outputWatchRecipes();
    auto savedRecipe=std::find_if(watchRecipes.cbegin(),watchRecipes.cend(),[&](const QVariant &entry){
        return entry.toMap().value(QStringLiteral("name")).toString()==recipeName;
    });
    QVERIFY(savedRecipe!=watchRecipes.cend());
    const auto recipe=savedRecipe->toMap();
    QCOMPARE(recipe.value(QStringLiteral("phrase")).toString(),phrase);
    QVERIFY(!recipe.contains(QStringLiteral("alerts")));
    QVERIFY(!recipe.contains(QStringLiteral("lastMatched")));
    QVERIFY(session->outputRules().isEmpty());
    QVERIFY(!session->saveOutputWatchRecipe(recipeName, phrase, true, {}));
    const auto revision=recipe.value(QStringLiteral("revision")).toString();
    QVERIFY(session->saveOutputWatchRecipe(recipeName, phrase, true, revision));
    QVERIFY(!session->removeOutputWatchRecipe(recipeName, revision));
    QVERIFY(session->testOutputRule(QStringLiteral("MATCH"), QStringLiteral("xMATCHy")));
    QVERIFY(!session->testOutputRule(QStringLiteral("MATCH"), QStringLiteral("match")));
    QVERIFY(session->addOutputRule(QStringLiteral("once"), QStringLiteral("KWI_RULE_MATCH"), false));
    QVERIFY(session->addOutputRule(QStringLiteral("repeat"), QStringLiteral("KWI_RULE_MATCH"), true));
    QSignalSpy notifications(session, &Session::notificationRequested);
    session->feed("KWI_RULE_");
    session->feed("MATCH");
    auto rules = session->outputRules();
    QCOMPARE(rules.size(), 2);
    QCOMPARE(rules.at(0).toMap().value(QStringLiteral("alerts")).toULongLong(), 1ULL);
    QVERIFY(!rules.at(0).toMap().value(QStringLiteral("armed")).toBool());
    QVERIFY(rules.at(1).toMap().value(QStringLiteral("armed")).toBool());
    QCOMPARE(notifications.size(), 1);
    session->feed("KWI_RULE_MATCH");
    QCOMPARE(session->outputRules().at(1).toMap().value(QStringLiteral("alerts")).toULongLong(), 1ULL);
    session->setPrivatePane(true);
    QVERIFY(session->outputRules().isEmpty());
    session->setPrivatePane(false);
    QVERIFY(session->testComposedOutputRule({QStringLiteral("alpha"),QStringLiteral("beta")},QStringLiteral("all"),QStringLiteral("beta alpha")));
    QVERIFY(!session->testComposedOutputRule({QStringLiteral("alpha"),QStringLiteral("beta")},QStringLiteral("ordered"),QStringLiteral("beta alpha")));
    QVERIFY(session->testComposedOutputRule({QStringLiteral("alpha"),QStringLiteral("beta")},QStringLiteral("ordered"),QStringLiteral("alpha beta")));
    const QStringList terms{QStringLiteral("alpha"),QStringLiteral("beta")};
    QVERIFY(session->addComposedOutputRule(QStringLiteral("Compound"),terms,QStringLiteral("ordered"),false));
    session->feed("al");session->feed("pha ");session->feed("be");session->feed("ta");
    QCOMPARE(session->outputRules().first().toMap().value(QStringLiteral("alerts")).toInt(),1);
    QVERIFY(!session->outputRules().first().toMap().value(QStringLiteral("armed")).toBool());
    QVERIFY(session->saveComposedOutputWatchRecipe(QStringLiteral("Compound"),terms,QStringLiteral("all"),true,{}));
    const auto recipes=session->outputWatchRecipes();
    const auto found=std::find_if(recipes.cbegin(),recipes.cend(),[](const QVariant &entry){return entry.toMap().value(QStringLiteral("name")).toString()==QStringLiteral("Compound");});
    QVERIFY(found!=recipes.cend());
    QCOMPARE(found->toMap().value(QStringLiteral("mode")).toString(),QStringLiteral("all"));
    QVERIFY(session->removeOutputWatchRecipe(QStringLiteral("Compound"),found->toMap().value(QStringLiteral("revision")).toString()));
    session->setPrivatePane(true);
    QVERIFY(session->outputRules().isEmpty());
    QVERIFY(!session->addOutputRule(QStringLiteral("private"), QStringLiteral("MATCH"), true));
    session->feed("KWI_RULE_MATCH");
    QCOMPARE(notifications.size(), 2);
    QVERIFY(session->outputWatchRecipes().isEmpty());
    QVERIFY(!session->saveOutputWatchRecipe(recipeName, phrase, true, {}));
    QVERIFY(!session->removeOutputWatchRecipe(recipeName, revision));
    session->setPrivatePane(false);
    watchRecipes=session->outputWatchRecipes();
    savedRecipe=std::find_if(watchRecipes.cbegin(),watchRecipes.cend(),[&](const QVariant &entry){
        return entry.toMap().value(QStringLiteral("name")).toString()==recipeName;
    });
    QVERIFY(savedRecipe!=watchRecipes.cend());
    const auto updated=savedRecipe->toMap();
    QVERIFY(updated.value(QStringLiteral("repeat")).toBool());
    QVERIFY(session->outputRules().isEmpty());
    QVERIFY(session->removeOutputWatchRecipe(recipeName, updated.value(QStringLiteral("revision")).toString()));
    QVERIFY(session->outputWatchRecipes().isEmpty());
    const QString regexPattern=QStringLiteral(R"(error:\s+\d{3})");
    QVERIFY(session->validRegexOutputPattern(regexPattern));
    QVERIFY(!session->validRegexOutputPattern(QStringLiteral("(*LIMIT_MATCH=2147483647)error")));
    QVERIFY(!session->validRegexOutputPattern(QStringLiteral("(")));
    QVERIFY(session->testRegexOutputRule(regexPattern,QStringLiteral("build error: 503")));
    QVERIFY(!session->testRegexOutputRule(regexPattern,QStringLiteral("build error: unknown")));
    const QString regexRecipeName=QStringLiteral("Regex recipe");
    QVERIFY(session->saveRegexWatchRecipe(regexRecipeName,regexPattern,true,false,{}));
    auto regexRecipes=session->outputWatchRecipes();
    const auto savedRegex=std::find_if(regexRecipes.cbegin(),regexRecipes.cend(),[&](const QVariant &entry){return entry.toMap().value(QStringLiteral("name")).toString()==regexRecipeName;});
    QVERIFY(savedRegex!=regexRecipes.cend());
    QCOMPARE(savedRegex->toMap().value(QStringLiteral("matchType")).toString(),QStringLiteral("regex"));
    QCOMPARE(savedRegex->toMap().value(QStringLiteral("phrase")).toString(),regexPattern);
    QVERIFY(!savedRegex->toMap().value(QStringLiteral("instant")).toBool());
    const auto regexRevision=savedRegex->toMap().value(QStringLiteral("revision")).toString();
    QVERIFY(session->addRegexOutputRule(QStringLiteral("Regex alert"),regexPattern,false,false));
    session->feed("build error: ");
    session->feed("503");
    auto activeRules=session->outputRules();
    auto activeRegex=std::find_if(activeRules.cbegin(),activeRules.cend(),[](const QVariant &entry){return entry.toMap().value(QStringLiteral("name")).toString()==QStringLiteral("Regex alert");});
    QVERIFY(activeRegex!=activeRules.cend());
    QCOMPARE(activeRegex->toMap().value(QStringLiteral("alerts")).toInt(),0);
    session->feed("\r\n"); // regex watches evaluate one completed line
    activeRules=session->outputRules();
    activeRegex=std::find_if(activeRules.cbegin(),activeRules.cend(),[](const QVariant &entry){return entry.toMap().value(QStringLiteral("name")).toString()==QStringLiteral("Regex alert");});
    QVERIFY(activeRegex!=activeRules.cend());
    QCOMPARE(activeRegex->toMap().value(QStringLiteral("alerts")).toInt(),1);
    QVERIFY(!activeRegex->toMap().value(QStringLiteral("armed")).toBool());
    QVERIFY(session->saveRegexWatchRecipe(QStringLiteral("Instant regex recipe"),QStringLiteral("Password:"),false,true,{}));
    const auto instantRecipes=session->outputWatchRecipes();
    const auto instantRecipe=std::find_if(instantRecipes.cbegin(),instantRecipes.cend(),[](const QVariant &entry){
        return entry.toMap().value(QStringLiteral("name")).toString()==QStringLiteral("Instant regex recipe");
    });
    QVERIFY(instantRecipe!=instantRecipes.cend());
    QVERIFY(instantRecipe->toMap().value(QStringLiteral("instant")).toBool());
    const auto instantRevision=instantRecipe->toMap().value(QStringLiteral("revision")).toString();
    QVERIFY(session->addRegexOutputRule(QStringLiteral("Prompt alert"),QStringLiteral("Password:"),true,true));
    session->feed("Pass");
    session->feed("word:"); // instant mode does not wait for a newline
    activeRules=session->outputRules();
    activeRegex=std::find_if(activeRules.cbegin(),activeRules.cend(),[](const QVariant &entry){return entry.toMap().value(QStringLiteral("name")).toString()==QStringLiteral("Prompt alert");});
    QVERIFY(activeRegex!=activeRules.cend());
    QCOMPARE(activeRegex->toMap().value(QStringLiteral("alerts")).toInt(),1);
    QVERIFY(activeRegex->toMap().value(QStringLiteral("armed")).toBool());
    QVERIFY(activeRegex->toMap().value(QStringLiteral("instant")).toBool());
    session->feed(" Password:"); // one instant firing per unfinished physical line
    activeRules=session->outputRules();
    activeRegex=std::find_if(activeRules.cbegin(),activeRules.cend(),[](const QVariant &entry){return entry.toMap().value(QStringLiteral("name")).toString()==QStringLiteral("Prompt alert");});
    QCOMPARE(activeRegex->toMap().value(QStringLiteral("alerts")).toInt(),1);
    session->feed("\nPassword:"); // newline resets the per-line match state
    activeRules=session->outputRules();
    activeRegex=std::find_if(activeRules.cbegin(),activeRules.cend(),[](const QVariant &entry){return entry.toMap().value(QStringLiteral("name")).toString()==QStringLiteral("Prompt alert");});
    QCOMPARE(activeRegex->toMap().value(QStringLiteral("alerts")).toInt(),1); // repeat cooldown still applies
    QVERIFY(session->addRegexOutputRule(QStringLiteral("Instant bounded"),QStringLiteral("tail-token"),false,true));
    session->feed(QByteArray(4097,'x')+QByteArray("tail-token"));
    activeRules=session->outputRules();
    activeRegex=std::find_if(activeRules.cbegin(),activeRules.cend(),[](const QVariant &entry){return entry.toMap().value(QStringLiteral("name")).toString()==QStringLiteral("Instant bounded");});
    QVERIFY(activeRegex!=activeRules.cend());
    QCOMPARE(activeRegex->toMap().value(QStringLiteral("alerts")).toInt(),0);
    session->feed("\ntail-token"); // an overlong line is skipped; the next line can match instantly
    activeRules=session->outputRules();
    activeRegex=std::find_if(activeRules.cbegin(),activeRules.cend(),[](const QVariant &entry){return entry.toMap().value(QStringLiteral("name")).toString()==QStringLiteral("Instant bounded");});
    QVERIFY(activeRegex!=activeRules.cend());
    QCOMPARE(activeRegex->toMap().value(QStringLiteral("alerts")).toInt(),1);
    QCOMPARE(activeRegex->toMap().value(QStringLiteral("skipped")).toULongLong(),1ULL);
    QVERIFY(session->addRegexOutputRule(QStringLiteral("Bounded line"),QStringLiteral("end"),false,false));
    session->feed(QByteArray(4097,'x')+QByteArray("end\n"));
    activeRules=session->outputRules();
    activeRegex=std::find_if(activeRules.cbegin(),activeRules.cend(),[](const QVariant &entry){return entry.toMap().value(QStringLiteral("name")).toString()==QStringLiteral("Bounded line");});
    QVERIFY(activeRegex!=activeRules.cend());
    QCOMPARE(activeRegex->toMap().value(QStringLiteral("alerts")).toInt(),0);
    QCOMPARE(activeRegex->toMap().value(QStringLiteral("skipped")).toULongLong(),1ULL);
    session->feed("end\n");
    activeRules=session->outputRules();
    activeRegex=std::find_if(activeRules.cbegin(),activeRules.cend(),[](const QVariant &entry){return entry.toMap().value(QStringLiteral("name")).toString()==QStringLiteral("Bounded line");});
    QVERIFY(activeRegex!=activeRules.cend());
    QCOMPARE(activeRegex->toMap().value(QStringLiteral("alerts")).toInt(),1);
    QCOMPARE(activeRegex->toMap().value(QStringLiteral("skipped")).toULongLong(),1ULL);
    QVERIFY(session->addRegexOutputRule(QStringLiteral("Batch limited"),QStringLiteral("target"),false,false));
    QByteArray noisyBatch;
    for(int i=0;i<65;++i)noisyBatch.append("other\n");
    noisyBatch.append("target\n");
    session->feed(noisyBatch);
    activeRules=session->outputRules();
    activeRegex=std::find_if(activeRules.cbegin(),activeRules.cend(),[](const QVariant &entry){return entry.toMap().value(QStringLiteral("name")).toString()==QStringLiteral("Batch limited");});
    QVERIFY(activeRegex!=activeRules.cend());
    QCOMPARE(activeRegex->toMap().value(QStringLiteral("alerts")).toInt(),0);
    QCOMPARE(activeRegex->toMap().value(QStringLiteral("skipped")).toULongLong(),2ULL);
    session->feed("target\n");
    activeRules=session->outputRules();
    activeRegex=std::find_if(activeRules.cbegin(),activeRules.cend(),[](const QVariant &entry){return entry.toMap().value(QStringLiteral("name")).toString()==QStringLiteral("Batch limited");});
    QVERIFY(activeRegex!=activeRules.cend());
    QCOMPARE(activeRegex->toMap().value(QStringLiteral("alerts")).toInt(),1);
    QVERIFY(session->addRegexOutputRule(QStringLiteral("Instant batch limited"),QStringLiteral("target"),false,true));
    session->feed(noisyBatch);
    activeRules=session->outputRules();
    activeRegex=std::find_if(activeRules.cbegin(),activeRules.cend(),[](const QVariant &entry){return entry.toMap().value(QStringLiteral("name")).toString()==QStringLiteral("Instant batch limited");});
    QVERIFY(activeRegex!=activeRules.cend());
    QCOMPARE(activeRegex->toMap().value(QStringLiteral("alerts")).toInt(),0);
    QCOMPARE(activeRegex->toMap().value(QStringLiteral("skipped")).toULongLong(),2ULL);
    session->feed("target");
    activeRules=session->outputRules();
    activeRegex=std::find_if(activeRules.cbegin(),activeRules.cend(),[](const QVariant &entry){return entry.toMap().value(QStringLiteral("name")).toString()==QStringLiteral("Instant batch limited");});
    QVERIFY(activeRegex!=activeRules.cend());
    QCOMPARE(activeRegex->toMap().value(QStringLiteral("alerts")).toInt(),1);
    QVERIFY(session->removeOutputWatchRecipe(regexRecipeName,regexRevision));
    QVERIFY(session->removeOutputWatchRecipe(QStringLiteral("Instant regex recipe"),instantRevision));
    const QVariantList steps{
        QVariantMap{{QStringLiteral("label"),QStringLiteral("Check")},{QStringLiteral("kind"),QStringLiteral("draft")},{QStringLiteral("text"),QStringLiteral("printf %s {{value}}")}},
        QVariantMap{{QStringLiteral("label"),QStringLiteral("Read")},{QStringLiteral("kind"),QStringLiteral("note")},{QStringLiteral("text"),QStringLiteral("Review the result first")}}};
    QVERIFY(model.saveMacroRecipe(QStringLiteral("Runbook"),steps,{}));
    const auto macro=model.macroRecipes().first().toMap();
    QCOMPARE(macro.value(QStringLiteral("steps")).toList(),steps);
    QVERIFY(!model.saveMacroRecipe(QStringLiteral("Runbook"),steps,{}));
    auto invalid=steps;
    auto step=invalid.first().toMap();step.insert(QStringLiteral("kind"),QStringLiteral("execute"));invalid[0]=step;
    QVERIFY(!model.saveMacroRecipe(QStringLiteral("Unsafe"),invalid,{}));
    session->setPrivatePane(true);
    QVERIFY(model.macroRecipes().isEmpty());
    QVERIFY(!model.removeMacroRecipe(QStringLiteral("Runbook"),macro.value(QStringLiteral("revision")).toString()));
    QTemporaryDir portable;
    QVERIFY(portable.isValid());
    const auto macroFile = QUrl::fromLocalFile(portable.filePath(QStringLiteral("runbooks.json")));
    QVERIFY(!model.exportPortableWorkflow(QStringLiteral("macros"),macroFile));
    QVERIFY(model.portableWorkflowEntries(QStringLiteral("macros")).isEmpty());
    session->setPrivatePane(false);
    QVERIFY(model.exportPortableWorkflow(QStringLiteral("macros"),macroFile));
    QVERIFY(model.removeMacroRecipe(QStringLiteral("Runbook"),macro.value(QStringLiteral("revision")).toString()));
    const auto review=model.reviewPortableWorkflow(QStringLiteral("macros"),macroFile);
    QVERIFY(review.value(QStringLiteral("valid")).toBool());
    QVERIFY(!model.reviewPortableWorkflow(QStringLiteral("watches"),macroFile).value(QStringLiteral("valid")).toBool());
    const auto reviewedRevision=review.value(QStringLiteral("revision")).toString();
    session->setPrivatePane(true);
    QVERIFY(!model.importPortableWorkflow(QStringLiteral("macros"),macroFile,reviewedRevision,{QStringLiteral("Runbook")},false));
    session->setPrivatePane(false);
    QVERIFY(model.importPortableWorkflow(QStringLiteral("macros"),macroFile,reviewedRevision,{QStringLiteral("Runbook")},false));
    QCOMPARE(model.macroRecipes().first().toMap().value(QStringLiteral("steps")).toList(),steps);
    QVERIFY(session->outputRules().isEmpty());
    QVERIFY(model.removeMacroRecipe(QStringLiteral("Runbook"),model.macroRecipes().first().toMap().value(QStringLiteral("revision")).toString()));
}

void TabModelTest::marksAndExitWatch()
{
    TerminalSettings settings;
    settings.setDefaultPreset(m_shellPreset);
    TerminalPresets presets{&settings};
    TabModel model{&settings, &presets};
    QVERIFY(model.launchTab({.directory = QDir::tempPath()}));
    auto *session = model.currentSession();
    QTRY_COMPARE(session->state(), Session::State::Running);
    session->feed("MARK_THIS\r\n");
    QVERIFY(session->addMark(QStringLiteral("Checkpoint"), QStringLiteral("Note")));
    auto marks = session->marks();
    QCOMPARE(marks.size(), 1);
    const auto id = marks.first().toMap().value(QStringLiteral("id")).toString();
    QVERIFY(marks.first().toMap().value(QStringLiteral("available")).toBool());
    QVERIFY(session->editMark(id, QStringLiteral("Renamed"), QStringLiteral("New note")));
    QVERIFY(session->jumpToMark(id));
    session->clearScrollback();
    QVERIFY(!session->jumpToMark(id));
    QVERIFY(!session->marks().first().toMap().value(QStringLiteral("available")).toBool());
    QVERIFY(!session->programMarksEnabled());
    session->feed("\x1b]1337;SetMark\x07");
    QCOMPARE(session->marks().size(),1);
    session->setProgramMarksEnabled(true);
    for(int i=0;i<18;++i)session->feed("application location\r\n\x1b]1337;SetMark\x07");
    QCOMPARE(session->marks().size(),17); // 16 app marks plus the manual bookmark
    QCOMPARE(session->marks().first().toMap().value(QStringLiteral("id")).toString(),id);
    const auto promoted=session->marks().last().toMap().value(QStringLiteral("id")).toString();
    QVERIFY(session->editMark(promoted,QStringLiteral("User reviewed"),{}));
    QVERIFY(!session->marks().last().toMap().value(QStringLiteral("program")).toBool());
    session->feed("\x1b[?1049h\x1b]1337;SetMark\x07\x1b[?1049l");
    QCOMPARE(session->marks().size(),17);
    session->setPrivatePane(true);
    QVERIFY(!session->programMarksEnabled());
    session->setProgramMarksEnabled(true);
    QVERIFY(!session->programMarksEnabled());
    QVERIFY(session->marks().isEmpty());
    QVERIFY(!session->addMark(QStringLiteral("Private"), {}));
    session->setExitWatch(1);
    QCOMPARE(session->exitWatch(), 0);
    session->setPrivatePane(false);
    QVERIFY(session->marks().isEmpty());
    session->setExitWatch(3);
    QCOMPARE(session->exitWatch(), 3);
    QSignalSpy notice(session, &Session::notificationRequested);
    QVERIFY(session->sendInput(QStringLiteral("exit 7\n")));
    QTRY_VERIFY(session->isFinished());
    QCOMPARE(session->exitCode(), 7);
    QCOMPARE(session->exitWatch(), 0);
    QVERIFY(session->holdOpen());
    QVERIFY(session->attention());
    QCOMPARE(notice.size(), 1);
    QCOMPARE(model.currentSession(), session);
}

void TabModelTest::groupInputPreflight()
{
    TerminalSettings settings;
    settings.setDefaultPreset(m_shellPreset);
    TerminalPresets presets{&settings};
    TabModel model{&settings, &presets};
    QVERIFY(model.launchTab({.directory = QDir::tempPath()}));
    auto *session = model.currentSession();
    QTRY_COMPARE(session->state(), Session::State::Running);
    QVERIFY(!model.pasteToPanes({}, QStringLiteral("text")).value(QStringLiteral("error")).toString().isEmpty());
    const auto recipient = model.inputRecipients().constFirst();
    QVERIFY(!model.pasteToPanes({recipient}, QStringLiteral("text\n")).value(QStringLiteral("error")).toString().isEmpty());
    session->setPrivatePane(true);
    QVERIFY(model.inputRecipients().isEmpty());
    QVERIFY(!model.pasteToPanes({recipient}, QStringLiteral("text")).value(QStringLiteral("error")).toString().isEmpty());
    session->setPrivatePane(false);
    session->setReadOnly(true);
    QVERIFY(!model.pasteToPanes({recipient}, QStringLiteral("text")).value(QStringLiteral("error")).toString().isEmpty());
}

void TabModelTest::groupInputSubmit()
{
    TerminalSettings settings;
    settings.setDefaultPreset(m_shellPreset);
    TerminalPresets presets{&settings};
    TabModel model{&settings, &presets};
    QVERIFY(model.launchTab({.directory = QDir::tempPath()}));
    auto *first = model.currentSession();
    QTRY_COMPARE(first->state(), Session::State::Running);
    QVERIFY(model.launchTab({.directory = QDir::tempPath()}));
    auto *second = model.currentSession();
    QTRY_COMPARE(second->state(), Session::State::Running);

    QTRY_VERIFY(std::ranges::all_of(model.inputRecipients(), [](const QVariant &recipient) {
        return recipient.toMap().value(QStringLiteral("eligible")).toBool();
    }));
    const auto recipients = model.inputRecipients();
    QCOMPARE(recipients.size(), 2);
    const auto command = QStringLiteral("printf 'KWI_GROUP_SUBMIT_OK\\n'");
    const auto submitted = model.submitToPanes(recipients, command);
    QVERIFY2(submitted.value(QStringLiteral("error")).toString().isEmpty(),
             qPrintable(submitted.value(QStringLiteral("error")).toString()));
    QCOMPARE(submitted.value(QStringLiteral("accepted")).toInt(), 2);
    QCOMPARE(submitted.value(QStringLiteral("failed")).toInt(), 0);
    QCOMPARE(submitted.value(QStringLiteral("partial")).toInt(), 0);
    QTRY_VERIFY(first->historyText().contains(QStringLiteral("KWI_GROUP_SUBMIT_OK")));
    QTRY_VERIFY(second->historyText().contains(QStringLiteral("KWI_GROUP_SUBMIT_OK")));

    first->setReadOnly(true);
    const auto refused = model.submitToPanes(recipients, QStringLiteral("printf 'KWI_GROUP_SUBMIT_REFUSED\\n'"));
    QVERIFY(!refused.value(QStringLiteral("error")).toString().isEmpty());
    QVERIFY(!first->historyText().contains(QStringLiteral("KWI_GROUP_SUBMIT_REFUSED")));
    QVERIFY(!second->historyText().contains(QStringLiteral("KWI_GROUP_SUBMIT_REFUSED")));
    QVERIFY(!model.submitToPanes(recipients, QStringLiteral("bad\ncommand"))
                 .value(QStringLiteral("error")).toString().isEmpty());
}

void TabModelTest::groupInputKeyboardBroadcast()
{
    TerminalSettings settings;
    settings.setDefaultPreset(m_shellPreset);
    TerminalPresets presets{&settings};
    TabModel model{&settings, &presets};
    QVERIFY(model.launchTab({.directory = QDir::tempPath()}));
    auto *first = model.currentSession();
    QTRY_COMPARE(first->state(), Session::State::Running);
    QVERIFY(model.launchTab({.directory = QDir::tempPath()}));
    auto *second = model.currentSession();
    QTRY_COMPARE(second->state(), Session::State::Running);
    QTRY_VERIFY(std::ranges::all_of(model.inputRecipients(), [](const QVariant &recipient) {
        return recipient.toMap().value(QStringLiteral("eligible")).toBool();
    }));

    const auto recipients = model.inputRecipients();
    QCOMPARE(recipients.size(), 2);
    auto spoofedRemote = recipients.constFirst().toMap();
    spoofedRemote.insert(QStringLiteral("remote"), true);
    QVERIFY(!model.beginKeyboardBroadcast({spoofedRemote}, true).value(QStringLiteral("ok")).toBool());
    const auto started = model.beginKeyboardBroadcast(recipients);
    QVERIFY(started.value(QStringLiteral("ok")).toBool());
    QVERIFY(model.keyboardBroadcastActive());
    QCOMPARE(started.value(QStringLiteral("recipients")).toInt(), 2);

    QVERIFY(model.pauseKeyboardBroadcast());
    QVERIFY(model.keyboardBroadcastPaused());
    QVERIFY(!model.sendKeyboardBroadcastKey(Qt::Key_A, Qt::NoModifier, QStringLiteral("a"))
                 .value(QStringLiteral("ok")).toBool());
    const auto secondId = recipients.at(1).toMap().value(QStringLiteral("id")).toString();
    QVERIFY(model.excludeKeyboardBroadcastPane(secondId));
    QVERIFY(model.resumeKeyboardBroadcast());

    const QString command = QStringLiteral("echo KWIKEYBOARD");
    for (const auto character : command) {
        const auto lower = character.toLower();
        const int key = lower.isLetter() ? Qt::Key_A + lower.unicode() - QChar(u'a').unicode()
            : (character == QLatin1Char(' ') ? Qt::Key_Space : -1);
        QVERIFY(key > 0);
        const auto result = model.sendKeyboardBroadcastKey(key, Qt::NoModifier, QString{character});
        const auto failure = QStringLiteral("key %1 (%2): %3").arg(character).arg(key).arg(result.value(QStringLiteral("error")).toString());
        QVERIFY2(result.value(QStringLiteral("ok")).toBool(), qPrintable(failure));
        QCOMPARE(result.value(QStringLiteral("delivered")).toInt(), 1);
    }
    const auto enter = model.sendKeyboardBroadcastKey(Qt::Key_Return, Qt::NoModifier, {});
    QVERIFY(enter.value(QStringLiteral("ok")).toBool());
    QVERIFY(enter.value(QStringLiteral("stoppedAfterKey")).toBool());
    QVERIFY(!model.keyboardBroadcastActive());
    QTRY_VERIFY(first->historyText().contains(QStringLiteral("KWIKEYBOARD")));
    QVERIFY(!second->historyText().contains(QStringLiteral("KWIKEYBOARD")));

    QTRY_VERIFY(std::ranges::all_of(model.inputRecipients(), [](const QVariant &recipient) {
        return recipient.toMap().value(QStringLiteral("eligible")).toBool();
    }));
    QVERIFY(model.beginKeyboardBroadcast(recipients).value(QStringLiteral("ok")).toBool());
    const auto control = model.sendKeyboardBroadcastKey(Qt::Key_C, Qt::ControlModifier, QStringLiteral("c"));
    QVERIFY(control.value(QStringLiteral("ok")).toBool());
    QVERIFY(control.value(QStringLiteral("stoppedAfterKey")).toBool());
    QVERIFY(!model.keyboardBroadcastActive());
    QTRY_VERIFY(std::ranges::all_of(model.inputRecipients(), [](const QVariant &recipient) {
        return recipient.toMap().value(QStringLiteral("eligible")).toBool();
    }));

    QVERIFY(model.beginKeyboardBroadcast(recipients).value(QStringLiteral("ok")).toBool());
    second->setPrivatePane(true);
    const auto stopped = model.sendKeyboardBroadcastKey(Qt::Key_Z, Qt::NoModifier, QStringLiteral("z"));
    QVERIFY(!stopped.value(QStringLiteral("ok")).toBool());
    QCOMPARE(stopped.value(QStringLiteral("delivered")).toInt(), 0);
    QVERIFY(!model.keyboardBroadcastActive());
    QVERIFY(!first->historyText().contains(QStringLiteral("z")));
}

void TabModelTest::groupInputRemoteKeyboardBroadcast()
{
    const QString sshPath{QStandardPaths::findExecutable(QStringLiteral("ssh"))};
    const QString sshdPath{QStandardPaths::findExecutable(QStringLiteral("sshd"))};
    const QString sshKeygenPath{QStandardPaths::findExecutable(QStringLiteral("ssh-keygen"))};
    const QString user{qEnvironmentVariable("USER")};
    if (sshPath.isEmpty() || sshdPath.isEmpty() || sshKeygenPath.isEmpty() || user.isEmpty()) {
        QSKIP("A local OpenSSH client, server, key generator, and user account are required.");
    }

    QTemporaryDir directory{QDir::tempPath() + QStringLiteral("/sessionmodeltest-ssh-broadcast-XXXXXX")};
    QVERIFY(directory.isValid());
    const auto runKeygen = [&sshKeygenPath](const QString &path) {
        QProcess process;
        process.start(sshKeygenPath, {QStringLiteral("-q"), QStringLiteral("-t"), QStringLiteral("ed25519"), QStringLiteral("-N"),
                                      QString{}, QStringLiteral("-f"), path});
        return process.waitForStarted(5000) && process.waitForFinished(10000) && process.exitStatus() == QProcess::NormalExit
            && process.exitCode() == 0;
    };
    const QString hostKey{directory.filePath(QStringLiteral("host-key"))};
    const QString clientKey{directory.filePath(QStringLiteral("client-key"))};
    QVERIFY(runKeygen(hostKey));
    QVERIFY(runKeygen(clientKey));
    QFile clientPublicKey{clientKey + QStringLiteral(".pub")};
    QVERIFY(clientPublicKey.open(QIODevice::ReadOnly));
    QFile authorizedKeys{directory.filePath(QStringLiteral("authorized_keys"))};
    QVERIFY(authorizedKeys.open(QIODevice::WriteOnly));
    QCOMPARE(authorizedKeys.write(clientPublicKey.readAll()), clientPublicKey.size());
    authorizedKeys.close();

    QTcpServer portReservation;
    QVERIFY(portReservation.listen(QHostAddress::LocalHost, 0));
    const quint16 port{portReservation.serverPort()};
    portReservation.close();
    const QString configPath{directory.filePath(QStringLiteral("sshd_config"))};
    QFile config{configPath};
    QVERIFY(config.open(QIODevice::WriteOnly | QIODevice::Text));
    const QByteArray configText{QStringLiteral("Port %1\nListenAddress 127.0.0.1\nHostKey %2\nPidFile %3\nAuthorizedKeysFile %4\n"
                                               "StrictModes no\nPasswordAuthentication no\nKbdInteractiveAuthentication no\n"
                                               "PubkeyAuthentication yes\nUsePAM no\nPermitTTY yes\nAllowUsers %5\n"
                                               "ForceCommand /bin/sh -i\nPrintMotd no\nLogLevel ERROR\n")
                                      .arg(port)
                                      .arg(hostKey, directory.filePath(QStringLiteral("sshd.pid")),
                                           directory.filePath(QStringLiteral("authorized_keys")), user)
                                      .toUtf8()};
    QCOMPARE(config.write(configText), configText.size());
    config.close();

    QProcess server;
    server.start(sshdPath, {QStringLiteral("-D"), QStringLiteral("-e"), QStringLiteral("-f"), configPath});
    if (!server.waitForStarted(5000)) {
        QSKIP("The local SSH server could not start in this environment.");
    }
    const auto stopServer = qScopeGuard([&server] {
        if (server.state() == QProcess::NotRunning) {
            return;
        }
        server.terminate();
        if (!server.waitForFinished(3000)) {
            server.kill();
            server.waitForFinished(3000);
        }
    });
    QTest::qWait(100);
    if (server.state() == QProcess::NotRunning) {
        QSKIP("The local SSH server exited during startup.");
    }

    TerminalSettings settings;
    settings.setDefaultPreset(m_shellPreset);
    TerminalPresets presets{&settings};
    TabModel model{&settings, &presets};
    const QString destination{user + QStringLiteral("@127.0.0.1")};
    const QStringList sshArguments{QStringLiteral("-F"), QStringLiteral("/dev/null"), QStringLiteral("-tt"), QStringLiteral("-p"),
                                   QString::number(port), QStringLiteral("-i"), clientKey, QStringLiteral("-o"),
                                   QStringLiteral("StrictHostKeyChecking=no"), QStringLiteral("-o"),
                                   QStringLiteral("UserKnownHostsFile=/dev/null"), QStringLiteral("-o"),
                                   QStringLiteral("GlobalKnownHostsFile=/dev/null"), QStringLiteral("-o"),
                                   QStringLiteral("IdentitiesOnly=yes"), QStringLiteral("-o"), QStringLiteral("BatchMode=yes"),
                                   QStringLiteral("-o"), QStringLiteral("ConnectTimeout=5"), destination};
    QVERIFY(model.launchTab({.command = QStringList{sshPath} + sshArguments, .directory = directory.path()}));
    auto *session = model.currentSession();
    QVERIFY(session);
    QTRY_VERIFY_WITH_TIMEOUT(session->state() == Session::State::Running, 5000);
    QTRY_VERIFY_WITH_TIMEOUT(session->hasSshInfo(), 10000);
    QTRY_VERIFY_WITH_TIMEOUT(model.inputRecipients().constFirst().toMap().value(QStringLiteral("remoteEligible")).toBool(), 10000);

    const auto recipient = model.inputRecipients().constFirst().toMap();
    QVERIFY(recipient.value(QStringLiteral("remote")).toBool());
    QVERIFY(recipient.value(QStringLiteral("context")).toString().contains(QStringLiteral("127.0.0.1:%1").arg(port)));
    const QVariantList remoteRecipients{recipient};
    QVERIFY(!model.beginKeyboardBroadcast(remoteRecipients).value(QStringLiteral("ok")).toBool());
    QVERIFY(model.beginKeyboardBroadcast(remoteRecipients, true).value(QStringLiteral("ok")).toBool());

    const QString command{QStringLiteral("echo KWIREMOTE")};
    for (const QChar character : command) {
        const QChar lower{character.toLower()};
        const int key = lower.isLetter() ? Qt::Key_A + lower.unicode() - QChar(u'a').unicode()
            : character == QLatin1Char(' ') ? Qt::Key_Space : -1;
        QVERIFY(key > 0);
        const auto result = model.sendKeyboardBroadcastKey(key, Qt::NoModifier, QString{character});
        QVERIFY2(result.value(QStringLiteral("ok")).toBool(), qPrintable(result.value(QStringLiteral("error")).toString()));
        QCOMPARE(result.value(QStringLiteral("delivered")).toInt(), 1);
    }
    const auto enter = model.sendKeyboardBroadcastKey(Qt::Key_Return, Qt::NoModifier, {});
    QVERIFY(enter.value(QStringLiteral("ok")).toBool());
    QVERIFY(enter.value(QStringLiteral("stoppedAfterKey")).toBool());
    QVERIFY(!model.keyboardBroadcastActive());
    QTRY_VERIFY_WITH_TIMEOUT(session->historyText().contains(QStringLiteral("KWIREMOTE")), 5000);

    QTRY_VERIFY_WITH_TIMEOUT(model.inputRecipients().constFirst().toMap().value(QStringLiteral("remoteEligible")).toBool(), 5000);
    QVERIFY(model.beginKeyboardBroadcast(remoteRecipients, true).value(QStringLiteral("ok")).toBool());
    session->setReadOnly(true);
    const auto drift = model.sendKeyboardBroadcastKey(Qt::Key_Z, Qt::NoModifier, QStringLiteral("z"));
    QVERIFY(!drift.value(QStringLiteral("ok")).toBool());
    QCOMPARE(drift.value(QStringLiteral("delivered")).toInt(), 0);
    QVERIFY(!model.keyboardBroadcastActive());
    model.closeAll(true);
}

void TabModelTest::crossPaneSearchAndOneShotWatch()
{
    TerminalSettings settings;
    settings.setDefaultPreset(m_shellPreset);
    TerminalPresets presets{&settings};
    TabModel model{&settings, &presets};
    QVERIFY(model.launchTab({.directory = QDir::tempPath()}));
    auto *session = model.currentSession();
    QTRY_COMPARE(session->state(), Session::State::Running);
    session->setActivityOnce(true);
    QVERIFY(session->activityOnce());
    QVERIFY(session->sendInput(QStringLiteral("printf '%s%s\\n' 'WORKFLOW_' 'MATCH'\n")));
    QTRY_VERIFY(session->historyText().contains(QStringLiteral("WORKFLOW_MATCH")));
    QTRY_VERIFY(!session->activityOnce());
    QVERIFY(!session->monitorActivity());

    const auto review = model.searchPaneHistory(QStringLiteral("WORKFLOW_MATCH"), true, true);
    QVERIFY(review.value(QStringLiteral("valid")).toBool());
    QCOMPARE(review.value(QStringLiteral("hits")).toList().size(), 1);
    const auto match = review.value(QStringLiteral("hits")).toList().first().toMap();
    QCOMPARE(match.value(QStringLiteral("id")).toString(), model.currentPaneId());
    QVERIFY(match.value(QStringLiteral("count")).toInt() >= 1);

    session->setPrivatePane(true);
    QVERIFY(model.hasPrivatePanes());
    const auto privateReview = model.searchPaneHistory(QStringLiteral("WORKFLOW_MATCH"), true, false);
    QCOMPARE(privateReview.value(QStringLiteral("excluded")).toInt(), 1);
    QVERIFY(privateReview.value(QStringLiteral("hits")).toList().isEmpty());
    QVERIFY(!model.saveWorkspace(QStringLiteral("Must not save")));
    session->setPrivatePane(false);
    QVERIFY(!model.hasPrivatePanes());
}

void TabModelTest::workspaceReviewAndRestore()
{
    TerminalSettings settings;
    settings.setDefaultPreset(m_shellPreset);
    TerminalPresets presets{&settings};
    TabModel model{&settings, &presets};
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY(model.launchTab({.directory = directory.path()}));
    QTRY_COMPARE(model.currentSession()->state(), Session::State::Running);
    QTRY_COMPARE(model.currentSession()->workingDirectory(), directory.path());
    const auto name = QStringLiteral("../Named workspace");
    model.currentSession()->setReadOnly(true);
    QVERIFY(model.saveWorkspace(name));
    const auto review = model.reviewWorkspace(name);
    QVERIFY(review.value(QStringLiteral("valid")).toBool());
    QVERIFY(!review.value(QStringLiteral("needsReplacement")).toBool());
    const auto revision = review.value(QStringLiteral("revision")).toString();
    QVERIFY(!revision.isEmpty());
    QCOMPARE(model.workspaceEntries().size(), 1);
    QTemporaryDir portable;
    QVERIFY(portable.isValid());
    const auto url = QUrl::fromLocalFile(portable.filePath(QStringLiteral("layout.json")));
    QVERIFY(model.exportWorkspace(name, revision, url));
    const auto copied = QStringLiteral("Imported workspace");
    auto imported = model.reviewWorkspaceImport(copied, url);
    QVERIFY(imported.value(QStringLiteral("valid")).toBool());
    QVERIFY(!imported.value(QStringLiteral("exists")).toBool());
    QVERIFY(model.importWorkspace(copied, url, imported.value(QStringLiteral("revision")).toString(), false));
    QCOMPARE(model.count(), 1);
    imported = model.reviewWorkspaceImport(copied, url);
    QVERIFY(imported.value(QStringLiteral("exists")).toBool());
    QVERIFY(!model.importWorkspace(copied, url, imported.value(QStringLiteral("revision")).toString(), false));
    const auto importedLayout = model.reviewWorkspace(copied);
    QVERIFY(importedLayout.value(QStringLiteral("valid")).toBool());
    QVERIFY(model.removeWorkspace(copied, importedLayout.value(QStringLiteral("revision")).toString()));
    QVERIFY(!model.restoreWorkspace(name, QStringLiteral("outdated"), true));
    QCOMPARE(model.count(), 1);

    // Missing directories are never silently substituted by a strict restore.
    QVERIFY(directory.remove());
    QVERIFY(model.reviewWorkspace(name).value(QStringLiteral("needsReplacement")).toBool());
    QVERIFY(!model.restoreWorkspace(name, revision, false));
    QCOMPARE(model.count(), 1);
    QVERIFY(model.restoreWorkspace(name, revision, true));
    QCOMPARE(model.count(), 2);
    QVERIFY(model.currentSession()->isReadOnly());
    const QVariantList skipped{QVariantMap{{QStringLiteral("key"), QStringLiteral("1:1")}, {QStringLiteral("skip"), true}}};
    QVERIFY(!model.reviewWorkspacePlan(name, revision, skipped).value(QStringLiteral("valid")).toBool());
    const QVariantList choices{QVariantMap{{QStringLiteral("key"), QStringLiteral("1:1")},
        {QStringLiteral("directory"), QDir::tempPath()}, {QStringLiteral("presetId"), m_shellPreset}}};
    const auto plan = model.reviewWorkspacePlan(name, revision, choices);
    QVERIFY(plan.value(QStringLiteral("valid")).toBool());
    QVERIFY(!plan.value(QStringLiteral("needsReplacement")).toBool());
    QVERIFY(!model.restoreWorkspacePlan(name, revision, QStringLiteral("stale"), choices, false));
    QVERIFY(model.restoreWorkspacePlan(name, revision, plan.value(QStringLiteral("planRevision")).toString(), choices, false));
    QCOMPARE(model.count(), 3);
    QVERIFY(model.currentSession()->isReadOnly());
    QVERIFY(model.removeWorkspace(name, revision));
    QVERIFY(!model.reviewWorkspace(name).value(QStringLiteral("valid")).toBool());
}

void TabModelTest::workspaceRestoresStackedPresentation()
{
    TerminalSettings settings;
    settings.setDefaultPreset(m_shellPreset);
    TerminalPresets presets{&settings};
    TabModel model{&settings, &presets};
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY(model.launchTab({.directory = directory.path()}));
    QTRY_COMPARE(model.currentSession()->state(), Session::State::Running);
    QVERIFY(model.splitPane(Qt::RightEdge));
    QCOMPARE(model.currentTab()->paneCount(), 2);
    QTRY_COMPARE(model.currentSession()->state(), Session::State::Running);
    QVERIFY(model.splitPane(Qt::BottomEdge));
    QCOMPARE(model.currentTab()->paneCount(), 3);
    QTRY_COMPARE(model.currentSession()->state(), Session::State::Running);
    model.currentTab()->setStacked(true);
    auto *floatingSession = model.currentTab()->sessionAt(1);
    auto *secondFloatingSession = model.currentTab()->sessionAt(2);
    QVERIFY(model.currentTab()->setPaneFloating(floatingSession, true));
    QVERIFY(model.currentTab()->setPaneFloating(secondFloatingSession, true));
    QVERIFY(model.currentTab()->setFloatingPaneGeometry(floatingSession, QRectF{0.2, 0.15, 0.55, 0.6}));
    QVERIFY(model.currentTab()->stackFloatingPane(floatingSession, secondFloatingSession));
    QVERIFY(model.currentTab()->setFloatingPanePinned(floatingSession, true));
    model.currentTab()->setCurrentSession(model.currentTab()->sessionAt(0));
    model.currentTab()->setFloatingPanesVisible(false);

    const auto name = QStringLiteral("Stacked and floating presentation restore");
    const auto document = QJsonDocument::fromJson(model.workspaceDocument(name));
    QCOMPARE(document.object().value(QStringLiteral("version")).toInt(), 4);
    QCOMPARE(document.object().value(QStringLiteral("tabs")).toArray().first().toObject().value(QStringLiteral("stacked")).toBool(), true);
    QCOMPARE(document.object().value(QStringLiteral("tabs")).toArray().first().toObject().value(QStringLiteral("floatingPanes")).toArray().size(), 2);
    QVERIFY(!document.object().value(QStringLiteral("tabs")).toArray().first().toObject().value(QStringLiteral("floatingPanesVisible")).toBool());
    QVERIFY(model.saveWorkspace(name));
    const auto review = model.reviewWorkspace(name);
    QVERIFY(review.value(QStringLiteral("valid")).toBool());
    const auto revision = review.value(QStringLiteral("revision")).toString();
    QVERIFY(!revision.isEmpty());
    QVERIFY(model.restoreWorkspace(name, revision, false));
    QCOMPARE(model.count(), 2);
    QVERIFY(model.currentTab()->stacked());
    QCOMPARE(model.currentTab()->paneCount(), 3);
    auto *restoredFloating = model.currentTab()->sessionAt(1);
    auto *restoredSecondFloating = model.currentTab()->sessionAt(2);
    QVERIFY(model.currentTab()->isPaneFloating(restoredFloating));
    QVERIFY(model.currentTab()->isPaneFloating(restoredSecondFloating));
    QVERIFY(model.currentTab()->isPaneInFloatingStack(restoredFloating));
    QCOMPARE(model.currentTab()->floatingPaneStackId(restoredFloating), model.currentTab()->floatingPaneStackId(restoredSecondFloating));
    QVERIFY(model.currentTab()->floatingPanePinned(restoredFloating));
    QVERIFY(!model.currentTab()->floatingPanesVisible());
    QCOMPARE(model.currentTab()->floatingPaneGeometry(restoredFloating), QRectF(0.2, 0.15, 0.55, 0.6));

    QTemporaryDir portable;
    QVERIFY(portable.isValid());
    const auto url = QUrl::fromLocalFile(portable.filePath(QStringLiteral("floating-layout.json")));
    QVERIFY(model.exportWorkspace(name, revision, url));
    const auto importedName = QStringLiteral("Imported floating presentation");
    const auto importReview = model.reviewWorkspaceImport(importedName, url);
    QVERIFY(importReview.value(QStringLiteral("valid")).toBool());
    QVERIFY(model.importWorkspace(importedName, url, importReview.value(QStringLiteral("revision")).toString(), false));
    const auto imported = model.reviewWorkspace(importedName);
    QVERIFY(imported.value(QStringLiteral("valid")).toBool());
    QVERIFY(model.restoreWorkspace(importedName, imported.value(QStringLiteral("revision")).toString(), false));
    QVERIFY(model.currentTab()->stacked());
    QVERIFY(model.currentTab()->isPaneFloating(model.currentTab()->sessionAt(1)));
    QVERIFY(model.currentTab()->isPaneFloating(model.currentTab()->sessionAt(2)));
    QVERIFY(model.currentTab()->isPaneInFloatingStack(model.currentTab()->sessionAt(1)));
    QCOMPARE(model.currentTab()->floatingPaneStackId(model.currentTab()->sessionAt(1)), model.currentTab()->floatingPaneStackId(model.currentTab()->sessionAt(2)));
    QVERIFY(model.currentTab()->floatingPanePinned(model.currentTab()->sessionAt(1)));
    QVERIFY(!model.currentTab()->floatingPanesVisible());

    auto legacy = document.object();
    legacy.insert(QStringLiteral("version"), 1);
    auto entries = legacy.value(QStringLiteral("tabs")).toArray();
    auto entry = entries.first().toObject();
    entry.remove(QStringLiteral("stacked"));
    entry.remove(QStringLiteral("floatingPanes"));
    entries[0] = entry;
    legacy.insert(QStringLiteral("tabs"), entries);
    const auto legacyBytes = QJsonDocument(legacy).toJson(QJsonDocument::Compact);
    const auto legacyReview = model.reviewWorkspaceDocument(legacyBytes);
    QVERIFY(legacyReview.value(QStringLiteral("valid")).toBool());
    QVERIFY(model.restoreWorkspaceDocument(legacyBytes, legacyReview.value(QStringLiteral("revision")).toString(), false));
    QVERIFY(!model.currentTab()->stacked());
    QVERIFY(model.removeWorkspace(name, revision));
    QVERIFY(model.removeWorkspace(importedName, imported.value(QStringLiteral("revision")).toString()));
}

void TabModelTest::workspaceCrashRecovery()
{
    QTemporaryDir workingDirectory;
    QVERIFY(workingDirectory.isValid());

    QProcess crashedWindow;
    crashedWindow.setProcessEnvironment(QProcessEnvironment::systemEnvironment());
    crashedWindow.start(QCoreApplication::applicationFilePath(),
                        {QStringLiteral("--write-crash-workspace"), m_shellPreset, workingDirectory.path()});
    QVERIFY(crashedWindow.waitForStarted(5000));

    const auto dataDirectory = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    const QDir dataDir(dataDirectory);
    QTRY_VERIFY_WITH_TIMEOUT(crashedWindow.state() == QProcess::NotRunning
                                 || !dataDir.entryList({QStringLiteral("workspace-recovery-*.json")}, QDir::Files).isEmpty(),
                             4000);
    if (dataDir.entryList({QStringLiteral("workspace-recovery-*.json")}, QDir::Files).isEmpty()) {
        QVERIFY(crashedWindow.state() == QProcess::NotRunning);
        QCOMPARE(crashedWindow.exitCode(), 0);
    }

    TerminalSettings settings;
    settings.setDefaultPreset(m_shellPreset);
    TerminalPresets presets{&settings};
    TabModel model{&settings, &presets};
    QVERIFY(std::ranges::none_of(model.workspaceEntries(), [](const auto &value) {
        return value.toMap().value(QStringLiteral("kind")).toString() == QLatin1String("recovery");
    }));

    QVERIFY(crashedWindow.waitForFinished(5000));
    QCOMPARE(crashedWindow.exitStatus(), QProcess::NormalExit);
    QCOMPARE(crashedWindow.exitCode(), 0);
    const auto entries = model.workspaceEntries();
    const auto found = std::ranges::find_if(entries, [](const auto &value) {
        return value.toMap().value(QStringLiteral("kind")).toString() == QLatin1String("recovery");
    });
    QVERIFY(found != entries.cend());
    const auto recovery = found->toMap();
    const auto recoveryName = recovery.value(QStringLiteral("name")).toString();
    QVERIFY(workingDirectory.remove());
    auto review = model.reviewWorkspace(recoveryName);
    QVERIFY(review.value(QStringLiteral("valid")).toBool());
    QVERIFY(review.value(QStringLiteral("needsReplacement")).toBool());
    QCOMPARE(review.value(QStringLiteral("tabs")).toInt(), 1);
    const auto revision = review.value(QStringLiteral("revision")).toString();
    QVERIFY(!model.restoreWorkspace(recoveryName, revision, false));
    QCOMPARE(model.count(), 0);

    const QVariantList choices{QVariantMap{{QStringLiteral("key"), QStringLiteral("1:1")},
                                           {QStringLiteral("directory"), QDir::tempPath()}}};
    const auto plan = model.reviewWorkspacePlan(recoveryName, revision, choices);
    QVERIFY(plan.value(QStringLiteral("valid")).toBool());
    QVERIFY(!plan.value(QStringLiteral("needsReplacement")).toBool());
    QVERIFY(model.restoreWorkspacePlan(recoveryName, revision, plan.value(QStringLiteral("planRevision")).toString(), choices, false));
    QCOMPARE(model.count(), 1);
    QTRY_COMPARE_WITH_TIMEOUT(model.currentSession()->state(), Session::State::Running, 5000);
    QTest::qWait(300);
    QVERIFY(!model.currentSession()->historyText().contains(QStringLiteral("RECOVERY_COMMAND_SENTINEL")));
    QVERIFY(std::ranges::none_of(model.workspaceEntries(), [](const auto &value) {
        return value.toMap().value(QStringLiteral("kind")).toString() == QLatin1String("recovery");
    }));

    QTRY_VERIFY_WITH_TIMEOUT(!dataDir.entryList({QStringLiteral("workspace-recovery-*.json")}, QDir::Files).isEmpty(), 3500);
    model.currentSession()->setPrivatePane(true);
    QTRY_VERIFY_WITH_TIMEOUT(dataDir.entryList({QStringLiteral("workspace-recovery-*.json")}, QDir::Files).isEmpty(), 1500);
}

void TabModelTest::teamRelayPolicy()
{
    QCOMPARE(TeamSyncClient::teamUrl(QStringLiteral("https://team.example.org"),QStringLiteral("alpha")).toString(),QStringLiteral("https://team.example.org/v1/teams/alpha/packages"));
    QVERIFY(TeamSyncClient::teamUrl(QStringLiteral("http://team.example.org"),QStringLiteral("alpha")).isEmpty());
    QVERIFY(TeamSyncClient::teamUrl(QStringLiteral("https://user:pw@team.example.org"),QStringLiteral("alpha")).isEmpty());
    QVERIFY(TeamSyncClient::teamUrl(QStringLiteral("https://team.example.org"),QStringLiteral("../beta")).isEmpty());
    QVERIFY(!TeamSyncClient::validEnvelope(QByteArray("plaintext")));
    QVERIFY(TeamSyncClient::validEnvelope(QByteArray("KWISYNC1")+QByteArray(64,'x')));
}

void TabModelTest::liveTeamRelayClient()
{
    const auto origin=qEnvironmentVariable("KWI_RELAY_TEST_ORIGIN");
    if(origin.isEmpty()) QSKIP("Requires isolated TLS relay fixture.");
    const auto writerToken=qEnvironmentVariable("KWI_RELAY_TEST_WRITER");
    const auto readerToken=qEnvironmentVariable("KWI_RELAY_TEST_READER");
    const auto cert=QSslCertificate::fromPath(qEnvironmentVariable("KWI_RELAY_TEST_CERT"));
    QVERIFY(!cert.isEmpty());
    const auto oldSsl=QSslConfiguration::defaultConfiguration();
    const auto oldProxy=QNetworkProxy::applicationProxy();
    auto restore=qScopeGuard([&]{QSslConfiguration::setDefaultConfiguration(oldSsl);QNetworkProxy::setApplicationProxy(oldProxy);});
    QNetworkProxy::setApplicationProxy(QNetworkProxy(QNetworkProxy::NoProxy));
    {
        TeamSyncClient untrusted;
        QVERIFY(untrusted.connectTeam(origin,QStringLiteral("alpha"),writerToken));
        QTRY_VERIFY_WITH_TIMEOUT(!untrusted.busy(),20000);
        QVERIFY(!untrusted.connected());
    }
    auto ssl=oldSsl;auto authorities=ssl.caCertificates();authorities.append(cert);ssl.setCaCertificates(authorities);
    QSslConfiguration::setDefaultConfiguration(ssl);
    TeamSyncClient writer,reader,wrongTeam;
    QVERIFY(writer.connectTeam(origin,QStringLiteral("alpha"),writerToken));
    QTRY_VERIFY_WITH_TIMEOUT(!writer.busy(),20000);
    QVERIFY2(writer.connected()&&writer.writable(),qPrintable(writer.message()));
    QVERIFY(wrongTeam.connectTeam(origin,QStringLiteral("beta"),writerToken));
    QTRY_VERIFY_WITH_TIMEOUT(!wrongTeam.busy(),20000);
    QVERIFY(!wrongTeam.connected());
    QTemporaryDir dir;QVERIFY(dir.isValid());
    const auto source=dir.filePath(QStringLiteral("source.kwisync"));
    const auto target=dir.filePath(QStringLiteral("download.kwisync"));
    const QByteArray envelope=QByteArray("KWISYNC1")+QByteArray(128,'x');
    QFile file(source);QVERIFY(file.open(QIODevice::WriteOnly));QCOMPARE(file.write(envelope),envelope.size());file.close();
    QVERIFY(writer.publish(QUrl::fromLocalFile(source),true));
    QTRY_VERIFY_WITH_TIMEOUT(!writer.busy()&&writer.packages().size()==1,20000);
    QVERIFY(reader.connectTeam(origin,QStringLiteral("alpha"),readerToken));
    QTRY_VERIFY_WITH_TIMEOUT(!reader.busy(),20000);
    QVERIFY2(reader.connected()&&!reader.writable(),qPrintable(reader.message()));
    QVERIFY(!reader.publish(QUrl::fromLocalFile(source),true));
    QCOMPARE(reader.packages().size(),1);
    const auto id=reader.packages().first().toMap().value(QStringLiteral("id")).toString();
    QSignalSpy downloaded(&reader,&TeamSyncClient::downloaded);
    QVERIFY(reader.download(id,QUrl::fromLocalFile(target),true));
    QTRY_COMPARE_WITH_TIMEOUT(downloaded.size(),1,20000);
    QFile received(target);QVERIFY(received.open(QIODevice::ReadOnly));QCOMPARE(received.readAll(),envelope);received.close();
    QVERIFY(!reader.download(id,QUrl::fromLocalFile(target),true));
    reader.disconnectTeam();QVERIFY(!reader.connected());QVERIFY(reader.packages().isEmpty());
}

void TabModelTest::savedAccountPolicy()
{
    AccountProfileSync::SavedAccount account{QStringLiteral("https://relay.example.org"),QStringLiteral("my-devices"),
        QByteArray(32,'a')+"."+QByteArray(64,'b'),QByteArray(1024,'p')};
    const auto raw=AccountProfileSync::encodeSavedAccount(account);
    QVERIFY(!raw.isEmpty());QVERIFY(raw.size()<=2400);
    AccountProfileSync::SavedAccount decoded;
    QVERIFY(AccountProfileSync::decodeSavedAccount(raw,decoded));
    QCOMPARE(decoded.origin,account.origin);QCOMPARE(decoded.account,account.account);
    QCOMPARE(decoded.token,account.token);QCOMPARE(decoded.pass,account.pass);
    QVERIFY(!AccountProfileSync::decodeSavedAccount(raw+" ",decoded)); // refuse malformed/noncanonical records
    auto bad=account;bad.origin=QStringLiteral("https://user:password@relay.example.org");
    QVERIFY(AccountProfileSync::encodeSavedAccount(bad).isEmpty());
    bad=account;bad.token=QByteArray("invalid");
    QVERIFY(AccountProfileSync::encodeSavedAccount(bad).isEmpty());
    bad=account;bad.pass=QByteArray(1025,'p');
    QVERIFY(AccountProfileSync::encodeSavedAccount(bad).isEmpty());
    QVERIFY(!AccountProfileSync::decodeSavedAccount(QByteArray(2401,'a'),decoded));
}

void TabModelTest::liveRememberedAccount()
{
    const auto stage=qEnvironmentVariable("KWI_REMEMBERED_STAGE");
    if(stage.isEmpty()||!qEnvironmentVariableIsSet("KWI_QUALIFY_KEYCHAIN"))
        QSKIP("Requires isolated native credential store and TLS account relay.");
    QSettings settingsProbe;settingsProbe.sync();QCOMPARE(settingsProbe.status(),QSettings::NoError);
    const auto cert=QSslCertificate::fromPath(qEnvironmentVariable("KWI_RELAY_TEST_CERT"));
    QVERIFY(!cert.isEmpty());
    const auto oldSsl=QSslConfiguration::defaultConfiguration();
    const auto oldProxy=QNetworkProxy::applicationProxy();
    auto restore=qScopeGuard([&]{QSslConfiguration::setDefaultConfiguration(oldSsl);QNetworkProxy::setApplicationProxy(oldProxy);});
    QNetworkProxy::setApplicationProxy(QNetworkProxy(QNetworkProxy::NoProxy));
    auto ssl=oldSsl;auto authorities=ssl.caCertificates();authorities.append(cert);ssl.setCaCertificates(authorities);
    QSslConfiguration::setDefaultConfiguration(ssl);
    TerminalSettings settings;TerminalPresets presets{&settings};TabModel model{&settings,&presets};
    AccountProfileSync sync;
    QVERIFY(sync.available()&&sync.keychainAvailable());
    const auto profile=QStringLiteral("Remembered account profile");
    const auto scope=QStringLiteral("io.github.snapetech_org.kwing.account-sync");
    const auto label=QStringLiteral("profile-sync-v1");
    using Mode=CredentialVault::Mode;
    if(stage==QLatin1String("store")){
        QVERIFY(!sync.remembered());QVERIFY(!sync.autoReconnectEnabled());
        const auto token=qEnvironmentVariable("KWI_RELAY_TEST_WRITER");
        const auto origin=qEnvironmentVariable("KWI_RELAY_TEST_ORIGIN");
        const auto pass=qEnvironmentVariable("KWI_TEST_ACCOUNT_PASSPHRASE");
        QVERIFY(!token.isEmpty()&&!pass.isEmpty()&&!origin.isEmpty());
        LaunchSettings launch;launch.command={QStringLiteral("/bin/sh")};
        QVERIFY(presets.savePreset(profile,launch));
        QVERIFY(!sync.connectAccount(&model,origin,QStringLiteral("alpha"),token,pass,false,true));
        QVERIFY(sync.connectAccount(&model,origin,QStringLiteral("alpha"),token,pass,true,true));
        QTRY_VERIFY_WITH_TIMEOUT(!sync.busy(),90000);
        QVERIFY2(sync.remembered()&&sync.autoReconnectEnabled(),qPrintable(sync.message()));
        QVERIFY(!CredentialVault::operate(Mode::Read,label,{}).ok);
        QSettings preferences;preferences.sync();
        for(const auto &key:preferences.allKeys()){
            const auto setting=preferences.value(key).toString();
            QVERIFY(!setting.contains(token)&&!setting.contains(pass));
        }
        sync.stop();QTRY_VERIFY_WITH_TIMEOUT(!sync.busy(),10000);
        QVERIFY(sync.remembered());
    }else if(stage==QLatin1String("resume")){
        QVERIFY(!qEnvironmentVariableIsSet("KWI_RELAY_TEST_WRITER"));
        QVERIFY(!qEnvironmentVariableIsSet("KWI_TEST_ACCOUNT_PASSPHRASE"));
        QVERIFY(sync.remembered()&&sync.autoReconnectEnabled());
        QVERIFY(presets.preset(profile).has_value());
        QVERIFY(!sync.resumeRemembered(&model,false));
        QVERIFY(sync.resumeRemembered(&model,true));
        QTRY_VERIFY_WITH_TIMEOUT(!sync.busy(),90000);
        QVERIFY2(sync.active(),qPrintable(sync.message()));
        QVERIFY2(sync.message().contains(QStringLiteral("cycle completed")),qPrintable(sync.message()));
        QVERIFY(sync.autoReconnectEnabled());
        QVERIFY(!sync.forgetRemembered(false));
        QVERIFY(sync.forgetRemembered(true));
        QTRY_VERIFY_WITH_TIMEOUT(!sync.busy(),15000);
        QVERIFY(!sync.active()&&!sync.remembered()&&!sync.autoReconnectEnabled());
        QVERIFY(!CredentialVault::operateScoped(Mode::Read,scope,label,{},2400).ok);
    }else{
        QCOMPARE(stage,QStringLiteral("forgotten"));
        QVERIFY(!sync.remembered()&&!sync.autoReconnectEnabled());
        QVERIFY(!sync.resumeRemembered(&model,true));
        QVERIFY(!CredentialVault::operateScoped(Mode::Read,scope,label,{},2400).ok);
        QVERIFY(presets.preset(profile).has_value());
        QVERIFY(!sync.resetSavedPreference(true)); // no unreviewed reset path
        // Simulate an externally deleted entry with the old local marker.
        QSettings marker;marker.setValue(QStringLiteral("accountSync/hasSaved"),true);
        marker.setValue(QStringLiteral("accountSync/autostart"),true);marker.sync();
        QVERIFY(sync.remembered());
        QVERIFY(sync.forgetRemembered(true));
        QTRY_VERIFY_WITH_TIMEOUT(!sync.busy(),15000);
        QVERIFY(!sync.autoReconnectEnabled());
        if(sync.remembered()){
            QVERIFY(sync.canResetSavedPreference());
            QVERIFY(!sync.resetSavedPreference(false));
            QVERIFY2(sync.resetSavedPreference(true),qPrintable(sync.message()));
        }
        QVERIFY(!sync.remembered());
    }
}

void TabModelTest::liveAccountProfileSync()
{
    const auto stage=qEnvironmentVariable("KWI_ACCOUNT_STAGE");
    if(stage.isEmpty())QSKIP("Requires isolated TLS account relay and separate device fixture.");
    const auto origin=qEnvironmentVariable("KWI_RELAY_TEST_ORIGIN"),token=qEnvironmentVariable("KWI_RELAY_TEST_WRITER");
    const auto cert=QSslCertificate::fromPath(qEnvironmentVariable("KWI_RELAY_TEST_CERT"));
    QVERIFY(!cert.isEmpty());
    const auto oldSsl=QSslConfiguration::defaultConfiguration();const auto oldProxy=QNetworkProxy::applicationProxy();
    auto restore=qScopeGuard([&]{QSslConfiguration::setDefaultConfiguration(oldSsl);QNetworkProxy::setApplicationProxy(oldProxy);});
    QNetworkProxy::setApplicationProxy(QNetworkProxy(QNetworkProxy::NoProxy));
    auto ssl=oldSsl;auto authorities=ssl.caCertificates();authorities.append(cert);ssl.setCaCertificates(authorities);QSslConfiguration::setDefaultConfiguration(ssl);
    TerminalSettings settings;TerminalPresets presets{&settings};TabModel model{&settings,&presets};
    AccountProfileSync sync;
    if(!sync.available())QSKIP("Envelope support unavailable.");
    const auto first=QStringLiteral("Account shell"),second=QStringLiteral("Account project");
    const auto pass=QStringLiteral("fixture recovery passphrase only");
    LaunchSettings launch;launch.command={QStringLiteral("/bin/sh"),QStringLiteral("-i")};launch.environment={QStringLiteral("LOCAL_ONLY=fixture")};
    if(stage==QLatin1String("seed")){
        QVERIFY(presets.savePreset(first,launch));
        auto project=launch;project.directoryMode=LaunchSettings::DirectoryMode::Home;
        QVERIFY(presets.savePreset(second,project));
    }else{
        QVERIFY(!presets.preset(first).has_value());QVERIFY(!presets.preset(second).has_value());
    }
    QVERIFY(sync.start(&model,origin,QStringLiteral("alpha"),token,pass,true));
    QTRY_VERIFY_WITH_TIMEOUT(!sync.busy(),90000);
    QVERIFY2(sync.message().contains(QStringLiteral("cycle completed")),qPrintable(sync.message()));
    auto row=[&](const QString &name){for(const auto &v:sync.profiles())if(v.toMap().value(QStringLiteral("name")).toString()==name)return v.toMap();return QVariantMap{};};
    QVERIFY(!row(first).isEmpty());QVERIFY(!row(second).isEmpty());
    if(stage!=QLatin1String("seed")){
        QVERIFY(!presets.preset(first).has_value());QVERIFY(!presets.preset(second).has_value());
        for(const auto &name:{first,second}){
            const auto branches=row(name).value(QStringLiteral("choices")).toList();
            QCOMPARE(branches.size(),1);
            const auto id=branches.first().toMap().value(QStringLiteral("id")).toString();
            QVERIFY(!sync.choose(name,id,false));
            QVERIFY(sync.choose(name,id,true));
            QTRY_VERIFY_WITH_TIMEOUT(!sync.busy(),90000);
            QVERIFY2(presets.preset(name).has_value(),qPrintable(sync.message()));
            QVERIFY(presets.preset(name)->launch.environment.isEmpty());
        }
        if(stage==QLatin1String("edit-command")||stage==QLatin1String("edit-directory")){
            const auto control=qEnvironmentVariable("KWI_ACCOUNT_CONTROL");
            QVERIFY(!control.isEmpty());
            // Both independent device processes recover a common base before
            // either publishes. The second keeps its original local base
            // while the first commits a distinct edit.
            const QDir coordination(control);
            QFile ready(coordination.filePath(stage+QStringLiteral(".ready")));
            QVERIFY(ready.open(QIODevice::WriteOnly|QIODevice::NewOnly));ready.close();
            QTRY_VERIFY_WITH_TIMEOUT(QFileInfo::exists(coordination.filePath(stage+QStringLiteral(".go"))),20000);
            auto updated=presets.preset(first)->launch;
            if(stage==QLatin1String("edit-command"))updated.command.append(QStringLiteral("-l"));
            else updated.directoryMode=LaunchSettings::DirectoryMode::Home;
            updated.environment={QStringLiteral("DEVICE_ONLY=yes")};
            QVERIFY(presets.savePreset(first,updated));
            sync.poll();QTRY_VERIFY_WITH_TIMEOUT(!sync.busy(),90000);
            QVERIFY2(sync.message().contains(QStringLiteral("cycle completed")),qPrintable(sync.message()));
            QCOMPARE(presets.preset(first)->launch.environment,updated.environment);
            if(stage==QLatin1String("edit-directory")){
                QVERIFY(presets.preset(first)->launch.command.contains(QStringLiteral("-l")));
                QVERIFY(presets.preset(first)->launch.directoryMode==LaunchSettings::DirectoryMode::Home);
            }
        }else{
            QVERIFY(presets.preset(first)->launch.command.contains(QStringLiteral("-l")));
            QVERIFY(presets.preset(first)->launch.directoryMode==LaunchSettings::DirectoryMode::Home);
            QVERIFY(presets.preset(second)->launch.directoryMode==LaunchSettings::DirectoryMode::Home);
        }
    }
    sync.stop();QTRY_VERIFY_WITH_TIMEOUT(!sync.busy(),10000);
}

void TabModelTest::continuousProfileSync()
{
    ProfileSync sync;
    if(!sync.available())QSKIP("OpenSSL envelope unavailable.");
    TerminalSettings settings;TerminalPresets presets{&settings};TabModel model{&settings,&presets};
    const auto name=QStringLiteral("Sync test"),channel=QStringLiteral("fixture");
    const QByteArray pass("test fixture secret only");
    QTemporaryDir dir;QVERIFY(dir.isValid());
    LaunchSettings initial;initial.command={QStringLiteral("/bin/sh")};initial.environment={QStringLiteral("KEEP=local")};
    const TerminalBackgroundImage initialImage{QDir(dir.path()).filePath(QStringLiteral("profile.png")),0.8,
                                               QStringLiteral("bottomRight"),QStringLiteral("fill")};
    QVERIFY(presets.savePreset(name,initial,true,{}, {},0,0.75,{}, {},{}, {},{},500,
                               {{QStringLiteral("liga"),0}},{{QStringLiteral("wdth"),90.0}},0.4,
                               QStringLiteral("8"),QStringLiteral("always"),initialImage));
    QVERIFY(settings.saveProfileKeyboardMappings({QVariantMap{{QStringLiteral("presetName"),name},
        {QStringLiteral("shortcut"),QStringLiteral("Ctrl+Alt+M")},{QStringLiteral("actionId"),QStringLiteral("terminal_send_text")},
        {QStringLiteral("text"),QStringLiteral("initial profile map")}}}).isEmpty());
    auto legacyDocument=QJsonDocument::fromJson(presets.portablePreset(name,true,true,true,true)).object();
    auto legacyAppearance=legacyDocument.value(QStringLiteral("appearance")).toObject();
    legacyAppearance.remove(QStringLiteral("icon"));
    legacyAppearance.remove(QStringLiteral("useAcrylic"));
    legacyAppearance.remove(QStringLiteral("unfocusedUseAcrylic"));
    legacyAppearance.remove(QStringLiteral("retroTerminalEffect"));
    legacyAppearance.remove(QStringLiteral("unfocusedRetroTerminalEffect"));
    legacyDocument.insert(QStringLiteral("appearance"),legacyAppearance);
    legacyDocument.insert(QStringLiteral("version"),14);
    const auto legacyDirectory=QDir(dir.path()).filePath(QStringLiteral("profile-sync-v14"));
    QVERIFY(QDir().mkpath(legacyDirectory));
    ProfileSync::Node legacyNode{QStringLiteral("0123456789abcdef0123456789abcdef"),{},legacyDocument,{}};
    QVERIFY(ProfileSync::writeNode(legacyDirectory,channel,name,legacyNode,pass));
    const auto saveLaunchKeepingAppearance=[&](const LaunchSettings &launch){
        const auto current=presets.preset(name);if(!current)return false;
        return presets.savePreset(name,launch,true,current->colorScheme,current->fontFamily,current->fontPointSize,current->backgroundOpacity,
            current->lightColorScheme,current->darkColorScheme,current->unfocusedColorScheme,current->unfocusedLightColorScheme,
            current->unfocusedDarkColorScheme,current->fontWeight,current->fontFeatures,current->fontAxes,current->unfocusedBackgroundOpacity,
            current->padding,current->scrollbarState,current->backgroundImage,current->unfocusedBackgroundImageOverride,current->unfocusedBackgroundImage,
            current->intenseTextStyle,current->cursorShape,current->cursorHeight,current->unfocusedCursorShape,current->unfocusedCursorHeight,
            current->tabColor,current->tabTitle,current->suppressApplicationTitle,current->hidden,current->icon,
            current->useAcrylic,current->unfocusedUseAcrylic,current->retroTerminalEffect,current->unfocusedRetroTerminalEffect);
    };
    QVERIFY(sync.start(&model,QUrl::fromLocalFile(dir.path()),channel,name,QString::fromLatin1(pass),true));
    QTRY_VERIFY_WITH_TIMEOUT(!sync.busy(),15000);
    auto graph=ProfileSync::readGraph(dir.path(),channel,name,pass);QVERIFY2(graph.ok,qPrintable(graph.error));QCOMPARE(graph.nodes.size(),1);
    auto id=ProfileSync::heads(graph.nodes).first();
    auto remote=graph.nodes.value(id).document;auto launch=remote.value(QStringLiteral("launch")).toObject();
    launch.insert(QStringLiteral("directoryMode"),1);remote.insert(QStringLiteral("launch"),launch);
    auto appearance=remote.value(QStringLiteral("appearance")).toObject();appearance.insert(QStringLiteral("fontWeight"),700);remote.insert(QStringLiteral("appearance"),appearance);
    appearance.insert(QStringLiteral("scrollbarState"),QStringLiteral("hidden"));remote.insert(QStringLiteral("appearance"),appearance);
    appearance.insert(QStringLiteral("backgroundImageOpacity"),0.6);remote.insert(QStringLiteral("appearance"),appearance);
    const auto remoteUnfocusedImage=QDir(dir.path()).filePath(QStringLiteral("inactive.png"));
    appearance.insert(QStringLiteral("unfocusedBackgroundImageOverride"),true);
    appearance.insert(QStringLiteral("unfocusedBackgroundImageSource"),remoteUnfocusedImage);
    appearance.insert(QStringLiteral("unfocusedBackgroundImageOpacity"),0.3);
    appearance.insert(QStringLiteral("unfocusedBackgroundImageAlignment"),QStringLiteral("bottomRight"));
    appearance.insert(QStringLiteral("unfocusedBackgroundImageStretchMode"),QStringLiteral("uniform"));
    appearance.insert(QStringLiteral("intenseTextStyle"),QStringLiteral("none"));
    appearance.insert(QStringLiteral("cursorShape"),QStringLiteral("vintage"));
    appearance.insert(QStringLiteral("cursorHeight"),73);
    appearance.insert(QStringLiteral("unfocusedCursorShape"),QStringLiteral("emptyBox"));
    appearance.insert(QStringLiteral("unfocusedCursorHeight"),41);
    appearance.insert(QStringLiteral("tabColor"),QStringLiteral("#123abc"));
    appearance.insert(QStringLiteral("tabTitle"),QStringLiteral("Synced profile title"));
    appearance.insert(QStringLiteral("suppressApplicationTitle"),true);
    appearance.insert(QStringLiteral("hidden"),true);
    appearance.insert(QStringLiteral("icon"),QStringLiteral("🧭"));
    appearance.insert(QStringLiteral("useAcrylic"),1);
    appearance.insert(QStringLiteral("unfocusedUseAcrylic"),0);
    appearance.insert(QStringLiteral("retroTerminalEffect"),1);
    appearance.insert(QStringLiteral("unfocusedRetroTerminalEffect"),0);
    remote.insert(QStringLiteral("appearance"),appearance);
    remote.insert(QStringLiteral("profileKeyboardMappings"),QJsonArray{QJsonObject{{QStringLiteral("shortcut"),QStringLiteral("Ctrl+Alt+N")},
        {QStringLiteral("actionId"),QStringLiteral("terminal_send_text")},{QStringLiteral("text"),QStringLiteral("remote profile map")}}});
    ProfileSync::Node branch{QStringLiteral("11111111111111111111111111111111"),{id},remote,{}};
    QVERIFY(ProfileSync::writeNode(dir.path(),channel,name,branch,pass));
    auto local=initial;local.command.append(QStringLiteral("-i"));
    auto localPreset=presets.preset(name);QVERIFY(localPreset);
    QVERIFY(saveLaunchKeepingAppearance(local));
    auto localAxes=localPreset->fontAxes;localAxes.insert(QStringLiteral("wdth"),92.0);
    auto localImage=localPreset->backgroundImage;localImage.alignment=QStringLiteral("topLeft");
    QVERIFY(presets.savePreset(name,local,true,localPreset->colorScheme,localPreset->fontFamily,localPreset->fontPointSize,
        localPreset->backgroundOpacity,localPreset->lightColorScheme,localPreset->darkColorScheme,localPreset->unfocusedColorScheme,
        localPreset->unfocusedLightColorScheme,localPreset->unfocusedDarkColorScheme,localPreset->fontWeight,localPreset->fontFeatures,
        localAxes,localPreset->unfocusedBackgroundOpacity,QStringLiteral("1, 2, 3, 4"),localPreset->scrollbarState,localImage,
        localPreset->unfocusedBackgroundImageOverride,localPreset->unfocusedBackgroundImage,localPreset->intenseTextStyle,
        localPreset->cursorShape,localPreset->cursorHeight,localPreset->unfocusedCursorShape,localPreset->unfocusedCursorHeight,
        localPreset->tabColor,localPreset->tabTitle,localPreset->suppressApplicationTitle,localPreset->hidden,localPreset->icon,
        localPreset->useAcrylic,localPreset->unfocusedUseAcrylic,localPreset->retroTerminalEffect,localPreset->unfocusedRetroTerminalEffect));
    sync.poll();QTRY_VERIFY_WITH_TIMEOUT(!sync.busy(),15000);
    // A published merge and local update must both have completed.
    QVERIFY2(presets.preset(name)->launch.directoryMode==LaunchSettings::DirectoryMode::Home,qPrintable(sync.message()));
    QCOMPARE(presets.preset(name)->launch.command,local.command);QCOMPARE(presets.preset(name)->launch.environment,initial.environment);
    const auto syncedMappings=QJsonDocument::fromJson(settings.profileKeyboardMappings().toUtf8()).array();
    QCOMPARE(syncedMappings.size(),1);
    QCOMPARE(syncedMappings.first().toObject().value(QStringLiteral("shortcut")).toString(),QStringLiteral("Ctrl+Alt+N"));
    QCOMPARE(syncedMappings.first().toObject().value(QStringLiteral("text")).toString(),QStringLiteral("remote profile map"));
    QCOMPARE(presets.preset(name)->fontWeight,700);QCOMPARE(presets.preset(name)->fontAxes.value(QStringLiteral("wdth")).toDouble(),92.0);
    QCOMPARE(presets.preset(name)->unfocusedBackgroundOpacity,0.4);
    QCOMPARE(presets.preset(name)->padding,QStringLiteral("1, 2, 3, 4"));
    QCOMPARE(presets.preset(name)->scrollbarState,QStringLiteral("hidden"));
    QCOMPARE(presets.preset(name)->backgroundImage.source,initialImage.source);
    QCOMPARE(presets.preset(name)->backgroundImage.opacity,0.6);
    QCOMPARE(presets.preset(name)->backgroundImage.alignment,QStringLiteral("topLeft"));
    QCOMPARE(presets.preset(name)->backgroundImage.stretchMode,QStringLiteral("fill"));
    QVERIFY(presets.preset(name)->unfocusedBackgroundImageOverride);
    QCOMPARE(presets.preset(name)->unfocusedBackgroundImage.source,remoteUnfocusedImage);
    QCOMPARE(presets.preset(name)->unfocusedBackgroundImage.opacity,0.3);
    QCOMPARE(presets.preset(name)->unfocusedBackgroundImage.alignment,QStringLiteral("bottomRight"));
    QCOMPARE(presets.preset(name)->unfocusedBackgroundImage.stretchMode,QStringLiteral("uniform"));
    QCOMPARE(presets.preset(name)->intenseTextStyle,QStringLiteral("none"));
    QCOMPARE(presets.preset(name)->cursorShape,QStringLiteral("vintage"));
    QCOMPARE(presets.preset(name)->cursorHeight,73);
    QCOMPARE(presets.preset(name)->unfocusedCursorShape,QStringLiteral("emptyBox"));
    QCOMPARE(presets.preset(name)->unfocusedCursorHeight,41);
    QCOMPARE(presets.preset(name)->tabColor,QStringLiteral("#123abc"));
    QCOMPARE(presets.preset(name)->tabTitle,QStringLiteral("Synced profile title"));
    QVERIFY(presets.preset(name)->suppressApplicationTitle);
    QVERIFY(presets.preset(name)->hidden);
    QCOMPARE(presets.preset(name)->icon,QStringLiteral("🧭"));
    QCOMPARE(presets.preset(name)->useAcrylic,1);
    QCOMPARE(presets.preset(name)->unfocusedUseAcrylic,0);
    QCOMPARE(presets.preset(name)->retroTerminalEffect,1);
    QCOMPARE(presets.preset(name)->unfocusedRetroTerminalEffect,0);
    graph=ProfileSync::readGraph(dir.path(),channel,name,pass);QVERIFY2(graph.ok,qPrintable(graph.error));
    QCOMPARE(graph.nodes.size(),3);id=ProfileSync::heads(graph.nodes).first();
    remote=graph.nodes.value(id).document;launch=remote.value(QStringLiteral("launch")).toObject();
    launch.insert(QStringLiteral("command"),QJsonArray{QStringLiteral("/bin/sh"),QStringLiteral("-c"),QStringLiteral("true")});remote.insert(QStringLiteral("launch"),launch);
    branch={QStringLiteral("22222222222222222222222222222222"),{id},remote,{}};
    QVERIFY(ProfileSync::writeNode(dir.path(),channel,name,branch,pass));
    local=presets.preset(name)->launch;local.command={QStringLiteral("/bin/sh"),QStringLiteral("-l")};QVERIFY(saveLaunchKeepingAppearance(local));
    sync.poll();QTRY_VERIFY_WITH_TIMEOUT(!sync.conflict().isEmpty(),15000);
    QCOMPARE(presets.preset(name)->launch.command,local.command);
    QVERIFY(sync.resolve(branch.id,true));QTRY_VERIFY_WITH_TIMEOUT(!sync.busy()&&sync.conflict().isEmpty(),15000);
    const QStringList expected{QStringLiteral("/bin/sh"),QStringLiteral("-c"),QStringLiteral("true")};
    QCOMPARE(presets.preset(name)->launch.command,expected);QCOMPARE(presets.preset(name)->launch.environment,initial.environment);
    sync.stop();QVERIFY(presets.removePreset(name));
}

void TabModelTest::sandboxExtensionPolicy()
{
    QVERIFY(SandboxExtension::parseResult(QByteArray(R"({"version":1,"message":"ok","draft":"git status"})")).contains(QStringLiteral("draft")));
    QVERIFY(SandboxExtension::parseResult(QByteArray(R"({"version":2,"message":"ok"})")).isEmpty());
    QVERIFY(SandboxExtension::parseResult(QByteArray(R"({"version":1,"draft":"git status\nanything"})")).isEmpty());
    const QByteArray valid(R"({"version":2,"facts":[{"label":"Check","value":"passed"}],"actions":[{"id":"copy","kind":"copy-text","label":"Copy","value":"report"}]})");
    QVERIFY(SandboxExtension::parseResult(valid).isEmpty());
    const QByteArray workflow(R"({"version":3,"actions":[{"id":"w","kind":"save-watch","label":"Watch","value":"READY"}]})");
    QVERIFY(SandboxExtension::parseResult(workflow,true).isEmpty());
    QVERIFY(!SandboxExtension::parseVersionedResult(workflow,3).isEmpty());
    QVERIFY(SandboxExtension::parseVersionedResult(valid,3).isEmpty());
    for(const QByteArray &invalid:{
        QByteArray(R"({"version":3,"actions":[{"id":"w","kind":"save-watch","label":"Watch","value":"line\nnext"}]})"),
        QByteArray(R"({"version":3,"actions":[{"id":"w","kind":"save-snippet","label":" Name ","value":"hello"}]})"),
        QByteArray(R"({"version":3,"actions":[{"id":"w","kind":"save-runbook","label":"Recipe","value":"{\"steps\":[{\"label\":\"X\",\"kind\":\"wait\",\"text\":\"7200\"}]}"}]})")})
        QVERIFY(SandboxExtension::parseVersionedResult(invalid,3).isEmpty());
    const QByteArray paneAction(R"({"version":4,"actions":[{"id":"x","kind":"connect-ssh","label":"New connection","value":"user@example.invalid"}]})");
    QVERIFY(!SandboxExtension::parseVersionedResult(paneAction,4).isEmpty());
    QVERIFY(SandboxExtension::parseVersionedResult(paneAction,3).isEmpty());
    for(const QByteArray &invalid:{
        QByteArray(R"({"version":4,"actions":[{"id":"x","kind":"connect-ssh","label":"SSH","value":"-oProxyCommand=bad"}]})"),
        QByteArray(R"({"version":4,"actions":[{"id":"x","kind":"save-host","label":"Host","value":"ssh://u:p@host"}]})"),
        QByteArray(R"({"version":4,"actions":[{"id":"x","kind":"open-local-shell","label":"Local","value":"relative"}]})"),
        QByteArray(R"({"version":4,"actions":[{"id":"x","kind":"save-composed-watch","label":"Watch","value":"{}"}]})"),
        QByteArray(R"({"version":4,"actions":[{"id":"x","kind":"save-serial-profile","label":"Serial","value":"{}"}]})")})
        QVERIFY(SandboxExtension::parseVersionedResult(invalid,4).isEmpty());
    // Duplicate JSON keys, including Unicode escapes that decode to the
    // same name, cannot be accepted under a different parser interpretation.
    QVERIFY(SandboxExtension::parseVersionedResult(QByteArray(R"({"version":4,"version":4,"message":"ambiguous"})"),4).isEmpty());
    QVERIFY(SandboxExtension::parseVersionedResult(QByteArray(R"({"version":4,"facts":[{"label":"One","l\u0061bel":"Two","value":"a"}]})"),4).isEmpty());
    QVERIFY(SandboxExtension::parseVersionedResult(QByteArray(R"({"version":4,"actions":[{"id":"x","kind":"save-serial-profile","label":"Serial","value":"{\"baud\":9600,\"baud\":115200,\"dataBits\":8,\"stopBits\":1,\"parity\":\"n\",\"flow\":\"n\"}"}]})"),4).isEmpty());
    const auto stateAction=QByteArray(R"({"version":5,"actions":[{"id":"state","kind":"save-state","label":"State","value":"hello"}]})");
    QVERIFY(!SandboxExtension::parseVersionedResult(stateAction,5).isEmpty());
    QVERIFY(SandboxExtension::parseVersionedResult(stateAction,4).isEmpty());
    QVERIFY(SandboxExtension::parseVersionedResult(QByteArray(R"({"version":5,"actions":[{"id":"a","kind":"save-state","label":"State","value":"one"},{"id":"b","kind":"save-state","label":"State","value":"two"}]})"),5).isEmpty());
    const auto result=SandboxExtension::parseResult(valid,true);
    QCOMPARE(result.value(QStringLiteral("facts")).toList().size(),1);
    QCOMPARE(result.value(QStringLiteral("actions")).toList().size(),1);
    for(const QByteArray &invalid:{
        QByteArray(R"({"version":1,"message":"ok"})"),
        QByteArray(R"({"version":2,"facts":[{"label":"a","value":12}]})"),
        QByteArray(R"({"version":2,"actions":[{"id":"x","kind":"execute","label":"Run","value":"ls"}]})"),
        QByteArray(R"({"version":2,"actions":[{"id":"x","kind":"paste-draft","label":"Paste","value":"ls\n"}]})"),
        QByteArray(R"({"version":2,"actions":[{"id":"x","kind":"open-https","label":"Open","value":"https://user:pw@example.org"}]})"),
        QByteArray(R"({"version":2,"actions":[{"id":"x","kind":"open-folder","label":"Open","value":"relative"}]})"),
        QByteArray(R"({"version":2,"actions":[{"id":"x","kind":"copy-text","label":"Copy","value":"a"},{"id":"x","kind":"copy-text","label":"Copy","value":"b"}]})")})
        QVERIFY(SandboxExtension::parseResult(invalid,true).isEmpty());

}
void TabModelTest::liveSandboxExtension()
{
    const auto path=qEnvironmentVariable("KWI_WASM_FIXTURE");
    if(path.isEmpty())QSKIP("Requires actual Wasmtime CLI and fixture");
    SandboxExtension extension;
    QVERIFY(extension.available());
    QVERIFY(extension.review(QUrl::fromLocalFile(path)));
    QVERIFY(!extension.run(extension.revision(),QStringLiteral("test"),false));
    QVERIFY(extension.run(extension.revision(),QStringLiteral("test"),true));
    QTRY_VERIFY_WITH_TIMEOUT(!extension.busy(),7000);
    QCOMPARE(extension.draft(),QStringLiteral("git status"));
    QCOMPARE(extension.message(),QStringLiteral("fixture"));
    // Build a real signed package from the exact runnable fixture. The
    // disposable publisher key is not a distribution or installer credential.
    QTemporaryDir signedFixture;QVERIFY(signedFixture.isValid());
    const auto key=signedFixture.filePath(QStringLiteral("fixture.pem"));
    const auto signedPath=signedFixture.filePath(QStringLiteral("fixture.kwiext"));
    const auto packageTool=QFINDTESTDATA("../integrations/extension-sdk/package.py");
    QVERIFY(!packageTool.isEmpty());
    QCOMPARE(QProcess::execute(QStringLiteral("openssl"),{QStringLiteral("genpkey"),QStringLiteral("-algorithm"),QStringLiteral("ED25519"),QStringLiteral("-out"),key}),0);
    QProcess maker;
    maker.start(QStringLiteral("python3"),{packageTool,QStringLiteral("pack"),QStringLiteral("--module"),path,
        QStringLiteral("--private-key"),key,QStringLiteral("--id"),QStringLiteral("test.fixture"),
        QStringLiteral("--name"),QStringLiteral("Fixture"),QStringLiteral("--release"),QStringLiteral("1"),
        QStringLiteral("--output"),signedPath});
    QVERIFY(maker.waitForFinished(30000));QCOMPARE(maker.exitCode(),0);
    const auto fingerprint=QString::fromLatin1(maker.readAllStandardOutput()).trimmed();QCOMPARE(fingerprint.size(),64);
    QVERIFY(extension.review(QUrl::fromLocalFile(signedPath)));QVERIFY(extension.signedPackage());
    QCOMPARE(extension.publisherFingerprint(),fingerprint);QVERIFY(!extension.publisherVerified());
    QVERIFY(!extension.run(extension.revision(),{},true));
    QVERIFY(!extension.verifyPublisher(QString(64,QLatin1Char('0')),true));
    QVERIFY(!extension.verifyPublisher(fingerprint,false));
    QVERIFY(extension.verifyPublisher(fingerprint,true));QVERIFY(extension.publisherVerified());
    QVERIFY(extension.run(extension.revision(),QStringLiteral("test"),true));
    QTRY_VERIFY_WITH_TIMEOUT(!extension.busy(),7000);
    QCOMPARE(extension.draft(),QStringLiteral("git status"));
    QFile signedFile(signedPath);QVERIFY(signedFile.open(QIODevice::ReadOnly));
    auto tampered=signedFile.readAll();signedFile.close();
    auto ambiguous=tampered;QVERIFY(ambiguous.endsWith('}'));ambiguous.chop(1);ambiguous+=",\"name\":\"Fixture\"}";
    const auto ambiguousPath=signedFixture.filePath(QStringLiteral("ambiguous.kwiext"));
    QFile ambiguousFile(ambiguousPath);QVERIFY(ambiguousFile.open(QIODevice::WriteOnly));
    QCOMPARE(ambiguousFile.write(ambiguous),ambiguous.size());ambiguousFile.close();
    QVERIFY(!extension.review(QUrl::fromLocalFile(ambiguousPath)));QVERIFY(extension.revision().isEmpty());
    QVERIFY(tampered.contains("Fixture"));tampered.replace("Fixture","Tampered");
    QVERIFY(signedFile.open(QIODevice::WriteOnly|QIODevice::Truncate));QCOMPARE(signedFile.write(tampered),tampered.size());signedFile.close();
    QVERIFY(!extension.review(QUrl::fromLocalFile(signedPath)));QVERIFY(extension.revision().isEmpty());

    const auto actions=qEnvironmentVariable("KWI_WASM_ACTIONS");
    QVERIFY(!actions.isEmpty());
    const auto actionPath=signedFixture.filePath(QStringLiteral("actions.kwiext"));
    QProcess actionMaker;
    actionMaker.start(QStringLiteral("python3"),{packageTool,QStringLiteral("pack"),QStringLiteral("--module"),actions,
        QStringLiteral("--private-key"),key,QStringLiteral("--id"),QStringLiteral("test.actions"),
        QStringLiteral("--name"),QStringLiteral("Actions"),QStringLiteral("--release"),QStringLiteral("2"),
        QStringLiteral("--capability"),QStringLiteral("explicit-context-actions-v2"),QStringLiteral("--output"),actionPath});
    QVERIFY(actionMaker.waitForFinished(30000));QCOMPARE(actionMaker.exitCode(),0);
    QVERIFY(extension.review(QUrl::fromLocalFile(actionPath)));QVERIFY(extension.actionProtocol());
    QVERIFY(!extension.installReviewed(extension.revision(),true));
    QVERIFY(extension.verifyPublisher(fingerprint,true));
    QVERIFY(!extension.installReviewed(extension.revision(),false));
    QVERIFY(extension.installReviewed(extension.revision(),true));QVERIFY(extension.installed());
    SandboxExtension installed;
    QVERIFY(installed.installedPackages().contains(QStringLiteral("test.actions")));
    QVERIFY(installed.loadInstalled(QStringLiteral("test.actions")));QVERIFY(installed.publisherVerified());
    QCOMPARE(installed.revision(),extension.revision());
    // Missing grants allow information but never host-action proposals.
    QVERIFY(!installed.runWithGrants(installed.revision(),{}, {QStringLiteral("unknown")},true));
    QVERIFY(!installed.runWithGrants(installed.revision(),{}, {QStringLiteral("copy-text"),QStringLiteral("copy-text")},true));
    QVERIFY(installed.run(installed.revision(),QStringLiteral("reviewed"),true));
    QTRY_VERIFY_WITH_TIMEOUT(!installed.busy(),7000);
    QCOMPARE(installed.facts().size(),1);
    QVERIFY(installed.proposals().isEmpty());
    QVERIFY(installed.message().contains(QStringLiteral("withheld")));
    const QStringList grants{QStringLiteral("copy-text"),QStringLiteral("paste-draft"),QStringLiteral("open-https"),QStringLiteral("open-folder")};
    QVERIFY(installed.runWithGrants(installed.revision(),QStringLiteral("reviewed"),grants,true));
    QTRY_VERIFY_WITH_TIMEOUT(!installed.busy(),7000);
    QCOMPARE(installed.message(),QStringLiteral("action fixture"));
    QCOMPARE(installed.facts().size(),1);QCOMPARE(installed.proposals().size(),3);
    TerminalSettings settings;settings.setDefaultPreset(m_shellPreset);
    TerminalPresets presets{&settings};TabModel model{&settings,&presets};
    QVERIFY(model.launchTab({.directory=QDir::tempPath()}));
    auto *session=model.currentSession();QTRY_COMPARE(session->state(),Session::State::Running);
    const auto pane=model.currentPaneId(),resultRevision=installed.resultRevision();
    QVERIFY(!installed.applyProposal(&model,QStringLiteral("copy"),resultRevision,pane,false));
    QVERIFY(!installed.applyProposal(&model,QStringLiteral("copy"),QStringLiteral("stale"),pane,true));
    QVERIFY(!installed.applyProposal(&model,QStringLiteral("paste"),resultRevision,QStringLiteral("wrong"),true));
    session->setPrivatePane(true);
    QVERIFY(installed.previewPaneContext(&model,pane,true).isEmpty());
    QVERIFY(!installed.applyProposal(&model,QStringLiteral("paste"),resultRevision,pane,true));
    session->setPrivatePane(false);
    QVERIFY(installed.applyProposal(&model,QStringLiteral("copy"),resultRevision,pane,true));
    QCOMPARE(QGuiApplication::clipboard()->text(),QStringLiteral("extension report"));
    QVERIFY(!installed.applyProposal(&model,QStringLiteral("copy"),resultRevision,pane,true));
    QCOMPARE(installed.proposals().size(),2);
    const auto originalRevision=installed.revision();
    // Revocation is visible to an already reviewed instance, including
    // a result obtained before another window disabled the extension.
    QVERIFY(!extension.setInstalledEnabled(originalRevision,false,false));
    QVERIFY(extension.setInstalledEnabled(originalRevision,false,true));
    QVERIFY(!extension.reviewedEnabled());
    QVERIFY(!installed.applyProposal(&model,QStringLiteral("paste"),resultRevision,pane,true));
    QVERIFY(installed.proposals().isEmpty());
    QVERIFY(!installed.runWithGrants(originalRevision,{},grants,true));
    SandboxExtension external;
    QVERIFY(external.review(QUrl::fromLocalFile(actionPath)));
    QVERIFY(external.verifyPublisher(fingerprint,true));
    QVERIFY(!external.runWithGrants(originalRevision,{},grants,true)); // no bypass via file review
    QVERIFY(extension.setInstalledEnabled(originalRevision,true,true));
    QVERIFY(!installed.runWithGrants(originalRevision,{},grants,true)); // generation changed
    QVERIFY(installed.loadInstalled(QStringLiteral("test.actions")));
    QVERIFY(installed.runWithGrants(originalRevision,{}, {QStringLiteral("copy-text")},true));
    QTRY_VERIFY_WITH_TIMEOUT(!installed.busy(),7000);
    QCOMPARE(installed.proposals().size(),1);
    QCOMPARE(installed.proposals().first().toMap().value(QStringLiteral("kind")).toString(),QStringLiteral("copy-text"));

    // A same-publisher update retains the previous exact package, including
    // its signed capability. Stale windows may no longer run or apply results.
    const auto updatePath=signedFixture.filePath(QStringLiteral("update.kwiext"));
    QProcess updateMaker;
    updateMaker.start(QStringLiteral("python3"),{packageTool,QStringLiteral("pack"),QStringLiteral("--module"),path,
        QStringLiteral("--private-key"),key,QStringLiteral("--id"),QStringLiteral("test.actions"),
        QStringLiteral("--name"),QStringLiteral("Actions"),QStringLiteral("--release"),QStringLiteral("3"),
        QStringLiteral("--output"),updatePath});
    QVERIFY(updateMaker.waitForFinished(30000));QCOMPARE(updateMaker.exitCode(),0);
    SandboxExtension update;
    QVERIFY(update.review(QUrl::fromLocalFile(updatePath)));QVERIFY(!update.actionProtocol());
    QVERIFY(update.registryInfo().value(QStringLiteral("currentActions")).toBool());
    QVERIFY(update.verifyPublisher(fingerprint,true));
    const auto nextRevision=update.revision();
    QVERIFY(update.installReviewed(nextRevision,true));
    QCOMPARE(update.registryInfo().value(QStringLiteral("previousRevision")).toString(),originalRevision);
    QVERIFY(!installed.runWithGrants(originalRevision,{},grants,true));
    QVERIFY(!installed.applyProposal(&model,QStringLiteral("copy"),installed.resultRevision(),pane,true));
    QVERIFY(!update.rollbackInstalled(nextRevision,originalRevision,false));
    QVERIFY(!update.rollbackInstalled(nextRevision,QStringLiteral("wrong"),true));
    QVERIFY(update.setInstalledEnabled(nextRevision,false,true));
    QVERIFY(update.rollbackInstalled(nextRevision,originalRevision,true));
    QVERIFY(update.actionProtocol());QCOMPARE(update.revision(),originalRevision);
    QVERIFY(!update.reviewedEnabled()); // rollback never silently re-enables
    QCOMPARE(update.registryInfo().value(QStringLiteral("previousRevision")).toString(),nextRevision);
    QVERIFY(update.setInstalledEnabled(originalRevision,true,true));
    QVERIFY(update.runWithGrants(originalRevision,{},grants,true));
    QTRY_VERIFY_WITH_TIMEOUT(!update.busy(),7000);
    QCOMPARE(update.proposals().size(),3);
    QVERIFY(!update.removeInstalled(originalRevision,false));
    QVERIFY(update.removeInstalled(originalRevision,true));
    QVERIFY(!installed.loadInstalled(QStringLiteral("test.actions")));
    QVERIFY(!extension.installReviewed(extension.revision(),true)); // stale snapshot can't reinstall behind user's back

    // Legacy single-revision registry records are still readable and upgrade
    // to the new format on an explicit mutation.
    const QDir registry(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)+QStringLiteral("/signed-extensions"));
    QFile originalFile(actionPath);QVERIFY(originalFile.open(QIODevice::ReadOnly));
    const auto originalBytes=originalFile.readAll();
    QFile legacy(registry.filePath(QStringLiteral("test.actions.installed")));
    QVERIFY(legacy.open(QIODevice::WriteOnly|QIODevice::NewOnly));
    const auto legacyJson=QJsonDocument(QJsonObject{{QStringLiteral("version"),1},{QStringLiteral("publisher"),fingerprint},
        {QStringLiteral("revision"),originalRevision},{QStringLiteral("package"),QString::fromLatin1(originalBytes.toBase64())}}).toJson(QJsonDocument::Compact);
    QCOMPARE(legacy.write(legacyJson),legacyJson.size());legacy.close();
    QVERIFY(installed.loadInstalled(QStringLiteral("test.actions")));QVERIFY(installed.reviewedEnabled());
    QVERIFY(installed.setInstalledEnabled(originalRevision,false,true));
    QFile damaged(registry.filePath(QStringLiteral("test.actions.installed")));
    QVERIFY(damaged.open(QIODevice::WriteOnly|QIODevice::Truncate));QCOMPARE(damaged.write("damaged"),qint64(7));damaged.close();
    QVERIFY(!installed.loadInstalled(QStringLiteral("test.actions")));
    QVERIFY(!extension.installReviewed(extension.revision(),true));
    QVERIFY(installed.removeDamagedInstalled(QStringLiteral("test.actions"),true));
    QVERIFY(!installed.installedPackages().contains(QStringLiteral("test.actions")));
    // Signed v3 workflow proposals extend, but never bypass, v2 grants.
    const auto v3Wat=QFINDTESTDATA("../integrations/extension-sdk/actions-v3.wat");
    QVERIFY(!v3Wat.isEmpty());
    const auto v3Wasm=signedFixture.filePath(QStringLiteral("v3.wasm"));
    QCOMPARE(QProcess::execute(QStringLiteral("wat2wasm"),{v3Wat,QStringLiteral("-o"),v3Wasm}),0);
    const auto v3Path=signedFixture.filePath(QStringLiteral("v3.kwiext"));
    QProcess v3Maker;
    v3Maker.start(QStringLiteral("python3"),{packageTool,QStringLiteral("pack"),QStringLiteral("--module"),v3Wasm,
        QStringLiteral("--private-key"),key,QStringLiteral("--id"),QStringLiteral("test.workflow"),
        QStringLiteral("--name"),QStringLiteral("Workflows"),QStringLiteral("--release"),QStringLiteral("3"),
        QStringLiteral("--capability"),QStringLiteral("explicit-context-actions-v3"),QStringLiteral("--output"),v3Path});
    QVERIFY(v3Maker.waitForFinished(30000));QCOMPARE(v3Maker.exitCode(),0);
    // A local directory scan is discovery only: valid signatures with
    // untrusted publisher identities, exact-package review and TOCTOU refusal.
    QTemporaryDir catalogFolder;QVERIFY(catalogFolder.isValid());
    const auto discoveredPath=catalogFolder.filePath(QStringLiteral("candidate.kwiext"));
    QVERIFY(QFile::copy(v3Path,discoveredPath));
    const auto badCatalogPath=catalogFolder.filePath(QStringLiteral("invalid.kwiext"));
    QFile badCatalog(badCatalogPath);QVERIFY(badCatalog.open(QIODevice::WriteOnly));
    QCOMPARE(badCatalog.write("invalid"),qint64(7));badCatalog.close();
    SandboxExtension discovery;
    QVERIFY(discovery.scanCatalog(QUrl::fromLocalFile(catalogFolder.path())));
    QTRY_VERIFY_WITH_TIMEOUT(!discovery.catalogBusy(),5000);
    QCOMPARE(discovery.catalog().size(),1);QVERIFY(discovery.revision().isEmpty());
    const auto catalogRow=discovery.catalog().first().toMap();
    QCOMPARE(catalogRow.value(QStringLiteral("protocol")).toInt(),3);
    QCOMPARE(catalogRow.value(QStringLiteral("fingerprint")).toString(),fingerprint);
    const auto catalogRevision=catalogRow.value(QStringLiteral("revision")).toString();
    const auto catalogPath=catalogRow.value(QStringLiteral("path")).toString();
    QVERIFY(!discovery.reviewCatalogEntry(catalogPath,QStringLiteral("wrong")));
    QVERIFY(discovery.reviewCatalogEntry(catalogPath,catalogRevision));
    QVERIFY(!discovery.publisherVerified());QVERIFY(!discovery.run(discovery.revision(),{},true));
    QFile swapped(discoveredPath);QVERIFY(swapped.open(QIODevice::Append));QCOMPARE(swapped.write(" "),qint64(1));swapped.close();
    QVERIFY(!discovery.reviewCatalogEntry(catalogPath,catalogRevision));QVERIFY(discovery.revision().isEmpty());
    discovery.clearCatalog();QVERIFY(discovery.catalog().isEmpty());
    QVERIFY(extension.review(QUrl::fromLocalFile(v3Path)));QCOMPARE(extension.protocolVersion(),3);
    QVERIFY(extension.verifyPublisher(fingerprint,true));
    QVERIFY(extension.installReviewed(extension.revision(),true));
    QVERIFY(extension.run(extension.revision(),QStringLiteral("reviewed"),true));
    QTRY_VERIFY_WITH_TIMEOUT(!extension.busy(),7000);
    QVERIFY(extension.proposals().isEmpty());QVERIFY(extension.message().contains(QStringLiteral("withheld")));
    const QStringList workflowGrants{QStringLiteral("save-snippet"),QStringLiteral("save-runbook"),QStringLiteral("save-watch")};
    QVERIFY(extension.runWithGrants(extension.revision(),QStringLiteral("reviewed"),{QStringLiteral("save-snippet")},true));
    QTRY_VERIFY_WITH_TIMEOUT(!extension.busy(),7000);QCOMPARE(extension.proposals().size(),1);
    QVERIFY(extension.runWithGrants(extension.revision(),QStringLiteral("reviewed"),workflowGrants,true));
    QTRY_VERIFY_WITH_TIMEOUT(!extension.busy(),7000);QCOMPARE(extension.proposals().size(),3);
    const auto workflowResult=extension.resultRevision();
    const auto snippetName=QStringLiteral("SDK v3 snippet fixture"),runbookName=QStringLiteral("SDK v3 runbook fixture"),watchName=QStringLiteral("SDK v3 watch fixture");
    QVERIFY(WorkflowStore::saveNew(WorkflowStore::Kind::Snippets,snippetName,QStringLiteral("existing")));
    QVERIFY(!extension.applyProposal(&model,QStringLiteral("snippet"),workflowResult,pane,true));
    QVERIFY(!WorkflowStore::saveNew(WorkflowStore::Kind::Snippets,snippetName,QStringLiteral("replacement")));
    const auto existing=WorkflowStore::entries(WorkflowStore::Kind::Snippets);
    bool unchanged=false;
    for(const auto &row:existing)if(row.toMap().value(QStringLiteral("name")).toString()==snippetName)
        unchanged=row.toMap().value(QStringLiteral("value")).toString()==QStringLiteral("existing");
    QVERIFY(unchanged);
    QVERIFY(WorkflowStore::remove(WorkflowStore::Kind::Snippets,snippetName));
    session->setPrivatePane(true);
    QVERIFY(!extension.applyProposal(&model,QStringLiteral("snippet"),workflowResult,pane,true));
    session->setPrivatePane(false);
    QVERIFY(!extension.applyProposal(&model,QStringLiteral("runbook"),workflowResult,QStringLiteral("wrong"),true));
    QVERIFY(!extension.applyProposal(&model,QStringLiteral("runbook"),workflowResult,pane,false));
    QVERIFY(extension.applyProposal(&model,QStringLiteral("snippet"),workflowResult,pane,true));
    QVERIFY(extension.applyProposal(&model,QStringLiteral("runbook"),workflowResult,pane,true));
    QVERIFY(extension.applyProposal(&model,QStringLiteral("watch"),workflowResult,pane,true));
    QVERIFY(extension.proposals().isEmpty());
    QVERIFY(!extension.applyProposal(&model,QStringLiteral("watch"),workflowResult,pane,true));
    bool runbookSaved=false,watchSaved=false;
    for(const auto &row:WorkflowStore::macroRecipes())if(row.toMap().value(QStringLiteral("name")).toString()==runbookName){
        QCOMPARE(row.toMap().value(QStringLiteral("steps")).toList().size(),2);runbookSaved=true;
    }
    for(const auto &row:WorkflowStore::outputWatchRecipes())if(row.toMap().value(QStringLiteral("name")).toString()==watchName){
        QCOMPARE(row.toMap().value(QStringLiteral("phrase")).toString(),QStringLiteral("SDK_V3_WATCH"));
        QVERIFY(!row.toMap().value(QStringLiteral("repeat")).toBool());watchSaved=true;
    }
    QVERIFY(runbookSaved);QVERIFY(watchSaved);
    QVERIFY(WorkflowStore::remove(WorkflowStore::Kind::Snippets,snippetName));
    QVERIFY(WorkflowStore::remove(WorkflowStore::Kind::MacroRecipes,runbookName));
    QVERIFY(WorkflowStore::remove(WorkflowStore::Kind::OutputWatchRecipes,watchName));
    QVERIFY(extension.removeInstalled(extension.revision(),true));
    // V4 proposals are bound to the invocation pane, rather than whichever
    // pane happens to be selected when the result is reviewed.
    const auto v4Wat=QFINDTESTDATA("../integrations/extension-sdk/actions-v4.wat");
    QVERIFY(!v4Wat.isEmpty());
    const auto v4Wasm=signedFixture.filePath(QStringLiteral("v4.wasm"));
    QCOMPARE(QProcess::execute(QStringLiteral("wat2wasm"),{v4Wat,QStringLiteral("-o"),v4Wasm}),0);
    const auto v4Path=signedFixture.filePath(QStringLiteral("v4.kwiext"));
    QProcess v4Maker;
    v4Maker.start(QStringLiteral("python3"),{packageTool,QStringLiteral("pack"),QStringLiteral("--module"),v4Wasm,
        QStringLiteral("--private-key"),key,QStringLiteral("--id"),QStringLiteral("test.pane"),
        QStringLiteral("--name"),QStringLiteral("Pane actions"),QStringLiteral("--release"),QStringLiteral("4"),
        QStringLiteral("--capability"),QStringLiteral("explicit-context-actions-v4"),QStringLiteral("--output"),v4Path});
    QVERIFY(v4Maker.waitForFinished(30000));QCOMPARE(v4Maker.exitCode(),0);
    QVERIFY(extension.review(QUrl::fromLocalFile(v4Path)));QCOMPARE(extension.protocolVersion(),4);
    QVERIFY(extension.verifyPublisher(fingerprint,true));
    const QStringList paneGrants{QStringLiteral("save-host"),QStringLiteral("save-composed-watch"),
        QStringLiteral("save-serial-profile"),QStringLiteral("open-local-shell"),QStringLiteral("connect-ssh")};
    QVERIFY(!extension.runWithGrants(extension.revision(),QStringLiteral("reviewed"),paneGrants,true));
    session->setPrivatePane(true);
    QVERIFY(extension.previewPaneMetadata(&model,pane,true).isEmpty());
    QVERIFY(!extension.runForPane(&model,extension.revision(),{},paneGrants,pane,{},true));
    session->setPrivatePane(false);
    const auto metadata=extension.previewPaneMetadata(&model,pane,true);
    QCOMPARE(metadata.size(),4);
    QVERIFY(!metadata.contains(QStringLiteral("host")));
    auto staleMetadata=metadata;staleMetadata.insert(QStringLiteral("columns"),-1);
    QVERIFY(!extension.runForPane(&model,extension.revision(),{},paneGrants,pane,staleMetadata,true));
    QVERIFY(extension.runForPane(&model,extension.revision(),QStringLiteral("reviewed"),paneGrants,pane,metadata,true));
    QTRY_VERIFY_WITH_TIMEOUT(!extension.busy(),7000);
    QCOMPARE(extension.boundPane(),pane);QCOMPARE(extension.proposals().size(),5);
    const auto paneResult=extension.resultRevision();
    session->setPrivatePane(true);
    QVERIFY(!extension.applyProposal(&model,QStringLiteral("ssh"),paneResult,pane,true));
    session->setPrivatePane(false);
    QVERIFY(!extension.applyProposal(&model,QStringLiteral("host"),paneResult,QStringLiteral("wrong"),true));
    const auto hostName=QStringLiteral("SDK v4 host fixture");
    QVERIFY(WorkflowStore::saveNew(WorkflowStore::Kind::Hosts,hostName,QStringLiteral("existing.invalid")));
    QVERIFY(!extension.applyProposal(&model,QStringLiteral("host"),paneResult,pane,true));
    QVERIFY(WorkflowStore::remove(WorkflowStore::Kind::Hosts,hostName));
    QVERIFY(extension.applyProposal(&model,QStringLiteral("host"),paneResult,pane,true));
    QVERIFY(extension.applyProposal(&model,QStringLiteral("watch"),paneResult,pane,true));
    QVERIFY(extension.applyProposal(&model,QStringLiteral("serial"),paneResult,pane,true));
    bool composedSaved=false,serialSaved=false;
    const auto composedName=QStringLiteral("SDK v4 watch fixture"),serialName=QStringLiteral("SDK v4 serial fixture");
    for(const auto &row:WorkflowStore::outputWatchRecipes())if(row.toMap().value(QStringLiteral("name")).toString()==composedName){
        QCOMPARE(row.toMap().value(QStringLiteral("mode")).toString(),QStringLiteral("ordered"));composedSaved=true;
    }
    for(const auto &row:WorkflowStore::serialProfiles())if(row.toMap().value(QStringLiteral("name")).toString()==serialName){
        QCOMPARE(row.toMap().value(QStringLiteral("baud")).toInt(),115200);serialSaved=true;
    }
    QVERIFY(composedSaved);QVERIFY(serialSaved);
    QVERIFY(WorkflowStore::remove(WorkflowStore::Kind::Hosts,hostName));
    QVERIFY(WorkflowStore::remove(WorkflowStore::Kind::OutputWatchRecipes,composedName));
    QVERIFY(WorkflowStore::remove(WorkflowStore::Kind::SerialProfiles,serialName));
    const auto oldCount=model.count();
    QVERIFY(!extension.applyProposal(&model,QStringLiteral("shell"),paneResult,pane,false));
    QCOMPARE(model.count(),oldCount);
    QVERIFY(extension.applyProposal(&model,QStringLiteral("shell"),paneResult,pane,true));
    QCOMPARE(model.count(),oldCount+1);
    QVERIFY(model.currentPaneId()!=pane);
    // A second proposal must not silently follow the newly opened tab.
    QVERIFY(!extension.applyProposal(&model,QStringLiteral("ssh"),paneResult,model.currentPaneId(),true));
    // Never contact the fixture SSH destination; test target and grant refusal.
    model.closeTab(model.currentIndex());
    // V5 stores only explicitly approved non-secret state in the exact
    // installed package's registry record; it never implicitly shares it.
    const auto v5Wat=QFINDTESTDATA("../integrations/extension-sdk/actions-v5.wat");
    QVERIFY(!v5Wat.isEmpty());
    const auto v5Wasm=signedFixture.filePath(QStringLiteral("v5.wasm"));
    QCOMPARE(QProcess::execute(QStringLiteral("wat2wasm"),{v5Wat,QStringLiteral("-o"),v5Wasm}),0);
    const auto v5Path=signedFixture.filePath(QStringLiteral("v5.kwiext"));
    QProcess v5Maker;
    v5Maker.start(QStringLiteral("python3"),{packageTool,QStringLiteral("pack"),QStringLiteral("--module"),v5Wasm,
        QStringLiteral("--private-key"),key,QStringLiteral("--id"),QStringLiteral("test.state"),
        QStringLiteral("--name"),QStringLiteral("Local state"),QStringLiteral("--release"),QStringLiteral("5"),
        QStringLiteral("--capability"),QStringLiteral("explicit-context-actions-v5"),QStringLiteral("--output"),v5Path});
    QVERIFY(v5Maker.waitForFinished(30000));QCOMPARE(v5Maker.exitCode(),0);
    QVERIFY(extension.review(QUrl::fromLocalFile(v5Path)));QCOMPARE(extension.protocolVersion(),5);
    QVERIFY(extension.verifyPublisher(fingerprint,true));
    const QStringList stateGrants{QStringLiteral("save-state")};
    QVERIFY(extension.previewSavedState(extension.revision(),true).isEmpty());
    QVERIFY(!extension.runWithGrants(extension.revision(),{},stateGrants,true));
    QVERIFY(extension.installReviewed(extension.revision(),true));
    QVERIFY(extension.previewSavedState(extension.revision(),false).isEmpty());
    const auto initial=extension.previewSavedState(extension.revision(),true);
    const auto initialRevision=initial.value(QStringLiteral("revision")).toString();
    QVERIFY(!initialRevision.isEmpty());QCOMPARE(initial.value(QStringLiteral("text")).toString(),QString());
    SandboxExtension secondWindow;
    QVERIFY(secondWindow.loadInstalled(QStringLiteral("test.state")));
    QVERIFY(!extension.runWithGrants(extension.revision(),{},stateGrants,true));
    QVERIFY(extension.runWithState(nullptr,extension.revision(),{},stateGrants,{},{},initialRevision,false,true));
    QVERIFY(secondWindow.runWithState(nullptr,secondWindow.revision(),{},stateGrants,{},{},initialRevision,true,true));
    QTRY_VERIFY_WITH_TIMEOUT(!extension.busy()&&!secondWindow.busy(),7000);
    QCOMPARE(extension.message(),QStringLiteral("state withheld"));
    QCOMPARE(secondWindow.message(),QStringLiteral("empty state included"));
    QCOMPARE(extension.proposals().size(),1);QCOMPARE(secondWindow.proposals().size(),1);
    const auto stateResult=extension.resultRevision();
    QVERIFY(!extension.applyProposal(&model,QStringLiteral("state"),stateResult,{},false));
    QVERIFY(extension.applyProposal(&model,QStringLiteral("state"),stateResult,{},true));
    QVERIFY(!secondWindow.applyProposal(&model,QStringLiteral("state"),secondWindow.resultRevision(),{},true));
    QVERIFY(!secondWindow.clearSavedState(secondWindow.revision(),initialRevision,true));
    const auto saved=secondWindow.previewSavedState(secondWindow.revision(),true);
    QCOMPARE(saved.value(QStringLiteral("text")).toString(),QStringLiteral("updated state"));
    const auto savedRevision=saved.value(QStringLiteral("revision")).toString();
    QVERIFY(savedRevision!=initialRevision);
    QVERIFY(!extension.runWithState(nullptr,extension.revision(),{},stateGrants,{},{},initialRevision,true,true));
    // Read-only review does not grant write proposals.
    QVERIFY(extension.runWithState(nullptr,extension.revision(),{},{},{},{},savedRevision,true,true));
    QTRY_VERIFY_WITH_TIMEOUT(!extension.busy(),7000);
    QVERIFY(extension.message().startsWith(QStringLiteral("state included")));
    QVERIFY(extension.proposals().isEmpty());
    QVERIFY(!extension.clearSavedState(extension.revision(),savedRevision,false));
    QVERIFY(extension.clearSavedState(extension.revision(),savedRevision,true));
    const auto cleared=secondWindow.previewSavedState(secondWindow.revision(),true);
    QCOMPARE(cleared.value(QStringLiteral("text")).toString(),QString());
    QVERIFY(cleared.value(QStringLiteral("revision")).toString()!=initialRevision);
    QVERIFY(cleared.value(QStringLiteral("revision")).toString()!=savedRevision);
    QVERIFY(extension.removeInstalled(extension.revision(),true));
    QVERIFY(secondWindow.previewSavedState(secondWindow.revision(),true).isEmpty());

    const auto loop=qEnvironmentVariable("KWI_WASM_LOOP");
    QVERIFY(!loop.isEmpty());
    QVERIFY(extension.review(QUrl::fromLocalFile(loop)));
    QVERIFY(extension.run(extension.revision(),{},true));
    QTRY_VERIFY_WITH_TIMEOUT(!extension.busy(),7000);
    QVERIFY(extension.draft().isEmpty());
    QVERIFY(!extension.message().isEmpty());
    for(const auto variable:{"KWI_WASM_OVERSIZED","KWI_WASM_MEMORY"}){
        const auto extra=qEnvironmentVariable(variable);QVERIFY(!extra.isEmpty());
        QVERIFY(extension.review(QUrl::fromLocalFile(extra)));
        QVERIFY(extension.run(extension.revision(),{},true));
        QTRY_VERIFY_WITH_TIMEOUT(!extension.busy(),7000);
        QVERIFY(extension.draft().isEmpty());QVERIFY(extension.message().contains(QStringLiteral("invalid v1 result")));
    }
}
void TabModelTest::projectIntegrationPolicy()
{
    ProjectTools browserPolicy;
    QVERIFY(!browserPolicy.cloudWebUrl(QStringLiteral("kube")).isValid()||browserPolicy.cloudWebUrl(QStringLiteral("kube")).isEmpty());
    QVERIFY(browserPolicy.cloudWebNavigationAllowed(QStringLiteral("aws"),QUrl(QStringLiteral("https://us-east-1.console.aws.amazon.com/cloudshell/home")),true));
    QVERIFY(browserPolicy.cloudWebNavigationAllowed(QStringLiteral("azure"),QUrl(QStringLiteral("https://login.microsoftonline.com/")),true));
    QVERIFY(browserPolicy.cloudWebNavigationAllowed(QStringLiteral("gcp"),QUrl(QStringLiteral("https://accounts.google.com/")),true));
    QVERIFY(browserPolicy.cloudWebNavigationAllowed(QStringLiteral("aws"),QUrl(QStringLiteral("about:blank")),false));
    for(const auto &url:{QStringLiteral("https://console.aws.amazon.com.evil.example/"),QStringLiteral("https://fakeconsole.aws.amazon.com/"),
        QStringLiteral("https://user:password@console.aws.amazon.com/"),QStringLiteral("https://console.aws.amazon.com:444/"),
        QStringLiteral("http://console.aws.amazon.com/"),QStringLiteral("file:///etc/passwd"),QStringLiteral("about:blank"),
        QStringLiteral("https://accounts.google.com/")})
        QVERIFY(!browserPolicy.cloudWebNavigationAllowed(QStringLiteral("aws"),QUrl(url),true));
    QCOMPARE(browserPolicy.cloudWebOrigin(QStringLiteral("aws"),QUrl(QStringLiteral("https://console.aws.amazon.com/path?secret=value"))),
        QStringLiteral("https://console.aws.amazon.com"));
    QCOMPARE(ProjectTools::parseMuxSessions(QByteArray("123.test (Detached)\n789.live (Attached)\n"),QStringLiteral("screen")).size(),1);
    QCOMPARE(ProjectTools::parseMuxSessions(QByteArray("test\n--danger\nother\n"),QStringLiteral("zellij")).size(),2);
    QByteArray worktrees;
    for(const auto &field : {QByteArray("worktree /tmp/project"),QByteArray("HEAD 123"),QByteArray("branch refs/heads/main"),QByteArray{}}) {
        worktrees += field; worktrees += '\0';
    }
    QCOMPARE(ProjectTools::parseWorktrees(worktrees).size(),1);
    const QByteArray tracker(R"([{"number":7,"title":"Review changes","url":"https://github.com/example/repo/issues/7","state":"OPEN"},{"number":9,"title":"Unsafe","url":"https://user:pw@example.org/9","state":"OPEN"}])");
    const auto tasks=ProjectTools::parseWorkItems(tracker,QStringLiteral("github-issues"));
    QCOMPARE(tasks.size(),1);
    QCOMPARE(tasks.first().toMap().value(QStringLiteral("number")).toInt(),7);
    const QByteArray gitlab(R"([{"iid":3,"title":"Local tracker","web_url":"https://gitlab.example.org/g/repo/-/issues/3","state":"opened"}])");
    QCOMPARE(ProjectTools::parseWorkItems(gitlab,QStringLiteral("gitlab-issues")).size(),1);
    QVERIFY(ProjectTools::parseWorkItems(QByteArray("not json"),QStringLiteral("github-pulls")).isEmpty());
    QVERIFY(ProjectTools::parseWorkItems(tracker,QStringLiteral("arbitrary")).isEmpty());
    QCOMPARE(ProjectTools::parsePanes(QByteArray("$1\t@2\t%3\t1\tsh\n")).size(),1);
    QCOMPARE(ProjectTools::parsePanes(QByteArray("$1|@2|%3|1|sleep\n")).size(),1);
    QCOMPARE(ProjectTools::parsePanes(QByteArray("$1|@2|%3|1|\n")).size(),1);
    QVERIFY(ProjectTools::parsePanes(QByteArray("$1|@2|%3|invalid|sleep\n")).isEmpty());
    QVERIFY(ProjectTools::parsePanes(QByteArray("-bad\t@2\t%3\t1\tsh\n")).isEmpty());
    QCOMPARE(ProjectTools::cloudCommand(QStringLiteral("aws"),QStringLiteral("i-12345678"),{}),
        QStringList({QStringLiteral("aws"),QStringLiteral("ssm"),QStringLiteral("start-session"),QStringLiteral("--target"),QStringLiteral("i-12345678")}));
    QVERIFY(ProjectTools::cloudCommand(QStringLiteral("gcp"),QStringLiteral("--help"),QStringLiteral("zone")).isEmpty());
    // Fixture executables verify the real asynchronous argument path without
    // contacting live customer accounts or requiring provider credentials.
    struct CloudFixture {QString provider,scope,group,binary,target;QByteArray response;};
    const QList<CloudFixture> cloudFixtures{
        {QStringLiteral("aws"),QStringLiteral("fixture"),QStringLiteral("ca-central-1"),QStringLiteral("aws"),QStringLiteral("i-12345678"),
            QByteArray(R"([{"target":"i-12345678","status":"Online"}])")},
        {QStringLiteral("azure"),QStringLiteral("12345678-1234-1234-1234-123456789abc"),QStringLiteral("group"),QStringLiteral("az"),QStringLiteral("vm-1"),
            QByteArray(R"([{"target":"vm-1","status":"Succeeded"}])")},
        {QStringLiteral("gcp"),QStringLiteral("fixture-project"),QStringLiteral("northamerica-northeast1-a"),QStringLiteral("gcloud"),QStringLiteral("vm-2"),
            QByteArray(R"([{"name":"vm-2","status":"RUNNING"}])")},
        {QStringLiteral("kube"),QStringLiteral("arn:aws:eks:example/cluster"),QStringLiteral("fixture"),QStringLiteral("kubectl"),QStringLiteral("pod-1"),
            QByteArray("pod-1   Running\n")}
    };
    QTemporaryDir providers;QVERIFY(providers.isValid());
    const auto oldPath=qgetenv("PATH");
    auto restorePath=qScopeGuard([&]{qputenv("PATH",oldPath);});
    const QByteArray fixturePath=QFile::encodeName(providers.path())+QDir::listSeparator().toLatin1()+oldPath;
    QVERIFY(qputenv("PATH",fixturePath));
    for(const auto &fixture:cloudFixtures){
        const auto argv=ProjectTools::cloudInventoryCommand(fixture.provider,fixture.scope,fixture.group);
        const auto shell=ProjectTools::scopedCloudCommand(fixture.provider,fixture.scope,fixture.target,fixture.group);
        QVERIFY(!argv.isEmpty()&&!shell.isEmpty());
        QCOMPARE(argv.first(),fixture.binary);QVERIFY(argv.contains(fixture.scope)&&argv.contains(fixture.group));
        QVERIFY(shell.contains(fixture.scope)&&shell.contains(fixture.group)&&shell.contains(fixture.target));
        QVERIFY(ProjectTools::cloudInventoryCommand(fixture.provider,QStringLiteral("--evil"),fixture.group).isEmpty());
        QVERIFY(ProjectTools::cloudInventoryCommand(fixture.provider,fixture.scope+QLatin1Char('\n'),fixture.group).isEmpty());
        QVERIFY(ProjectTools::scopedCloudCommand(fixture.provider,fixture.scope,QStringLiteral("--help"),fixture.group).isEmpty());
        const auto path=providers.filePath(fixture.binary);
        QFile mock(path);QVERIFY(mock.open(QIODevice::WriteOnly));
        const QByteArray script=QByteArray("#!/bin/sh\nprintf '%s\\n' \"$@\" > \"$0.argv\"\ncat <<'OUTPUT'\n")+fixture.response+"\nOUTPUT\n";
        QCOMPARE(mock.write(script),script.size());mock.close();
        QVERIFY(mock.setPermissions(QFileDevice::ReadOwner|QFileDevice::WriteOwner|QFileDevice::ExeOwner));
        ProjectTools cloud;
        QVERIFY(!cloud.listCloud(fixture.provider,fixture.scope,fixture.group,false));
        QVERIFY(cloud.listCloud(fixture.provider,fixture.scope,fixture.group,true));
        QTRY_VERIFY_WITH_TIMEOUT(!cloud.busy(),5000);
        QCOMPARE(cloud.rows().size(),1);
        QCOMPARE(cloud.rows().first().toMap().value(QStringLiteral("target")).toString(),fixture.target);
        QFile recorded(path+QStringLiteral(".argv"));QVERIFY(recorded.open(QIODevice::ReadOnly));
        const QByteArray expectedArgs=argv.mid(1).join(QLatin1Char('\n')).toUtf8()+"\n";
        QCOMPARE(recorded.readAll(),expectedArgs);recorded.close();
        const auto detailArgs=ProjectTools::cloudDetailCommand(fixture.provider,fixture.scope,fixture.target,fixture.group);
        QVERIFY(!detailArgs.isEmpty());QVERIFY(detailArgs.contains(fixture.scope)&&detailArgs.contains(fixture.group));
        QVERIFY(ProjectTools::cloudDetailCommand(fixture.provider,fixture.scope,QStringLiteral("--help"),fixture.group).isEmpty());
        QByteArray detail;
        if(fixture.provider==QLatin1String("kube"))detail="pod-1\nRunning\n2026-12-24T00:00:00Z\nweb\nworker\n";
        else if(fixture.provider==QLatin1String("gcp"))detail=R"({"name":"vm-2","status":"RUNNING","machineType":"fixture-type"})";
        else if(fixture.provider==QLatin1String("azure"))detail=R"({"target":"vm-1","status":"Succeeded","os":"Linux"})";
        else detail=R"({"target":"i-12345678","status":"Online","platform":"Linux"})";
        auto writeFixture=[&](const QByteArray &output){
            if(!mock.open(QIODevice::WriteOnly|QIODevice::Truncate))return false;
            const QByteArray content=QByteArray("#!/bin/sh\nprintf '%s\\n' \"$@\" > \"$0.argv\"\ncat <<'OUTPUT'\n")+output+"\nOUTPUT\n";
            const bool ok=mock.write(content)==content.size();mock.close();return ok;
        };
        // Avoid an extra blank record after the projected Kubernetes lines.
        if(detail.endsWith('\n'))detail.chop(1);
        QVERIFY(writeFixture(detail));
        QVERIFY(!cloud.inspectCloud(fixture.provider,fixture.scope,fixture.target,fixture.group,false));
        QVERIFY(cloud.inspectCloud(fixture.provider,fixture.scope,fixture.target,fixture.group,true));
        QTRY_VERIFY_WITH_TIMEOUT(!cloud.busy(),5000);
        QVERIFY(cloud.rows().size()>=3);
        QVERIFY(recorded.open(QIODevice::ReadOnly));
        const QByteArray expectedDetail=detailArgs.mid(1).join(QLatin1Char('\n')).toUtf8()+"\n";
        QCOMPARE(recorded.readAll(),expectedDetail);recorded.close();
        QByteArray accounts;
        if(fixture.provider==QLatin1String("azure"))accounts=R"([{"id":"12345678-1234-1234-1234-123456789abc","name":"Fixture"}])";
        else if(fixture.provider==QLatin1String("gcp"))accounts=R"([{"projectId":"fixture-project","name":"Fixture"}])";
        else accounts=fixture.scope.toUtf8();
        QVERIFY(writeFixture(accounts));
        QVERIFY(cloud.listCloudAccounts(fixture.provider,true));
        QTRY_VERIFY_WITH_TIMEOUT(!cloud.busy(),5000);
        QCOMPARE(cloud.rows().size(),1);
        QCOMPARE(cloud.rows().first().toMap().value(QStringLiteral("id")).toString(),fixture.scope);
        if(fixture.provider==QLatin1String("kube")){
            QVERIFY(ProjectTools::kubeContainerCommand(fixture.scope,fixture.target,fixture.group,QStringLiteral("--all"),true).isEmpty());
            const auto logs=ProjectTools::kubeContainerCommand(fixture.scope,fixture.target,fixture.group,QStringLiteral("web"),true);
            QVERIFY(logs.contains(QStringLiteral("--limit-bytes=16384")));
            QVERIFY(writeFixture(QByteArray("trusted fixture\x1b[31m")));
            QVERIFY(!cloud.readKubeLogs(fixture.scope,fixture.target,fixture.group,QStringLiteral("web"),false));
            QVERIFY(cloud.readKubeLogs(fixture.scope,fixture.target,fixture.group,QStringLiteral("web"),true));
            QTRY_VERIFY_WITH_TIMEOUT(!cloud.busy(),5000);
            QCOMPARE(cloud.rows().size(),1);
            const auto log=cloud.rows().first().toMap().value(QStringLiteral("value")).toString();
            QVERIFY(log.contains(QStringLiteral("trusted fixture")));QVERIFY(!log.contains(QChar(0x1b)));
            cloud.clearResults();QVERIFY(cloud.rows().isEmpty());
        }
    }
    bool detailValid=false;
    QVERIFY(ProjectTools::parseCloudDetail(QByteArray(R"({"target":"other","status":"Online"})"),QStringLiteral("aws"),QStringLiteral("i-12345678"),&detailValid).isEmpty());QVERIFY(!detailValid);
    bool inventoryValid=false;
    auto rows=ProjectTools::parseCloudInventory(QByteArray(R"([{"target":"--bad","status":"Online"},{"target":"i-12345678","status":"Online"},{"target":"i-12345678","status":"Online"}])"),
        QStringLiteral("aws"),&inventoryValid);
    QVERIFY(inventoryValid);QCOMPARE(rows.size(),1);
    QVERIFY(ProjectTools::parseCloudInventory(QByteArray("not JSON"),QStringLiteral("azure"),&inventoryValid).isEmpty());QVERIFY(!inventoryValid);
    QVERIFY(ProjectTools::parseCloudInventory(QByteArray(128*1024+1,'x'),QStringLiteral("kube"),&inventoryValid).isEmpty());QVERIFY(!inventoryValid);

    const auto reconnect=WorkflowStore::reconnectingSshCommand(QStringLiteral("user@host"));
    QVERIFY(reconnect.contains(QStringLiteral("BatchMode=yes")));
    QVERIFY(reconnect.contains(QStringLiteral("StrictHostKeyChecking=yes")));
    QVERIFY(reconnect.contains(QStringLiteral("RemoteCommand=none")));
    QCOMPARE(reconnect.last(),QStringLiteral("user@host"));
    QVERIFY(WorkflowStore::reconnectingSshCommand(QStringLiteral("-oProxyCommand=bad")).isEmpty());
    const auto project=WorkflowStore::remoteProjectCommand(QStringLiteral("test-host"),QStringLiteral("/srv/project & 'quoted'"));
    QVERIFY(project.contains(QStringLiteral("StrictHostKeyChecking=ask")));
    QVERIFY(project.contains(QStringLiteral("ForwardAgent=no")));
    QCOMPARE(project.at(project.size()-2),QStringLiteral("test-host"));
    QVERIFY(project.last().contains(QStringLiteral("'\\''")));
    QVERIFY(WorkflowStore::remoteProjectCommand(QStringLiteral("-oBad"),QStringLiteral("/srv/project")).isEmpty());
    QVERIFY(WorkflowStore::remoteProjectCommand(QStringLiteral("test-host"),QStringLiteral("relative")).isEmpty());
    QVERIFY(WorkflowStore::remoteProjectCommand(QStringLiteral("test-host"),QStringLiteral("/a/../b")).isEmpty());
    QVERIFY(WorkflowStore::remoteProjectCommand(QStringLiteral("test-host"),QStringLiteral("/a\ncommand")).isEmpty());
    const auto remoteDir=QStringLiteral("/srv/project & 'quoted'");
    const auto distro=WorkflowStore::wslProjectCommand(QStringLiteral("Ubuntu-24.04"),remoteDir);
    QCOMPARE(distro,QStringList({QStringLiteral("wsl.exe"),QStringLiteral("--distribution"),QStringLiteral("Ubuntu-24.04"),
        QStringLiteral("--cd"),remoteDir,QStringLiteral("--exec"),QStringLiteral("/bin/sh"),QStringLiteral("-l")}));
    QVERIFY(WorkflowStore::wslProjectCommand(QStringLiteral("--help"),remoteDir).isEmpty());
    QVERIFY(WorkflowStore::wslProjectCommand(QStringLiteral("Ubuntu"),QStringLiteral("/C:/path")).isEmpty());
    const auto container=QStringLiteral("0123456789ab");
    const auto docker=WorkflowStore::containerProjectCommand(QStringLiteral("docker"),QStringLiteral("desktop-linux"),container,remoteDir);
    QCOMPARE(docker,QStringList({QStringLiteral("docker"),QStringLiteral("--context"),QStringLiteral("desktop-linux"),
        QStringLiteral("exec"),QStringLiteral("-it"),QStringLiteral("--workdir"),remoteDir,QStringLiteral("--"),container,QStringLiteral("/bin/sh"),QStringLiteral("-l")}));
    QVERIFY(WorkflowStore::containerProjectCommand(QStringLiteral("docker"),QStringLiteral("--host"),container,remoteDir).isEmpty());
    QVERIFY(WorkflowStore::containerProjectCommand(QStringLiteral("docker"),QStringLiteral("default"),QStringLiteral("arbitrary-name"),remoteDir).isEmpty());
    QVERIFY(WorkflowStore::containerProjectCommand(QStringLiteral("podman"),QStringLiteral("machine"),container,QStringLiteral("/a/../secret")).isEmpty());
    const auto podman=WorkflowStore::containerProjectCommand(QStringLiteral("podman"),QStringLiteral("machine"),container,remoteDir);
    QVERIFY(podman.contains(QStringLiteral("--connection"))&&podman.contains(QStringLiteral("machine")));

    QCOMPARE(WorkflowStore::parseMuxSessions(QByteArray("work|2|1\n")).size(),1);

    const QByteArray good(R"({"version":1,"id":"test","name":"Test","actions":[{"id":"one","label":"Draft","type":"draft","value":"printf test"}]})");
    QCOMPARE(ProjectTools::parseExtension(good).size(),1);
    auto unsafe=good;unsafe.replace("printf test","line\\nsecond");
    QVERIFY(ProjectTools::parseExtension(unsafe).isEmpty());
    const QByteArray url(R"({"version":1,"id":"test","name":"Test","actions":[{"id":"one","label":"Link","type":"https","value":"file:///tmp/test"}]})");
    QVERIFY(ProjectTools::parseExtension(url).isEmpty());
}
void TabModelTest::liveProjectProviders()
{
    const auto project=qEnvironmentVariable("KWI_PROVIDER_FIXTURE");
    if(project.isEmpty())QSKIP("Requires isolated real multiplexer and Git providers.");
    ProjectTools tools;
    QVERIFY(tools.inspect(QUrl::fromLocalFile(project)));
    QTRY_VERIFY_WITH_TIMEOUT(!tools.busy(),15000);
    QCOMPARE(tools.rows().size(),2);
    TerminalSettings settings;settings.setDefaultPreset(m_shellPreset);
    TerminalPresets presets{&settings};
    for(const auto &provider:{QStringLiteral("tmux"),QStringLiteral("screen"),QStringLiteral("zellij")}){
        QVERIFY2(tools.discoverMux(provider),qPrintable(tools.message()));
        QTRY_VERIFY_WITH_TIMEOUT(!tools.busy(),15000);
        QVERIFY2(!tools.rows().isEmpty(),qPrintable(provider+QStringLiteral(": ")+tools.message()));
        QString session;
        for(const auto &value:tools.rows()){
            const auto row=value.toMap();const auto id=row.value(QStringLiteral("session")).toString();
            if(provider==QLatin1String("tmux")||id.contains(QStringLiteral("kwi-fixture-"))){session=id;break;}
        }
        QVERIFY2(!session.isEmpty(),qPrintable(provider));
        TabModel model{&settings,&presets};
        QVERIFY(!tools.attachMux(&model,session,false));
        QVERIFY2(tools.attachMux(&model,session,true),qPrintable(provider));
        QTRY_VERIFY_WITH_TIMEOUT(model.currentSession()!=nullptr,5000);
        const QString marker=QStringLiteral("KWI_")+provider.toUpper()+QStringLiteral("_READY");
        // Wait for live I/O through the attached provider. A marker printed
        // before attach can be absent from a provider's initial repaint.
        const QByteArray command=QByteArray("printf 'KWI_%s_READY\\n' '")+provider.toUpper().toLatin1()+"'\n";
        QTRY_VERIFY_WITH_TIMEOUT(model.currentSession()->state()==Session::State::Running,5000);
        QPointer<TerminalSession> attached{model.currentSession()};
        for(int attempt=0;attempt<12&&attached&&!attached->historyText().contains(marker);++attempt){
            QVERIFY2(attached->send(command),qPrintable(provider));
            QTest::qWait(750);
        }
        QVERIFY2(attached,qPrintable(provider+QStringLiteral(" exited before the live challenge")));
        QVERIFY2(attached->historyText().contains(marker),qPrintable(provider+QStringLiteral(": ")+attached->historyText().right(2000)));
        QVERIFY(model.currentSession()->state()==Session::State::Running);
    }
}

void TabModelTest::tmuxControlPolicy()
{
    const QString session=QStringLiteral("$9");
    const QByteArray layout("$9|@3|%1|0|0|49|24|100|24|1|1|2|3|1|0|0\n"
                            "$9|@3|%2|50|0|50|24|100|24|0|1|0|0|1|0|0\n");
    QCOMPARE(TmuxControl::parseLayout(layout,session).size(),2);
    const QByteArray extended("$9|@3|%1|0|0|100|24|100|24|1|1|2|3|1|0|0|0|0|0|0||0||||||||Ext 2|csi-u|1\n");
    const auto negotiated=TmuxControl::parseLayout(extended,session);
    QCOMPARE(negotiated.size(),1);
    QCOMPARE(negotiated.first().toMap().value(QStringLiteral("keyMode")).toString(),QStringLiteral("Ext 2"));
    QCOMPARE(negotiated.first().toMap().value(QStringLiteral("keyFormat")).toString(),QStringLiteral("csi-u"));
    QVERIFY(negotiated.first().toMap().value(QStringLiteral("inputOff")).toBool());
    QVERIFY(TmuxControl::parseLayout(layout,QStringLiteral("$8")).isEmpty());
    auto invalid=layout;invalid.replace("|50|0|50|24","|48|0|50|24");
    QVERIFY(TmuxControl::parseLayout(invalid,session).isEmpty());
    invalid=layout;invalid.replace("|%2|","|%1|");
    QVERIFY(TmuxControl::parseLayout(invalid,session).isEmpty());
    const auto grid=TmuxControl::styledGrid(QByteArray("\x1b[31mred\x1b[0m\nblue\n"),20,2,1,1,true);
    QVERIFY(grid.contains("\x1b[31mred"));
    QVERIFY(grid.contains("\x1b[2;1Hblue"));
    QVERIFY(TmuxControl::styledGrid(QByteArray("\x1b]52;c;YQ==\x07\n"),20,2,0,0,true).isEmpty());
    QVERIFY(TmuxControl::styledGrid(QByteArray("one\ntwo\nthree\n"),20,2,0,0,true).isEmpty());
    QVERIFY(TmuxControl::styledGrid(QByteArray("one\n"),20,2,20,0,true).isEmpty());
    GhosttyQt::Frame capture,streamed;
    capture.rows={{GhosttyQt::Cell{},GhosttyQt::Cell{}}};streamed.rows=capture.rows;
    streamed.rows[0][0].text=QStringLiteral(" ");streamed.rows[0][0].prompt=true;
    capture.cursor=QPoint(0,0);streamed.cursor=QPoint(1,0);
    QVERIFY(TmuxControl::sameCaptureCells(capture,streamed));
    streamed.rows[0][1].background=qRgb(255,0,0);
    QVERIFY(!TmuxControl::sameCaptureCells(capture,streamed));
    streamed.rows=capture.rows;streamed.rows[0][0].text=QStringLiteral("changed");
    QVERIFY(!TmuxControl::sameCaptureCells(capture,streamed));
    const auto command=TmuxControl::literalInputCommand(QStringLiteral("%3"),QStringLiteral("a;\"$é"));
    QCOMPARE(command,QByteArray("send-keys -l -t %3 -- \"\\141\\073\\042\\044\\303\\251\""));
    QVERIFY(TmuxControl::literalInputCommand(QStringLiteral("%3;kill-server"),QStringLiteral("x")).isEmpty());
    QVERIFY(TmuxControl::literalInputCommand(QStringLiteral("%3"),QStringLiteral("x\ny")).isEmpty());
    QCOMPARE(TmuxControl::pasteInputCommand(QStringLiteral("%3"),QStringLiteral("x\ny\t")),
        QByteArray("send-keys -H -t %3 1b 5b 32 30 30 7e 78 0a 79 09 1b 5b 32 30 31 7e"));
    QVERIFY(TmuxControl::pasteInputCommand(QStringLiteral("%3"),QStringLiteral("x\x1b[201~y")).isEmpty());
    QVERIFY(TmuxControl::pasteInputCommand(QStringLiteral("%3"),QStringLiteral("x\ry")).isEmpty());
    QVERIFY(TmuxControl::pasteInputCommand(QStringLiteral("%3"),QString(2050,u'x')).isEmpty());
    QVERIFY(TmuxControl::keyInputCommand(QStringLiteral("%3"),QStringLiteral("Enter; kill-server")).isEmpty());
    QCOMPARE(TmuxControl::keyInputCommand(QStringLiteral("%3"),QStringLiteral("Enter")),QByteArray("send-keys -t %3 Enter"));
    bool decoded=false;
    QCOMPARE(TmuxControl::decodeOutput(QByteArrayLiteral("one\\015\\012\\134"),&decoded),QByteArray("one\r\n\\"));
    QVERIFY(decoded);
    (void)TmuxControl::decodeOutput(QByteArrayLiteral("invalid\\999"),&decoded);
    QVERIFY(!decoded);
    QCOMPARE(TmuxControl::extendedOutput(QByteArray("%3 120 future : one\\015 two")),QByteArray("%3 one\\015 two"));
    QVERIFY(TmuxControl::extendedOutput(QByteArray("%3 nope : invalid")).isEmpty());
    QVERIFY(TmuxControl::extendedOutput(QByteArray("%3 12 missing")).isEmpty());
    QCOMPARE(TmuxControl::extendedKeyReport('A',Qt::ControlModifier|Qt::ShiftModifier,QStringLiteral("xterm")),QByteArray("\x1b[27;6;65~"));
    QCOMPARE(TmuxControl::extendedKeyReport('A',Qt::ControlModifier|Qt::ShiftModifier,QStringLiteral("csi-u")),QByteArray("\x1b[65;6u"));
    QCOMPARE(TmuxControl::extendedKeyReport('\\',Qt::ControlModifier,QStringLiteral("csi-u")),QByteArray("\x1b[92;5u"));
    QVERIFY(TmuxControl::extendedKeyReport('a',Qt::MetaModifier,QStringLiteral("xterm")).isEmpty());
    QCOMPARE(TmuxControl::mouseReport(0,5,4,false,true,false),QByteArray("\x1b[<0;5;4M"));
    QCOMPARE(TmuxControl::mouseReport(0,5,4,true,false,false),QByteArray("\x1b[M#%$"));
    QCOMPARE(TmuxControl::mouseReport(0,200,4,false,false,true),QByteArray::fromHex("1b5b4d20c3a824"));
    QVERIFY(TmuxControl::mouseReport(0,224,4,false,false,false).isEmpty());
    QCOMPARE(TmuxControl::wheelButton(120,false),64);
    QCOMPARE(TmuxControl::wheelButton(-120,false),65);
    QCOMPARE(TmuxControl::wheelButton(120,true),66);
    QCOMPARE(TmuxControl::wheelButton(-120,true),67);
    QCOMPARE(TmuxControl::mouseReport(TmuxControl::wheelButton(-1,true),5,4,false,true,false),QByteArray("\x1b[<67;5;4M"));
    const auto searchCommand=TmuxControl::searchInputCommand(QStringLiteral("%3"),QStringLiteral("x;#(bad)"),true,false);
    QCOMPARE(searchCommand,QByteArray("send-keys -X -t %3 search-backward-text \"\\170\\073\\043\\050\\142\\141\\144\\051\""));
    QVERIFY(TmuxControl::searchInputCommand(QStringLiteral("%3"),QStringLiteral("a\nb"),true,false).isEmpty());
    // tmux passthrough can arrive split across arbitrary control output
    // notifications. Isolate graphics data from all other wrapped controls.
    ReplayBuffer replay(20,4,4*1024*1024);
    const auto wrap=[](QByteArray payload) -> QByteArray {
        payload.replace("\x1b","\x1b\x1b");
        QByteArray result{"\x1bPtmux;"};
        result += payload;
        result += "\x1b\\";
        return result;
    };
    QVERIFY(replay.feedTmux(QByteArray("before\r\n")));
    const QByteArray wrapped=wrap(QByteArray("\x1b_Ga=T,i=1,s=1,v=1,f=32,c=2,r=1;/wAA/w==\x1b\\"));
    QVERIFY(replay.feedTmux(wrapped,false));
    GhosttyQt::Frame disabled;
    QVERIFY(replay.snapshot(disabled));
    QVERIFY(disabled.images.isEmpty());
    for(const char byte:wrapped)QVERIFY(replay.feedTmux(QByteArrayView(&byte,1)));
    GhosttyQt::Frame graphics;
    QVERIFY(replay.snapshot(graphics));
    QCOMPARE(graphics.images.size(),1);
    QCOMPARE(graphics.images.first().image.pixelColor(0,0),QColor(Qt::red));
    QCOMPARE(graphics.cursor,QPoint(0,1)); // passthrough cannot move the tmux cursor
    QVERIFY(replay.feedTmux(wrap(QByteArray("\x1b[2J")))); // not a graphic
    QVERIFY(replay.feedTmux(wrap(QByteArray("\x1b_Ga=T,i=2,t=f,f=100;L3RtcC9ub25leGlzdGVudA==\x1b\\"))));
    QVERIFY(replay.feedTmux(wrap(QByteArray("\x1b_Ga=T,i=2,f=32,s=1,v=1;")+QByteArray(1024*1024,'A')+"\x1b\\")));
    QVERIFY(replay.feedTmux(QByteArray("\r\nafter")));
    QVERIFY(replay.snapshot(graphics));
    QCOMPARE(graphics.images.size(),1);
    QVERIFY(replay.historyText().contains(QStringLiteral("before")));
    QVERIFY(replay.historyText().contains(QStringLiteral("after")));
    // Wrapped Sixel and iTerm bitmaps share the native image store but must
    // not move the tmux server cursor, even if their normal protocol would.
    replay.reset();
    const QByteArray legacySixel=wrap(QByteArray("\x1bP7;1q#1;2;100;0;0~\x1b\\"));
    const QByteArray legacyPng=wrap(QByteArray("\x1b]1337;File=inline=1;width=1;height=1:iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR4nGNgYPj/HwADAgH/5ncLrgAAAABJRU5ErkJggg==\x07"));
    QVERIFY(replay.feedTmux(legacySixel,false));QVERIFY(replay.snapshot(graphics));QVERIFY(graphics.images.isEmpty());
    QVERIFY(replay.feedTmux(QByteArray("\x1b[2;2H")));
    for(const char byte:legacySixel)QVERIFY(replay.feedTmux(QByteArrayView(&byte,1)));
    QVERIFY(replay.snapshot(graphics));QCOMPARE(graphics.images.size(),1);
    QCOMPARE(graphics.cursor,QPoint(1,1));
    QCOMPARE(graphics.images.first().image.pixelColor(0,0),QColor(Qt::red));
    QVERIFY(replay.feedTmux(QByteArray("\x1b[1;4H")));
    for(const char byte:legacyPng)QVERIFY(replay.feedTmux(QByteArrayView(&byte,1)));
    QVERIFY(replay.snapshot(graphics));QCOMPARE(graphics.images.size(),2);QCOMPARE(graphics.cursor,QPoint(3,0));
    bool blueBitmap=false;for(const auto &image:graphics.images)blueBitmap|=image.image.pixelColor(0,0)==QColor(Qt::blue);
    QVERIFY(blueBitmap);
    // Nested controls and non-inline downloads cannot produce a placement.
    QVERIFY(replay.feedTmux(wrap(QByteArray("\x1b]1337;File=inline=1:iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR4nGNgYPj/HwADAgH/5ncLrgAAAABJRU5ErkJggg==\x07\x1b[2J"))));
    QVERIFY(replay.feedTmux(wrap(QByteArray("\x1b]1337;File=inline=0:iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR4nGNgYPj/HwADAgH/5ncLrgAAAABJRU5ErkJggg==\x07"))));
    QVERIFY(replay.snapshot(graphics));QCOMPARE(graphics.images.size(),2);
    QVERIFY(replay.feedTmux(wrap(QByteArray("\x1b_Ga=d,d=A\x1b\\"))));
    QVERIFY(replay.snapshot(graphics));QVERIFY(graphics.images.isEmpty());
    replay.reset();QVERIFY(replay.snapshot(graphics));QVERIFY(graphics.images.isEmpty());
    TmuxControl control;
    QVERIFY(!control.copyModeSearch(QStringLiteral("test"),true,false,true));
    QVERIFY(!control.armDirect(true));
    QVERIFY(!control.start(session,false,false));
    QVERIFY(!control.start(QStringLiteral("-x"),false,true));
    QVERIFY(!control.sendText(QStringLiteral("%1"),QStringLiteral("x"),true));
}

void TabModelTest::liveTmuxControl()
{
    const auto session=qEnvironmentVariable("KWI_TMUX_CONTROL_SESSION");
    const auto left=qEnvironmentVariable("KWI_TMUX_CONTROL_LEFT");
    const auto right=qEnvironmentVariable("KWI_TMUX_CONTROL_RIGHT");
    if(session.isEmpty()) QSKIP("Requires the isolated tmux control-mode fixture.");
    QVERIFY(TmuxControl::validId(session,u'$'));
    QVERIFY(TmuxControl::validId(left,u'%')&&TmuxControl::validId(right,u'%'));
    {
        TmuxControl view;
        QVERIFY(view.start(session,false,true));
        QTRY_VERIFY_WITH_TIMEOUT(!view.active() || (view.panes().size()==2 && !view.image(left).isNull() && !view.image(right).isNull()),15000);
        QVERIFY2(view.active(),qPrintable(view.status()));
        QVERIFY(view.selectPane(left));
        QTRY_VERIFY_WITH_TIMEOUT(view.selectedText().contains(QStringLiteral("KWI_CONTROL_LEFT")),5000);
        QVERIFY(!view.canSend());
        QVERIFY(!view.sendKey(left,QStringLiteral("Enter"),true));
        const auto picture=view.image(left);
        QVERIFY(!picture.isNull());
        bool red=false;
        for(int y=0;y<picture.height()&&!red;++y)for(int x=0;x<picture.width();++x){
            const auto c=picture.pixelColor(x,y);
            if(c.red()>c.green()+40 && c.red()>c.blue()+40){red=true;break;}
        }
        QVERIFY(red);
        QVERIFY(view.selectPane(right));
        QTRY_VERIFY_WITH_TIMEOUT(view.selectedText().contains(QStringLiteral("KWI_CONTROL_RIGHT")),5000);
        QCOMPARE(view.gridWidth(),240);
        QCOMPARE(view.gridHeight(),30);
        view.stop();
        QVERIFY(view.panes().isEmpty()&&view.selectedText().isEmpty());
    }
    TmuxControl interactive;
    QVERIFY(interactive.start(session,true,true));
    QTRY_VERIFY_WITH_TIMEOUT(!interactive.active()||interactive.panes().size()==2,15000);
    QVERIFY2(interactive.active(),qPrintable(interactive.status()));
    QVERIFY(interactive.selectPane(right));
    QTRY_VERIFY_WITH_TIMEOUT(interactive.canSend(),15000);
    const auto text=QStringLiteral("printf '%s%s\\n' 'KWI_CONTROL_' 'SENT;$é'");
    QVERIFY(!interactive.sendText(left,text,true));
    QVERIFY(!interactive.sendText(right,text,false));
    QVERIFY(interactive.sendText(right,text,true));
    QTRY_VERIFY_WITH_TIMEOUT(interactive.canSend(),15000);
    QVERIFY(!interactive.selectedText().contains(QStringLiteral("KWI_CONTROL_SENT")));
    QVERIFY(interactive.sendKey(right,QStringLiteral("Enter"),true));
    QTRY_VERIFY_WITH_TIMEOUT(interactive.selectedText().contains(QStringLiteral("KWI_CONTROL_SENT;$é")),15000);
    QTRY_VERIFY_WITH_TIMEOUT(interactive.canSend(),15000);
    QVERIFY(!interactive.armDirect(false));
    QVERIFY(interactive.armDirect(true));
    QVERIFY(!interactive.directText(left,QStringLiteral("WRONG")));
    QVERIFY(interactive.directText(right,QStringLiteral("printf '%s%s\\n' 'KWI_DIRECT_' 'LIVE'")));
    const QKeyEvent enter(QEvent::KeyPress,Qt::Key_Return,Qt::NoModifier);
    QVERIFY(interactive.directKey(right,enter));
    QTRY_VERIFY_WITH_TIMEOUT(interactive.selectedText().contains(QStringLiteral("KWI_DIRECT_LIVE")),15000);
    QVERIFY(interactive.directInput());
    const auto keyScript=qEnvironmentVariable("KWI_TMUX_KEY_SCRIPT");
    if(!keyScript.isEmpty()){
        QVERIFY(interactive.directText(right,QStringLiteral("python3 '")+keyScript+QStringLiteral("'")));
        QVERIFY(interactive.directKey(right,enter));
        QTRY_VERIFY_WITH_TIMEOUT(interactive.selectedText().contains(QStringLiteral("KWI_KEYS_READY")),10000);
        const QKeyEvent semicolon(QEvent::KeyPress,Qt::Key_Semicolon,Qt::AltModifier);
        const QKeyEvent equal(QEvent::KeyPress,Qt::Key_Equal,Qt::AltModifier);
        const QKeyEvent backslash(QEvent::KeyPress,Qt::Key_Backslash,Qt::ControlModifier);
        QVERIFY(interactive.directKey(right,semicolon));
        QVERIFY(interactive.directKey(right,equal));
        QVERIFY(interactive.directKey(right,backslash));
        const QKeyEvent meta(QEvent::KeyPress,Qt::Key_A,Qt::MetaModifier,QStringLiteral("a"));
        QVERIFY(!interactive.directKey(right,meta));
        QTRY_VERIFY_WITH_TIMEOUT(interactive.selectedText().contains(QStringLiteral("KWI_KEYS_HEX_1b3b1b3d1c")),15000);
        // Exercise actual tmux application-negotiated modes, not a synthetic
        // encoder. The isolated fixture server may safely change its options.
        QCOMPARE(QProcess::execute(QStringLiteral("tmux"),{QStringLiteral("set-option"),QStringLiteral("-s"),QStringLiteral("extended-keys"),QStringLiteral("on")}),0);
        for(const auto &format:{QStringLiteral("xterm"),QStringLiteral("csi-u")}){
            QCOMPARE(QProcess::execute(QStringLiteral("tmux"),{QStringLiteral("set-option"),QStringLiteral("-s"),QStringLiteral("extended-keys-format"),format}),0);
            QVERIFY(interactive.directText(right,QStringLiteral("python3 '")+keyScript+QStringLiteral("' ")+format));
            QVERIFY(interactive.directKey(right,enter));
            const QString label=format==QStringLiteral("xterm")?QStringLiteral("KWI_EXT_XTERM"):QStringLiteral("KWI_EXT_CSIU");
            QTRY_VERIFY_WITH_TIMEOUT(interactive.selectedText().contains(label+QStringLiteral("_READY")),10000);
            QTRY_COMPARE_WITH_TIMEOUT(interactive.inputCapabilities().value(QStringLiteral("keyMode")).toString(),QStringLiteral("Ext 2"),5000);
            QTRY_COMPARE_WITH_TIMEOUT(interactive.inputCapabilities().value(QStringLiteral("keyFormat")).toString(),format,5000);
            const QKeyEvent shifted(QEvent::KeyPress,Qt::Key_A,Qt::ControlModifier|Qt::ShiftModifier,QStringLiteral("A"));
            QVERIFY(interactive.directKey(right,shifted));
            QVERIFY(interactive.directKey(right,backslash));
            const QByteArray expected=format==QStringLiteral("xterm")?QByteArray("\x1b[27;6;65~\x1b[27;5;92~"):QByteArray("\x1b[65;6u\x1b[92;5u");
            QTRY_VERIFY_WITH_TIMEOUT(interactive.selectedText().contains(label+QStringLiteral("_HEX_")),15000);
            QVERIFY2(interactive.selectedText().contains(label+QStringLiteral("_HEX_")+QString::fromLatin1(expected.toHex())),
                qPrintable(interactive.selectedText().right(1200)+QStringLiteral(" | ")+interactive.status()));
            QTRY_COMPARE_WITH_TIMEOUT(interactive.inputCapabilities().value(QStringLiteral("keyMode")).toString(),QStringLiteral("VT10x"),5000);
        }
    }
    const auto graphicsScript=qEnvironmentVariable("KWI_TMUX_GRAPHICS_SCRIPT");
    if(!graphicsScript.isEmpty()){
        QCOMPARE(QProcess::execute(QStringLiteral("tmux"),{QStringLiteral("set-option"),QStringLiteral("-p"),QStringLiteral("-t"),right,
            QStringLiteral("allow-passthrough"),QStringLiteral("on")}),0);
        QTRY_VERIFY_WITH_TIMEOUT(interactive.inputCapabilities().value(QStringLiteral("graphicsPassthrough")).toBool(),5000);
        QVERIFY(interactive.directText(right,QStringLiteral("python3 '")+graphicsScript+QStringLiteral("'")));
        QVERIFY(interactive.directKey(right,enter));
        QTRY_VERIFY_WITH_TIMEOUT(interactive.selectedText().contains(QStringLiteral("KWI_GRAPHICS_READY")),10000);
        interactive.disarmDirect();
        QTRY_VERIFY_WITH_TIMEOUT(interactive.canSend(),10000);
        QVERIFY(interactive.armDirect(true));
        QVERIFY(interactive.directText(right,QStringLiteral("g")));
        QTRY_VERIFY_WITH_TIMEOUT(interactive.selectedText().contains(QStringLiteral("KWI_GRAPHICS_DRAWN")),10000);
        QTRY_VERIFY_WITH_TIMEOUT(interactive.inputCapabilities().value(QStringLiteral("imageCount")).toInt()>0,2000);
        QTest::qWait(700); // survive authoritative capture reconciliation
        QVERIFY(interactive.inputCapabilities().value(QStringLiteral("imageCount")).toInt()>0);
        const auto picture=interactive.image(right);
        bool green=false;
        for(int y=0;y<picture.height()&&!green;++y)for(int x=0;x<picture.width();++x){
            const auto color=picture.pixelColor(x,y);
            if(color.green()>color.red()+40&&color.green()>color.blue()+40){green=true;break;}
        }
        QVERIFY(green);
        interactive.disarmDirect();
        QTRY_VERIFY_WITH_TIMEOUT(interactive.canSend(),10000);
        QVERIFY(interactive.armDirect(true));
        QVERIFY(interactive.directText(right,QStringLiteral("q")));
        QTRY_VERIFY_WITH_TIMEOUT(interactive.selectedText().contains(QStringLiteral("KWI_GRAPHICS_DONE")),10000);
        QTRY_COMPARE_WITH_TIMEOUT(interactive.inputCapabilities().value(QStringLiteral("imageCount")).toInt(),0,5000);
        interactive.disarmDirect();
        QTRY_VERIFY_WITH_TIMEOUT(interactive.canSend(),10000);
        QVERIFY(interactive.armDirect(true));
        QVERIFY(interactive.directText(right,QStringLiteral("l")));
        QTRY_VERIFY_WITH_TIMEOUT(interactive.selectedText().contains(QStringLiteral("KWI_LEGACY_DRAWN")),10000);
        QTRY_COMPARE_WITH_TIMEOUT(interactive.inputCapabilities().value(QStringLiteral("imageCount")).toInt(),2,5000);
        QTest::qWait(700);
        QCOMPARE(interactive.inputCapabilities().value(QStringLiteral("imageCount")).toInt(),2);
        const auto legacy=interactive.image(right);
        bool red=false,blue=false;
        for(int y=0;y<legacy.height()&&(!red||!blue);++y)for(int x=0;x<legacy.width();++x){
            const auto color=legacy.pixelColor(x,y);
            red|=color.red()>color.green()+40&&color.red()>color.blue()+40;
            blue|=color.blue()>color.green()+40&&color.blue()>color.red()+40;
        }
        QVERIFY(red&&blue);
        interactive.disarmDirect();
        QTRY_VERIFY_WITH_TIMEOUT(interactive.canSend(),10000);
        QVERIFY(interactive.armDirect(true));
        QVERIFY(interactive.directText(right,QStringLiteral("x")));
        QTRY_VERIFY_WITH_TIMEOUT(interactive.selectedText().contains(QStringLiteral("KWI_LEGACY_DONE")),10000);
        QTRY_COMPARE_WITH_TIMEOUT(interactive.inputCapabilities().value(QStringLiteral("imageCount")).toInt(),0,5000);

    }
    const auto pasteScript=qEnvironmentVariable("KWI_TMUX_PASTE_SCRIPT");
    if(!pasteScript.isEmpty()){
        interactive.disarmDirect();
        QTRY_VERIFY_WITH_TIMEOUT(interactive.canSend(),10000);
        QVERIFY(interactive.armDirect(true));
        QVERIFY(interactive.directText(right,QStringLiteral("python3 '")+pasteScript+QStringLiteral("'")));
        QVERIFY(interactive.directKey(right,enter));
        QTRY_VERIFY_WITH_TIMEOUT(interactive.selectedText().contains(QStringLiteral("KWI_PASTE_READY")),10000);
        interactive.disarmDirect();
        QTRY_VERIFY_WITH_TIMEOUT(interactive.canSend()&&interactive.inputCapabilities().value(QStringLiteral("bracketedPaste")).toBool(),10000);
        const QString paste=QStringLiteral("first\nsecond\t雪");
        QVERIFY(!interactive.pasteText(right,paste,false));
        QVERIFY(!interactive.pasteText(left,paste,true));
        QVERIFY(!interactive.pasteText(right,QStringLiteral("x\x1b[201~y"),true));
        QVERIFY(interactive.pasteText(right,paste,true));
        const QByteArray expected=QByteArray("\x1b[200~")+paste.toUtf8()+"\x1b[201~";
        QTRY_VERIFY_WITH_TIMEOUT(interactive.selectedText().contains(QStringLiteral("KWI_PASTE_HEX_")),15000);
        QVERIFY2(interactive.selectedText().contains(QStringLiteral("KWI_PASTE_HEX_")+QString::fromLatin1(expected.toHex())),
            qPrintable(interactive.selectedText().right(1000)));
        QTRY_VERIFY_WITH_TIMEOUT(interactive.canSend()&&!interactive.inputCapabilities().value(QStringLiteral("bracketedPaste")).toBool(),5000);
        QVERIFY(!interactive.pasteText(right,paste,true));
        QVERIFY(interactive.sendText(right,QStringLiteral("q"),true));
        // The disabled-mode fixture receives only the reviewed single byte.
        QTRY_VERIFY_WITH_TIMEOUT(interactive.selectedText().contains(QStringLiteral("KWI_PASTE_AFTER_71")),10000);
        QTRY_VERIFY_WITH_TIMEOUT(interactive.canSend(),10000);
        QVERIFY(interactive.armDirect(true));
    }
    const auto mouseScript=qEnvironmentVariable("KWI_TMUX_MOUSE_SCRIPT");
    if(!mouseScript.isEmpty()){
        QVERIFY(interactive.directText(right,QStringLiteral("python3 '")+mouseScript+QStringLiteral("'")));
        QVERIFY(interactive.directKey(right,enter));
        QTRY_VERIFY_WITH_TIMEOUT(interactive.selectedText().contains(QStringLiteral("KWI_MOUSE_READY")),10000);
        // The fixture sends actual DECSET mouse enable, then reads the
        // terminal bytes. No mock report or callback is used.
        bool mouseSent=false;
        QTRY_VERIFY_WITH_TIMEOUT(mouseSent || (mouseSent=interactive.directMouse(right,QPointF(0.1,0.1),Qt::LeftButton,Qt::LeftButton,Qt::NoModifier,0)),5000);
        QTRY_VERIFY_WITH_TIMEOUT(interactive.active() && interactive.selectedText().contains(QStringLiteral("KWI_MOUSE_HEX_1b5b3c30")),12000);
        QVERIFY2(interactive.active(),qPrintable(interactive.status()));
    }
    if(!mouseScript.isEmpty()){
        QVERIFY(interactive.directText(right,QStringLiteral("python3 '")+mouseScript+QStringLiteral("' classic")));
        QVERIFY(interactive.directKey(right,enter));
        QTRY_VERIFY_WITH_TIMEOUT(interactive.selectedText().contains(QStringLiteral("KWI_CLASSIC_READY")),10000);
        bool mouseSent=false;
        QTRY_VERIFY_WITH_TIMEOUT(mouseSent || (mouseSent=interactive.directMouse(right,QPointF(0.1,0.1),Qt::LeftButton,Qt::LeftButton,Qt::NoModifier,0)),5000);
        QTRY_VERIFY_WITH_TIMEOUT(interactive.active() && interactive.selectedText().contains(QStringLiteral("KWI_CLASSIC_HEX_1b5b4d20")),12000);
    }
    if(!mouseScript.isEmpty()){
        QVERIFY(interactive.directText(right,QStringLiteral("python3 '")+mouseScript+QStringLiteral("' utf8")));
        QVERIFY(interactive.directKey(right,enter));
        QTRY_VERIFY_WITH_TIMEOUT(interactive.selectedText().contains(QStringLiteral("KWI_UTF8_READY")),10000);
        bool mouseSent=false;
        QTRY_VERIFY_WITH_TIMEOUT(mouseSent || (mouseSent=interactive.directMouse(right,QPointF(0.95,0.1),Qt::LeftButton,Qt::LeftButton,Qt::NoModifier,0)),5000);
        // The fixture's right pane is wide enough to require a two-byte UTF-8 x coordinate.
        QTRY_VERIFY_WITH_TIMEOUT(interactive.selectedText().contains(QStringLiteral("KWI_UTF8_HEX_1b5b4d20c2")),12000);
    }
    if(!mouseScript.isEmpty()){
        QVERIFY(interactive.directText(right,QStringLiteral("python3 '")+mouseScript+QStringLiteral("' horizontal")));
        QVERIFY(interactive.directKey(right,enter));
        QTRY_VERIFY_WITH_TIMEOUT(interactive.selectedText().contains(QStringLiteral("KWI_HORIZONTAL_READY")),10000);
        bool wheelSent=false;
        QTRY_VERIFY_WITH_TIMEOUT(wheelSent || (wheelSent=interactive.directMouse(right,QPointF(0.1,0.1),Qt::NoButton,Qt::NoButton,Qt::NoModifier,0,-1,true)),5000);
        QTRY_VERIFY_WITH_TIMEOUT(interactive.selectedText().contains(QStringLiteral("KWI_HORIZONTAL_HEX_1b5b3c3637")),12000);
    }
    // Enter native copy mode independently while the UI still believes the
    // direct-input grant is valid. The server-side predicate must refuse
    // dispatch even before its asynchronous topology notification is handled.
    QTRY_VERIFY_WITH_TIMEOUT(!interactive.busy(),10000);
    QVERIFY(interactive.directInput());
    QCOMPARE(QProcess::execute(QStringLiteral("tmux"),{QStringLiteral("copy-mode"),QStringLiteral("-t"),right}),0);
    (void)interactive.directText(right,QStringLiteral("KWI_MUST_NOT_TYPE_IN_COPY_MODE"));
    QTRY_VERIFY_WITH_TIMEOUT(interactive.copyMode()&&!interactive.directInput()&&!interactive.busy(),15000);
    bool leaveStaleMode=false;
    QTRY_VERIFY_WITH_TIMEOUT(leaveStaleMode || (leaveStaleMode=interactive.copyModeAction(QStringLiteral("cancel"),true)),5000);
    QTRY_VERIFY_WITH_TIMEOUT(!interactive.copyMode()&&interactive.canSend(),15000);
    QVERIFY(!interactive.selectedText().contains(QStringLiteral("KWI_MUST_NOT_TYPE_IN_COPY_MODE")));
    interactive.disarmDirect();
    QTRY_VERIFY_WITH_TIMEOUT(interactive.canSend(),15000);
    QVERIFY(!interactive.copyModeAction(QStringLiteral("enter"),false));
    QVERIFY(interactive.copyModeAction(QStringLiteral("enter"),true));
    QTRY_VERIFY_WITH_TIMEOUT(interactive.copyMode()&&!interactive.busy(),10000);
    QVERIFY(!interactive.sendKey(right,QStringLiteral("Enter"),true));
    bool pageSent=false;
    QTRY_VERIFY_WITH_TIMEOUT(pageSent || (pageSent=interactive.copyModeAction(QStringLiteral("page-up"),true)),5000);
    QTRY_VERIFY_WITH_TIMEOUT(interactive.copyMode()&&!interactive.busy(),10000);
    QVERIFY(!interactive.copyModeSearch(QStringLiteral("KWI_CONTROL_SENT"),true,false,false));
    bool searchSent=false;
    QTRY_VERIFY_WITH_TIMEOUT(searchSent || (searchSent=interactive.copyModeSearch(QStringLiteral("KWI_CONTROL_SENT"),true,false,true)),5000);
    QTRY_VERIFY_WITH_TIMEOUT(interactive.copyMode()&&!interactive.busy(),10000);
    // The independently reported native search state proves this is a tmux
    // copy-mode search, not local text search or shell keystrokes.
    auto nativeSearch=[&] {
        QProcess query;
        query.start(QStringLiteral("tmux"),{QStringLiteral("display-message"),QStringLiteral("-p"),QStringLiteral("-t"),right,
            QStringLiteral("#{search_present}|#{search_count}")});
        if(!query.waitForFinished(2000)||query.exitCode()!=0)return QByteArray{};
        return query.readAllStandardOutput().trimmed();
    };
    QTRY_VERIFY_WITH_TIMEOUT(nativeSearch().startsWith("1|"),5000);
    bool selectSent=false;
    QTRY_VERIFY_WITH_TIMEOUT(selectSent || (selectSent=interactive.copyModeAction(QStringLiteral("begin-selection"),true)),5000);
    // Emacs copy mode has an active anchor but no nonempty selection
    // until the cursor moves. Vi mode may include its anchor immediately.
    QTRY_VERIFY_WITH_TIMEOUT(interactive.copyState().value(QStringLiteral("selectionActive")).toInt()==1,5000);
    bool moveSent=false;
    QTRY_VERIFY_WITH_TIMEOUT(moveSent || (moveSent=interactive.copyModeAction(QStringLiteral("cursor-right"),true)),5000);
    QTRY_VERIFY_WITH_TIMEOUT(interactive.copyMode()&&!interactive.busy(),5000);
    QTRY_VERIFY_WITH_TIMEOUT(interactive.copyState().value(QStringLiteral("selection")).toInt()==1,5000);
    bool copySent=false;
    QTRY_VERIFY_WITH_TIMEOUT(copySent || (copySent=interactive.copyModeAction(QStringLiteral("copy-selection"),true)),5000);
    QTRY_VERIFY_WITH_TIMEOUT(interactive.copyMode()&&!interactive.busy(),5000);
    QProcess buffer;
    buffer.start(QStringLiteral("tmux"),{QStringLiteral("show-buffer")});
    QVERIFY(buffer.waitForFinished(5000));
    QCOMPARE(buffer.exitCode(),0);
    QVERIFY(!buffer.readAllStandardOutput().isEmpty());
    bool cancelSent=false;
    QTRY_VERIFY_WITH_TIMEOUT(cancelSent || (cancelSent=interactive.copyModeAction(QStringLiteral("cancel"),true)),5000);
    QTRY_VERIFY_WITH_TIMEOUT(!interactive.copyMode()&&interactive.canSend(),10000);

    QProcess clients;
    clients.start(QStringLiteral("tmux"),{QStringLiteral("list-clients"),QStringLiteral("-F"),
        QStringLiteral("#{client_name}|#{session_id}|#{client_control_mode}")});
    QVERIFY(clients.waitForFinished(5000));
    QCOMPARE(clients.exitCode(),0);
    QStringList targets;
    for(const auto &line:clients.readAllStandardOutput().split('\n')){
        const auto fields=line.split('|');
        if(fields.size()==3&&QString::fromUtf8(fields[1])==session&&fields[2]=="1")
            targets.append(QString::fromUtf8(fields[0]));
    }
    QCOMPARE(targets.size(),1);
    bool recovering=false;
    connect(&interactive,&TmuxControl::changed,this,[&]{
        if(interactive.status().contains(QStringLiteral("Recovering a paused tmux stream")))recovering=true;
    });
    QCOMPARE(QProcess::execute(QStringLiteral("tmux"),{QStringLiteral("refresh-client"),QStringLiteral("-t"),targets.first(),
        QStringLiteral("-A"),right+QStringLiteral(":pause")}),0);
    QTRY_VERIFY_WITH_TIMEOUT(recovering,10000);
    QTRY_VERIFY_WITH_TIMEOUT(interactive.active()&&interactive.canSend(),10000);
    QVERIFY(interactive.sendText(right,QStringLiteral("printf 'KWI_%s\\n' STREAM_RECOVERED"),true));
    QTRY_VERIFY_WITH_TIMEOUT(interactive.canSend(),10000);
    QVERIFY(interactive.sendKey(right,QStringLiteral("Enter"),true));
    QTRY_VERIFY_WITH_TIMEOUT(interactive.selectedText().contains(QStringLiteral("KWI_STREAM_RECOVERED")),15000);
    QTRY_VERIFY_WITH_TIMEOUT(interactive.canSend(),10000);
    QVERIFY(interactive.armDirect(true));
    // A real external topology change must reconcile to the new layout without
    // selecting an unrelated pane or mutating other clients.
    QCOMPARE(QProcess::execute(QStringLiteral("tmux"),{QStringLiteral("split-window"),QStringLiteral("-v"),
             QStringLiteral("-d"),QStringLiteral("-t"),right,QStringLiteral("/bin/sh -i")}),0);
    QTRY_VERIFY_WITH_TIMEOUT(interactive.panes().size()==3,15000);
    QCOMPARE(interactive.selectedPane(),right);
    QVERIFY(!interactive.directInput());
    interactive.stop();
    QVERIFY(!interactive.active());
    QCOMPARE(QProcess::execute(QStringLiteral("tmux"),{QStringLiteral("has-session"),QStringLiteral("-t"),session}),0);
}

void TabModelTest::sessionSharingPolicy()
{
    // Verify changing style/foreground runs, decorated glyphs and true
    // blank cells after batching the isolated renderer's painter state.
    GhosttyQt::Frame frame;
    frame.columns=4;frame.cellPixels=QSize(10,20);frame.background=Qt::black;
    QVector<GhosttyQt::Cell> row(4);
    row[0].text=QStringLiteral("M");row[0].foreground=qRgb(255,0,0);
    row[1].text=QStringLiteral("M");row[1].foreground=qRgb(0,255,0);row[1].flags=GhosttyQt::BoldFont;
    row[2].text=QStringLiteral("M");row[2].foreground=qRgb(255,0,0);row[2].flags=GhosttyQt::Underline;
    row[3].text=QStringLiteral(" ");row[3].foreground=qRgb(0,255,0);row[3].flags=GhosttyQt::BoldFont;
    frame.rows.append(row);
    const auto preview=renderSharedFrame(frame);
    QCOMPARE(preview.size(),QSize(40,20));
    bool red=false,green=false,decorated=false;
    for(int y=0;y<preview.height();++y)for(int x=0;x<preview.width();++x){
        const auto pixel=preview.pixelColor(x,y);
        if(x<10)red|=pixel.red()>pixel.green()+32;
        else if(x<20)green|=pixel.green()>pixel.red()+32;
        else if(x<30)decorated|=pixel.red()>pixel.green()+32;
        else QCOMPARE(pixel,QColor(Qt::black));
    }
    QVERIFY(red&&green&&decorated);
    // A Kitty virtual-placement placeholder is not a glyph. With a
    // below-text image, rendering it as text would obscure its pixels.
    GhosttyQt::Frame graphic;
    graphic.columns=2;graphic.cellPixels=QSize(10,20);graphic.background=Qt::black;
    QVector<GhosttyQt::Cell> imageRow(2);
    imageRow[0].text=QString::fromUcs4(U"\U0010eeee");
    imageRow[0].flags=GhosttyQt::ImagePlaceholder;
    imageRow[1].text=QStringLiteral(" ");imageRow[1].defaultBackground=false;imageRow[1].background=qRgb(0,0,255);
    graphic.rows.append(imageRow);
    GhosttyQt::ImagePlacement placement;
    placement.layer=GhosttyQt::ImageLayer::BelowText;placement.cell=QPoint(0,0);placement.gridSize=QSize(1,1);
    placement.image=QImage(1,1,QImage::Format_RGB32);placement.image.fill(Qt::green);
    graphic.images.append(placement);
    const auto graphicPreview=renderSharedFrame(graphic);
    QCOMPARE(graphicPreview.size(),QSize(20,20));
    QCOMPARE(graphicPreview.pixelColor(5,10),QColor(Qt::green));
    QCOMPARE(graphicPreview.pixelColor(15,10),QColor(Qt::blue));
    TerminalSettings settings;
    settings.setDefaultPreset(m_shellPreset);
    TerminalPresets presets{&settings};
    TabModel model{&settings,&presets};
    QVERIFY(model.launchTab({.directory=QDir::tempPath()}));
    auto *session=model.currentSession();
    QTRY_COMPARE(session->state(),Session::State::Running);
    SessionShare host,guest,second,third;
    session->setPrivatePane(true);
    QVERIFY(!host.host(&model,true,true));
    session->setPrivatePane(false);
    QVERIFY(!host.host(&model,true,false));
    QVERIFY(host.host(&model,true,true));
    const auto token=host.invitation();
    QCOMPARE(token.size(),64);
    QVERIFY(guest.join(host.port(),token,true));
    QTRY_VERIFY_WITH_TIMEOUT(host.connected()&&guest.connected(),5000);
    QVERIFY(host.invitation().isEmpty());
    QVERIFY(host.inviteNext());const auto secondToken=host.invitation();QVERIFY(secondToken!=token);
    QVERIFY(second.join(host.port(),secondToken,true));
    QTRY_VERIFY_WITH_TIMEOUT(second.connected()&&host.peerCount()==2,5000);
    QVERIFY(host.inviteNext());
    QVERIFY(third.join(host.port(),token,true)); // replayed invitation must fail and not affect the existing guests
    QTRY_VERIFY_WITH_TIMEOUT(!third.joining(),5000);
    QVERIFY(guest.connected()&&second.connected());
    session->feed(QByteArray("reviewed-share-marker\r\n"));
    QTRY_VERIFY_WITH_TIMEOUT(guest.output().contains(QStringLiteral("reviewed-share-marker")),5000);
    QTRY_VERIFY_WITH_TIMEOUT(second.output().contains(QStringLiteral("reviewed-share-marker"))&&guest.hasScreen()&&second.hasScreen(),5000);
    QVERIFY(guest.screen().width()>0);
    const auto guests=host.peers();
    const auto first=std::ranges::find_if(guests,[](const auto &row){return row.toMap().value(QStringLiteral("label")).toString()==QStringLiteral("Guest 2");});
    QVERIFY(first!=guests.end());
    const auto secondId=first->toMap().value(QStringLiteral("id")).toString();
    QVERIFY(second.suggest(QStringLiteral("second draft")));
    QTRY_COMPARE(host.pendingDraft(),QStringLiteral("second draft"));
    QVERIFY(!host.setGuestDrafts(secondId,false,false));
    QVERIFY(host.setGuestDrafts(secondId,false,true));
    QTRY_VERIFY(!second.draftsAllowed());
    QVERIFY(host.pendingDraft().isEmpty());
    QVERIFY(!second.suggest(QStringLiteral("refused")));
    QVERIFY(guest.draftsAllowed());
    QVERIFY(host.setGuestDrafts(secondId,true,true));QTRY_VERIFY(second.draftsAllowed());
    QVERIFY(!host.setPaused(true,false));
    QVERIFY(host.setPaused(true,true));
    QTRY_VERIFY(guest.paused()&&second.paused());
    QVERIFY(!guest.hasScreen()&&guest.output().isEmpty());
    QVERIFY(host.invitation().isEmpty());QVERIFY(!host.inviteNext());
    QVERIFY(!guest.suggest(QStringLiteral("paused")));
    session->feed(QByteArray("paused-private-marker\r\n"));
    QTest::qWait(600);QVERIFY(guest.output().isEmpty());
    // Host explicitly reviews/clears the current viewport before resume.
    session->feed(QByteArray("\x1b[2J\x1b[Hresumed-visible-marker"));
    QVERIFY(host.setPaused(false,true));QVERIFY(!host.includesHistory());
    QTRY_VERIFY(!guest.paused()&&guest.output().contains(QStringLiteral("resumed-visible-marker")));
    QVERIFY(!guest.output().contains(QStringLiteral("paused-private-marker")));
    QVERIFY(host.revoke(secondId));
    QTRY_VERIFY_WITH_TIMEOUT(!second.connected()&&host.peerCount()==1,5000);
    QVERIFY(guest.connected());
    QVERIFY(!guest.suggest(QStringLiteral("echo fail\n")));
    QVERIFY(guest.suggest(QStringLiteral("echo safe")));
    QTRY_COMPARE(host.pendingDraft(),QStringLiteral("echo safe"));
    QVERIFY(!host.approve(false));
    QVERIFY(host.pendingDraft().isEmpty());
    session->setPrivatePane(true);
    QTRY_VERIFY(!host.hosting()&&!guest.connected());
    model.closeAll(true);
}
void TabModelTest::workflowStoreAndDraftPolicy()
{
    TerminalSettings settings;
    settings.setDefaultPreset(m_shellPreset);
    TerminalPresets presets{&settings};
    TabModel model{&settings, &presets};
    const auto matched=WorkflowStore::terminalAdvice(QStringLiteral("fatal: failed to push some refs\nsecret=do-not-repeat"),QStringLiteral("posix"));
    QCOMPARE(matched.size(),1);
    const auto advice=matched.first().toMap();
    QCOMPARE(advice.value(QStringLiteral("id")).toString(),QStringLiteral("git-nonfastforward"));
    QCOMPARE(advice.value(QStringLiteral("draft")).toString(),QStringLiteral("git status --short --branch"));
    for(const auto &value:advice)QVERIFY(!value.toString().contains(QStringLiteral("do-not-repeat")));
    QVERIFY(WorkflowStore::terminalAdvice(QStringLiteral("unrecognized unrelated output"),QStringLiteral("posix")).isEmpty());
    QVERIFY(WorkflowStore::terminalAdvice(QString(8193,QLatin1Char('a')),QStringLiteral("posix")).isEmpty());
    QVERIFY(WorkflowStore::terminalAdvice(QStringLiteral("Permission denied"),QStringLiteral("unknown")).first().toMap().value(QStringLiteral("draft")).toString().isEmpty());
    QVERIFY(WorkflowStore::terminalAdvice(QStringLiteral("Permission denied"),QStringLiteral("bash; bad")).isEmpty());
    QCOMPARE(WorkflowStore::terminalAdvice(QStringLiteral("command not found"),QStringLiteral("posix")).first().toMap().value(QStringLiteral("draft")).toString(),QStringLiteral("command -v {{command:arg}}"));
    QCOMPARE(WorkflowStore::terminalAdvice(QStringLiteral("No space left on device"),QStringLiteral("powershell")).first().toMap().value(QStringLiteral("draft")).toString(),QStringLiteral("Get-PSDrive -PSProvider FileSystem"));
    const auto hostKey=WorkflowStore::terminalAdvice(QStringLiteral("REMOTE HOST IDENTIFICATION HAS CHANGED"),QStringLiteral("posix")).first().toMap();
    QVERIFY(hostKey.value(QStringLiteral("draft")).toString().isEmpty());
    QVERIFY(model.previewPaneOutput(QStringLiteral("wrong-pane"),true).isEmpty());
    const auto draft = QStringLiteral("printf '%s' hello");
    QVERIFY(model.saveSnippet(QStringLiteral("Display text"), draft, QStringLiteral("Build"),
        {QStringLiteral("git"), QStringLiteral("release")}));
    QCOMPARE(model.snippets().size(), 1);
    auto savedSnippet = model.snippets().first().toMap();
    QCOMPARE(savedSnippet.value(QStringLiteral("value")).toString(), draft);
    QCOMPARE(savedSnippet.value(QStringLiteral("group")).toString(), QStringLiteral("Build"));
    QCOMPARE(savedSnippet.value(QStringLiteral("tags")).toStringList(), QStringList({QStringLiteral("git"), QStringLiteral("release")}));
    const auto team = model.teamDocument(QStringLiteral("snippet"), QStringLiteral("Display text"), false, false, false, false);
    QVERIFY(!team.isEmpty());
    auto review = model.teamReview(QStringLiteral("snippet"), QStringLiteral("Display text"), team);
    QVERIFY(review.value(QStringLiteral("valid")).toBool());
    QVERIFY(model.saveSnippet(QStringLiteral("Display text"), QStringLiteral("echo changed")));
    QVERIFY(!model.teamImport(QStringLiteral("snippet"), QStringLiteral("Display text"), team,
        review.value(QStringLiteral("revision")).toString(), true, false, false, false, false));
    review = model.teamReview(QStringLiteral("snippet"), QStringLiteral("Display text"), team);
    QVERIFY(review.value(QStringLiteral("conflict")).toBool());
    QVERIFY(!model.teamImport(QStringLiteral("snippet"), QStringLiteral("Display text"), team,
        review.value(QStringLiteral("revision")).toString(), false, false, false, false, false));
    QVERIFY(model.teamImport(QStringLiteral("snippet"), QStringLiteral("Display text"), team,
        review.value(QStringLiteral("revision")).toString(), true, false, false, false, false));
    savedSnippet = model.snippets().first().toMap();
    QCOMPARE(savedSnippet.value(QStringLiteral("value")).toString(), draft);
    QCOMPARE(savedSnippet.value(QStringLiteral("group")).toString(), QStringLiteral("Build"));
    QCOMPARE(savedSnippet.value(QStringLiteral("tags")).toStringList(), QStringList({QStringLiteral("git"), QStringLiteral("release")}));
    QVERIFY(!model.saveSnippet(QStringLiteral("Hidden"), QString(QChar(0x202e)) + draft));
    QVERIFY(!model.validDraft(QString(QChar(0x1b)) + draft));
    QVERIFY(model.validDraft(QStringLiteral("line one\nline two")));
    const auto templ = QStringLiteral("printf '%s' {{file}} {{count:int}} {{file:arg}}");
    const auto params = model.templateInfo(templ);
    QVERIFY(params.value(QStringLiteral("valid")).toBool());
    QCOMPARE(params.value(QStringLiteral("parameters")).toList().size(), 2);
    const auto result = model.expandTemplate(templ, {QStringLiteral("a'b;$(echo x)"), QStringLiteral("42")}, false);
    QVERIFY(result.value(QStringLiteral("valid")).toBool());
    QCOMPARE(result.value(QStringLiteral("text")).toString(), QStringLiteral("printf '%s' 'a'\\''b;$(echo x)' 42 'a'\\''b;$(echo x)'"));
    QVERIFY(!model.expandTemplate(templ, {QStringLiteral("x"), QStringLiteral("12;echo")}, false).value(QStringLiteral("valid")).toBool());
    QVERIFY(!model.templateInfo(QStringLiteral("{{file}} {{file:int}}")).value(QStringLiteral("valid")).toBool());
    QVERIFY(!model.expandTemplate(QStringLiteral("{{raw:raw}}"), {QStringLiteral("&& echo")}, false).value(QStringLiteral("valid")).toBool());
    QVERIFY(model.expandTemplate(QStringLiteral("{{raw:raw}}"), {QStringLiteral("&& echo")}, true).value(QStringLiteral("valid")).toBool());
    const auto connectionTemplate = QStringLiteral("ssh -p {{port:port}} {{host:host}} -- {{directory:path}}");
    const auto connectionInfo = model.templateInfo(connectionTemplate);
    QVERIFY(connectionInfo.value(QStringLiteral("valid")).toBool());
    QCOMPARE(connectionInfo.value(QStringLiteral("parameters")).toList().size(), 3);
    const auto connection = model.expandTemplate(connectionTemplate,
        {QStringLiteral("2222"), QStringLiteral("build.example.org"), QStringLiteral("/opt/build output")}, false);
    QVERIFY(connection.value(QStringLiteral("valid")).toBool());
    QCOMPARE(connection.value(QStringLiteral("text")).toString(),
        QStringLiteral("ssh -p 2222 'build.example.org' -- '/opt/build output'"));
    QVERIFY(!model.expandTemplate(connectionTemplate,
        {QStringLiteral("65536"), QStringLiteral("build.example.org"), QStringLiteral("/opt/build")}, false)
        .value(QStringLiteral("valid")).toBool());
    QVERIFY(!model.expandTemplate(connectionTemplate,
        {QStringLiteral("2222"), QStringLiteral("build.example.org; touch /tmp/x"), QStringLiteral("/opt/build")}, false)
        .value(QStringLiteral("valid")).toBool());
    QVERIFY(model.expandTemplate(QStringLiteral("ssh {{host:host}}"), {QStringLiteral("2001:db8::1")}, false)
        .value(QStringLiteral("valid")).toBool());
    QVERIFY(model.templateInfo(QStringLiteral("{{token:secret}}")).value(QStringLiteral("hasSecret")).toBool());
    QVERIFY(!model.expandTemplate(QStringLiteral("{{token:secret}}"), {QStringLiteral("a\nb")}, false).value(QStringLiteral("valid")).toBool());
    const auto powerShell = model.expandTemplate(QStringLiteral("Write-Output {{value:powershell}}"),
        {QStringLiteral("O'Hara; Write-Error injected")}, false);
    QVERIFY(powerShell.value(QStringLiteral("valid")).toBool());
    QCOMPARE(powerShell.value(QStringLiteral("text")).toString(),
        QStringLiteral("Write-Output 'O''Hara; Write-Error injected'"));
    QVERIFY(!model.templateInfo(QStringLiteral("{{value:powershell}} {{value:arg}}"))
        .value(QStringLiteral("valid")).toBool());

    const auto choiceTemplate = QStringLiteral("kubectl --context={{cluster:choice:dev|staging|production}} -n {{namespace}}");
    const auto choiceInfo = model.templateInfo(choiceTemplate);
    QVERIFY(choiceInfo.value(QStringLiteral("valid")).toBool());
    const auto choiceParameters = choiceInfo.value(QStringLiteral("parameters")).toList();
    QCOMPARE(choiceParameters.size(), 2);
    QCOMPARE(choiceParameters.first().toMap().value(QStringLiteral("choices")).toStringList(),
        QStringList({QStringLiteral("dev"), QStringLiteral("staging"), QStringLiteral("production")}));
    QCOMPARE(choiceParameters.first().toMap().value(QStringLiteral("default")).toString(), QStringLiteral("dev"));
    const auto selectedChoice = model.expandTemplate(choiceTemplate,
        {QStringLiteral("staging"), QStringLiteral("payments")}, false);
    QVERIFY(selectedChoice.value(QStringLiteral("valid")).toBool());
    QCOMPARE(selectedChoice.value(QStringLiteral("text")).toString(),
        QStringLiteral("kubectl --context='staging' -n 'payments'"));
    QVERIFY(!model.expandTemplate(choiceTemplate,
        {QStringLiteral("production; touch /tmp/x"), QStringLiteral("payments")}, false)
        .value(QStringLiteral("valid")).toBool());
    QVERIFY(!model.templateInfo(QStringLiteral("{{cluster:choice:dev|stage}} {{cluster:choice:dev|prod}}"))
        .value(QStringLiteral("valid")).toBool());
    QVERIFY(!model.templateInfo(QStringLiteral("{{cluster:choice:dev|DEV}}"))
        .value(QStringLiteral("valid")).toBool());

    QVERIFY(model.removeSnippet(QStringLiteral("Display text")));
    QVERIFY(model.snippets().isEmpty());
    QVERIFY(model.saveSshHost(QStringLiteral("Development"), QStringLiteral("alice@dev.example.org")));
    QCOMPARE(model.sshHosts().size(), 1);
    QVERIFY(!model.saveSshHost(QStringLiteral("Bad"), QStringLiteral("-oProxyCommand=example")));
    QVERIFY(!model.connectSsh(QStringLiteral("alice@host;echo")));
    QVERIFY(!model.connectSsh(QStringLiteral("-F")));
    QVERIFY(!model.connectSsh(QStringLiteral("user:password@host")));
    QTemporaryDir sshConfig;
    QVERIFY(sshConfig.isValid());
    QVERIFY(QDir(sshConfig.path()).mkpath(QStringLiteral("conf.d")));
    QFile rootConfig(sshConfig.filePath(QStringLiteral("config")));
    QVERIFY(rootConfig.open(QIODevice::WriteOnly));
    QVERIFY(rootConfig.write("Host primary wildcard* !excluded\nInclude conf.d/*.conf\nMatch exec \"false\"\n") > 0);
    rootConfig.close();
    QFile included(sshConfig.filePath(QStringLiteral("conf.d/01.conf")));
    QVERIFY(included.open(QIODevice::WriteOnly));
    QVERIFY(included.write("Host \"secondary\" # comment\nInclude config\nInclude conf.d/extra\n") > 0);
    included.close();
    QFile extra(sshConfig.filePath(QStringLiteral("conf.d/extra")));
    QVERIFY(extra.open(QIODevice::WriteOnly));
    QVERIFY(extra.write("Host nested\n") > 0);
    extra.close();
    QCOMPARE(WorkflowStore::sshAliasesFrom(rootConfig.fileName(), sshConfig.path()),
             (QStringList{QStringLiteral("nested"), QStringLiteral("primary"), QStringLiteral("secondary")}));
    const auto tunnel = WorkflowStore::remoteCommand(QStringLiteral("forward"), QStringLiteral("alice@dev.example.org"), 8080,
                                                     QStringLiteral("localhost"), 80);
    QVERIFY(tunnel.contains(QStringLiteral("127.0.0.1:8080:localhost:80")));
    QVERIFY(tunnel.contains(QStringLiteral("ExitOnForwardFailure=yes")));
    QVERIFY(WorkflowStore::remoteCommand(QStringLiteral("forward"), QStringLiteral("host"), 0, QStringLiteral("localhost"), 80).isEmpty());
    QVERIFY(WorkflowStore::remoteCommand(QStringLiteral("forward"), QStringLiteral("host"), 8080, QStringLiteral("user@host"), 80).isEmpty());
    QCOMPARE(WorkflowStore::remoteCommand(QStringLiteral("sftp"), QStringLiteral("user@2001:db8::1"), 0, {}, 0).last(),
             QStringLiteral("user@[2001:db8::1]"));
    QVERIFY(WorkflowStore::muxCommand(QStringLiteral("-bad"), false).isEmpty());
    QCOMPARE(WorkflowStore::muxCommand(QStringLiteral("work"), false).last(), QStringLiteral("=work"));
    QVERIFY(WorkflowStore::serialCommand(QStringLiteral("/dev/null"), 115200).isEmpty());
    QVERIFY(WorkflowStore::serialFramingValid(9600, 7, 2, QStringLiteral("e"), QStringLiteral("x")));
    QVERIFY(!WorkflowStore::serialFramingValid(9600, 9, 2, QStringLiteral("e"), QStringLiteral("x")));
    QVERIFY(!WorkflowStore::serialFramingValid(9600, 8, 1, QStringLiteral("n"), QStringLiteral("s")));
    const auto serialName=QStringLiteral("Lab console 7E2");
    const auto even=QStringLiteral("e");
    const auto software=QStringLiteral("x");
    QVERIFY(!model.saveSerialProfile(serialName, 9600, 9, 2, even, software, {}));
    QVERIFY(model.saveSerialProfile(serialName, 9600, 7, 2, even, software, {}));
    const auto framing=model.serialProfiles().first().toMap();
    QCOMPARE(framing.value(QStringLiteral("name")).toString(), serialName);
    QCOMPARE(framing.value(QStringLiteral("baud")).toInt(), 9600);
    QCOMPARE(framing.value(QStringLiteral("dataBits")).toInt(), 7);
    QCOMPARE(framing.value(QStringLiteral("stopBits")).toInt(), 2);
    QCOMPARE(framing.value(QStringLiteral("parity")).toString(), even);
    QCOMPARE(framing.value(QStringLiteral("flow")).toString(), software);
    QVERIFY(!framing.contains(QStringLiteral("device")));
    QVERIFY(!model.saveSerialProfile(serialName, 4800, 7, 2, even, software, {}));
    const auto firstRevision=framing.value(QStringLiteral("revision")).toString();
    QVERIFY(model.saveSerialProfile(serialName, 4800, 7, 2, even, software, firstRevision));
    QVERIFY(!model.removeSerialProfile(serialName, firstRevision));
    QVERIFY(!model.saveSerialProfile(serialName, 9600, 7, 2, even, software, firstRevision));
    const auto updated=model.serialProfiles().first().toMap();
    QCOMPARE(updated.value(QStringLiteral("baud")).toInt(),4800);
    QVERIFY(model.removeSerialProfile(serialName, updated.value(QStringLiteral("revision")).toString()));
    QVERIFY(model.serialProfiles().isEmpty());
    const auto storePath=QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)).filePath(QStringLiteral("serial-profiles-v1.json"));
    // A damaged store is never silently replaced.
    QFile damaged(storePath);
    QVERIFY(damaged.open(QIODevice::WriteOnly | QIODevice::Truncate));
    QCOMPARE(damaged.write("corrupt"),7);
    damaged.close();
    QVERIFY(!model.saveSerialProfile(serialName, 9600, 7, 2, even, software, {}));
    QVERIFY(damaged.open(QIODevice::ReadOnly));
    QCOMPARE(damaged.readAll(),QByteArray("corrupt"));
    damaged.close();
    QVERIFY(damaged.remove());
    QCOMPARE(WorkflowStore::telnetCommand(QStringLiteral("lab.example"), 2323, true),
             (QStringList{QStringLiteral("telnet"), QStringLiteral("lab.example"), QStringLiteral("2323")}));
    QVERIFY(WorkflowStore::telnetCommand(QStringLiteral("lab.example"), 23, false).isEmpty());
    QVERIFY(WorkflowStore::telnetCommand(QStringLiteral("-o"), 23, true).isEmpty());
    const auto muxSessions = WorkflowStore::parseMuxSessions("work\t2\t1\n-bad\t1\t0\nwork\t2\t1\n");
    QCOMPARE(muxSessions.size(), 1);
    QCOMPARE(muxSessions.first().toMap().value(QStringLiteral("name")).toString(), QStringLiteral("work"));
    QVERIFY(model.removeSshHost(QStringLiteral("Development")));
    QVERIFY(model.sshHosts().isEmpty());
    QVERIFY(model.launchTab({.directory = QDir::tempPath()}));
    QTRY_COMPARE(model.currentSession()->state(), Session::State::Running);
    const auto paneId = model.currentPaneId();
    QVERIFY(!model.pasteDraft(QStringLiteral("stale"), draft));
    QVERIFY(!model.pasteDraft(paneId, QString(QChar(0x1b))));
    model.currentSession()->setReadOnly(true);
    QVERIFY(!model.pasteDraft(paneId, draft));
    model.currentSession()->setReadOnly(false);
    QVERIFY(model.pasteDraft(paneId, draft));
    // The explicit paste must not append Enter and execute the command.
    QVERIFY(!model.currentSession()->historyText().contains(QStringLiteral("\nhello")));
}

void TabModelTest::sixelPreferenceAppliesToExistingSessions()
{
    TerminalSettings settings;
    TerminalPresets presets{&settings};
    TerminalSession session{&settings, &presets};
    session.resize(5, 8, {1, 1});
    settings.setSixelScrollsRight(true);

    const QByteArray image = "\x1b[2;4H\x1bP7;0;0q\"1;1;2;1#1;2;100;0;0@\x1b\\";
    session.feed(image);
    GhosttyQt::Frame frame;
    QVERIFY(session.snapshot(frame));
    QCOMPARE(frame.cursor, QPoint(0, 2));
}

void TabModelTest::credentialVaultPolicy()
{
    QVERIFY(CredentialVault::validLabel(QStringLiteral("Build server")));
    QVERIFY(!CredentialVault::validLabel(QStringLiteral("bad\nlabel")));
    QVERIFY(CredentialVault::validSecret(QStringLiteral("literal password & symbols")));
    QVERIFY(!CredentialVault::validSecret(QStringLiteral("password\nexecute")));
    CredentialVault vault;
    QVERIFY(!vault.store(QStringLiteral("not saved"), QStringLiteral("not sent"), false));
    QVERIFY(!vault.remove(QStringLiteral("not removed"), false));
    QVERIFY(!vault.paste(QStringLiteral("not read"), nullptr, QStringLiteral("id"), true));
    QVERIFY(!vault.loadForDraft(QStringLiteral("not read"), QStringLiteral("token"), nullptr, QStringLiteral("id"), true));
    QVERIFY(!vault.loadForDraft(QStringLiteral("not read"), QStringLiteral("bad-name"), nullptr, QStringLiteral("id"), true));
    QVERIFY(!vault.loadForDraft(QStringLiteral("not read"), QStringLiteral("token"), nullptr, QStringLiteral("id"), false));
    QVERIFY(!vault.busy());
#ifdef Q_OS_LINUX
    // Exercise Store/Read/DraftRead through a disposable secret-tool shim;
    // never touch the user's actual Secret Service during ordinary tests.
    QTemporaryDir provider;
    QVERIFY(provider.isValid());
    const auto database=provider.filePath(QStringLiteral("secret-store-fixture"));
    QFile tool(provider.filePath(QStringLiteral("secret-tool")));
    QVERIFY(tool.open(QIODevice::WriteOnly));
    const QByteArray script="#!/bin/sh\ncase \"$1\" in\nstore) cat > \"$KWI_TEST_SECRET_DB\" ;;\nlookup) cat \"$KWI_TEST_SECRET_DB\" ;;\nclear) : > \"$KWI_TEST_SECRET_DB\" ;;\n*) exit 2 ;;\nesac\n";
    QCOMPARE(tool.write(script),qint64(script.size()));
    tool.close();
    QVERIFY(tool.setPermissions(QFileDevice::ReadOwner|QFileDevice::WriteOwner|QFileDevice::ExeOwner));
    const auto oldPath=qgetenv("PATH");
    const bool oldDatabaseSet=qEnvironmentVariableIsSet("KWI_TEST_SECRET_DB");
    const auto oldDatabase=qgetenv("KWI_TEST_SECRET_DB");
    auto restore=qScopeGuard([&]{
        qputenv("PATH",oldPath);
        if(oldDatabaseSet)qputenv("KWI_TEST_SECRET_DB",oldDatabase);else qunsetenv("KWI_TEST_SECRET_DB");
    });
    const QByteArray fixturePath=QFile::encodeName(provider.path())+QByteArray(1,QDir::listSeparator().toLatin1())+oldPath;
    QVERIFY(qputenv("PATH",fixturePath));
    QVERIFY(qputenv("KWI_TEST_SECRET_DB",QFile::encodeName(database)));
    const QString label=QStringLiteral("Disposable template credential");
    using Mode=CredentialVault::Mode;
    auto cleanup=qScopeGuard([&]{CredentialVault::operate(Mode::Remove,label,{});});
    QVERIFY(vault.available());
    QVERIFY(CredentialVault::operate(Mode::Store,label,QByteArray("fixture-only-secret")).ok);
    const auto loaded=CredentialVault::operate(Mode::DraftRead,label,{});
    QVERIFY(loaded.ok);
    QCOMPARE(loaded.secret,QByteArray("fixture-only-secret"));
    QVERIFY(CredentialVault::operate(Mode::Remove,label,{}).ok);
#endif
}

void TabModelTest::credentialVaultProviderOutcomes()
{
    using Failure=CredentialVault::Failure;
    const QStringList messages{
        CredentialVault::failureMessage(Failure::Missing),
        CredentialVault::failureMessage(Failure::Denied),
        CredentialVault::failureMessage(Failure::Cancelled),
        CredentialVault::failureMessage(Failure::Locked),
        CredentialVault::failureMessage(Failure::Unavailable),
        CredentialVault::failureMessage(Failure::ProviderRejected),
        CredentialVault::failureMessage(Failure::Failed)
    };
    for(const auto &message:messages) QVERIFY(!message.isEmpty());
    for(qsizetype i=0;i<messages.size();++i)
        for(qsizetype j=i+1;j<messages.size();++j) QVERIFY(messages.at(i)!=messages.at(j));
    QVERIFY(messages.at(0).contains(QStringLiteral("not found")));
    QVERIFY(messages.at(1).contains(QStringLiteral("denied")));
    QVERIFY(messages.at(2).contains(QStringLiteral("cancelled")));
    QVERIFY(messages.at(3).contains(QStringLiteral("locked")));
    QVERIFY(messages.at(4).contains(QStringLiteral("unavailable")));
}

void TabModelTest::liveCredentialVault()
{
    if (!qEnvironmentVariableIsSet("KWI_QUALIFY_KEYCHAIN")) QSKIP("Requires an isolated system keychain");
    const auto label=QStringLiteral("Qualification ")+QUuid::createUuid().toString(QUuid::Id128);
    using Mode=CredentialVault::Mode;
    auto cleanup=qScopeGuard([&]{CredentialVault::operate(Mode::Remove,label,{});});
    QVERIFY(CredentialVault::operate(Mode::Store,label,QByteArray("qualification-only")).ok);
    const auto draftRead=CredentialVault::operate(Mode::DraftRead,label,{});
    QVERIFY(draftRead.ok);
    QCOMPARE(draftRead.secret,QByteArray("qualification-only"));
    auto read=CredentialVault::operate(Mode::Read,label,{});
    QVERIFY(read.ok);
    QCOMPARE(read.secret,QByteArray("qualification-only"));
    QVERIFY(CredentialVault::operate(Mode::Store,label,QByteArray("replacement-only")).ok);
    read=CredentialVault::operate(Mode::Read,label,{});
    QVERIFY(read.ok);
    QCOMPARE(read.secret,QByteArray("replacement-only"));
    QVERIFY(CredentialVault::operate(Mode::Remove,label,{}).ok);
    QVERIFY(!CredentialVault::operate(Mode::Read,label,{}).ok);
    const auto scope=QStringLiteral("io.github.snapetech_org.kwing.account-sync");
    auto clearScope=qScopeGuard([&]{CredentialVault::operateScoped(Mode::Remove,scope,label,{},2400);});
    const QByteArray synthetic(1800,'x');
    QVERIFY(CredentialVault::operateScoped(Mode::Store,scope,label,synthetic,2400).ok);
    QVERIFY(!CredentialVault::operate(Mode::Read,label,{}).ok); // cannot paste an account secret
    auto account=CredentialVault::operateScoped(Mode::Read,scope,label,{},2400);
    QVERIFY(account.ok);QCOMPARE(account.secret,synthetic);
    QVERIFY(CredentialVault::operateScoped(Mode::Remove,scope,label,{},2400).ok);
    QVERIFY(!CredentialVault::operateScoped(Mode::Read,scope,label,{},2400).ok);
}

void TabModelTest::sshAgentPolicy()
{
    const QByteArray list("256 SHA256:abcdEFGHIJKLMNOP1234 example identity (ED25519)\ninvalid line\n");
    const auto rows = SshAgent::parse(list);
    QCOMPARE(rows.size(), 1);
    QCOMPARE(rows.first().toMap().value(QStringLiteral("comment")).toString(), QStringLiteral("example identity"));
    QVERIFY(SshAgent::command(QStringLiteral("lock"), {}, 0, false, false).isEmpty());
    QCOMPARE(SshAgent::command(QStringLiteral("lock"), {}, 0, false, true),
        (QStringList{QStringLiteral("ssh-add"), QStringLiteral("-x")}));
    QTemporaryFile file;
    QVERIFY(file.open());
    const auto key = QUrl::fromLocalFile(file.fileName());
    QVERIFY(SshAgent::command(QStringLiteral("add"), key, -1, false, true).isEmpty());
    QVERIFY(SshAgent::command(QStringLiteral("add"), key, 3600, false, false).isEmpty());
    const auto command = SshAgent::command(QStringLiteral("add"), key, 3600, true, true);
    QCOMPARE(command.mid(0, 4), (QStringList{QStringLiteral("ssh-add"), QStringLiteral("-t"), QStringLiteral("3600"), QStringLiteral("-c")}));
    QCOMPARE(command.last(), QFileInfo(file.fileName()).canonicalFilePath());
}

void TabModelTest::liveSshAgentLifecycle()
{
#if defined(Q_OS_WIN)
    QSKIP("This fixture requires a private Unix-domain OpenSSH agent socket.");
#else
    const auto agentProgram = QStandardPaths::findExecutable(QStringLiteral("ssh-agent"));
    const auto addProgram = QStandardPaths::findExecutable(QStringLiteral("ssh-add"));
    const auto keygenProgram = QStandardPaths::findExecutable(QStringLiteral("ssh-keygen"));
    if (agentProgram.isEmpty() || addProgram.isEmpty() || keygenProgram.isEmpty()) {
        QSKIP("OpenSSH agent tools are unavailable.");
    }

    // Keep the socket path short enough for sockaddr_un on every supported Unix host.
    QTemporaryDir fixture{QStringLiteral("/tmp/kwi-agent-XXXXXX")};
    QVERIFY(fixture.isValid());
    const auto socketPath = fixture.filePath(QStringLiteral("agent.sock"));
    const auto keyPath = fixture.filePath(QStringLiteral("synthetic-ed25519"));
    const auto askpassPath = fixture.filePath(QStringLiteral("askpass"));
    const auto askpassLogPath = fixture.filePath(QStringLiteral("askpass.log"));

    QFile askpass{askpassPath};
    QVERIFY(askpass.open(QIODevice::WriteOnly | QIODevice::Truncate));
    const QByteArray askpassScript("#!/bin/sh\nprintf '%s:%s\\n' \"$SSH_ASKPASS_PROMPT\" \"$*\" >> \"$KWI_TEST_ASKPASS_LOG\"\nif [ \"$SSH_ASKPASS_PROMPT\" = confirm ]; then printf '%s\\n' yes; else printf '%s\\n' 'kwing-test-lock-secret'; fi\n");
    QCOMPARE(askpass.write(askpassScript), askpassScript.size());
    askpass.close();
    QVERIFY(QFile::setPermissions(askpassPath, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner));

    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    environment.insert(QStringLiteral("SSH_AUTH_SOCK"), socketPath);
    environment.insert(QStringLiteral("DISPLAY"), QStringLiteral(":kwing-agent-test"));
    environment.insert(QStringLiteral("SSH_ASKPASS"), askpassPath);
    environment.insert(QStringLiteral("SSH_ASKPASS_REQUIRE"), QStringLiteral("force"));
    environment.insert(QStringLiteral("KWI_TEST_ASKPASS_LOG"), askpassLogPath);

    const bool hadAgentSocket = qEnvironmentVariableIsSet("SSH_AUTH_SOCK");
    const auto previousAgentSocket = qgetenv("SSH_AUTH_SOCK");
    qputenv("SSH_AUTH_SOCK", socketPath.toLocal8Bit());
    const auto restoreAgentSocket = qScopeGuard([&] {
        if (hadAgentSocket) qputenv("SSH_AUTH_SOCK", previousAgentSocket);
        else qunsetenv("SSH_AUTH_SOCK");
    });

    QProcess privateAgent;
    privateAgent.setProcessEnvironment(environment);
    privateAgent.setStandardOutputFile(QProcess::nullDevice());
    privateAgent.setStandardErrorFile(QProcess::nullDevice());
    privateAgent.start(agentProgram, {QStringLiteral("-D"), QStringLiteral("-a"), socketPath});
    const auto stopPrivateAgent = qScopeGuard([&] {
        if (privateAgent.state() == QProcess::NotRunning) return;
        privateAgent.terminate();
        if (!privateAgent.waitForFinished(1500)) {
            privateAgent.kill();
            privateAgent.waitForFinished(1500);
        }
    });
    QVERIFY2(privateAgent.waitForStarted(3000), qPrintable(privateAgent.errorString()));
    QTRY_VERIFY_WITH_TIMEOUT(QFileInfo::exists(socketPath), 3000);

    const auto runSshAdd = [&](QStringList command) {
        struct Result {
            bool started{};
            bool finished{};
            int exitCode{-1};
            QByteArray output;
        } result;
        if (command.isEmpty() || command.takeFirst() != QLatin1String("ssh-add")) return result;
        QProcess process;
        process.setProcessEnvironment(environment);
        process.setProcessChannelMode(QProcess::MergedChannels);
        process.start(addProgram, command);
        result.started = process.waitForStarted(3000);
        if (!result.started) {
            result.output = process.errorString().toUtf8();
            return result;
        }
        result.finished = process.waitForFinished(5000);
        if (!result.finished) {
            process.kill();
            process.waitForFinished(1500);
        }
        result.exitCode = process.exitCode();
        result.output = process.readAll();
        return result;
    };
    const auto verifySuccess = [&](const QStringList &command) {
        const auto result = runSshAdd(command);
        return result.started && result.finished && result.exitCode == 0;
    };

    QProcess keygen;
    keygen.setProcessChannelMode(QProcess::MergedChannels);
    keygen.start(keygenProgram, {QStringLiteral("-q"), QStringLiteral("-t"), QStringLiteral("ed25519"),
        QStringLiteral("-N"), QString{}, QStringLiteral("-C"), QStringLiteral("kwing-agent-lifecycle-test"),
        QStringLiteral("-f"), keyPath});
    QVERIFY2(keygen.waitForStarted(3000), qPrintable(keygen.errorString()));
    QVERIFY2(keygen.waitForFinished(5000), "ssh-keygen did not finish");
    QCOMPARE(keygen.exitCode(), 0);
    QVERIFY(QFileInfo::exists(keyPath));

    const auto key = QUrl::fromLocalFile(keyPath);
    QVERIFY(verifySuccess(SshAgent::command(QStringLiteral("add"), key, 120, true, true)));
    SshAgent listing;
    listing.refresh();
    QTRY_VERIFY_WITH_TIMEOUT(!listing.busy(), 4000);
    QCOMPARE(listing.identities().size(), 1);
    QCOMPARE(listing.identities().first().toMap().value(QStringLiteral("comment")).toString(),
        QStringLiteral("kwing-agent-lifecycle-test"));

    const auto askpassCallsBeforeSigning = QFileInfo(askpassLogPath).size();
    const auto confirmation = runSshAdd({QStringLiteral("ssh-add"), QStringLiteral("-T"), keyPath + QStringLiteral(".pub")});
    QVERIFY2(confirmation.started, confirmation.output.constData());
    QVERIFY2(confirmation.finished, confirmation.output.constData());
    QVERIFY2(confirmation.exitCode == 0, confirmation.output.constData());
    QVERIFY(QFileInfo(askpassLogPath).size() > askpassCallsBeforeSigning);

    QVERIFY(verifySuccess(SshAgent::command(QStringLiteral("lock"), {}, 0, false, true)));
    listing.refresh();
    QTRY_VERIFY_WITH_TIMEOUT(!listing.busy(), 4000);
    QVERIFY(listing.identities().isEmpty());

    QVERIFY(verifySuccess(SshAgent::command(QStringLiteral("unlock"), {}, 0, false, true)));
    listing.refresh();
    QTRY_VERIFY_WITH_TIMEOUT(!listing.busy(), 4000);
    QCOMPARE(listing.identities().size(), 1);

    QVERIFY(verifySuccess(SshAgent::command(QStringLiteral("remove"), key, 0, false, true)));
    listing.refresh();
    QTRY_VERIFY_WITH_TIMEOUT(!listing.busy(), 4000);
    QVERIFY(listing.identities().isEmpty());

    QVERIFY(verifySuccess(SshAgent::command(QStringLiteral("add"), key, 1, false, true)));
    QTest::qWait(1400);
    listing.refresh();
    QTRY_VERIFY_WITH_TIMEOUT(!listing.busy(), 4000);
    QVERIFY(listing.identities().isEmpty());
#endif
}

void TabModelTest::liveRemoteWorkflows()
{
    const auto alias = qEnvironmentVariable("KWI_LIVE_ALIAS");
    if (alias.isEmpty()) QSKIP("Requires the isolated remote-workflows fixture.");
    const int sshPort = qEnvironmentVariableIntValue("KWI_LIVE_SSH_PORT");
    const int listenPort = qEnvironmentVariableIntValue("KWI_LIVE_FORWARD_PORT");
    const int reversePort = qEnvironmentVariableIntValue("KWI_LIVE_REVERSE_PORT");
    const int targetPort = qEnvironmentVariableIntValue("KWI_LIVE_SERVICE_PORT");
    const auto fetch = [](int port, bool socks = false, int target = 0) {
        QProcess process;
        QStringList args{QStringLiteral("--fail"), QStringLiteral("--silent"), QStringLiteral("--show-error"),
            QStringLiteral("--max-time"), QStringLiteral("5"), QStringLiteral("--noproxy"), QString{}};
        if (socks) args.append({QStringLiteral("--socks5-hostname"), QStringLiteral("127.0.0.1:%1").arg(port)});
        args.append(QStringLiteral("http://127.0.0.1:%1/").arg(socks ? target : port));
        process.start(QStringLiteral("curl"), args);
        if (!process.waitForFinished(6000)) return false;
        return process.exitCode() == 0 && process.readAllStandardOutput().contains("kwiNG forwarding fixture");
    };
    SshAgent agent;
    agent.refresh();
    QTRY_VERIFY_WITH_TIMEOUT(!agent.busy(), 5000);
    QVERIFY2(!agent.identities().isEmpty(), qPrintable(agent.message()));
    ManagedTunnels manager;
    QVERIFY(manager.start(QStringLiteral("local"), alias, listenPort, QStringLiteral("127.0.0.1"), targetPort, false));
    QTRY_VERIFY_WITH_TIMEOUT(manager.entries().first().toMap().value(QStringLiteral("established")).toBool(), 15000);
    QVERIFY(fetch(listenPort));
    QVERIFY(manager.stop(manager.entries().first().toMap().value(QStringLiteral("id")).toString()));
    QTRY_COMPARE_WITH_TIMEOUT(manager.activeCount(), 0, 5000);
    QVERIFY(manager.start(QStringLiteral("socks"), alias, listenPort, {}, 0, false));
    QTRY_VERIFY_WITH_TIMEOUT(manager.entries().first().toMap().value(QStringLiteral("established")).toBool(), 15000);
    QVERIFY(fetch(listenPort, true, targetPort));
    QVERIFY(manager.stop(manager.entries().first().toMap().value(QStringLiteral("id")).toString()));
    QTRY_COMPARE_WITH_TIMEOUT(manager.activeCount(), 0, 5000);
    QVERIFY(manager.start(QStringLiteral("reverse"), alias, reversePort, QStringLiteral("127.0.0.1"), targetPort, true));
    QTRY_VERIFY_WITH_TIMEOUT(manager.entries().first().toMap().value(QStringLiteral("established")).toBool(), 15000);
    QVERIFY(fetch(reversePort));
    QVERIFY(manager.stop(manager.entries().first().toMap().value(QStringLiteral("id")).toString()));
    QTRY_COMPARE_WITH_TIMEOUT(manager.activeCount(), 0, 5000);

    RemoteSystem system;
    QVERIFY(system.query(alias, true));
    QTRY_VERIFY_WITH_TIMEOUT(!system.busy(), 15000);
    QVERIFY2(system.snapshot().value(QStringLiteral("valid")).toBool(), qPrintable(system.message()));
    QVERIFY(system.snapshot().value(QStringLiteral("memoryTotal")).toULongLong() > 0);

    // An actual interactive SSH project selects the remote quoted directory
    // and exchanges a challenge through kwiNG's PTY, not a local path.
    {
        const auto directory=qEnvironmentVariable("KWI_LIVE_PROJECT");
        QVERIFY(!directory.isEmpty());
        TerminalSettings settings;settings.setDefaultPreset(m_shellPreset);
        TerminalPresets presets{&settings};TabModel model{&settings,&presets};
        QVERIFY(model.launchReviewedProvider(WorkflowStore::remoteProjectCommand(alias,directory),QStringLiteral("SSH project fixture")));
        QTRY_VERIFY_WITH_TIMEOUT(model.currentSession()&&model.currentSession()->state()==Session::State::Running,5000);
        QPointer<TerminalSession> session{model.currentSession()};
        const QString expected=QStringLiteral("KWI_PROJECT_")+directory.section(QLatin1Char('/'),-1);
        for(int attempt=0;attempt<12&&session&&!session->historyText().contains(expected);++attempt){
            QVERIFY(session->send(QByteArray("printf 'KWI_PROJECT_%s\\n' \"${PWD##*/}\"\n")));
            QTest::qWait(500);
        }
        QVERIFY(session);QVERIFY2(session->historyText().contains(expected),qPrintable(session->historyText().right(2000)));
        QVERIFY(session->send(QByteArray("exit\n")));
    }

    RemoteFiles files;
    QVERIFY2(files.available(), "The live fixture requires the KIO SFTP worker.");
    const auto remotePath = qEnvironmentVariable("KWI_LIVE_PATH");
    QVERIFY(files.connectDirectory(qEnvironmentVariable("KWI_LIVE_SFTP"), sshPort, remotePath));
    QTRY_VERIFY_WITH_TIMEOUT(!files.listing(), 15000);
    const auto has = [&](const QString &name) {
        const auto entries = files.entries();
        return std::ranges::any_of(entries, [&](const auto &entry) { return entry.toMap().value(QStringLiteral("name")).toString() == name; });
    };
    QVERIFY2(has(QStringLiteral("sample.txt")), qPrintable(files.message()));
    QVERIFY(files.preview(QStringLiteral("sample.txt")));
    QTRY_VERIFY_WITH_TIMEOUT(!files.previewing(), 15000);
    QVERIFY2(files.previewText().contains(QStringLiteral("kwiNG remote fixture")), qPrintable(files.message()));
    QTemporaryDir download;
    QVERIFY(download.isValid());
    const auto folder = QUrl::fromLocalFile(download.path());
    QVERIFY(files.queueDownload(QStringLiteral("sample.txt"), folder));
    QVERIFY(!QFileInfo::exists(download.filePath(QStringLiteral("sample.txt"))));
    QVERIFY(files.startQueue());
    QTRY_VERIFY_WITH_TIMEOUT(!files.transferring(), 15000);
    QCOMPARE(files.queue().first().toMap().value(QStringLiteral("state")).toString(), QStringLiteral("complete"));
    QFile received(download.filePath(QStringLiteral("sample.txt")));
    QVERIFY(received.open(QIODevice::ReadOnly));
    QCOMPARE(received.readAll(), QByteArray("kwiNG remote fixture\n"));
    QVERIFY(!files.queueDownload(QStringLiteral("sample.txt"), folder));
    QFile upload(download.filePath(QStringLiteral("upload.txt")));
    QVERIFY(upload.open(QIODevice::WriteOnly));
    QCOMPARE(upload.write("reviewed upload\n"), 16);
    upload.close();
    QVERIFY(files.queueUpload(QUrl::fromLocalFile(upload.fileName())));
    QVERIFY(files.startQueue());
    QTRY_VERIFY_WITH_TIMEOUT(!files.transferring(), 15000);
    QCOMPARE(files.queue().last().toMap().value(QStringLiteral("state")).toString(), QStringLiteral("complete"));
    QVERIFY(files.navigate(remotePath));
    QTRY_VERIFY_WITH_TIMEOUT(!files.listing(), 15000);
    QVERIFY2(has(QStringLiteral("upload.txt")), qPrintable(files.message()));
    QVERIFY(!files.queueUpload(QUrl::fromLocalFile(upload.fileName())));
    QVERIFY(files.preview(QStringLiteral("upload.txt")));
    QTRY_VERIFY_WITH_TIMEOUT(!files.previewing(), 15000);
    QCOMPARE(files.previewText(), QStringLiteral("reviewed upload\n"));
    QVERIFY(files.editable());
    QVERIFY(!files.saveText(QStringLiteral("edited.txt"), QStringLiteral("changed\n"), false, false));
    QVERIFY(files.saveText(QStringLiteral("edited.txt"), QStringLiteral("changed\n"), false, true));
    QTRY_VERIFY_WITH_TIMEOUT(!files.editing() && !files.listing(), 15000);
    QVERIFY2(has(QStringLiteral("edited.txt")), qPrintable(files.message()));
    QVERIFY(files.preview(QStringLiteral("edited.txt")));
    QTRY_VERIFY_WITH_TIMEOUT(!files.previewing(), 15000);
    QCOMPARE(files.previewText(), QStringLiteral("changed\n"));
    RemoteFiles stale;
    QVERIFY(stale.connectDirectory(qEnvironmentVariable("KWI_LIVE_SFTP"),sshPort,remotePath));
    QTRY_VERIFY_WITH_TIMEOUT(!stale.listing(),15000);
    QVERIFY(!stale.queueAvailable()); // Active first window owns the endpoint journal.
    QVERIFY(stale.preview(QStringLiteral("edited.txt")));
    QTRY_VERIFY_WITH_TIMEOUT(!stale.previewing(),15000);
    QVERIFY(files.saveText(QStringLiteral("edited.txt"),QStringLiteral("replacement\n"),true,true));
    QTRY_VERIFY_WITH_TIMEOUT(!files.editing()&&!files.listing(),15000);
    QVERIFY(files.preview(QStringLiteral("edited.txt")));
    QTRY_VERIFY_WITH_TIMEOUT(!files.previewing(),15000);
    QCOMPARE(files.previewText(),QStringLiteral("replacement\n"));
    QVERIFY(stale.saveText(QStringLiteral("edited.txt"),QStringLiteral("stale edit\n"),true,true));
    QTRY_VERIFY_WITH_TIMEOUT(!stale.editing(),15000);
    QVERIFY(files.preview(QStringLiteral("edited.txt")));
    QTRY_VERIFY_WITH_TIMEOUT(!files.previewing(),15000);
    QCOMPARE(files.previewText(),QStringLiteral("replacement\n"));
    stale.disconnectRemote();

    QVERIFY(QDir(download.path()).mkpath(QStringLiteral("tree/nested")));
    QFile nested(download.filePath(QStringLiteral("tree/nested/child.txt")));
    QVERIFY(nested.open(QIODevice::WriteOnly));
    QCOMPARE(nested.write("nested\n"), 7);
    nested.close();
    QVERIFY(files.queueUploadTree(QUrl::fromLocalFile(download.filePath(QStringLiteral("tree")))));
    QVERIFY(files.startQueue());
    QTRY_VERIFY_WITH_TIMEOUT(!files.transferring(), 20000);
    QCOMPARE(files.queue().last().toMap().value(QStringLiteral("state")).toString(), QStringLiteral("complete"));
    QVERIFY(files.navigate(remotePath));
    QTRY_VERIFY_WITH_TIMEOUT(!files.listing(), 15000);
    QTemporaryDir treeDownload;
    QVERIFY(treeDownload.isValid());
    QVERIFY(files.queueDownloadTree(QStringLiteral("tree"), QUrl::fromLocalFile(treeDownload.path())));
    QTRY_VERIFY_WITH_TIMEOUT(!files.planning(), 15000);
    QVERIFY2(files.startQueue(), qPrintable(files.message()));
    QTRY_VERIFY_WITH_TIMEOUT(!files.transferring(), 20000);
    QFile treeFile(treeDownload.filePath(QStringLiteral("tree/nested/child.txt")));
    QVERIFY2(treeFile.open(QIODevice::ReadOnly), qPrintable(files.message()));
    QCOMPARE(treeFile.readAll(), QByteArray("nested\n"));
    // Interrupt real streaming transfers after a block is acknowledged, then
    // verify that the resumed offset is nonzero and no final file was exposed.
    QByteArray large;
    for(int i=0;i<1024*1024;++i)large.append(char(i%251));
    QFile big(download.filePath(QStringLiteral("resume.bin")));
    QVERIFY(big.open(QIODevice::WriteOnly));QCOMPARE(big.write(large),large.size());big.close();
    QVERIFY(files.navigate(remotePath));QTRY_VERIFY_WITH_TIMEOUT(!files.listing(),15000);
    QVERIFY(files.queueUpload(QUrl::fromLocalFile(big.fileName())));
    const auto uploadId=files.queue().last().toMap().value(QStringLiteral("id")).toString();
    bool paused=false;
    auto pauseConnection=connect(&files,&RemoteFiles::changed,this,[&]{
        const auto row=files.queue().last().toMap();
        if(!paused&&files.transferring()&&row.value(QStringLiteral("progress")).toInt()>0&&row.value(QStringLiteral("progress")).toInt()<100){
            paused=true;files.cancelQueue();
        }
    });
    QVERIFY(files.startQueue());QTRY_VERIFY_WITH_TIMEOUT(paused&&!files.transferring(),20000);
    disconnect(pauseConnection);
    QCOMPARE(files.queue().last().toMap().value(QStringLiteral("state")).toString(),QStringLiteral("cancelled"));
    QVERIFY(files.navigate(remotePath));QTRY_VERIFY_WITH_TIMEOUT(!files.listing(),15000);QVERIFY(!has(QStringLiteral("resume.bin")));
    QVERIFY(files.retryTransfer(uploadId));QVERIFY(files.startQueue());
    QTRY_VERIFY_WITH_TIMEOUT(!files.transferring(),30000);
    QCOMPARE(files.queue().last().toMap().value(QStringLiteral("state")).toString(),QStringLiteral("complete"));
    QVERIFY(files.queue().last().toMap().value(QStringLiteral("resumed")).toLongLong()>0);
    QVERIFY(files.navigate(remotePath));QTRY_VERIFY_WITH_TIMEOUT(!files.listing(),15000);
    QTemporaryDir resumed;QVERIFY(resumed.isValid());
    QVERIFY(files.queueDownload(QStringLiteral("resume.bin"),QUrl::fromLocalFile(resumed.path())));
    const auto downloadId=files.queue().last().toMap().value(QStringLiteral("id")).toString();
    paused=false;
    pauseConnection=connect(&files,&RemoteFiles::changed,this,[&]{
        const auto row=files.queue().last().toMap();
        if(!paused&&files.transferring()&&row.value(QStringLiteral("progress")).toInt()>0&&row.value(QStringLiteral("progress")).toInt()<100){
            paused=true;files.cancelQueue();
        }
    });
    QVERIFY(files.startQueue());QTRY_VERIFY_WITH_TIMEOUT(paused&&!files.transferring(),20000);
    disconnect(pauseConnection);
    QVERIFY(!QFileInfo::exists(resumed.filePath(QStringLiteral("resume.bin"))));
    const auto checkpoint=QUrl::fromLocalFile(resumed.filePath(QStringLiteral("download.kwing-resume.json")));
    QVERIFY(files.saveResumeCheckpoint(downloadId,checkpoint));
    QVERIFY(!files.saveResumeCheckpoint(downloadId,checkpoint));
    files.disconnectRemote(); // Lose the original queue and connection, as on app restart.
    RemoteFiles restored;
    QVERIFY(!restored.restoreResumeCheckpoint(checkpoint));
    QVERIFY(restored.connectDirectory(qEnvironmentVariable("KWI_LIVE_SFTP"),sshPort,remotePath));
    QTRY_VERIFY_WITH_TIMEOUT(!restored.listing(),15000);
    QVERIFY(restored.queueAvailable());
    QCOMPARE(restored.queue().size(),1);
    QCOMPARE(restored.queue().first().toMap().value(QStringLiteral("id")).toString(),downloadId);
    QCOMPARE(restored.queue().first().toMap().value(QStringLiteral("state")).toString(),QStringLiteral("cancelled"));
    QVERIFY(!restored.transferring());
    QVERIFY(!restored.restoreResumeCheckpoint(checkpoint)); // Duplicate automatic recovery is refused.
    QVERIFY(restored.retryTransfer(downloadId));

    QVERIFY(restored.startQueue());
    QTRY_VERIFY_WITH_TIMEOUT(!restored.transferring(),30000);
    QCOMPARE(restored.queue().last().toMap().value(QStringLiteral("state")).toString(),QStringLiteral("complete"));
    QVERIFY(restored.queue().last().toMap().value(QStringLiteral("resumed")).toLongLong()>0);
    QFile roundtrip(resumed.filePath(QStringLiteral("resume.bin")));QVERIFY(roundtrip.open(QIODevice::ReadOnly));QCOMPARE(roundtrip.readAll(),large);
    QTemporaryDir staged;QVERIFY(staged.isValid());
    QVERIFY(restored.queueDownload(QStringLiteral("sample.txt"),QUrl::fromLocalFile(staged.path())));
    const auto queuedId=restored.queue().last().toMap().value(QStringLiteral("id")).toString();
    restored.disconnectRemote();
    RemoteFiles reopened;
    QVERIFY(reopened.connectDirectory(qEnvironmentVariable("KWI_LIVE_SFTP"),sshPort,remotePath));
    QTRY_VERIFY_WITH_TIMEOUT(!reopened.listing(),15000);
    QCOMPARE(reopened.queue().size(),1);
    QCOMPARE(reopened.queue().first().toMap().value(QStringLiteral("id")).toString(),queuedId);
    QVERIFY(!reopened.transferring());
    QVERIFY(!QFileInfo::exists(staged.filePath(QStringLiteral("sample.txt"))));
    QVERIFY(reopened.startQueue());
    QTRY_VERIFY_WITH_TIMEOUT(!reopened.transferring(),15000);
    QCOMPARE(reopened.queue().first().toMap().value(QStringLiteral("state")).toString(),QStringLiteral("complete"));
    reopened.disconnectRemote();
}

void TabModelTest::remoteSystemSnapshotPolicy()
{
    const QByteArray base("KWI-REMOTE/1\narch\tx86_64\nkernel\t6.11\nmemory\t1024\t512\nload\t0.25\t1.50\t0.10\nuptime\t3600.5\ndisk\t10240\t2048\t8192\n");
    const QByteArray withoutProcesses = base + "END\n";
    const auto snapshot = RemoteSystem::parse(withoutProcesses, false);
    QVERIFY(snapshot.value(QStringLiteral("valid")).toBool());
    QCOMPARE(snapshot.value(QStringLiteral("memoryTotal")).toULongLong(), 1024ULL);
    QCOMPARE(snapshot.value(QStringLiteral("diskAvailable")).toULongLong(), 8192ULL);
    QVERIFY(snapshot.value(QStringLiteral("processes")).toList().isEmpty());
    const QByteArray withProcesses = base + "proc\t123\t1\t400\tworker\nEND\n";
    QVERIFY(!RemoteSystem::parse(withProcesses, false).value(QStringLiteral("valid")).toBool());
    const auto rows = RemoteSystem::parse(withProcesses, true).value(QStringLiteral("processes")).toList();
    QCOMPARE(rows.size(), 1);
    QCOMPARE(rows.first().toMap().value(QStringLiteral("name")).toString(), QStringLiteral("worker"));
    QVERIFY(!RemoteSystem::parse(base, false).value(QStringLiteral("valid")).toBool());
    const QByteArray duplicate = base + "load\t1\t2\t3\nEND\n";
    QVERIFY(!RemoteSystem::parse(duplicate, false).value(QStringLiteral("valid")).toBool());
    RemoteSystem probe;
    QVERIFY(!probe.query(QStringLiteral("-bad"), true));
    QVERIFY(!probe.busy());
}

void TabModelTest::commandTimelineSemantics()
{
    QVERIFY(CommandTimeline::setupHook(QStringLiteral("unknown")).isEmpty());
    const QList<QPair<QString, QString>> hooks{{QStringLiteral("bash"), QStringLiteral("bash.sh")},
        {QStringLiteral("zsh"), QStringLiteral("zsh.zsh")}, {QStringLiteral("fish"), QStringLiteral("fish.fish")},
        {QStringLiteral("powershell"), QStringLiteral("powershell.ps1")}, {QStringLiteral("nushell"), QStringLiteral("nushell.nu")},
        {QStringLiteral("elvish"), QStringLiteral("elvish.elv")}};
    for (const auto &[shell, filename] : hooks) {
        const auto root=QFINDTESTDATA("../integrations/shell/bash.sh");
        QVERIFY(!root.isEmpty());QFile source(QFileInfo(root).dir().filePath(filename));
        QVERIFY2(source.open(QIODevice::ReadOnly),qPrintable(source.fileName()));
        const QString script=QString::fromUtf8(source.readAll());
        QCOMPARE(CommandTimeline::setupHook(shell),script);
        QVERIFY(WorkflowStore::validText(script));
    }
    CommandTimeline timeline;
    bool failed = false;
    QVERIFY(!timeline.feed(QByteArray("\x1b]133;A\a\x1b]133;C\a"), QSize(80, 24), failed));
    timeline.start(true, false);
    QVERIFY(!timeline.feed(QByteArray("\x1b]133;C\a"), QSize(80, 24), failed)); // Require a prompt.
    QVERIFY(!timeline.feed(QByteArray("\x1bPignored\x1b]133;A\a\x1b\\") , QSize(80, 24), failed));
    QVERIFY(!timeline.feed(QByteArray("\x1b]133;A\x1b"), QSize(80, 24), failed));
    QVERIFY(timeline.feed(QByteArray("\\\x1b]133;B\a typed secret\r\n\x1b]133;C\aresult\r\n\x1b]133;D;7"), QSize(80, 24), failed));
    QVERIFY(!failed);
    QVERIFY(timeline.entries().first().toMap().value(QStringLiteral("running")).toBool());
    QVERIFY(timeline.feed(QByteArray("\x1b\\") , QSize(80, 24), failed));
    QVERIFY(failed);
    QCOMPARE(timeline.entries().size(), 1);
    auto result = timeline.entries().first().toMap();
    QCOMPARE(result.value(QStringLiteral("status")).toInt(), 7);
    QVERIFY(!result.value(QStringLiteral("running")).toBool());
    const auto id = result.value(QStringLiteral("id")).toString();
    auto preview = timeline.preview(id);
    QVERIFY(preview.value(QStringLiteral("ok")).toBool());
    const auto output = preview.value(QStringLiteral("text")).toString();
    QVERIFY(output.contains(QStringLiteral("result")));
    QVERIFY(!output.contains(QStringLiteral("typed secret")));
    QVERIFY(timeline.rename(id, QStringLiteral("Build failed")));
    QVERIFY(timeline.remove(id));
    QVERIFY(timeline.entries().isEmpty());
    const QByteArray bulk = QByteArray("\x1b]133;A\a\x1b]133;C\a") + QByteArray(CommandTimeline::MaxOutputBytes + 1024, 'x') + QByteArray("\x1b]133;D;0\a");
    QVERIFY(timeline.feed(bulk, QSize(80, 24), failed));
    result = timeline.entries().first().toMap();
    QVERIFY(result.value(QStringLiteral("truncated")).toBool());
    QCOMPARE(result.value(QStringLiteral("bytes")).toLongLong(), CommandTimeline::MaxOutputBytes);
    timeline.stop();
    timeline.start(false, false);
    QVERIFY(timeline.feed(QByteArray("\x1b]133;A\a\x1b]133;C\aabc\x1b]133;D;0\a"), QSize(80, 24), failed));
    result = timeline.entries().first().toMap();
    QVERIFY(!result.value(QStringLiteral("captured")).toBool());
    QCOMPARE(result.value(QStringLiteral("bytes")).toInt(), 0);
    QVERIFY(!timeline.preview(result.value(QStringLiteral("id")).toString()).value(QStringLiteral("ok")).toBool());

    timeline.stop();
    timeline.start(false, true);
    QVERIFY(timeline.feed(QByteArray("\x1b]633;A\a\x1b]633;E;echo\\x20a\\x3bb\\x0a\a\x1b]633;C\a\x1b]633;D;0\a"), QSize(80, 24), failed));
    result = timeline.entries().first().toMap();
    QVERIFY(result.value(QStringLiteral("commandCaptured")).toBool());
    QCOMPARE(result.value(QStringLiteral("command")).toString(), QStringLiteral("echo a;b\n"));
    QVERIFY(!result.value(QStringLiteral("captured")).toBool());
    QCOMPARE(result.value(QStringLiteral("bytes")).toInt(), 0);

    timeline.stop();
    timeline.start(false, true);
    QVERIFY(timeline.feed(QByteArray("\x1b]133;A\a\x1b]633;E;bad\\qescape\a\x1b]133;C\a\x1b]133;D;0\a"), QSize(80, 24), failed));
    result = timeline.entries().first().toMap();
    QVERIFY(!result.value(QStringLiteral("commandCaptured")).toBool());

    TerminalSettings settings;
    settings.setDefaultPreset(m_shellPreset);
    TerminalPresets presets{&settings};
    TabModel model{&settings, &presets};
    QVERIFY(model.launchTab({.directory = QDir::tempPath()}));
    auto *session = model.currentSession();
    QTRY_COMPARE(session->state(), Session::State::Running);
    QVERIFY(session->startCommandTracking(true, false));
    session->setCommandFailureWatch(true);
    session->feed(QByteArray("\x1b]133;A\a\x1b]133;C\a\x1b]133;D;3\a"));
    QCOMPARE(session->commandResults().size(), 1);
    QVERIFY(!session->commandFailureWatch());
    QVERIFY(session->attention());
    session->clearScrollback();
    QVERIFY(session->commandResults().isEmpty());
    session->feed(QByteArray("\x1b]133;A\a\x1b]133;C\atest\x1b]133;D;0\a"));
    QCOMPARE(session->commandResults().size(), 1);
    session->setPrivatePane(true);
    QVERIFY(!session->commandTracking());
    QVERIFY(session->commandResults().isEmpty());
    QVERIFY(!session->startCommandTracking(true, false));
    model.closeAll(true);
}

void TabModelTest::commandCompletionAttention()
{
    TerminalSettings settings;
    settings.setDefaultPreset(m_shellPreset);
    TerminalPresets presets{&settings};
    TabModel model{&settings, &presets};
    QVERIFY(model.launchTab({.directory = QDir::tempPath()}));
    auto *session = model.currentSession();
    QTRY_COMPARE(session->state(), Session::State::Running);
    QVERIFY(session->startCommandTracking(false, false));
    QSignalSpy alerts{session, &TerminalSession::attentionNotificationRequested};

    // The start and completion markers may arrive in one PTY read. The watch
    // still catches that short command rather than losing its new result ID.
    session->setCommandCompletionWatch(true);
    QVERIFY(session->commandCompletionWatch());
    session->feed(QByteArray("\x1b]133;A\a\x1b]133;C\a\x1b]133;D;0\a"));
    QCOMPARE(alerts.count(), 1);
    QCOMPARE(alerts.first().at(0).toString(), QStringLiteral("command-complete"));
    QVERIFY(alerts.first().at(2).toString().contains(QStringLiteral("exit status 0")));
    QVERIFY(!session->commandCompletionWatch());

    session->feed(QByteArray("\x1b]133;A\a\x1b]133;C\a\x1b]133;D;2\a"));
    QCOMPARE(alerts.count(), 1); // one-shot watch disarmed
    session->setCommandCompletionWatch(true);
    QVERIFY(session->commandCompletionWatch());
    session->setPrivatePane(true);
    QVERIFY(!session->commandCompletionWatch());
    QVERIFY(!session->commandTracking());
    model.closeAll(true);
}

void TabModelTest::eventOutputWatches()
{
    TerminalSettings settings;
    settings.setDefaultPreset(m_shellPreset);
    TerminalPresets presets{&settings};
    TabModel model{&settings,&presets};
    QVERIFY(model.launchTab({.directory=QDir::tempPath()}));
    auto *session=model.currentSession();
    QTRY_COMPARE(session->state(),Session::State::Running);
    QVERIFY(session->startCommandTracking(false,false));
    QVERIFY(!session->validEventOutputFilter(QStringLiteral("command-finished"),QStringLiteral("256")));
    QVERIFY(!session->validEventOutputFilter(QStringLiteral("directory-changed"),QStringLiteral("(")));
    QVERIFY(session->validEventOutputFilter(QStringLiteral("prompt-detected"),QString{}));
    QVERIFY(!session->validEventOutputFilter(QStringLiteral("prompt-detected"),QStringLiteral("unexpected")));
    QVERIFY(session->validEventOutputFilter(QStringLiteral("long-running-command"),QStringLiteral("1")));
    QVERIFY(!session->validEventOutputFilter(QStringLiteral("long-running-command"),QStringLiteral("0")));
    QVERIFY(!session->validEventOutputFilter(QStringLiteral("long-running-command"),QStringLiteral("01")));
    QVERIFY(session->validEventOutputFilter(QStringLiteral("idle"),QStringLiteral("2")));
    QVERIFY(session->validEventOutputFilter(QStringLiteral("activity-after-idle"),QStringLiteral("2")));
    QVERIFY(!session->validEventOutputFilter(QStringLiteral("idle"),QStringLiteral("86401")));
    QVERIFY(session->validEventOutputFilter(QStringLiteral("progress-changed"),QStringLiteral("either")));
    QVERIFY(!session->validEventOutputFilter(QStringLiteral("progress-changed"),QStringLiteral("started")));
    QVERIFY(session->validEventOutputFilter(QStringLiteral("notification-posted"),QStringLiteral("Build.*ready")));
    QVERIFY(!session->validEventOutputFilter(QStringLiteral("notification-posted"),QStringLiteral("(")));
    QVERIFY(session->validEventOutputFilter(QStringLiteral("custom-osc-sequence"),QStringLiteral("^1337$")));
    QVERIFY(!session->validEventOutputFilter(QStringLiteral("custom-osc-sequence"),QStringLiteral("(")));
    QVERIFY(session->validEventOutputFilter(QStringLiteral("custom-escape-sequence"),QStringLiteral("^watch-secret$")));
    QVERIFY(!session->validEventOutputFilter(QStringLiteral("custom-escape-sequence"),QStringLiteral("(")));
    QVERIFY(session->validOutputWatchNotificationTemplate(QStringLiteral("Done: {1} · details: {2}")));
    QVERIFY(!session->validOutputWatchNotificationTemplate(QString(257,QLatin1Char('x'))));
    QVERIFY(!session->validOutputWatchNotificationTemplate(QStringLiteral("bad\x01template")));
    QVERIFY(session->validOutputWatchSendTextTemplate(QStringLiteral("inspect {1}: {0}")));
    QVERIFY(!session->validOutputWatchSendTextTemplate(QString(257,QLatin1Char('x'))));
    QVERIFY(!session->validOutputWatchSendTextTemplate(QStringLiteral("submit\nnow")));
    QVERIFY(session->validOutputWatchHighlightMode(QStringLiteral("text")));
    QVERIFY(session->validOutputWatchHighlightMode(QStringLiteral("line")));
    QVERIFY(!session->validOutputWatchHighlightMode(QStringLiteral("screen")));
    QVERIFY(session->validOutputWatchHighlightColor(QStringLiteral("#3a91e8")));
    QVERIFY(!session->validOutputWatchHighlightColor(QStringLiteral("red")));
    QVERIFY(!session->validOutputWatchHighlightColor(QStringLiteral("#3a91e8ff")));
    QVERIFY(session->validEventOutputFilter(QStringLiteral("job-started"),QStringLiteral("sleep")));
    QVERIFY(!session->validEventOutputFilter(QStringLiteral("job-ended"),QString{}));
    QVERIFY(session->validEventOutputFilter(QStringLiteral("variable-changed"),QStringLiteral("user.branch")));
    QVERIFY(!session->validEventOutputFilter(QStringLiteral("variable-changed"),QStringLiteral("user.branch=value")));
    QVERIFY(session->validEventOutputFilter(QStringLiteral("host-changed"),QStringLiteral("^build-.*$")));
    QVERIFY(!session->validEventOutputFilter(QStringLiteral("user-changed"),QStringLiteral("(")));
    QVERIFY(session->testEventOutputRule(QStringLiteral("prompt-detected"),QString{},QString{}));
    QVERIFY(session->testEventOutputRule(QStringLiteral("command-started"),QString{},QString{}));
    QVERIFY(session->testEventOutputRule(QStringLiteral("long-running-command"),QStringLiteral("3"),QStringLiteral("4")));
    QVERIFY(!session->testEventOutputRule(QStringLiteral("long-running-command"),QStringLiteral("3"),QStringLiteral("2")));
    QVERIFY(session->testEventOutputRule(QStringLiteral("idle"),QStringLiteral("2"),QStringLiteral("2")));
    QVERIFY(!session->testEventOutputRule(QStringLiteral("activity-after-idle"),QStringLiteral("2"),QStringLiteral("1")));
    QVERIFY(session->testEventOutputRule(QStringLiteral("progress-changed"),QStringLiteral("appeared"),QStringLiteral("appeared")));
    QVERIFY(!session->testEventOutputRule(QStringLiteral("progress-changed"),QStringLiteral("disappeared"),QStringLiteral("appeared")));
    QVERIFY(session->testEventOutputRule(QStringLiteral("notification-posted"),QStringLiteral("ready"),QStringLiteral("Build ready")));
    QVERIFY(session->testEventOutputRule(QStringLiteral("custom-osc-sequence"),QStringLiteral("^1337$"),QStringLiteral("1337")));
    QVERIFY(session->testEventOutputRule(QStringLiteral("custom-escape-sequence"),QStringLiteral("^watch-secret$"),QStringLiteral("watch-secret:split:payload")));
    QVERIFY(!session->testEventOutputRule(QStringLiteral("custom-escape-sequence"),QStringLiteral("^other-secret$"),QStringLiteral("watch-secret:payload")));
    QVERIFY(!session->testEventOutputRule(QStringLiteral("custom-escape-sequence"),QStringLiteral("^watch-secret$"),QStringLiteral("watch-secret")));
    QVERIFY(session->testEventOutputRule(QStringLiteral("job-started"),QStringLiteral("sleep"),QStringLiteral("SLEEP")));
    QVERIFY(!session->testEventOutputRule(QStringLiteral("job-ended"),QStringLiteral("sleep"),QStringLiteral("ssh")));
    QVERIFY(session->testEventOutputRule(QStringLiteral("variable-changed"),QStringLiteral("user.branch"),QStringLiteral("user.branch")));
    QVERIFY(!session->testEventOutputRule(QStringLiteral("variable-changed"),QStringLiteral("user.branch"),QStringLiteral("user.commit")));
    QVERIFY(session->testEventOutputRule(QStringLiteral("host-changed"),QStringLiteral("^build-.*$"),QStringLiteral("build-2.example")));
    QVERIFY(!session->testEventOutputRule(QStringLiteral("user-changed"),QStringLiteral("^root$"),QStringLiteral("builder")));
    QVERIFY(session->testEventOutputRule(QStringLiteral("command-finished"),QStringLiteral("failure"),QStringLiteral("3")));
    QVERIFY(!session->testEventOutputRule(QStringLiteral("command-finished"),QStringLiteral("failure"),QStringLiteral("0")));
    QVERIFY(session->testEventOutputRule(QStringLiteral("command-finished"),QStringLiteral("3"),QStringLiteral("3")));
    QVERIFY(session->testEventOutputRule(QStringLiteral("bell"),QString{},QString{}));

    const auto bellRecipeName=QStringLiteral("Bell event recipe");
    QVERIFY(session->saveEventWatchRecipe(bellRecipeName,QStringLiteral("bell"),QString{},false,{}));
    const auto savedRecipes=session->outputWatchRecipes();
    const auto savedBell=std::find_if(savedRecipes.cbegin(),savedRecipes.cend(),[&](const QVariant &entry){
        return entry.toMap().value(QStringLiteral("name")).toString()==bellRecipeName;
    });
    QVERIFY(savedBell!=savedRecipes.cend());
    QCOMPARE(savedBell->toMap().value(QStringLiteral("matchType")).toString(),QStringLiteral("event"));
    QCOMPARE(savedBell->toMap().value(QStringLiteral("eventType")).toString(),QStringLiteral("bell"));
    const auto bellRevision=savedBell->toMap().value(QStringLiteral("revision")).toString();

    QVERIFY(session->addEventOutputRule(QStringLiteral("Bell event"),QStringLiteral("bell"),QString{},false));
    QVERIFY(session->addEventOutputRule(QStringLiteral("Failed command"),QStringLiteral("command-finished"),QStringLiteral("failure"),false));
    QVERIFY(session->addEventOutputRule(QStringLiteral("Prompt event"),QStringLiteral("prompt-detected"),QString{},false));
    QVERIFY(session->addEventOutputRule(QStringLiteral("Started command"),QStringLiteral("command-started"),QString{},false));
    QVERIFY(session->addEventOutputRule(QStringLiteral("Long command"),QStringLiteral("long-running-command"),QStringLiteral("1"),false));
    QSignalSpy eventAlerts(session,&TerminalSession::attentionNotificationRequested);
    const auto findRule=[&](const QString &name){
        const auto rules=session->outputRules();
        const auto found=std::find_if(rules.cbegin(),rules.cend(),[&](const QVariant &entry){return entry.toMap().value(QStringLiteral("name")).toString()==name;});
        return found==rules.cend()?QVariantMap{}:found->toMap();
    };
    session->feed(QByteArray("\x1b]133;A\a"));
    QCOMPARE(findRule(QStringLiteral("Prompt event")).value(QStringLiteral("alerts")).toInt(),1);
    QVERIFY(!findRule(QStringLiteral("Prompt event")).value(QStringLiteral("armed")).toBool());
    QCOMPARE(eventAlerts.size(),1);
    session->feed(QByteArray("\a"));
    QCOMPARE(findRule(QStringLiteral("Bell event")).value(QStringLiteral("alerts")).toInt(),1);
    QVERIFY(!findRule(QStringLiteral("Bell event")).value(QStringLiteral("armed")).toBool());
    QCOMPARE(eventAlerts.size(),1); // Shared notification cooldown coalesces nearby event matches.

    QVERIFY(session->addEventOutputRule(QStringLiteral("Idle event"),QStringLiteral("idle"),QStringLiteral("1"),false));
    QVERIFY(session->addEventOutputRule(QStringLiteral("Activity after idle"),QStringLiteral("activity-after-idle"),QStringLiteral("1"),false));
    QTRY_COMPARE_WITH_TIMEOUT(findRule(QStringLiteral("Idle event")).value(QStringLiteral("alerts")).toInt(),1,2500);
    session->feed(QByteArray("\x1b]133;A\a\x1b]133;C\a"));
    QCOMPARE(findRule(QStringLiteral("Activity after idle")).value(QStringLiteral("alerts")).toInt(),1);
    QVERIFY(!findRule(QStringLiteral("Activity after idle")).value(QStringLiteral("armed")).toBool());
    QTRY_COMPARE_WITH_TIMEOUT(findRule(QStringLiteral("Long command")).value(QStringLiteral("alerts")).toInt(),1,2500);
    QCOMPARE(findRule(QStringLiteral("Started command")).value(QStringLiteral("alerts")).toInt(),1);
    session->feed(QByteArray("\x1b]133;D;0\a"));

    session->feed(QByteArray("\x1b]133;A\a\x1b]133;C\a\x1b]133;D;0\a"));
    QCOMPARE(findRule(QStringLiteral("Failed command")).value(QStringLiteral("alerts")).toInt(),0);
    QVERIFY(findRule(QStringLiteral("Failed command")).value(QStringLiteral("armed")).toBool());
    session->feed(QByteArray("\x1b]133;A\a\x1b]133;C\a\x1b]133;D;3\a"));
    QCOMPARE(findRule(QStringLiteral("Failed command")).value(QStringLiteral("alerts")).toInt(),1);
    QVERIFY(!findRule(QStringLiteral("Failed command")).value(QStringLiteral("armed")).toBool());

    QCOMPARE(findRule(QStringLiteral("Started command")).value(QStringLiteral("alerts")).toInt(),1);
    QVERIFY(!findRule(QStringLiteral("Started command")).value(QStringLiteral("armed")).toBool());

    for(const auto &name:QStringList{QStringLiteral("Bell event"),QStringLiteral("Prompt event"),
                                     QStringLiteral("Activity after idle"),QStringLiteral("Failed command"),
                                     QStringLiteral("Started command"),QStringLiteral("Idle event")}){
        const auto id=findRule(name).value(QStringLiteral("id")).toString();
        QVERIFY(!id.isEmpty());
        QVERIFY(session->removeOutputRule(id));
    }

    QVERIFY(session->addEventOutputRule(QStringLiteral("Stopped long command"),QStringLiteral("long-running-command"),QStringLiteral("5"),false));
    session->feed(QByteArray("\x1b]133;A\a\x1b]133;C\a"));
    QVERIFY(findRule(QStringLiteral("Stopped long command")).value(QStringLiteral("armed")).toBool());
    session->stopCommandTracking();
    QVERIFY(!findRule(QStringLiteral("Stopped long command")).value(QStringLiteral("armed")).toBool());
    QCOMPARE(findRule(QStringLiteral("Stopped long command")).value(QStringLiteral("alerts")).toInt(),0);

    QTemporaryDir changedDirectory;
    QVERIFY(changedDirectory.isValid());
    const auto pathFilter=QRegularExpression::escape(changedDirectory.path());
    QVERIFY(session->saveEventWatchRecipe(QStringLiteral("Directory event recipe"),QStringLiteral("directory-changed"),pathFilter,false,{}));
    QVERIFY(session->addEventOutputRule(QStringLiteral("Directory event"),QStringLiteral("directory-changed"),pathFilter,false));
    const auto directoryUrl=QUrl::fromLocalFile(changedDirectory.path()).toString(QUrl::FullyEncoded).toUtf8();
    session->feed(QByteArray("\x1b]7;")+directoryUrl+QByteArray("\a"));
    QCOMPARE(session->workingDirectory(),changedDirectory.path());
    QCOMPARE(findRule(QStringLiteral("Directory event")).value(QStringLiteral("alerts")).toInt(),1);
    QVERIFY(!findRule(QStringLiteral("Directory event")).value(QStringLiteral("armed")).toBool());

    for(const auto &name:QStringList{QStringLiteral("Long command"),QStringLiteral("Stopped long command"),QStringLiteral("Directory event")}){
        const auto id=findRule(name).value(QStringLiteral("id")).toString();
        QVERIFY(!id.isEmpty());
        QVERIFY(session->removeOutputRule(id));
    }
    QVERIFY(session->saveEventWatchRecipe(QStringLiteral("Notification event recipe"),QStringLiteral("notification-posted"),QStringLiteral("Build.*ready"),false,{}));
    QVERIFY(session->addEventOutputRule(QStringLiteral("Notification event"),QStringLiteral("notification-posted"),QStringLiteral("Build.*ready"),false));
    QSignalSpy parsedNotifications(session,&Session::terminalNotificationReceived);
    session->feed(QByteArray("\x1b]777;notify;Build ready;All checks passed\x07"));
    QCOMPARE(parsedNotifications.size(),1);
    QCOMPARE(findRule(QStringLiteral("Notification event")).value(QStringLiteral("alerts")).toInt(),1);
    QVERIFY(!findRule(QStringLiteral("Notification event")).value(QStringLiteral("armed")).toBool());

    QVERIFY(session->addEventOutputRule(QStringLiteral("Progress appeared"),QStringLiteral("progress-changed"),QStringLiteral("appeared"),false));
    session->feed(QByteArray("\x1b]9;4;1;35\x07"));
    QCOMPARE(session->progressState(),Session::ProgressState::Normal);
    QCOMPARE(findRule(QStringLiteral("Progress appeared")).value(QStringLiteral("alerts")).toInt(),1);
    QVERIFY(!findRule(QStringLiteral("Progress appeared")).value(QStringLiteral("armed")).toBool());
    QVERIFY(session->addEventOutputRule(QStringLiteral("Progress disappeared"),QStringLiteral("progress-changed"),QStringLiteral("disappeared"),false));
    session->feed(QByteArray("\x1b]9;4;0;0\x07"));
    QCOMPARE(session->progressState(),Session::ProgressState::None);
    QCOMPARE(findRule(QStringLiteral("Progress disappeared")).value(QStringLiteral("alerts")).toInt(),1);
    QVERIFY(!findRule(QStringLiteral("Progress disappeared")).value(QStringLiteral("armed")).toBool());
    QVERIFY(session->saveEventWatchRecipe(QStringLiteral("Progress event recipe"),QStringLiteral("progress-changed"),QStringLiteral("either"),false,{}));
    QVERIFY(session->saveEventWatchRecipe(QStringLiteral("Custom OSC recipe"),QStringLiteral("custom-osc-sequence"),QStringLiteral("^1337$"),false,{}));
    QVERIFY(session->saveEventWatchRecipeWithJobFilter(QStringLiteral("Custom escape recipe"),
        QStringLiteral("custom-escape-sequence"),QStringLiteral("^watch-secret$"),false,{}, {},
        QStringLiteral("Received {2} from {1}"),true));
    const auto recipesWithAction=session->outputWatchRecipes();
    const auto actionRecipe=std::find_if(recipesWithAction.cbegin(),recipesWithAction.cend(),
        [](const QVariant &entry){return entry.toMap().value(QStringLiteral("name")).toString()==QStringLiteral("Custom escape recipe");});
    QVERIFY(actionRecipe!=recipesWithAction.cend());
    QCOMPARE(actionRecipe->toMap().value(QStringLiteral("notificationTemplate")).toString(),QStringLiteral("Received {2} from {1}"));
    QVERIFY(actionRecipe->toMap().value(QStringLiteral("markOnMatch")).toBool());
    QVERIFY(session->saveEventWatchRecipe(QStringLiteral("Variable event recipe"),QStringLiteral("variable-changed"),QStringLiteral("user.branch"),false,{}));
    QVERIFY(session->addEventOutputRule(QStringLiteral("Custom OSC event"),QStringLiteral("custom-osc-sequence"),QStringLiteral("^1337$"),false));
    session->feed(QByteArray("\x1b]1337;ReportCellSize"));
    QCOMPARE(findRule(QStringLiteral("Custom OSC event")).value(QStringLiteral("alerts")).toInt(),0);
    session->feed(QByteArray("\x1b\\"));
    QCOMPARE(findRule(QStringLiteral("Custom OSC event")).value(QStringLiteral("alerts")).toInt(),1);
    QVERIFY(!findRule(QStringLiteral("Custom OSC event")).value(QStringLiteral("armed")).toBool());
    QVERIFY(session->addEventOutputRule(QStringLiteral("Variable event"),QStringLiteral("variable-changed"),QStringLiteral("user.branch"),false));
    QVERIFY(session->addEventOutputRuleWithJobFilter(QStringLiteral("Variable value action"),QStringLiteral("variable-changed"),
        QStringLiteral("user.branch"),false,{},QStringLiteral("Value {1}; key {2}")));
    session->feed(QByteArray("\x1b]1337;SetUserVar=user.branch=invalid!\a"));
    QCOMPARE(findRule(QStringLiteral("Variable event")).value(QStringLiteral("alerts")).toInt(),0);
    session->feed(QByteArray("\x1b]1337;SetUserVar=user.branch=c2VjcmV0\x1b"));
    QCOMPARE(findRule(QStringLiteral("Variable event")).value(QStringLiteral("alerts")).toInt(),0);
    session->feed(QByteArray("\\"));
    QCOMPARE(findRule(QStringLiteral("Variable event")).value(QStringLiteral("alerts")).toInt(),1);
    QVERIFY(findRule(QStringLiteral("Variable event")).value(QStringLiteral("lastCaptures")).toStringList().isEmpty());
    QCOMPARE(findRule(QStringLiteral("Variable value action")).value(QStringLiteral("lastCaptures")).toStringList(),
        QStringList({QStringLiteral("secret"),QStringLiteral("user.branch")}));
    QVERIFY(!findRule(QStringLiteral("Variable event")).value(QStringLiteral("armed")).toBool());
    QVERIFY(session->addEventOutputRule(QStringLiteral("Host changed"),QStringLiteral("host-changed"),QStringLiteral("^build-2\\.example$"),false));
    QVERIFY(session->addEventOutputRule(QStringLiteral("User changed"),QStringLiteral("user-changed"),QStringLiteral("^root$"),false));
    session->feed(QByteArray("\x1b]1337;RemoteHost=builder@build-1.example\a"));
    QCOMPARE(findRule(QStringLiteral("Host changed")).value(QStringLiteral("alerts")).toInt(),0);
    QCOMPARE(findRule(QStringLiteral("User changed")).value(QStringLiteral("alerts")).toInt(),0);
    session->feed(QByteArray("\x1b]7;file://root@build-2.example/tmp\x1b"));
    session->feed(QByteArray("\\"));
    QCOMPARE(findRule(QStringLiteral("Host changed")).value(QStringLiteral("alerts")).toInt(),1);
    QCOMPARE(findRule(QStringLiteral("User changed")).value(QStringLiteral("alerts")).toInt(),1);
    QVERIFY(!findRule(QStringLiteral("Host changed")).value(QStringLiteral("armed")).toBool());
    QVERIFY(!findRule(QStringLiteral("User changed")).value(QStringLiteral("armed")).toBool());
    QVERIFY(session->removeOutputWatchRecipe(bellRecipeName,bellRevision));
    for(const auto &entry:session->outputWatchRecipes())if(entry.toMap().value(QStringLiteral("name")).toString()==QStringLiteral("Directory event recipe"))
        QVERIFY(session->removeOutputWatchRecipe(QStringLiteral("Directory event recipe"),entry.toMap().value(QStringLiteral("revision")).toString()));
    for(const auto &name:QStringList{QStringLiteral("Notification event recipe"),QStringLiteral("Progress event recipe"),QStringLiteral("Custom OSC recipe"),QStringLiteral("Custom escape recipe"),QStringLiteral("Variable event recipe")})
        for(const auto &entry:session->outputWatchRecipes())if(entry.toMap().value(QStringLiteral("name")).toString()==name)
            QVERIFY(session->removeOutputWatchRecipe(name,entry.toMap().value(QStringLiteral("revision")).toString()));
    for(const auto &entry:session->outputRules())
        QVERIFY(session->removeOutputRule(entry.toMap().value(QStringLiteral("id")).toString()));
    QVERIFY(session->addEventOutputRule(QStringLiteral("Private custom escape event"),QStringLiteral("custom-escape-sequence"),QStringLiteral("^watch-secret$"),true));
    session->feed(QByteArray("\x1b]1337;Custom=id=watch-secret:partial-payload"));
    const int alertsBeforePrivacy=eventAlerts.size();
    session->setPrivatePane(true);
    session->feed(QByteArray("-remainder\x07"));
    QCOMPARE(eventAlerts.size(),alertsBeforePrivacy);
    QVERIFY(session->outputRules().isEmpty());
    QVERIFY(!session->saveEventWatchRecipe(QStringLiteral("Private event"),QStringLiteral("bell"),QString{},false,{}));

    QVERIFY(model.launchTab({.directory=QDir::tempPath()}));
    auto *templateSession=model.currentSession();
    QTRY_COMPARE(templateSession->state(),Session::State::Running);
    templateSession->feed(QByteArray("before-watch\n"));
    QVERIFY(templateSession->marks().isEmpty());
    QSignalSpy captureNotifications(templateSession,&TerminalSession::notificationRequested);
    const auto eventSendTemplate=QStringLiteral("respond {1}: {2}");
    const auto eventTitleTemplate=QStringLiteral("OSC {1}");
    const auto eventStatusTemplate=QStringLiteral("Waiting {1}");
    const auto eventStatusDot=QStringLiteral("#2468ac");
    const auto eventStatusTextColor=QStringLiteral("#f0f0f0");
    QVERIFY(templateSession->saveEventWatchRecipeWithJobFilter(QStringLiteral("Custom escape response"),
        QStringLiteral("custom-escape-sequence"),QStringLiteral("^watch-secret$"),false,{}, {},{},false,eventSendTemplate,
        eventTitleTemplate,eventStatusTemplate,eventStatusDot,eventStatusTextColor));
    const auto eventRecipes=templateSession->outputWatchRecipes();
    const auto eventRecipe=std::find_if(eventRecipes.cbegin(),eventRecipes.cend(),[](const QVariant &entry){
        return entry.toMap().value(QStringLiteral("name")).toString()==QStringLiteral("Custom escape response");
    });
    QVERIFY(eventRecipe!=eventRecipes.cend());
    QCOMPARE(eventRecipe->toMap().value(QStringLiteral("sendTextTemplate")).toString(),eventSendTemplate);
    QCOMPARE(eventRecipe->toMap().value(QStringLiteral("titleTemplate")).toString(),eventTitleTemplate);
    QCOMPARE(eventRecipe->toMap().value(QStringLiteral("statusTemplate")).toString(),eventStatusTemplate);
    QCOMPARE(eventRecipe->toMap().value(QStringLiteral("statusIndicatorColor")).toString(),eventStatusDot);
    QCOMPARE(eventRecipe->toMap().value(QStringLiteral("statusTextColor")).toString(),eventStatusTextColor);
    QVERIFY(templateSession->addEventOutputRuleWithJobFilter(QStringLiteral("Custom escape event"),
        QStringLiteral("custom-escape-sequence"),QStringLiteral("^watch-secret$"),false,{},
        QStringLiteral("Received {2} from {1}"),true,eventSendTemplate,eventTitleTemplate,
        eventStatusTemplate,eventStatusDot,eventStatusTextColor));
    templateSession->feed(QByteArray("\x1b]1337;Custom=id=other-secret:ignored\a"));
    QCOMPARE(captureNotifications.size(),0);
    QVERIFY(templateSession->marks().isEmpty());
    templateSession->feed(QByteArray("\x1b]1337;Custom=id=watch-secret:split:payload\a"));
    QCOMPARE(captureNotifications.size(),1);
    QCOMPARE(captureNotifications.first().at(1).toString(),QStringLiteral("Received split:payload from watch-secret"));
    QCOMPARE(templateSession->title(),QStringLiteral("OSC watch-secret"));
    QCOMPARE(templateSession->outputWatchStatusText(),QStringLiteral("Waiting watch-secret"));
    QCOMPARE(templateSession->outputWatchStatusIndicatorColor(),eventStatusDot);
    QCOMPARE(templateSession->outputWatchStatusTextColor(),eventStatusTextColor);
    QTRY_COMPARE(templateSession->capturedOutput().size(),1);
    const auto eventCapture=templateSession->capturedOutput().first().toMap();
    QCOMPARE(eventCapture.value(QStringLiteral("eventType")).toString(),QStringLiteral("custom-escape-sequence"));
    QCOMPARE(eventCapture.value(QStringLiteral("values")).toStringList(),QStringList({QStringLiteral("watch-secret"),QStringLiteral("split:payload")}));
    QCOMPARE(eventCapture.value(QStringLiteral("proposedText")).toString(),QStringLiteral("respond watch-secret: split:payload"));
    const auto eventCaptureId=eventCapture.value(QStringLiteral("id")).toString();
    QVERIFY(!templateSession->sendCapturedOutputText(eventCaptureId));
    QVERIFY(templateSession->setCapturedOutputReviewed(eventCaptureId,true));
    QVERIFY(templateSession->sendCapturedOutputText(eventCaptureId));
    QVERIFY(templateSession->capturedOutput().first().toMap().value(QStringLiteral("textSent")).toBool());
    QVERIFY(templateSession->clearCapturedOutput());
    QTRY_COMPARE(templateSession->marks().size(),1);
    const auto generatedMarks=templateSession->marks();
    QCOMPARE(generatedMarks.size(),1);
    QCOMPARE(generatedMarks.first().toMap().value(QStringLiteral("name")).toString(),QStringLiteral("Watch: Custom escape event"));
    QVERIFY(generatedMarks.first().toMap().value(QStringLiteral("program")).toBool());
    const auto eventRuleId=templateSession->outputRules().first().toMap().value(QStringLiteral("id")).toString();
    QVERIFY(templateSession->removeOutputRule(eventRuleId));
    const auto capturePattern=QStringLiteral("error: (.+)");
    const auto sendTextTemplate=QStringLiteral("inspect {1} (match {0})");
    const auto titleTemplate=QStringLiteral("Build {1}");
    const auto statusTemplate=QStringLiteral("Failed {1}");
    QVERIFY(templateSession->saveRegexWatchRecipeWithJobFilter(QStringLiteral("Compiler errors"),capturePattern,
        false,false,{}, {},true,true,sendTextTemplate,QStringLiteral("text"),QStringLiteral("#3a91e8"),QStringLiteral("#102030"),
        titleTemplate,statusTemplate,QStringLiteral("#d21f3c"),QStringLiteral("#ffffff")));
    const auto captureRecipes=templateSession->outputWatchRecipes();
    const auto captureRecipe=std::find_if(captureRecipes.cbegin(),captureRecipes.cend(),[](const QVariant &entry){
        return entry.toMap().value(QStringLiteral("name")).toString()==QStringLiteral("Compiler errors");
    });
    QVERIFY(captureRecipe!=captureRecipes.cend());
    QVERIFY(captureRecipe->toMap().value(QStringLiteral("captureOutput")).toBool());
    QVERIFY(captureRecipe->toMap().value(QStringLiteral("markOnMatch")).toBool());
    QCOMPARE(captureRecipe->toMap().value(QStringLiteral("sendTextTemplate")).toString(),sendTextTemplate);
    QCOMPARE(captureRecipe->toMap().value(QStringLiteral("highlightMode")).toString(),QStringLiteral("text"));
    QCOMPARE(captureRecipe->toMap().value(QStringLiteral("highlightForegroundColor")).toString(),QStringLiteral("#3a91e8"));
    QCOMPARE(captureRecipe->toMap().value(QStringLiteral("highlightBackgroundColor")).toString(),QStringLiteral("#102030"));
    QCOMPARE(captureRecipe->toMap().value(QStringLiteral("titleTemplate")).toString(),titleTemplate);
    QCOMPARE(captureRecipe->toMap().value(QStringLiteral("statusTemplate")).toString(),statusTemplate);
    QVERIFY(templateSession->addRegexOutputRuleWithJobFilter(QStringLiteral("Compiler errors"),capturePattern,
        false,false,{},true,true,sendTextTemplate,QStringLiteral("text"),QStringLiteral("#3a91e8"),QStringLiteral("#102030"),
        titleTemplate,statusTemplate,QStringLiteral("#d21f3c"),QStringLiteral("#ffffff")));
    templateSession->feed(QByteArray("compiler.cpp:42: \x1b[31merror: missing symbol\x1b[0m\n"));
    QTRY_COMPARE(templateSession->capturedOutput().size(),1);
    const auto capturedLine=templateSession->capturedOutput().first().toMap();
    QCOMPARE(capturedLine.value(QStringLiteral("text")).toString(),QStringLiteral("compiler.cpp:42: error: missing symbol"));
    QCOMPARE(capturedLine.value(QStringLiteral("proposedText")).toString(),
        QStringLiteral("inspect missing symbol (match error: missing symbol)"));
    QCOMPARE(templateSession->title(),QStringLiteral("Build missing symbol"));
    QCOMPARE(templateSession->outputWatchStatusText(),QStringLiteral("Failed missing symbol"));
    QCOMPARE(templateSession->outputWatchStatusIndicatorColor(),QStringLiteral("#d21f3c"));
    QCOMPARE(templateSession->outputWatchStatusTextColor(),QStringLiteral("#ffffff"));
    templateSession->setCustomTitle(QStringLiteral("Manual title"));
    QCOMPARE(templateSession->title(),QStringLiteral("Manual title"));
    QVERIFY(capturedLine.value(QStringLiteral("available")).toBool());
    QCOMPARE(templateSession->outputWatchHighlightRules().size(),1);
    QCOMPARE(templateSession->outputWatchHighlightRules().first().toMap().value(QStringLiteral("pattern")).toString(),capturePattern);
    QCOMPARE(templateSession->outputWatchHighlightRules().first().toMap().value(QStringLiteral("mode")).toString(),QStringLiteral("text"));
    QCOMPARE(templateSession->outputWatchHighlightRules().first().toMap().value(QStringLiteral("foregroundColor")).toString(),QStringLiteral("#3a91e8"));
    QCOMPARE(templateSession->outputWatchHighlightRules().first().toMap().value(QStringLiteral("backgroundColor")).toString(),QStringLiteral("#102030"));
    QCOMPARE(templateSession->marks().size(),2);
    const auto captureMarkId=capturedLine.value(QStringLiteral("markId")).toString();
    const auto captureMarks=templateSession->marks();
    const auto captureMark=std::find_if(captureMarks.cbegin(),captureMarks.cend(),[&](const QVariant &entry){
        return entry.toMap().value(QStringLiteral("id")).toString()==captureMarkId;
    });
    QVERIFY(captureMark!=captureMarks.cend());
    QCOMPARE(captureMark->toMap().value(QStringLiteral("name")).toString(),QStringLiteral("Watch: Compiler errors"));
    const auto captureId=capturedLine.value(QStringLiteral("id")).toString();
    QVERIFY(templateSession->jumpToCapturedOutput(captureId));
    QVERIFY(!templateSession->sendCapturedOutputText(captureId));
    QVERIFY(templateSession->setCapturedOutputReviewed(captureId,true));
    QVERIFY(templateSession->capturedOutput().first().toMap().value(QStringLiteral("reviewed")).toBool());
    QVERIFY(templateSession->sendCapturedOutputText(captureId));
    QVERIFY(templateSession->capturedOutput().first().toMap().value(QStringLiteral("textSent")).toBool());
    QVERIFY(templateSession->capturedOutput().first().toMap().value(QStringLiteral("proposedText")).toString().isEmpty());
    const auto captureRuleId=templateSession->outputRules().first().toMap().value(QStringLiteral("id")).toString();
    QVERIFY(templateSession->armOutputRule(captureRuleId,false));
    QVERIFY(templateSession->outputWatchHighlightRules().isEmpty());
    const auto captureWatchId=templateSession->outputRules().first().toMap().value(QStringLiteral("id")).toString();
    QVERIFY(templateSession->removeOutputRule(captureWatchId));
    QCOMPARE(templateSession->capturedOutput().size(),1);
    QVERIFY(templateSession->clearCapturedOutput());
    QVERIFY(templateSession->capturedOutput().isEmpty());
    QVERIFY(templateSession->removeOutputWatchRecipe(QStringLiteral("Compiler errors"),
        captureRecipe->toMap().value(QStringLiteral("revision")).toString()));
    QVERIFY(templateSession->removeOutputWatchRecipe(QStringLiteral("Custom escape response"),
        eventRecipe->toMap().value(QStringLiteral("revision")).toString()));
    QVERIFY(templateSession->addRegexOutputRuleWithJobFilter(QStringLiteral("Mark only"),capturePattern,
        false,false,{},false,true));
    templateSession->feed(QByteArray("compiler.cpp:43: error: mark-only match\n"));
    QTRY_COMPARE(templateSession->marks().size(),2);
    const auto markOnlyMarks=templateSession->marks();
    QCOMPARE(markOnlyMarks.last().toMap().value(QStringLiteral("name")).toString(),QStringLiteral("Watch: Mark only"));
    QVERIFY(templateSession->addRegexOutputRuleWithJobFilter(QStringLiteral("Private title"),
        QStringLiteral("^private title: (.+)$"),false,false,{},false,false,{}, {},{}, {},QStringLiteral("Private {1}"),
        QStringLiteral("Working {1}"),QStringLiteral("#ff7800"),{}));
    templateSession->feed(QByteArray("private title: temporary\n"));
    QCOMPARE(templateSession->title(),QStringLiteral("Private temporary"));
    QCOMPARE(templateSession->outputWatchStatusText(),QStringLiteral("Working temporary"));
    templateSession->setPrivatePane(true);
    QCOMPARE(templateSession->title(),QStringLiteral("Manual title"));
    QVERIFY(templateSession->outputWatchStatusText().isEmpty());
    QVERIFY(templateSession->marks().isEmpty());
    QVERIFY(templateSession->capturedOutput().isEmpty());
    model.closeAll(true);
}

void TabModelTest::outputWatchStopProcessing()
{
    TerminalSettings settings;
    settings.setDefaultPreset(m_shellPreset);
    TerminalPresets presets{&settings};
    TabModel model{&settings,&presets};
    QVERIFY(model.launchTab({.directory=QDir::tempPath()}));
    auto *session=model.currentSession();
    QTRY_COMPARE(session->state(),Session::State::Running);

    const auto addRegex=[&](const QString &name,bool stopProcessing){
        return session->addRegexOutputRuleWithJobFilter(name,QStringLiteral("^priority token$"),false,false,{},
            false,false,{}, {},{}, {},{}, {},{}, {},stopProcessing);
    };
    QVERIFY(addRegex(QStringLiteral("Lower priority regex"),false));
    QVERIFY(addRegex(QStringLiteral("Stop after match"),true));
    auto rules=session->outputRules();
    const auto lowerId=rules.at(0).toMap().value(QStringLiteral("id")).toString();
    const auto stopId=rules.at(1).toMap().value(QStringLiteral("id")).toString();
    QVERIFY(!session->moveOutputRule(stopId,1));
    QVERIFY(session->moveOutputRule(stopId,-1));
    rules=session->outputRules();
    QCOMPARE(rules.at(0).toMap().value(QStringLiteral("id")).toString(),stopId);
    QVERIFY(rules.at(0).toMap().value(QStringLiteral("stopProcessing")).toBool());
    session->feed(QByteArray("priority token\n"));
    QTRY_COMPARE(session->outputRules().at(0).toMap().value(QStringLiteral("alerts")).toULongLong(),quint64(1));
    QCOMPARE(session->outputRules().at(1).toMap().value(QStringLiteral("alerts")).toULongLong(),quint64(0));

    QVERIFY(session->removeOutputRule(lowerId));
    QVERIFY(session->removeOutputRule(stopId));
    QVERIFY(session->addEventOutputRuleWithJobFilter(QStringLiteral("Lower priority bell"),QStringLiteral("bell"),{},
        false,{}, {},false,{}, {}, {}, {}, {},false));
    QVERIFY(session->addEventOutputRuleWithJobFilter(QStringLiteral("Stop after bell"),QStringLiteral("bell"),{},
        false,{}, {},false,{}, {}, {}, {}, {},true));
    rules=session->outputRules();
    const auto lowerEventId=rules.at(0).toMap().value(QStringLiteral("id")).toString();
    const auto stopEventId=rules.at(1).toMap().value(QStringLiteral("id")).toString();
    QVERIFY(session->moveOutputRule(stopEventId,-1));
    session->feed(QByteArray("\a"));
    QTRY_COMPARE(session->outputRules().at(0).toMap().value(QStringLiteral("alerts")).toULongLong(),quint64(1));
    QCOMPARE(session->outputRules().at(1).toMap().value(QStringLiteral("alerts")).toULongLong(),quint64(0));
    QCOMPARE(session->outputRules().at(0).toMap().value(QStringLiteral("id")).toString(),stopEventId);
    QCOMPARE(session->outputRules().at(1).toMap().value(QStringLiteral("id")).toString(),lowerEventId);
    model.closeAll(true);
}

void TabModelTest::outputWatchUserVariables()
{
    TerminalSettings settings;
    settings.setDefaultPreset(m_shellPreset);
    TerminalPresets presets{&settings};
    TabModel model{&settings,&presets};
    QVERIFY(model.launchTab({.directory=QDir::tempPath()}));
    auto *session=model.currentSession();
    QTRY_COMPARE(session->state(),Session::State::Running);

    QVERIFY(session->validOutputWatchUserVariableName(QStringLiteral("build.state")));
    QVERIFY(session->validOutputWatchUserVariableName(QStringLiteral("user_branch-2")));
    QVERIFY(!session->validOutputWatchUserVariableName(QStringLiteral("bad name")));
    QVERIFY(!session->validOutputWatchUserVariableName(QStringLiteral("../secret")));
    QVERIFY(!session->validOutputWatchUserVariableName(QStringLiteral("café")));

    const auto recipeName=QStringLiteral("Build state variable recipe");
    const auto eventRecipeName=QStringLiteral("Source variable event recipe");
    const auto removeTestRecipe=[&](const QString &name){
        const auto existing=session->outputWatchRecipes();
        const auto found=std::find_if(existing.cbegin(),existing.cend(),[&](const QVariant &entry){
            return entry.toMap().value(QStringLiteral("name")).toString()==name;
        });
        if(found!=existing.cend())QVERIFY(session->removeOutputWatchRecipe(name,found->toMap().value(QStringLiteral("revision")).toString()));
    };
    removeTestRecipe(recipeName);
    removeTestRecipe(eventRecipeName);
    QVERIFY(session->saveRegexWatchRecipeWithJobFilter(recipeName,QStringLiteral(R"(^error: (.+)$)"),false,false,
        {},{},false,false,{}, {},{}, {},{}, {},{}, {},false,QStringLiteral("build.state"),QStringLiteral("Failed {1}")));
    QVERIFY(!session->saveRegexWatchRecipeWithJobFilter(QStringLiteral("Invalid variable recipe"),
        QStringLiteral("error"),false,false,{}, {},false,false,{}, {},{}, {},{}, {},{}, {},false,{},QStringLiteral("value")));
    auto recipes=session->outputWatchRecipes();
    const auto savedRecipe=std::find_if(recipes.cbegin(),recipes.cend(),
        [&](const QVariant &entry){return entry.toMap().value(QStringLiteral("name")).toString()==recipeName;});
    QVERIFY(savedRecipe!=recipes.cend());
    QCOMPARE(savedRecipe->toMap().value(QStringLiteral("userVariableName")).toString(),QStringLiteral("build.state"));
    QCOMPARE(savedRecipe->toMap().value(QStringLiteral("userVariableTemplate")).toString(),QStringLiteral("Failed {1}"));
    QVERIFY(session->saveEventWatchRecipeWithJobFilter(eventRecipeName,QStringLiteral("variable-changed"),
        QStringLiteral("source"),false,{}, {}, {},false,{}, {}, {}, {}, {},false,
        QStringLiteral("user.source"),QStringLiteral("Captured {1} from {2}")));
    recipes=session->outputWatchRecipes();
    const auto eventRecipe=std::find_if(recipes.cbegin(),recipes.cend(),[&](const QVariant &entry){
        return entry.toMap().value(QStringLiteral("name")).toString()==eventRecipeName;
    });
    QVERIFY(eventRecipe!=recipes.cend());
    QCOMPARE(eventRecipe->toMap().value(QStringLiteral("userVariableName")).toString(),QStringLiteral("user.source"));
    QCOMPARE(eventRecipe->toMap().value(QStringLiteral("userVariableTemplate")).toString(),
        QStringLiteral("Captured {1} from {2}"));

    QVERIFY(session->addRegexOutputRuleWithJobFilter(QStringLiteral("Compiler error variable"),
        QStringLiteral(R"(^error: (.+)$)"),false,false,{},false,false,{}, {},{}, {},{}, {},{}, {},false,
        QStringLiteral("build.state"),QStringLiteral("Failed {1}")));
    QSignalSpy variablesChanged(session,&TerminalSession::userVariablesChanged);
    session->feed(QByteArray("error: compiler stopped\n"));
    QTRY_COMPARE(session->userVariables().value(QStringLiteral("build.state")).toString(),QStringLiteral("Failed compiler stopped"));
    QVERIFY(variablesChanged.size()>0);

    QVERIFY(session->addEventOutputRuleWithJobFilter(QStringLiteral("Source variable event"),
        QStringLiteral("variable-changed"),QStringLiteral("source"),false,{}, {},false,{}, {}, {}, {}, {},false,
        QStringLiteral("user.source"),QStringLiteral("Captured {1} from {2}")));
    const auto sourceValue=QStringLiteral("refs/heads/main").toUtf8().toBase64();
    session->feed(QByteArray("\x1b]1337;SetUserVar=source=")+sourceValue+QByteArray("\x1b\\"));
    QTRY_COMPARE(session->userVariables().value(QStringLiteral("user.source")).toString(),
        QStringLiteral("Captured refs/heads/main from source"));
    const auto uncapturedValue=QStringLiteral("must not be retained").toUtf8().toBase64();
    session->feed(QByteArray("\x1b]1337;SetUserVar=raw.only=")+uncapturedValue+QByteArray("\x1b\\"));
    QVERIFY(!session->userVariables().contains(QStringLiteral("raw.only")));

    QVERIFY(session->clearUserVariables());
    QVERIFY(session->userVariables().isEmpty());
    QVERIFY(session->addRegexOutputRuleWithJobFilter(QStringLiteral("Repopulate before privacy"),
        QStringLiteral(R"(^repopulate variable$)"),false,false,{},false,false,{}, {},{}, {},{}, {},{}, {},false,
        QStringLiteral("privacy.check"),QStringLiteral("retained")));
    session->feed(QByteArray("repopulate variable\n"));
    QTRY_COMPARE(session->userVariables().value(QStringLiteral("privacy.check")).toString(),QStringLiteral("retained"));
    removeTestRecipe(recipeName);
    removeTestRecipe(eventRecipeName);
    session->setPrivatePane(true);
    QVERIFY(session->userVariables().isEmpty());
    QVERIFY(!session->clearUserVariables());
    model.closeAll(true);

    QVERIFY(model.launchTab({.directory=QDir::tempPath()},{},true));
    auto *endingSession=model.currentSession();
    QTRY_COMPARE(endingSession->state(),Session::State::Running);
    QVERIFY(endingSession->addRegexOutputRuleWithJobFilter(QStringLiteral("Session-end variable"),
        QStringLiteral(R"(^finish and exit$)"),false,false,{},false,false,{}, {},{}, {},{}, {},{}, {},false,
        QStringLiteral("session.end"),QStringLiteral("done")));
    endingSession->feed(QByteArray("finish and exit\n"));
    QTRY_COMPARE(endingSession->userVariables().value(QStringLiteral("session.end")).toString(),QStringLiteral("done"));
    QSignalSpy endingVariablesChanged(endingSession,&TerminalSession::userVariablesChanged);
    QVERIFY(endingSession->send(QByteArray("exit\n")));
    QTRY_COMPARE_WITH_TIMEOUT(endingSession->state(),Session::State::Exited,5000);
    QCOMPARE(endingVariablesChanged.size(),1);
    QVERIFY(endingSession->userVariables().isEmpty());
    model.closeAll(true);
}

void TabModelTest::foregroundJobEventWatches()
{
    TerminalSettings settings;
    settings.setDefaultPreset(m_shellPreset);
    TerminalPresets presets{&settings};
    TabModel model{&settings,&presets};
    QVERIFY(model.launchTab({.directory=QDir::tempPath()}));
    auto *session=model.currentSession();
    QTRY_COMPARE_WITH_TIMEOUT(session->state(),Session::State::Running,5000);
    QVERIFY(session->addEventOutputRule(QStringLiteral("Sleep job started"),QStringLiteral("job-started"),QStringLiteral("sleep"),false));
    QVERIFY(session->addEventOutputRule(QStringLiteral("Sleep job ended"),QStringLiteral("job-ended"),QStringLiteral("sleep"),false));
    QVERIFY(session->validOutputWatchJobFilter(QStringLiteral("SLEEP")));
    QVERIFY(session->validOutputWatchJobFilter(QString{}));
    QVERIFY(!session->validOutputWatchJobFilter(QStringLiteral("sleep\nother")));
    QVERIFY(session->addComposedOutputRuleWithJobFilter(QStringLiteral("Sleep gated literal"),
        {QStringLiteral("sleep-gated-literal")},QStringLiteral("any"),false,QStringLiteral("SLEEP")));
    QVERIFY(session->addRegexOutputRuleWithJobFilter(QStringLiteral("Sleep gated regex"),
        QStringLiteral("^sleep-gated-regex$"),false,false,QStringLiteral("sleep")));
    QVERIFY(session->addComposedOutputRuleWithJobFilter(QStringLiteral("Cat gated literal"),
        {QStringLiteral("cat-gated-literal")},QStringLiteral("any"),false,QStringLiteral("cat")));
    QVERIFY(session->addEventOutputRuleWithJobFilter(QStringLiteral("Sleep gated bell"),
        QStringLiteral("bell"),QString{},false,QStringLiteral("sleep")));
    QVERIFY(session->addEventOutputRuleWithJobFilter(QStringLiteral("Cat gated bell"),
        QStringLiteral("bell"),QString{},false,QStringLiteral("cat")));
    QVERIFY(session->send(QByteArray("sleep 2\n")));
    QTRY_COMPARE_WITH_TIMEOUT(session->foregroundCommandName(),QStringLiteral("sleep"),5000);
    QTRY_COMPARE_WITH_TIMEOUT(session->outputRules().at(0).toMap().value(QStringLiteral("alerts")).toInt(),1,5000);
    QTest::qWait(350); // let the bounded local process sampler observe the foreground job
    session->feed(QByteArray("sleep-gated-literal\nsleep-gated-regex\ncat-gated-literal\n\x07"));
    const auto findRule=[&](const QString &name){
        const auto rules=session->outputRules();
        const auto found=std::find_if(rules.cbegin(),rules.cend(),[&](const QVariant &entry){
            return entry.toMap().value(QStringLiteral("name")).toString()==name;
        });
        return found==rules.cend()?QVariantMap{}:found->toMap();
    };
    QCOMPARE(findRule(QStringLiteral("Sleep gated literal")).value(QStringLiteral("alerts")).toInt(),1);
    QCOMPARE(findRule(QStringLiteral("Sleep gated regex")).value(QStringLiteral("alerts")).toInt(),1);
    QCOMPARE(findRule(QStringLiteral("Cat gated literal")).value(QStringLiteral("alerts")).toInt(),0);
    QCOMPARE(findRule(QStringLiteral("Sleep gated bell")).value(QStringLiteral("alerts")).toInt(),1);
    QCOMPARE(findRule(QStringLiteral("Cat gated bell")).value(QStringLiteral("alerts")).toInt(),0);
    QTRY_COMPARE_WITH_TIMEOUT(findRule(QStringLiteral("Sleep job ended")).value(QStringLiteral("alerts")).toInt(),1,5000);
    model.closeAll(true);
}

void TabModelTest::sessionEndedOutputWatch()
{
    TerminalSettings settings;
    settings.setDefaultPreset(m_shellPreset);
    TerminalPresets presets{&settings};
    TabModel model{&settings,&presets};
    QVERIFY(model.launchTab({.command=QStringList{QStringLiteral("/bin/sh"),QStringLiteral("-c"),QStringLiteral("sleep 1")},
                             .directory=QDir::tempPath()}));
    auto *session=model.currentSession();
    QTRY_COMPARE(session->state(),Session::State::Running);
    QVERIFY(session->addEventOutputRule(QStringLiteral("Session ended"),QStringLiteral("session-ended"),QString{},false));
    QTRY_VERIFY_WITH_TIMEOUT(session->isFinished(),3000);
    const auto rules=session->outputRules();
    const auto ended=std::find_if(rules.cbegin(),rules.cend(),[](const QVariant &entry){
        return entry.toMap().value(QStringLiteral("name")).toString()==QStringLiteral("Session ended");
    });
    QVERIFY(ended!=rules.cend());
    QCOMPARE(ended->toMap().value(QStringLiteral("alerts")).toInt(),1);
    QVERIFY(!ended->toMap().value(QStringLiteral("armed")).toBool());
    model.closeAll(true);
}

void TabModelTest::remoteFileUrlAndQueuePolicy()
{
    const auto root = RemoteFiles::directoryUrl(QStringLiteral("user@host"), 2222, QStringLiteral("/srv/data"));
    QVERIFY(root.isValid());
    QCOMPARE(root.scheme(), QStringLiteral("sftp"));
    QCOMPARE(root.userName(), QStringLiteral("user"));
    QCOMPARE(root.host(), QStringLiteral("host"));
    QCOMPARE(root.port(), 2222);
    QCOMPARE(root.path(), QStringLiteral("/srv/data"));
    const auto child = RemoteFiles::childUrl(root, QStringLiteral("file #?%25.txt"));
    QCOMPARE(child.path(QUrl::FullyDecoded), QStringLiteral("/srv/data/file #?%25.txt"));
    QVERIFY(child.fragment().isEmpty());
    QVERIFY(child.query().isEmpty());
    QVERIFY(child.toEncoded().contains("%2525"));
    QVERIFY(RemoteFiles::childUrl(root, QStringLiteral("..")).isEmpty());
    QVERIFY(RemoteFiles::childUrl(root, QStringLiteral("evil/other")).isEmpty());
    QVERIFY(RemoteFiles::childUrl(root, QStringLiteral("a\nb")).isEmpty());
    QVERIFY(RemoteFiles::directoryUrl(QStringLiteral("host"), 22, QStringLiteral("/")).isEmpty());
    QVERIFY(RemoteFiles::directoryUrl(QStringLiteral("user:password@host"), 22, QStringLiteral("/")).isEmpty());
    QVERIFY(RemoteFiles::directoryUrl(QStringLiteral("user@host"), 22, QStringLiteral("relative")).isEmpty());
    QVERIFY(RemoteFiles::directoryUrl(QStringLiteral("user@host"), 65536, QStringLiteral("/")).isEmpty());
    RemoteFiles files;
    QVERIFY(!files.queueDownload(QStringLiteral("file"), QUrl::fromLocalFile(QDir::tempPath())));
    QVERIFY(!files.queueUpload(QUrl::fromLocalFile(QDir::tempPath())));
    QVERIFY(!files.startQueue());
    QVERIFY(files.queue().isEmpty());
    files.disconnectRemote();
    QVERIFY(files.endpoint().isEmpty());
}

void TabModelTest::managedTunnelLifecycle()
{
    QCOMPARE(ManagedTunnels::forwardArguments(QStringLiteral("local"), 2222, QStringLiteral("::1"), 22),
        (QStringList{QStringLiteral("-L"), QStringLiteral("127.0.0.1:2222:[::1]:22")}));
    QCOMPARE(ManagedTunnels::forwardArguments(QStringLiteral("reverse"), 4444, QStringLiteral("localhost"), 80),
        (QStringList{QStringLiteral("-R"), QStringLiteral("127.0.0.1:4444:localhost:80")}));
    QCOMPARE(ManagedTunnels::forwardArguments(QStringLiteral("socks"), 1080, {}, 0),
        (QStringList{QStringLiteral("-D"), QStringLiteral("127.0.0.1:1080")}));
    QVERIFY(ManagedTunnels::forwardArguments(QStringLiteral("reverse"), 1, QStringLiteral("-bad"), 80).isEmpty());
    QVERIFY(ManagedTunnels::forwardArguments(QStringLiteral("local"), 65536, QStringLiteral("localhost"), 80).isEmpty());
    QTemporaryDir fixture;
    QVERIFY(fixture.isValid());
    QFile script(fixture.filePath(QStringLiteral("ssh")));
    QVERIFY(script.open(QIODevice::WriteOnly));
    const QByteArray provider = R"SH(#!/bin/sh
socket=
control=
spec=
while [ "$#" -gt 0 ]; do
    case "$1" in
        -S) shift; socket="$1";;
        -O) shift; control="$1";;
        -L|-R|-D) shift; spec="$1";;
    esac
    shift
done
[ -n "$socket" ] || exit 10
if [ "$control" = forward ]; then
    [ -f "$socket" ] || exit 11
    case "$spec" in *:9999:*) echo 'fixture refused forward'; exit 12;; esac
    exit 0
fi
: > "$socket"
exec /bin/sleep 60
)SH";
    QCOMPARE(script.write(provider), provider.size());
    script.close();
    QVERIFY(script.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner));
    const auto oldPath = qgetenv("PATH");
    const auto restore = qScopeGuard([oldPath] { qputenv("PATH", oldPath); });
    const QByteArray providerPath = fixture.path().toUtf8() + QByteArray(":") + oldPath;
    qputenv("PATH", providerPath);
    ManagedTunnels manager;
    QVERIFY(manager.available());
    QVERIFY(!manager.start(QStringLiteral("reverse"), QStringLiteral("fixture"), 2222, QStringLiteral("localhost"), 80, false));
    QVERIFY(manager.entries().isEmpty());
    QVERIFY(manager.start(QStringLiteral("local"), QStringLiteral("fixture"), 2222, QStringLiteral("localhost"), 80, false));
    QVERIFY(!manager.start(QStringLiteral("socks"), QStringLiteral("fixture"), 2222, {}, 0, false));
    QTRY_VERIFY_WITH_TIMEOUT(manager.entries().first().toMap().value(QStringLiteral("established")).toBool(), 5000);
    const auto id = manager.entries().first().toMap().value(QStringLiteral("id")).toString();
    QVERIFY(!manager.forget(id));
    QVERIFY(manager.stop(id));
    QTRY_COMPARE_WITH_TIMEOUT(manager.activeCount(), 0, 5000);
    QVERIFY(manager.forget(id));
    QVERIFY(manager.start(QStringLiteral("local"), QStringLiteral("fixture"), 9999, QStringLiteral("localhost"), 80, false));
    QTRY_COMPARE_WITH_TIMEOUT(manager.activeCount(), 0, 5000);
    const auto failed = manager.entries().first().toMap();
    QVERIFY(!failed.value(QStringLiteral("established")).toBool());
    QVERIFY(!failed.value(QStringLiteral("reason")).toString().isEmpty());
    QVERIFY(manager.forget(failed.value(QStringLiteral("id")).toString()));
    QVERIFY(manager.entries().isEmpty());
}

void TabModelTest::managedTunnelRecipes()
{
    const QString localName = QStringLiteral("Tunnel recipe %1").arg(QUuid::createUuid().toString(QUuid::WithoutBraces));
    ManagedTunnels manager;
    QVERIFY(manager.saveRecipe(localName, QStringLiteral("local"), QStringLiteral("fixture"), 21888,
                               QStringLiteral("localhost"), 80, true, {}));
    auto recipes = manager.recipes();
    auto local = std::find_if(recipes.cbegin(), recipes.cend(), [&localName](const QVariant &entry) {
        return entry.toMap().value(QStringLiteral("name")).toString() == localName;
    });
    QVERIFY(local != recipes.cend());
    auto saved = local->toMap();
    QCOMPARE(saved.value(QStringLiteral("name")).toString(), localName);
    QCOMPARE(saved.value(QStringLiteral("type")).toString(), QStringLiteral("local"));
    QVERIFY(saved.value(QStringLiteral("reconnect")).toBool());
    QVERIFY(!manager.saveRecipe(localName, QStringLiteral("reverse"), QStringLiteral("fixture"), 21888,
                                QStringLiteral("localhost"), 80, false, {}));
    const auto originalRevision = saved.value(QStringLiteral("revision")).toString();
    QVERIFY(manager.saveRecipe(localName, QStringLiteral("local"), QStringLiteral("fixture"), 21888,
                               QStringLiteral("localhost"), 81, true, originalRevision));
    recipes = manager.recipes();
    local = std::find_if(recipes.cbegin(), recipes.cend(), [&localName](const QVariant &entry) {
        return entry.toMap().value(QStringLiteral("name")).toString() == localName;
    });
    QVERIFY(local != recipes.cend());
    saved = local->toMap();
    QCOMPARE(saved.value(QStringLiteral("targetPort")).toInt(), 81);
    QVERIFY(!manager.removeRecipe(localName, originalRevision));
    const auto portable = WorkflowStore::portableEntry(WorkflowStore::Kind::TunnelRecipes, localName);
    QVERIFY(!portable.isEmpty());
    auto portableReview = WorkflowStore::reviewImportBytes(WorkflowStore::Kind::TunnelRecipes, portable);
    QVERIFY(portableReview.value(QStringLiteral("valid")).toBool());
    QCOMPARE(portableReview.value(QStringLiteral("entries")).toList().first().toMap().value(QStringLiteral("status")).toString(),
             QStringLiteral("same"));
    QVERIFY(WorkflowStore::importBytes(WorkflowStore::Kind::TunnelRecipes, portable,
                                       portableReview.value(QStringLiteral("revision")).toString(), {localName}, false));

    QTemporaryDir source;
    QVERIFY(source.isValid());
    QFile root(source.filePath(QStringLiteral("config")));
    QFile included(source.filePath(QStringLiteral("tunnels.conf")));
    const auto markerPath = source.filePath(QStringLiteral("match-command-ran"));
    const auto rootBytes = QByteArray("Host tunnel-box\nInclude ") + QFile::encodeName(included.fileName())
        + QByteArray("\nMatch exec \"touch ")
        + QFile::encodeName(markerPath) + QByteArray("\"\n");
    QVERIFY(included.open(QIODevice::WriteOnly));
    const QByteArray forwarding = "Host tunnel-box\n"
        "LocalForward 18080 localhost:80\n"
        "DynamicForward 11080\n"
        "RemoteForward 19000 localhost:22\n"
        "LocalForward 0.0.0.0:18888 localhost:80\n";
    QCOMPARE(included.write(forwarding), forwarding.size());
    included.close();
    QVERIFY(root.open(QIODevice::WriteOnly));
    QCOMPARE(root.write(rootBytes), rootBytes.size());
    root.close();

    const auto sourceUrl = QUrl::fromLocalFile(root.fileName());
    const auto choices = manager.reviewOpenSshForwards(sourceUrl, {});
    QVERIFY(!choices.value(QStringLiteral("valid")).toBool());
    QCOMPARE(choices.value(QStringLiteral("profiles")).toList().size(), 1);
    const auto alias = choices.value(QStringLiteral("profiles")).toList().first().toMap().value(QStringLiteral("id")).toString();
    const auto review = manager.reviewOpenSshForwards(sourceUrl, alias);
    QVERIFY(review.value(QStringLiteral("valid")).toBool());
    const auto forwards = review.value(QStringLiteral("forwards")).toList();
    QCOMPARE(forwards.size(), 3);
    QCOMPARE(forwards.at(0).toMap().value(QStringLiteral("type")).toString(), QStringLiteral("local"));
    QCOMPARE(forwards.at(1).toMap().value(QStringLiteral("type")).toString(), QStringLiteral("reverse"));
    QCOMPARE(forwards.at(2).toMap().value(QStringLiteral("type")).toString(), QStringLiteral("socks"));
    QVERIFY(review.value(QStringLiteral("omittedFields")).toStringList().join(QLatin1Char('\n')).contains(QStringLiteral("loopback TCP")));
    const auto importedName = QStringLiteral("Imported forward %1").arg(QUuid::createUuid().toString(QUuid::WithoutBraces));
    QVERIFY(manager.saveReviewedOpenSshForward(sourceUrl, review.value(QStringLiteral("revision")).toString(), alias,
                                               forwards.first().toMap().value(QStringLiteral("id")).toString(), importedName));
    recipes = manager.recipes();
    const auto imported = std::find_if(recipes.cbegin(), recipes.cend(), [&importedName](const QVariant &entry) {
        return entry.toMap().value(QStringLiteral("name")).toString() == importedName;
    });
    QVERIFY(imported != recipes.cend());
    const auto importedRecipe = *imported;
    QVERIFY(!importedRecipe.toMap().value(QStringLiteral("sourcePath")).toString().isEmpty());
    const auto portableImported = QJsonDocument::fromJson(
        WorkflowStore::portableEntry(WorkflowStore::Kind::TunnelRecipes, importedName)).object()
                                       .value(QStringLiteral("entries")).toObject().value(importedName).toString();
    const auto portableFields = QJsonDocument::fromJson(portableImported.toUtf8()).object();
    QVERIFY(!portableFields.contains(QStringLiteral("sourcePath")));
    QVERIFY(!portableFields.contains(QStringLiteral("sourceRevision")));
    const auto reverseName = QStringLiteral("Imported reverse %1").arg(QUuid::createUuid().toString(QUuid::WithoutBraces));
    QVERIFY(manager.saveReviewedOpenSshForward(sourceUrl, review.value(QStringLiteral("revision")).toString(), alias,
                                               forwards.at(1).toMap().value(QStringLiteral("id")).toString(), reverseName));

    QTemporaryDir executable;
    QVERIFY(executable.isValid());
    QFile script(executable.filePath(QStringLiteral("ssh")));
    QVERIFY(script.open(QIODevice::WriteOnly));
    const QByteArray provider = R"SH(#!/bin/sh
socket=
control=
while [ "$#" -gt 0 ]; do
    printf '%s\n' "$1" >> "$KWI_TUNNEL_ARGS"
    case "$1" in
        -S) shift; socket="$1"; printf '%s\n' "$1" >> "$KWI_TUNNEL_ARGS";;
        -O) shift; control="$1"; printf '%s\n' "$1" >> "$KWI_TUNNEL_ARGS";;
    esac
    shift
done
[ -n "$socket" ] || exit 10
if [ "$control" = forward ]; then
    [ -f "$socket" ] || exit 11
    exit 0
fi
: > "$socket"
exec /bin/sleep 60
)SH";
    QCOMPARE(script.write(provider), provider.size());
    script.close();
    QVERIFY(script.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner));
    const auto oldPath = qgetenv("PATH");
    const auto oldArgs = qgetenv("KWI_TUNNEL_ARGS");
    const auto restore = qScopeGuard([oldPath, oldArgs] { qputenv("PATH", oldPath); qputenv("KWI_TUNNEL_ARGS", oldArgs); });
    QByteArray testPath = executable.path().toUtf8() + QByteArray(":");
    testPath.append(oldPath);
    qputenv("PATH", testPath);
    const QString argumentLog = executable.filePath(QStringLiteral("args.log"));
    qputenv("KWI_TUNNEL_ARGS", QFile::encodeName(argumentLog));
    ManagedTunnels reloaded;
    QVERIFY(reloaded.startRecipe(importedName, false));
    QTRY_VERIFY_WITH_TIMEOUT(reloaded.entries().first().toMap().value(QStringLiteral("established")).toBool(), 5000);
    QFile argumentFile(argumentLog);
    QVERIFY(argumentFile.open(QIODevice::ReadOnly));
    const auto launchArguments = argumentFile.readAll();
    QVERIFY(launchArguments.contains(QFile::encodeName(QProcess::nullDevice())));
    QVERIFY(!QFileInfo::exists(markerPath));
    const auto activeId = reloaded.entries().first().toMap().value(QStringLiteral("id")).toString();
    QVERIFY(reloaded.stop(activeId));
    QTRY_COMPARE_WITH_TIMEOUT(reloaded.activeCount(), 0, 5000);
    QVERIFY(reloaded.forget(activeId));
    QVERIFY(!reloaded.startRecipe(reverseName, false));
    QVERIFY(reloaded.error().contains(QStringLiteral("Review reverse"), Qt::CaseInsensitive));
    QVERIFY(reloaded.startRecipe(reverseName, true));
    QTRY_VERIFY_WITH_TIMEOUT(reloaded.entries().first().toMap().value(QStringLiteral("established")).toBool(), 5000);
    const auto reverseId = reloaded.entries().first().toMap().value(QStringLiteral("id")).toString();
    QVERIFY(reloaded.stop(reverseId));
    QTRY_COMPARE_WITH_TIMEOUT(reloaded.activeCount(), 0, 5000);
    QVERIFY(reloaded.forget(reverseId));

    QFile changedIncluded(included.fileName());
    QVERIFY(changedIncluded.open(QIODevice::WriteOnly | QIODevice::Truncate));
    const QByteArray changedConfig = "Host tunnel-box\nLocalForward 18080 localhost:81\n";
    QCOMPARE(changedIncluded.write(changedConfig), changedConfig.size());
    changedIncluded.close();
    QVERIFY(!reloaded.startRecipe(importedName, false));
    QVERIFY(reloaded.error().contains(QStringLiteral("changed"), Qt::CaseInsensitive));
    QVERIFY(!reloaded.startRecipe(reverseName, true));
    QVERIFY(reloaded.removeRecipe(importedName, importedRecipe.toMap().value(QStringLiteral("revision")).toString()));
    recipes = reloaded.recipes();
    const auto reverseRecipe = std::find_if(recipes.cbegin(), recipes.cend(), [&reverseName](const QVariant &entry) {
        return entry.toMap().value(QStringLiteral("name")).toString() == reverseName;
    });
    QVERIFY(reverseRecipe != recipes.cend());
    QVERIFY(reloaded.removeRecipe(reverseName, reverseRecipe->toMap().value(QStringLiteral("revision")).toString()));
    recipes = reloaded.recipes();
    local = std::find_if(recipes.cbegin(), recipes.cend(), [&localName](const QVariant &entry) {
        return entry.toMap().value(QStringLiteral("name")).toString() == localName;
    });
    QVERIFY(local != recipes.cend());
    QVERIFY(reloaded.removeRecipe(localName, local->toMap().value(QStringLiteral("revision")).toString()));
}

void TabModelTest::tabOrganizationAndSafeReopen()
{
    TerminalSettings settings;
    settings.setConfirmCloseRunning(false);
    settings.setDefaultPreset(m_shellPreset);
    TerminalPresets presets{&settings};
    TabModel model{&settings, &presets};
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY(model.launchTab({.directory = directory.path()}));
    auto *first = model.currentTab();
    first->setCustomTitle(QStringLiteral("Alpha"));
    QVERIFY(model.launchTab({.directory = directory.path()}));
    auto *second = model.currentTab();
    second->setCustomTitle(QStringLiteral("Beta"));
    QVERIFY(model.setTabGroup(first, QStringLiteral("Build")));
    QVERIFY(!model.setTabGroup(first, QString(49, QLatin1Char('x'))));
    QVERIFY(model.setTabPinned(second, true));
    QCOMPARE(model.tabAt(0), second);
    QCOMPARE(model.currentTab(), second);
    model.moveTab(0, 1);
    QCOMPARE(model.tabAt(0), second);
    model.closeTab(0);
    model.closePane(second->currentSession());
    QCOMPARE(model.count(), 2);
    QVERIFY(model.setTabPinned(second, false));
    QVERIFY(model.sortTabs(QStringLiteral("title")));
    QCOMPARE(model.tabAt(0), first);
    QCOMPARE(model.currentTab(), second);
    QTRY_COMPARE(first->currentSession()->state(), Session::State::Running);
    QTRY_COMPARE(second->currentSession()->state(), Session::State::Running);
    first->currentSession()->setPrivatePane(true);
    model.closeTab(0);
    QCOMPARE(model.count(), 1);
    QVERIFY(model.closedTabs().isEmpty());
    QVERIFY(model.launchTab({.directory = directory.path()}));
    auto *third = model.currentTab();
    third->setCustomTitle(QStringLiteral("Reopen me"));
    QVERIFY(model.setTabGroup(third, QStringLiteral("Ops")));
    QTRY_COMPARE(third->currentSession()->state(), Session::State::Running);
    model.closeTab(model.indexOfTab(third));
    QCOMPARE(model.count(), 1);
    QCOMPARE(model.closedTabs().size(), 1);
    const auto id = model.closedTabs().first().toMap().value(QStringLiteral("id")).toString();
    QVERIFY(!model.reopenClosedTab(QStringLiteral("invalid")));
    QVERIFY(model.reopenClosedTab(id));
    QCOMPARE(model.count(), 2);
    QCOMPARE(model.currentTab()->customTitle(), QStringLiteral("Reopen me"));
    QCOMPARE(model.currentTab()->group(), QStringLiteral("Ops"));
    QVERIFY(model.closedTabs().isEmpty());
    QCOMPARE(model.currentSession()->currentPresetName(), TerminalPresets::builtinPresetName());
    model.closeAll(true);
}

void TabModelTest::paneLookupUsesStableIdentity()
{
    TerminalSettings settings;
    settings.setDefaultPreset(m_shellPreset);
    TerminalPresets presets{&settings};
    TabModel model{&settings, &presets};
    QVERIFY(model.launchTab({.directory = QDir::tempPath()}));
    auto *first = model.currentSession();
    const auto id = first->id().toString(QUuid::WithoutBraces);
    QVERIFY(model.launchTab({.directory = QDir::tempPath()}));
    QVERIFY(model.currentSession() != first);
    QCOMPARE(model.paneEntries().size(), 2);
    model.moveTab(0, 1);
    QVERIFY(model.activatePaneId(id));
    QCOMPARE(model.currentSession(), first);
    QVERIFY(!model.activatePaneId(QStringLiteral("invalid")));
    QCOMPARE(model.currentSession(), first);
}

void TabModelTest::desktopWallpaperRequirementTracksPresets()
{
    TerminalSettings settings;
    settings.setDefaultPreset(m_shellPreset);
    TerminalPresets presets{&settings};
    TabModel model{&settings, &presets};
    const TerminalBackgroundImage wallpaper{QStringLiteral("desktopWallpaper")};
    QVERIFY(presets.savePreset(QStringLiteral("Wallpaper"),
                               {.command = {QStringLiteral("/bin/sh"), QStringLiteral("-i")}},
                               false,
                               {}, {}, 0, -1, {}, {}, {}, {}, {}, 0, {}, {}, -1, {}, {}, wallpaper));
    QVERIFY(model.launchTab({.directory = QDir::tempPath()}, QStringLiteral("Wallpaper")));
    QTRY_VERIFY(model.desktopWallpaperRequired());
    auto *wallpaperSession = model.currentSession();
    QVERIFY(model.currentSession()->presetBackgroundImageUsesDesktopWallpaper());
    QVERIFY(!model.currentSession()->presetUnfocusedBackgroundImageUsesDesktopWallpaper());

    QSignalSpy changed{&model, &TabModel::desktopWallpaperRequiredChanged};
    model.currentSession()->setCurrentPreset(QStringLiteral("Test shell"));
    QTRY_VERIFY(!model.desktopWallpaperRequired());
    QVERIFY(!changed.isEmpty());

    model.currentSession()->setCurrentPreset(QStringLiteral("Wallpaper"));
    QTRY_VERIFY(model.desktopWallpaperRequired());
    settings.setConfirmCloseRunning(false);
    QVERIFY(model.splitPane(Qt::RightEdge));
    model.currentSession()->setCurrentPreset(QStringLiteral("Test shell"));
    QTRY_VERIFY(model.desktopWallpaperRequired());
    model.closePane(wallpaperSession);
    QTRY_VERIFY(!model.desktopWallpaperRequired());
    model.closeAll(true);
    QVERIFY(!model.desktopWallpaperRequired());
}

void TabModelTest::holdsExitedSession()
{
    TerminalSettings settings;
    settings.setDefaultPreset(m_shellPreset);
    TerminalPresets presets{&settings};
    TabModel model{&settings, &presets};

    QSignalSpy closed{&model, &TabModel::allClosed};
    model.launchTab({.command = QStringList{QStringLiteral("/bin/sh"), QStringLiteral("-c"), QStringLiteral("printf 'completed\\n'; read -r ack; exit 9")},
                     .directory = QDir::tempPath()},
                    {},
                    true);
    QSignalSpy exited{model.currentSession(), &TerminalSession::exited};
    QTRY_VERIFY(model.currentSession()->historyText().contains(QStringLiteral("completed")));
    QVERIFY(model.currentSession()->sendInput(QStringLiteral("\x04")));
    QTRY_COMPARE_WITH_TIMEOUT(exited.size(), 1, 5000);
    QCOMPARE(exited.first().first().toInt(), 9);
    QCOMPARE(model.count(), 1);
    QVERIFY(!model.currentSession()->isActive());
    QVERIFY(model.currentSession()->historyText().contains(QStringLiteral("completed")));
    QCOMPARE(closed.size(), 0);
    model.closeAll(true);
    QCOMPARE(closed.size(), 1);
}

// Removing a tab preserves the active session through the resulting index changes.
void TabModelTest::keepsActiveTabWhenRemovingAnother()
{
    TerminalSettings settings;
    settings.setDefaultPreset(m_shellPreset);
    TerminalPresets presets{&settings};
    TabModel model{&settings, &presets};
    QAbstractItemModelTester tester{&model, QAbstractItemModelTester::FailureReportingMode::QtTest};
    model.newTab();
    model.newTab();
    QPointer<TerminalSession> middle = model.currentSession();
    model.newTab();
    QPointer<TerminalSession> last = model.currentSession();
    QCOMPARE(model.currentIndex(), 2);
    model.setCurrentIndex(1);
    model.closeTab(0);
    QCOMPARE(model.count(), 2);
    QCOMPARE(model.currentIndex(), 0);
    QCOMPARE(model.currentSession(), middle.data());
    model.closeTab(0);
    QCOMPARE(model.currentIndex(), 0);
    QCOMPARE(model.currentSession(), last.data());
    model.closeAll(true);
    QCOMPARE(model.count(), 0);
    QCOMPARE(model.currentIndex(), -1);
    QVERIFY(!model.currentSession());
}

// Closing a tab or window with foreground work requests confirmation before stopping its process.
void TabModelTest::confirmsForegroundWork()
{
    TerminalSettings settings;
    settings.setDefaultPreset(m_shellPreset);
    TerminalPresets presets{&settings};
    settings.setConfirmCloseRunning(true);
    TabModel model{&settings, &presets};

    QSignalSpy confirmation{&model, &TabModel::closeConfirmationRequested};
    QSignalSpy closed{&model, &TabModel::allClosed};
    model.launchTab({.command = QStringList{QStringLiteral("/bin/sh"), QStringLiteral("-i")}, .directory = QDir::tempPath()}, {}, false);
    auto *session = model.currentSession();
    QTRY_COMPARE_WITH_TIMEOUT(session->state(), Session::State::Running, 5000);
    QVERIFY(session->send("sleep 30\n"));
    QTRY_VERIFY_WITH_TIMEOUT(session->foregroundCommandName() == QLatin1String("sleep"), 5000);
    model.closeTab(0);
    QTRY_COMPARE(confirmation.size(), 1);
    QCOMPARE(confirmation.first().at(1).value<TabModel::CloseScope>(), TabModel::CloseScope::Tab);
    QCOMPARE(model.count(), 1);
    model.closeAll();
    QTRY_COMPARE(confirmation.size(), 2);
    QCOMPARE(confirmation.last().at(1).value<TabModel::CloseScope>(), TabModel::CloseScope::Window);
    QCOMPARE(model.count(), 1);
    model.closeAll(true);
    QTRY_COMPARE_WITH_TIMEOUT(closed.size(), 1, 5000);
}

// Closing a window with several tabs requests one explicit confirmation and can disable that prompt.
void TabModelTest::confirmsMultipleTabsBeforeClosingWindow()
{
    TerminalSettings settings;
    settings.setDefaultPreset(m_shellPreset);
    settings.setConfirmCloseRunning(false);
    settings.setConfirmCloseAllTabs(true);
    TerminalPresets presets{&settings};
    TabModel model{&settings, &presets};
    model.newTab();
    model.newTab();

    QSignalSpy confirmation{&model, &TabModel::closeConfirmationRequested};
    QSignalSpy closed{&model, &TabModel::allClosed};
    model.closeAll();
    QCOMPARE(confirmation.size(), 1);
    QCOMPARE(confirmation.constLast().at(1).value<TabModel::CloseScope>(), TabModel::CloseScope::Window);
    QVERIFY(confirmation.constLast().at(3).toBool());
    QCOMPARE(model.count(), 2);
    const auto cancelledRequest = confirmation.constLast().constFirst().toULongLong();
    model.cancelClose(cancelledRequest);
    QCOMPARE(model.count(), 2);

    model.closeAll();
    QTRY_COMPARE(confirmation.size(), 2);
    QVERIFY(confirmation.constLast().at(3).toBool());
    model.confirmClose(confirmation.constLast().constFirst().toULongLong(), true);
    QVERIFY(!settings.confirmCloseAllTabs());
    QTRY_COMPARE_WITH_TIMEOUT(closed.size(), 1, 5000);
    QCOMPARE(model.count(), 0);
}

// Batch close actions preserve the active and pinned tabs and ask once for the captured target set.
void TabModelTest::closesOtherAndFollowingTabsPreservingPins()
{
    TerminalSettings settings;
    settings.setDefaultPreset(m_shellPreset);
    settings.setConfirmCloseRunning(false);
    settings.setConfirmCloseAllTabs(true);
    TerminalPresets presets{&settings};
    TabModel model{&settings, &presets};
    for (int index = 0; index < 6; ++index)
        model.newTab();

    model.setCurrentIndex(3);
    QPointer<TerminalTab> active = model.currentTab();
    QPointer<TerminalTab> pinnedBefore = model.tabAt(0);
    QPointer<TerminalTab> pinnedAfter = model.tabAt(5);
    QVERIFY(model.setTabPinned(pinnedBefore, true));
    QVERIFY(model.setTabPinned(pinnedAfter, true));

    QSignalSpy confirmation{&model, &TabModel::closeConfirmationRequested};
    model.closeOtherTabs();
    QCOMPARE(confirmation.size(), 1);
    QCOMPARE(confirmation.constLast().at(1).value<TabModel::CloseScope>(), TabModel::CloseScope::Tabs);
    QCOMPARE(model.count(), 6);
    model.confirmClose(confirmation.constLast().constFirst().toULongLong());
    QTRY_COMPARE_WITH_TIMEOUT(model.count(), 3, 5000);
    QCOMPARE(model.currentTab(), active.data());
    QVERIFY(pinnedBefore && pinnedBefore->pinned());
    QVERIFY(pinnedAfter && pinnedAfter->pinned());

    model.newTab();
    model.newTab();
    model.setCurrentIndex(model.indexOfTab(active));
    model.closeTabsAfter();
    QCOMPARE(confirmation.size(), 2);
    QCOMPARE(confirmation.constLast().at(1).value<TabModel::CloseScope>(), TabModel::CloseScope::Tabs);
    QCOMPARE(model.count(), 5);
    model.confirmClose(confirmation.constLast().constFirst().toULongLong());
    QTRY_COMPARE_WITH_TIMEOUT(model.count(), 3, 5000);
    QCOMPARE(model.currentTab(), active.data());
    QVERIFY(pinnedBefore && pinnedBefore->pinned());
    QVERIFY(pinnedAfter && pinnedAfter->pinned());
    model.closeAll(true);
}

// Direct commands require close confirmation and idle shells close immediately.
void TabModelTest::confirmsDirectCommandAndClosesIdleShell()
{
    TerminalSettings settings;
    settings.setDefaultPreset(m_shellPreset);
    TerminalPresets presets{&settings};
    settings.setConfirmCloseRunning(true);
    TabModel model{&settings, &presets};

    QSignalSpy confirmation{&model, &TabModel::closeConfirmationRequested};
    QSignalSpy closed{&model, &TabModel::allClosed};
    model.launchTab({.command = QStringList{QStringLiteral("sleep"), QStringLiteral("30")}, .directory = QDir::tempPath()}, {}, false);
    QTRY_VERIFY_WITH_TIMEOUT(model.currentSession()->foregroundCommandName() == QLatin1String("sleep"), 5000);
    model.closeTab(0);
    QTRY_COMPARE(confirmation.size(), 1);
    QCOMPARE(model.count(), 1);
    model.confirmClose(confirmation.constLast().constFirst().toULongLong());
    QTRY_COMPARE_WITH_TIMEOUT(closed.size(), 1, 5000);

    model.newTab();
    auto *shell = model.currentSession();
    QTRY_COMPARE_WITH_TIMEOUT(shell->state(), Session::State::Running, 5000);
    QVERIFY(shell->send("printf 'READY%s\\n' '-idle'\n"));
    QTRY_VERIFY_WITH_TIMEOUT(shell->historyText().contains(QStringLiteral("READY-idle")), 5000);
    QTRY_VERIFY(!shell->isBusy());
    model.closeTab(0);
    QTRY_COMPARE_WITH_TIMEOUT(closed.size(), 2, 5000);
    QCOMPARE(confirmation.size(), 1);
}

// A failed launch leaves its tab available for inspection until explicitly closed.
void TabModelTest::preservesLaunchErrors()
{
    QTemporaryDir directory{QDir{QDir::tempPath()}.canonicalPath() + QStringLiteral("/sessionmodeltest-XXXXXX")};
    QVERIFY(directory.isValid());
    TerminalSettings settings;
    settings.setDefaultPreset(m_shellPreset);
    TerminalPresets presets{&settings};
    TabModel model{&settings, &presets};

    QSignalSpy closed{&model, &TabModel::allClosed};
    model.launchTab({.command = QStringList{directory.filePath(QStringLiteral("missing-program"))}, .directory = QDir::tempPath()}, {}, false);
    QTRY_VERIFY_WITH_TIMEOUT(!model.currentSession()->errorString().isEmpty(), 5000);
    QCOMPARE(model.count(), 1);
    QVERIFY(!model.currentSession()->isActive());
    QCOMPARE(closed.size(), 0);
    model.closeAll(true);
    QCOMPARE(closed.size(), 1);
}

void TabModelTest::preservesCrashedSession_data()
{
    QTest::addColumn<QString>("signal");
    QTest::newRow("abort") << QStringLiteral("ABRT");
    QTest::newRow("kill") << QStringLiteral("KILL");
}

// A crashed process leaves its tab and output available until explicitly closed.
void TabModelTest::preservesCrashedSession()
{
    QFETCH(QString, signal);
    TerminalSettings settings;
    TerminalPresets presets{&settings};
    TabModel model{&settings, &presets};
    QSignalSpy closed{&model, &TabModel::allClosed};
    QSignalSpy confirmation{&model, &TabModel::closeConfirmationRequested};
    model.launchTab({.command = QStringList{QStringLiteral("/bin/sh"),
                                            QStringLiteral("-c"),
                                            QStringLiteral("ulimit -c 0; printf 'final-output\\n'; read -r ack; kill -%1 $$").arg(signal)},
                     .directory = QDir::tempPath()},
                    {},
                    false);
    const QPointer<TerminalSession> session{model.currentSession()};
    // Receive the output before the child revokes its FreeBSD controlling TTY.
    QTRY_VERIFY(session && session->historyText().contains(QStringLiteral("final-output")));
    QSignalSpy exited{session, &Session::exited};
    QVERIFY(session->sendInput(QStringLiteral("\n")));
    QTRY_COMPARE(exited.size(), 1);
    QVERIFY(session);
    QCOMPARE(session->state(), Session::State::Failed);
    QCOMPARE(model.count(), 1);
    QCOMPARE(model.currentSession(), session);
    QVERIFY(!session->errorString().isEmpty());
    QCOMPARE(session->iconName(), QStringLiteral("dialog-error"));
    QVERIFY(session->historyText().contains(QStringLiteral("final-output")));
    QCOMPARE(closed.size(), 0);
    model.closeTab(0);
    QTRY_COMPARE(closed.size(), 1);
    QCOMPARE(model.count(), 0);
    QCOMPARE(confirmation.size(), 0);
}

void TabModelTest::removesNaturallyExitedSession_data()
{
    QTest::addColumn<int>("exitCode");
    QTest::newRow("success") << 0;
    QTest::newRow("failure") << 1;
    QTest::newRow("exit-134") << 134;
    QTest::newRow("exit-137") << 137;
}

// Normal process exits close their tabs regardless of the exit code.
void TabModelTest::removesNaturallyExitedSession()
{
    QFETCH(int, exitCode);
    TerminalSettings settings;
    settings.setDefaultPreset(m_shellPreset);
    TerminalPresets presets{&settings};
    TabModel model{&settings, &presets};

    QSignalSpy closed{&model, &TabModel::allClosed};
    model.launchTab(
        {.command = QStringList{QStringLiteral("/bin/sh"), QStringLiteral("-c"), QStringLiteral("exit %1").arg(exitCode)}, .directory = QDir::tempPath()},
        {},
        false);
    QTRY_COMPARE_WITH_TIMEOUT(closed.size(), 1, 5000);
    QCOMPARE(model.count(), 0);
    QCOMPARE(model.currentIndex(), -1);
    QVERIFY(!model.currentSession());
}

// A new session starts in the directory reported by the active shell.
void TabModelTest::inheritsWorkingDirectory()
{
    QTemporaryDir directory{QDir{QDir::tempPath()}.canonicalPath() + QStringLiteral("/sessionmodeltest-XXXXXX")};
    QVERIFY(directory.isValid());
    TerminalSettings settings;
    settings.setDefaultPreset(m_shellPreset);
    TerminalPresets presets{&settings};
    TabModel model{&settings, &presets};

    model.launchTab({.command = QStringList{QStringLiteral("/bin/sh"), QStringLiteral("-i")}, .directory = QDir::tempPath()}, {}, false);
    auto *first = model.currentSession();
    QTRY_COMPARE_WITH_TIMEOUT(first->state(), Session::State::Running, 5000);
    QVERIFY(first->send(QStringLiteral("cd %1\n").arg(KShell::quoteArg(directory.path())).toUtf8()));
    QTRY_COMPARE_WITH_TIMEOUT(first->workingDirectory(), directory.path(), 5000);
    model.newTab();
    auto *second = model.currentSession();
    QVERIFY(second != first);
    QTRY_COMPARE_WITH_TIMEOUT(second->state(), Session::State::Running, 5000);
    QTRY_COMPARE_WITH_TIMEOUT(second->workingDirectory(), directory.path(), 5000);
    QVERIFY(model.splitPane(Qt::RightEdge));
    auto *third = model.currentSession();
    QVERIFY(third != second);
    QTRY_COMPARE_WITH_TIMEOUT(third->state(), Session::State::Running, 5000);
    QTRY_COMPARE_WITH_TIMEOUT(third->workingDirectory(), directory.path(), 5000);
    QSignalSpy closed{&model, &TabModel::allClosed};
    model.closeAll(true);
    QTRY_COMPARE_WITH_TIMEOUT(closed.size(), 1, 5000);
}

// Reordering tabs preserves the active session and the identity of the last-used tab.
void TabModelTest::moveAndLastUsedPreserveIdentity()
{
    TerminalSettings settings;
    settings.setDefaultPreset(m_shellPreset);
    TerminalPresets presets{&settings};
    TabModel model{&settings, &presets};
    QAbstractItemModelTester tester{&model, QAbstractItemModelTester::FailureReportingMode::QtTest};
    model.newTab();
    auto *first = model.currentSession();
    model.newTab();
    auto *second = model.currentSession();
    model.newTab();
    auto *third = model.currentSession();
    model.setCurrentIndex(0);
    model.moveTab(0, 2);
    QCOMPARE(model.currentSession(), first);
    QCOMPARE(model.currentIndex(), 2);
    QCOMPARE(model.indexOf(second), 0);
    QCOMPARE(model.indexOf(third), 1);
    model.activateLastUsed();
    QCOMPARE(model.currentSession(), third);
    model.activateLastUsed();
    QCOMPARE(model.currentSession(), first);
    model.moveTab(2, 0);
    QCOMPARE(model.currentSession(), first);
    QCOMPARE(model.currentIndex(), 0);
    model.closeAll(true);
}

void TabModelTest::closesMixedPaneStates_data()
{
    QTest::addColumn<bool>("runningSibling");
    QTest::newRow("dormant-and-starting") << false;
    QTest::newRow("dormant-running-and-starting") << true;
}

// Closing a tab signals once.
void TabModelTest::closesMixedPaneStates()
{
    QFETCH(bool, runningSibling);
    TerminalSettings settings;
    settings.setDefaultPreset(m_shellPreset);
    settings.setConfirmCloseRunning(false);
    TerminalPresets presets{&settings};
    bool closedWhileStarting{false};
    TabModel model{&settings, &presets};
    QSignalSpy closed{&model, &TabModel::allClosed};
    QPointer<TerminalSession> dormant{new TerminalSession{&settings, &presets}};
    model.adoptSession(dormant);
    QPointer<TerminalSession> running;

    if (runningSibling) {
        QVERIFY(model.splitPane(Qt::RightEdge));
        running = model.currentSession();
        QTRY_COMPARE_WITH_TIMEOUT(running->state(), Session::State::Running, 5000);
        QVERIFY(running->send("printf 'READY%s\\n' '-mixed'; exec sleep 30\n"));
        QTRY_VERIFY_WITH_TIMEOUT(running->historyText().contains(QStringLiteral("READY-mixed")), 5000);
    }

    QVERIFY(model.splitPane(Qt::RightEdge));
    QPointer<TerminalSession> starting{model.currentSession()};
    connect(starting, &Session::stateChanged, &model, [&model, starting, &closedWhileStarting] {
        if (starting->state() == Session::State::Starting) {
            closedWhileStarting = true;
            model.closeAll(true);
        }
    });
    QTRY_COMPARE_WITH_TIMEOUT(closed.size(), 1, 5000);
    QVERIFY(closedWhileStarting);
    QCOMPARE(model.count(), 0);
    QTRY_VERIFY(dormant.isNull());
    QTRY_VERIFY(starting.isNull());
    QTRY_VERIFY(running.isNull());
    QCOMPARE(closed.size(), 1);
}

// Closing a split tab checks all panes and keeps processes running when cancelled.
void TabModelTest::confirmsAllPanesInTab()
{
    TerminalSettings settings;
    settings.setDefaultPreset(m_shellPreset);
    settings.setConfirmCloseRunning(true);
    TerminalPresets presets{&settings};
    TabModel model{&settings, &presets};
    model.newTab();
    auto *idle = model.currentSession();
    QTRY_COMPARE_WITH_TIMEOUT(idle->state(), Session::State::Running, 5000);
    QVERIFY(model.splitPane(Qt::RightEdge));
    auto *busy = model.currentSession();
    QTRY_COMPARE_WITH_TIMEOUT(busy->state(), Session::State::Running, 5000);
    QVERIFY(busy->send("sleep 30\n"));
    QTRY_COMPARE_WITH_TIMEOUT(busy->foregroundCommandName(), QStringLiteral("sleep"), 5000);
    model.activateSession(idle);
    QSignalSpy confirmation{&model, &TabModel::closeConfirmationRequested};
    QSignalSpy closed{&model, &TabModel::allClosed};
    model.closeTab(0);
    QTRY_COMPARE(confirmation.size(), 1);
    QCOMPARE(confirmation.constLast().at(1).value<TabModel::CloseScope>(), TabModel::CloseScope::Tab);
    const auto requestId = confirmation.constLast().constFirst().toULongLong();
    model.cancelClose(requestId);
    model.confirmClose(requestId);
    QCOMPARE(model.currentTab()->paneCount(), 2);
    QCOMPARE(model.currentSession(), idle);
    QVERIFY(idle->isActive());
    QVERIFY(busy->isActive());
    QCOMPARE(closed.size(), 0);
    model.closeAll(true);
    QTRY_COMPARE_WITH_TIMEOUT(closed.size(), 1, 5000);
}

// Closing a pane waits for its process and keeps the neighboring pane running.
void TabModelTest::closingPaneKeepsSiblingRunning()
{
    TerminalSettings settings;
    settings.setDefaultPreset(m_shellPreset);
    settings.setConfirmCloseRunning(false);
    TerminalPresets presets{&settings};
    TabModel model{&settings, &presets};
    model.newTab();
    QPointer<TerminalSession> closing{model.currentSession()};
    QTRY_COMPARE_WITH_TIMEOUT(closing->state(), Session::State::Running, 5000);
    QVERIFY(closing->send("trap '' HUP TERM; printf 'READY%s\\n' '-leaf'; exec sleep 30\n"));
    QTRY_VERIFY_WITH_TIMEOUT(closing->historyText().contains(QStringLiteral("READY-leaf")), 5000);
    QVERIFY(model.splitPane(Qt::RightEdge));
    QPointer<TerminalSession> sibling{model.currentSession()};
    QTRY_COMPARE_WITH_TIMEOUT(sibling->state(), Session::State::Running, 5000);
    QSignalSpy closed{&model, &TabModel::allClosed};
    model.closePane(closing);
    QCOMPARE(model.count(), 1);
    QCOMPARE(model.currentTab()->paneCount(), 1);
    QCOMPARE(model.currentSession(), sibling.data());
    QVERIFY(closing);
    QCOMPARE(closing->state(), Session::State::Closing);
    QTRY_VERIFY_WITH_TIMEOUT(closing.isNull(), 5000);
    QVERIFY(sibling->isActive());
    QCOMPARE(closed.size(), 0);
    model.closeAll(true);
    QTRY_COMPARE_WITH_TIMEOUT(closed.size(), 1, 5000);
    QTRY_VERIFY(sibling.isNull());
}

// Moving a pane to another window retains its process and later exit ownership.
void TabModelTest::transfersRunningPane()
{
    TerminalSettings settings;
    settings.setDefaultPreset(m_shellPreset);
    settings.setConfirmCloseRunning(false);
    TerminalPresets presets{&settings};
    TabModel source{&settings, &presets};
    TabModel destination{&settings, &presets};
    source.newTab();
    destination.newTab();
    QPointer<TerminalSession> moved{source.currentSession()};
    auto *other = destination.currentSession();
    QTRY_COMPARE_WITH_TIMEOUT(moved->state(), Session::State::Running, 5000);
    QTRY_COMPARE_WITH_TIMEOUT(other->state(), Session::State::Running, 5000);
    const auto processId = moved->processId();
    QSignalSpy sourceClosed{&source, &TabModel::allClosed};
    QSignalSpy destinationClosed{&destination, &TabModel::allClosed};
    std::unique_ptr<PaneNode> pane{source.takePane(moved)};
    QVERIFY(destination.adoptPane(pane.get(), other, Qt::BottomEdge));
    QCOMPARE(destination.currentTab()->paneForSession(moved), pane.release());
    QCOMPARE(source.count(), 0);
    QCOMPARE(sourceClosed.size(), 1);
    QCOMPARE(destination.count(), 1);
    QCOMPARE(destination.currentTab()->paneCount(), 2);
    QCOMPARE(destination.currentSession(), moved.data());
    QCOMPARE(moved->processId(), processId);
    QVERIFY(moved->send("printf 'READY%s\\n' '-transferred'\n"));
    QTRY_VERIFY_WITH_TIMEOUT(moved->historyText().contains(QStringLiteral("READY-transferred")), 5000);
    QVERIFY(moved->send("exit\n"));
    QTRY_VERIFY_WITH_TIMEOUT(moved.isNull(), 5000);
    QCOMPARE(destination.currentTab()->paneCount(), 1);
    QCOMPARE(destination.currentSession(), other);
    QCOMPARE(sourceClosed.size(), 1);
    QCOMPARE(destinationClosed.size(), 0);
    destination.closeAll(true);
    QTRY_COMPARE_WITH_TIMEOUT(destinationClosed.size(), 1, 5000);
}

int main(int argc, char **argv)
{
    const bool crashRecoveryChild = argc >= 4 && QString::fromLocal8Bit(argv[1]) == QLatin1String("--write-crash-workspace");
    QTemporaryDir configuration{QDir{QDir::tempPath()}.canonicalPath() + QStringLiteral("/sessionmodeltest-XXXXXX")};

    if (!configuration.isValid()) {
        return 1;
    }

    // Optional shared settings directory for the three-process keychain restart fixture only.
    QString configPath=crashRecoveryChild ? qEnvironmentVariable("XDG_CONFIG_HOME") : configuration.path();
    if(crashRecoveryChild && (configPath.isEmpty() || !QFileInfo(configPath).isDir() || QFileInfo(configPath).isSymLink()))return 1;
    if(qEnvironmentVariableIsSet("KWI_QUALIFY_KEYCHAIN")&&qEnvironmentVariableIsSet("KWI_REMEMBERED_STAGE")){
        const QFileInfo fixture(qEnvironmentVariable("KWI_TEST_ACCOUNT_CONFIG"));
        if(!fixture.isAbsolute()||!fixture.isDir()||fixture.isSymLink())return 1;
        configPath=fixture.canonicalFilePath();
    }
    qputenv("XDG_CONFIG_HOME", QFile::encodeName(configPath));
    if(!crashRecoveryChild)qputenv("XDG_DATA_HOME", QFile::encodeName(QDir(configPath).filePath(QStringLiteral("data"))));
    qputenv("SHELL", "/bin/sh");
    QGuiApplication application{argc, argv};
    // Match the production application's nonempty organization domain. Qt
    // can use an anonymous fallback file with AccessError when both names
    // are missing, even when a read after write happens to succeed.
    QCoreApplication::setOrganizationDomain(QStringLiteral("snapetech_org.github.io"));
    KLocalizedString::setApplicationDomain("kwi");
    if (crashRecoveryChild) {
        TerminalSettings settings;
        TerminalPresets presets{&settings};
        const auto preset = QString::fromLocal8Bit(argv[2]);
        settings.setDefaultPreset(preset);
        TabModel model{&settings, &presets};
        if (!model.launchTab({.directory = QString::fromLocal8Bit(argv[3])})) return 2;
        auto *session = model.currentSession();
        QTimer::singleShot(700, session, [session] {
            if (session) session->sendInput(QStringLiteral("printf 'RECOVERY_COMMAND_SENTINEL\\n'\n"));
        });
        QTimer::singleShot(3000, &application, [] { std::_Exit(0); });
        return application.exec();
    }
    TabModelTest test;

    return QTest::qExec(&test, argc, argv);
}

#include "sessionmodeltest.moc"
