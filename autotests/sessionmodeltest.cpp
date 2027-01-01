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
#include "SshProxyHelper.h"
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
#include <QDBusConnection>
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
#include <QTcpServer>
#include <QTcpSocket>
#include <QScopeGuard>
#include <QSettings>
#include <QSslConfiguration>
#include <QSslCertificate>
#include <QNetworkProxy>
#include <QStringList>
#include <QStringLiteral>
#include <QTemporaryDir>
#include <QTemporaryFile>
#include <QTest>
#include <QTimer>
#include <cstdlib>
#include <memory>
#include <algorithm>
#include <limits>
#include <cstring>
#include <signal.h>

using namespace Kwi;

class FakeIdleInhibitService : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.ScreenSaver")

public:
    int inhibitCount{};
    QList<quint32> releasedCookies;
    QString lastReason;

public Q_SLOTS:
    quint32 Inhibit(const QString &, const QString &reason)
    {
        ++inhibitCount;
        lastReason = reason;
        return quint32(inhibitCount - 1);
    }

    void UnInhibit(quint32 cookie)
    {
        releasedCookies.append(cookie);
    }
};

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
    void tabOrganizationAndSafeReopen();
    void tabContextActions();
    void managedTunnelLifecycle();
    void remoteFileUrlAndQueuePolicy();
    void commandTimelineSemantics();
    void commandCompletionAttention();
    void remoteSystemSnapshotPolicy();
    void liveRemoteWorkflows();
    void sshAgentPolicy();
    void credentialVaultPolicy();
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
    void sshProxyHttpHandshake();
    void sshProxySocksHandshake();
    void sixelPreferenceAppliesToExistingSessions();
    void presetApplicationTitlePolicyAppliesToLiveSessions();
    void presetMouseReportingPoliciesApplyToLiveSessions();
    void presetAlternateScrollPoliciesApplyToLiveSessions();
    void presetTerminalInteractionPoliciesApplyToLiveSessions();
    void workspaceReviewAndRestore();
    void workspaceCrashRecovery();
    void crossPaneSearchAndOneShotWatch();
    void privilegeInputPolicy();
    void groupInputPreflight();
    void groupInputSubmit();
    void groupCommandHistory();
    void savedInputRecipientSets();
    void inputRecipientSetPortableFiles();
    void inputRecipientTargetScopes();
    void liveInputBroadcast();
    void recordingPrivacyAndReplay();
    void marksAndExitWatch();
    void reportPromptRegexCreatesSemanticBoundary();
    void outputRulePrivacyAndCooldown();
    void inputBuffering();
    void outputWatchInjectedData();
    void outputWatchRunCommand();
    void outputWatchNamedMarks();
    void outputWatchInteractiveAppSetting();
    void outputWatchCommandTimelineSettings();
    void outputWatchIdleSleepInhibition();
    void outputWatchNotificationProfileSettings();
    void workflowImportReview();
    void workgroupLifecycle();
    void workgroupLeaderOnlyExitOutputWatch();
    void workgroupToolbarItemsPersistPerSession();
    void workgroupUsageOutputParsing();
    void workgroupDiffWaitsForChanges();
    void workgroupGitNavigatorAndFileCommand();
    void workgroupAutomaticReviewStartsOnIdle();
    void workgroupClippingsShareAndAutoSendOnce();
    void workgroupCodeReviewPromptIsShellQuoted();
    void runbookExecutionRecovery();
    void runbookGraphRollback();
    void runbookParametersAndParallel();
    void localSystemSnapshot();
    void localFileReviewAndConflict();
    void keepsActiveTabWhenRemovingAnother();

    void confirmsForegroundWork();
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
    const auto initialEntry=files.first().toMap();
    const auto id = initialEntry.value(QStringLiteral("id")).toString();
    QVERIFY(!initialEntry.value(QStringLiteral("bookmarked")).toBool());
    QVERIFY(initialEntry.value(QStringLiteral("note")).toString().isEmpty());
    const auto initialMetadataRevision=initialEntry.value(QStringLiteral("metadataRevision")).toString();
    QCOMPARE(initialMetadataRevision.size(),64);
    RecordingStore::Recording data;
    QVERIFY(RecordingStore::read(id, data));
    QByteArray bytes;
    for (const auto &event : data.events) {
        bytes += event.output;
    }
    QVERIFY(bytes.contains("BEFORE_PAUSE"));
    QVERIFY(bytes.contains("AFTER_RESUME"));
    QVERIFY(!bytes.contains("NOT_RECORDED"));
    RecordingPlayback player;
    QVERIFY(player.updateMetadata(id,QStringLiteral("Follow up with the remote operator."),true,initialMetadataRevision));
    QVERIFY(!player.updateMetadata(id,QStringLiteral("Stale note must not replace the saved note."),false,initialMetadataRevision));
    const auto updatedEntries=player.entries();
    const auto updatedIt=std::find_if(updatedEntries.cbegin(),updatedEntries.cend(),[&id](const QVariant &entry){
        return entry.toMap().value(QStringLiteral("id")).toString()==id;
    });
    QVERIFY(updatedIt!=updatedEntries.cend());
    const auto updatedEntry=updatedIt->toMap();
    QVERIFY(updatedEntry.value(QStringLiteral("bookmarked")).toBool());
    QCOMPARE(updatedEntry.value(QStringLiteral("note")).toString(),QStringLiteral("Follow up with the remote operator."));
    QVERIFY(updatedEntry.value(QStringLiteral("metadataRevision")).toString()!=initialMetadataRevision);
    QVERIFY(!player.updateMetadata(id,QString(1025,u'x'),true,updatedEntry.value(QStringLiteral("metadataRevision")).toString()));
    QVERIFY(RecordingStore::read(id,data));
    QVERIFY(data.bookmarked);
    QCOMPARE(data.note,QStringLiteral("Follow up with the remote operator."));
    QByteArray outputAfterMetadataEdit;
    for(const auto &event:data.events)outputAfterMetadataEdit+=event.output;
    QCOMPARE(outputAfterMetadataEdit,bytes);
    QVERIFY(!RecordingStore::read(QStringLiteral("../invalid"), data));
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
    QVERIFY(!castBytes.contains("Follow up with the remote operator."));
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
    QVERIFY(imported.note.isEmpty());
    QVERIFY(!imported.bookmarked);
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
    QVERIFY(!writer.start(QSize(80,24),false,2));
    QVERIFY(writer.start(QSize(80,24),true,2,QStringLiteral("ops.example.net")));
    QByteArray payload;
    for(int i=0;i<150;++i)payload.append(QByteArray(65536,char(i)));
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
        QCOMPARE(row.value(QStringLiteral("host")).toString(),QStringLiteral("ops.example.net"));
        QVERIFY(RecordingStore::read(row.value(QStringLiteral("id")).toString(),data));
        if(group.isEmpty())group=data.group;
        QCOMPARE(data.group,group);
        QCOMPARE(data.segment,segment);
        QCOMPARE(data.host,QStringLiteral("ops.example.net"));
        if(segment==1){
            QVERIFY(RecordingStore::updateMetadata(row.value(QStringLiteral("id")).toString(),QStringLiteral("release capture Straße"),true,
                                                   data.metadataRevision));
            QVERIFY(RecordingStore::read(row.value(QStringLiteral("id")).toString(),data));
            QCOMPARE(data.host,QStringLiteral("ops.example.net"));
            QCOMPARE(data.note,QStringLiteral("release capture Straße"));
            QVERIFY(data.bookmarked);
        }
        for(const auto &event:data.events)recovered[segment-1]+=event.output;
        ids[segment-1]=row.value(QStringLiteral("id")).toString();
    }
    QVERIFY(!group.isEmpty());
    QCOMPARE(recovered[0]+recovered[1],payload);
    const auto recordingEntries=RecordingStore::entries();
    const auto matchingRecordings=player.filterEntries(recordingEntries,QStringLiteral("OPS.EXAMPLE.NET   STRASSE"),
        QStringLiteral("Timestamped log"),QStringLiteral("Visual recording"));
    QCOMPARE(matchingRecordings.size(),1);
    QCOMPARE(matchingRecordings.first().toMap().value(QStringLiteral("id")).toString(),ids[0]);
    QCOMPARE(player.filterEntries(recordingEntries,QStringLiteral("ops.example.net timestamped"),
        QStringLiteral("Timestamped log"),QStringLiteral("Visual recording")).size(),2);
    QVERIFY(player.filterEntries(recordingEntries,QStringLiteral("ops.example.net missing-note"),
        QStringLiteral("Timestamped log"),QStringLiteral("Visual recording")).isEmpty());
    const auto combined=QUrl::fromLocalFile(logDir.filePath(QStringLiteral("combined.jsonl")));
    QVERIFY(!player.exportLogSegments({ids[1],ids[0]},combined,true));
    QVERIFY(!QFileInfo::exists(combined.toLocalFile()));
    QVERIFY(player.exportLogSegments({ids[0],ids[1]},combined,true));
    QFile combinedFile(combined.toLocalFile());
    QVERIFY(combinedFile.open(QIODevice::ReadOnly));
    const auto combinedHeader=combinedFile.readLine();
    QVERIFY(combinedHeader.contains("\"version\":2"));
    QVERIFY(combinedHeader.contains("\"segments\":2"));
    const auto combinedBytes=combinedHeader+combinedFile.readAll();
    QVERIFY(!combinedBytes.contains("ops.example.net"));
    QVERIFY(!combinedBytes.contains("release capture"));
    QVERIFY(!combinedBytes.contains("bookmarked"));
    QVERIFY(RecordingStore::remove(ids[0]));
    QVERIFY(RecordingStore::remove(ids[1]));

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
    QVERIFY(reviewed.value(QStringLiteral("crlf")).toBool());
    const auto copy = LocalFiles::saveCopy(path, QStringLiteral("saved.txt"), QStringLiteral("my draft\n"), true, true);
    QVERIFY(copy.value(QStringLiteral("ok")).toBool());
    for (const QString &bad : {QStringLiteral("sample.txt"), QStringLiteral("saved.txt"), QStringLiteral("../oops"),
                               QStringLiteral("/elsewhere"), QStringLiteral("folder/name"), QStringLiteral("..")}) {
        QVERIFY(!LocalFiles::saveCopy(path, bad, QStringLiteral("must not overwrite"), false, false).value(QStringLiteral("ok")).toBool());
    }
    QFile saved(dir.filePath(QStringLiteral("saved.txt")));
    QVERIFY(saved.open(QIODevice::ReadOnly));
    QCOMPARE(saved.readAll(), QByteArray("\xef\xbb\xbfmy draft\r\n"));
    saved.close();
    QVERIFY(!LocalFiles::saveCopy(path, QStringLiteral("large"), QString(LocalFiles::MaxPreviewBytes, QChar(0x00e9)), false, false)
                 .value(QStringLiteral("ok")).toBool());
    const auto updated = LocalFiles::preview(path);
    QCOMPARE(updated.value(QStringLiteral("text")).toString(), QStringLiteral("external"));
    QVERIFY(LocalFiles::save(path, updated.value(QStringLiteral("revision")).toString(), QStringLiteral("reviewed\n")).value(QStringLiteral("ok")).toBool());
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), QByteArray("reviewed\n"));
    file.close();
    const QString link = dir.filePath(QStringLiteral("link.txt"));
    QVERIFY(QFile::link(path, link));
    QVERIFY(!LocalFiles::preview(link).value(QStringLiteral("ok")).toBool());
    QVERIFY(!LocalFiles::saveCopy(path, QStringLiteral("link.txt"), QStringLiteral("overwrite"), false, false).value(QStringLiteral("ok")).toBool());
    QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    QCOMPARE(file.write("incomplete\xc3"), 11);
    file.close();
    QVERIFY(!LocalFiles::preview(path).value(QStringLiteral("ok")).toBool());
    QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    QCOMPARE(file.write(QByteArray("a\0b", 3)), 3);
    file.close();
    QVERIFY(!LocalFiles::preview(path).value(QStringLiteral("ok")).toBool());

    for (int i = 0; i < 5001; ++i) {
        QFile row(dir.filePath(QStringLiteral("page-%1").arg(i, 4, 10, QLatin1Char('0'))));
        QVERIFY(row.open(QIODevice::WriteOnly));
    }
    const auto first = LocalFiles::list(dir.path(), false, QStringLiteral("Page-"));
    QCOMPARE(first.value(QStringLiteral("total")).toInt(), 5001);
    QCOMPARE(first.value(QStringLiteral("entries")).toList().size(), 250);
    const auto next = LocalFiles::list(dir.path(), false, QStringLiteral("page-"), first.value(QStringLiteral("last")).toString());
    QCOMPARE(next.value(QStringLiteral("before")).toInt(), 250);
    const auto prev = LocalFiles::list(dir.path(), false, QStringLiteral("page-"), next.value(QStringLiteral("first")).toString(), true);
    QCOMPARE(prev.value(QStringLiteral("entries")), first.value(QStringLiteral("entries")));
    const auto filtered = LocalFiles::list(dir.path(), false, QStringLiteral("PAGE-5000"));
    QCOMPARE(filtered.value(QStringLiteral("entries")).toList().size(), 1);
    std::atomic_bool cancelled{true};
    QVERIFY(LocalFiles::list(dir.path(), false, {}, {}, false, &cancelled).isEmpty());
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

    const auto id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    const auto hostName = QStringLiteral("SSH group test ") + id;
    const auto rootGroup = QStringLiteral("Production-") + id;
    const auto childGroup = rootGroup + QStringLiteral("/Database");
    const auto hostUrl = QUrl::fromLocalFile(dir.filePath(QStringLiteral("hosts.json")));
    QFile rootIdentityFile(dir.filePath(QStringLiteral("root_identity")));
    QVERIFY(rootIdentityFile.open(QIODevice::WriteOnly));
    QVERIFY(rootIdentityFile.write("fixture root identity") > 0);
    rootIdentityFile.close();
    QFile hostIdentityFile(dir.filePath(QStringLiteral("host_identity")));
    QVERIFY(hostIdentityFile.open(QIODevice::WriteOnly));
    QVERIFY(hostIdentityFile.write("fixture host identity") > 0);
    hostIdentityFile.close();
    const auto rootIdentity = QFileInfo(rootIdentityFile.fileName()).canonicalFilePath();
    const auto hostIdentity = QFileInfo(hostIdentityFile.fileName()).canonicalFilePath();
    QCOMPARE(canonicalSshIdentityFilePath(rootIdentityFile.fileName()), rootIdentity);
    QVERIFY(canonicalSshIdentityFilePath(dir.filePath(QStringLiteral("missing_identity"))).isEmpty());
    QVERIFY(!saveSshHost(hostName, QStringLiteral("ops@db.example"), rootGroup + QStringLiteral("//Database"), {}));
    QVERIFY(!saveSshHost(hostName, QStringLiteral("ops@db.example"), childGroup,
        {QStringLiteral("critical"), QStringLiteral("CRITICAL")}));
    QVERIFY(saveSshGroupSettings(rootGroup, QStringLiteral("teamuser"), 2222, QStringLiteral("bastion.example"),
        QStringLiteral("LANG=en_US.UTF-8\nAPP_ENV=production\nREMOVE_ME=parent"), rootIdentity, false,
        QStringLiteral("http"), QStringLiteral("proxy.corp.example"), 8080));
    QVERIFY(saveSshGroupSettings(childGroup, {}, 2200, {}, QStringLiteral("APP_ENV=staging\n-REMOVE_ME"), {}, false,
        QStringLiteral("socks5"), QStringLiteral("socks.db.example"), 1080));
    QVERIFY(saveSshHost(hostName, QStringLiteral("ops@db.example"), childGroup,
        {QStringLiteral("critical"), QStringLiteral("on-call")}, QStringLiteral("dbadmin"), 2201, {},
        QStringLiteral("APP_ENV=host\nDB_ROLE=primary"), hostIdentity));
    const auto hostEntry = [&hostName] {
        for (const auto &candidate : entries(Kind::Hosts)) {
            const auto value = candidate.toMap();
            if (value.value(QStringLiteral("name")).toString() == hostName) return value;
        }
        return QVariantMap{};
    };
    auto host = hostEntry();
    QCOMPARE(host.value(QStringLiteral("name")).toString(), hostName);
    QCOMPARE(host.value(QStringLiteral("groupPath")).toString(), childGroup);
    QCOMPARE(host.value(QStringLiteral("tags")).toStringList(), QStringList({QStringLiteral("critical"), QStringLiteral("on-call")}));
    QCOMPARE(host.value(QStringLiteral("connectionUser")).toString(), QStringLiteral("ops"));
    QCOMPARE(host.value(QStringLiteral("connectionUserSource")).toString(), QStringLiteral("destination"));
    QCOMPARE(host.value(QStringLiteral("connectionPort")).toInt(), 2201);
    QCOMPARE(host.value(QStringLiteral("connectionPortSource")).toString(), QStringLiteral("host override"));
    QCOMPARE(host.value(QStringLiteral("connectionJumpHost")).toString(), QStringLiteral("bastion.example"));
    QCOMPARE(host.value(QStringLiteral("connectionJumpHostSource")).toString(), rootGroup);
    QCOMPARE(host.value(QStringLiteral("connectionIdentityFile")).toString(), hostIdentity);
    QCOMPARE(host.value(QStringLiteral("connectionIdentityFileSource")).toString(), QStringLiteral("host override"));
    QCOMPARE(host.value(QStringLiteral("connectionProxyType")).toString(), QStringLiteral("socks5"));
    QCOMPARE(host.value(QStringLiteral("connectionProxyHost")).toString(), QStringLiteral("socks.db.example"));
    QCOMPARE(host.value(QStringLiteral("connectionProxyPort")).toInt(), 1080);
    QCOMPARE(host.value(QStringLiteral("connectionProxySource")).toString(), childGroup);
    QVERIFY(saveSshHost(hostName, QStringLiteral("ops@db.example"), childGroup,
        {QStringLiteral("critical"), QStringLiteral("on-call")}, QStringLiteral("dbadmin"), 2201, {},
        QStringLiteral("APP_ENV=host\nDB_ROLE=primary"), hostIdentity, false,
        QStringLiteral("http"), QStringLiteral("proxy.host.example"), 3128));
    host = hostEntry();
    QCOMPARE(host.value(QStringLiteral("connectionProxyType")).toString(), QStringLiteral("http"));
    QCOMPARE(host.value(QStringLiteral("connectionProxyHost")).toString(), QStringLiteral("proxy.host.example"));
    QCOMPARE(host.value(QStringLiteral("connectionProxySource")).toString(), QStringLiteral("host override"));
    QVERIFY(saveSshHost(hostName, QStringLiteral("ops@db.example"), childGroup,
        {QStringLiteral("critical"), QStringLiteral("on-call")}, QStringLiteral("dbadmin"), 2201, {},
        QStringLiteral("APP_ENV=host\nDB_ROLE=primary"), hostIdentity, false, {}, {}, 0, true));
    host = hostEntry();
    QVERIFY(host.value(QStringLiteral("connectionProxyType")).toString().isEmpty());
    QCOMPARE(host.value(QStringLiteral("connectionProxySource")).toString(), QStringLiteral("host override"));
    QVERIFY(saveSshHost(hostName, QStringLiteral("ops@db.example"), childGroup,
        {QStringLiteral("critical"), QStringLiteral("on-call")}, QStringLiteral("dbadmin"), 2201, {},
        QStringLiteral("APP_ENV=host\nDB_ROLE=primary"), hostIdentity));
    host = hostEntry();
    QCOMPARE(host.value(QStringLiteral("connectionEnvironment")).toStringList(),
        QStringList({QStringLiteral("APP_ENV=host"), QStringLiteral("DB_ROLE=primary"), QStringLiteral("LANG=en_US.UTF-8")}));
    const auto hostEnvironmentSources = host.value(QStringLiteral("connectionEnvironmentSources")).toMap();
    QCOMPARE(hostEnvironmentSources.value(QStringLiteral("APP_ENV")).toString(), QStringLiteral("host override"));
    QCOMPARE(hostEnvironmentSources.value(QStringLiteral("LANG")).toString(), rootGroup);
    QVERIFY(!host.value(QStringLiteral("connectionEnvironment")).toStringList().contains(QStringLiteral("REMOVE_ME=parent")));
    const auto inherited = resolveSshSettings(childGroup, {}, 0, {}, QStringLiteral("db.example"));
    QCOMPARE(inherited.value(QStringLiteral("user")).toString(), QStringLiteral("teamuser"));
    QCOMPARE(inherited.value(QStringLiteral("userSource")).toString(), rootGroup);
    QCOMPARE(inherited.value(QStringLiteral("port")).toInt(), 2200);
    QCOMPARE(inherited.value(QStringLiteral("portSource")).toString(), childGroup);
    QCOMPARE(inherited.value(QStringLiteral("jumpHost")).toString(), QStringLiteral("bastion.example"));
    QCOMPARE(inherited.value(QStringLiteral("identityFile")).toString(), rootIdentity);
    QCOMPARE(inherited.value(QStringLiteral("identityFileSource")).toString(), rootGroup);
    QCOMPARE(inherited.value(QStringLiteral("proxyType")).toString(), QStringLiteral("socks5"));
    QCOMPARE(inherited.value(QStringLiteral("proxyHost")).toString(), QStringLiteral("socks.db.example"));
    QCOMPARE(inherited.value(QStringLiteral("proxySource")).toString(), childGroup);
    const auto rootProxy = resolveSshSettings(rootGroup, {}, 0, {}, QStringLiteral("db.example"));
    QCOMPARE(rootProxy.value(QStringLiteral("proxyType")).toString(), QStringLiteral("http"));
    QCOMPARE(rootProxy.value(QStringLiteral("proxySource")).toString(), rootGroup);
    const auto hostProxyOverride = resolveSshSettings(childGroup, {}, 0, {}, QStringLiteral("db.example"), {}, {}, false,
        QStringLiteral("http"), QStringLiteral("proxy.host.example"), 3128);
    QCOMPARE(hostProxyOverride.value(QStringLiteral("proxyType")).toString(), QStringLiteral("http"));
    QCOMPARE(hostProxyOverride.value(QStringLiteral("proxyHost")).toString(), QStringLiteral("proxy.host.example"));
    QCOMPARE(hostProxyOverride.value(QStringLiteral("proxySource")).toString(), QStringLiteral("host override"));
    const auto directHost = resolveSshSettings(childGroup, {}, 0, {}, QStringLiteral("db.example"), {}, {}, false,
        {}, {}, 0, true);
    QVERIFY(directHost.value(QStringLiteral("proxyType")).toString().isEmpty());
    QCOMPARE(directHost.value(QStringLiteral("proxySource")).toString(), QStringLiteral("host override"));
    const auto resetIdentity = resolveSshSettings(childGroup, {}, 0, {}, QStringLiteral("db.example"), {}, {}, true);
    QVERIFY(resetIdentity.value(QStringLiteral("identityFile")).toString().isEmpty());
    QCOMPARE(resetIdentity.value(QStringLiteral("identityFileSource")).toString(), QStringLiteral("host override"));
    QCOMPARE(inherited.value(QStringLiteral("environment")).toStringList(),
        QStringList({QStringLiteral("APP_ENV=staging"), QStringLiteral("LANG=en_US.UTF-8")}));
    QCOMPARE(inherited.value(QStringLiteral("environmentSources")).toMap().value(QStringLiteral("APP_ENV")).toString(), childGroup);
    const auto explicitDestinationUser = resolveSshSettings(childGroup, QStringLiteral("hostuser"), 0, {}, QStringLiteral("ops@db.example"));
    QCOMPARE(explicitDestinationUser.value(QStringLiteral("user")).toString(), QStringLiteral("ops"));
    QCOMPARE(explicitDestinationUser.value(QStringLiteral("userSource")).toString(), QStringLiteral("destination"));
    QVERIFY(sshGroupPaths().contains(rootGroup));
    QVERIFY(sshGroupPaths().contains(childGroup));
    QVERIFY(!saveSshGroupSettings(rootGroup, {}, 0, {}, QStringLiteral("BAD KEY=value")));
    QVERIFY(!saveSshGroupSettings(rootGroup, {}, 0, {}, {}, rootIdentity, true));
    QVERIFY(!saveSshGroupSettings(rootGroup, {}, 0, {}, {}, {}, false, QStringLiteral("socks5"), QStringLiteral("bad host"), 1080));
    QVERIFY(!saveSshGroupSettings(rootGroup, {}, 0, {}, {}, {}, false, QStringLiteral("http"), QStringLiteral("proxy.example"), 0));
    QVERIFY(!saveSshGroupSettings(rootGroup, {}, 0, {}, {}, {}, false, {}, QStringLiteral("proxy.example"), 8080));
    QVERIFY(!saveSshHost(hostName, QStringLiteral("db.example"), childGroup, {}, {}, 0, {}, {},
        dir.filePath(QStringLiteral("missing_identity"))));
    QVERIFY(!saveSshHost(hostName, QStringLiteral("db.example"), childGroup, {}, {}, 0, {}, QStringLiteral("BAD KEY=x")));
    const auto groupedHosts = filterSshHosts(rootGroup, QStringLiteral("CRIT on"));
    QVERIFY(std::ranges::any_of(groupedHosts, [&hostName](const QVariant &candidate) {
        return candidate.toMap().value(QStringLiteral("name")).toString() == hostName;
    }));
    const auto wrongChild = filterSshHosts(rootGroup + QStringLiteral("/Compute"), QStringLiteral("critical"));
    QVERIFY(std::ranges::none_of(wrongChild, [&hostName](const QVariant &candidate) {
        return candidate.toMap().value(QStringLiteral("name")).toString() == hostName;
    }));
    QVERIFY(exportFile(Kind::Hosts, hostUrl));
    QVERIFY(saveSshGroupSettings(rootGroup, QStringLiteral("stageuser"), 2223, QStringLiteral("staging-bastion.example"),
        QStringLiteral("LANG=staging.UTF-8")));
    QVERIFY(saveSshGroupSettings(childGroup, {}, 0, {}));
    QVERIFY(saveSshHost(hostName, QStringLiteral("ops@db.example"), QStringLiteral("Staging/Database"), {QStringLiteral("staging")}));
    auto hostReview = reviewImport(Kind::Hosts, hostUrl);
    QVERIFY(hostReview.value(QStringLiteral("valid")).toBool());
    QVariantMap hostRow;
    for (const auto &candidate : hostReview.value(QStringLiteral("entries")).toList()) {
        if (candidate.toMap().value(QStringLiteral("name")).toString() == hostName) hostRow = candidate.toMap();
    }
    QVERIFY(!hostRow.isEmpty());
    QCOMPARE(hostRow.value(QStringLiteral("status")).toString(), QStringLiteral("conflict"));
    QCOMPARE(hostRow.value(QStringLiteral("incomingGroupPath")).toString(), childGroup);
    QCOMPARE(hostRow.value(QStringLiteral("existingGroupPath")).toString(), QStringLiteral("Staging/Database"));
    const auto incomingSettings = hostRow.value(QStringLiteral("incomingConnectionSettings")).toMap();
    QCOMPARE(incomingSettings.value(QStringLiteral("user")).toString(), QStringLiteral("ops"));
    QCOMPARE(incomingSettings.value(QStringLiteral("port")).toInt(), 2201);
    QCOMPARE(incomingSettings.value(QStringLiteral("jumpHost")).toString(), QStringLiteral("bastion.example"));
    QCOMPARE(incomingSettings.value(QStringLiteral("identityFile")).toString(), hostIdentity);
    QCOMPARE(incomingSettings.value(QStringLiteral("proxyType")).toString(), QStringLiteral("socks5"));
    QCOMPARE(incomingSettings.value(QStringLiteral("proxyHost")).toString(), QStringLiteral("socks.db.example"));
    QCOMPARE(incomingSettings.value(QStringLiteral("proxyPort")).toInt(), 1080);
    QCOMPARE(incomingSettings.value(QStringLiteral("environment")).toStringList(),
        QStringList({QStringLiteral("APP_ENV=host"), QStringLiteral("DB_ROLE=primary"), QStringLiteral("LANG=en_US.UTF-8")}));
    QVERIFY(!importFile(Kind::Hosts, hostUrl, hostReview.value(QStringLiteral("revision")).toString(), {hostName}, false));
    QVERIFY(importFile(Kind::Hosts, hostUrl, hostReview.value(QStringLiteral("revision")).toString(), {hostName}, true));
    host = hostEntry();
    QCOMPARE(host.value(QStringLiteral("groupPath")).toString(), childGroup);
    QCOMPARE(host.value(QStringLiteral("tags")).toStringList(), QStringList({QStringLiteral("critical"), QStringLiteral("on-call")}));
    QCOMPARE(host.value(QStringLiteral("connectionUser")).toString(), QStringLiteral("ops"));
    QCOMPARE(host.value(QStringLiteral("connectionPort")).toInt(), 2201);
    QCOMPARE(host.value(QStringLiteral("connectionJumpHost")).toString(), QStringLiteral("bastion.example"));
    QCOMPARE(host.value(QStringLiteral("connectionIdentityFile")).toString(), hostIdentity);
    QCOMPARE(host.value(QStringLiteral("connectionProxyType")).toString(), QStringLiteral("socks5"));
    QCOMPARE(host.value(QStringLiteral("connectionProxySource")).toString(), childGroup);
    QCOMPARE(sshGroupSettings(rootGroup).value(QStringLiteral("user")).toString(), QStringLiteral("teamuser"));
    QCOMPARE(sshGroupSettings(childGroup).value(QStringLiteral("port")).toInt(), 2200);
    QVERIFY(remove(Kind::Hosts, hostName));
    QVERIFY(saveSshGroupSettings(rootGroup, {}, 0, {}));
    QVERIFY(saveSshGroupSettings(childGroup, {}, 0, {}));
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

void TabModelTest::workgroupLifecycle()
{
    TerminalSettings settings;
    settings.setDefaultPreset(m_shellPreset);
    TerminalPresets presets{&settings};
    TabModel model{&settings, &presets};
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY(model.launchTab({.directory = directory.path()}));
    auto *main = model.currentSession();
    QTRY_COMPARE(main->state(), Session::State::Running);
    const auto previousReviewModel = WorkflowStore::workgroupReviewModel();
    const auto restoreReviewModel = qScopeGuard([previousReviewModel] { (void)WorkflowStore::saveWorkgroupReviewModel(previousReviewModel); });

    const auto name = QStringLiteral("Workgroup ") + QUuid::createUuid().toString(QUuid::WithoutBraces);
    const auto companionPresetName = QStringLiteral("Workgroup preset ") + QUuid::createUuid().toString(QUuid::WithoutBraces);
    QVERIFY(presets.savePreset(companionPresetName,
        {.command = {QStringLiteral("/bin/sh"), QStringLiteral("-i")},
         .environment = {QStringLiteral("ENV="), QStringLiteral("BASH_ENV=")}}));
    const auto companionPreset = presets.preset(companionPresetName);
    QVERIFY(companionPreset);
    const QVariantList entries{
        QVariantMap{{QStringLiteral("kind"), QStringLiteral("peer")}, {QStringLiteral("id"), QStringLiteral("review")},
            {QStringLiteral("name"), QStringLiteral("Review")}, {QStringLiteral("command"), QStringLiteral("sleep 30")},
            {QStringLiteral("presetName"), companionPreset->name}, {QStringLiteral("shortcut"), QStringLiteral("Ctrl+Alt+R")},
            {QStringLiteral("mode"), QStringLiteral("diff")}},
        QVariantMap{{QStringLiteral("kind"), QStringLiteral("split")}, {QStringLiteral("id"), QStringLiteral("diff")},
            {QStringLiteral("name"), QStringLiteral("Diff")}, {QStringLiteral("command"), QStringLiteral("sleep 30")},
            {QStringLiteral("parentId"), QStringLiteral("main")}, {QStringLiteral("side"), QStringLiteral("right")},
            {QStringLiteral("ratio"), 0.35}},
        QVariantMap{{QStringLiteral("kind"), QStringLiteral("tab")}, {QStringLiteral("id"), QStringLiteral("monitor")},
            {QStringLiteral("name"), QStringLiteral("Code Review")},
            {QStringLiteral("command"), QStringLiteral("printf 'REVIEW_PROMPT:'; printf %s \\(codeReviewModelFlag) \\(codeReviewPrompt) \\(codeReviewSystemPromptFile) \\(codeReviewSettingsFile); sleep 30")},
            {QStringLiteral("mode"), QStringLiteral("code-review")}}};
    auto invalidEntries = entries;
    invalidEntries[1] = QVariantMap{{QStringLiteral("kind"), QStringLiteral("split")}, {QStringLiteral("id"), QStringLiteral("diff")},
        {QStringLiteral("name"), QStringLiteral("Diff")}, {QStringLiteral("command"), QStringLiteral("sleep 30")},
        {QStringLiteral("parentId"), QStringLiteral("missing")}, {QStringLiteral("side"), QStringLiteral("right")},
        {QStringLiteral("ratio"), 0.35}};
    QVERIFY(!model.saveWorkgroupRecipe(name + QStringLiteral(" invalid"), invalidEntries, {}));
    auto duplicateShortcuts = entries;
    duplicateShortcuts.append(QVariantMap{{QStringLiteral("kind"), QStringLiteral("peer")}, {QStringLiteral("id"), QStringLiteral("logs")},
        {QStringLiteral("name"), QStringLiteral("Logs")}, {QStringLiteral("command"), QStringLiteral("sleep 30")},
        {QStringLiteral("shortcut"), QStringLiteral("Ctrl+Alt+R")}});
    QVERIFY(!model.saveWorkgroupRecipe(name + QStringLiteral(" duplicate shortcut"), duplicateShortcuts, {}));
    auto unsafeShortcut = entries;
    auto unsafeShortcutPeer = unsafeShortcut.first().toMap();
    unsafeShortcutPeer.insert(QStringLiteral("shortcut"), QStringLiteral("Alt+R"));
    unsafeShortcut[0] = unsafeShortcutPeer;
    QVERIFY(!model.saveWorkgroupRecipe(name + QStringLiteral(" single modifier"), unsafeShortcut, {}));
    auto invalidDiffMode = entries;
    auto noDiffCommand = invalidDiffMode.first().toMap();
    noDiffCommand.insert(QStringLiteral("command"), QString{});
    invalidDiffMode[0] = noDiffCommand;
    QVERIFY(!model.saveWorkgroupRecipe(name + QStringLiteral(" missing diff command"), invalidDiffMode, {}));
    auto invalidReviewMode = entries;
    auto noReviewCommand = invalidReviewMode.last().toMap();
    noReviewCommand.insert(QStringLiteral("command"), QString{});
    invalidReviewMode[2] = noReviewCommand;
    QVERIFY(!model.saveWorkgroupRecipe(name + QStringLiteral(" missing review command"), invalidReviewMode, {}));
    QVERIFY(model.saveWorkgroupRecipe(name, entries, {}));
    auto recipes = model.workgroupRecipes();
    const auto recipe = std::find_if(recipes.cbegin(), recipes.cend(), [&](const QVariant &row) {
        return row.toMap().value(QStringLiteral("name")).toString() == name;
    });
    QVERIFY(recipe != recipes.cend());
    QCOMPARE(recipe->toMap().value(QStringLiteral("sessions")).toList().first().toMap()
                 .value(QStringLiteral("mode")).toString(), QStringLiteral("diff"));
    QCOMPARE(recipe->toMap().value(QStringLiteral("sessions")).toList().at(2).toMap()
                 .value(QStringLiteral("mode")).toString(), QStringLiteral("code-review"));
    const auto revision = recipe->toMap().value(QStringLiteral("revision")).toString();
    QSignalSpy reviewPromptRequests(&model, &TabModel::workgroupReviewPromptRequested);
    QVERIFY(!model.enterWorkgroup(main, name));
    QCOMPARE(reviewPromptRequests.count(), 1);
    QCOMPARE(model.sessionSnapshot().size(), 1);
    const auto promptPreview = model.previewWorkgroupReviewCommands(name, QStringLiteral("Review the current change"), QStringLiteral("sonnet"));
    QCOMPARE(promptPreview.size(), 1);
    QVERIFY(promptPreview.first().toMap().value(QStringLiteral("command")).toString().contains(QStringLiteral("Review the current change")));
    QVERIFY(promptPreview.first().toMap().value(QStringLiteral("command")).toString().contains(QStringLiteral("--model 'sonnet'")));
    const auto systemPromptFile = WorkflowStore::workgroupReviewSystemPromptFile();
    QVERIFY(!systemPromptFile.isEmpty());
    QVERIFY(promptPreview.first().toMap().value(QStringLiteral("command")).toString().contains(KShell::quoteArg(systemPromptFile)));
    const auto settingsFile = WorkflowStore::workgroupReviewSettingsFile();
    QVERIFY(!settingsFile.isEmpty());
    QVERIFY(promptPreview.first().toMap().value(QStringLiteral("command")).toString().contains(KShell::quoteArg(settingsFile)));
    main->setPrivatePane(true);
    QVERIFY(!model.saveWorkgroupReviewSystemPrompt(QStringLiteral("private context"), main));
    QVERIFY(model.workgroupReviewSystemPrompt(main).isEmpty());
    QVERIFY(model.previewWorkgroupReviewCommands(name, QStringLiteral("Review the current change"), QStringLiteral("sonnet"), main).isEmpty());
    main->setPrivatePane(false);
    QVERIFY(!model.enterWorkgroupWithReviewPrompt(main, name, QStringLiteral("Review the current change"), QStringLiteral("sonnet"),
                                                   QStringLiteral("stale revision")));
    QCOMPARE(model.sessionSnapshot().size(), 1);
    QVERIFY(model.enterWorkgroupWithReviewPrompt(main, name, QStringLiteral("Review the current change"), QStringLiteral("sonnet"), revision));
    QCOMPARE(model.workgroupReviewModel(), QStringLiteral("sonnet"));
    QTRY_COMPARE(model.sessionSnapshot().size(), 4);
    auto *mainTab = model.tabForSession(main);
    QVERIFY(mainTab);
    auto *peer = mainTab->paneForSession(main)->peerSessions().at(1).value<TerminalSession *>();
    QTRY_COMPARE(peer->state(), Session::State::Running);
    QCOMPARE(model.count(), 2);
    QCOMPARE(model.activeWorkgroup(main), name);
    QCOMPARE(mainTab->paneForSession(main)->peerCount(), 2);
    QCOMPARE(mainTab->paneCount(), 2);
    QCOMPARE(model.activeWorkgroup(peer), name);
    QCOMPARE(peer->currentPresetName(), companionPresetName);
    QCOMPARE(mainTab->currentSession(), main);
    const auto activePeerShortcuts = model.activePeerShortcuts();
    QCOMPARE(activePeerShortcuts.size(), 1);
    QCOMPARE(activePeerShortcuts.first().toMap().value(QStringLiteral("session")).value<TerminalSession *>(), peer);
    QCOMPARE(activePeerShortcuts.first().toMap().value(QStringLiteral("sequence")).toString(), QStringLiteral("Ctrl+Alt+R"));
    QVERIFY(mainTab->cyclePeer());
    QCOMPARE(mainTab->currentSession(), peer);
    QVERIFY(mainTab->cyclePeer(true));
    QCOMPARE(mainTab->currentSession(), main);
    QVERIFY(mainTab->activatePeer(1));
    QCOMPARE(mainTab->currentSession(), peer);
    QVERIFY(!mainTab->activatePeer(2));
    QVERIFY(mainTab->activatePeer(0));

    QVERIFY(model.exitWorkgroup(peer));
    QCOMPARE(model.count(), 1);
    QCOMPARE(model.sessionSnapshot().size(), 1);
    QCOMPARE(model.currentSession(), main);
    QCOMPARE(model.activePeerShortcuts().size(), 0);
    QCOMPARE(mainTab->paneCount(), 1);
    QCOMPARE(mainTab->allSessions(), QList<TerminalSession *>({main}));
    QVERIFY(model.activeWorkgroup(main).isEmpty());

    auto unavailablePresetEntries = entries;
    auto unavailablePresetPeer = unavailablePresetEntries.first().toMap();
    unavailablePresetPeer.insert(QStringLiteral("presetName"), QStringLiteral("missing Workgroup preset"));
    unavailablePresetEntries[0] = unavailablePresetPeer;
    const auto unavailablePresetGroup = name + QStringLiteral(" missing preset");
    QVERIFY(model.saveWorkgroupRecipe(unavailablePresetGroup, unavailablePresetEntries, {}));
    QVERIFY(!model.enterWorkgroup(main, unavailablePresetGroup));
    QCOMPARE(model.sessionSnapshot().size(), 1);
    QVERIFY(model.activeWorkgroup(main).isEmpty());
    const auto allRecipes = model.workgroupRecipes();
    const auto unavailablePresetRecipe = std::find_if(allRecipes.cbegin(), allRecipes.cend(),
        [&](const QVariant &row) { return row.toMap().value(QStringLiteral("name")).toString() == unavailablePresetGroup; });
    QVERIFY(unavailablePresetRecipe != allRecipes.cend());
    QVERIFY(model.removeWorkgroupRecipe(unavailablePresetGroup,
        unavailablePresetRecipe->toMap().value(QStringLiteral("revision")).toString()));

    QTemporaryDir portable;
    QVERIFY(portable.isValid());
    const auto file = QUrl::fromLocalFile(portable.filePath(QStringLiteral("workgroups.json")));
    QVERIFY(WorkflowStore::exportFile(WorkflowStore::Kind::Workgroups, file));
    const auto review = WorkflowStore::reviewImport(WorkflowStore::Kind::Workgroups, file);
    QVERIFY(review.value(QStringLiteral("valid")).toBool());
    QVERIFY(model.removeWorkgroupRecipe(name, revision));
}

void TabModelTest::workgroupToolbarItemsPersistPerSession()
{
    TerminalSettings settings;
    settings.setDefaultPreset(m_shellPreset);
    TerminalPresets presets{&settings};
    TabModel model{&settings, &presets};
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY(model.launchTab({.directory = directory.path()}));
    auto *main = model.currentSession();
    QTRY_COMPARE(main->state(), Session::State::Running);

    const auto name = QStringLiteral("Toolbar ") + QUuid::createUuid().toString(QUuid::WithoutBraces);
    const auto markerPath = directory.filePath(QStringLiteral("review-prompts.txt"));
    const auto cleanup = qScopeGuard([&] {
        if (!model.activeWorkgroup(main).isEmpty()) model.exitWorkgroup(main);
        const auto recipes = model.workgroupRecipes();
        const auto recipe = std::find_if(recipes.cbegin(), recipes.cend(), [&](const QVariant &row) {
            return row.toMap().value(QStringLiteral("name")).toString() == name;
        });
        if (recipe != recipes.cend())
            model.removeWorkgroupRecipe(name, recipe->toMap().value(QStringLiteral("revision")).toString());
    });

    const QVariantMap peer{{QStringLiteral("kind"), QStringLiteral("peer")},
        {QStringLiteral("id"), QStringLiteral("review")}, {QStringLiteral("name"), QStringLiteral("Review")},
        {QStringLiteral("command"), QStringLiteral("printf %s \\(codeReviewPrompt) >> %1").arg(KShell::quoteArg(markerPath))},
        {QStringLiteral("mode"), QStringLiteral("code-review")},
        {QStringLiteral("toolbarItems"), QStringList{QStringLiteral("review-prompt"), QStringLiteral("clippings"),
                                                       QStringLiteral("git-navigator"), QStringLiteral("ai-usage")}},
        {QStringLiteral("usageCommand"), QStringLiteral("printf '%s' '{\"bars\":[{\"label\":\"Week\",\"short\":\"W\",\"fraction\":0.25,\"detail\":\"resets Monday\"}],\"error\":null}'")},
        {QStringLiteral("usageInterval"), 5},
        {QStringLiteral("toolbarShortcuts"), QVariantMap{{QStringLiteral("git-previous"), QStringLiteral("Ctrl+Alt+Left")},
                                                          {QStringLiteral("git-next"), QStringLiteral("Ctrl+Alt+Right")}}}};
    const auto mainItems = QStringList{QStringLiteral("clippings"), QStringLiteral("spacer"), QStringLiteral("git-navigator"),
                                      QStringLiteral("ai-usage")};
    const auto usageCommand = QStringLiteral("printf '%s' '{\"bars\":[{\"label\":\"Week\",\"short\":\"W\",\"fraction\":0.25,\"detail\":\"resets Monday\"}],\"error\":null}'");
    const QVariantMap mainToolbarShortcuts{{QStringLiteral("git-refresh"), QStringLiteral("Ctrl+Alt+F5")}};
    auto duplicateItemsPeer = peer;
    duplicateItemsPeer.insert(QStringLiteral("toolbarItems"), QStringList{QStringLiteral("clippings"), QStringLiteral("clippings")});
    QVERIFY(!model.saveWorkgroupRecipe(name + QStringLiteral(" invalid"), {duplicateItemsPeer}, {}, false, false, mainItems, true));
    auto duplicateShortcutPeer = peer;
    duplicateShortcutPeer.insert(QStringLiteral("shortcut"), QStringLiteral("Ctrl+Alt+F5"));
    QVERIFY(!model.saveWorkgroupRecipe(name + QStringLiteral(" duplicate toolbar shortcut"), {duplicateShortcutPeer}, {},
                                       false, false, mainItems, true, mainToolbarShortcuts));
    auto unavailableShortcutPeer = peer;
    unavailableShortcutPeer.insert(QStringLiteral("toolbarItems"), QStringList{QStringLiteral("clippings")});
    QVERIFY(!model.saveWorkgroupRecipe(name + QStringLiteral(" shortcut without navigator"), {unavailableShortcutPeer}, {}));
    auto invalidUsageIntervalPeer = peer;
    invalidUsageIntervalPeer.insert(QStringLiteral("usageInterval"), 4);
    QVERIFY(!model.saveWorkgroupRecipe(name + QStringLiteral(" invalid usage interval"), {invalidUsageIntervalPeer}, {}));
    QVERIFY(model.saveWorkgroupRecipe(name, {peer}, {}, true, false, mainItems, true, mainToolbarShortcuts,
                                      {}, usageCommand, 5));

    const auto recipes = model.workgroupRecipes();
    const auto recipe = std::find_if(recipes.cbegin(), recipes.cend(), [&](const QVariant &row) {
        return row.toMap().value(QStringLiteral("name")).toString() == name;
    });
    QVERIFY(recipe != recipes.cend());
    QCOMPARE(recipe->toMap().value(QStringLiteral("mainToolbarItems")).toStringList(), mainItems);
    QCOMPARE(recipe->toMap().value(QStringLiteral("mainToolbarShortcuts")).toMap(), mainToolbarShortcuts);
    QCOMPARE(recipe->toMap().value(QStringLiteral("mainUsageCommand")).toString(), usageCommand);
    QCOMPARE(recipe->toMap().value(QStringLiteral("mainUsageInterval")).toInt(), 5);
    QCOMPARE(recipe->toMap().value(QStringLiteral("sessions")).toList().first().toMap()
                 .value(QStringLiteral("toolbarShortcuts")).toMap(), peer.value(QStringLiteral("toolbarShortcuts")).toMap());
    QCOMPARE(recipe->toMap().value(QStringLiteral("sessions")).toList().first().toMap()
                 .value(QStringLiteral("usageCommand")).toString(), peer.value(QStringLiteral("usageCommand")).toString());
    QCOMPARE(recipe->toMap().value(QStringLiteral("sessions")).toList().first().toMap()
                 .value(QStringLiteral("usageInterval")).toInt(), 5);
    const auto revision = recipe->toMap().value(QStringLiteral("revision")).toString();
    QVERIFY(model.enterWorkgroup(main, name));
    auto *peerSession = model.tabForSession(main)->paneForSession(main)->peerSessions().at(1).value<TerminalSession *>();
    QVERIFY(peerSession);
    QTRY_COMPARE(peerSession->state(), Session::State::Running);
    QVERIFY(model.enterWorkgroupWithReviewPrompt(main, name, QStringLiteral("first"), {}, revision));
    QTRY_COMPARE(peerSession->state(), Session::State::Running);
    QCOMPARE(model.workgroupToolbarItems(main), mainItems);
    QCOMPARE(model.workgroupToolbarItems(peerSession),
             QStringList({QStringLiteral("review-prompt"), QStringLiteral("clippings"), QStringLiteral("git-navigator"),
                          QStringLiteral("ai-usage")}));
    QTRY_COMPARE_WITH_TIMEOUT(model.workgroupUsageGauge(main).value(QStringLiteral("bars")).toList().size(), 1, 5000);
    QTRY_COMPARE_WITH_TIMEOUT(model.workgroupUsageGauge(peerSession).value(QStringLiteral("bars")).toList().size(), 1, 5000);
    const auto usage = model.workgroupUsageGauge(peerSession);
    QCOMPARE(usage.value(QStringLiteral("error")).toString(), QString{});
    QCOMPARE(usage.value(QStringLiteral("bars")).toList().first().toMap().value(QStringLiteral("fraction")).toDouble(), 0.25);
    QCOMPARE(usage.value(QStringLiteral("bars")).toList().first().toMap().value(QStringLiteral("detail")).toString(),
             QStringLiteral("resets Monday"));
    peerSession->setPrivatePane(true);
    QCOMPARE(model.workgroupUsageGauge(peerSession).value(QStringLiteral("bars")).toList().size(), 0);
    peerSession->setPrivatePane(false);
    QTRY_COMPARE_WITH_TIMEOUT(model.workgroupUsageGauge(peerSession).value(QStringLiteral("bars")).toList().size(), 1, 5000);
    const auto activeToolbarShortcuts = model.activeWorkgroupToolbarShortcuts();
    QCOMPARE(activeToolbarShortcuts.size(), 3);
    QVERIFY(std::ranges::any_of(activeToolbarShortcuts, [main, &mainToolbarShortcuts](const QVariant &entry) {
        const auto value = entry.toMap();
        return value.value(QStringLiteral("session")).value<TerminalSession *>() == main
            && value.value(QStringLiteral("action")).toString() == QLatin1String("git-refresh")
            && value.value(QStringLiteral("sequence")).toString() == mainToolbarShortcuts.value(QStringLiteral("git-refresh")).toString();
    }));
    QVERIFY(std::ranges::any_of(activeToolbarShortcuts, [peerSession](const QVariant &entry) {
        const auto value = entry.toMap();
        return value.value(QStringLiteral("session")).value<TerminalSession *>() == peerSession
            && value.value(QStringLiteral("action")).toString() == QLatin1String("git-previous");
    }));
    QSignalSpy toolbarActions(&model, &TabModel::workgroupGitNavigatorActionRequested);
    model.requestWorkgroupGitNavigatorAction(peerSession, QStringLiteral("git-next"));
    QCOMPARE(toolbarActions.count(), 1);
    QCOMPARE(toolbarActions.constFirst().at(0).value<TerminalSession *>(), peerSession);
    QCOMPARE(toolbarActions.constFirst().at(1).toString(), QStringLiteral("git-next"));
    model.requestWorkgroupGitNavigatorAction(peerSession, QStringLiteral("git-refresh"));
    QCOMPARE(toolbarActions.count(), 2);
    QCOMPARE(toolbarActions.constLast().at(0).value<TerminalSession *>(), peerSession);
    QCOMPARE(toolbarActions.constLast().at(1).toString(), QStringLiteral("git-refresh"));
    model.requestWorkgroupGitNavigatorAction(peerSession, QStringLiteral("git-exit"));
    QCOMPARE(toolbarActions.count(), 2);
    const auto readReviewPrompts = [&] {
        QFile file(markerPath);
        if (!file.open(QIODevice::ReadOnly)) return QByteArray{};
        return file.readAll();
    };
    QTRY_COMPARE_WITH_TIMEOUT(readReviewPrompts(), QByteArrayLiteral("first"), 5000);
    QTRY_VERIFY_WITH_TIMEOUT(!peerSession->isBusy(), 5000);
    QVERIFY(model.enterWorkgroupWithReviewPrompt(main, name, QStringLiteral("second"), {}, revision));
    QTRY_COMPARE_WITH_TIMEOUT(readReviewPrompts(), QByteArrayLiteral("firstsecond"), 5000);
    QCOMPARE(model.sessionSnapshot().size(), 2);
    QVERIFY(model.exitWorkgroup(main));
}

void TabModelTest::workgroupUsageOutputParsing()
{
    const auto text = WorkflowStore::parseWorkgroupUsageOutput(QByteArray(
        "Current week (all models): 37% used\nResets Monday at 9:00 AM\n"
        "Current week (Opus): 12.5% used (resets Tuesday)\n"));
    QCOMPARE(text.value(QStringLiteral("error")).toString(), QString{});
    const auto bars = text.value(QStringLiteral("bars")).toList();
    QCOMPARE(bars.size(), 2);
    QCOMPARE(bars.at(0).toMap().value(QStringLiteral("label")).toString(), QStringLiteral("Week"));
    QCOMPARE(bars.at(0).toMap().value(QStringLiteral("fraction")).toDouble(), 0.37);
    QCOMPARE(bars.at(0).toMap().value(QStringLiteral("detail")).toString(), QStringLiteral("Monday at 9:00 AM"));
    QCOMPARE(bars.at(1).toMap().value(QStringLiteral("label")).toString(), QStringLiteral("Week (Opus)"));
    QCOMPARE(bars.at(1).toMap().value(QStringLiteral("fraction")).toDouble(), 0.125);
    QCOMPARE(bars.at(1).toMap().value(QStringLiteral("detail")).toString(), QStringLiteral("Tuesday"));

    const auto custom = WorkflowStore::parseWorkgroupUsageOutput(QByteArray(
        "{\"bars\":[{\"label\":\"Week\",\"short\":\"W\",\"fraction\":0.6,\"detail\":\"resets Sunday\"}],\"error\":null}"));
    QCOMPARE(custom.value(QStringLiteral("error")).toString(), QString{});
    QCOMPARE(custom.value(QStringLiteral("bars")).toList().size(), 1);
    const auto invalid = WorkflowStore::parseWorkgroupUsageOutput(QByteArray(
        "{\"bars\":[{\"label\":\"Week\",\"short\":\"W\",\"fraction\":1.1}],\"error\":null}"));
    QVERIFY(!invalid.value(QStringLiteral("error")).toString().isEmpty());
    QCOMPARE(invalid.value(QStringLiteral("bars")).toList().size(), 0);
}

void TabModelTest::workgroupLeaderOnlyExitOutputWatch()
{
    TerminalSettings settings;
    settings.setDefaultPreset(m_shellPreset);
    TerminalPresets presets{&settings};
    TabModel model{&settings, &presets};
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY(model.launchTab({.directory = directory.path()}));
    auto *main = model.currentSession();
    QTRY_COMPARE(main->state(), Session::State::Running);

    const auto name = QStringLiteral("Leader exit ") + QUuid::createUuid().toString(QUuid::WithoutBraces);
    const auto cleanup = qScopeGuard([&] {
        if (!model.activeWorkgroup(main).isEmpty()) model.exitWorkgroup(main);
        const auto recipes = model.workgroupRecipes();
        const auto recipe = std::find_if(recipes.cbegin(), recipes.cend(), [&](const QVariant &row) {
            return row.toMap().value(QStringLiteral("name")).toString() == name;
        });
        if (recipe != recipes.cend())
            model.removeWorkgroupRecipe(name, recipe->toMap().value(QStringLiteral("revision")).toString());
    });

    const QVariantMap peerRecipe{{QStringLiteral("kind"), QStringLiteral("peer")},
        {QStringLiteral("id"), QStringLiteral("worker")}, {QStringLiteral("name"), QStringLiteral("Worker")},
        {QStringLiteral("command"), QStringLiteral("sleep 30")}};
    QVERIFY(model.saveWorkgroupRecipe(name, {peerRecipe}, {}));
    QVERIFY(model.enterWorkgroup(main, name));
    QTRY_COMPARE(model.sessionSnapshot().size(), 2);
    auto *tab = model.tabForSession(main);
    QVERIFY(tab);
    auto *pane = tab->paneForSession(main);
    QVERIFY(pane);
    QCOMPARE(pane->peerSessions().size(), 2);
    auto *peer = pane->peerSessions().at(1).value<TerminalSession *>();
    QVERIFY(peer);
    QTRY_COMPARE(peer->state(), Session::State::Running);
    QVERIFY(peer->validOutputWatchAction(QStringLiteral("exit-workgroup-leader"), {}, {}));
    QVERIFY(!peer->validOutputWatchAction(QStringLiteral("exit-workgroup-leader"), QStringLiteral("Worker"), {}));

    QVERIFY(peer->addConfiguredEventOutputRule(QStringLiteral("Exit only from Workgroup main"),
        QStringLiteral("bell"), {}, false, QStringLiteral("exit-workgroup-leader"), {}, {}, false));
    peer->feed("\a");
    QCOMPARE(model.activeWorkgroup(main), name);
    QCOMPARE(model.activeWorkgroup(peer), name);
    QCOMPARE(model.sessionSnapshot().size(), 2);

    QVERIFY(main->addConfiguredEventOutputRule(QStringLiteral("Exit Workgroup from main bell"),
        QStringLiteral("bell"), {}, false, QStringLiteral("exit-workgroup-leader"), {}, {}, false));
    main->feed("\a");
    QTRY_VERIFY(model.activeWorkgroup(main).isEmpty());
    QTRY_COMPARE(model.sessionSnapshot().size(), 1);
    QCOMPARE(tab->paneCount(), 1);
    QCOMPARE(tab->currentSession(), main);
}

void TabModelTest::workgroupDiffWaitsForChanges()
{
#ifdef Q_OS_WIN
    QSKIP("Diff mode shell polling is qualified on POSIX shells.");
#endif
    QTemporaryDir directory;
    QVERIFY(directory.isValid());

    QProcess git;
    git.start(QStringLiteral("git"), {QStringLiteral("-C"), directory.path(), QStringLiteral("init"), QStringLiteral("-q")});
    QVERIFY(git.waitForStarted());
    QVERIFY(git.waitForFinished(5000));
    QCOMPARE(git.exitCode(), 0);

    const auto script = WorkflowStore::workgroupWaitForChangesCommand(QStringLiteral("printf 'DIFF_STARTED'"));
    QVERIFY(!script.isEmpty());
    QVERIFY(WorkflowStore::workgroupWaitForChangesCommand(QString{}).isEmpty());
    const auto remote = WorkflowStore::workgroupSshCommand(QStringLiteral("test-host"), 22,
        QStringLiteral("/srv/project"), QStringLiteral("printf 'DIFF_STARTED'"), true);
    QVERIFY(!remote.isEmpty());
    QVERIFY(remote.last().contains(QStringLiteral("Waiting for repository changes")));
    QProcess worker;
    worker.setWorkingDirectory(directory.path());
    worker.start(QStringLiteral("/bin/sh"), {QStringLiteral("-lc"), script});
    QVERIFY(worker.waitForStarted());
    QTest::qWait(200);
    QVERIFY(worker.state() == QProcess::Running);
    const auto waitingOutput = worker.readAllStandardOutput();
    QVERIFY(waitingOutput.contains("Waiting for repository changes"));
    QVERIFY(!waitingOutput.contains("DIFF_STARTED"));

    QFile change(directory.filePath(QStringLiteral("workgroup-diff-dirty-sentinel.txt")));
    QVERIFY(change.open(QIODevice::WriteOnly));
    QCOMPARE(change.write("changed"), qint64(7));
    change.close();
    QProcess add;
    add.start(QStringLiteral("git"), {QStringLiteral("-C"), directory.path(), QStringLiteral("add"), QStringLiteral("--"),
        QFileInfo(change.fileName()).fileName()});
    QVERIFY(add.waitForStarted());
    QVERIFY(add.waitForFinished(5000));
    QCOMPARE(add.exitCode(), 0);

    const bool finished = worker.waitForFinished(5000);
    if (!finished) {
        worker.kill();
        worker.waitForFinished();
    }
    QVERIFY(finished);
    QCOMPARE(worker.exitCode(), 0);
    QByteArray output = waitingOutput;
    output += worker.readAllStandardOutput();
    QVERIFY(output.contains("Changes detected; launching companion command."));
    QVERIFY(output.contains("DIFF_STARTED"));
}

void TabModelTest::workgroupCodeReviewPromptIsShellQuoted()
{
#ifdef Q_OS_WIN
    QSKIP("Code Review command expansion is qualified on POSIX shells.");
#endif
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto sideEffect = directory.filePath(QStringLiteral("prompt-command-ran.txt"));
    const auto prompt = QStringLiteral("Review 'this'; $(touch %1)\nand keep the newline.").arg(sideEffect);
    const auto command = WorkflowStore::workgroupReviewCommand(QStringLiteral("printf %s \\(codeReviewPrompt)"), prompt);
    QVERIFY(!command.isEmpty());
    QVERIFY(command.contains(QStringLiteral("'\\''")));
    const auto modeled = WorkflowStore::workgroupReviewCommand(
        QStringLiteral("review-tool \\(codeReviewModelFlag) \\(codeReviewPrompt)"), QStringLiteral("review this"), QStringLiteral("sonnet"));
    QCOMPARE(modeled, QStringLiteral("review-tool --model 'sonnet' 'review this'"));
    const auto defaultModel = WorkflowStore::workgroupReviewCommand(
        QStringLiteral("review-tool \\(codeReviewModelFlag) \\(codeReviewPrompt)"), QStringLiteral("review this"));
    QCOMPARE(defaultModel, QStringLiteral("review-tool  'review this'"));
    QVERIFY(WorkflowStore::workgroupReviewCommand(QStringLiteral("review-tool"), QStringLiteral("review this"), QStringLiteral("bad model")).isEmpty());
    QVERIFY(WorkflowStore::workgroupReviewCommand(QStringLiteral("review-tool"), QString{}).isEmpty());
    QVERIFY(WorkflowStore::workgroupReviewCommand(QStringLiteral("review-tool"), QString(4097, QLatin1Char('x'))).isEmpty());
    QVERIFY(WorkflowStore::workgroupReviewCommand(QStringLiteral("review-tool"), QStringLiteral("bad") + QChar(0x202e) + QStringLiteral(" prompt")).isEmpty());

    QProcess worker;
    worker.start(QStringLiteral("/bin/sh"), {QStringLiteral("-lc"), command});
    QVERIFY(worker.waitForStarted());
    QVERIFY(worker.waitForFinished(5000));
    QCOMPARE(worker.exitCode(), 0);
    QCOMPARE(QString::fromUtf8(worker.readAllStandardOutput()), prompt);
    QVERIFY(!QFileInfo::exists(sideEffect));

    const auto promptName = QStringLiteral("Prompt-") + QUuid::createUuid().toString(QUuid::WithoutBraces);
    const auto removePrompt = qScopeGuard([promptName] { (void)WorkflowStore::removeWorkgroupReviewPrompt(promptName); });
    QVERIFY(WorkflowStore::saveWorkgroupReviewPrompt(promptName, prompt));
    const auto storedPrompts = WorkflowStore::workgroupReviewPrompts();
    QVERIFY(std::any_of(storedPrompts.cbegin(), storedPrompts.cend(), [&](const QVariant &entry) {
        return entry.toMap().value(QStringLiteral("name")).toString() == promptName
            && entry.toMap().value(QStringLiteral("text")).toString() == prompt;
    }));
    QVERIFY(WorkflowStore::removeWorkgroupReviewPrompt(promptName));
    QVERIFY(!WorkflowStore::removeWorkgroupReviewPrompt(promptName));
    const auto previousSystemPrompt = WorkflowStore::workgroupReviewSystemPrompt();
    const auto restoreSystemPrompt = qScopeGuard([previousSystemPrompt] {
        (void)WorkflowStore::saveWorkgroupReviewSystemPrompt(previousSystemPrompt);
    });
    const auto systemPrompt = QStringLiteral("Prioritize concrete regressions.\nCheck whether every changed path has focused coverage.");
    QVERIFY(WorkflowStore::saveWorkgroupReviewSystemPrompt(systemPrompt));
    QCOMPARE(WorkflowStore::workgroupReviewSystemPrompt(), systemPrompt);
    QFile systemPromptFile{WorkflowStore::workgroupReviewSystemPromptFile()};
    QVERIFY(systemPromptFile.open(QIODevice::ReadOnly));
    QCOMPARE(QString::fromUtf8(systemPromptFile.readAll()), systemPrompt);
    const auto promptPermissions = QFileInfo(systemPromptFile).permissions();
    QVERIFY(promptPermissions.testFlag(QFileDevice::ReadOwner));
    QVERIFY(promptPermissions.testFlag(QFileDevice::WriteOwner));
    QVERIFY(!promptPermissions.testFlag(QFileDevice::ReadGroup));
    QVERIFY(!promptPermissions.testFlag(QFileDevice::WriteGroup));
    QVERIFY(!promptPermissions.testFlag(QFileDevice::ReadOther));
    QVERIFY(!promptPermissions.testFlag(QFileDevice::WriteOther));
    QVERIFY(!WorkflowStore::saveWorkgroupReviewSystemPrompt(QString(WorkflowStore::MaxText + 1, QLatin1Char('x'))));
    const auto systemPromptCommand = WorkflowStore::workgroupReviewCommand(
        QStringLiteral("review-tool --append-system-prompt-file \\(codeReviewSystemPromptFile) \\(codeReviewPrompt)"),
        QStringLiteral("review this"), {}, QStringLiteral("/tmp/system' prompt.md"));
    QCOMPARE(systemPromptCommand,
        QStringLiteral("review-tool --append-system-prompt-file '/tmp/system'\\'' prompt.md' 'review this'"));
    QVERIFY(WorkflowStore::workgroupReviewCommand(
        QStringLiteral("review-tool \\(codeReviewSystemPromptFile) \\(codeReviewPrompt)"), QStringLiteral("review this"), {}, {}).isEmpty());
    const auto settingsFile = WorkflowStore::workgroupReviewSettingsFile();
    QVERIFY(!settingsFile.isEmpty());
    const auto settingsPermissions = QFileInfo(settingsFile).permissions();
    QVERIFY(settingsPermissions.testFlag(QFileDevice::ReadOwner));
    QVERIFY(settingsPermissions.testFlag(QFileDevice::WriteOwner));
    QVERIFY(!settingsPermissions.testFlag(QFileDevice::ReadGroup));
    QVERIFY(!settingsPermissions.testFlag(QFileDevice::WriteGroup));
    QVERIFY(!settingsPermissions.testFlag(QFileDevice::ReadOther));
    QVERIFY(!settingsPermissions.testFlag(QFileDevice::WriteOther));
    QFile settings{settingsFile};
    QVERIFY(settings.open(QIODevice::ReadOnly));
    const auto settingsJson = QJsonDocument::fromJson(settings.readAll());
    QVERIFY(settingsJson.isObject());
    const auto allowedCommands = settingsJson.object().value(QStringLiteral("permissions")).toObject()
                                     .value(QStringLiteral("allow")).toArray();
    QCOMPARE(allowedCommands.size(), 2);
    QCOMPARE(allowedCommands.at(0).toString(), QStringLiteral("Bash(kwing --workgroup-review-add-clipping *)"));
    QCOMPARE(allowedCommands.at(1).toString(), QStringLiteral("Bash(kwing --workgroup-review-delete-clipping *)"));
    const auto settingsCommand = WorkflowStore::workgroupReviewCommand(
        QStringLiteral("review-tool --settings \\(codeReviewSettingsFile) \\(codeReviewPrompt)"),
        QStringLiteral("review this"), {}, {}, QStringLiteral("/tmp/review' settings.json"));
    QCOMPARE(settingsCommand, QStringLiteral("review-tool --settings '/tmp/review'\\'' settings.json' 'review this'"));
    QVERIFY(WorkflowStore::workgroupReviewCommand(
        QStringLiteral("review-tool --settings \\(codeReviewSettingsFile) \\(codeReviewPrompt)"), QStringLiteral("review this"), {}, {}, {}).isEmpty());
    const auto previousModel = WorkflowStore::workgroupReviewModel();
    const auto restoreModel = qScopeGuard([previousModel] { (void)WorkflowStore::saveWorkgroupReviewModel(previousModel); });
    QVERIFY(WorkflowStore::saveWorkgroupReviewModel(QStringLiteral("opus")));
    QCOMPARE(WorkflowStore::workgroupReviewModel(), QStringLiteral("opus"));
    QVERIFY(WorkflowStore::saveWorkgroupReviewModel(previousModel));
}

void TabModelTest::workgroupGitNavigatorAndFileCommand()
{
#ifdef Q_OS_WIN
    QSKIP("Git navigator shell commands are qualified on POSIX sessions.");
#endif
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto git = [&](const QStringList &arguments) {
        QProcess process;
        process.start(QStringLiteral("git"), QStringList{QStringLiteral("-C"), directory.path()} + arguments);
        return process.waitForStarted() && process.waitForFinished(5000) && process.exitCode() == 0;
    };
    QVERIFY(git({QStringLiteral("init"), QStringLiteral("-q")}));
    QVERIFY(git({QStringLiteral("config"), QStringLiteral("user.name"), QStringLiteral("KwiNG Test")}));
    QVERIFY(git({QStringLiteral("config"), QStringLiteral("user.email"), QStringLiteral("kwing-test@example.invalid")}));
    QVERIFY(git({QStringLiteral("config"), QStringLiteral("commit.gpgsign"), QStringLiteral("false")}));
    const auto trackedPath = QStringLiteral("tracked file 'one.txt");
    QFile tracked(directory.filePath(trackedPath));
    QVERIFY(tracked.open(QIODevice::WriteOnly));
    QCOMPARE(tracked.write("before"), qint64(6));
    tracked.close();
    QVERIFY(git({QStringLiteral("add"), QStringLiteral("--"), trackedPath}));
    QVERIFY(git({QStringLiteral("commit"), QStringLiteral("-qm"), QStringLiteral("baseline")}));
    QVERIFY(tracked.open(QIODevice::Append));
    QCOMPARE(tracked.write(" after"), qint64(6));
    tracked.close();
    QFile untracked(directory.filePath(QStringLiteral("untracked file.txt")));
    QVERIFY(untracked.open(QIODevice::WriteOnly));
    QCOMPARE(untracked.write("untracked"), qint64(9));
    untracked.close();

    TerminalSettings settings;
    settings.setDefaultPreset(m_shellPreset);
    TerminalPresets presets{&settings};
    TabModel model{&settings, &presets};
    QVERIFY(model.launchTab({.directory = directory.path()}));
    auto *main = model.currentSession();
    QTRY_COMPARE(main->state(), Session::State::Running);
    const auto workgroupName = QStringLiteral("Git navigator ") + QUuid::createUuid().toString(QUuid::WithoutBraces);
    const auto cleanup = qScopeGuard([&] {
        if (!model.activeWorkgroup(main).isEmpty()) model.exitWorkgroup(main);
        const auto recipes = model.workgroupRecipes();
        const auto recipe = std::find_if(recipes.cbegin(), recipes.cend(), [&](const QVariant &row) {
            return row.toMap().value(QStringLiteral("name")).toString() == workgroupName;
        });
        if (recipe != recipes.cend())
            model.removeWorkgroupRecipe(workgroupName, recipe->toMap().value(QStringLiteral("revision")).toString());
    });
    const QVariantList sessions{QVariantMap{
        {QStringLiteral("kind"), QStringLiteral("peer")}, {QStringLiteral("id"), QStringLiteral("files")},
        {QStringLiteral("name"), QStringLiteral("Files")}, {QStringLiteral("command"), QStringLiteral("sleep 30")},
        {QStringLiteral("fileCommand"), QStringLiteral("git diff \\(gitBase) -- \\(file)")}}};
    auto invalidSessions = sessions;
    auto invalidFileCommand = invalidSessions.first().toMap();
    invalidFileCommand.insert(QStringLiteral("fileCommand"), QStringLiteral("git diff \\(gitBase)"));
    invalidSessions[0] = invalidFileCommand;
    QVERIFY(!model.saveWorkgroupRecipe(workgroupName + QStringLiteral(" invalid"), invalidSessions, {}));
    auto hiddenFileCommand = sessions;
    auto hiddenFileEntry = hiddenFileCommand.first().toMap();
    hiddenFileEntry.insert(QStringLiteral("toolbarItems"), QStringList{QStringLiteral("clippings")});
    hiddenFileCommand[0] = hiddenFileEntry;
    QVERIFY(!model.saveWorkgroupRecipe(workgroupName + QStringLiteral(" hidden file command"), hiddenFileCommand, {}));
    const QStringList mainToolbarItems{QStringLiteral("peer-switcher"), QStringLiteral("git-navigator"), QStringLiteral("clippings")};
    const auto mainCommandMarker = directory.filePath(QStringLiteral("main file-command output.txt"));
    const auto mainFileCommand = QStringLiteral("printf main:%s \\(file) >> %1").arg(KShell::quoteArg(mainCommandMarker));
    QVERIFY(!model.saveWorkgroupRecipe(workgroupName + QStringLiteral(" file command without navigator"), sessions, {},
        false, false, {QStringLiteral("clippings")}, true, {}, mainFileCommand));
    QVERIFY(model.saveWorkgroupRecipe(workgroupName, sessions, {}, false, false, mainToolbarItems, true, {}, mainFileCommand));
    QVERIFY(model.enterWorkgroup(main, workgroupName));
    auto *peer = model.tabForSession(main)->paneForSession(main)->peerSessions().at(1).value<TerminalSession *>();
    QVERIFY(peer);
    QTRY_COMPARE(peer->state(), Session::State::Running);
    const auto savedRecipes = model.workgroupRecipes();
    const auto savedRecipe = std::find_if(savedRecipes.cbegin(), savedRecipes.cend(), [&](const QVariant &row) {
        return row.toMap().value(QStringLiteral("name")).toString() == workgroupName;
    });
    QVERIFY(savedRecipe != savedRecipes.cend());
    QVERIFY(!savedRecipe->toMap().value(QStringLiteral("mainFileCommand")).toString().isEmpty());
    QSignalSpy snapshots(&model, &TabModel::workgroupGitSnapshotReady);
    const auto request = model.refreshWorkgroupGitSnapshot(peer, QStringLiteral("HEAD"));
    QVERIFY(request > 0);
    QTRY_VERIFY_WITH_TIMEOUT(snapshots.count() > 0, 10000);
    const auto arguments = snapshots.takeFirst();
    QCOMPARE(arguments.at(0).value<TerminalSession *>(), peer);
    QCOMPARE(arguments.at(1).toULongLong(), request);
    const auto snapshot = arguments.at(2).toMap();
    QVERIFY(snapshot.value(QStringLiteral("ok")).toBool());
    QVERIFY(!snapshot.value(QStringLiteral("branch")).toString().isEmpty());
    QVERIFY(model.copyWorkgroupGitBranch(peer, snapshot.value(QStringLiteral("branch")).toString()));
    QCOMPARE(QGuiApplication::clipboard()->text(), snapshot.value(QStringLiteral("branch")).toString());
    const auto files = snapshot.value(QStringLiteral("files")).toStringList();
    QVERIFY(files.contains(trackedPath));
    QVERIFY(files.contains(QStringLiteral("untracked file.txt")));
    const auto baseOid = snapshot.value(QStringLiteral("baseOid")).toString();
    QVERIFY(!baseOid.isEmpty());
    const auto preview = model.previewWorkgroupFileCommand(peer, trackedPath, baseOid);
    QCOMPARE(preview, QStringLiteral("git diff '") + baseOid + QStringLiteral("' -- 'tracked file '\\''one.txt'"));
    const auto sideEffect = directory.filePath(QStringLiteral("file-command-side-effect"));
    const auto hostileFile = QStringLiteral("input'; touch %1; echo '").arg(sideEffect);
    const auto quotedFileCommand = WorkflowStore::workgroupFileCommand(QStringLiteral("printf %s \\(file)"), hostileFile, baseOid);
    QVERIFY(!quotedFileCommand.isEmpty());
    QProcess quotedFileWorker;
    quotedFileWorker.start(QStringLiteral("/bin/sh"), {QStringLiteral("-lc"), quotedFileCommand});
    QVERIFY(quotedFileWorker.waitForStarted());
    QVERIFY(quotedFileWorker.waitForFinished(5000));
    QCOMPARE(QString::fromUtf8(quotedFileWorker.readAllStandardOutput()), hostileFile);
    QVERIFY(!QFileInfo::exists(sideEffect));
    const auto mainPreview = model.previewWorkgroupFileCommand(main, trackedPath, baseOid);
    QVERIFY(mainPreview.startsWith(QStringLiteral("printf main:%s ")));
    QVERIFY(mainPreview.contains(KShell::quoteArg(trackedPath)));
    QVERIFY(model.runWorkgroupFileCommand(main, trackedPath, baseOid));
    const auto readMainCommandOutput = [&] {
        QFile file(mainCommandMarker);
        if (!file.open(QIODevice::ReadOnly)) return QString{};
        return QString::fromUtf8(file.readAll());
    };
    QTRY_COMPARE_WITH_TIMEOUT(readMainCommandOutput(), QStringLiteral("main:") + trackedPath, 10000);
    QVERIFY(WorkflowStore::workgroupFileCommand(QStringLiteral("git show \\(file)"), QStringLiteral("../escape"), baseOid).isEmpty());
    QVERIFY(WorkflowStore::workgroupFileCommand(QStringLiteral("git show \\(file)"), trackedPath, QStringLiteral("HEAD")).isEmpty());
    peer->setReadOnly(true);
    QVERIFY(!model.runWorkgroupFileCommand(peer, trackedPath, baseOid));
    peer->setReadOnly(false);
    peer->setPrivatePane(true);
    QVERIFY(!model.workgroupGitSupported(peer));
    QVERIFY(model.previewWorkgroupFileCommand(peer, trackedPath, baseOid).isEmpty());
    QVERIFY(!model.runWorkgroupFileCommand(peer, trackedPath, baseOid));
    QVERIFY(!model.copyWorkgroupGitBranch(peer, snapshot.value(QStringLiteral("branch")).toString()));
    peer->setPrivatePane(false);
    QVERIFY(model.exitWorkgroup(peer));
    const auto recipes = model.workgroupRecipes();
    const auto recipe = std::find_if(recipes.cbegin(), recipes.cend(), [&](const QVariant &row) {
        return row.toMap().value(QStringLiteral("name")).toString() == workgroupName;
    });
    QVERIFY(recipe != recipes.cend());
    QVERIFY(model.removeWorkgroupRecipe(workgroupName, recipe->toMap().value(QStringLiteral("revision")).toString()));
}

void TabModelTest::workgroupAutomaticReviewStartsOnIdle()
{
#ifdef Q_OS_WIN
    QSKIP("Automatic Workgroup review currently uses local POSIX shell sessions.");
#endif
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    TerminalSettings settings;
    settings.setDefaultPreset(m_shellPreset);
    TerminalPresets presets{&settings};
    TabModel model{&settings, &presets};
    QVERIFY(model.launchTab({.directory = directory.path()}));
    auto *main = model.currentSession();
    QTRY_COMPARE(main->state(), Session::State::Running);

    const auto workgroupName = QStringLiteral("Automatic review ") + QUuid::createUuid().toString(QUuid::WithoutBraces);
    const auto promptName = QStringLiteral("Auto-") + QUuid::createUuid().toString(QUuid::WithoutBraces);
    const QString prompt = QStringLiteral("Check the working tree for unsafe path handling.");
    const auto markerPath = directory.filePath(QStringLiteral("reviews.txt"));
    const auto reviewCommand = QStringLiteral("sleep 3; printf '%s\\n' \\(codeReviewPrompt) >> %1").arg(KShell::quoteArg(markerPath));
    const QVariantMap reviewEntry{{QStringLiteral("kind"), QStringLiteral("peer")},
                                  {QStringLiteral("id"), QStringLiteral("review")},
                                  {QStringLiteral("name"), QStringLiteral("Review")},
                                  {QStringLiteral("command"), reviewCommand},
                                  {QStringLiteral("mode"), QStringLiteral("code-review")},
                                  {QStringLiteral("toolbarItems"), QStringList{QStringLiteral("auto-send-clippings")}}};
    const QStringList mainToolbarItems{QStringLiteral("peer-switcher"), QStringLiteral("auto-review")};
    const auto cleanup = qScopeGuard([&] {
        if (!model.activeWorkgroup(main).isEmpty()) model.exitWorkgroup(main);
        const auto recipes = model.workgroupRecipes();
        const auto recipe = std::find_if(recipes.cbegin(), recipes.cend(), [&](const QVariant &row) {
            return row.toMap().value(QStringLiteral("name")).toString() == workgroupName;
        });
        if (recipe != recipes.cend())
            model.removeWorkgroupRecipe(workgroupName, recipe->toMap().value(QStringLiteral("revision")).toString());
        (void)WorkflowStore::removeWorkgroupReviewPrompt(promptName);
    });

    QVERIFY(WorkflowStore::saveWorkgroupReviewPrompt(promptName, prompt));
    const QVariantMap regularEntry{{QStringLiteral("kind"), QStringLiteral("peer")},
                                   {QStringLiteral("id"), QStringLiteral("regular")},
                                   {QStringLiteral("name"), QStringLiteral("Shell")},
                                   {QStringLiteral("command"), QStringLiteral("sleep 30")}};
    QVERIFY(!model.saveWorkgroupRecipe(workgroupName + QStringLiteral(" without review"), {regularEntry}, {}, true));
    const QVariantMap secondReviewEntry{{QStringLiteral("kind"), QStringLiteral("peer")},
                                        {QStringLiteral("id"), QStringLiteral("review-two")},
                                        {QStringLiteral("name"), QStringLiteral("Second review")},
                                        {QStringLiteral("command"), QStringLiteral("true")},
                                        {QStringLiteral("mode"), QStringLiteral("code-review")}};
    QVERIFY(!model.saveWorkgroupRecipe(workgroupName + QStringLiteral(" with two reviews"), {reviewEntry, secondReviewEntry}, {}, true));
    QVERIFY(model.saveWorkgroupRecipe(workgroupName, {reviewEntry}, {}, true, false, mainToolbarItems, true));
    QVERIFY(main->sendInput(QStringLiteral("sleep 30\n")));
    QTRY_VERIFY_WITH_TIMEOUT(main->isBusy(), 5000);

    QSignalSpy promptRequests(&model, &TabModel::workgroupReviewPromptRequested);
    QVERIFY(model.enterWorkgroup(main, workgroupName));
    QCOMPARE(promptRequests.count(), 0);
    auto *review = model.tabForSession(main)->paneForSession(main)->peerSessions().at(1).value<TerminalSession *>();
    QVERIFY(review);
    QTRY_COMPARE(review->state(), Session::State::Running);
    QCOMPARE(model.workgroupToolbarItems(main), mainToolbarItems);
    QCOMPARE(model.workgroupToolbarItems(review), QStringList{QStringLiteral("auto-send-clippings")});
    QVERIFY(model.workgroupAutoReviewWhenIdle(main));
    QVERIFY(!model.workgroupAutoSendClippingsWhenIdle(review));
    QVERIFY(model.canSetWorkgroupAutoReviewWhenIdle(main));
    QVERIFY(model.canSetWorkgroupAutoSendClippingsWhenIdle(review));
    QVERIFY(model.setWorkgroupAutoReviewWhenIdle(main, false));
    QVERIFY(!model.workgroupAutoReviewWhenIdle(main));
    QVERIFY(model.setWorkgroupAutoReviewWhenIdle(main, true));
    QVERIFY(model.workgroupAutoReviewWhenIdle(main));
    QVERIFY(model.setWorkgroupAutoSendClippingsWhenIdle(review, true));
    QVERIFY(model.workgroupAutoSendClippingsWhenIdle(review));
    QVERIFY(model.setWorkgroupAutoSendClippingsWhenIdle(review, false));
    QVERIFY(!model.workgroupAutoSendClippingsWhenIdle(review));
    auto updatedRecipe = model.workgroupRecipes();
    auto savedRecipe = std::find_if(updatedRecipe.cbegin(), updatedRecipe.cend(), [&](const QVariant &entry) {
        return entry.toMap().value(QStringLiteral("name")).toString() == workgroupName;
    });
    QVERIFY(savedRecipe != updatedRecipe.cend());
    QVERIFY(savedRecipe->toMap().value(QStringLiteral("autoReviewWhenIdle")).toBool());
    QVERIFY(!savedRecipe->toMap().value(QStringLiteral("autoSendClippingsWhenIdle")).toBool());

    const auto markerLines = [&] {
        QFile marker(markerPath);
        if (!marker.open(QIODevice::ReadOnly)) return QStringList{};
        return QString::fromUtf8(marker.readAll()).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    };
    QVERIFY(main->sendInput(QStringLiteral("\x03")));
    QTRY_VERIFY_WITH_TIMEOUT(!main->isBusy(), 5000);
    QTRY_VERIFY_WITH_TIMEOUT(review->isBusy(), 5000);

    // A second main-session idle transition while review is running must not
    // queue another copy of the same review command.
    QVERIFY(main->sendInput(QStringLiteral("sleep 2\n")));
    QTRY_VERIFY_WITH_TIMEOUT(main->isBusy(), 5000);
    QTRY_VERIFY_WITH_TIMEOUT(!main->isBusy(), 5000);
    QTRY_VERIFY_WITH_TIMEOUT(!review->isBusy(), 10000);
    QTRY_COMPARE_WITH_TIMEOUT(markerLines().size(), 1, 5000);
    QCOMPARE(markerLines().constFirst(), prompt);

    QVERIFY(main->sendInput(QStringLiteral("sleep 2\n")));
    QTRY_VERIFY_WITH_TIMEOUT(main->isBusy(), 5000);
    QTRY_VERIFY_WITH_TIMEOUT(!main->isBusy(), 5000);
    QTRY_VERIFY_WITH_TIMEOUT(review->isBusy(), 5000);
    QTRY_VERIFY_WITH_TIMEOUT(!review->isBusy(), 10000);
    QTRY_COMPARE_WITH_TIMEOUT(markerLines().size(), 2, 5000);
    QCOMPARE(markerLines(), QStringList({prompt, prompt}));

    updatedRecipe = model.workgroupRecipes();
    savedRecipe = std::find_if(updatedRecipe.cbegin(), updatedRecipe.cend(), [&](const QVariant &entry) {
        return entry.toMap().value(QStringLiteral("name")).toString() == workgroupName;
    });
    QVERIFY(savedRecipe != updatedRecipe.cend());
    const QStringList externallyUpdatedToolbar{QStringLiteral("peer-switcher"), QStringLiteral("auto-review"),
                                               QStringLiteral("clippings")};
    QVERIFY(model.saveWorkgroupRecipe(workgroupName, {reviewEntry}, savedRecipe->toMap().value(QStringLiteral("revision")).toString(),
                                      true, false, externallyUpdatedToolbar, true));
    QVERIFY(!model.canSetWorkgroupAutoReviewWhenIdle(main));
    QVERIFY(!model.setWorkgroupAutoReviewWhenIdle(main, false)); // An external recipe edit makes the active revision stale.
}

void TabModelTest::workgroupClippingsShareAndAutoSendOnce()
{
#ifdef Q_OS_WIN
    QSKIP("Workgroup clipping transport currently uses POSIX shell sessions.");
#endif
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    TerminalSettings settings;
    settings.setDefaultPreset(m_shellPreset);
    TerminalPresets presets{&settings};
    TabModel model{&settings, &presets};
    QVERIFY(model.launchTab({.directory = directory.path()}));
    auto *main = model.currentSession();
    QTRY_COMPARE(main->state(), Session::State::Running);
    const auto workgroupName = QStringLiteral("Clippings ") + QUuid::createUuid().toString(QUuid::WithoutBraces);
    const auto markerPath = directory.filePath(QStringLiteral("sent-clippings.txt"));
    const auto reviewCommand = QStringLiteral("sleep 2; printf %s \\(codeReviewPrompt) >/dev/null");
    const QVariantMap reviewEntry{{QStringLiteral("kind"), QStringLiteral("peer")},
                                  {QStringLiteral("id"), QStringLiteral("review")},
                                  {QStringLiteral("name"), QStringLiteral("Review")},
                                  {QStringLiteral("command"), reviewCommand},
                                  {QStringLiteral("mode"), QStringLiteral("code-review")}};
    const auto cleanup = qScopeGuard([&] {
        if (!model.activeWorkgroup(main).isEmpty()) model.exitWorkgroup(main);
        const auto recipes = model.workgroupRecipes();
        const auto recipe = std::find_if(recipes.cbegin(), recipes.cend(), [&](const QVariant &row) {
            return row.toMap().value(QStringLiteral("name")).toString() == workgroupName;
        });
        if (recipe != recipes.cend())
            model.removeWorkgroupRecipe(workgroupName, recipe->toMap().value(QStringLiteral("revision")).toString());
    });

    QVERIFY(model.saveWorkgroupRecipe(workgroupName, {reviewEntry}, {}, true, true));
    QVERIFY(main->sendInput(QStringLiteral("sleep 30\n")));
    QTRY_VERIFY_WITH_TIMEOUT(main->isBusy(), 5000);
    QVERIFY(model.enterWorkgroup(main, workgroupName));
    auto *review = model.tabForSession(main)->paneForSession(main)->peerSessions().at(1).value<TerminalSession *>();
    QVERIFY(review);
    QVERIFY(model.workgroupAutoSendClippingsWhenIdle(review));
    QTRY_COMPARE(review->state(), Session::State::Running);
    const auto privateSourceId = model.addWorkgroupClipping(review, QStringLiteral("Temporary"), QStringLiteral("removed on privacy"));
    QVERIFY(!privateSourceId.isEmpty());

    review->setPrivatePane(true);
    QVERIFY(model.workgroupClippings(main).isEmpty());
    QVERIFY(model.addWorkgroupClipping(review, QStringLiteral("Private"), QStringLiteral("must not escape")).isEmpty());
    review->setPrivatePane(false);
    const auto firstCommand = QStringLiteral("printf x >> %1").arg(KShell::quoteArg(markerPath));
    const auto firstId = model.addWorkgroupClipping(review, {}, firstCommand);
    QVERIFY(!firstId.isEmpty());
    const auto shared = model.workgroupClippings(main);
    QCOMPARE(shared.size(), 1);
    QCOMPARE(shared.first().toMap().value(QStringLiteral("id")).toString(), firstId);
    QCOMPARE(shared.first().toMap().value(QStringLiteral("type")).toString(), QStringLiteral("Note"));
    QVERIFY(model.copyWorkgroupClippings(main, {firstId}));
    QCOMPARE(QGuiApplication::clipboard()->text(), firstCommand);

    main->setReadOnly(true);
    QVERIFY(!model.sendWorkgroupClippings(main, {firstId}));
    main->setReadOnly(false);
    QVERIFY(main->sendInput(QStringLiteral("\x03")));
    QTRY_VERIFY_WITH_TIMEOUT(!main->isBusy(), 5000);
    QTRY_VERIFY_WITH_TIMEOUT(review->isBusy(), 5000);
    QTRY_VERIFY_WITH_TIMEOUT(!review->isBusy(), 5000);
    QTRY_VERIFY_WITH_TIMEOUT(model.workgroupClippings(main).first().toMap().value(QStringLiteral("sentToMain")).toBool(), 5000);
    QVERIFY(!QFileInfo::exists(markerPath)); // Auto-send pastes the clipping but does not press Enter.
    QVERIFY(main->sendInput(QStringLiteral("\n")));
    QTRY_VERIFY_WITH_TIMEOUT(QFileInfo::exists(markerPath), 5000);
    auto readMarker = [&] {
        QFile file(markerPath);
        if (!file.open(QIODevice::ReadOnly)) return QByteArray{};
        return file.readAll();
    };
    QTRY_COMPARE_WITH_TIMEOUT(readMarker(), QByteArrayLiteral("x"), 5000);

    const auto secondCommand = QStringLiteral("printf y >> %1").arg(KShell::quoteArg(markerPath));
    const auto secondId = model.addWorkgroupClipping(review, {}, secondCommand);
    QVERIFY(!secondId.isEmpty());
    QVERIFY(main->sendInput(QStringLiteral("sleep 4\n")));
    QTRY_VERIFY_WITH_TIMEOUT(main->isBusy(), 8000);
    QTRY_VERIFY_WITH_TIMEOUT(!main->isBusy(), 8000);
    QTRY_VERIFY_WITH_TIMEOUT(review->isBusy(), 5000);
    QTRY_VERIFY_WITH_TIMEOUT(!review->isBusy(), 5000);
    QTRY_VERIFY_WITH_TIMEOUT(model.workgroupClippings(main).last().toMap().value(QStringLiteral("sentToMain")).toBool(), 5000);
    QVERIFY(main->sendInput(QStringLiteral("\n")));
    QTRY_COMPARE_WITH_TIMEOUT(readMarker(), QByteArrayLiteral("xy"), 5000);
    QCOMPARE(model.workgroupClippings(review).size(), 2);
    QVERIFY(model.removeWorkgroupClipping(main, firstId));
    QCOMPARE(model.workgroupClippings(review).size(), 1);
    QVERIFY(model.archiveWorkgroupClippings(review));
    QCOMPARE(model.workgroupClippings(main).size(), 0);
    auto archiveStatus = model.workgroupClippingArchiveStatus(main);
    QVERIFY(archiveStatus.value(QStringLiteral("live")).toBool());
    QCOMPARE(archiveStatus.value(QStringLiteral("count")).toInt(), 1);
    QVERIFY(model.previousWorkgroupClippingArchive(main));
    archiveStatus = model.workgroupClippingArchiveStatus(review);
    QVERIFY(!archiveStatus.value(QStringLiteral("live")).toBool());
    QCOMPARE(archiveStatus.value(QStringLiteral("index")).toInt(), 1);
    QCOMPARE(model.workgroupClippings(main).size(), 1);
    QCOMPARE(model.workgroupClippings(main).first().toMap().value(QStringLiteral("id")).toString(), secondId);
    QVERIFY(!model.removeWorkgroupClipping(main, secondId));
    QVERIFY(model.copyWorkgroupClippings(main, {secondId}));
    QCOMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("printf y >> %1").arg(KShell::quoteArg(markerPath)));
    QVERIFY(model.nextWorkgroupClippingArchive(review));
    QVERIFY(model.workgroupClippingArchiveStatus(main).value(QStringLiteral("live")).toBool());
    QVERIFY(model.workgroupClippings(main).isEmpty());

    const auto thirdId = model.addTypedWorkgroupClipping(review, QStringLiteral("Code Review Comment"),
                                                          QStringLiteral("Third"), QStringLiteral("kept in next snapshot"));
    QVERIFY(!thirdId.isEmpty());
    QVERIFY(model.archiveWorkgroupClippings(main));
    QCOMPARE(model.workgroupClippingArchiveStatus(main).value(QStringLiteral("count")).toInt(), 2);
    QVERIFY(WorkflowStore::workgroupClippingArchives(workgroupName, QStringLiteral("stale revision")).isEmpty());
    const auto archiveKey = QCryptographicHash::hash(workgroupName.toUtf8(), QCryptographicHash::Sha256).toHex();
    const auto archivePath = QDir(QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation))
        .filePath(QStringLiteral("workgroup-clipping-archives/%1.json").arg(QString::fromLatin1(archiveKey)));
    const QFileInfo archiveInfo(archivePath);
    QVERIFY(archiveInfo.isFile());
    const auto archivePermissions = archiveInfo.permissions();
    QVERIFY(archivePermissions.testFlag(QFileDevice::ReadOwner));
    QVERIFY(archivePermissions.testFlag(QFileDevice::WriteOwner));
    QVERIFY(!archivePermissions.testFlag(QFileDevice::ReadGroup));
    QVERIFY(!archivePermissions.testFlag(QFileDevice::WriteGroup));
    QVERIFY(!archivePermissions.testFlag(QFileDevice::ReadOther));
    QVERIFY(!archivePermissions.testFlag(QFileDevice::WriteOther));
    QVERIFY(model.previousWorkgroupClippingArchive(main));
    QCOMPARE(model.workgroupClippings(main).first().toMap().value(QStringLiteral("id")).toString(), thirdId);
    QCOMPARE(model.workgroupClippings(main).first().toMap().value(QStringLiteral("type")).toString(),
             QStringLiteral("Code Review Comment"));
    QVERIFY(model.previousWorkgroupClippingArchive(main));
    QCOMPARE(model.workgroupClippings(main).first().toMap().value(QStringLiteral("id")).toString(), secondId);
    QVERIFY(model.nextWorkgroupClippingArchive(main));
    QCOMPARE(model.workgroupClippings(main).first().toMap().value(QStringLiteral("id")).toString(), thirdId);
    QVERIFY(model.nextWorkgroupClippingArchive(main));
    QVERIFY(model.workgroupClippingArchiveStatus(main).value(QStringLiteral("live")).toBool());
    QVERIFY(model.exitWorkgroup(review));
    QVERIFY(model.activeWorkgroup(main).isEmpty());
    QVERIFY(model.enterWorkgroup(main, workgroupName));
    review = model.tabForSession(main)->paneForSession(main)->peerSessions().at(1).value<TerminalSession *>();
    QVERIFY(review);
    QTRY_COMPARE(review->state(), Session::State::Running);
    QCOMPARE(model.workgroupClippingArchiveStatus(main).value(QStringLiteral("count")).toInt(), 2);
    QVERIFY(model.previousWorkgroupClippingArchive(main));
    QCOMPARE(model.workgroupClippings(main).first().toMap().value(QStringLiteral("id")).toString(), thirdId);
    QVERIFY(model.previousWorkgroupClippingArchive(review));
    QCOMPARE(model.workgroupClippings(main).first().toMap().value(QStringLiteral("id")).toString(), secondId);
    QVERIFY(model.nextWorkgroupClippingArchive(main));
    QCOMPARE(model.workgroupClippings(main).first().toMap().value(QStringLiteral("id")).toString(), thirdId);
    QVERIFY(model.nextWorkgroupClippingArchive(main));
    QVERIFY(model.workgroupClippingArchiveStatus(main).value(QStringLiteral("live")).toBool());

    const auto privateArchiveId = model.addTypedWorkgroupClipping(review, QStringLiteral("Private"),
        QStringLiteral("Removed later"), QStringLiteral("This archived entry is removed with its source pane."));
    QVERIFY(!privateArchiveId.isEmpty());
    QVERIFY(model.archiveWorkgroupClippings(main));
    QCOMPARE(model.workgroupClippingArchiveStatus(main).value(QStringLiteral("count")).toInt(), 3);
    review->setPrivatePane(true);
    QCOMPARE(model.workgroupClippingArchiveStatus(main).value(QStringLiteral("count")).toInt(), 2);
    QVERIFY(model.exitWorkgroup(main));
    const auto savedRecipes = model.workgroupRecipes();
    const auto savedRecipe = std::find_if(savedRecipes.cbegin(), savedRecipes.cend(), [&](const QVariant &row) {
        return row.toMap().value(QStringLiteral("name")).toString() == workgroupName;
    });
    QVERIFY(savedRecipe != savedRecipes.cend());
    QVERIFY(model.removeWorkgroupRecipe(workgroupName, savedRecipe->toMap().value(QStringLiteral("revision")).toString()));
    QVERIFY(!QFileInfo::exists(archivePath));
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

void TabModelTest::inputBuffering()
{
    TerminalSettings settings;
    settings.setDefaultPreset(m_shellPreset);
    TerminalPresets presets{&settings};
    TabModel model{&settings, &presets};
    QVERIFY(model.launchTab({.directory = QDir::tempPath()}));
    auto *session = model.currentSession();
    QTRY_COMPARE(session->state(), Session::State::Running);

    QVERIFY(session->validOutputWatchAction(QStringLiteral("buffer-input"), QStringLiteral("start"), {}));
    QVERIFY(session->validOutputWatchAction(QStringLiteral("buffer-input"), QStringLiteral("stop"), {}));
    QVERIFY(!session->validOutputWatchAction(QStringLiteral("buffer-input"), QStringLiteral("toggle"), {}));
    QVERIFY(!session->validOutputWatchAction(QStringLiteral("buffer-input"), QStringLiteral("start"), QStringLiteral("input")));
    QVERIFY(session->addConfiguredRegexOutputRule(QStringLiteral("Start buffering"),QStringLiteral("BUFFER_START"),false,
        QStringLiteral("buffer-input"),QStringLiteral("start"),{},false));
    QVERIFY(session->addConfiguredRegexOutputRule(QStringLiteral("Stop buffering"),QStringLiteral("BUFFER_STOP"),false,
        QStringLiteral("buffer-input"),QStringLiteral("stop"),{},false));

    QSignalSpy output(session, &Session::outputChunkReceived);
    session->feed(QByteArrayLiteral("BUFFER_START\r\n"));
    QVERIFY(session->inputBuffering());
    const QString command = QStringLiteral("printf 'KWI_INPUT_BUFFER_FLUSHED\\n'\n");
    QVERIFY(session->sendInput(command));
    QCOMPARE(session->bufferedInputBytes(), qulonglong(command.toUtf8().size()));
    session->feed(QByteArrayLiteral("BUFFER_STOP\r\n"));
    QVERIFY(!session->inputBuffering());
    QCOMPARE(session->bufferedInputBytes(), 0ULL);
    QTRY_VERIFY([&output] {
        for (const auto &arguments : output) {
            if (arguments.first().toByteArray().contains("KWI_INPUT_BUFFER_FLUSHED")) return true;
        }
        return false;
    }());

    QVERIFY(session->setInputBuffering(true));
    QVERIFY(!session->sendInput(QString(64 * 1024 + 1, QLatin1Char('x'))));
    QCOMPARE(session->bufferedInputBytes(), 0ULL); // Oversized writes are rejected atomically.
    QVERIFY(session->inputBufferOverflowed());
    session->discardInputBuffer();
    QVERIFY(!session->inputBuffering());
    QCOMPARE(session->bufferedInputBytes(), 0ULL);
    QVERIFY(!session->inputBufferOverflowed());
    QVERIFY(session->addConfiguredEventOutputRule(QStringLiteral("Start buffering on bell"),QStringLiteral("bell"),{},false,
        QStringLiteral("buffer-input"),QStringLiteral("start"),{},false));
    Q_EMIT session->bell();
    QVERIFY(session->inputBuffering());
    QVERIFY(session->setInputBuffering(false));

    QVERIFY(session->setInputBuffering(true));
    QVERIFY(session->sendInput(QStringLiteral("private input")));
    session->setPrivatePane(true);
    QVERIFY(!session->inputBuffering());
    QCOMPARE(session->bufferedInputBytes(), 0ULL);
    session->setPrivatePane(false);

    QVERIFY(session->setInputBuffering(true));
    QVERIFY(session->sendInput(QStringLiteral("read-only input")));
    session->setReadOnly(true);
    QVERIFY(!session->inputBuffering());
    QCOMPARE(session->bufferedInputBytes(), 0ULL);
    QVERIFY(!session->setInputBuffering(true));
    session->setReadOnly(false);
    session->setHoldOpen(true);
    QVERIFY(session->setInputBuffering(true));
    QVERIFY(session->sendInput(QStringLiteral("pending until exit")));
    session->close();
    QTRY_VERIFY(session->isFinished());
    QVERIFY(!session->inputBuffering());
    QCOMPARE(session->bufferedInputBytes(), 0ULL);
}

void TabModelTest::outputWatchInjectedData()
{
    const auto decoded = WorkflowStore::expandOutputWatchInjectedData(
        QString::fromLatin1(R"(\a\b\e\n\r\t\x00\\\0:\1)"), {QStringLiteral("MATCH"), QStringLiteral("café")});
    QVERIFY(decoded.has_value());
    QByteArray expected;
    expected.append(char(7));
    expected.append(char(8));
    expected.append(char(0x1b));
    expected.append('\n');
    expected.append('\r');
    expected.append('\t');
    expected.append('\0');
    expected.append('\\');
    expected.append("MATCH:");
    expected.append(QStringLiteral("café").toUtf8());
    QCOMPARE(*decoded, expected);
    QVERIFY(WorkflowStore::validWatchAction(QStringLiteral("inject-data"), QStringLiteral(R"(\x1b[31m\x1b[0m\n)"), {}));
    QVERIFY(!WorkflowStore::validWatchAction(QStringLiteral("inject-data"), QStringLiteral(R"(\q)"), {}));
    QVERIFY(!WorkflowStore::validWatchAction(QStringLiteral("inject-data"), QStringLiteral(R"(\x1g)"), {}));
    QVERIFY(!WorkflowStore::expandOutputWatchInjectedData(QStringLiteral(R"(\0)"), {QString(1025, QLatin1Char('x'))}).has_value());

    TerminalSettings settings;
    settings.setDefaultPreset(m_shellPreset);
    TerminalPresets presets{&settings};
    TabModel model{&settings, &presets};
    QVERIFY(model.launchTab({.directory = QDir::tempPath()}));
    auto *session = model.currentSession();
    QVERIFY(session);
    QTRY_COMPARE(session->state(), Session::State::Running);
    QSignalSpy output(session, &Session::outputChunkReceived);
    QVERIFY(session->setInputBuffering(true));
    const auto pattern = QStringLiteral(R"(^INJECT_DATA: ([A-Z]+)\r?$)");
    const auto valueTemplate = QStringLiteral("printf 'KWI_INJECTED_%s\\\\n' '\\1'\\n");
    QVERIFY(session->addConfiguredRegexOutputRule(QStringLiteral("Inject bytes from match"), pattern, false,
        QStringLiteral("inject-data"), valueTemplate, {}, false));
    session->feed(QByteArrayLiteral("INJECT_DATA: READY\r\n"));
    const QByteArray expectedCommand("printf 'KWI_INJECTED_%s\\n' 'READY'\n");
    QTRY_COMPARE(session->bufferedInputBytes(), qulonglong(expectedCommand.size()));
    QVERIFY(session->setInputBuffering(false));
    QTRY_VERIFY([&output] {
        for (const auto &arguments : output) {
            if (arguments.first().toByteArray().contains("KWI_INJECTED_READY")) return true;
        }
        return false;
    }());
}

void TabModelTest::outputWatchRunCommand()
{
    QVERIFY(WorkflowStore::validWatchAction(QStringLiteral("run-command"), QStringLiteral("printf {1}"), {}));
    QVERIFY(!WorkflowStore::validWatchAction(QStringLiteral("run-command"), QStringLiteral("  "), {}));
    QVERIFY(!WorkflowStore::validWatchAction(QStringLiteral("run-command"), QStringLiteral("printf ready\n"), {}));

    TerminalSettings settings;
    settings.setDefaultPreset(m_shellPreset);
    TerminalPresets presets{&settings};
    TabModel model{&settings, &presets};
    QVERIFY(model.launchTab({.directory = QDir::tempPath()}));
    auto *session = model.currentSession();
    QVERIFY(session);
    QTRY_COMPARE(session->state(), Session::State::Running);
    QSignalSpy output(session, &Session::outputChunkReceived);
    QVERIFY(session->setInputBuffering(true));
    const auto pattern = QStringLiteral(R"(^RUN_COMMAND: ([A-Z]+)\r?$)");
    const auto valueTemplate = QStringLiteral("printf 'KWI_RUN_COMMAND_%s\\n' '{1}'");
    QVERIFY(session->addConfiguredRegexOutputRule(QStringLiteral("Run command from match"), pattern, false,
        QStringLiteral("run-command"), valueTemplate, {}, false));
    QVERIFY(session->addConfiguredEventOutputRule(QStringLiteral("Run event command"), QStringLiteral("bell"), {}, false,
        QStringLiteral("run-command"), QStringLiteral("printf 'KWI_RUN_EVENT\\n'"), {}, false));
    session->feed(QByteArrayLiteral("RUN_COMMAND: READY\r\n"));
    const QByteArray regexCommand("printf 'KWI_RUN_COMMAND_%s\\n' 'READY'\n");
    QTRY_COMPARE(session->bufferedInputBytes(), qulonglong(regexCommand.size()));
    Q_EMIT session->bell();
    const QByteArray eventCommand("printf 'KWI_RUN_EVENT\\n'\n");
    QTRY_COMPARE(session->bufferedInputBytes(), qulonglong(regexCommand.size() + eventCommand.size()));
    QVERIFY(session->setInputBuffering(false));
    QTRY_VERIFY([&output] {
        QByteArray received;
        for (const auto &arguments : output) received += arguments.first().toByteArray();
        return received.contains("KWI_RUN_COMMAND_READY") && received.contains("KWI_RUN_EVENT");
    }());
}

void TabModelTest::outputWatchNamedMarks()
{
    QVERIFY(WorkflowStore::validWatchAction(QStringLiteral("set-named-mark"), QStringLiteral("Build {1}"), {}));
    QVERIFY(!WorkflowStore::validWatchAction(QStringLiteral("set-named-mark"), QStringLiteral("Build {x}"), {}));
    QVERIFY(!WorkflowStore::validWatchAction(QStringLiteral("set-named-mark"), QStringLiteral("Build {1}"), QStringLiteral("unexpected")));
    QVERIFY(!WorkflowStore::validWatchAction(QStringLiteral("set-named-mark"), QString(101, QLatin1Char('x')), {}));

    TerminalSettings settings;
    settings.setDefaultPreset(m_shellPreset);
    TerminalPresets presets{&settings};
    TabModel model{&settings, &presets};
    QVERIFY(model.launchTab({.directory = QDir::tempPath()}));
    auto *session = model.currentSession();
    QVERIFY(session);
    QTRY_COMPARE(session->state(), Session::State::Running);
    const auto pattern = QStringLiteral(R"(^BUILD_MARK: ([A-Z0-9_-]+)\r?$)");
    QVERIFY(session->addConfiguredRegexOutputRule(QStringLiteral("Mark build output"), pattern, false,
        QStringLiteral("set-named-mark"), QStringLiteral("Build {1}"), {}, false));
    session->feed(QByteArrayLiteral("BUILD_MARK: RELEASE_42\r\n"));
    const auto marks = session->marks();
    QVERIFY(!marks.isEmpty());
    QCOMPARE(marks.constLast().toMap().value(QStringLiteral("name")).toString(), QStringLiteral("Build RELEASE_42"));

    QVERIFY(WorkflowStore::validWatchAction(QStringLiteral("fold-to-named-mark"), QStringLiteral("Build {1}"), {}));
    QVERIFY(!WorkflowStore::validWatchAction(QStringLiteral("fold-to-named-mark"), QStringLiteral("Build {x}"), {}));
    QVERIFY(!WorkflowStore::validWatchAction(QStringLiteral("fold-to-named-mark"), QStringLiteral("Build {1}"), QStringLiteral("unexpected")));
    QVERIFY(!session->addConfiguredComposedOutputRule(QStringLiteral("Invalid folded phrase"), {QStringLiteral("FATAL")},
        QStringLiteral("any"), false, QStringLiteral("fold-to-named-mark"), QStringLiteral("FoldBuild"), {}, false));
    QVERIFY(!session->addConfiguredEventOutputRule(QStringLiteral("Invalid folded event"), QStringLiteral("bell"), {}, false,
        QStringLiteral("fold-to-named-mark"), QStringLiteral("FoldBuild"), {}, false));
    QVERIFY(session->addConfiguredRegexOutputRule(QStringLiteral("Mark folded build output"), QStringLiteral(R"(^BUILD_FOLD_MARK: (.+)$)"), false,
        QStringLiteral("set-named-mark"), QStringLiteral("{1}"), {}, false));
    QVERIFY(session->addConfiguredRegexOutputRule(QStringLiteral("Fold completed build output"), QStringLiteral(R"(^FATAL: (.+)$)"), false,
        QStringLiteral("fold-to-named-mark"), QStringLiteral("FoldBuild"), {}, false));
    session->feed(QByteArrayLiteral("BUILD_FOLD_MARK: FoldBuild\r\n\x1b[31mcompile alpha"));
    session->feed(QByteArrayLiteral("\x1b[0m\r\ncompile beta\r\nFATAL: fai"));
    session->feed(QByteArrayLiteral("led\r\n"));

    GhosttyQt::Frame folded;
    QVERIFY(session->snapshot(folded));
    QVERIFY(folded.scrollTotal > 0);
    const auto foldRow = std::find_if(folded.foldIds.cbegin(), folded.foldIds.cend(), [](quint64 id) { return id != 0; });
    QVERIFY(foldRow != folded.foldIds.cend());
    const quint64 foldId = *foldRow;
    const qsizetype foldRowIndex = std::distance(folded.foldIds.cbegin(), foldRow);
    const auto foldedMarks = session->marks();
    const auto foldMark = std::find_if(foldedMarks.cbegin(), foldedMarks.cend(), [](const QVariant &mark) {
        return mark.toMap().value(QStringLiteral("name")).toString() == QLatin1String("FoldBuild");
    });
    QVERIFY(foldMark != foldedMarks.cend());
    bool validMarkId{};
    const quint64 foldMarkId = foldMark->toMap().value(QStringLiteral("id")).toString().toULongLong(&validMarkId);
    QVERIFY(validMarkId);
    const auto foldMarkRow = session->terminal()->historyRowForMark(foldMarkId);
    QVERIFY(foldMarkRow.has_value());
    QCOMPARE(folded.physicalRows.at(foldRowIndex), qint64(*foldMarkRow));
    QVERIFY(folded.physicalScrollOffset < quint64(session->terminal()->historyGridRows()));
    QVERIFY(folded.physicalRows.at(foldRowIndex) >= 0);
    QVERIFY(folded.physicalRows.at(foldRowIndex) < session->terminal()->historyGridRows());
    GhosttyQt::Frame nativeAtFoldOffset;
    QVERIFY(session->terminal()->snapshot(nativeAtFoldOffset));
    QCOMPARE(folded.physicalScrollOffset, nativeAtFoldOffset.scrollOffset);
    QString summary;
    for (const auto &row : folded.rows) for (const auto &cell : row) summary += cell.text;
    QVERIFY(summary.contains(QStringLiteral("lines folded to FoldBuild")));

    QVERIFY(session->terminal()->expandHistoryFold(foldId));
    GhosttyQt::Frame expanded, raw;
    QVERIFY(session->snapshot(expanded));
    QVERIFY(session->terminal()->snapshot(raw));
    QCOMPARE(expanded.rows, raw.rows);
    QCOMPARE(expanded.rowWrapped, raw.rowWrapped);
    QString restored;
    for (const auto &row : expanded.rows) for (const auto &cell : row) restored += cell.text;
    QVERIFY(restored.contains(QStringLiteral("compile alpha")));
    QVERIFY(restored.contains(QStringLiteral("FATAL: failed")));
}

void TabModelTest::outputWatchInteractiveAppSetting()
{
    TerminalSettings settings;
    settings.setDefaultPreset(m_shellPreset);
    TerminalPresets presets{&settings};
    TabModel model{&settings, &presets};
    QVERIFY(model.launchTab({.directory = QDir::tempPath()}));
    auto *session = model.currentSession();
    QVERIFY(session);
    QTRY_COMPARE(session->state(), Session::State::Running);

    QVERIFY(session->outputWatchesInInteractiveApps());
    QVERIFY(session->validOutputWatchAction(QStringLiteral("set-profile-setting"), QStringLiteral("off"),
        QStringLiteral("interactive-app-output-watches")));
    QVERIFY(session->validOutputWatchAction(QStringLiteral("set-profile-setting"), QStringLiteral("on"),
        QStringLiteral("interactive-app-output-watches")));
    QVERIFY(!session->validOutputWatchAction(QStringLiteral("set-profile-setting"), QStringLiteral("off"),
        QStringLiteral("all-triggers")));

    QVERIFY(session->addConfiguredRegexOutputRule(QStringLiteral("Disable interactive-app text watches"),
        QStringLiteral("NO_INTERACTIVE_WATCHES"), false, QStringLiteral("set-profile-setting"),
        QStringLiteral("off"), QStringLiteral("interactive-app-output-watches"), false));
    QVERIFY(session->addConfiguredRegexOutputRule(QStringLiteral("Record text watch"),
        QStringLiteral("ALT_WATCH"), false, QStringLiteral("set-variable"),
        QStringLiteral("seen"), QStringLiteral("test.alt.output"), false));
    QVERIFY(session->addConfiguredEventOutputRule(QStringLiteral("Keep event watch active"),
        QStringLiteral("bell"), {}, false, QStringLiteral("set-variable"), QStringLiteral("seen"),
        QStringLiteral("test.alt.event"), false));
    QVERIFY(session->addConfiguredComposedOutputRule(QStringLiteral("Do not join text across alternate screen"),
        {QStringLiteral("CROSS_BOUNDARY")}, QStringLiteral("any"), false, QStringLiteral("set-variable"),
        QStringLiteral("seen"), QStringLiteral("test.alt.cross-boundary"), false));

    session->feed(QByteArrayLiteral("NO_INTERACTIVE_WATCHES\r\n"));
    QVERIFY(!session->outputWatchesInInteractiveApps());
    session->feed(QByteArrayLiteral("CROSS_"));
    session->feed(QByteArrayLiteral("\x1b[?1049h"));
    session->feed(QByteArrayLiteral("BOUNDARYALT_WATCH\r\n\a"));
    QVERIFY(!session->outputWatchUserVariables().contains(QStringLiteral("test.alt.output")));
    QVERIFY(!session->outputWatchUserVariables().contains(QStringLiteral("test.alt.cross-boundary")));
    QCOMPARE(session->outputWatchUserVariables().value(QStringLiteral("test.alt.event")).toString(), QStringLiteral("seen"));
    session->feed(QByteArrayLiteral("\x1b[?1049l"));
    session->feed(QByteArrayLiteral("ALT_WATCH\r\n"));
    QCOMPARE(session->outputWatchUserVariables().value(QStringLiteral("test.alt.output")).toString(), QStringLiteral("seen"));

    QVERIFY(session->applyOutputWatchProfileSetting(QStringLiteral("interactive-app-output-watches"), true));
    QVERIFY(session->outputWatchesInInteractiveApps());
    QVERIFY(session->addConfiguredRegexOutputRule(QStringLiteral("Record enabled interactive-app watch"),
        QStringLiteral("ALT_ENABLED"), false, QStringLiteral("set-variable"),
        QStringLiteral("seen"), QStringLiteral("test.alt.enabled"), false));
    session->feed(QByteArrayLiteral("\x1b[?1049hALT_ENABLED\r\n"));
    QCOMPARE(session->outputWatchUserVariables().value(QStringLiteral("test.alt.enabled")).toString(), QStringLiteral("seen"));
}

void TabModelTest::outputWatchCommandTimelineSettings()
{
    TerminalSettings settings;
    settings.setDefaultPreset(m_shellPreset);
    TerminalPresets presets{&settings};
    TabModel model{&settings, &presets};
    QVERIFY(model.launchTab({.directory = QDir::tempPath()}));
    auto *session = model.currentSession();
    QVERIFY(session);
    QTRY_COMPARE(session->state(), Session::State::Running);

    const auto addSettingRule = [session](const QString &name, const QString &text, const QString &setting,
                               const QString &state) {
        return session->addConfiguredRegexOutputRule(name, QStringLiteral("^") + text + QStringLiteral("\\r?$"),
            false, QStringLiteral("set-profile-setting"), state, setting, false);
    };
    QVERIFY(session->validOutputWatchAction(QStringLiteral("set-profile-setting"), QStringLiteral("on"),
        QStringLiteral("command-timeline")));
    QVERIFY(session->validOutputWatchAction(QStringLiteral("set-profile-setting"), QStringLiteral("on"),
        QStringLiteral("command-text-capture")));
    QVERIFY(session->validOutputWatchAction(QStringLiteral("set-profile-setting"), QStringLiteral("on"),
        QStringLiteral("command-output-capture")));
    QVERIFY(addSettingRule(QStringLiteral("Start command-text capture"), QStringLiteral("CAPTURE_TEXT_ON"),
        QStringLiteral("command-text-capture"), QStringLiteral("on")));
    QVERIFY(addSettingRule(QStringLiteral("Stop command-text capture"), QStringLiteral("CAPTURE_TEXT_OFF"),
        QStringLiteral("command-text-capture"), QStringLiteral("off")));
    QVERIFY(addSettingRule(QStringLiteral("Start output capture"), QStringLiteral("CAPTURE_OUTPUT_ON"),
        QStringLiteral("command-output-capture"), QStringLiteral("on")));
    QVERIFY(addSettingRule(QStringLiteral("Stop output capture"), QStringLiteral("CAPTURE_OUTPUT_OFF"),
        QStringLiteral("command-output-capture"), QStringLiteral("off")));
    QVERIFY(addSettingRule(QStringLiteral("Stop timeline"), QStringLiteral("TIMELINE_OFF"),
        QStringLiteral("command-timeline"), QStringLiteral("off")));
    QVERIFY(addSettingRule(QStringLiteral("Start timeline"), QStringLiteral("TIMELINE_ON"),
        QStringLiteral("command-timeline"), QStringLiteral("on")));

    session->feed("CAPTURE_TEXT_ON\r\n");
    QVERIFY(session->commandTracking());
    QVERIFY(session->commandTextCapture());
    session->feed("\x1b]133;A\a\x1b]633;E;private\\x20command\a\x1b]133;C\a");
    session->feed("\r\n");
    session->feed("CAPTURE_TEXT_OFF\r\n\x1b]133;D;0\a");
    session->feed("\r\n");
    auto results = session->commandResults();
    QCOMPARE(results.size(), 1);
    QVERIFY(!session->commandTextCapture());
    QVERIFY(!results.first().toMap().value(QStringLiteral("commandCaptured")).toBool());

    session->feed("CAPTURE_OUTPUT_ON\r\n");
    QVERIFY(session->commandOutputCapture());
    session->feed("\x1b]133;A\a\x1b]633;E;make\a\x1b]133;C\a");
    session->feed("\r\n");
    session->feed("CAPTURE_OUTPUT_OFF\r\n\x1b]133;D;0\a");
    session->feed("\r\n");
    results = session->commandResults();
    QCOMPARE(results.size(), 2);
    QVERIFY(!session->commandOutputCapture());
    QVERIFY(!results.first().toMap().value(QStringLiteral("captured")).toBool());
    QCOMPARE(results.first().toMap().value(QStringLiteral("bytes")).toInt(), 0);

    session->feed("TIMELINE_OFF\r\n");
    QVERIFY(!session->commandTracking());
    QCOMPARE(session->commandResults().size(), 2);
    session->feed("TIMELINE_ON\r\n");
    QVERIFY(session->commandTracking());
    QVERIFY(!session->commandTextCapture());
    QVERIFY(!session->commandOutputCapture());
    const auto savedCopyOnSelect = settings.copyOnSelect();
    const QStringList liveSettings{QStringLiteral("show-scrollbar"), QStringLiteral("auto-hide-scrollbar"),
        QStringLiteral("visual-bell"), QStringLiteral("cursor-blink"), QStringLiteral("bold-font"),
        QStringLiteral("bold-bright-colors"), QStringLiteral("sixel-scrolls-right"),
        QStringLiteral("confirm-multiline-paste"),
        QStringLiteral("confirm-control-code-paste"), QStringLiteral("confirm-large-paste"),
        QStringLiteral("copy-on-select"), QStringLiteral("require-ctrl-for-links"),
        QStringLiteral("prevent-idle-sleep"), QStringLiteral("allow-bracketed-paste"),
        QStringLiteral("allow-terminal-clipboard-writes"), QStringLiteral("allow-terminal-clipboard-reads"),
        QStringLiteral("allow-terminal-primary-reads"),
        QStringLiteral("allow-alternate-scroll"), QStringLiteral("allow-application-title"),
        QStringLiteral("allow-mouse-reporting"), QStringLiteral("allow-mouse-wheel-reporting"),
        QStringLiteral("restrict-mouse-reporting-to-alternate-screen"),
        QStringLiteral("allow-mouse-clicks-and-drags")};
    for (const auto &setting : liveSettings) {
        QVERIFY(session->validOutputWatchAction(QStringLiteral("set-profile-setting"), QStringLiteral("on"), setting));
        QVERIFY(session->applyOutputWatchProfileSetting(setting, true));
        QCOMPARE(session->outputWatchProfileSettings().value(setting).toBool(), true);
    }
    auto *clipboard = QGuiApplication::clipboard();
    const QString originalClipboardText = clipboard->text();
    const QScopeGuard restoreClipboard{[clipboard, originalClipboardText] { clipboard->setText(originalClipboardText); }};
    QVERIFY(session->applyOutputWatchProfileSetting(QStringLiteral("allow-terminal-clipboard-writes"), false));
    session->feed("\x1b]52;c;ZGVuaWVk\x07");
    QCOMPARE(clipboard->text(), originalClipboardText);
    QVERIFY(session->applyOutputWatchProfileSetting(QStringLiteral("allow-terminal-clipboard-writes"), true));
    session->feed("\x1b]52;c;YWxsb3dlZA==\x07");
    QCOMPARE(clipboard->text(), QStringLiteral("allowed"));
    QSignalSpy readReplies{session->terminal(), &GhosttyQt::Terminal::writeRequested};
    QVERIFY(session->applyOutputWatchProfileSetting(QStringLiteral("allow-terminal-clipboard-reads"), false));
    session->feed("\x1b]52;c;?\x07");
    QVERIFY(readReplies.isEmpty());
    session->feed("\x1b]5522;type=read:id=denied;Lg==\x1b\\");
    QCOMPARE(readReplies.size(), 1);
    QVERIFY(readReplies.constFirst().constFirst().toByteArray().contains("status=EPERM"));
    readReplies.clear();
    QVERIFY(session->applyOutputWatchProfileSetting(QStringLiteral("allow-terminal-clipboard-reads"), true));
    session->feed("\x1b]52;c;?\x07");
    QCOMPARE(readReplies.size(), 1);
    QVERIFY(readReplies.constFirst().constFirst().toByteArray().contains(clipboard->text().toUtf8().toBase64()));
    readReplies.clear();
    session->feed("\x1b]5522;type=read:id=list;Lg==\x1b\\");
    QVERIFY(!readReplies.isEmpty());
    QByteArray formatsReply;
    for (const auto &reply : readReplies) formatsReply += reply.constFirst().toByteArray();
    QVERIFY(formatsReply.contains("type=read:status=OK"));
    readReplies.clear();
    session->setPrivatePane(true);
    session->feed("\x1b]5522;type=read:id=private;Lg==\x1b\\");
    QCOMPARE(readReplies.size(), 1);
    QVERIFY(readReplies.constFirst().constFirst().toByteArray().contains("status=EPERM"));
    session->setPrivatePane(false);
    QVERIFY(session->applyOutputWatchProfileSetting(QStringLiteral("copy-on-select"), false));
    QVERIFY(session->outputWatchProfileSettings().contains(QStringLiteral("copy-on-select")));
    QCOMPARE(session->outputWatchProfileSettings().value(QStringLiteral("copy-on-select")).toBool(), false);
    QCOMPARE(settings.copyOnSelect(), savedCopyOnSelect);
    QVERIFY(!session->outputWatchIdleInhibitActive());
    session->feed("\x1b[?2004h");
    QVERIFY(session->bracketedPasteEnabled());
    QVERIFY(session->pasteContext().endsWith(QStringLiteral("/normal/bracketed")));
    QVERIFY(session->applyOutputWatchProfileSetting(QStringLiteral("allow-bracketed-paste"), false));
    QVERIFY(!session->bracketedPasteEnabled());
    QVERIFY(session->pasteContext().endsWith(QStringLiteral("/normal/plain")));
    QVERIFY(session->applyOutputWatchProfileSetting(QStringLiteral("allow-bracketed-paste"), true));
    QVERIFY(session->bracketedPasteEnabled());
    session->feed("\x1b[?2004l");
    QVERIFY(!session->bracketedPasteEnabled());
    session->feed("\x1b[?1007h");
    QVERIFY(session->alternateScrollEnabled());
    QVERIFY(session->applyOutputWatchProfileSetting(QStringLiteral("allow-alternate-scroll"), false));
    QVERIFY(!session->alternateScrollEnabled());
    QVERIFY(session->applyOutputWatchProfileSetting(QStringLiteral("allow-alternate-scroll"), true));
    QVERIFY(session->alternateScrollEnabled());
    session->feed("\x1b[?1007l");
    QVERIFY(!session->alternateScrollEnabled());
    session->feed("\x1b]2;accepted-title\a");
    QCOMPARE(session->applicationTitle(), QStringLiteral("accepted-title"));
    QVERIFY(session->applyOutputWatchProfileSetting(QStringLiteral("allow-application-title"), false));
    QVERIFY(!session->hasApplicationTitle());
    QVERIFY(session->applicationTitle().isEmpty());
    session->feed("\x1b]2;suppressed-title\a");
    QVERIFY(session->applicationTitle().isEmpty());
    QVERIFY(session->applyOutputWatchProfileSetting(QStringLiteral("allow-application-title"), true));
    session->feed("\x1b]2;resumed-title\a");
    QCOMPARE(session->applicationTitle(), QStringLiteral("resumed-title"));
    QVERIFY(session->applyOutputWatchProfileSetting(QStringLiteral("restrict-mouse-reporting-to-alternate-screen"), false));
    session->feed("\x1b[?1000h\x1b[?1006h");
    QVERIFY(session->mouseReportingEnabled());
    QVERIFY(session->applyOutputWatchProfileSetting(QStringLiteral("allow-mouse-reporting"), false));
    QVERIFY(!session->mouseReportingEnabled());
    QVERIFY(session->applyOutputWatchProfileSetting(QStringLiteral("allow-mouse-reporting"), true));
    QVERIFY(session->mouseReportingEnabled());
    session->feed("\x1b[?1000l\x1b[?1006l");
    QVERIFY(!session->mouseReportingEnabled());
    session->feed("\x1b[?1000h\x1b[?1006h");
    QVERIFY(session->mouseClickReportingEnabled());
    QVERIFY(session->applyOutputWatchProfileSetting(QStringLiteral("allow-mouse-clicks-and-drags"), false));
    QVERIFY(!session->mouseClickReportingEnabled());
    QVERIFY(session->mouseWheelReportingEnabled());
    QVERIFY(session->applyOutputWatchProfileSetting(QStringLiteral("allow-mouse-clicks-and-drags"), true));
    QVERIFY(session->mouseClickReportingEnabled());
    QVERIFY(session->mouseWheelReportingEnabled());
    QVERIFY(session->applyOutputWatchProfileSetting(QStringLiteral("allow-mouse-wheel-reporting"), false));
    QVERIFY(!session->mouseWheelReportingEnabled());
    QVERIFY(session->applyOutputWatchProfileSetting(QStringLiteral("allow-mouse-wheel-reporting"), true));
    QVERIFY(session->mouseWheelReportingEnabled());
    QVERIFY(session->applyOutputWatchProfileSetting(QStringLiteral("restrict-mouse-reporting-to-alternate-screen"), true));
    QVERIFY(!session->mouseReportingEnabled());
    session->feed("\x1b[?1049h");
    QVERIFY(session->mouseReportingEnabled());
    QVERIFY(session->mouseWheelReportingEnabled());
    session->feed("\x1b[?1049l");
    QVERIFY(!session->mouseReportingEnabled());
    session->setPrivatePane(true);
    QVERIFY(session->outputWatchProfileSettings().isEmpty());
    QVERIFY(!session->applyOutputWatchProfileSetting(QStringLiteral("command-timeline"), true));
}

void TabModelTest::outputWatchIdleSleepInhibition()
{
    auto bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) QSKIP("A session bus is required to test desktop idle inhibition.");

    constexpr auto serviceName = "org.freedesktop.ScreenSaver";
    if (!bus.registerService(QString::fromLatin1(serviceName)))
        QSKIP("The desktop already owns the standard idle-inhibit service.");
    FakeIdleInhibitService fake;
    const auto cleanup = qScopeGuard([&] {
        bus.unregisterObject(QStringLiteral("/org/freedesktop/ScreenSaver"));
        bus.unregisterService(QString::fromLatin1(serviceName));
    });
    QVERIFY(bus.registerObject(QStringLiteral("/org/freedesktop/ScreenSaver"), &fake,
        QDBusConnection::ExportAllSlots));

    TerminalSettings settings;
    settings.setDefaultPreset(m_shellPreset);
    TerminalPresets presets{&settings};
    TabModel model{&settings, &presets};
    QVERIFY(model.launchTab({.directory = QDir::tempPath()}));
    auto *session = model.currentSession();
    QVERIFY(session);
    QTRY_COMPARE(session->state(), Session::State::Running);
    QTRY_VERIFY_WITH_TIMEOUT(!session->isBusy(), 5000);

    QVERIFY(session->applyOutputWatchProfileSetting(QStringLiteral("prevent-idle-sleep"), true));
    QTest::qWait(50);
    QCOMPARE(fake.inhibitCount, 0);
    QVERIFY(session->applyOutputWatchProfileSetting(QStringLiteral("prevent-idle-sleep"), false));

    QVERIFY(session->sendInput(QStringLiteral("sleep 1\n")));
    QTRY_VERIFY_WITH_TIMEOUT(session->isBusy(), 5000);
    QVERIFY(session->applyOutputWatchProfileSetting(QStringLiteral("prevent-idle-sleep"), true));
    QTRY_VERIFY_WITH_TIMEOUT(session->outputWatchIdleInhibitActive(), 5000);
    QCOMPARE(fake.inhibitCount, 1);
    QVERIFY(!fake.lastReason.isEmpty());
    QTRY_VERIFY_WITH_TIMEOUT(!session->isBusy(), 7000);
    QTRY_VERIFY_WITH_TIMEOUT(!session->outputWatchIdleInhibitActive(), 5000);
    QTRY_COMPARE(fake.releasedCookies.size(), 1);
    QCOMPARE(fake.releasedCookies.constFirst(), quint32(0));

    QVERIFY(session->sendInput(QStringLiteral("sleep 3\n")));
    QTRY_VERIFY_WITH_TIMEOUT(session->isBusy(), 5000);
    QTRY_VERIFY_WITH_TIMEOUT(session->outputWatchIdleInhibitActive(), 5000);
    QVERIFY(session->applyOutputWatchProfileSetting(QStringLiteral("prevent-idle-sleep"), false));
    QTRY_VERIFY_WITH_TIMEOUT(!session->outputWatchIdleInhibitActive(), 5000);
    QTRY_COMPARE(fake.releasedCookies.size(), 2);

    QVERIFY(session->applyOutputWatchProfileSetting(QStringLiteral("prevent-idle-sleep"), true));
    QTRY_VERIFY_WITH_TIMEOUT(session->outputWatchIdleInhibitActive(), 5000);
    session->setPrivatePane(true);
    QTRY_VERIFY_WITH_TIMEOUT(!session->outputWatchIdleInhibitActive(), 5000);
    QTRY_COMPARE(fake.releasedCookies.size(), 3);
    QVERIFY(session->outputWatchProfileSettings().isEmpty());
    QVERIFY(!session->applyOutputWatchProfileSetting(QStringLiteral("prevent-idle-sleep"), true));
}

void TabModelTest::outputWatchNotificationProfileSettings()
{
    TerminalSettings settings;
    settings.setDefaultPreset(m_shellPreset);
    const bool originalBell = settings.notifyOnBell();
    const bool originalFocused = settings.notifyWhileFocused();
    settings.setNotifyOnBell(false);
    settings.setNotifyWhileFocused(false);
    TerminalPresets presets{&settings};
    TabModel model{&settings, &presets};
    QVERIFY(model.launchTab({.directory = QDir::tempPath()}));
    auto *session = model.currentSession();
    QVERIFY(session);
    QTRY_COMPARE(session->state(), Session::State::Running);

    QVERIFY(!session->desktopNotificationEnabled(QStringLiteral("bell")));
    QVERIFY(session->validOutputWatchAction(QStringLiteral("set-profile-setting"), QStringLiteral("on"),
        QStringLiteral("notify-bell")));
    QVERIFY(session->applyOutputWatchProfileSetting(QStringLiteral("notify-bell"), true));
    QVERIFY(session->desktopNotificationEnabled(QStringLiteral("bell")));
    QVERIFY(!settings.notifyOnBell());
    TerminalSession otherSession{&settings, &presets};
    QVERIFY(!otherSession.desktopNotificationEnabled(QStringLiteral("bell")));

    settings.setNotifyOnBell(true);
    QVERIFY(session->desktopNotificationEnabled(QStringLiteral("bell")));
    QVERIFY(otherSession.desktopNotificationEnabled(QStringLiteral("bell")));
    QVERIFY(session->applyOutputWatchProfileSetting(QStringLiteral("notify-bell"), false));
    QVERIFY(!session->desktopNotificationEnabled(QStringLiteral("bell")));
    QVERIFY(settings.notifyOnBell());

    const QList<QPair<QString, QString>> notificationSettings{
        {QStringLiteral("notify-activity"), QStringLiteral("activity")},
        {QStringLiteral("notify-silence"), QStringLiteral("silence")},
        {QStringLiteral("notify-output-watch"), QStringLiteral("output-watch")},
        {QStringLiteral("notify-process-exit"), QStringLiteral("process-exit")},
        {QStringLiteral("notify-command-failure"), QStringLiteral("command-failure")},
        {QStringLiteral("notify-command-completion"), QStringLiteral("command-complete")},
    };
    for (const auto &[setting, event] : notificationSettings) {
        QVERIFY(session->validOutputWatchAction(QStringLiteral("set-profile-setting"), QStringLiteral("off"), setting));
        QVERIFY(session->applyOutputWatchProfileSetting(setting, false));
        QVERIFY(!session->desktopNotificationEnabled(event));
    }

    QVERIFY(!session->notifyWhileFocused());
    QVERIFY(session->validOutputWatchAction(QStringLiteral("set-profile-setting"), QStringLiteral("on"),
        QStringLiteral("notify-while-focused")));
    QVERIFY(session->applyOutputWatchProfileSetting(QStringLiteral("notify-while-focused"), true));
    QVERIFY(session->notifyWhileFocused());
    QVERIFY(!settings.notifyWhileFocused());

    session->setPrivatePane(true);
    QVERIFY(!session->applyOutputWatchProfileSetting(QStringLiteral("notify-bell"), true));
    session->setPrivatePane(false);
    QVERIFY(session->desktopNotificationEnabled(QStringLiteral("bell"))); // Privacy exit clears overrides and reveals the base setting.
    QVERIFY(!session->notifyWhileFocused());
    settings.setNotifyOnBell(originalBell);
    settings.setNotifyWhileFocused(originalFocused);
}

void TabModelTest::reportPromptRegexCreatesSemanticBoundary()
{
    TerminalSettings settings;
    settings.setDefaultPreset(m_shellPreset);
    TerminalPresets presets{&settings};
    TabModel model{&settings, &presets};
    QVERIFY(model.launchTab({.directory = QDir::tempPath()}));
    auto *session = model.currentSession();
    QTRY_COMPARE(session->state(), Session::State::Running);
    const auto promptRegex = QStringLiteral(R"(^prompt> ?\r?$)");
    QVERIFY(session->addConfiguredRegexOutputRule(QStringLiteral("Report prompt from text"), promptRegex, false,
        QStringLiteral("report-prompt"), {}, {}, false, true));
    QVERIFY(session->commandTracking());
    QVERIFY(session->addConfiguredEventOutputRule(QStringLiteral("Prompt detected from regex report"),
        QStringLiteral("prompt-detected"), {}, false, QStringLiteral("set-variable"), QStringLiteral("regex-seen"),
        QStringLiteral("event.prompt"), false));
    QSignalSpy reportedPromptWrites(session->terminal(), &GhosttyQt::Terminal::writeRequested);
    session->feed("prompt> \r\ntrailing output");
    QVERIFY(!session->outputWatchUserVariables().contains(QStringLiteral("event.prompt")));
    session->feed("\r\n");
    session->feed("prompt> ");
    QCOMPARE(session->outputWatchUserVariables().value(QStringLiteral("event.prompt")).toString(), QStringLiteral("regex-seen"));
    session->feed("\r\nprompt> ");
    session->feed("\r\n");
    session->feed(QByteArray("history line\r\n").repeated(40));

    GhosttyQt::Frame frame;
    QVERIFY(session->snapshot(frame));
    const auto bottom = frame.scrollOffset;
    session->scrollPrompt(-1);
    QVERIFY(session->snapshot(frame));
    QVERIFY(frame.scrollOffset < bottom);
    const auto firstPromptOffset = frame.scrollOffset;
    session->scrollPrompt(-1);
    QVERIFY(session->snapshot(frame));
    QVERIFY(frame.scrollOffset < firstPromptOffset);
    QVERIFY(reportedPromptWrites.isEmpty());

    const auto rules = session->outputRules();
    const auto rule = std::find_if(rules.cbegin(), rules.cend(), [](const QVariant &entry) {
        return entry.toMap().value(QStringLiteral("name")).toString() == QStringLiteral("Report prompt from text");
    });
    QVERIFY(rule != rules.cend());
    QCOMPARE(rule->toMap().value(QStringLiteral("alerts")).toInt(), 2);
}

void TabModelTest::outputRulePrivacyAndCooldown()
{
    TerminalSettings settings;
    settings.setDefaultPreset(m_shellPreset);
    TerminalPresets presets{&settings};
    TabModel model{&settings, &presets};
    QVERIFY(model.launchTab({.directory = QDir::tempPath()}));
    auto *session = model.currentSession();
    auto *tab = model.currentTab();
    QTRY_COMPARE(session->state(), Session::State::Running);
    QVERIFY(session->validOutputWatchAction(QStringLiteral("request-attention"), {}, {}));
    QVERIFY(!session->validOutputWatchAction(QStringLiteral("request-attention"), QStringLiteral("unexpected"), {}));
    QVERIFY(!session->validOutputWatchAction(QStringLiteral("request-attention"), {}, QStringLiteral("unexpected")));
    const auto recipeName=QStringLiteral("Reusable alert");
    const auto phrase=QStringLiteral("MATCH");
    QVERIFY(!session->saveOutputWatchRecipe(recipeName, QStringLiteral("bad\nphrase"), false, {}));
    QVERIFY(session->saveOutputWatchRecipe(recipeName, phrase, false, {}));
    const auto recipe=session->outputWatchRecipes().first().toMap();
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
    QVERIFY(session->addConfiguredComposedOutputRule(QStringLiteral("once"),{QStringLiteral("KWI_RULE_MATCH")},
        QStringLiteral("any"),false,QStringLiteral("notify"),QStringLiteral("Matched {0}"),{},false));
    QVERIFY(session->addOutputRule(QStringLiteral("repeat"), QStringLiteral("KWI_RULE_MATCH"), true));
    QSignalSpy attentionRequests(&model, &TabModel::outputWatchAttentionRequested);
    QVERIFY(session->addConfiguredRegexOutputRule(QStringLiteral("Request window attention"),QStringLiteral("KWI_RULE_ATTENTION"),false,
        QStringLiteral("request-attention"),{}, {},false));
    QSignalSpy notifications(session, &Session::notificationRequested);
    session->feed("KWI_RULE_ATTENTION\r\n");
    QCOMPARE(attentionRequests.count(), 1);
    session->feed("KWI_RULE_");
    session->feed("MATCH");
    auto rules = session->outputRules();
    QCOMPARE(rules.size(), 3);
    QCOMPARE(rules.at(0).toMap().value(QStringLiteral("alerts")).toULongLong(), 1ULL);
    QVERIFY(!rules.at(0).toMap().value(QStringLiteral("armed")).toBool());
    QVERIFY(rules.at(1).toMap().value(QStringLiteral("armed")).toBool());
    QCOMPARE(notifications.size(), 1);
    QCOMPARE(notifications.last().at(1).toString(),QStringLiteral("Matched KWI_RULE_MATCH"));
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
    const auto updated=session->outputWatchRecipes().first().toMap();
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
    QVERIFY(session->saveRegexWatchRecipe(regexRecipeName,regexPattern,true,{}));
    auto regexRecipes=session->outputWatchRecipes();
    const auto savedRegex=std::find_if(regexRecipes.cbegin(),regexRecipes.cend(),[&](const QVariant &entry){return entry.toMap().value(QStringLiteral("name")).toString()==regexRecipeName;});
    QVERIFY(savedRegex!=regexRecipes.cend());
    QCOMPARE(savedRegex->toMap().value(QStringLiteral("matchType")).toString(),QStringLiteral("regex"));
    QCOMPARE(savedRegex->toMap().value(QStringLiteral("phrase")).toString(),regexPattern);
    const auto regexRevision=savedRegex->toMap().value(QStringLiteral("revision")).toString();
    QVERIFY(session->addRegexOutputRule(QStringLiteral("Regex alert"),regexPattern,false));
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
    QVERIFY(session->addRegexOutputRule(QStringLiteral("Bounded line"),QStringLiteral("end"),false));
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
    QVERIFY(session->addRegexOutputRule(QStringLiteral("Batch limited"),QStringLiteral("target"),false));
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
    QVERIFY(session->addConfiguredRegexOutputRule(QStringLiteral("Instant partial line"),QStringLiteral("ready"),true,
        QStringLiteral("set-status"),QStringLiteral("Ready {0}"),{},true,true));
    session->feed("rea");
    activeRules=session->outputRules();
    activeRegex=std::find_if(activeRules.cbegin(),activeRules.cend(),[](const QVariant &entry){return entry.toMap().value(QStringLiteral("name")).toString()==QStringLiteral("Instant partial line");});
    QVERIFY(activeRegex!=activeRules.cend());
    QCOMPARE(activeRegex->toMap().value(QStringLiteral("alerts")).toInt(),0);
    session->feed("dy");
    activeRules=session->outputRules();
    activeRegex=std::find_if(activeRules.cbegin(),activeRules.cend(),[](const QVariant &entry){return entry.toMap().value(QStringLiteral("name")).toString()==QStringLiteral("Instant partial line");});
    QVERIFY(activeRegex!=activeRules.cend());
    QCOMPARE(activeRegex->toMap().value(QStringLiteral("alerts")).toInt(),1);
    QVERIFY(activeRegex->toMap().value(QStringLiteral("instant")).toBool());
    QCOMPARE(session->outputWatchStatus(),QStringLiteral("Ready ready"));
    QTest::qWait(5100);
    session->feed("\n");
    activeRules=session->outputRules();
    activeRegex=std::find_if(activeRules.cbegin(),activeRules.cend(),[](const QVariant &entry){return entry.toMap().value(QStringLiteral("name")).toString()==QStringLiteral("Instant partial line");});
    QVERIFY(activeRegex!=activeRules.cend());
    QCOMPARE(activeRegex->toMap().value(QStringLiteral("alerts")).toInt(),1);
    session->feed("ready");
    activeRules=session->outputRules();
    activeRegex=std::find_if(activeRules.cbegin(),activeRules.cend(),[](const QVariant &entry){return entry.toMap().value(QStringLiteral("name")).toString()==QStringLiteral("Instant partial line");});
    QVERIFY(activeRegex!=activeRules.cend());
    QCOMPARE(activeRegex->toMap().value(QStringLiteral("alerts")).toInt(),2);

    QVERIFY(session->sendInput(QStringLiteral("sleep 10\n")));
    QTRY_VERIFY_WITH_TIMEOUT(session->isBusy(),5000);
    QTRY_VERIFY_WITH_TIMEOUT(!session->foregroundCommandName().isEmpty(),5000);
    const auto foregroundJob=session->foregroundCommandName();
    QVERIFY(session->addConfiguredRegexOutputRule(QStringLiteral("Foreground job gate"),QStringLiteral("job-ready"),false,
        QStringLiteral("notify"),{}, {},false,true,foregroundJob.toUpper()));
    QVERIFY(session->addConfiguredRegexOutputRule(QStringLiteral("Different job gate"),QStringLiteral("job-ready"),false,
        QStringLiteral("notify"),{}, {},false,true,foregroundJob+QStringLiteral("-other")));
    QVERIFY(!session->addConfiguredRegexOutputRule(QStringLiteral("Invalid job gate"),QStringLiteral("job-ready"),false,
        QStringLiteral("notify"),{}, {},false,true,QStringLiteral("bad\nname")));
    session->feed("job-ready");
    activeRules=session->outputRules();
    const auto gatedRule=[&](const QString &name){return std::find_if(activeRules.cbegin(),activeRules.cend(),[&](const QVariant &entry){return entry.toMap().value(QStringLiteral("name")).toString()==name;});};
    auto gated=gatedRule(QStringLiteral("Foreground job gate"));
    QVERIFY(gated!=activeRules.cend());
    QCOMPARE(gated->toMap().value(QStringLiteral("alerts")).toInt(),1);
    QCOMPARE(gated->toMap().value(QStringLiteral("jobFilter")).toString(),foregroundJob.toUpper());
    gated=gatedRule(QStringLiteral("Different job gate"));
    QVERIFY(gated!=activeRules.cend());
    QCOMPARE(gated->toMap().value(QStringLiteral("alerts")).toInt(),0);

    for(const auto &entry:session->outputRules())session->removeOutputRule(entry.toMap().value(QStringLiteral("id")).toString());
    const auto actionPattern=QStringLiteral(R"(build error: (\d{3}))");
    QVERIFY(session->validOutputWatchAction(QStringLiteral("highlight-text"),QStringLiteral("#ffd166"),{}));
    QVERIFY(!session->validOutputWatchAction(QStringLiteral("highlight-line"),QStringLiteral("yellow"),{}));
    QVERIFY(!session->addConfiguredComposedOutputRule(QStringLiteral("Invalid composed highlight"),{QStringLiteral("build")},
        QStringLiteral("any"),false,QStringLiteral("highlight-text"),QStringLiteral("#ffd166"),{},false));
    QVERIFY(!session->addConfiguredEventOutputRule(QStringLiteral("Invalid event highlight"),QStringLiteral("bell"),{},false,
        QStringLiteral("highlight-line"),QStringLiteral("#ffd166"),{},false));
    tab->setTabColor(QStringLiteral("#114488"));
    QVERIFY(session->validOutputWatchAction(QStringLiteral("set-title"),QStringLiteral("Build {1}"),{}));
    QVERIFY(session->validOutputWatchAction(QStringLiteral("set-mark"),QStringLiteral("Note {1}"),{}));
    QVERIFY(session->validOutputWatchAction(QStringLiteral("set-mark-stop-scroll"),QStringLiteral("Note {1}"),{}));
    QVERIFY(!session->validOutputWatchAction(QStringLiteral("set-mark-stop-scroll"),QStringLiteral("Note"),QStringLiteral("variable")));
    QVERIFY(session->validOutputWatchAction(QStringLiteral("ring-bell"),{},{}));
    QVERIFY(!session->validOutputWatchAction(QStringLiteral("ring-bell"),QStringLiteral("again"),{}));
    QVERIFY(session->validOutputWatchAction(QStringLiteral("set-tab-color"),QStringLiteral("#2a7fff"),{}));
    QVERIFY(!session->validOutputWatchAction(QStringLiteral("set-tab-color"),QStringLiteral("blue"),{}));
    QVERIFY(session->validOutputWatchAction(QStringLiteral("review-send-text"),QStringLiteral("retry --code {1}"),{}));
    QVERIFY(!session->validOutputWatchAction(QStringLiteral("review-send-text"),{},{}));
    QVERIFY(session->validOutputWatchAction(QStringLiteral("make-hyperlink"),QStringLiteral("https://errors.example/build/{1}"),{}));
    QVERIFY(!session->validOutputWatchAction(QStringLiteral("make-hyperlink"),QStringLiteral("file:///tmp/{1}"),{}));
    QVERIFY(!session->validOutputWatchAction(QStringLiteral("make-hyperlink"),QStringLiteral("https://errors.example/{10}"),{}));
    QVERIFY(!session->validOutputWatchAction(QStringLiteral("make-hyperlink"),QStringLiteral("https://user:secret@errors.example/{1}"),{}));
    QVERIFY(session->validOutputWatchAction(QStringLiteral("annotate"),QStringLiteral("Review {0}"),{}));
    QVERIFY(!session->validOutputWatchAction(QStringLiteral("annotate"),{},{}));
    QVERIFY(session->validOutputWatchAction(QStringLiteral("report-directory"),QStringLiteral("{1}"),{}));
    QVERIFY(!session->validOutputWatchAction(QStringLiteral("report-directory"),{},{}));
    QVERIFY(!session->validOutputWatchAction(QStringLiteral("report-directory"),QStringLiteral("{1}"),QStringLiteral("cwd")));
    QVERIFY(session->validOutputWatchAction(QStringLiteral("report-user-host"),QStringLiteral("{1}"),{}));
    QVERIFY(!session->validOutputWatchAction(QStringLiteral("report-user-host"),{},{}));
    QVERIFY(!session->validOutputWatchAction(QStringLiteral("report-user-host"),QString(513,QLatin1Char('x')),{}));
    QVERIFY(session->validOutputWatchAction(QStringLiteral("report-prompt"),{},{}));
    QVERIFY(!session->validOutputWatchAction(QStringLiteral("report-prompt"),QStringLiteral("unexpected"),{}));
    QVERIFY(!session->validOutputWatchAction(QStringLiteral("report-prompt"),{},QStringLiteral("prompt")));
    QVERIFY(session->validOutputWatchAction(QStringLiteral("show-alert"),QStringLiteral("Build {1} failed"),{}));
    QVERIFY(!session->validOutputWatchAction(QStringLiteral("show-alert"),{},{}));
    QVERIFY(session->validOutputWatchAction(QStringLiteral("set-profile-setting"),QStringLiteral("on"),QStringLiteral("program-marks")));
    QVERIFY(session->validOutputWatchAction(QStringLiteral("set-profile-setting"),QStringLiteral("off"),QStringLiteral("command-failure-watch")));
    QVERIFY(session->validOutputWatchAction(QStringLiteral("set-profile-setting"),QStringLiteral("on"),QStringLiteral("monitor-activity")));
    QVERIFY(session->validOutputWatchAction(QStringLiteral("set-profile-setting"),QStringLiteral("off"),QStringLiteral("monitor-silence")));
    QVERIFY(session->validOutputWatchAction(QStringLiteral("set-profile-setting"),QStringLiteral("on"),QStringLiteral("read-only")));
    QVERIFY(session->validOutputWatchAction(QStringLiteral("set-profile-setting"),QStringLiteral("off"),QStringLiteral("read-only")));
    QVERIFY(session->validOutputWatchAction(QStringLiteral("enter-tab-group"),QStringLiteral("Build {1}"),{}));
    QVERIFY(session->validOutputWatchAction(QStringLiteral("enter-tab-group"),QString(41,QLatin1Char('x'))+QStringLiteral("{1}"),{}));
    QVERIFY(!session->validOutputWatchAction(QStringLiteral("enter-tab-group"),QString(49,QLatin1Char('x')),{}));
    QVERIFY(!session->validOutputWatchAction(QStringLiteral("enter-tab-group"),QStringLiteral("Build {10}"),{}));
    QVERIFY(!session->validOutputWatchAction(QStringLiteral("enter-tab-group"),{},{}));
    QVERIFY(session->validOutputWatchAction(QStringLiteral("exit-tab-group"),{},{}));
    QVERIFY(!session->validOutputWatchAction(QStringLiteral("exit-tab-group"),QStringLiteral("Build"),{}));
    QVERIFY(session->validOutputWatchAction(QStringLiteral("enter-workgroup"),QStringLiteral("Review {1}"),{}));
    QVERIFY(!session->validOutputWatchAction(QStringLiteral("enter-workgroup"),QStringLiteral("Review {10}"),{}));
    QVERIFY(!session->validOutputWatchAction(QStringLiteral("enter-workgroup"),QString(101,QLatin1Char('x')),{}));
    QVERIFY(!session->validOutputWatchAction(QStringLiteral("enter-workgroup"),{},{}));
    QVERIFY(session->validOutputWatchAction(QStringLiteral("exit-workgroup"),{},{}));
    QVERIFY(!session->validOutputWatchAction(QStringLiteral("exit-workgroup"),QStringLiteral("Review"),{}));
    QVERIFY(session->validOutputWatchAction(QStringLiteral("send-text"),QStringLiteral("Review {1}"),{}));
    QVERIFY(!session->validOutputWatchAction(QStringLiteral("send-text"),{},{}));
    QVERIFY(!session->validOutputWatchAction(QStringLiteral("send-text"),QStringLiteral("line one\nline two"),{}));
    QVERIFY(!session->validOutputWatchAction(QStringLiteral("set-profile-setting"),QStringLiteral("true"),QStringLiteral("program-marks")));
    QVERIFY(!session->validOutputWatchAction(QStringLiteral("set-profile-setting"),QStringLiteral("on"),QStringLiteral("title-format")));
    QVERIFY(session->validOutputWatchAction(QStringLiteral("change-style"),QStringLiteral("fg=#ffbf69;bold=on;underline=off"),{}));
    QVERIFY(!session->validOutputWatchAction(QStringLiteral("change-style"),{},{}));
    QVERIFY(!session->validOutputWatchAction(QStringLiteral("change-style"),QStringLiteral("fg=#ffbf69;fg=#20252b"),{}));
    QVERIFY(!session->validOutputWatchAction(QStringLiteral("change-style"),QStringLiteral("blink=on"),{}));
    QVERIFY(!session->validOutputWatchAction(QStringLiteral("change-style"),QStringLiteral("fg=#ffbf69;bold={1}"),{}));
    QVERIFY(session->validOutputWatchAction(QStringLiteral("open-credential-vault"),QStringLiteral("Build account"),{}));
    QVERIFY(session->validOutputWatchAction(QStringLiteral("open-credential-vault"),{},{}));
    QVERIFY(!session->validOutputWatchAction(QStringLiteral("open-credential-vault"),QStringLiteral("Account {1}"),{}));
    QVERIFY(!session->validOutputWatchAction(QStringLiteral("open-credential-vault"),QString(81,QLatin1Char('x')),{}));
    QVERIFY(!session->addConfiguredComposedOutputRule(QStringLiteral("Invalid composed annotation"),{QStringLiteral("build")},
        QStringLiteral("any"),false,QStringLiteral("annotate"),QStringLiteral("Review {0}"),{},false));
    QVERIFY(!session->addConfiguredEventOutputRule(QStringLiteral("Invalid event annotation"),QStringLiteral("bell"),{},false,
        QStringLiteral("annotate"),QStringLiteral("Review {0}"),{},false));
    QVERIFY(!session->addConfiguredComposedOutputRule(QStringLiteral("Invalid composed style"),{QStringLiteral("build")},
        QStringLiteral("any"),false,QStringLiteral("change-style"),QStringLiteral("bold=on"),{},false));
    QVERIFY(!session->addConfiguredEventOutputRule(QStringLiteral("Invalid event style"),QStringLiteral("bell"),{},false,
        QStringLiteral("change-style"),QStringLiteral("bold=on"),{},false));
    QVERIFY(!session->addConfiguredComposedOutputRule(QStringLiteral("Invalid composed vault"),{QStringLiteral("password")},
        QStringLiteral("any"),false,QStringLiteral("open-credential-vault"),{}, {},false));
    QVERIFY(!session->addConfiguredEventOutputRule(QStringLiteral("Invalid event vault"),QStringLiteral("bell"),{},false,
        QStringLiteral("open-credential-vault"),{}, {},false));
    QVERIFY(!session->addConfiguredComposedOutputRule(QStringLiteral("Invalid composed hyperlink"),{QStringLiteral("build")},
        QStringLiteral("any"),false,QStringLiteral("make-hyperlink"),QStringLiteral("https://errors.example/{0}"),{},false));
    QVERIFY(!session->addConfiguredEventOutputRule(QStringLiteral("Invalid event hyperlink"),QStringLiteral("bell"),{},false,
        QStringLiteral("make-hyperlink"),QStringLiteral("https://errors.example/{0}"),{},false));
    QVERIFY(!session->addConfiguredComposedOutputRule(QStringLiteral("Invalid composed directory report"),{QStringLiteral("cwd")},
        QStringLiteral("any"),false,QStringLiteral("report-directory"),QStringLiteral("{0}"),{},false));
    QVERIFY(!session->addConfiguredEventOutputRule(QStringLiteral("Invalid event directory report"),QStringLiteral("bell"),{},false,
        QStringLiteral("report-directory"),QStringLiteral("{1}"),{},false));
    QVERIFY(!session->addConfiguredComposedOutputRule(QStringLiteral("Invalid composed identity report"),{QStringLiteral("identity")},
        QStringLiteral("any"),false,QStringLiteral("report-user-host"),QStringLiteral("{0}"),{},false));
    QVERIFY(!session->addConfiguredEventOutputRule(QStringLiteral("Invalid event identity report"),QStringLiteral("bell"),{},false,
        QStringLiteral("report-user-host"),QStringLiteral("{1}"),{},false));
    QVERIFY(!session->addConfiguredComposedOutputRule(QStringLiteral("Invalid composed prompt report"),{QStringLiteral("prompt")},
        QStringLiteral("any"),false,QStringLiteral("report-prompt"),{}, {},false));
    QVERIFY(!session->addConfiguredEventOutputRule(QStringLiteral("Invalid event prompt report"),QStringLiteral("bell"),{},false,
        QStringLiteral("report-prompt"),{}, {},false));
    QVERIFY(!session->validOutputWatchAction(QStringLiteral("set-variable"),QStringLiteral("x"),QStringLiteral("bad name")));
    QVERIFY(session->saveConfiguredRegexWatchRecipe(QStringLiteral("Build status"),actionPattern,false,
        QStringLiteral("set-status"),QStringLiteral("Failure {1}"),{},true,{}));
    const auto actionRecipes=session->outputWatchRecipes();
    const auto actionRecipe=std::find_if(actionRecipes.cbegin(),actionRecipes.cend(),
        [](const QVariant &entry){return entry.toMap().value(QStringLiteral("name")).toString()==QStringLiteral("Build status");});
    QVERIFY(actionRecipe!=actionRecipes.cend());
    QCOMPARE(actionRecipe->toMap().value(QStringLiteral("action")).toMap().value(QStringLiteral("type")).toString(),QStringLiteral("set-status"));
    QVERIFY(actionRecipe->toMap().value(QStringLiteral("action")).toMap().value(QStringLiteral("stopProcessing")).toBool());
    QVERIFY(session->removeOutputWatchRecipe(QStringLiteral("Build status"),actionRecipe->toMap().value(QStringLiteral("revision")).toString()));
    const auto directoryRegex=QStringLiteral(R"(^cwd: ([^\r\n]+)\r?$)");
    QVERIFY(session->saveConfiguredRegexWatchRecipe(QStringLiteral("Report local directory"),directoryRegex,false,
        QStringLiteral("report-directory"),QStringLiteral("{1}"),{},false,{}));
    const auto directoryActionRecipes=session->outputWatchRecipes();
    const auto directoryActionRecipe=std::find_if(directoryActionRecipes.cbegin(),directoryActionRecipes.cend(),
        [](const QVariant &entry){return entry.toMap().value(QStringLiteral("name")).toString()==QStringLiteral("Report local directory");});
    QVERIFY(directoryActionRecipe!=directoryActionRecipes.cend());
    QCOMPARE(directoryActionRecipe->toMap().value(QStringLiteral("action")).toMap().value(QStringLiteral("type")).toString(),
        QStringLiteral("report-directory"));
    QVERIFY(!session->saveConfiguredComposedOutputWatchRecipe(QStringLiteral("Invalid composed directory recipe"),
        {QStringLiteral("cwd")},QStringLiteral("any"),false,QStringLiteral("report-directory"),QStringLiteral("{0}"),{},false,{}));
    QVERIFY(!session->saveConfiguredEventWatchRecipe(QStringLiteral("Invalid event directory recipe"),
        QStringLiteral("bell"),{},false,QStringLiteral("report-directory"),QStringLiteral("{1}"),{},false,{}));
    QVERIFY(session->removeOutputWatchRecipe(QStringLiteral("Report local directory"),
        directoryActionRecipe->toMap().value(QStringLiteral("revision")).toString()));
    const auto identityRegex=QStringLiteral(R"(^identity: ([^\r\n]+)\r?$)");
    QVERIFY(session->saveConfiguredRegexWatchRecipe(QStringLiteral("Report remote identity"),identityRegex,false,
        QStringLiteral("report-user-host"),QStringLiteral("{1}"),{},false,{}));
    const auto identityActionRecipes=session->outputWatchRecipes();
    const auto identityActionRecipe=std::find_if(identityActionRecipes.cbegin(),identityActionRecipes.cend(),
        [](const QVariant &entry){return entry.toMap().value(QStringLiteral("name")).toString()==QStringLiteral("Report remote identity");});
    QVERIFY(identityActionRecipe!=identityActionRecipes.cend());
    QCOMPARE(identityActionRecipe->toMap().value(QStringLiteral("action")).toMap().value(QStringLiteral("type")).toString(),
        QStringLiteral("report-user-host"));
    QVERIFY(!session->saveConfiguredComposedOutputWatchRecipe(QStringLiteral("Invalid composed identity recipe"),
        {QStringLiteral("identity")},QStringLiteral("any"),false,QStringLiteral("report-user-host"),QStringLiteral("{0}"),{},false,{}));
    QVERIFY(!session->saveConfiguredEventWatchRecipe(QStringLiteral("Invalid event identity recipe"),
        QStringLiteral("bell"),{},false,QStringLiteral("report-user-host"),QStringLiteral("{1}"),{},false,{}));
    QVERIFY(session->removeOutputWatchRecipe(QStringLiteral("Report remote identity"),
        identityActionRecipe->toMap().value(QStringLiteral("revision")).toString()));
    const auto promptRegex=QStringLiteral(R"(^prompt> ?\r?$)");
    QVERIFY(session->saveConfiguredRegexWatchRecipe(QStringLiteral("Report prompt event"),promptRegex,false,
        QStringLiteral("report-prompt"),{}, {},false,{},true));
    const auto promptActionRecipes=session->outputWatchRecipes();
    const auto promptActionRecipe=std::find_if(promptActionRecipes.cbegin(),promptActionRecipes.cend(),
        [](const QVariant &entry){return entry.toMap().value(QStringLiteral("name")).toString()==QStringLiteral("Report prompt event");});
    QVERIFY(promptActionRecipe!=promptActionRecipes.cend());
    QCOMPARE(promptActionRecipe->toMap().value(QStringLiteral("action")).toMap().value(QStringLiteral("type")).toString(),
        QStringLiteral("report-prompt"));
    QVERIFY(!session->saveConfiguredComposedOutputWatchRecipe(QStringLiteral("Invalid composed prompt recipe"),
        {QStringLiteral("prompt")},QStringLiteral("any"),false,QStringLiteral("report-prompt"),{}, {},false,{}));
    QVERIFY(!session->saveConfiguredEventWatchRecipe(QStringLiteral("Invalid event prompt recipe"),
        QStringLiteral("bell"),{},false,QStringLiteral("report-prompt"),{}, {},false,{}));
    QVERIFY(session->removeOutputWatchRecipe(QStringLiteral("Report prompt event"),
        promptActionRecipe->toMap().value(QStringLiteral("revision")).toString()));
    QVERIFY(session->saveConfiguredRegexWatchRecipe(QStringLiteral("Reviewed retry"),actionPattern,false,
        QStringLiteral("review-send-text"),QStringLiteral("retry --code {1}"),{},false,{}));
    const auto reviewedRecipes=session->outputWatchRecipes();
    const auto reviewedRecipe=std::find_if(reviewedRecipes.cbegin(),reviewedRecipes.cend(),
        [](const QVariant &entry){return entry.toMap().value(QStringLiteral("name")).toString()==QStringLiteral("Reviewed retry");});
    QVERIFY(reviewedRecipe!=reviewedRecipes.cend());
    QCOMPARE(reviewedRecipe->toMap().value(QStringLiteral("action")).toMap().value(QStringLiteral("type")).toString(),
        QStringLiteral("review-send-text"));
    QVERIFY(session->removeOutputWatchRecipe(QStringLiteral("Reviewed retry"),
        reviewedRecipe->toMap().value(QStringLiteral("revision")).toString()));
    QVERIFY(session->saveConfiguredRegexWatchRecipe(QStringLiteral("Tab color recipe"),actionPattern,false,
        QStringLiteral("set-tab-color"),QStringLiteral("#2a7fff"),{},false,{}));
    const auto tabColorRecipes=session->outputWatchRecipes();
    const auto tabColorRecipe=std::find_if(tabColorRecipes.cbegin(),tabColorRecipes.cend(),
        [](const QVariant &entry){return entry.toMap().value(QStringLiteral("name")).toString()==QStringLiteral("Tab color recipe");});
    QVERIFY(tabColorRecipe!=tabColorRecipes.cend());
    QCOMPARE(tabColorRecipe->toMap().value(QStringLiteral("action")).toMap().value(QStringLiteral("valueTemplate")).toString(),
        QStringLiteral("#2a7fff"));
    QVERIFY(session->removeOutputWatchRecipe(QStringLiteral("Tab color recipe"),
        tabColorRecipe->toMap().value(QStringLiteral("revision")).toString()));
    QVERIFY(session->saveConfiguredRegexWatchRecipe(QStringLiteral("Capture build line"),actionPattern,false,
        QStringLiteral("capture-output"),{}, {},false,{}));
    const auto captureRecipes=session->outputWatchRecipes();
    const auto captureRecipe=std::find_if(captureRecipes.cbegin(),captureRecipes.cend(),
        [](const QVariant &entry){return entry.toMap().value(QStringLiteral("name")).toString()==QStringLiteral("Capture build line");});
    QVERIFY(captureRecipe!=captureRecipes.cend());
    QCOMPARE(captureRecipe->toMap().value(QStringLiteral("action")).toMap().value(QStringLiteral("type")).toString(),QStringLiteral("capture-output"));
    QVERIFY(session->removeOutputWatchRecipe(QStringLiteral("Capture build line"),captureRecipe->toMap().value(QStringLiteral("revision")).toString()));
    QVERIFY(session->saveConfiguredRegexWatchRecipe(QStringLiteral("Highlight build match"),actionPattern,false,
        QStringLiteral("highlight-text"),QStringLiteral("#ffd166"),{},false,{}));
    const auto highlightRecipes=session->outputWatchRecipes();
    const auto highlightRecipe=std::find_if(highlightRecipes.cbegin(),highlightRecipes.cend(),
        [](const QVariant &entry){return entry.toMap().value(QStringLiteral("name")).toString()==QStringLiteral("Highlight build match");});
    QVERIFY(highlightRecipe!=highlightRecipes.cend());
    QCOMPARE(highlightRecipe->toMap().value(QStringLiteral("action")).toMap().value(QStringLiteral("type")).toString(),QStringLiteral("highlight-text"));
    QVERIFY(session->removeOutputWatchRecipe(QStringLiteral("Highlight build match"),
        highlightRecipe->toMap().value(QStringLiteral("revision")).toString()));
    QVERIFY(session->saveConfiguredRegexWatchRecipe(QStringLiteral("Link build match"),actionPattern,false,
        QStringLiteral("make-hyperlink"),QStringLiteral("https://errors.example/build/{1}"),{},false,{}));
    const auto hyperlinkRecipes=session->outputWatchRecipes();
    const auto hyperlinkRecipe=std::find_if(hyperlinkRecipes.cbegin(),hyperlinkRecipes.cend(),
        [](const QVariant &entry){return entry.toMap().value(QStringLiteral("name")).toString()==QStringLiteral("Link build match");});
    QVERIFY(hyperlinkRecipe!=hyperlinkRecipes.cend());
    QCOMPARE(hyperlinkRecipe->toMap().value(QStringLiteral("action")).toMap().value(QStringLiteral("type")).toString(),
        QStringLiteral("make-hyperlink"));
    QVERIFY(session->removeOutputWatchRecipe(QStringLiteral("Link build match"),
        hyperlinkRecipe->toMap().value(QStringLiteral("revision")).toString()));
    QVERIFY(session->saveConfiguredRegexWatchRecipe(QStringLiteral("Annotate build match"),actionPattern,false,
        QStringLiteral("annotate"),QStringLiteral("Review issue {1}"),{},false,{}));
    const auto annotationRecipes=session->outputWatchRecipes();
    const auto annotationRecipe=std::find_if(annotationRecipes.cbegin(),annotationRecipes.cend(),
        [](const QVariant &entry){return entry.toMap().value(QStringLiteral("name")).toString()==QStringLiteral("Annotate build match");});
    QVERIFY(annotationRecipe!=annotationRecipes.cend());
    QCOMPARE(annotationRecipe->toMap().value(QStringLiteral("action")).toMap().value(QStringLiteral("type")).toString(),
        QStringLiteral("annotate"));
    QVERIFY(session->removeOutputWatchRecipe(QStringLiteral("Annotate build match"),
        annotationRecipe->toMap().value(QStringLiteral("revision")).toString()));
    QVERIFY(session->saveConfiguredRegexWatchRecipe(QStringLiteral("Open build credential"),actionPattern,false,
        QStringLiteral("open-credential-vault"),QStringLiteral("Build account"),{},false,{}));
    const auto vaultRecipes=session->outputWatchRecipes();
    const auto vaultRecipe=std::find_if(vaultRecipes.cbegin(),vaultRecipes.cend(),
        [](const QVariant &entry){return entry.toMap().value(QStringLiteral("name")).toString()==QStringLiteral("Open build credential");});
    QVERIFY(vaultRecipe!=vaultRecipes.cend());
    QCOMPARE(vaultRecipe->toMap().value(QStringLiteral("action")).toMap().value(QStringLiteral("type")).toString(),
        QStringLiteral("open-credential-vault"));
    QVERIFY(session->removeOutputWatchRecipe(QStringLiteral("Open build credential"),
        vaultRecipe->toMap().value(QStringLiteral("revision")).toString()));
    QVERIFY(session->saveConfiguredRegexWatchRecipe(QStringLiteral("Enable program marks"),actionPattern,false,
        QStringLiteral("set-profile-setting"),QStringLiteral("on"),QStringLiteral("program-marks"),false,{}));
    const auto settingRecipes=session->outputWatchRecipes();
    const auto settingRecipe=std::find_if(settingRecipes.cbegin(),settingRecipes.cend(),
        [](const QVariant &entry){return entry.toMap().value(QStringLiteral("name")).toString()==QStringLiteral("Enable program marks");});
    QVERIFY(settingRecipe!=settingRecipes.cend());
    QCOMPARE(settingRecipe->toMap().value(QStringLiteral("action")).toMap().value(QStringLiteral("variableName")).toString(),
        QStringLiteral("program-marks"));
    QVERIFY(session->removeOutputWatchRecipe(QStringLiteral("Enable program marks"),
        settingRecipe->toMap().value(QStringLiteral("revision")).toString()));
    QVERIFY(session->saveConfiguredRegexWatchRecipe(QStringLiteral("Enable activity monitor"),actionPattern,false,
        QStringLiteral("set-profile-setting"),QStringLiteral("on"),QStringLiteral("monitor-activity"),false,{}));
    QVERIFY(session->saveConfiguredRegexWatchRecipe(QStringLiteral("Enable silence monitor"),actionPattern,false,
        QStringLiteral("set-profile-setting"),QStringLiteral("on"),QStringLiteral("monitor-silence"),false,{}));
    const auto monitorSettingRecipes=session->outputWatchRecipes();
    const auto activityMonitorRecipe=std::find_if(monitorSettingRecipes.cbegin(),monitorSettingRecipes.cend(),
        [](const QVariant &entry){return entry.toMap().value(QStringLiteral("name")).toString()==QStringLiteral("Enable activity monitor");});
    const auto silenceMonitorRecipe=std::find_if(monitorSettingRecipes.cbegin(),monitorSettingRecipes.cend(),
        [](const QVariant &entry){return entry.toMap().value(QStringLiteral("name")).toString()==QStringLiteral("Enable silence monitor");});
    QVERIFY(activityMonitorRecipe!=monitorSettingRecipes.cend());
    QVERIFY(silenceMonitorRecipe!=monitorSettingRecipes.cend());
    QCOMPARE(activityMonitorRecipe->toMap().value(QStringLiteral("action")).toMap().value(QStringLiteral("variableName")).toString(),
        QStringLiteral("monitor-activity"));
    QCOMPARE(silenceMonitorRecipe->toMap().value(QStringLiteral("action")).toMap().value(QStringLiteral("variableName")).toString(),
        QStringLiteral("monitor-silence"));
    QVERIFY(session->removeOutputWatchRecipe(QStringLiteral("Enable activity monitor"),
        activityMonitorRecipe->toMap().value(QStringLiteral("revision")).toString()));
    QVERIFY(session->removeOutputWatchRecipe(QStringLiteral("Enable silence monitor"),
        silenceMonitorRecipe->toMap().value(QStringLiteral("revision")).toString()));
    QVERIFY(!session->saveConfiguredEventWatchRecipe(QStringLiteral("Session end setting"),QStringLiteral("session-ended"),{},false,
        QStringLiteral("set-profile-setting"),QStringLiteral("on"),QStringLiteral("program-marks"),false,{}));
    QVERIFY(!session->saveConfiguredEventWatchRecipe(QStringLiteral("Session end send"),QStringLiteral("session-ended"),{},false,
        QStringLiteral("send-text"),QStringLiteral("Text"),{},false,{}));
    QVERIFY(!session->saveConfiguredEventWatchRecipe(QStringLiteral("Session end group"),QStringLiteral("session-ended"),{},false,
        QStringLiteral("exit-tab-group"),{}, {},false,{}));
    QVERIFY(session->saveConfiguredRegexWatchRecipe(QStringLiteral("Instant job recipe"),actionPattern,true,
        QStringLiteral("notify"),{}, {},false,{},true,QStringLiteral("cmake")));
    const auto instantRecipes=session->outputWatchRecipes();
    const auto instantRecipe=std::find_if(instantRecipes.cbegin(),instantRecipes.cend(),
        [](const QVariant &entry){return entry.toMap().value(QStringLiteral("name")).toString()==QStringLiteral("Instant job recipe");});
    QVERIFY(instantRecipe!=instantRecipes.cend());
    QVERIFY(instantRecipe->toMap().value(QStringLiteral("instant")).toBool());
    QCOMPARE(instantRecipe->toMap().value(QStringLiteral("jobFilter")).toString(),QStringLiteral("cmake"));
    QVERIFY(session->removeOutputWatchRecipe(QStringLiteral("Instant job recipe"),
        instantRecipe->toMap().value(QStringLiteral("revision")).toString()));
    QVERIFY(!session->saveConfiguredRegexWatchRecipe(QStringLiteral("Invalid job recipe"),actionPattern,false,
        QStringLiteral("notify"),{}, {},false,{},false,QStringLiteral("bad\nname")));
    QVERIFY(session->addConfiguredRegexOutputRule(QStringLiteral("Title from capture"),actionPattern,false,
        QStringLiteral("set-title"),QStringLiteral("Build {1}"),{},false));
    QVERIFY(session->addConfiguredRegexOutputRule(QStringLiteral("Status from capture"),actionPattern,false,
        QStringLiteral("set-status"),QStringLiteral("Result {1}"),{},false));
    QVERIFY(session->addConfiguredRegexOutputRule(QStringLiteral("Variable from capture"),actionPattern,false,
        QStringLiteral("set-variable"),QStringLiteral("exit-{1}"),QStringLiteral("build.result"),false));
    QVERIFY(session->addConfiguredRegexOutputRule(QStringLiteral("Annotate matched line"),actionPattern,false,
        QStringLiteral("annotate"),QStringLiteral("Review issue {1}"),{},false));
    QVERIFY(session->addConfiguredRegexOutputRule(QStringLiteral("Capture matched line"),actionPattern,false,
        QStringLiteral("capture-output"),{}, {},false));
    QSignalSpy tabColorSpy(session,&TerminalSession::outputWatchTabColorRequested);
    QVERIFY(session->addConfiguredRegexOutputRule(QStringLiteral("Set tab color"),actionPattern,false,
        QStringLiteral("set-tab-color"),QStringLiteral("#2a7fff"),{},false));
    QVERIFY(session->addConfiguredRegexOutputRule(QStringLiteral("Prepare retry text"),actionPattern,false,
        QStringLiteral("review-send-text"),QStringLiteral("retry --code {1}"),{},false));
    QVERIFY(session->addConfiguredRegexOutputRule(QStringLiteral("Stop on build failure"),actionPattern,false,
        QStringLiteral("set-mark-stop-scroll"),QStringLiteral("Paused at issue {1}"),{},false));
    session->feed(QByteArrayLiteral("history output\r\n").repeated(40));
    const auto marksBeforeWatch = session->marks().size();
    session->feed("build error: 503\x1b[31m\r\n");
    QCOMPARE(session->title(),QStringLiteral("Build 503"));
    QCOMPARE(session->outputWatchTitle(),QStringLiteral("Build 503"));
    QCOMPARE(session->outputWatchStatus(),QStringLiteral("Result 503"));
    QCOMPARE(session->outputWatchUserVariables().value(QStringLiteral("build.result")).toString(),QStringLiteral("exit-503"));
    QCOMPARE(session->outputWatchCaptures().size(),2);
    QCOMPARE(session->outputWatchCaptures().first().toMap().value(QStringLiteral("ruleName")).toString(),QStringLiteral("Capture matched line"));
    QCOMPARE(session->outputWatchCaptures().at(1).toMap().value(QStringLiteral("ruleName")).toString(),QStringLiteral("Annotate matched line"));
    QCOMPARE(session->outputWatchCaptures().at(1).toMap().value(QStringLiteral("annotation")).toString(),QStringLiteral("Review issue 503"));
    QCOMPARE(session->outputWatchCaptures().at(1).toMap().value(QStringLiteral("match")).toString(),QStringLiteral("build error: 503"));
    QCOMPARE(tabColorSpy.count(),1);
    QCOMPARE(tabColorSpy.takeFirst().at(0).toString(),QStringLiteral("#2a7fff"));
    QCOMPARE(tab->tabColor(),QStringLiteral("#2a7fff"));
    QCOMPARE(session->outputWatchDrafts().size(),1);
    QCOMPARE(session->outputWatchDrafts().first().toMap().value(QStringLiteral("text")).toString(),QStringLiteral("retry --code 503"));
    const auto outputMarks = session->marks();
    QCOMPARE(outputMarks.size(), marksBeforeWatch + 1);
    QCOMPARE(outputMarks.at(marksBeforeWatch).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("Stop on build failure"));
    QVERIFY(outputMarks.at(marksBeforeWatch).toMap().value(QStringLiteral("available")).toBool());
    GhosttyQt::Frame stopScrollFrame;
    QVERIFY(session->snapshot(stopScrollFrame));
    const auto bottomOffset = stopScrollFrame.scrollTotal > quint64(stopScrollFrame.rows.size())
        ? stopScrollFrame.scrollTotal - quint64(stopScrollFrame.rows.size()) : 0;
    QVERIFY(stopScrollFrame.scrollOffset < bottomOffset);

    for(const auto &entry:session->outputRules())session->removeOutputRule(entry.toMap().value(QStringLiteral("id")).toString());
    QTemporaryDir reportedDirectory;
    QVERIFY(reportedDirectory.isValid());
    const QString reportedPath=QDir(reportedDirectory.path()).filePath(QStringLiteral("work  area"));
    QVERIFY(QDir().mkpath(reportedPath));
    const QString originalDirectory=session->workingDirectory();
    QVERIFY(!originalDirectory.isEmpty());
    QVERIFY(session->addConfiguredRegexOutputRule(QStringLiteral("Reject relative directory"),
        QStringLiteral(R"(^relative: ([^\r\n]+)\r?$)"),false,QStringLiteral("report-directory"),QStringLiteral("{1}"),{},false));
    QVERIFY(session->addConfiguredRegexOutputRule(QStringLiteral("Reject missing directory"),
        QStringLiteral(R"(^missing: ([^\r\n]+)\r?$)"),false,QStringLiteral("report-directory"),QStringLiteral("{1}"),{},false));
    QVERIFY(session->addConfiguredRegexOutputRule(QStringLiteral("Report captured directory"),directoryRegex,true,
        QStringLiteral("report-directory"),QStringLiteral("{1}"),{},false));
    QVERIFY(session->addConfiguredEventOutputRule(QStringLiteral("Observe reported directory"),QStringLiteral("directory-changed"),
        QStringLiteral(R"(.*)"),false,QStringLiteral("set-status"),QStringLiteral("Directory {0}"),{},false));
    session->feed("relative: child\r\n");
    QCOMPARE(session->workingDirectory(),originalDirectory);
    const QString missingDirectory=QDir(reportedDirectory.path()).filePath(QStringLiteral("not-created"));
    session->feed(QByteArray("missing: ")+missingDirectory.toUtf8()+"\r\n");
    QCOMPARE(session->workingDirectory(),originalDirectory);
    session->feed(QByteArray("cwd: ")+reportedPath.toUtf8()+"\r\n");
    QCOMPARE(session->workingDirectory(),QDir::cleanPath(reportedPath));
    QCOMPARE(session->outputWatchStatus(),QStringLiteral("Directory ")+QDir::cleanPath(reportedPath).simplified());
    session->feed(QByteArray("\x1b]7;")+QUrl::fromLocalFile(originalDirectory).toEncoded(QUrl::FullyEncoded)+"\x07");
    QCOMPARE(session->workingDirectory(),originalDirectory);
    for(const auto &entry:session->outputRules())session->removeOutputRule(entry.toMap().value(QStringLiteral("id")).toString());
    QVERIFY(session->addConfiguredRegexOutputRule(QStringLiteral("Report user and host"),identityRegex,false,
        QStringLiteral("report-user-host"),QStringLiteral("{1}"),{},false));
    QVERIFY(session->addConfiguredRegexOutputRule(QStringLiteral("Report host only"),
        QStringLiteral(R"(^host: ([^\r\n]+)\r?$)"),false,QStringLiteral("report-user-host"),QStringLiteral("{1}"),{},false));
    QVERIFY(session->addConfiguredRegexOutputRule(QStringLiteral("Report user only"),
        QStringLiteral(R"(^user: ([^\r\n]+)\r?$)"),false,QStringLiteral("report-user-host"),QStringLiteral("{1}"),{},false));
    QVERIFY(session->addConfiguredRegexOutputRule(QStringLiteral("Reject malformed identity"),
        QStringLiteral(R"(^invalid: ([^\r\n]+)\r?$)"),false,QStringLiteral("report-user-host"),QStringLiteral("{1}"),{},false));
    QVERIFY(session->addConfiguredRegexOutputRule(QStringLiteral("Reject malformed host"),
        QStringLiteral(R"(^bad-host: ([^\r\n]+)\r?$)"),false,QStringLiteral("report-user-host"),QStringLiteral("{1}"),{},false));
    QVERIFY(session->addConfiguredEventOutputRule(QStringLiteral("Reported user changed"),QStringLiteral("user-changed"),{},true,
        QStringLiteral("set-variable"),QStringLiteral("{0}"),QStringLiteral("reported.event.user"),false));
    QVERIFY(session->addConfiguredEventOutputRule(QStringLiteral("Reported host changed"),QStringLiteral("host-changed"),{},true,
        QStringLiteral("set-variable"),QStringLiteral("{0}"),QStringLiteral("reported.event.host"),false));
    session->feed("identity: alice@build.example\r\n");
    QCOMPARE(session->outputWatchUserVariables().value(QStringLiteral("reported.ssh.user")).toString(),QStringLiteral("alice"));
    QCOMPARE(session->outputWatchUserVariables().value(QStringLiteral("reported.ssh.host")).toString(),QStringLiteral("build.example"));
    QCOMPARE(session->outputWatchUserVariables().value(QStringLiteral("reported.event.user")).toString(),QStringLiteral("alice"));
    QCOMPARE(session->outputWatchUserVariables().value(QStringLiteral("reported.event.host")).toString(),QStringLiteral("build.example"));
    session->feed("host: @build-worker\r\n");
    QCOMPARE(session->outputWatchUserVariables().value(QStringLiteral("reported.ssh.user")).toString(),QStringLiteral("alice"));
    QCOMPARE(session->outputWatchUserVariables().value(QStringLiteral("reported.ssh.host")).toString(),QStringLiteral("build-worker"));
    session->feed("user: operator@\r\n");
    QCOMPARE(session->outputWatchUserVariables().value(QStringLiteral("reported.ssh.user")).toString(),QStringLiteral("operator"));
    QCOMPARE(session->outputWatchUserVariables().value(QStringLiteral("reported.ssh.host")).toString(),QStringLiteral("build-worker"));
    session->feed("invalid: not-an-identity\r\n");
    QCOMPARE(session->outputWatchUserVariables().value(QStringLiteral("reported.ssh.user")).toString(),QStringLiteral("operator"));
    QCOMPARE(session->outputWatchUserVariables().value(QStringLiteral("reported.ssh.host")).toString(),QStringLiteral("build-worker"));
    session->feed("bad-host: hacker@bad host\r\n");
    QCOMPARE(session->outputWatchUserVariables().value(QStringLiteral("reported.ssh.user")).toString(),QStringLiteral("operator"));
    QCOMPARE(session->outputWatchUserVariables().value(QStringLiteral("reported.ssh.host")).toString(),QStringLiteral("build-worker"));
    const auto rulesBeforeNestedIdentity = session->outputRules();
    const auto identityRule = std::ranges::find_if(rulesBeforeNestedIdentity, [](const QVariant &entry) {
        return entry.toMap().value(QStringLiteral("name")).toString() == QStringLiteral("Report user and host");
    });
    QVERIFY(identityRule != rulesBeforeNestedIdentity.cend());
    QVERIFY(session->removeOutputRule(identityRule->toMap().value(QStringLiteral("id")).toString()));
    QVERIFY(session->addConfiguredRegexOutputRule(QStringLiteral("Report nested identity"), identityRegex, false,
        QStringLiteral("report-user-host"), QStringLiteral("{1}"), {}, false));
    QVERIFY(session->addConfiguredRegexOutputRule(QStringLiteral("Report nested remote directory"),
        QStringLiteral(R"(^remote-cwd: ([^\r\n]+)\r?$)"), false, QStringLiteral("report-directory"),
        QStringLiteral("{1}"), {}, false));
    QVERIFY(session->startCommandTracking(false, true));
    session->feed("identity: builder@build.example\r\n");
    session->feed("remote-cwd: /srv/nested project\r\n");
    QUrl nestedDirectory(session->remoteWorkingDirectoryUrl(), QUrl::StrictMode);
    QCOMPARE(nestedDirectory.host(), QStringLiteral("build.example"));
    QCOMPARE(nestedDirectory.path(), QStringLiteral("/srv/nested project"));
    const auto rulesBeforeWindowsDirectory = session->outputRules();
    const auto remoteDirectoryRule = std::ranges::find_if(rulesBeforeWindowsDirectory, [](const QVariant &entry) {
        return entry.toMap().value(QStringLiteral("name")).toString() == QStringLiteral("Report nested remote directory");
    });
    QVERIFY(remoteDirectoryRule != rulesBeforeWindowsDirectory.cend());
    QVERIFY(session->removeOutputRule(remoteDirectoryRule->toMap().value(QStringLiteral("id")).toString()));
    QVERIFY(session->addConfiguredRegexOutputRule(QStringLiteral("Report nested Windows directory"),
        QStringLiteral(R"(^remote-cwd: ([^\r\n]+)\r?$)"), false, QStringLiteral("report-directory"),
        QStringLiteral("{1}"), {}, false));
    session->feed("remote-cwd: C:\\Users\\builder\\work area\r\n");
    nestedDirectory = QUrl(session->remoteWorkingDirectoryUrl(), QUrl::StrictMode);
    QCOMPARE(nestedDirectory.host(), QStringLiteral("build.example"));
    QCOMPARE(nestedDirectory.path(), QStringLiteral("/C:/Users/builder/work area"));
    session->feed("\x1b]9;9;\"/srv/nested project\"\a\x1b]133;A\a\x1b]633;E;make\a"
                  "\x1b]133;C\a\x1b]133;D;0\a");
    auto nestedCommands = session->commandResults();
    QCOMPARE(nestedCommands.size(), 1);
    QCOMPARE(nestedCommands.first().toMap().value(QStringLiteral("sshUser")).toString(), QStringLiteral("builder"));
    QCOMPARE(nestedCommands.first().toMap().value(QStringLiteral("sshHost")).toString(), QStringLiteral("build.example"));
    QCOMPARE(QUrl(nestedCommands.first().toMap().value(QStringLiteral("remoteDirectory")).toString()).host(),
        QStringLiteral("build.example"));

    const auto rulesBeforeSecondHost = session->outputRules();
    const auto hostRule = std::ranges::find_if(rulesBeforeSecondHost, [](const QVariant &entry) {
        return entry.toMap().value(QStringLiteral("name")).toString() == QStringLiteral("Report host only");
    });
    QVERIFY(hostRule != rulesBeforeSecondHost.cend());
    QVERIFY(session->removeOutputRule(hostRule->toMap().value(QStringLiteral("id")).toString()));
    QVERIFY(session->addConfiguredRegexOutputRule(QStringLiteral("Report second host only"),
        QStringLiteral(R"(^host: ([^\r\n]+)\r?$)"), false, QStringLiteral("report-user-host"),
        QStringLiteral("{1}"), {}, false));
    session->feed("host: @second.example\r\n");
    session->feed("\x1b]9;9;/srv/second\a\x1b]133;A\a\x1b]633;E;deploy\a"
                  "\x1b]133;C\a\x1b]133;D;0\a");
    nestedCommands = session->commandResults();
    QCOMPARE(nestedCommands.size(), 2);
    QCOMPARE(nestedCommands.first().toMap().value(QStringLiteral("sshUser")).toString(), QStringLiteral("builder"));
    QCOMPARE(nestedCommands.first().toMap().value(QStringLiteral("sshHost")).toString(), QStringLiteral("second.example"));
    QCOMPARE(QUrl(nestedCommands.first().toMap().value(QStringLiteral("remoteDirectory")).toString()).path(),
        QStringLiteral("/srv/second"));
    QCOMPARE(nestedCommands.at(1).toMap().value(QStringLiteral("sshHost")).toString(), QStringLiteral("build.example"));
    session->stopCommandTracking();
    session->clearCommandTimeline();
    QVERIFY(session->startCommandTracking(false, true));
    session->feed("\x1b]133;A\a\x1b]633;E;test\\x20again\a\x1b]133;C\a\x1b]133;D;0\a");
    nestedCommands = session->commandResults();
    QCOMPARE(nestedCommands.size(), 1);
    QCOMPARE(nestedCommands.first().toMap().value(QStringLiteral("sshHost")).toString(), QStringLiteral("second.example"));
    QCOMPARE(QUrl(nestedCommands.first().toMap().value(QStringLiteral("remoteDirectory")).toString()).path(),
        QStringLiteral("/srv/second"));
    session->stopCommandTracking();
    session->clearCommandTimeline();
    for(const auto &entry:session->outputRules())session->removeOutputRule(entry.toMap().value(QStringLiteral("id")).toString());
    session->setMonitorActivity(false);
    session->setMonitorSilence(false);
    const auto monitorOnPattern=QStringLiteral(R"(^monitor-on\r?$)");
    const auto monitorOffPattern=QStringLiteral(R"(^monitor-off\r?$)");
    QVERIFY(session->addConfiguredRegexOutputRule(QStringLiteral("Enable activity monitoring"),monitorOnPattern,false,
        QStringLiteral("set-profile-setting"),QStringLiteral("on"),QStringLiteral("monitor-activity"),false));
    QVERIFY(session->addConfiguredRegexOutputRule(QStringLiteral("Enable silence monitoring"),monitorOnPattern,false,
        QStringLiteral("set-profile-setting"),QStringLiteral("on"),QStringLiteral("monitor-silence"),false));
    QVERIFY(session->addConfiguredRegexOutputRule(QStringLiteral("Disable activity monitoring"),monitorOffPattern,false,
        QStringLiteral("set-profile-setting"),QStringLiteral("off"),QStringLiteral("monitor-activity"),false));
    QVERIFY(session->addConfiguredRegexOutputRule(QStringLiteral("Disable silence monitoring"),monitorOffPattern,false,
        QStringLiteral("set-profile-setting"),QStringLiteral("off"),QStringLiteral("monitor-silence"),false));
    const auto readOnlyOnPattern=QStringLiteral(R"(^read-only-on\r?$)");
    const auto readOnlyOffPattern=QStringLiteral(R"(^read-only-off\r?$)");
    QVERIFY(session->addConfiguredRegexOutputRule(QStringLiteral("Enable read-only input"),readOnlyOnPattern,false,
        QStringLiteral("set-profile-setting"),QStringLiteral("on"),QStringLiteral("read-only"),false));
    QVERIFY(session->addConfiguredRegexOutputRule(QStringLiteral("Disable read-only input"),readOnlyOffPattern,false,
        QStringLiteral("set-profile-setting"),QStringLiteral("off"),QStringLiteral("read-only"),false));
    session->feed("monitor-on\r\n");
    QVERIFY(session->monitorActivity());
    QVERIFY(session->monitorSilence());
    session->feed("monitor-off\r\n");
    QVERIFY(!session->monitorActivity());
    QVERIFY(!session->monitorSilence());
    session->setReadOnly(false);
    session->feed("read-only-on\r\n");
    QVERIFY(session->isReadOnly());
    session->feed("read-only-off\r\n");
    QVERIFY(!session->isReadOnly());
    for (const auto &entry : session->outputRules())
        session->removeOutputRule(entry.toMap().value(QStringLiteral("id")).toString());
    QSignalSpy sentText(&model, &TabModel::outputWatchTextSendRequested);
    const auto sendTextPattern=QStringLiteral(R"(^send-text: ([^\r\n]+)\r?$)");
    QVERIFY(session->addConfiguredRegexOutputRule(QStringLiteral("Send text to terminal"),sendTextPattern,false,
        QStringLiteral("send-text"),QStringLiteral("open  {1} "),{},false));
    session->feed("send-text: the selected item\r\n");
    QCOMPARE(sentText.size(),1);
    QCOMPARE(sentText.first().at(0).value<TerminalSession *>(),session);
    QCOMPARE(sentText.first().at(1).toString(),QStringLiteral("open  the selected item "));
    QVERIFY(session->addConfiguredEventOutputRule(QStringLiteral("Respond to terminal bell"),QStringLiteral("bell"),{},false,
        QStringLiteral("send-text"),QStringLiteral("acknowledged"),{},false));
    session->feed("\a");
    QCOMPARE(sentText.size(),2);
    QCOMPARE(sentText.last().at(0).value<TerminalSession *>(),session);
    QCOMPARE(sentText.last().at(1).toString(),QStringLiteral("acknowledged"));
    QSignalSpy groupRequests(session,&TerminalSession::outputWatchTabGroupRequested);
    const auto groupPattern=QStringLiteral(R"(^group: (.+)\r?$)");
    QVERIFY(session->addConfiguredRegexOutputRule(QStringLiteral("Enter build group"),groupPattern,false,
        QStringLiteral("enter-tab-group"),QStringLiteral("Build {1}"),{},false));
    session->feed("group: worker\r\n");
    QCOMPARE(tab->group(),QStringLiteral("Build worker"));
    QCOMPARE(groupRequests.size(),1);
    QCOMPARE(groupRequests.first().first().toString(),QStringLiteral("Build worker"));
    QVERIFY(session->addConfiguredEventOutputRule(QStringLiteral("Enter operations group"),QStringLiteral("bell"),{},false,
        QStringLiteral("enter-tab-group"),QStringLiteral("Operations"),{},false));
    session->feed("\a");
    QCOMPARE(tab->group(),QStringLiteral("Operations"));
    QVERIFY(session->addConfiguredEventOutputRule(QStringLiteral("Exit operations group"),QStringLiteral("bell"),{},false,
        QStringLiteral("exit-tab-group"),{}, {},false));
    session->feed("\a");
    QVERIFY(tab->group().isEmpty());
    QCOMPARE(groupRequests.size(),3);
    QCOMPARE(groupRequests.last().first().toString(),QString{});
    QVERIFY(model.setTabGroup(tab,QStringLiteral("Private guard")));
    session->setPrivatePane(true);
    Q_EMIT session->outputWatchTabGroupRequested(QStringLiteral("Private leak"));
    QCOMPARE(tab->group(),QStringLiteral("Private guard"));
    session->setPrivatePane(false);
    for(const auto &entry:session->outputRules())session->removeOutputRule(entry.toMap().value(QStringLiteral("id")).toString());
    session->setMonitorActivity(false);
    session->setMonitorSilence(false);
    QVERIFY(session->addConfiguredRegexOutputRule(QStringLiteral("Highlight matched text"),actionPattern,false,
        QStringLiteral("highlight-text"),QStringLiteral("#ffd166"),{},false));
    QVERIFY(session->addConfiguredRegexOutputRule(QStringLiteral("Highlight matched line"),actionPattern,false,
        QStringLiteral("highlight-line"),QStringLiteral("#75c9ff"),{},false));
    QVERIFY(session->addConfiguredRegexOutputRule(QStringLiteral("Link matched line"),actionPattern,false,
        QStringLiteral("make-hyperlink"),QStringLiteral("https://errors.example/build/{1}"),{},false));
    QVERIFY(session->addConfiguredRegexOutputRule(QStringLiteral("Restyle matched text"),actionPattern,false,
        QStringLiteral("change-style"),QStringLiteral("fg=#ffbf69;bg=#20252b;bold=on;italic=off;underline=on;strike=off"),{},false));
    QVERIFY(session->addConfiguredRegexOutputRule(QStringLiteral("Enable program marks"),actionPattern,false,
        QStringLiteral("set-profile-setting"),QStringLiteral("on"),QStringLiteral("program-marks"),false));
    QSignalSpy alertRequests(&model,&TabModel::outputWatchAlertRequested);
    QVERIFY(session->addConfiguredRegexOutputRule(QStringLiteral("Show build alert"),actionPattern,false,
        QStringLiteral("show-alert"),QStringLiteral("Build {1} failed"),{},false));
    QSignalSpy vaultRequests(&model,&TabModel::outputWatchCredentialVaultRequested);
    QVERIFY(session->addConfiguredRegexOutputRule(QStringLiteral("Open credential vault"),actionPattern,false,
        QStringLiteral("open-credential-vault"),QStringLiteral("Build account"),{},false));
    session->feed("build error: 504\r\n");
    QCOMPARE(session->outputWatchHighlightCount(),3);
    QCOMPARE(session->outputWatchLinkCount(),1);
    QVERIFY(session->programMarksEnabled());
    session->setProgramMarksEnabled(false);
    QCOMPARE(alertRequests.size(),1);
    QCOMPARE(alertRequests.first().at(0).value<TerminalSession *>(),session);
    QCOMPARE(alertRequests.first().at(1).toString(),QStringLiteral("Show build alert"));
    QCOMPARE(alertRequests.first().at(2).toString(),QStringLiteral("Build 504 failed"));
    QCOMPARE(vaultRequests.size(),1);
    QCOMPARE(vaultRequests.first().at(0).value<TerminalSession *>(),session);
    QCOMPARE(vaultRequests.first().at(1).toString(),QStringLiteral("Build account"));
    GhosttyQt::Frame wrappedHighlightFrame;
    wrappedHighlightFrame.columns=10;
    const QString wrappedLine=QStringLiteral("> build error: 504 <");
    for(qsizetype rowIndex=0;rowIndex<2;++rowIndex){
        QVector<GhosttyQt::Cell> row;
        for(qsizetype column=0;column<10;++column){
            const auto offset=rowIndex*10+column;
            if(offset>=wrappedLine.size())break;
            GhosttyQt::Cell cell;
            cell.text=QString(wrappedLine.at(offset));
            cell.width=1;
            row.append(cell);
        }
        wrappedHighlightFrame.rows.append(row);
        wrappedHighlightFrame.rowWrapped.append(rowIndex==0);
    }
    const auto wrappedHighlights=session->outputWatchHighlightRegions(wrappedHighlightFrame);
    QCOMPARE(wrappedHighlights.size(),3);
    QVERIFY(!wrappedHighlights.at(0).cells.isEmpty());
    QVERIFY(!wrappedHighlights.at(1).cells.isEmpty());
    QVERIFY(!wrappedHighlights.at(2).cells.isEmpty());
    QCOMPARE(wrappedHighlights.at(2).foreground,QColor(QStringLiteral("#ffbf69")));
    QCOMPARE(wrappedHighlights.at(2).background,QColor(QStringLiteral("#20252b")));
    QVERIFY(wrappedHighlights.at(2).overrideForeground);
    QVERIFY(wrappedHighlights.at(2).overrideBackground);
    QVERIFY(wrappedHighlights.at(2).styleMask & GhosttyQt::BoldFont);
    QVERIFY(wrappedHighlights.at(2).styleFlags & GhosttyQt::BoldFont);
    QVERIFY(wrappedHighlights.at(2).styleMask & GhosttyQt::Italic);
    QVERIFY(!(wrappedHighlights.at(2).styleFlags & GhosttyQt::Italic));
    QVERIFY(wrappedHighlights.at(2).styleMask & GhosttyQt::Underline);
    QVERIFY(wrappedHighlights.at(2).styleMask & GhosttyQt::Strike);
    QVERIFY(!(wrappedHighlights.at(2).styleFlags & GhosttyQt::Strike));
    QVERIFY(wrappedHighlights.at(1).cells.boundingRect().width()>=wrappedHighlights.at(0).cells.boundingRect().width());
    const auto wrappedLinks=session->outputWatchLinkRegions(wrappedHighlightFrame);
    QCOMPARE(wrappedLinks.size(),1);
    QCOMPARE(wrappedLinks.first().url,QUrl(QStringLiteral("https://errors.example/build/504")));
    const auto regionArea=[](const QRegion &region){
        int area=0;
        for(const auto &rect:region)area+=rect.width()*rect.height();
        return area;
    };
    QCOMPARE(regionArea(wrappedHighlights.at(0).cells),16);
    QCOMPARE(regionArea(wrappedHighlights.at(1).cells),wrappedLine.size());
    QCOMPARE(regionArea(wrappedHighlights.at(2).cells),int(QStringLiteral("build error: 504").size()));
    QCOMPARE(regionArea(wrappedLinks.first().cells),int(QStringLiteral("build error: 503").size()));
    for (const auto &entry : session->outputRules())
        session->removeOutputRule(entry.toMap().value(QStringLiteral("id")).toString());
    const auto retainedTextPattern = QStringLiteral(R"(^privacy-tail: ([^\r\n]+)\r?$)");
    QVERIFY(session->addConfiguredRegexOutputRule(QStringLiteral("Capture after privacy"), retainedTextPattern, false,
        QStringLiteral("capture-output"), {}, {}, false));
    QVERIFY(session->addConfiguredRegexOutputRule(QStringLiteral("Prepare text after privacy"), retainedTextPattern, false,
        QStringLiteral("review-send-text"), QStringLiteral("inspect {1}"), {}, false));
    session->feed("privacy-tail: retained\r\n");
    QVERIFY(session->removeOutputWatchDraft(session->outputWatchDrafts().first().toMap().value(QStringLiteral("id")).toString()));
    QVERIFY(session->outputWatchDrafts().isEmpty());
    tab->setTabColor(QStringLiteral("#667788"));
    QCOMPARE(tab->tabColor(),QStringLiteral("#667788"));
    QVERIFY(session->outputWatchTabColor().isEmpty());
    tab->setTabColor(QStringLiteral("#114488"));
    const auto capturedLine=session->outputWatchCaptures().first().toMap().value(QStringLiteral("line")).toString();
    QVERIFY(!capturedLine.contains(QChar(0x1b)));
    QCOMPARE(capturedLine,QStringLiteral("privacy-tail: retained"));
    QCOMPARE(session->outputRules().at(0).toMap().value(QStringLiteral("alerts")).toInt(),1);
    for(const auto &entry:session->outputRules())session->removeOutputRule(entry.toMap().value(QStringLiteral("id")).toString());

    const auto directoryPattern=QStringLiteral(R"(^/srv/(.+)$)");
    QVERIFY(session->validOutputWatchEvent(QStringLiteral("directory-changed"),directoryPattern));
    QVERIFY(session->validOutputWatchEvent(QStringLiteral("silence"),QStringLiteral("30")));
    QVERIFY(!session->validOutputWatchEvent(QStringLiteral("silence"),QStringLiteral("0")));
    QVERIFY(session->validOutputWatchEvent(QStringLiteral("long-running-command"),QStringLiteral("2;^cargo build$")));
    QVERIFY(!session->validOutputWatchEvent(QStringLiteral("long-running-command"),QStringLiteral("0;^cargo$")));
    QVERIFY(!session->validOutputWatchEvent(QStringLiteral("long-running-command"),QStringLiteral("2;(")));
    QVERIFY(!session->validOutputWatchEvent(QStringLiteral("unknown-event"),{}));
    QVERIFY(session->saveConfiguredEventWatchRecipe(QStringLiteral("Directory recipe"),QStringLiteral("directory-changed"),
        directoryPattern,false,QStringLiteral("set-variable"),QStringLiteral("cwd-{1}"),QStringLiteral("event.cwd"),false,{}));
    const auto eventRecipes=session->outputWatchRecipes();
    const auto eventRecipe=std::find_if(eventRecipes.cbegin(),eventRecipes.cend(),[](const QVariant &entry){
        return entry.toMap().value(QStringLiteral("name")).toString()==QStringLiteral("Directory recipe");
    });
    QVERIFY(eventRecipe!=eventRecipes.cend());
    QCOMPARE(eventRecipe->toMap().value(QStringLiteral("matchType")).toString(),QStringLiteral("event"));
    QCOMPARE(eventRecipe->toMap().value(QStringLiteral("eventType")).toString(),QStringLiteral("directory-changed"));
    QVERIFY(session->saveConfiguredEventWatchRecipe(QStringLiteral("Exact exit status"),QStringLiteral("command-failed"),
        QStringLiteral("exit:3"),false,QStringLiteral("notify"),{}, {},false,{}));
    const auto exitStatusRecipes=session->outputWatchRecipes();
    const auto exitStatusRecipe=std::find_if(exitStatusRecipes.cbegin(),exitStatusRecipes.cend(),
        [](const QVariant &entry){return entry.toMap().value(QStringLiteral("name")).toString()==QStringLiteral("Exact exit status");});
    QVERIFY(exitStatusRecipe!=exitStatusRecipes.cend());
    QCOMPARE(exitStatusRecipe->toMap().value(QStringLiteral("eventFilter")).toString(),QStringLiteral("exit:3"));
    QVERIFY(session->removeOutputWatchRecipe(QStringLiteral("Exact exit status"),
        exitStatusRecipe->toMap().value(QStringLiteral("revision")).toString()));
    QVERIFY(!session->saveConfiguredEventWatchRecipe(QStringLiteral("Invalid end action"),QStringLiteral("session-ended"),{},false,
        QStringLiteral("set-title"),QStringLiteral("Ended"),{},false,{}));
    QVERIFY(session->saveConfiguredEventWatchRecipe(QStringLiteral("Session end alert"),QStringLiteral("session-ended"),{},false,
        QStringLiteral("show-alert"),QStringLiteral("Session ended"),{},false,{}));
    QVERIFY(session->addConfiguredEventOutputRule(QStringLiteral("Directory variable"),QStringLiteral("directory-changed"),
        directoryPattern,false,QStringLiteral("set-variable"),QStringLiteral("cwd-{1}"),QStringLiteral("event.cwd"),false));
    QVERIFY(session->addConfiguredEventOutputRule(QStringLiteral("Directory capture"),QStringLiteral("directory-changed"),
        directoryPattern,false,QStringLiteral("capture-output"),{}, {},false));
    Q_EMIT session->workingDirectoryChanged(QStringLiteral("/srv/build"));
    QCOMPARE(session->outputWatchUserVariables().value(QStringLiteral("event.cwd")).toString(),QStringLiteral("cwd-build"));
    QCOMPARE(session->outputWatchCaptures().first().toMap().value(QStringLiteral("line")).toString(),QStringLiteral("/srv/build"));
    for (const auto &entry : session->outputRules())
        session->removeOutputRule(entry.toMap().value(QStringLiteral("id")).toString());
    QSignalSpy bellSpy(session,&Session::bell);
    QSignalSpy eventTabColorSpy(session,&TerminalSession::outputWatchTabColorRequested);
    QSignalSpy tabColorResetSpy(session,&TerminalSession::outputWatchTabColorResetRequested);
    QSignalSpy eventAlertRequests(&model,&TabModel::outputWatchAlertRequested);
    QSignalSpy eventAttentionRequests(&model,&TabModel::outputWatchAttentionRequested);
    QVERIFY(session->addConfiguredEventOutputRule(QStringLiteral("Ring on bell"),QStringLiteral("bell"),{},false,
        QStringLiteral("ring-bell"),{}, {},false));
    QVERIFY(session->addConfiguredEventOutputRule(QStringLiteral("Set event tab color"),QStringLiteral("bell"),{},false,
        QStringLiteral("set-tab-color"),QStringLiteral("#d04444"),{},false));
    QVERIFY(session->addConfiguredEventOutputRule(QStringLiteral("Enable command failure alerts"),QStringLiteral("bell"),{},false,
        QStringLiteral("set-profile-setting"),QStringLiteral("on"),QStringLiteral("command-failure-watch"),false));
    QVERIFY(session->addConfiguredEventOutputRule(QStringLiteral("Show bell alert"),QStringLiteral("bell"),{},false,
        QStringLiteral("show-alert"),QStringLiteral("Bell from {0}"),{},false));
    QVERIFY(session->addConfiguredEventOutputRule(QStringLiteral("Request attention on bell"),QStringLiteral("bell"),{},false,
        QStringLiteral("request-attention"),{}, {},false));
    QVERIFY(session->addConfiguredEventOutputRule(QStringLiteral("Bell mark"),QStringLiteral("bell"),{},false,
        QStringLiteral("set-mark"),QStringLiteral("Bell note {0}"),{},true));
    QVERIFY(session->addConfiguredEventOutputRule(QStringLiteral("Suppressed bell action"),QStringLiteral("bell"),{},false,
        QStringLiteral("set-variable"),QStringLiteral("should-not-run"),QStringLiteral("event.bell.suppressed"),false));
    Q_EMIT session->bell();
    QCOMPARE(bellSpy.count(),2);
    QCOMPARE(eventTabColorSpy.count(),1);
    QCOMPARE(eventTabColorSpy.takeFirst().at(0).toString(),QStringLiteral("#d04444"));
    QVERIFY(session->commandTracking());
    QVERIFY(session->commandFailureWatch());
    QCOMPARE(eventAlertRequests.size(),1);
    QCOMPARE(eventAlertRequests.first().at(0).value<TerminalSession *>(),session);
    QCOMPARE(eventAlertRequests.first().at(1).toString(),QStringLiteral("Show bell alert"));
    QCOMPARE(eventAttentionRequests.count(), 1);
    QCOMPARE(eventAlertRequests.first().at(2).toString(),QStringLiteral("Bell from bell"));
    QCOMPARE(tab->tabColor(),QStringLiteral("#d04444"));
    QCOMPARE(session->marks().last().toMap().value(QStringLiteral("name")).toString(),QStringLiteral("Bell mark"));
    QCOMPARE(session->marks().last().toMap().value(QStringLiteral("note")).toString(),QStringLiteral("Bell note bell"));
    QVERIFY(!session->outputWatchUserVariables().contains(QStringLiteral("event.bell.suppressed")));
    for (const auto &entry : session->outputRules())
        session->removeOutputRule(entry.toMap().value(QStringLiteral("id")).toString());
    QVERIFY(session->addConfiguredEventOutputRule(QStringLiteral("Prompt detected"),QStringLiteral("prompt-detected"),{},false,
        QStringLiteral("set-variable"),QStringLiteral("seen"),QStringLiteral("event.prompt"),false));
    QVERIFY(session->commandTracking());
    session->feed(QByteArray("\x1b]133;A\a"));
    QCOMPARE(session->outputWatchUserVariables().value(QStringLiteral("event.prompt")).toString(),QStringLiteral("seen"));
    session->stopCommandTracking();
    QVERIFY(!session->commandTracking());
    const auto trackedPromptRules=session->outputRules();
    const auto trackedPromptRule=std::find_if(trackedPromptRules.cbegin(),trackedPromptRules.cend(),[](const QVariant &entry){
        return entry.toMap().value(QStringLiteral("name")).toString()==QStringLiteral("Prompt detected");
    });
    QVERIFY(trackedPromptRule!=trackedPromptRules.cend());
    QVERIFY(session->removeOutputRule(trackedPromptRule->toMap().value(QStringLiteral("id")).toString()));
    QVERIFY(!session->addConfiguredRegexOutputRule(QStringLiteral("Report prompt needs Instant"),promptRegex,false,
        QStringLiteral("report-prompt"),{}, {},false,false));
    QVERIFY(!WorkflowStore::saveRegexWatchRecipe(QStringLiteral("Report prompt needs Instant"), promptRegex, false,
        QStringLiteral("report-prompt"), {}, {}, false, {}, false));
    QVERIFY(session->addConfiguredRegexOutputRule(QStringLiteral("Report prompt from text"),promptRegex,false,
        QStringLiteral("report-prompt"),{}, {},false,true));
    QVERIFY(session->commandTracking());
    QVERIFY(session->addConfiguredEventOutputRule(QStringLiteral("Prompt detected from regex report"),QStringLiteral("prompt-detected"),{},false,
        QStringLiteral("set-variable"),QStringLiteral("regex-seen"),QStringLiteral("event.prompt"),false));
    session->feed("prompt> ");
    QCOMPARE(session->outputWatchUserVariables().value(QStringLiteral("event.prompt")).toString(),QStringLiteral("regex-seen"));
    session->feed("\r\nprompt> ");
    session->feed("\r\n");
    const auto promptRules=session->outputRules();
    const auto promptRule=std::find_if(promptRules.cbegin(),promptRules.cend(),[](const QVariant &entry){
        return entry.toMap().value(QStringLiteral("name")).toString()==QStringLiteral("Report prompt from text");
    });
    QVERIFY(promptRule!=promptRules.cend());
    QCOMPARE(promptRule->toMap().value(QStringLiteral("alerts")).toInt(),2);
    QVERIFY(session->validOutputWatchEvent(QStringLiteral("custom-escape-sequence"),QStringLiteral("^1337$")));
    QVERIFY(!session->validOutputWatchEvent(QStringLiteral("custom-escape-sequence"),QStringLiteral("(")));
    QVERIFY(session->addConfiguredEventOutputRule(QStringLiteral("Custom OSC"),QStringLiteral("custom-escape-sequence"),
        QStringLiteral("^1337$"),false,QStringLiteral("set-variable"),QStringLiteral("id-{0}-payload-{1}"),
        QStringLiteral("event.custom-osc"),false));
    QVERIFY(session->addConfiguredEventOutputRule(QStringLiteral("Capture custom OSC"),QStringLiteral("custom-escape-sequence"),
        QStringLiteral("^1337$"),false,QStringLiteral("capture-output"),{}, {},false));
    session->feed(QByteArray("\x1b]1337;CustomThing=hello\a"));
    QCOMPARE(session->outputWatchUserVariables().value(QStringLiteral("event.custom-osc")).toString(),
        QStringLiteral("id-1337-payload-CustomThing=hello"));
    QCOMPARE(session->outputWatchCaptures().first().toMap().value(QStringLiteral("line")).toString(),
        QStringLiteral("1337;CustomThing=hello"));
    QVERIFY(session->addConfiguredEventOutputRule(QStringLiteral("Custom OSC split ST"),QStringLiteral("custom-escape-sequence"),
        QStringLiteral("^1337$"),false,QStringLiteral("set-variable"),QStringLiteral("payload-{1}"),
        QStringLiteral("event.custom-osc.st"),false));
    session->feed(QByteArray("\x1b]1337;split payload"));
    QVERIFY(!session->outputWatchUserVariables().contains(QStringLiteral("event.custom-osc.st")));
    session->feed(QByteArray("\x1b\\"));
    QCOMPARE(session->outputWatchUserVariables().value(QStringLiteral("event.custom-osc.st")).toString(),
        QStringLiteral("payload-split payload"));
    for(const auto &entry:session->outputRules())session->removeOutputRule(entry.toMap().value(QStringLiteral("id")).toString());
    QVERIFY(session->validOutputWatchEvent(QStringLiteral("custom-control-string"),QStringLiteral(R"(^DCS:q;(.+)$)")));
    QVERIFY(!session->validOutputWatchEvent(QStringLiteral("custom-control-string"),QStringLiteral("(")));
    QVERIFY(session->addConfiguredEventOutputRule(QStringLiteral("Custom DCS string"),QStringLiteral("custom-control-string"),
        QStringLiteral(R"(^DCS:q;(.+)$)"),false,QStringLiteral("set-variable"),QStringLiteral("{0}|{1}"),
        QStringLiteral("event.custom-dcs"),false));
    session->feed(QByteArray("\x1bPq;pixel"));
    QVERIFY(!session->outputWatchUserVariables().contains(QStringLiteral("event.custom-dcs")));
    session->feed(QByteArray("\x1b\\"));
    QCOMPARE(session->outputWatchUserVariables().value(QStringLiteral("event.custom-dcs")).toString(),
        QStringLiteral("DCS:q;pixel|pixel"));
    QVERIFY(session->addConfiguredEventOutputRule(QStringLiteral("Custom APC string"),QStringLiteral("custom-control-string"),
        QStringLiteral(R"(^APC:app;(.+)$)"),false,QStringLiteral("set-variable"),QStringLiteral("{1}"),
        QStringLiteral("event.custom-apc"),false));
    session->feed(QByteArray("\x1b_app;kitty\x1b\\"));
    QCOMPARE(session->outputWatchUserVariables().value(QStringLiteral("event.custom-apc")).toString(),QStringLiteral("kitty"));
    QVERIFY(session->addConfiguredEventOutputRule(QStringLiteral("Custom PM string"),QStringLiteral("custom-control-string"),
        QStringLiteral(R"(^PM:privacy$)"),false,QStringLiteral("set-variable"),QStringLiteral("seen"),
        QStringLiteral("event.custom-pm"),false));
    session->feed(QByteArray("\x1b^privacy\x1b\\"));
    QCOMPARE(session->outputWatchUserVariables().value(QStringLiteral("event.custom-pm")).toString(),QStringLiteral("seen"));
    QVERIFY(session->addConfiguredEventOutputRule(QStringLiteral("Custom SOS string"),QStringLiteral("custom-control-string"),
        QStringLiteral(R"(^SOS:service$)"),false,QStringLiteral("set-variable"),QStringLiteral("seen"),
        QStringLiteral("event.custom-sos"),false));
    session->feed(QByteArray("\x1bXservice\x1b\\"));
    QCOMPARE(session->outputWatchUserVariables().value(QStringLiteral("event.custom-sos")).toString(),QStringLiteral("seen"));
    QVERIFY(session->addConfiguredEventOutputRule(QStringLiteral("Custom DCS after unrelated OSC burst"),QStringLiteral("custom-control-string"),
        QStringLiteral(R"(^DCS:q;after-noise$)"),false,QStringLiteral("set-variable"),QStringLiteral("seen"),
        QStringLiteral("event.custom-dcs-after-noise"),false));
    QByteArray unrelatedOscBurst;
    for(int index=0;index<65;++index)unrelatedOscBurst+=QByteArrayLiteral("\x1b]1337;noise\a");
    unrelatedOscBurst+=QByteArrayLiteral("\x1bPq;after-noise\x1b\\");
    session->feed(unrelatedOscBurst);
    QCOMPARE(session->outputWatchUserVariables().value(QStringLiteral("event.custom-dcs-after-noise")).toString(),QStringLiteral("seen"));
    QVERIFY(session->addConfiguredEventOutputRule(QStringLiteral("Invalid UTF-8 DCS string"),QStringLiteral("custom-control-string"),
        QStringLiteral(R"(^DCS:invalid$)"),false,QStringLiteral("set-variable"),QStringLiteral("wrong"),
        QStringLiteral("event.custom-invalid-utf8"),false));
    session->feed(QByteArray("\x1bP")+QByteArray(1,static_cast<char>(0xff))+QByteArray("\x1b\\"));
    QVERIFY(!session->outputWatchUserVariables().contains(QStringLiteral("event.custom-invalid-utf8")));
    QVERIFY(session->addConfiguredEventOutputRule(QStringLiteral("Cancelled DCS string"),QStringLiteral("custom-control-string"),
        QStringLiteral(R"(^DCS:cancel$)"),false,QStringLiteral("set-variable"),QStringLiteral("wrong"),
        QStringLiteral("event.custom-cancel"),false));
    session->feed(QByteArray("\x1bPcancel\x18"));
    QVERIFY(!session->outputWatchUserVariables().contains(QStringLiteral("event.custom-cancel")));
    QVERIFY(session->addConfiguredEventOutputRule(QStringLiteral("Oversized DCS string"),QStringLiteral("custom-control-string"),
        QStringLiteral(R"(^DCS:x+$)"),false,QStringLiteral("set-variable"),QStringLiteral("wrong"),
        QStringLiteral("event.custom-overflow"),false));
    session->feed(QByteArray("\x1bP")+QByteArray(4097,'x')+QByteArray("\x1b\\"));
    QVERIFY(!session->outputWatchUserVariables().contains(QStringLiteral("event.custom-overflow")));
    for(const auto &entry:session->outputRules())session->removeOutputRule(entry.toMap().value(QStringLiteral("id")).toString());
    QVERIFY(session->addConfiguredEventOutputRule(QStringLiteral("Shell variable changed"),QStringLiteral("variable-changed"),
        QStringLiteral(R"(variable:^remote\.token$;value:^decoded$)"),false,QStringLiteral("set-variable"),QStringLiteral("seen-{0}"),
        QStringLiteral("event.shell-variable"),false));
    session->feed(QByteArray("\x1b]1337;SetUserVar=remote.token=not-base64?\a"));
    QVERIFY(!session->outputWatchUserVariables().contains(QStringLiteral("event.shell-variable")));
    session->feed(QByteArray("\x1b]1337;SetUserVar=remote.token=ZGVjb2RlZA==\x1b\\"));
    QCOMPARE(session->outputWatchUserVariables().value(QStringLiteral("event.shell-variable")).toString(),QStringLiteral("seen-decoded"));
    for(const auto &entry:session->outputRules())session->removeOutputRule(entry.toMap().value(QStringLiteral("id")).toString());
    QVERIFY(session->addConfiguredEventOutputRule(QStringLiteral("Command finished"),QStringLiteral("command-finished"),
        QStringLiteral("^0$"),false,QStringLiteral("set-variable"),QStringLiteral("status-{0}"),QStringLiteral("event.command"),false));
    QVERIFY(session->validOutputWatchEvent(QStringLiteral("command-finished"),QStringLiteral("success")));
    QVERIFY(session->validOutputWatchEvent(QStringLiteral("command-finished"),QStringLiteral("failure")));
    QVERIFY(session->validOutputWatchEvent(QStringLiteral("command-finished"),QStringLiteral("unknown")));
    QVERIFY(session->validOutputWatchEvent(QStringLiteral("command-finished"),QStringLiteral("exit:255")));
    QVERIFY(session->validOutputWatchEvent(QStringLiteral("command-failed"),QStringLiteral("exit:3")));
    QVERIFY(!session->validOutputWatchEvent(QStringLiteral("command-failed"),QStringLiteral("success")));
    QVERIFY(session->validOutputWatchEvent(QStringLiteral("variable-changed"),QStringLiteral(R"(variable:^watch\.source$;value:^input-value$)")));
    QVERIFY(session->validOutputWatchEvent(QStringLiteral("variable-changed"),QStringLiteral(R"(variable:^watch\..+$;value:)")));
    QVERIFY(session->validOutputWatchEvent(QStringLiteral("variable-changed"),QStringLiteral(R"(^watch\.source\ninput;value$)")));
    QVERIFY(!session->validOutputWatchEvent(QStringLiteral("variable-changed"),QStringLiteral(R"(variable:;value:^input-value$)")));
    QVERIFY(!session->validOutputWatchEvent(QStringLiteral("variable-changed"),QStringLiteral(R"(variable:^watch\.source$;value:()")));
    QVERIFY(!session->validOutputWatchEvent(QStringLiteral("command-failed"),QStringLiteral("exit:0")));
    QVERIFY(!session->validOutputWatchEvent(QStringLiteral("command-finished"),QStringLiteral("exit:256")));
    QVERIFY(!session->validOutputWatchEvent(QStringLiteral("command-finished"),QStringLiteral("exit:bad")));
    QVERIFY(session->addConfiguredEventOutputRule(QStringLiteral("Command success"),QStringLiteral("command-finished"),
        QStringLiteral("success"),false,QStringLiteral("set-variable"),QStringLiteral("success-{0}"),QStringLiteral("event.command.success"),false));
    QVERIFY(session->addConfiguredEventOutputRule(QStringLiteral("Command known failure"),QStringLiteral("command-finished"),
        QStringLiteral("failure"),false,QStringLiteral("set-variable"),QStringLiteral("failure-{0}"),QStringLiteral("event.command.failure"),false));
    QVERIFY(session->addConfiguredEventOutputRule(QStringLiteral("Command exact status"),QStringLiteral("command-finished"),
        QStringLiteral("exit:3"),false,QStringLiteral("set-variable"),QStringLiteral("exact-{0}"),QStringLiteral("event.command.exact"),false));
    QVERIFY(session->addConfiguredEventOutputRule(QStringLiteral("Command unknown status"),QStringLiteral("command-finished"),
        QStringLiteral("unknown"),false,QStringLiteral("set-variable"),QStringLiteral("unknown-{0}"),QStringLiteral("event.command.unknown"),false));
    session->feed(QByteArray("\x1b]133;A\a\x1b]133;C\a\x1b]133;D;0\a"));
    QCOMPARE(session->outputWatchUserVariables().value(QStringLiteral("event.command")).toString(),QStringLiteral("status-0"));
    QCOMPARE(session->outputWatchUserVariables().value(QStringLiteral("event.command.success")).toString(),QStringLiteral("success-0"));
    QVERIFY(session->addConfiguredEventOutputRule(QStringLiteral("Command failed"),QStringLiteral("command-failed"),
        QStringLiteral("^3$"),false,QStringLiteral("set-variable"),QStringLiteral("status-{0}"),QStringLiteral("event.failure"),false));
    session->feed(QByteArray("\x1b]133;A\a\x1b]133;C\a\x1b]133;D;3\a"));
    QCOMPARE(session->outputWatchUserVariables().value(QStringLiteral("event.failure")).toString(),QStringLiteral("status-3"));
    QCOMPARE(session->outputWatchUserVariables().value(QStringLiteral("event.command.failure")).toString(),QStringLiteral("failure-3"));
    QCOMPARE(session->outputWatchUserVariables().value(QStringLiteral("event.command.exact")).toString(),QStringLiteral("exact-3"));
    QVERIFY(!session->outputWatchUserVariables().contains(QStringLiteral("event.command.unknown")));
    session->feed(QByteArray("\x1b]133;A\a\x1b]133;C\a\x1b]133;D\a"));
    QCOMPARE(session->outputWatchUserVariables().value(QStringLiteral("event.command.unknown")).toString(),QStringLiteral("unknown-unknown"));
    for (const auto &entry : session->outputRules())
        session->removeOutputRule(entry.toMap().value(QStringLiteral("id")).toString());
    session->stopCommandTracking();
    QVERIFY(session->startCommandTracking(false,true));
    QVERIFY(session->addConfiguredEventOutputRule(QStringLiteral("Long cargo command"),QStringLiteral("long-running-command"),
        QStringLiteral("1;^cargo build$"),false,QStringLiteral("set-variable"),QStringLiteral("{0}"),
        QStringLiteral("event.long"),false));
    QVERIFY(session->addConfiguredEventOutputRule(QStringLiteral("Long cargo duration"),QStringLiteral("long-running-command"),
        QStringLiteral("1;^cargo build$"),false,QStringLiteral("set-variable"),QStringLiteral("{1}"),
        QStringLiteral("event.long.duration"),false));
    QVERIFY(session->addConfiguredEventOutputRule(QStringLiteral("Different long command"),QStringLiteral("long-running-command"),
        QStringLiteral("1;^cargo test$"),false,QStringLiteral("set-variable"),QStringLiteral("wrong"),
        QStringLiteral("event.long.wrong"),false));
    session->feed(QByteArray("\x1b]133;A\a\x1b]633;E;cargo\\x20build\a\x1b]133;C\a"));
    QTRY_COMPARE_WITH_TIMEOUT(session->outputWatchUserVariables().value(QStringLiteral("event.long")).toString(),
        QStringLiteral("cargo build"),3000);
    QVERIFY(session->outputWatchUserVariables().value(QStringLiteral("event.long.duration")).toInt() >= 1);
    QVERIFY(!session->outputWatchUserVariables().contains(QStringLiteral("event.long.wrong")));
    for(const auto &entry:session->outputRules())session->removeOutputRule(entry.toMap().value(QStringLiteral("id")).toString());
    QVERIFY(session->addConfiguredEventOutputRule(QStringLiteral("Progress appeared"),QStringLiteral("progress-changed"),
        QStringLiteral("^appeared$"),false,QStringLiteral("set-variable"),QStringLiteral("seen"),
        QStringLiteral("event.progress.appeared"),false));
    QVERIFY(session->addConfiguredEventOutputRule(QStringLiteral("Progress disappeared"),QStringLiteral("progress-changed"),
        QStringLiteral("^disappeared$"),false,QStringLiteral("set-variable"),QStringLiteral("seen"),
        QStringLiteral("event.progress.disappeared"),false));
    session->feed(QByteArray("\x1b]9;4;1;25\x1b\\"));
    QCOMPARE(session->outputWatchUserVariables().value(QStringLiteral("event.progress.appeared")).toString(),QStringLiteral("seen"));
    QVERIFY(!session->outputWatchUserVariables().contains(QStringLiteral("event.progress.disappeared")));
    session->feed(QByteArray("\x1b]9;4;1;75\x1b\\")); // a percentage change is not an appear/disappear event
    QCOMPARE(session->outputWatchUserVariables().value(QStringLiteral("event.progress.appeared")).toString(),QStringLiteral("seen"));
    session->feed(QByteArray("\x1b]9;4;0;0\x1b\\"));
    QCOMPARE(session->outputWatchUserVariables().value(QStringLiteral("event.progress.disappeared")).toString(),QStringLiteral("seen"));
    for(const auto &entry:session->outputRules())session->removeOutputRule(entry.toMap().value(QStringLiteral("id")).toString());
    QVERIFY(session->addConfiguredEventOutputRule(QStringLiteral("Rearm command watch"),QStringLiteral("command-finished"),{},true,
        QStringLiteral("notify"),{}, {},false));
    const auto commandWatchId=session->outputRules().first().toMap().value(QStringLiteral("id")).toString();
    QVERIFY(!commandWatchId.isEmpty());
    session->stopCommandTracking();
    auto stoppedRules=session->outputRules();
    QCOMPARE(stoppedRules.first().toMap().value(QStringLiteral("armed")).toBool(),false);
    QVERIFY(session->armOutputRule(commandWatchId,true));
    QVERIFY(session->commandTracking());
    QVERIFY(session->removeOutputRule(commandWatchId));
    session->stopCommandTracking();
    QVERIFY(session->addConfiguredEventOutputRule(QStringLiteral("Variable changed"),QStringLiteral("variable-changed"),
        QStringLiteral(R"(^watch\.source\n(.+)$)"),false,QStringLiteral("set-variable"),QStringLiteral("seen-{1}"),
        QStringLiteral("event.variable"),false));
    QVERIFY(session->addConfiguredEventOutputRule(QStringLiteral("Variable name and value filter"),QStringLiteral("variable-changed"),
        QStringLiteral(R"(variable:^watch\.source$;value:^input-value$)"),false,QStringLiteral("set-variable"),
        QStringLiteral("changed-{0}-at-{1}"),QStringLiteral("event.variable.structured"),false));
    QVERIFY(session->addConfiguredEventOutputRule(QStringLiteral("Variable value mismatch"),QStringLiteral("variable-changed"),
        QStringLiteral(R"(variable:^watch\.source$;value:^different$)"),false,QStringLiteral("set-variable"),QStringLiteral("wrong"),
        QStringLiteral("event.variable.wrong-value"),false));
    QVERIFY(session->addConfiguredRegexOutputRule(QStringLiteral("Set other variable"),QStringLiteral("OTHER_VALUE"),false,
        QStringLiteral("set-variable"),QStringLiteral("input-value"),QStringLiteral("watch.other"),false));
    QVERIFY(session->addConfiguredRegexOutputRule(QStringLiteral("Set source variable"),QStringLiteral("SOURCE_VALUE"),false,
        QStringLiteral("set-variable"),QStringLiteral("input-value"),QStringLiteral("watch.source"),false));
    session->feed(QByteArray("OTHER_VALUE\r\n"));
    QVERIFY(!session->outputWatchUserVariables().contains(QStringLiteral("event.variable.structured")));
    session->feed(QByteArray("SOURCE_VALUE\r\n"));
    QCOMPARE(session->outputWatchUserVariables().value(QStringLiteral("event.variable")).toString(),QStringLiteral("seen-input-value"));
    QCOMPARE(session->outputWatchUserVariables().value(QStringLiteral("event.variable.structured")).toString(),
        QStringLiteral("changed-input-value-at-watch.source"));
    QVERIFY(!session->outputWatchUserVariables().contains(QStringLiteral("event.variable.wrong-value")));
    QVERIFY(session->addConfiguredRegexOutputRule(QStringLiteral("Prepared before private"),QStringLiteral("SECRET"),false,
        QStringLiteral("review-send-text"),QStringLiteral("inspect {0}"),{},false));
    QVERIFY(session->addConfiguredRegexOutputRule(QStringLiteral("Highlight before private"),QStringLiteral("SECRET"),false,
        QStringLiteral("highlight-text"),QStringLiteral("#ffd166"),{},false));
    const auto highlightsBeforeSecret = session->outputWatchHighlightCount();
    session->feed(QByteArray("SECRET\r\n"));
    QCOMPARE(session->outputWatchDrafts().size(),1);
    QCOMPARE(session->outputWatchHighlightCount(),highlightsBeforeSecret + 1);
    QVERIFY(session->outputWatchLinkCount() > 0);
    QVERIFY(session->removeOutputWatchRecipe(QStringLiteral("Directory recipe"),eventRecipe->toMap().value(QStringLiteral("revision")).toString()));
    session->setPrivatePane(true);
    QCOMPARE(tab->tabColor(),QStringLiteral("#114488"));
    QVERIFY(session->outputWatchStatus().isEmpty());
    QVERIFY(session->outputWatchUserVariables().isEmpty());
    QVERIFY(session->outputWatchCaptures().isEmpty());
    QVERIFY(session->outputWatchDrafts().isEmpty());
    QCOMPARE(session->outputWatchHighlightCount(),0);
    QCOMPARE(session->outputWatchLinkCount(),0);
    QCOMPARE(tabColorResetSpy.count(),1);
    session->setPrivatePane(false);
    for(const auto &entry:session->outputRules())session->removeOutputRule(entry.toMap().value(QStringLiteral("id")).toString());
    QVERIFY(session->addConfiguredRegexOutputRule(QStringLiteral("Lower priority variable"),QStringLiteral("HALT"),false,
        QStringLiteral("set-variable"),QStringLiteral("blocked"),QStringLiteral("watch.blocked"),false));
    QVERIFY(session->addConfiguredRegexOutputRule(QStringLiteral("Stop here"),QStringLiteral("HALT"),false,
        QStringLiteral("set-title"),QStringLiteral("Stopped"),{},true));
    const auto stopRules=session->outputRules();
    QVERIFY(session->moveOutputRule(stopRules.last().toMap().value(QStringLiteral("id")).toString(),-1));
    QCOMPARE(session->outputRules().first().toMap().value(QStringLiteral("name")).toString(),QStringLiteral("Stop here"));
    session->feed("HALT\r\n");
    QCOMPARE(session->title(),QStringLiteral("Stopped"));
    session->clearOutputWatchTitle();
    QVERIFY(session->outputWatchTitle().isEmpty());
    QVERIFY(!session->outputWatchUserVariables().contains(QStringLiteral("watch.blocked")));
    QCOMPARE(session->outputRules().last().toMap().value(QStringLiteral("alerts")).toInt(),0);
    session->clearOutputWatchStatus();
    QVERIFY(session->removeOutputWatchRecipe(regexRecipeName,regexRevision));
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
    QVERIFY(session->addConfiguredEventOutputRule(QStringLiteral("Session end"),QStringLiteral("session-ended"),{},false,
        QStringLiteral("notify"),{}, {},false));
    QVERIFY(!session->addConfiguredEventOutputRule(QStringLiteral("Session end attention"),QStringLiteral("session-ended"),{},false,
        QStringLiteral("request-attention"),{}, {},false));
    QSignalSpy endAlerts(&model, &TabModel::outputWatchAlertRequested);
    QVERIFY(session->addConfiguredEventOutputRule(QStringLiteral("Session end alert"),QStringLiteral("session-ended"),{},false,
        QStringLiteral("show-alert"),QStringLiteral("Session ended cleanly"),{},false));
    QSignalSpy notice(session, &Session::notificationRequested);
    QVERIFY(session->sendInput(QStringLiteral("exit 7\n")));
    QTRY_VERIFY(session->isFinished());
    QCOMPARE(session->exitCode(), 7);
    QCOMPARE(endAlerts.size(), 1);
    QCOMPARE(endAlerts.first().at(0).value<TerminalSession *>(), nullptr);
    QCOMPARE(endAlerts.first().at(1).toString(), QStringLiteral("Session end alert"));
    QCOMPARE(endAlerts.first().at(2).toString(), QStringLiteral("Session ended cleanly"));
    QCOMPARE(session->exitWatch(), 0);
    QVERIFY(session->holdOpen());
    QVERIFY(session->attention());
    QCOMPARE(notice.size(), 2);
    const auto endedRules=session->outputRules();
    QVERIFY(std::none_of(endedRules.cbegin(),endedRules.cend(),[](const QVariant &row){
        return row.toMap().value(QStringLiteral("armed")).toBool();
    }));
    QCOMPARE(model.currentSession(), session);
}

void TabModelTest::privilegeInputPolicy()
{
    TerminalSettings settings;
    settings.setDefaultPreset(m_shellPreset);
    TerminalPresets presets{&settings};
    TabModel model{&settings, &presets};
    QVERIFY(model.launchTab({.directory = QDir::tempPath()}));
    auto *session = model.currentSession();
    QTRY_COMPARE(session->state(), Session::State::Running);
    QTRY_VERIFY(!model.inputRecipients().isEmpty() && model.inputRecipients().first().toMap().value(QStringLiteral("eligible")).toBool());
    const auto recipient = model.inputRecipients().first();
    const auto revision = session->contextRevision();
    const auto draft = QStringLiteral("echo test");
    session->feed("\x1b]3008;start=host;type=remote;targethost=lab\a\x1b]3008;start=admin;type=elevate\a");
    QVERIFY(session->privilegeBoundary());
    QVERIFY(session->privilegeLabel().contains(QStringLiteral("lab")));
    QVERIFY(!session->mayRememberPaste());
    QVERIFY(!model.inputRecipients().first().toMap().value(QStringLiteral("eligible")).toBool());
    QVERIFY(!model.pasteDraft(model.currentPaneId(), draft));
    QVERIFY(!model.submitToPanes({recipient}, draft).value(QStringLiteral("error")).toString().isEmpty());
    session->feed("\x1b]3008;end=host\a");
    QVERIFY(!session->privilegeBoundary());
    QVERIFY(session->contextRevision() != revision);
    SessionShare share;
    QVERIFY(share.host(&model, false, true));
    session->feed("\x1b]3008;start=brief;type=elevate\a\x1b]3008;end=brief\a");
    QVERIFY(!share.hosting());
    QVERIFY(!session->privilegeBoundary());
    QVERIFY(!model.pasteToPanes({recipient}, draft).value(QStringLiteral("error")).toString().isEmpty());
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
    QCOMPARE(model.currentIndex(), 1);
    for (const auto &recipient : recipients) {
        const auto row = recipient.toMap();
        if (row.value(QStringLiteral("id")).toString() == first->id().toString(QUuid::WithoutBraces)) {
            QCOMPARE(row.value(QStringLiteral("tabIndex")).toInt(), 0);
            QVERIFY(row.value(QStringLiteral("activeInTab")).toBool());
            QVERIFY(!row.value(QStringLiteral("visible")).toBool());
        } else if (row.value(QStringLiteral("id")).toString() == second->id().toString(QUuid::WithoutBraces)) {
            QCOMPARE(row.value(QStringLiteral("tabIndex")).toInt(), 1);
            QVERIFY(row.value(QStringLiteral("activeInTab")).toBool());
            QVERIFY(row.value(QStringLiteral("visible")).toBool());
        } else {
            QFAIL("Unexpected group-input recipient");
        }
    }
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

void TabModelTest::groupCommandHistory()
{
    TerminalSettings settings;
    QVERIFY(settings.clearGroupInputCommandHistory());
    TerminalPresets presets{&settings};
    TabModel model{&settings, &presets};
    TabModel otherWindow{&settings, &presets};
    QCOMPARE(model.groupCommandHistory(), QStringList{});
    QVERIFY(!model.addGroupCommandToHistory(QString{}));
    QVERIFY(!model.addGroupCommandToHistory(QStringLiteral("bad\ncommand")));
    QVERIFY(!model.addGroupCommandToHistory(QStringLiteral("bad\tcommand")));

    for (int index = 0; index <= TabModel::GroupCommandHistoryLimit; ++index)
        QVERIFY(model.addGroupCommandToHistory(QStringLiteral("printf 'GROUP_HISTORY_%1'").arg(index)));
    QCOMPARE(model.groupCommandHistory().size(), TabModel::GroupCommandHistoryLimit);
    QVERIFY(model.groupCommandHistory().first().contains(QStringLiteral("GROUP_HISTORY_20")));
    QVERIFY(model.groupCommandHistory().last().contains(QStringLiteral("GROUP_HISTORY_1")));

    QVERIFY(model.addGroupCommandToHistory(QStringLiteral("printf 'GROUP_HISTORY_10'")));
    QCOMPARE(model.groupCommandHistory().size(), TabModel::GroupCommandHistoryLimit);
    QVERIFY(model.groupCommandHistory().first().contains(QStringLiteral("GROUP_HISTORY_10")));
    QVERIFY(settings.groupInputCommandHistory().isEmpty());
    QVERIFY(otherWindow.groupCommandHistory().isEmpty());

    const QString durableCommand{QStringLiteral("printf 'PERSISTED_GROUP_HISTORY'")};
    QVERIFY(model.addGroupCommandToHistory(durableCommand, true));
    QCOMPARE(settings.groupInputCommandHistory(), QStringList{durableCommand});
    QCOMPARE(otherWindow.groupCommandHistory(), QStringList{durableCommand});

    QVERIFY(model.clearGroupCommandHistory());
    QVERIFY(model.groupCommandHistory().isEmpty());
    QVERIFY(otherWindow.groupCommandHistory().isEmpty());
}

void TabModelTest::savedInputRecipientSets()
{
    TerminalSettings settings;
    const auto existingSets = settings.savedInputRecipientSets();
    for (const auto &saved : existingSets)
        settings.removeInputRecipientSet(saved.toMap().value(QStringLiteral("name")).toString());
    settings.setDefaultPreset(m_shellPreset);
    TerminalPresets presets{&settings};
    TabModel model{&settings, &presets};
    QVERIFY(model.launchTab({.directory = QDir::tempPath()}));
    QTRY_VERIFY(model.currentSession() && model.currentSession()->state() == Session::State::Running);
    QTRY_VERIFY(model.inputRecipients().first().toMap().value(QStringLiteral("oneShotEligible")).toBool());
    const QString id = model.currentPaneId();
    const QStringList ids{id};

    QVERIFY(!model.saveInputRecipientSet(QString{}, ids));
    QVERIFY(!model.saveInputRecipientSet(QStringLiteral("bad\nname"), ids));
    QVERIFY(!model.saveInputRecipientSet(QStringLiteral("duplicate"), {id, id}));
    QVERIFY(!model.saveInputRecipientSet(QStringLiteral("stale"), {QUuid::createUuid().toString(QUuid::WithoutBraces)}));
    QCOMPARE(model.savedInputRecipientSets(), QVariantList{});

    for (int index = 0; index < TabModel::SavedInputRecipientSetLimit; ++index)
        QVERIFY(model.saveInputRecipientSet(QStringLiteral("Target %1").arg(index), ids));
    QCOMPARE(model.savedInputRecipientSets().size(), TabModel::SavedInputRecipientSetLimit);
    QVERIFY(!model.saveInputRecipientSet(QStringLiteral("Overflow"), ids));
    QVERIFY(model.saveInputRecipientSet(QStringLiteral("TARGET 0"), ids));
    QCOMPARE(model.savedInputRecipientSets().size(), TabModel::SavedInputRecipientSetLimit);
    QCOMPARE(model.savedInputRecipientSets().first().toMap().value(QStringLiteral("name")).toString(), QStringLiteral("TARGET 0"));
    QCOMPARE(model.savedInputRecipientSets().first().toMap().value(QStringLiteral("recipientIds")).toStringList(), ids);

    TabModel otherWindow{&settings, &presets};
    QVERIFY(otherWindow.savedInputRecipientSets().isEmpty());
    QVERIFY(model.saveInputRecipientSet(QStringLiteral("TARGET 0"), ids, true));
    QCOMPARE(model.savedInputRecipientSets().first().toMap().value(QStringLiteral("persistent")).toBool(), true);
    QCOMPARE(otherWindow.savedInputRecipientSets().size(), 1);
    const auto targetKeys = otherWindow.savedInputRecipientSets().first().toMap().value(QStringLiteral("targetKeys")).toStringList();
    QCOMPARE(targetKeys.size(), 1);
    QVERIFY(targetKeys.first() != id);
    QCOMPARE(otherWindow.savedInputRecipientSets().first().toMap().value(QStringLiteral("persistent")).toBool(), true);
    QVERIFY(model.removeInputRecipientSet(QStringLiteral("target 0")));
    QCOMPARE(model.savedInputRecipientSets().size(), TabModel::SavedInputRecipientSetLimit - 1);
    QVERIFY(otherWindow.savedInputRecipientSets().isEmpty());
    QVERIFY(!model.removeInputRecipientSet(QStringLiteral("missing")));
}

void TabModelTest::inputRecipientSetPortableFiles()
{
    TerminalSettings settings;
    const auto existingSets = settings.savedInputRecipientSets();
    for (const auto &saved : existingSets)
        settings.removeInputRecipientSet(saved.toMap().value(QStringLiteral("name")).toString());
    settings.setDefaultPreset(m_shellPreset);
    TerminalPresets presets{&settings};
    TabModel source{&settings, &presets};
    QVERIFY(source.launchTab({.directory = QDir::tempPath()}));
    QTRY_VERIFY(source.currentSession() && source.currentSession()->state() == Session::State::Running);
    QTRY_VERIFY(source.inputRecipients().first().toMap().value(QStringLiteral("broadcastEligible")).toBool());
    const QString id = source.currentPaneId();
    QVERIFY(source.saveInputRecipientSet(QStringLiteral("Portable Targets"), {id}));

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QUrl exportedUrl = QUrl::fromLocalFile(directory.filePath(QStringLiteral("recipients.json")));
    QVERIFY(source.exportInputRecipientSet(QStringLiteral("Portable Targets"), exportedUrl));
    QFile exportedFile(exportedUrl.toLocalFile());
    QVERIFY(exportedFile.open(QIODevice::ReadOnly));
    const auto exportedBytes = exportedFile.readAll();
    QVERIFY(!exportedBytes.isEmpty());
    QVERIFY(!exportedBytes.contains(id.toUtf8()));

    const auto preview = source.previewInputRecipientSetImport(exportedUrl);
    QVERIFY(preview.value(QStringLiteral("valid")).toBool());
    QCOMPARE(preview.value(QStringLiteral("name")).toString(), QStringLiteral("Portable Targets"));
    const auto targetKeys = preview.value(QStringLiteral("targetKeys")).toStringList();
    QCOMPARE(targetKeys.size(), 1);
    QVERIFY(targetKeys.first() != id);
    QCOMPARE(preview.value(QStringLiteral("targetSummaries")).toStringList().size(), 1);

    TabModel destination{&settings, &presets};
    QVERIFY(destination.importInputRecipientSet(QStringLiteral("Imported Targets"), targetKeys));
    QVERIFY(!destination.importInputRecipientSet(QStringLiteral("imported targets"), targetKeys));
    QVERIFY(!destination.importInputRecipientSet(QStringLiteral("Bad Targets"), {}));
    const auto memorySet = destination.savedInputRecipientSets().first().toMap();
    QVERIFY(memorySet.value(QStringLiteral("recipientIds")).toStringList().isEmpty());
    QCOMPARE(memorySet.value(QStringLiteral("targetKeys")).toStringList(), targetKeys);
    QVERIFY(!memorySet.value(QStringLiteral("persistent")).toBool());

    QVERIFY(destination.importInputRecipientSet(QStringLiteral("Device Targets"), targetKeys, true));
    QCOMPARE(settings.savedInputRecipientSets().size(), 1);
    QVERIFY(destination.removeInputRecipientSet(QStringLiteral("Device Targets")));
    QVERIFY(settings.savedInputRecipientSets().isEmpty());
    for (const int index : {1, 4, 5}) {
        QJsonArray overflowingIdentity{1, 0, QString{}, QString{}, 0, 0, QString{}, QString{}, false};
        overflowingIdentity[index] = std::numeric_limits<int>::max();
        const QString overflowingTargetKey = QString::fromUtf8(QJsonDocument(overflowingIdentity).toJson(QJsonDocument::Compact));
        QVERIFY(!destination.importInputRecipientSet(QStringLiteral("Overflow Target %1").arg(index), {overflowingTargetKey}));
    }

    const QUrl invalidUrl = QUrl::fromLocalFile(directory.filePath(QStringLiteral("invalid.json")));
    QFile invalidFile(invalidUrl.toLocalFile());
    QVERIFY(invalidFile.open(QIODevice::WriteOnly));
    QCOMPARE(invalidFile.write("[]"), qint64(2));
    invalidFile.close();
    QVERIFY(!source.previewInputRecipientSetImport(invalidUrl).value(QStringLiteral("valid")).toBool());
}

void TabModelTest::inputRecipientTargetScopes()
{
    TerminalSettings settings;
    settings.setDefaultPreset(m_shellPreset);
    TerminalPresets presets{&settings};
    TabModel model{&settings, &presets};
    QVERIFY(model.launchTab({.directory = QDir::tempPath()}));
    QTRY_COMPARE(model.currentSession()->state(), Session::State::Running);
    QVERIFY(model.splitPane(Qt::RightEdge));
    QTRY_COMPARE(model.currentTab()->paneCount(), 2);
    QTRY_VERIFY(std::ranges::all_of(model.inputRecipients(), [](const QVariant &recipient) {
        return recipient.toMap().value(QStringLiteral("broadcastEligible")).toBool();
    }));

    const auto visibleRecipients = model.inputRecipients();
    QCOMPARE(visibleRecipients.size(), 2);
    for (const auto &recipient : visibleRecipients) {
        const auto row = recipient.toMap();
        QCOMPARE(row.value(QStringLiteral("tabIndex")).toInt(), model.currentIndex());
        QVERIFY(row.value(QStringLiteral("activeInTab")).toBool());
        QVERIFY(row.value(QStringLiteral("visible")).toBool());
    }

    model.currentTab()->setMaximized(true);
    const auto maximizedRecipients = model.inputRecipients();
    QCOMPARE(maximizedRecipients.size(), 2);
    int visibleCount = 0;
    int currentVisibleCount = 0;
    for (const auto &recipient : maximizedRecipients) {
        const auto row = recipient.toMap();
        QVERIFY(row.value(QStringLiteral("activeInTab")).toBool());
        if (row.value(QStringLiteral("visible")).toBool()) {
            ++visibleCount;
            if (row.value(QStringLiteral("id")).toString() == model.currentPaneId()) ++currentVisibleCount;
        }
    }
    QCOMPARE(visibleCount, 1);
    QCOMPARE(currentVisibleCount, 1);
}

void TabModelTest::liveInputBroadcast()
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
    QVERIFY(model.launchTab({.directory = QDir::tempPath()}));
    auto *source = model.currentSession();
    QTRY_COMPARE(source->state(), Session::State::Running);
    QVERIFY(model.setTabGroup(model.tabAt(0), QStringLiteral("broadcast-review")));

    QTRY_VERIFY(std::ranges::all_of(model.inputRecipients(), [](const QVariant &recipient) {
        return recipient.toMap().value(QStringLiteral("eligible")).toBool();
    }));
    const auto recipients = model.inputRecipients();
    QCOMPARE(recipients.size(), 3);
    QCOMPARE(model.inputBroadcastRecipientLimit(), 256);
    QVERIFY(std::ranges::any_of(recipients, [](const QVariant &recipient) {
        return recipient.toMap().value(QStringLiteral("tabGroup")).toString() == QStringLiteral("broadcast-review");
    }));
    const auto sourceId = model.currentPaneId();
    QVariantList withoutSource;
    for (const auto &recipient : recipients) {
        if (recipient.toMap().value(QStringLiteral("id")).toString() != sourceId) withoutSource.append(recipient);
    }
    QCOMPARE(withoutSource.size(), 2);
    QVERIFY(!model.startInputBroadcast(withoutSource));
    QVERIFY(!model.inputBroadcastActive());
    QVERIFY(model.startInputBroadcast(recipients));
    QVERIFY(model.inputBroadcastActive());
    QVERIFY(!model.inputBroadcastPaused());
    QVERIFY(model.inputBroadcastRecipientIds().contains(sourceId));
    QCOMPARE(model.inputBroadcastRecipientIds().size(), 3);

    const QByteArray broadcastCommand = QByteArrayLiteral("printf 'KWI_LIVE_BROADCAST_OK\\n'\r");
    QVERIFY(source->sendInteractiveInput(broadcastCommand, true));
    QTRY_VERIFY(first->historyText().contains(QStringLiteral("KWI_LIVE_BROADCAST_OK")));
    QTRY_VERIFY(second->historyText().contains(QStringLiteral("KWI_LIVE_BROADCAST_OK")));
    QTRY_VERIFY(source->historyText().contains(QStringLiteral("KWI_LIVE_BROADCAST_OK")));

    QTRY_VERIFY(std::ranges::all_of(model.inputRecipients(), [](const QVariant &recipient) {
        return recipient.toMap().value(QStringLiteral("eligible")).toBool();
    }));
    QVERIFY(model.pauseInputBroadcast());
    QVERIFY(model.inputBroadcastStatus().contains(QStringLiteral("other 2 panes do not")));
    const QByteArray pausedCommand = QByteArrayLiteral("printf 'KWI_LIVE_BROADCAST_PAUSED_OK\\n'\r");
    QVERIFY(source->sendInteractiveInput(pausedCommand, true));
    QTRY_VERIFY(source->historyText().contains(QStringLiteral("KWI_LIVE_BROADCAST_PAUSED_OK")));
    QTRY_VERIFY(std::ranges::all_of(model.inputRecipients(), [](const QVariant &recipient) {
        return recipient.toMap().value(QStringLiteral("eligible")).toBool();
    }));
    QVERIFY(!first->historyText().contains(QStringLiteral("KWI_LIVE_BROADCAST_PAUSED_OK")));
    QVERIFY(!second->historyText().contains(QStringLiteral("KWI_LIVE_BROADCAST_PAUSED_OK")));

    QTRY_VERIFY(std::ranges::all_of(model.inputRecipients(), [](const QVariant &recipient) {
        return recipient.toMap().value(QStringLiteral("eligible")).toBool();
    }));
    QVERIFY(model.resumeInputBroadcast());
    first->setPrivatePane(true);
    QVERIFY(!model.inputBroadcastActive());
    QVERIFY(model.inputBroadcastStatus().contains(QStringLiteral("stopped")));
    first->setPrivatePane(false);

    QTRY_VERIFY(std::ranges::all_of(model.inputRecipients(), [](const QVariant &recipient) {
        return recipient.toMap().value(QStringLiteral("eligible")).toBool();
    }));
    QVERIFY(model.startInputBroadcast(model.inputRecipients()));
    model.stopInputBroadcast();
    QVERIFY(!model.inputBroadcastActive());
    const QByteArray stoppedCommand = QByteArrayLiteral("printf 'KWI_LIVE_BROADCAST_STOPPED_OK\\n'\r");
    QVERIFY(source->sendInteractiveInput(stoppedCommand, true));
    QTRY_VERIFY(source->historyText().contains(QStringLiteral("KWI_LIVE_BROADCAST_STOPPED_OK")));
    QTRY_VERIFY(std::ranges::all_of(model.inputRecipients(), [](const QVariant &recipient) {
        return recipient.toMap().value(QStringLiteral("eligible")).toBool();
    }));
    QVERIFY(!first->historyText().contains(QStringLiteral("KWI_LIVE_BROADCAST_STOPPED_OK")));
    QVERIFY(!second->historyText().contains(QStringLiteral("KWI_LIVE_BROADCAST_STOPPED_OK")));

    QTRY_VERIFY(std::ranges::all_of(model.inputRecipients(), [](const QVariant &recipient) {
        return recipient.toMap().value(QStringLiteral("eligible")).toBool();
    }));
    QVERIFY(model.startInputBroadcast(model.inputRecipients()));
    model.setCurrentIndex(0);
    QVERIFY(!model.inputBroadcastActive());
    model.setCurrentIndex(2);
    QTRY_VERIFY(std::ranges::all_of(model.inputRecipients(), [](const QVariant &recipient) {
        return recipient.toMap().value(QStringLiteral("eligible")).toBool();
    }));
    QVERIFY(model.startInputBroadcast(model.inputRecipients()));
    QVERIFY(first->setInputBuffering(true));
    QVERIFY(!model.inputBroadcastActive());
    QVERIFY(first->setInputBuffering(false));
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
    model.currentTab()->setLaunchTitle(QStringLiteral("Original"));
    model.currentTab()->setCustomTitle(QStringLiteral("R&D"));
    model.currentTab()->setTabColor(QStringLiteral("#2365ae"));
    model.currentTab()->setCustomIcon(QStringLiteral("network-server"));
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
    QCOMPARE(model.currentTab()->launchTitle(), QStringLiteral("Original"));
    QCOMPARE(model.currentTab()->title(), QStringLiteral("R&D"));
    QCOMPARE(model.currentTab()->tabColor(), QStringLiteral("#2365ae"));
    QCOMPARE(model.currentTab()->customIcon(), QStringLiteral("network-server"));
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
    QVERIFY(presets.savePreset(name,initial));
    QVERIFY(sync.start(&model,QUrl::fromLocalFile(dir.path()),channel,name,QString::fromLatin1(pass),true));
    QTRY_VERIFY_WITH_TIMEOUT(!sync.busy(),15000);
    auto graph=ProfileSync::readGraph(dir.path(),channel,name,pass);QVERIFY2(graph.ok,qPrintable(graph.error));QCOMPARE(graph.nodes.size(),1);
    auto id=ProfileSync::heads(graph.nodes).first();
    auto remote=graph.nodes.value(id).document;auto launch=remote.value(QStringLiteral("launch")).toObject();
    launch.insert(QStringLiteral("directoryMode"),1);remote.insert(QStringLiteral("launch"),launch);
    ProfileSync::Node branch{QStringLiteral("11111111111111111111111111111111"),{id},remote,{}};
    QVERIFY(ProfileSync::writeNode(dir.path(),channel,name,branch,pass));
    auto local=initial;local.command.append(QStringLiteral("-i"));QVERIFY(presets.savePreset(name,local));
    sync.poll();QTRY_VERIFY_WITH_TIMEOUT(!sync.busy(),15000);
    // A published merge and local update must both have completed.
    QVERIFY2(presets.preset(name)->launch.directoryMode==LaunchSettings::DirectoryMode::Home,qPrintable(sync.message()));
    QCOMPARE(presets.preset(name)->launch.command,local.command);QCOMPARE(presets.preset(name)->launch.environment,initial.environment);
    graph=ProfileSync::readGraph(dir.path(),channel,name,pass);QVERIFY2(graph.ok,qPrintable(graph.error));
    QCOMPARE(graph.nodes.size(),3);id=ProfileSync::heads(graph.nodes).first();
    remote=graph.nodes.value(id).document;launch=remote.value(QStringLiteral("launch")).toObject();
    launch.insert(QStringLiteral("command"),QJsonArray{QStringLiteral("/bin/sh"),QStringLiteral("-c"),QStringLiteral("true")});remote.insert(QStringLiteral("launch"),launch);
    branch={QStringLiteral("22222222222222222222222222222222"),{id},remote,{}};
    QVERIFY(ProfileSync::writeNode(dir.path(),channel,name,branch,pass));
    local=presets.preset(name)->launch;local.command={QStringLiteral("/bin/sh"),QStringLiteral("-l")};QVERIFY(presets.savePreset(name,local));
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

    {
        TerminalSettings settings;
        TerminalPresets presets{&settings};
        TerminalSession shell{&settings, &presets};
        const TerminalLaunch failed{.program = QStringLiteral("/bin/sh"), .arguments = {QStringLiteral("-c"), QStringLiteral("exit 255")}};
        shell.setSshReconnect(failed);
        QSignalSpy exits(&shell, &TerminalSession::exited);
        QVERIFY(shell.start(failed));
        QTRY_COMPARE(exits.size(), 1);
        QVERIFY(shell.canRetryReconnect());
        QVERIFY(!shell.reconnectPending());
        shell.retryReconnect();
        QTRY_COMPARE(exits.size(), 2);
        QVERIFY(shell.canRetryReconnect());
        shell.setPrivatePane(true);
        QVERIFY(!shell.canRetryReconnect());
        QVERIFY(shell.reconnectStatus().isEmpty());
        shell.retryReconnect();
        QCOMPARE(shell.state(), Session::State::Exited);
    }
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
    const auto workgroup = WorkflowStore::workgroupSshCommand(QStringLiteral("user@test-host"), 2222,
        QStringLiteral("/srv/project & 'quoted'"), QStringLiteral("make check"));
    QVERIFY(workgroup.contains(QStringLiteral("-tt")));
    QVERIFY(workgroup.contains(QStringLiteral("-p")));
    QVERIFY(workgroup.contains(QStringLiteral("2222")));
    QVERIFY(workgroup.contains(QStringLiteral("StrictHostKeyChecking=ask")));
    QVERIFY(workgroup.contains(QStringLiteral("ForwardAgent=no")));
    QVERIFY(workgroup.contains(QStringLiteral("ClearAllForwardings=yes")));
    QCOMPARE(workgroup.at(workgroup.size() - 2), QStringLiteral("user@test-host"));
    QVERIFY(workgroup.last().contains(QStringLiteral("'\\''")));
    QVERIFY(WorkflowStore::workgroupSshCommand(QStringLiteral("-oProxyCommand=bad"), 22,
        QStringLiteral("/srv/project"), {}).isEmpty());
    QVERIFY(WorkflowStore::workgroupSshCommand(QStringLiteral("test-host"), 22,
        QStringLiteral("relative"), {}).isEmpty());
    QVERIFY(WorkflowStore::workgroupSshCommand(QStringLiteral("test-host"), 22,
        QStringLiteral("/srv/project"), QString(8193, QLatin1Char('x'))).isEmpty());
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
    ReplayBuffer historyRange(20,2);
    QVERIFY(historyRange.feed("zero\r\none\r\ntwo\r\nthree\r\nfour"));
    QVERIFY(historyRange.scrollFromBottom(1));
    QVERIFY(!historyRange.scrollFromBottom(100)); // Never clamp a historical graphics request to another viewport.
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
    QCOMPARE(WorkflowStore::sshProfileArguments(QStringLiteral("db.example"), QStringLiteral("teamuser"), 2222,
        QStringLiteral("edge.example,core.example")),
        (QStringList{QStringLiteral("-l"), QStringLiteral("teamuser"), QStringLiteral("-p"), QStringLiteral("2222"),
            QStringLiteral("-J"), QStringLiteral("edge.example,core.example")}));
    QVERIFY(WorkflowStore::sshProfileArguments(QStringLiteral("db.example"), {}, 0, QStringLiteral("edge.example,,core.example")).isEmpty());
    QCOMPARE(WorkflowStore::sshProfileArguments(QStringLiteral("ops@db.example"), QStringLiteral("teamuser"), 2222, {}),
        (QStringList{QStringLiteral("-p"), QStringLiteral("2222")}));
    QCOMPARE(WorkflowStore::remoteCommand(QStringLiteral("ssh"), QStringLiteral("db.example"), 0, {}, 0,
        QStringLiteral("teamuser"), 2222, QStringLiteral("bastion.example")),
        (QStringList{QStringLiteral("ssh"), QStringLiteral("-l"), QStringLiteral("teamuser"), QStringLiteral("-p"),
            QStringLiteral("2222"), QStringLiteral("-J"), QStringLiteral("bastion.example"), QStringLiteral("db.example")}));
    QCOMPARE(WorkflowStore::remoteCommand(QStringLiteral("sftp"), QStringLiteral("db.example"), 0, {}, 0,
        QStringLiteral("teamuser"), 2222, QStringLiteral("bastion.example")),
        (QStringList{QStringLiteral("sftp"), QStringLiteral("-o"), QStringLiteral("User=teamuser"), QStringLiteral("-P"),
            QStringLiteral("2222"), QStringLiteral("-o"), QStringLiteral("ProxyJump=bastion.example"), QStringLiteral("db.example")}));
    QCOMPARE(WorkflowStore::remoteCommand(QStringLiteral("mosh"), QStringLiteral("db.example"), 0, {}, 0,
        QStringLiteral("teamuser"), 2222, QStringLiteral("bastion.example")),
        (QStringList{QStringLiteral("mosh"), QStringLiteral("--ssh=ssh -l teamuser -p 2222 -J bastion.example"), QStringLiteral("db.example")}));
    const auto explicitUser = WorkflowStore::remoteCommand(QStringLiteral("ssh"), QStringLiteral("ops@db.example"), 0, {}, 0,
        QStringLiteral("teamuser"), 2222, {});
    QVERIFY(!explicitUser.contains(QStringLiteral("teamuser")));
    QVERIFY(explicitUser.contains(QStringLiteral("ops@db.example")));
    const auto reconnectProfile = WorkflowStore::reconnectingSshCommand(QStringLiteral("db.example"), QStringLiteral("teamuser"),
        2222, QStringLiteral("bastion.example"));
    QVERIFY(reconnectProfile.contains(QStringLiteral("-l")));
    QVERIFY(reconnectProfile.contains(QStringLiteral("-J")));
    QTemporaryDir identityDirectory;
    QVERIFY(identityDirectory.isValid());
    QFile identityFile(identityDirectory.filePath(QStringLiteral("local identity")));
    QVERIFY(identityFile.open(QIODevice::WriteOnly));
    QVERIFY(identityFile.write("fixture identity material") > 0);
    identityFile.close();
    const auto identityPath = QFileInfo(identityFile.fileName()).canonicalFilePath();
    const auto identityArgs = WorkflowStore::sshProfileArguments(QStringLiteral("db.example"), {}, 0, {}, {}, identityPath);
    QCOMPARE(identityArgs, (QStringList{QStringLiteral("-i"), identityPath, QStringLiteral("-o"), QStringLiteral("IdentitiesOnly=yes")}));
    QVERIFY(WorkflowStore::sshProfileArguments(QStringLiteral("db.example"), {}, 0, {}, {},
        identityDirectory.filePath(QStringLiteral("missing"))).isEmpty());
    const auto identitySsh = WorkflowStore::remoteCommand(QStringLiteral("ssh"), QStringLiteral("db.example"), 0, {}, 0,
        {}, 0, {}, {}, identityPath);
    QVERIFY(identitySsh.contains(QStringLiteral("-i")));
    QVERIFY(identitySsh.contains(identityPath));
    QVERIFY(identitySsh.contains(QStringLiteral("IdentitiesOnly=yes")));
    const auto identitySftp = WorkflowStore::remoteCommand(QStringLiteral("sftp"), QStringLiteral("db.example"), 0, {}, 0,
        {}, 0, {}, {}, identityPath);
    QVERIFY(identitySftp.contains(QStringLiteral("-i")));
    QVERIFY(identitySftp.contains(identityPath));
    const auto identityMosh = WorkflowStore::remoteCommand(QStringLiteral("mosh"), QStringLiteral("db.example"), 0, {}, 0,
        {}, 0, {}, {}, identityPath);
    QCOMPARE(identityMosh.at(1), QStringLiteral("--ssh='ssh' '-i' '%1' '-o' 'IdentitiesOnly=yes'").arg(identityPath));
    const auto identityForward = WorkflowStore::remoteCommand(QStringLiteral("forward"), QStringLiteral("db.example"),
        8080, QStringLiteral("localhost"), 80, {}, 0, {}, {}, identityPath);
    QVERIFY(identityForward.contains(identityPath));
    const auto identityReconnect = WorkflowStore::reconnectingSshCommand(QStringLiteral("db.example"), {}, 0, {}, {}, identityPath);
    QVERIFY(identityReconnect.contains(identityPath));
    if (!WorkflowStore::sshProxyHelperAvailable()) {
        QVERIFY(WorkflowStore::sshProfileArguments(QStringLiteral("db.example"), {}, 0, {}, {}, {},
            QStringLiteral("http"), QStringLiteral("proxy.corp.example"), 8080).isEmpty());
        QVERIFY(WorkflowStore::reconnectingSshCommand(QStringLiteral("db.example"), {}, 0, {}, {}, {},
            QStringLiteral("socks5"), QStringLiteral("proxy.corp.example"), 1080).isEmpty());
    }
    if (WorkflowStore::sshProxyHelperAvailable()) {
        const auto httpProxy = WorkflowStore::sshProfileArguments(QStringLiteral("db.example"), {}, 0, {}, {}, {},
            QStringLiteral("http"), QStringLiteral("proxy.corp.example"), 8080);
        QCOMPARE(httpProxy.size(), 2);
        QCOMPARE(httpProxy.first(), QStringLiteral("-o"));
        QVERIFY(httpProxy.last().startsWith(QStringLiteral("ProxyCommand=")));
        QVERIFY(httpProxy.last().contains(QStringLiteral("--kwing-internal-ssh-proxy")));
        QVERIFY(httpProxy.last().contains(QStringLiteral("--type' 'http")));
        QVERIFY(httpProxy.last().contains(QStringLiteral("--target-host' '%h")));
        QVERIFY(!httpProxy.contains(QStringLiteral("-J")));

        const auto chainedProxy = WorkflowStore::sshProfileArguments(QStringLiteral("db.example"), {}, 0,
            QStringLiteral("edge.example,core.example"), {}, {}, QStringLiteral("socks5"),
            QStringLiteral("proxy.corp.example"), 1080);
        QCOMPARE(chainedProxy.size(), 2);
        QVERIFY(!chainedProxy.contains(QStringLiteral("-J")));
        QVERIFY(chainedProxy.last().contains(QStringLiteral("edge.example")));
        QVERIFY(chainedProxy.last().contains(QStringLiteral("core.example")));
        QVERIFY(chainedProxy.last().contains(QStringLiteral("%%%%h")));
        QVERIFY(chainedProxy.last().contains(QStringLiteral("%%h")));
        QVERIFY(chainedProxy.last().contains(QStringLiteral("-W")));

        const auto proxySftp = WorkflowStore::remoteCommand(QStringLiteral("sftp"), QStringLiteral("db.example"),
            0, {}, 0, {}, 0, {}, {}, {}, QStringLiteral("socks5"), QStringLiteral("proxy.corp.example"), 1080);
        QVERIFY(proxySftp.contains(QStringLiteral("ProxyCommand=")));
        const auto proxyMosh = WorkflowStore::remoteCommand(QStringLiteral("mosh"), QStringLiteral("db.example"),
            0, {}, 0, {}, 0, {}, {}, {}, QStringLiteral("http"), QStringLiteral("proxy.corp.example"), 8080);
        QVERIFY(proxyMosh.at(1).contains(QStringLiteral("--kwing-internal-ssh-proxy")));
        const auto proxyForward = WorkflowStore::remoteCommand(QStringLiteral("forward"), QStringLiteral("db.example"),
            8080, QStringLiteral("localhost"), 80, {}, 0, {}, {}, {}, QStringLiteral("http"),
            QStringLiteral("proxy.corp.example"), 8080);
        QVERIFY(proxyForward.contains(QStringLiteral("ProxyCommand=")));
        const auto proxyReconnect = WorkflowStore::reconnectingSshCommand(QStringLiteral("db.example"), {}, 0, {}, {}, {},
            QStringLiteral("socks5"), QStringLiteral("proxy.corp.example"), 1080);
        QVERIFY(proxyReconnect.contains(QStringLiteral("ProxyCommand=")));
    }
    const QStringList sshEnvironment{QStringLiteral("APP_ENV=staging"), QStringLiteral("LABEL=green blue")};
    QVERIFY(WorkflowStore::validSshEnvironmentRules(QStringLiteral("APP_ENV=staging\n-LANG")));
    QVERIFY(!WorkflowStore::validSshEnvironmentRules(QStringLiteral("APP ENV=staging")));
    QVERIFY(!WorkflowStore::validSshEnvironmentRules(QStringLiteral("APP_ENV=staging\nAPP_ENV=duplicate")));
    QVERIFY(WorkflowStore::validSshEnvironmentRules(QStringLiteral("TERM=x")));
    const auto sshEnvironmentArgs = WorkflowStore::sshProfileArguments(QStringLiteral("db.example"), {}, 0, {}, sshEnvironment);
    QCOMPARE(sshEnvironmentArgs, (QStringList{QStringLiteral("-o"), QStringLiteral("SetEnv=APP_ENV=\"staging\" LABEL=\"green blue\"")}));
    const auto sshEnvironmentCommand = WorkflowStore::remoteCommand(QStringLiteral("ssh"), QStringLiteral("db.example"),
        0, {}, 0, {}, 0, {}, sshEnvironment);
    QCOMPARE(sshEnvironmentCommand.count(QStringLiteral("SetEnv=APP_ENV=\"staging\" LABEL=\"green blue\"")), 1);
    const auto sftpEnvironmentCommand = WorkflowStore::remoteCommand(QStringLiteral("sftp"), QStringLiteral("db.example"),
        0, {}, 0, {}, 0, {}, sshEnvironment);
    QCOMPARE(sftpEnvironmentCommand.count(QStringLiteral("SetEnv=APP_ENV=\"staging\" LABEL=\"green blue\"")), 1);
    const auto forwardingEnvironmentCommand = WorkflowStore::remoteCommand(QStringLiteral("forward"), QStringLiteral("db.example"),
        8080, QStringLiteral("localhost"), 80, {}, 0, {}, sshEnvironment);
    QVERIFY(!forwardingEnvironmentCommand.contains(QStringLiteral("SetEnv=APP_ENV=\"staging\" LABEL=\"green blue\"")));
    const auto moshEnvironmentCommand = WorkflowStore::remoteCommand(QStringLiteral("mosh"), QStringLiteral("db.example"),
        0, {}, 0, {}, 0, {}, sshEnvironment);
    QCOMPARE(moshEnvironmentCommand.at(1), QStringLiteral("--ssh='ssh' '-o' 'SetEnv=APP_ENV=\"staging\" LABEL=\"green blue\"'"));
    const auto reconnectEnvironmentCommand = WorkflowStore::reconnectingSshCommand(QStringLiteral("db.example"), {}, 0, {}, sshEnvironment);
    QVERIFY(reconnectEnvironmentCommand.contains(QStringLiteral("SetEnv=APP_ENV=\"staging\" LABEL=\"green blue\"")));
    QVERIFY(WorkflowStore::remoteCommand(QStringLiteral("ssh"), QStringLiteral("db.example"), 0, {}, 0,
        {}, 0, {}, {QStringLiteral("BAD KEY=value")}).isEmpty());
    QVERIFY(WorkflowStore::remoteCommand(QStringLiteral("ssh"), QStringLiteral("db.example"), 0, {}, 0,
        QStringLiteral("team user"), 2222, {}).isEmpty());
    QVERIFY(WorkflowStore::remoteCommand(QStringLiteral("ssh"), QStringLiteral("db.example"), 0, {}, 0,
        {}, 2222, QStringLiteral("-oProxyCommand=bad")).isEmpty());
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

    const QString name = QStringLiteral("Sixel cursor policy ") + QUuid::createUuid().toString(QUuid::WithoutBraces);
    const LaunchSettings recipe{.command = {QStringLiteral("/bin/sh")}};
    TerminalPresetInteraction interaction{};
    interaction.sixelScrollsRight = 0;
    QVERIFY(presets.savePreset(name, recipe, true, {}, {}, 0, -1, {}, {}, {}, -1, -2,
                               -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, interaction));
    QVERIFY(presets.setDefaultPreset(name));

    session.feed(image);
    QVERIFY(session.snapshot(frame));
    QCOMPARE(frame.cursor, QPoint(3, 1)); // The preset disables the global rightward-advance setting.

    interaction.sixelScrollsRight = 1;
    QVERIFY(presets.savePreset(name, recipe, true, {}, {}, 0, -1, {}, {}, {}, -1, -2,
                               -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, interaction));
    session.feed(image);
    QVERIFY(session.snapshot(frame));
    QCOMPARE(frame.cursor, QPoint(0, 2)); // Editing the preset updates this existing terminal session.
}

void TabModelTest::presetApplicationTitlePolicyAppliesToLiveSessions()
{
    TerminalSettings settings;
    TerminalPresets presets{&settings};
    const QString name = QStringLiteral("Title policy ") + QUuid::createUuid().toString(QUuid::WithoutBraces);
    const LaunchSettings recipe{.command = {QStringLiteral("/bin/sh")}};
    QVERIFY(presets.savePreset(name, recipe, true, {}, {}, 0, -1, {}, {}, {}, -1, -2, 0, 1));
    QVERIFY(presets.setDefaultPreset(name));

    TerminalSession session{&settings, &presets};
    QVERIFY(!session.applicationTitleChangesEnabled());
    session.feed("\x1b]2;blocked-by-preset\a");
    QVERIFY(!session.hasApplicationTitle());

    QVERIFY(session.applyOutputWatchProfileSetting(QStringLiteral("allow-application-title"), true));
    QVERIFY(session.applicationTitleChangesEnabled());
    session.feed("\x1b]2;allowed-by-watch\a");
    QCOMPARE(session.applicationTitle(), QStringLiteral("allowed-by-watch"));

    QSignalSpy titleReportSpy(&session, &Session::protocolReplyRequested);
    session.feed("\x1b]2;bad;$(touch /tmp/pwn)&\"hi\a");
    session.feed("\x1b[21");
    QCOMPARE(titleReportSpy.count(), 0);
    session.feed("t");
    QCOMPARE(titleReportSpy.count(), 1);
    QCOMPARE(titleReportSpy.takeFirst().at(0).toByteArray(), QByteArray("\x1b]lbad touch /tmp/pwn hi\x1b\\"));

    session.feed("\x1b]2;title-before-query\a\x1b[21t");
    QCOMPARE(titleReportSpy.count(), 1);
    QCOMPARE(titleReportSpy.takeFirst().at(0).toByteArray(), QByteArray("\x1b]ltitle-before-query\x1b\\"));

    session.feed("\x1b]2;hidden \x1b[21t query\a\x1bPignored \x1b[21t query\x1b\\");
    QCOMPARE(titleReportSpy.count(), 0);
    session.setPrivatePane(true);
    session.feed("\x1b[21t");
    QCOMPARE(titleReportSpy.count(), 0);
    session.setPrivatePane(false);

    QVERIFY(session.applyOutputWatchProfileSetting(QStringLiteral("allow-application-title"), false));
    QVERIFY(!session.hasApplicationTitle());
    session.feed("\x1b]2;blocked-again\a");
    QVERIFY(!session.hasApplicationTitle());

    session.setPrivatePane(true);
    session.setPrivatePane(false);
    QVERIFY(presets.savePreset(name, recipe, true, {}, {}, 0, -1, {}, {}, {}, -1, -2, 1, 0));
    QVERIFY(session.applicationTitleChangesEnabled());
    session.feed("\x1b]2;allowed-after-preset-edit\a");
    QCOMPARE(session.applicationTitle(), QStringLiteral("allowed-after-preset-edit"));
    session.feed("\x1b[21t");
    QCOMPARE(titleReportSpy.count(), 0);
}

void TabModelTest::presetMouseReportingPoliciesApplyToLiveSessions()
{
    TerminalSettings settings;
    TerminalPresets presets{&settings};
    const QString name = QStringLiteral("Mouse policy ") + QUuid::createUuid().toString(QUuid::WithoutBraces);
    const LaunchSettings recipe{.command = {QStringLiteral("/bin/sh")}};
    QVERIFY(presets.savePreset(name, recipe, true, {}, {}, 0, -1, {}, {}, {}, -1, -2, -1, -1, 0, 0, 0, 1));
    QVERIFY(presets.setDefaultPreset(name));

    TerminalSession session{&settings, &presets};
    session.feed("\x1b[?1000h");
    QVERIFY(!session.mouseReportingEnabled());
    QVERIFY(!session.mouseWheelReportingEnabled());
    QVERIFY(!session.mouseClickReportingEnabled());

    QVERIFY(session.applyOutputWatchProfileSetting(QStringLiteral("allow-mouse-reporting"), true));
    QVERIFY(!session.mouseReportingEnabled()); // The preset's alternate-screen-only limit still applies.
    QVERIFY(session.applyOutputWatchProfileSetting(QStringLiteral("restrict-mouse-reporting-to-alternate-screen"), false));
    QVERIFY(session.applyOutputWatchProfileSetting(QStringLiteral("allow-mouse-wheel-reporting"), true));
    QVERIFY(session.applyOutputWatchProfileSetting(QStringLiteral("allow-mouse-clicks-and-drags"), true));
    QVERIFY(session.mouseReportingEnabled());
    QVERIFY(session.mouseWheelReportingEnabled());
    QVERIFY(session.mouseClickReportingEnabled());

    QVERIFY(presets.savePreset(name, recipe, true, {}, {}, 0, -1, {}, {}, {}, -1, -2, -1, -1, 1, 1, 1, -1));
    // Explicit per-pane policy remains above a changed preset.
    QVERIFY(session.applyOutputWatchProfileSetting(QStringLiteral("allow-mouse-reporting"), false));
    QVERIFY(session.mouseReportingEnabled());
    QVERIFY(session.applyOutputWatchProfileSetting(QStringLiteral("allow-mouse-reporting"), true));
    QVERIFY(session.mouseReportingEnabled());
    QVERIFY(session.applyOutputWatchProfileSetting(QStringLiteral("allow-mouse-wheel-reporting"), false));
    QVERIFY(!session.mouseWheelReportingEnabled());
    QVERIFY(session.applyOutputWatchProfileSetting(QStringLiteral("allow-mouse-clicks-and-drags"), false));
    QVERIFY(!session.mouseClickReportingEnabled());
}

void TabModelTest::presetAlternateScrollPoliciesApplyToLiveSessions()
{
    TerminalSettings settings;
    TerminalPresets presets{&settings};
    const QString name = QStringLiteral("Alternate scroll policy ") + QUuid::createUuid().toString(QUuid::WithoutBraces);
    const LaunchSettings recipe{.command = {QStringLiteral("/bin/sh")}};
    QVERIFY(presets.savePreset(name, recipe, true, {}, {}, 0, -1, {}, {}, {}, -1, -2, -1, -1,
                               -1, -1, -1, -1, -1, 0, 0, -1, 1));
    QVERIFY(presets.setDefaultPreset(name));

    TerminalSession session{&settings, &presets};
    QVERIFY(session.selectionAutoscrollEnabled());
    session.feed("\x1b[?1007h");
    QVERIFY(!session.alternateScrollEnabled());
    QVERIFY(!session.alternateScrollHorizontalEnabled());

    session.feed("\x1b[?1007l");
    session.feed("\x1b[?1049h");
    QVERIFY(!session.selectionAutoscrollEnabled());
    QVERIFY(!session.alternateScrollEnabled());
    QVERIFY(session.applyOutputWatchProfileSetting(QStringLiteral("allow-alternate-scroll"), true));
    QVERIFY(!session.alternateScrollEnabled()); // A pane override still requires the app mode or the preset auto policy.

    QVERIFY(presets.savePreset(name, recipe, true, {}, {}, 0, -1, {}, {}, {}, -1, -2, -1, -1,
                               -1, -1, -1, -1, -1, 0, 1, 0, 1));
    QVERIFY(session.alternateScrollEnabled());
    QVERIFY(session.alternateScrollHorizontalEnabled());
    QVERIFY(!session.selectionAutoscrollEnabled());
    QVERIFY(session.applyOutputWatchProfileSetting(QStringLiteral("allow-alternate-scroll"), false));
    QVERIFY(!session.alternateScrollEnabled());

    QVERIFY(session.applyOutputWatchProfileSetting(QStringLiteral("allow-alternate-scroll"), true));
    session.feed("\x1b[?1007l");
    QVERIFY(session.alternateScrollEnabled()); // Automatic mode stays active without DECSET 1007.
    QVERIFY(session.applyOutputWatchProfileSetting(QStringLiteral("allow-alternate-scroll"), false));
    QVERIFY(!session.alternateScrollEnabled());

    session.feed("\x1b[?1049l");
    QVERIFY(session.selectionAutoscrollEnabled());
}

void TabModelTest::presetTerminalInteractionPoliciesApplyToLiveSessions()
{
    TerminalSettings settings;
    TerminalPresets presets{&settings};
    const QString name = QStringLiteral("Interaction policy ") + QUuid::createUuid().toString(QUuid::WithoutBraces);
    const LaunchSettings recipe{.command = {QStringLiteral("/bin/sh")}};
    const TerminalPresetInteraction interaction{1, 0, 1, 0, 1, 0, 1, 0, 1, 0, 0, 1, 1, 1, 0};
    QVERIFY(presets.savePreset(name, recipe, true, {}, {}, 0, -1, {}, {}, {}, -1, -2,
                               -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, interaction));
    QVERIFY(presets.setDefaultPreset(name));

    TerminalSession session{&settings, &presets};
    auto *clipboard = QGuiApplication::clipboard();
    const QString originalClipboardText = clipboard->text();
    const QScopeGuard restoreClipboard{[clipboard, originalClipboardText] { clipboard->setText(originalClipboardText); }};
    const auto effective = session.presetProfileSettings();
    QCOMPARE(effective.value(QStringLiteral("show-scrollbar")).toBool(), true);
    QCOMPARE(effective.value(QStringLiteral("auto-hide-scrollbar")).toBool(), false);
    QCOMPARE(effective.value(QStringLiteral("visual-bell")).toBool(), true);
    QCOMPARE(effective.value(QStringLiteral("bold-font")).toBool(), false);
    QCOMPARE(effective.value(QStringLiteral("bold-bright-colors")).toBool(), true);
    QCOMPARE(effective.value(QStringLiteral("sixel-scrolls-right")).toBool(), false);
    QCOMPARE(effective.value(QStringLiteral("confirm-multiline-paste")).toBool(), true);
    QCOMPARE(effective.value(QStringLiteral("confirm-control-code-paste")).toBool(), true);
    QCOMPARE(effective.value(QStringLiteral("confirm-large-paste")).toBool(), false);
    QCOMPARE(effective.value(QStringLiteral("copy-on-select")).toBool(), false);
    QCOMPARE(effective.value(QStringLiteral("require-ctrl-for-links")).toBool(), true);
    QCOMPARE(effective.value(QStringLiteral("allow-bracketed-paste")).toBool(), false);
    QCOMPARE(effective.value(QStringLiteral("allow-terminal-clipboard-writes")).toBool(), false);
    QCOMPARE(effective.value(QStringLiteral("allow-terminal-clipboard-reads")).toBool(), true);
    QCOMPARE(effective.value(QStringLiteral("allow-terminal-primary-reads")).toBool(), true);
    session.feed("\x1b[?2004h");
    QVERIFY(!session.bracketedPasteEnabled());
    session.feed("\x1b]52;c;ZGVuaWVk\x07");
    QCOMPARE(clipboard->text(), originalClipboardText);

    const TerminalPresetInteraction updated{0, 1, 0, 1, 0, 1, 0, 1, -1, 1, 1, 0, 0, 0, 1};
    QVERIFY(presets.savePreset(name, recipe, true, {}, {}, 0, -1, {}, {}, {}, -1, -2,
                               -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, updated));
    const auto changed = session.presetProfileSettings();
    QCOMPARE(changed.value(QStringLiteral("show-scrollbar")).toBool(), false);
    QCOMPARE(changed.value(QStringLiteral("auto-hide-scrollbar")).toBool(), true);
    QCOMPARE(changed.value(QStringLiteral("visual-bell")).toBool(), false);
    QCOMPARE(changed.value(QStringLiteral("bold-font")).toBool(), true);
    QCOMPARE(changed.value(QStringLiteral("bold-bright-colors")).toBool(), false);
    QCOMPARE(changed.value(QStringLiteral("sixel-scrolls-right")).toBool(), true);
    QCOMPARE(changed.value(QStringLiteral("confirm-multiline-paste")).toBool(), false);
    QCOMPARE(changed.value(QStringLiteral("confirm-control-code-paste")).toBool(), false);
    QCOMPARE(changed.value(QStringLiteral("confirm-large-paste")).toBool(), true);
    QCOMPARE(changed.value(QStringLiteral("copy-on-select")).toBool(), true);
    QCOMPARE(changed.value(QStringLiteral("allow-bracketed-paste")).toBool(), true);
    QCOMPARE(changed.value(QStringLiteral("allow-terminal-clipboard-writes")).toBool(), true);
    QCOMPARE(changed.value(QStringLiteral("allow-terminal-clipboard-reads")).toBool(), false);
    QCOMPARE(changed.value(QStringLiteral("allow-terminal-primary-reads")).toBool(), false);
    QVERIFY(session.bracketedPasteEnabled());
    session.feed("\x1b]52;c;YWxsb3dlZA==\x07");
    QCOMPARE(clipboard->text(), QStringLiteral("allowed"));
    QVERIFY(!changed.contains(QStringLiteral("require-ctrl-for-links")));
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

void TabModelTest::sshProxyHttpHandshake()
{
    QTcpServer proxy;
    QVERIFY(proxy.listen(QHostAddress::LocalHost, 0));
    QProcess helper;
    helper.setProcessChannelMode(QProcess::MergedChannels);
    helper.start(QCoreApplication::applicationFilePath(), {QStringLiteral("--kwing-internal-ssh-proxy"),
        QStringLiteral("--type"), QStringLiteral("http"), QStringLiteral("--proxy-host"), QStringLiteral("127.0.0.1"),
        QStringLiteral("--proxy-port"), QString::number(proxy.serverPort()), QStringLiteral("--target-host"),
        QStringLiteral("target.example"), QStringLiteral("--target-port"), QStringLiteral("22")});
    QVERIFY(helper.waitForStarted(5000));
    QTRY_VERIFY_WITH_TIMEOUT(proxy.hasPendingConnections(), 5000);
    auto *peer = proxy.nextPendingConnection();
    QVERIFY(peer);
    QTRY_VERIFY_WITH_TIMEOUT(peer->bytesAvailable() > 0 || peer->waitForReadyRead(100), 5000);
    const auto request = peer->readAll();
    QVERIFY(request.startsWith(QByteArrayLiteral("CONNECT target.example:22 HTTP/1.1\r\n")));
    QVERIFY(request.contains(QByteArrayLiteral("Host: target.example:22\r\n")));
    peer->write(QByteArrayLiteral("HTTP/1.1 200 Connection Established\r\n\r\n"));
    QVERIFY(peer->waitForBytesWritten(5000));
    peer->disconnectFromHost();
    QVERIFY(helper.waitForFinished(5000));
    QCOMPARE(helper.exitCode(), 0);
    peer->deleteLater();
}

void TabModelTest::sshProxySocksHandshake()
{
    QTcpServer proxy;
    QVERIFY(proxy.listen(QHostAddress::LocalHost, 0));
    QProcess helper;
    helper.setProcessChannelMode(QProcess::MergedChannels);
    helper.start(QCoreApplication::applicationFilePath(), {QStringLiteral("--kwing-internal-ssh-proxy"),
        QStringLiteral("--type"), QStringLiteral("socks5"), QStringLiteral("--proxy-host"), QStringLiteral("127.0.0.1"),
        QStringLiteral("--proxy-port"), QString::number(proxy.serverPort()), QStringLiteral("--target-host"),
        QStringLiteral("db.example"), QStringLiteral("--target-port"), QStringLiteral("2222")});
    QVERIFY(helper.waitForStarted(5000));
    QTRY_VERIFY_WITH_TIMEOUT(proxy.hasPendingConnections(), 5000);
    auto *peer = proxy.nextPendingConnection();
    QVERIFY(peer);
    QTRY_VERIFY_WITH_TIMEOUT(peer->bytesAvailable() >= 3 || peer->waitForReadyRead(100), 5000);
    QCOMPARE(peer->read(3), QByteArray::fromHex("050100"));
    peer->write(QByteArray::fromHex("0500"));
    QVERIFY(peer->waitForBytesWritten(5000));
    QTRY_VERIFY_WITH_TIMEOUT(peer->bytesAvailable() >= 17 || peer->waitForReadyRead(100), 5000);
    QCOMPARE(peer->read(17), QByteArray::fromHex("050100030a64622e6578616d706c6508ae"));
    peer->write(QByteArray::fromHex("050000017f0000010000"));
    QVERIFY(peer->waitForBytesWritten(5000));
    peer->disconnectFromHost();
    QVERIFY(helper.waitForFinished(5000));
    QCOMPARE(helper.exitCode(), 0);
    peer->deleteLater();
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

    // Live broadcast can span real SSH terminals only after reviewing each
    // resolved endpoint and acknowledging that kwiNG cannot see the remote
    // foreground process. This fixture's host key is pinned in its own config.
    {
        TerminalSettings settings;
        TerminalPresets presets{&settings};
        TabModel model{&settings, &presets};
        QVERIFY(model.connectSshWithReconnect(alias));
        QPointer<TerminalSession> firstRemote{model.currentSession()};
        QVERIFY(model.connectSshWithReconnect(alias));
        QPointer<TerminalSession> source{model.currentSession()};
        QTRY_VERIFY_WITH_TIMEOUT(firstRemote && source && firstRemote->hasSshInfo() && source->hasSshInfo()
            && std::ranges::all_of(model.inputRecipients(), [](const QVariant &recipient) {
                return recipient.toMap().value(QStringLiteral("broadcastEligible")).toBool();
            }), 15000);

        const auto recipients = model.inputRecipients();
        QCOMPARE(recipients.size(), 2);
        for (const auto &recipient : recipients) {
            const auto row = recipient.toMap();
            QVERIFY(row.value(QStringLiteral("remote")).toBool());
            QVERIFY(row.value(QStringLiteral("oneShotEligible")).toBool());
            QVERIFY(row.value(QStringLiteral("broadcastEligible")).toBool());
            QVERIFY(!row.value(QStringLiteral("eligible")).toBool()); // This field remains specific to local-shell one-shot eligibility.
            QVERIFY(row.value(QStringLiteral("broadcastContext")).toString().contains(QStringLiteral("@127.0.0.1:%1").arg(sshPort)));
            QVERIFY(row.value(QStringLiteral("broadcastContext")).toString().contains(QStringLiteral("SSH alias: %1").arg(alias)));
        }
        const auto rejectedPaste = model.pasteToPanes(recipients, QStringLiteral("KWI_REMOTE_ONE_SHOT_MUST_NOT_SEND"));
        QVERIFY(!rejectedPaste.value(QStringLiteral("error")).toString().isEmpty());
        const auto rejectedSubmit = model.submitToPanes(recipients, QStringLiteral("printf 'KWI_REMOTE_SUBMIT_MUST_NOT_RUN\\n'"));
        QVERIFY(!rejectedSubmit.value(QStringLiteral("error")).toString().isEmpty());
        QVERIFY(!firstRemote->historyText().contains(QStringLiteral("KWI_REMOTE_SUBMIT_MUST_NOT_RUN")));
        const auto remoteSubmit = model.submitToPanes(recipients, QStringLiteral("printf 'KWI_REMOTE_GROUP_SUBMIT_OK\\n'"), true);
        QVERIFY2(remoteSubmit.value(QStringLiteral("error")).toString().isEmpty(),
            qPrintable(remoteSubmit.value(QStringLiteral("error")).toString()));
        QCOMPARE(remoteSubmit.value(QStringLiteral("accepted")).toInt(), 2);
        QTRY_VERIFY_WITH_TIMEOUT(firstRemote->historyText().contains(QStringLiteral("KWI_REMOTE_GROUP_SUBMIT_OK"))
            && source->historyText().contains(QStringLiteral("KWI_REMOTE_GROUP_SUBMIT_OK")), 10000);
        const auto remotePasteRecipients = model.inputRecipients();
        const auto remotePaste = model.pasteToPanes(remotePasteRecipients, QStringLiteral("KWI_REMOTE_PASTE_BUFFER"), true);
        QVERIFY2(remotePaste.value(QStringLiteral("error")).toString().isEmpty(),
            qPrintable(remotePaste.value(QStringLiteral("error")).toString()));
        QCOMPARE(remotePaste.value(QStringLiteral("accepted")).toInt(), 2);
        QVERIFY(firstRemote->send(QByteArray(1, '\x15')));
        QVERIFY(source->send(QByteArray(1, '\x15')));

        const auto broadcastRecipients = model.inputRecipients();
        QVERIFY(!model.startInputBroadcast(broadcastRecipients));
        QVERIFY(model.inputBroadcastStatus().contains(QStringLiteral("Confirm")));
        QVERIFY(!model.inputBroadcastActive());
        QVERIFY(source->sendInteractiveInput(QByteArrayLiteral("printf 'KWI_REMOTE_NO_ACK_SOURCE_ONLY\\n'\r"), true));
        QTRY_VERIFY_WITH_TIMEOUT(source->historyText().contains(QStringLiteral("KWI_REMOTE_NO_ACK_SOURCE_ONLY")), 10000);
        QVERIFY(!firstRemote->historyText().contains(QStringLiteral("KWI_REMOTE_NO_ACK_SOURCE_ONLY")));
        const auto reviewedAgain = model.inputRecipients();
        QVERIFY(std::ranges::all_of(reviewedAgain, [](const QVariant &recipient) {
            return recipient.toMap().value(QStringLiteral("broadcastEligible")).toBool();
        }));
        QVERIFY(model.startInputBroadcast(reviewedAgain, true));

        const QByteArray command = QByteArrayLiteral("printf 'KWI_REMOTE_LIVE_BROADCAST_OK\\n'\r");
        QVERIFY(source->sendInteractiveInput(command, true));
        QTRY_VERIFY_WITH_TIMEOUT(firstRemote && source
            && firstRemote->historyText().contains(QStringLiteral("KWI_REMOTE_LIVE_BROADCAST_OK"))
            && source->historyText().contains(QStringLiteral("KWI_REMOTE_LIVE_BROADCAST_OK")), 10000);

        model.stopInputBroadcast();
        firstRemote->setReadOnly(true);
        QVERIFY(!model.startInputBroadcast(model.inputRecipients(), true));
        firstRemote->setReadOnly(false);
        QVERIFY(firstRemote->send(QByteArray("exit\n")));
        QVERIFY(source->send(QByteArray("exit\n")));
        QTRY_VERIFY_WITH_TIMEOUT(firstRemote->state() == Session::State::Exited && source->state() == Session::State::Exited, 10000);
    }

    {
        TerminalSettings settings;
        TerminalPresets presets{&settings};
        TabModel model{&settings, &presets};
        QVERIFY(model.connectSshWithReconnect(alias));
        QPointer<TerminalSession> shell{model.currentSession()};
        QTRY_VERIFY_WITH_TIMEOUT(shell && shell->state() == Session::State::Running, 5000);
        QVERIFY(shell->addConfiguredRegexOutputRule(QStringLiteral("Report remote directory"),
            QStringLiteral(R"(KWI_REMOTE_DIR:([^'\r\n]+))"), true, QStringLiteral("report-directory"),
            QStringLiteral("{1}"), {}, false));
        QVERIFY(shell->addConfiguredEventOutputRule(QStringLiteral("Observe remote directory"),
            QStringLiteral("directory-changed"), {}, false, QStringLiteral("set-variable"),
            QStringLiteral("{0}"), QStringLiteral("test.remote.directory"), false));
        QVERIFY(shell->send(QByteArray("printf 'KWI_REMOTE_DIR:/tmp/kwiNG remote dir\\n'\n")));
        QTRY_VERIFY_WITH_TIMEOUT(shell && QUrl(shell->remoteWorkingDirectoryUrl()).path() == QStringLiteral("/tmp/kwiNG remote dir"), 5000);
        QVERIFY(shell->commandHistoryDirectory().isEmpty());
        QCOMPARE(shell->outputWatchUserVariables().value(QStringLiteral("test.remote.directory")).toString(),
            QStringLiteral("/tmp/kwiNG remote dir"));
        QVERIFY(shell->send(QByteArray("printf 'BEFORE_%s\\n' RETRY; sleep 11; exit 255\n")));
        QTRY_VERIFY_WITH_TIMEOUT(shell && shell->reconnectPending(), 20000);
        QVERIFY(shell->canRetryReconnect());
        QTRY_VERIFY_WITH_TIMEOUT(shell && shell->state() == Session::State::Running, 6000);
        QVERIFY(!shell->reconnectPending());
        QVERIFY(!shell->canRetryReconnect());
        QVERIFY(shell->send(QByteArray("printf 'AFTER_%s\\n' RETRY; exit 0\n")));
        QTRY_VERIFY_WITH_TIMEOUT(shell && shell->state() == Session::State::Exited, 10000);
        QCOMPARE(shell->exitCode(), 0);
        QVERIFY(shell->reconnectStatus().isEmpty());
        QCOMPARE(shell->historyText().count(QStringLiteral("AFTER_RETRY")), 1);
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
    QVERIFY(files.openFolder(QStringLiteral("large-listing")));
    QTRY_VERIFY_WITH_TIMEOUT(!files.listing(), 15000);
    QCOMPARE(files.entries().size(), 250);
    QCOMPARE(files.page().value(QStringLiteral("total")).toInt(), 5001);
    QVERIFY(files.listPage({}, false, files.page().value(QStringLiteral("last")).toString(), false));
    QTRY_VERIFY_WITH_TIMEOUT(!files.listing(), 15000);
    QVERIFY(has(QStringLiteral("item-0250")));
    QVERIFY(files.listPage({}, false, files.page().value(QStringLiteral("first")).toString(), true));
    QTRY_VERIFY_WITH_TIMEOUT(!files.listing(), 15000);
    QVERIFY(has(QStringLiteral("item-0000")));
    QVERIFY(files.listPage(QStringLiteral("ITEM-5000"), false, {}, false));
    QTRY_VERIFY_WITH_TIMEOUT(!files.listing(), 15000);
    QCOMPARE(files.entries().size(), 1);
    QVERIFY(has(QStringLiteral("item-5000")));
    QVERIFY(files.goParent());
    QTRY_VERIFY_WITH_TIMEOUT(!files.listing(), 15000);
    QVERIFY(has(QStringLiteral("sample.txt")));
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
    QCOMPARE(upload.write("reviewed upload\r\n"), 17);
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
    QSignalSpy comparisons(&stale, &RemoteFiles::comparisonFinished);
    QSignalSpy saves(&stale, &RemoteFiles::editFinished);
    QVERIFY(stale.compareText());
    QVERIFY(stale.editing());
    QVERIFY(!stale.loadComparison());
    stale.cancelComparison();
    QVERIFY(!stale.editing());
    QCOMPARE(stale.previewText(), QStringLiteral("changed\n"));
    QVERIFY(stale.compareText());
    QTRY_COMPARE_WITH_TIMEOUT(comparisons.size(), 1, 15000);
    QVERIFY2(comparisons.first().at(0).toBool(), qPrintable(stale.message()));
    QCOMPARE(comparisons.first().at(1).toString(), QStringLiteral("replacement\n"));
    QVERIFY(comparisons.first().at(2).toBool());
    QCOMPARE(stale.previewText(), QStringLiteral("changed\n"));
    QVERIFY(saves.isEmpty());
    // Reading another client's edit must not authorize overwriting it.
    QVERIFY(stale.saveText(QStringLiteral("edited.txt"),QStringLiteral("stale edit\n"),true,true));
    QTRY_VERIFY_WITH_TIMEOUT(!stale.editing(),15000);
    QCOMPARE(saves.size(), 1);
    QVERIFY(!saves.first().at(0).toBool());
    QVERIFY(!stale.loadComparison());
    QVERIFY(stale.compareText());
    QTRY_COMPARE_WITH_TIMEOUT(comparisons.size(), 2, 15000);
    QVERIFY(stale.loadComparison());
    QCOMPARE(stale.previewText(), QStringLiteral("replacement\n"));
    QVERIFY(!stale.loadComparison());
    QVERIFY(stale.compareText());
    QTRY_COMPARE_WITH_TIMEOUT(comparisons.size(), 3, 15000);
    QVERIFY(comparisons.last().at(0).toBool());
    QVERIFY(!comparisons.last().at(2).toBool());
    QCOMPARE(saves.size(), 1);
    stale.cancelPreview();
    QVERIFY(!stale.loadComparison());
    QVERIFY(files.preview(QStringLiteral("edited.txt")));
    QTRY_VERIFY_WITH_TIMEOUT(!files.previewing(),15000);
    QCOMPARE(files.previewText(),QStringLiteral("replacement\n"));
    stale.disconnectRemote();
    // The editor sees LF, while both Save a Copy and Replace preserve CRLF.
    QVERIFY(files.queueDownload(QStringLiteral("edited.txt"), folder));
    QVERIFY(files.startQueue());
    QTRY_VERIFY_WITH_TIMEOUT(!files.transferring(), 15000);
    QFile roundTrip(download.filePath(QStringLiteral("edited.txt")));
    QVERIFY(roundTrip.open(QIODevice::ReadOnly));
    QCOMPARE(roundTrip.readAll(), QByteArray("replacement\r\n"));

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
        {QStringLiteral("elvish"), QStringLiteral("elvish.elv")}, {QStringLiteral("tcsh"), QStringLiteral("tcsh.tcsh")},
        {QStringLiteral("xonsh"), QStringLiteral("xonsh.xsh")}};
    for (const auto &[shell, filename] : hooks) {
        const auto root=QFINDTESTDATA("../integrations/shell/bash.sh");
        QVERIFY(!root.isEmpty());QFile source(QFileInfo(root).dir().filePath(filename));
        QVERIFY2(source.open(QIODevice::ReadOnly),qPrintable(source.fileName()));
        const QString script=QString::fromUtf8(source.readAll());
        QCOMPARE(CommandTimeline::setupHook(shell),script);
        QVERIFY(WorkflowStore::validText(script));
    }
    CommandTimeline semantic;
    semantic.start(true, false);
    bool semanticFailure = false;
    bool promptDetected = false;
    QVERIFY(!semantic.feed(QByteArray("\x1b]133;P;k=s;aid=outer\a"), QSize(80, 24), semanticFailure, &promptDetected));
    QVERIFY(!promptDetected);
    QVERIFY(!semantic.feed(QByteArray("\x1b]133;C;aid=outer\a"), QSize(80, 24), semanticFailure));
    QVERIFY(semantic.entries().isEmpty()); // Secondary prompts never open a command result.
    QVERIFY(!semantic.feed(QByteArray("\x1b]133;P;k=r;aid=outer\a"), QSize(80, 24), semanticFailure));
    QVERIFY(!semantic.feed(QByteArray("\x1b]133;P;k=c;aid=outer\a"), QSize(80, 24), semanticFailure));
    QVERIFY(!semantic.feed(QByteArray("\x1b]133;P;k=i;aid=outer\a"), QSize(80, 24), semanticFailure, &promptDetected));
    QVERIFY(promptDetected);
    QVERIFY(!semantic.feed(QByteArray("\x1b]133;C;aid=inner\a"), QSize(80, 24), semanticFailure));
    QVERIFY(semantic.entries().isEmpty()); // A different nested shell cannot consume this prompt.
    QVERIFY(semantic.feed(QByteArray("\x1b]133;C;aid=outer\aouter output\x1b]133;P;k=s;aid=outer\a"
        "\x1b]133;P;k=c;aid=outer\a\x1b]133;P;k=r;aid=outer\a\x1b]133;P;k=i;aid=inner\a"),
        QSize(80, 24), semanticFailure, &promptDetected));
    QVERIFY(!promptDetected); // A nested initial prompt cannot close the outer command.
    QCOMPARE(semantic.entries().size(), 1);
    QVERIFY(semantic.entries().first().toMap().value(QStringLiteral("running")).toBool());
    QVERIFY(!semantic.feed(QByteArray("\x1b]133;D;3;aid=inner\a"), QSize(80, 24), semanticFailure));
    QVERIFY(semantic.entries().first().toMap().value(QStringLiteral("running")).toBool());
    QVERIFY(semantic.feed(QByteArray("\x1b]133;D;3;aid=outer\a"), QSize(80, 24), semanticFailure));
    auto semanticResult = semantic.entries().first().toMap();
    QCOMPARE(semanticResult.value(QStringLiteral("status")).toInt(), 3);
    QCOMPARE(semanticResult.value(QStringLiteral("promptKind")).toString(), QStringLiteral("i"));
    QCOMPARE(semanticResult.value(QStringLiteral("promptKinds")).toStringList(),
        QStringList({QStringLiteral("i"), QStringLiteral("s"), QStringLiteral("c"), QStringLiteral("r")}));
    QCOMPARE(semanticResult.value(QStringLiteral("shellId")).toString(), QStringLiteral("outer"));
    const auto semanticPreview = semantic.preview(semanticResult.value(QStringLiteral("id")).toString());
    QVERIFY(semanticPreview.value(QStringLiteral("text")).toString().contains(QStringLiteral("outer output")));
    QVERIFY(!semanticPreview.value(QStringLiteral("text")).toString().contains(QStringLiteral("133;P")));
    semantic.stop();

    semanticFailure = false;
    CommandTimeline reportedPrompt;
    reportedPrompt.start(false, false);
    QVERIFY(reportedPrompt.reportPromptBoundary());
    QVERIFY(!reportedPrompt.hasNativePromptMarkers());
    QVERIFY(reportedPrompt.feed(QByteArray("\x1b]133;B\a\x1b]133;C\areported command\x1b]133;D;0\a"),
        QSize(80, 24), semanticFailure));
    QCOMPARE(reportedPrompt.entries().size(), 1);
    QCOMPARE(reportedPrompt.entries().first().toMap().value(QStringLiteral("command")).toString(), QStringLiteral(""));
    reportedPrompt.stop();

    CommandTimeline nativePrompt;
    nativePrompt.start(false, false);
    QVERIFY(!nativePrompt.feed(QByteArray("\x1b]133;A\a"), QSize(80, 24), semanticFailure));
    QVERIFY(nativePrompt.hasNativePromptMarkers());
    QVERIFY(!nativePrompt.reportPromptBoundary());
    nativePrompt.stop();
    nativePrompt.start(false, false);
    QVERIFY(nativePrompt.hasNativePromptMarkers());
    QVERIFY(!nativePrompt.reportPromptBoundary());
    nativePrompt.stop();

    CommandTimeline stoppedTimeline;
    stoppedTimeline.start(false, false);
    stoppedTimeline.stop();
    QVERIFY(!stoppedTimeline.feed(QByteArray("\x1b]133;A\a"), QSize(80, 24), semanticFailure));
    QVERIFY(stoppedTimeline.hasNativePromptMarkers());

    CommandTimeline stoppedTimelineWithProperties;
    stoppedTimelineWithProperties.start(false, false);
    stoppedTimelineWithProperties.stop();
    QVERIFY(!stoppedTimelineWithProperties.feed(QByteArray("\x1b]133;A;aid=runner\a"), QSize(80, 24), semanticFailure));
    QVERIFY(stoppedTimelineWithProperties.hasNativePromptMarkers());

    semantic.start(false, false);
    QVERIFY(!semantic.feed(QByteArray("\x1b]133;N;aid=outer\a"), QSize(80, 24), semanticFailure, &promptDetected));
    QVERIFY(promptDetected); // N is the alternate initial-prompt marker.
    QVERIFY(semantic.feed(QByteArray("\x1b]133;C;aid=outer\a\x1b]133;D;0;aid=outer\a"), QSize(80, 24), semanticFailure));
    QCOMPARE(semantic.entries().first().toMap().value(QStringLiteral("promptKind")).toString(), QStringLiteral("i"));
    QVERIFY(!semantic.feed(QByteArray("\x1b]133;P;k=x;aid=outer\a"), QSize(80, 24), semanticFailure, &promptDetected));
    QVERIFY(!promptDetected);
    semantic.stop();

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

    timeline.stop();
    timeline.start(false, false);
    timeline.reportRemoteDirectoryUrl(QStringLiteral("https://example.test/not-a-file-url"));
    timeline.reportRemoteDirectoryUrl(QStringLiteral("file://kwi-live-fixture/srv/kwiNG%20remote%20dir"));
    QVERIFY(timeline.feed(QByteArray("\x1b]133;A\a\x1b]133;C\a"), QSize(80, 24), failed,
        nullptr, nullptr, false, false, QString{}, QStringLiteral("fixture-user"), QStringLiteral("fixture-host"), QString{}, true));
    result = timeline.entries().first().toMap();
    QCOMPARE(result.value(QStringLiteral("remoteDirectory")).toString(),
        QStringLiteral("file://kwi-live-fixture/srv/kwiNG%20remote%20dir"));
    timeline.clearRemoteDirectoryUrl();
    QVERIFY(timeline.feed(QByteArray("\x1b]133;A\a\x1b]133;C\a"), QSize(80, 24), failed,
        nullptr, nullptr, false, false, QString{}, QStringLiteral("fixture-user"), QStringLiteral("fixture-host"), QString{}, true));
    QVERIFY(timeline.entries().first().toMap().value(QStringLiteral("remoteDirectory")).toString().isEmpty());
    timeline.stop();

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
    session->stopCommandTracking();
    settings.setPersistCommandHistory(true);
    QVERIFY(settings.saveChanges());
    QVERIFY(session->startCommandTracking(false, true));
    session->feed(QByteArray("\x1b]133;A\a\x1b]633;E;echo\\x20hello\a\x1b]133;C\a\x1b]133;D;0\a"));
    QCOMPARE(settings.commandHistory(), QStringList{QStringLiteral("echo hello")});
    const auto savedContext = settings.commandHistoryEntries().first().toMap();
    QCOMPARE(savedContext.value(QStringLiteral("directory")).toString(), session->workingDirectory());
    QVERIFY(savedContext.value(QStringLiteral("sshUser")).toString().isEmpty());
    QVERIFY(savedContext.value(QStringLiteral("sshHost")).toString().isEmpty());
    session->feed(QByteArray("\x1b]3008;start=priv;type=elevate\a\x1b]133;A\a\x1b]633;E;sudo\\x20id\a\x1b]133;C\a\x1b]133;D;0\a"));
    QCOMPARE(settings.commandHistory(), QStringList{QStringLiteral("echo hello")});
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
    QVERIFY(!files.compareText());
    QVERIFY(!files.loadComparison());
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
if [ -n "$KWI_TUNNEL_ARGS_LOG" ]; then
    case "$*" in *"-O forward"*) ;; *) printf '%s\n' "$@" > "$KWI_TUNNEL_ARGS_LOG";; esac
fi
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
    const auto argsLog = fixture.filePath(QStringLiteral("ssh-args.txt"));
    const auto oldArgsLog = qgetenv("KWI_TUNNEL_ARGS_LOG");
    const auto restoreArgsLog = qScopeGuard([oldArgsLog] {
        if (oldArgsLog.isEmpty()) qunsetenv("KWI_TUNNEL_ARGS_LOG");
        else qputenv("KWI_TUNNEL_ARGS_LOG", oldArgsLog);
    });
    QFile managedIdentity(fixture.filePath(QStringLiteral("managed identity")));
    QVERIFY(managedIdentity.open(QIODevice::WriteOnly));
    QVERIFY(managedIdentity.write("fixture key") > 0);
    managedIdentity.close();
    const auto managedIdentityPath = QFileInfo(managedIdentity.fileName()).canonicalFilePath();
    qputenv("KWI_TUNNEL_ARGS_LOG", argsLog.toUtf8());
    QVERIFY(manager.startWithReconnect(QStringLiteral("local"), QStringLiteral("fixture"), 2222,
        QStringLiteral("localhost"), 80, false, false, QStringLiteral("routeuser"), 2202,
        QStringLiteral("edge.example,core.example"), managedIdentityPath));
    QTRY_VERIFY_WITH_TIMEOUT(manager.entries().first().toMap().value(QStringLiteral("established")).toBool(), 5000);
    QFile loggedArgs(argsLog);
    QVERIFY(loggedArgs.open(QIODevice::ReadOnly));
    const auto argsText = QString::fromUtf8(loggedArgs.readAll());
    QVERIFY(argsText.contains(QStringLiteral("-l\nrouteuser\n")));
    QVERIFY(argsText.contains(QStringLiteral("-p\n2202\n")));
    QVERIFY(argsText.contains(QStringLiteral("-J\nedge.example,core.example\n")));
    QVERIFY(argsText.contains(QStringLiteral("-i\n%1\n-o\nIdentitiesOnly=yes\n").arg(managedIdentityPath)));
    QVERIFY(manager.stop(manager.entries().first().toMap().value(QStringLiteral("id")).toString()));
    QTRY_COMPARE_WITH_TIMEOUT(manager.activeCount(), 0, 5000);
    QVERIFY(manager.forget(manager.entries().first().toMap().value(QStringLiteral("id")).toString()));
    QVERIFY(manager.start(QStringLiteral("local"), QStringLiteral("fixture"), 9999, QStringLiteral("localhost"), 80, false));
    QTRY_COMPARE_WITH_TIMEOUT(manager.activeCount(), 0, 5000);
    const auto failed = manager.entries().first().toMap();
    QVERIFY(!failed.value(QStringLiteral("established")).toBool());
    QVERIFY(!failed.value(QStringLiteral("reason")).toString().isEmpty());
    QVERIFY(manager.forget(failed.value(QStringLiteral("id")).toString()));
    QVERIFY(manager.entries().isEmpty());
}

void TabModelTest::tabContextActions()
{
    TerminalSettings settings;
    settings.setConfirmCloseRunning(false);
    settings.setDefaultPreset(m_shellPreset);
    TerminalPresets presets{&settings};
    TabModel model{&settings, &presets};
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY(model.launchTab({.directory = directory.path()}));
    auto *source = model.currentTab();
    auto *pane = source->currentSession();
    QTRY_COMPARE(pane->state(), Session::State::Running);
    source->setLaunchTitle(QStringLiteral("Launch"));
    source->setCustomTitle(QStringLiteral(" R&D   servers "));
    QCOMPARE(source->title(), QStringLiteral("R&D servers"));
    source->setCustomTitle({});
    QCOMPARE(source->title(), pane->title());
    QCOMPARE(source->launchTitle(), QStringLiteral("Launch"));
    source->setCustomTitle(source->launchTitle());
    source->setCustomIcon(QStringLiteral("folder"));
    source->setCustomIcon(QStringLiteral("/tmp/untrusted.svg"));
    source->setTabColor(QStringLiteral("#2468ac"));
    source->setTabColor(QStringLiteral("bogus"));
    QCOMPARE(source->customIcon(), QStringLiteral("folder"));
    QCOMPARE(source->tabColor(), QStringLiteral("#2468ac"));
    QVERIFY(model.setTabGroup(source, QStringLiteral("Development")));
    QVERIFY(model.launchTab({.directory = QDir::homePath()}));
    auto *other = model.currentTab();
    QVERIFY(model.setTabPinned(other, true));
    QCOMPARE(model.pinnedCount(), 1);
    pane->setPrivatePane(true);
    QVERIFY(model.localTabDirectory(pane).isEmpty());
    QVERIFY(!model.newTabHere(pane));
    QVERIFY(!model.canDuplicateTab(source));
    QVERIFY(!model.duplicateTab(source));
    pane->setPrivatePane(false);
    QVERIFY(model.newTabHere(pane));
    QCOMPARE(model.currentIndex(), model.indexOfTab(source) + 1);
    QTRY_COMPARE(model.currentSession()->initialDirectory(), directory.path());
    QVERIFY(model.splitTabPane(pane, Qt::RightEdge));
    QCOMPARE(source->paneCount(), 2);
    QTRY_VERIFY(model.canDuplicateTab(source));
    QVERIFY(model.duplicateTab(source));
    auto *copy = model.currentTab();
    QVERIFY(copy != source);
    QCOMPARE(copy->paneCount(), 2);
    QCOMPARE(copy->title(), source->title());
    QCOMPARE(copy->launchTitle(), source->launchTitle());
    QCOMPARE(copy->customIcon(), source->customIcon());
    QCOMPARE(copy->tabColor(), source->tabColor());
    QCOMPARE(copy->group(), source->group());
    QCOMPARE(model.tabGroups(), QStringList{QStringLiteral("Development")});
    QCOMPARE(model.closeCandidateCount(source, false), 2);
    QCOMPARE(model.closeCandidateCount(copy, true), 1);
    QSignalSpy review(&model, &TabModel::closeConfirmationRequested);
    model.requestCloseTabs(source, false);
    QTRY_COMPARE(review.size(), 1);
    const auto stale = review.takeFirst();
    QCOMPARE(stale.at(1).value<TabModel::CloseScope>(), TabModel::CloseScope::Tabs);
    QVERIFY(model.setTabPinned(copy, true));
    model.confirmClose(stale.first().toULongLong(), false);
    QCOMPARE(model.count(), 4);
    QVERIFY(model.setTabPinned(copy, false));
    model.requestCloseTabs(source, false);
    QTRY_COMPARE(review.size(), 1);
    model.cancelClose(review.takeFirst().first().toULongLong());
    QCOMPARE(model.count(), 4);
    model.requestCloseTabs(source, false);
    QTRY_COMPARE(review.size(), 1);
    model.confirmClose(review.takeFirst().first().toULongLong(), false);
    QCOMPARE(model.count(), 2);
    QCOMPARE(model.tabAt(0), other);
    QCOMPARE(model.tabAt(1), source);
    QVERIFY(model.localTabDirectory(nullptr).isEmpty());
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
    const QVariantList both{QVariant::fromValue(second), QVariant::fromValue(first)};
    QVERIFY(model.updateTabs(both, QStringLiteral("group"), QStringLiteral("Build")));
    QVERIFY(model.toggleTabGroup(QStringLiteral("Build")));
    QVERIFY(model.collapsedGroups().contains(QStringLiteral("Build")));
    {
        TabModel restored{&settings, &presets};
        QTRY_COMPARE(second->currentSession()->state(), Session::State::Running);
        QTRY_COMPARE(first->currentSession()->state(), Session::State::Running);
        const auto checkpoint = model.refreshRecoverySnapshot();
        QVERIFY(!checkpoint.isEmpty());
        const auto name = QStringLiteral("recovery:") + checkpoint;
        const auto bytes = model.workspaceDocument();
        const auto review = restored.reviewWorkspaceDocument(bytes);
        QVERIFY(review.value(QStringLiteral("valid")).toBool());
        QVERIFY(restored.restoreWorkspaceDocument(bytes, review.value(QStringLiteral("revision")).toString(), false));
        QCOMPARE(restored.count(), 2);
        QCOMPARE(restored.collapsedGroups(), QStringList{QStringLiteral("Build")});
        QVERIFY(!restored.reviewWorkspace(name).value(QStringLiteral("valid")).toBool());
        restored.closeAll(true);
    }
    QVERIFY(!model.updateTabs({both.first(), both.first()}, QStringLiteral("close"), {}));
    QVERIFY(model.updateTabs(both, QStringLiteral("pin"), {}));
    QCOMPARE(model.pinnedCount(), 2);
    QCOMPARE(model.tabAt(0), first);
    QVERIFY(!model.updateTabs(both, QStringLiteral("close"), {}));
    QVERIFY(model.updateTabs(both, QStringLiteral("unpin"), {}));
    QVERIFY(model.updateTabs({both.first()}, QStringLiteral("first"), {}));
    QCOMPARE(model.tabAt(0), second);
    QCOMPARE(model.currentTab(), second);
    QVERIFY(model.updateTabs({both.first()}, QStringLiteral("last"), {}));
    QCOMPARE(model.tabAt(0), first);
    QVERIFY(model.updateTabs(both, QStringLiteral("group"), {}));
    QVERIFY(model.collapsedGroups().isEmpty());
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

    auto *tab = model.currentTab();
    auto *left = model.currentSession();
    QVERIFY(model.splitPane(Qt::RightEdge));
    auto *right = model.currentSession();
    QVERIFY(model.splitPane(Qt::BottomEdge));
    auto *bottom = model.currentSession();
    tab->root()->setRatio(0.35);
    QTRY_COMPARE(left->state(), Session::State::Running);
    QTRY_COMPARE(right->state(), Session::State::Running);
    QTRY_COMPARE(bottom->state(), Session::State::Running);
    model.closePane(left);
    QCOMPARE(tab->paneCount(), 2);
    QCOMPARE(model.closedTabs().size(), 1);
    const auto pane = model.closedTabs().first().toMap();
    QVERIFY(pane.value(QStringLiteral("pane")).toBool());
    QVERIFY(model.reopenClosedTab(pane.value(QStringLiteral("id")).toString()));
    QCOMPARE(model.currentTab(), tab);
    QCOMPARE(tab->paneCount(), 3);
    QCOMPARE(tab->root()->ratio(), 0.35);
    QCOMPARE(tab->root()->second()->first()->session(), right);
    QCOMPARE(tab->root()->second()->second()->session(), bottom);
    QCOMPARE(tab->root()->first()->session(), model.currentSession());
    QCOMPARE(model.currentSession()->currentPresetName(), TerminalPresets::builtinPresetName());
    model.currentSession()->setPrivatePane(true);
    model.closePane(model.currentSession());
    QVERIFY(model.closedTabs().isEmpty());
    model.closePane(bottom);
    QCOMPARE(model.closedTabs().size(), 1);
    const auto fallback = model.closedTabs().first().toMap().value(QStringLiteral("id")).toString();
    model.closeTab(model.currentIndex());
    const int countBefore = model.count();
    QVERIFY(model.reopenClosedTab(fallback));
    QCOMPARE(model.count(), countBefore + 1);
    QCOMPARE(model.currentTab()->paneCount(), 1);
    QVERIFY(!model.reopenClosedTab(fallback));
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
    if (argc > 1 && std::strcmp(argv[1], "--kwing-internal-ssh-proxy") == 0) {
        QCoreApplication application{argc, argv};
        return SshProxyHelper::run(application.arguments());
    }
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
