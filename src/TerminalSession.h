// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#pragma once

#include "RecordingStore.h"
#include "CommandTimeline.h"
#include "settings/LaunchSettings.h"
#include "settings/TerminalPresets.h"

#include <QElapsedTimer>
#include <QHash>
#include <QRegularExpression>
#include <QString>
#include <QTimer>
#include <QVariantMap>
#include <QVector>
#include <ProcessLaunch.h>
#include <QUuid>
#include <QtQmlIntegration/qqmlintegration.h>
#include <Session.h>
#include <SessionTitleFormatter.h>
#include <optional>

Q_MOC_INCLUDE("settings/TerminalSettings.h")

class QDBusPendingCallWatcher;
class QProcess;

namespace Kwi
{
class TerminalSettings;

class TerminalSession final : public Session
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Sessions are owned by their session model.")
    Q_PROPERTY(QString title READ title NOTIFY titleChanged)
    Q_PROPERTY(QString iconName READ iconName NOTIFY iconNameChanged)
    Q_PROPERTY(Kwi::TerminalSettings *settings READ settings CONSTANT)
    Q_PROPERTY(QString currentPresetName READ currentPresetName WRITE setCurrentPreset NOTIFY currentPresetChanged)
    Q_PROPERTY(QString remoteWorkingDirectoryUrl READ remoteWorkingDirectoryUrl NOTIFY remoteWorkingDirectoryChanged)
    Q_PROPERTY(QString commandHistoryDirectory READ commandHistoryDirectory NOTIFY commandTimelineChanged)
    Q_PROPERTY(QString presetColorScheme READ presetColorScheme NOTIFY currentPresetChanged)
    Q_PROPERTY(QString presetLightColorScheme READ presetLightColorScheme NOTIFY currentPresetChanged)
    Q_PROPERTY(QString presetDarkColorScheme READ presetDarkColorScheme NOTIFY currentPresetChanged)
    Q_PROPERTY(QString presetFontFamily READ presetFontFamily NOTIFY currentPresetChanged)
    Q_PROPERTY(qreal presetFontPointSize READ presetFontPointSize NOTIFY currentPresetChanged)
    Q_PROPERTY(qreal presetBackgroundOpacity READ presetBackgroundOpacity NOTIFY currentPresetChanged)
    Q_PROPERTY(QString presetCursorStyle READ presetCursorStyle NOTIFY currentPresetChanged)
    Q_PROPERTY(int presetCursorBlinking READ presetCursorBlinking NOTIFY currentPresetChanged)
    Q_PROPERTY(int presetScrollbackLines READ presetScrollbackLines NOTIFY currentPresetChanged)
    Q_PROPERTY(QVariantMap presetProfileSettings READ presetProfileSettings NOTIFY currentPresetChanged)
    Q_PROPERTY(bool backgroundTransparencySuppressed READ backgroundTransparencySuppressed NOTIFY backgroundTransparencySuppressedChanged)
    Q_PROPERTY(QString customTitle READ customTitle WRITE setCustomTitle NOTIFY titleChanged)
    Q_PROPERTY(QString outputWatchTitle READ outputWatchTitle NOTIFY titleChanged)
    Q_PROPERTY(QString outputWatchStatus READ outputWatchStatus NOTIFY outputWatchStatusChanged)
    Q_PROPERTY(QString outputWatchTabColor READ outputWatchTabColor NOTIFY outputWatchTabColorChanged)
    Q_PROPERTY(QVariantMap outputWatchUserVariables READ outputWatchUserVariables NOTIFY outputWatchUserVariablesChanged)
    Q_PROPERTY(QVariantList outputWatchCaptures READ outputWatchCaptures NOTIFY outputWatchCapturesChanged)
    Q_PROPERTY(QVariantList outputWatchDrafts READ outputWatchDrafts NOTIFY outputWatchDraftsChanged)
    Q_PROPERTY(bool attention READ attention WRITE setAttention NOTIFY attentionChanged)
    Q_PROPERTY(bool bellPending READ bellPending NOTIFY attentionChanged)
    Q_PROPERTY(bool hasUnreadOutput READ hasUnreadOutput NOTIFY unreadOutputChanged)
    Q_PROPERTY(bool privilegeBoundary READ privilegeBoundary NOTIFY privilegeChanged)
    Q_PROPERTY(bool elevationPrivate READ elevationPrivate NOTIFY privilegeChanged)
    Q_PROPERTY(QString privilegeLabel READ privilegeLabel NOTIFY privilegeChanged)
    Q_PROPERTY(QString contextRevision READ contextRevision NOTIFY privilegeChanged)
    Q_PROPERTY(bool elevationAccent READ elevationAccent NOTIFY privilegeChanged)
    Q_PROPERTY(bool privatePane READ privatePane WRITE setPrivatePane NOTIFY privatePaneChanged)
    Q_PROPERTY(bool activityOnce READ activityOnce WRITE setActivityOnce NOTIFY onceChanged)
    Q_PROPERTY(bool silenceOnce READ silenceOnce WRITE setSilenceOnce NOTIFY onceChanged)
    Q_PROPERTY(int exitWatch READ exitWatch WRITE setExitWatch NOTIFY exitWatchChanged)
    Q_PROPERTY(bool commandTracking READ commandTracking NOTIFY commandTimelineChanged)
    Q_PROPERTY(bool commandFailureWatch READ commandFailureWatch WRITE setCommandFailureWatch NOTIFY commandTimelineChanged)
    Q_PROPERTY(bool commandCompletionWatch READ commandCompletionWatch WRITE setCommandCompletionWatch NOTIFY commandTimelineChanged)
    Q_PROPERTY(bool commandOutputCapture READ commandOutputCapture NOTIFY commandTimelineChanged)
    Q_PROPERTY(bool commandTextCapture READ commandTextCapture NOTIFY commandTimelineChanged)
    Q_PROPERTY(bool canRetryReconnect READ canRetryReconnect NOTIFY reconnectChanged)
    Q_PROPERTY(bool reconnectPending READ reconnectPending NOTIFY reconnectChanged)
    Q_PROPERTY(QString reconnectStatus READ reconnectStatus NOTIFY reconnectChanged)
    Q_PROPERTY(bool programMarksEnabled READ programMarksEnabled WRITE setProgramMarksEnabled NOTIFY marksChanged)
    Q_PROPERTY(bool recording READ recording NOTIFY recordingChanged)
    Q_PROPERTY(bool recordingPaused READ recordingPaused NOTIFY recordingChanged)
    Q_PROPERTY(QString recordingStatus READ recordingStatus NOTIFY recordingChanged)
    Q_PROPERTY(bool outputWatchCoprocessRunning READ outputWatchCoprocessRunning NOTIFY outputWatchCoprocessChanged)
    Q_PROPERTY(bool outputWatchesInInteractiveApps READ outputWatchesInInteractiveApps NOTIFY outputWatchSettingsChanged)
    Q_PROPERTY(QVariantMap outputWatchProfileSettings READ outputWatchProfileSettings NOTIFY outputWatchSettingsChanged)
    Q_PROPERTY(bool outputWatchIdleInhibitActive READ outputWatchIdleInhibitActive NOTIFY outputWatchSettingsChanged)

public:
    Q_INVOKABLE QString bellLocation() const;
    explicit TerminalSession(TerminalSettings *settings, TerminalPresets *presets, QObject *parent = nullptr);
    ~TerminalSession() override;
    [[nodiscard]] bool recording() const { return m_recording != nullptr; }
    [[nodiscard]] bool recordingPaused() const { return m_recordingPaused; }
    [[nodiscard]] QString recordingStatus() const { return m_recordingStatus; }
    [[nodiscard]] bool outputWatchCoprocessRunning() const { return m_outputWatchCoprocess != nullptr; }
    [[nodiscard]] bool outputWatchesInInteractiveApps() const { return m_outputWatchesInInteractiveApps; }
    [[nodiscard]] QVariantMap outputWatchProfileSettings() const;
    [[nodiscard]] QVariantMap presetProfileSettings() const;
    [[nodiscard]] bool outputWatchIdleInhibitActive() const { return m_outputWatchIdleInhibitActive; }
    [[nodiscard]] bool bracketedPasteEnabled() const override;
    [[nodiscard]] bool alternateScrollEnabled() const override;
    [[nodiscard]] bool alternateScrollHorizontalEnabled() const override;
    [[nodiscard]] bool selectionAutoscrollEnabled() const override;
    [[nodiscard]] bool applicationTitleChangesEnabled() const override;
    [[nodiscard]] bool applicationTitleReportingEnabled() const override;
    [[nodiscard]] bool mouseReportingEnabled() const override;
    [[nodiscard]] bool mouseClickReportingEnabled() const override;
    [[nodiscard]] bool mouseWheelReportingEnabled() const override;
    Q_INVOKABLE bool stopOutputWatchCoprocess();
    Q_INVOKABLE bool startRecording();
    Q_INVOKABLE bool startTimestampedLog(bool confirmed);
    Q_INVOKABLE bool startRotatingLog(int segments,bool confirmed);
    void setSshReconnect(const TerminalLaunch &launch);
    bool reconnectPending() const {return m_reconnectTimer.isActive();}
    QString reconnectStatus() const {return m_reconnectStatus;}
    [[nodiscard]] bool canRetryReconnect() const;
    Q_INVOKABLE void retryReconnect();
    Q_INVOKABLE void cancelReconnect();
    [[nodiscard]] bool commandTracking() const { return m_commands.enabled(); }
    [[nodiscard]] QString remoteWorkingDirectoryUrl() const;
    [[nodiscard]] QString commandHistoryDirectory() const;
    [[nodiscard]] bool commandOutputCapture() const { return m_commands.captureOutput(); }
    [[nodiscard]] bool commandTextCapture() const { return m_commands.captureCommandText(); }
    [[nodiscard]] bool commandFailureWatch() const { return m_commandFailureWatch; }
    void setCommandFailureWatch(bool watch);
    [[nodiscard]] bool commandCompletionWatch() const { return m_commandCompletionWatch; }
    void setCommandCompletionWatch(bool watch);
    Q_INVOKABLE bool startCommandTracking(bool captureOutput, bool captureCommandText);
    Q_INVOKABLE void stopCommandTracking();
    Q_INVOKABLE void clearCommandTimeline();
    [[nodiscard]] Q_INVOKABLE QVariantList commandResults() const;
    [[nodiscard]] Q_INVOKABLE QVariantMap commandResultPreview(const QString &id) const;
    Q_INVOKABLE bool renameCommandResult(const QString &id, const QString &label);
    Q_INVOKABLE bool removeCommandResult(const QString &id);
    Q_INVOKABLE void pauseRecording(bool pause);
    Q_INVOKABLE void stopRecording();
    // 0 disabled, 1 any process exit, 2 successful exit, 3 unsuccessful exit.
    [[nodiscard]] int exitWatch() const { return m_exitWatch; }
    void setExitWatch(int mode);
    Q_INVOKABLE QVariantList outputRules() const;
    Q_INVOKABLE QVariantList outputWatchRecipes() const;
    Q_INVOKABLE bool saveOutputWatchRecipe(const QString &name, const QString &phrase, bool repeat, const QString &revision);
    Q_INVOKABLE bool saveRegexWatchRecipe(const QString &name, const QString &pattern, bool repeat, const QString &revision);
    Q_INVOKABLE bool saveConfiguredRegexWatchRecipe(const QString &name, const QString &pattern, bool repeat,
        const QString &action, const QString &valueTemplate, const QString &variableName, bool stopProcessing, const QString &revision,
        bool instant = false, const QString &jobFilter = {});
    Q_INVOKABLE bool removeOutputWatchRecipe(const QString &name, const QString &revision);
    Q_INVOKABLE bool addComposedOutputRule(const QString &name, const QStringList &terms, const QString &mode, bool repeat);
    Q_INVOKABLE bool testComposedOutputRule(const QStringList &terms, const QString &mode, const QString &sample) const;
    Q_INVOKABLE bool saveComposedOutputWatchRecipe(const QString &name, const QStringList &terms, const QString &mode, bool repeat, const QString &revision);
    Q_INVOKABLE bool saveConfiguredComposedOutputWatchRecipe(const QString &name, const QStringList &terms, const QString &mode,
        bool repeat, const QString &action, const QString &valueTemplate, const QString &variableName, bool stopProcessing, const QString &revision);
    Q_INVOKABLE bool saveConfiguredEventWatchRecipe(const QString &name,const QString &eventType,const QString &eventFilter,bool repeat,
        const QString &action,const QString &valueTemplate,const QString &variableName,bool stopProcessing,const QString &revision);
    Q_INVOKABLE bool addOutputRule(const QString &name, const QString &phrase, bool repeat);
    Q_INVOKABLE bool removeOutputRule(const QString &id);
    Q_INVOKABLE bool armOutputRule(const QString &id, bool enabled);
    Q_INVOKABLE bool testOutputRule(const QString &phrase, const QString &sample) const;
    Q_INVOKABLE bool validRegexOutputPattern(const QString &pattern) const;
    Q_INVOKABLE bool validRegexOutputJobFilter(const QString &jobName) const;
    Q_INVOKABLE bool testRegexOutputRule(const QString &pattern, const QString &sample) const;
    Q_INVOKABLE bool addRegexOutputRule(const QString &name, const QString &pattern, bool repeat);
    Q_INVOKABLE bool addConfiguredRegexOutputRule(const QString &name, const QString &pattern, bool repeat,
        const QString &action, const QString &valueTemplate, const QString &variableName, bool stopProcessing,
        bool instant = false, const QString &jobFilter = {});
    Q_INVOKABLE bool addConfiguredComposedOutputRule(const QString &name, const QStringList &terms, const QString &mode, bool repeat,
        const QString &action, const QString &valueTemplate, const QString &variableName, bool stopProcessing);
    Q_INVOKABLE bool addConfiguredEventOutputRule(const QString &name,const QString &eventType,const QString &eventFilter,bool repeat,
        const QString &action,const QString &valueTemplate,const QString &variableName,bool stopProcessing);
    Q_INVOKABLE bool moveOutputRule(const QString &id, int direction);
    Q_INVOKABLE bool validOutputWatchAction(const QString &action, const QString &valueTemplate, const QString &variableName) const;
    Q_INVOKABLE bool validOutputWatchEvent(const QString &eventType,const QString &eventFilter) const;
    Q_INVOKABLE bool setInputBuffering(bool enabled) override;
    bool applyOutputWatchProfileSetting(const QString &setting, bool enabled);
    [[nodiscard]] bool desktopNotificationEnabled(const QString &event) const;
    [[nodiscard]] bool notifyWhileFocused() const;
    [[nodiscard]] QString outputWatchStatus() const { return m_outputWatchStatus; }
    [[nodiscard]] QString outputWatchTabColor() const { return privatePane() ? QString{} : m_outputWatchTabColor; }
    [[nodiscard]] QVariantMap outputWatchUserVariables() const { return privatePane() ? QVariantMap{} : m_outputWatchUserVariables; }
    [[nodiscard]] QVariantList outputWatchCaptures() const { return privatePane() ? QVariantList{} : m_outputWatchCaptures; }
    [[nodiscard]] QVariantList outputWatchDrafts() const { return privatePane() ? QVariantList{} : m_outputWatchDrafts; }
    Q_INVOKABLE void clearOutputWatchTitle();
    Q_INVOKABLE void clearOutputWatchStatus();
    Q_INVOKABLE void clearOutputWatchTabColor();
    Q_INVOKABLE void clearOutputWatchUserVariables();
    Q_INVOKABLE void clearOutputWatchCaptures();
    Q_INVOKABLE bool removeOutputWatchDraft(const QString &id);
    Q_INVOKABLE void clearOutputWatchDrafts();
    bool programMarksEnabled() const {return m_programMarksEnabled;}
    void setProgramMarksEnabled(bool enabled);
    Q_INVOKABLE QVariantList marks() const;
    Q_INVOKABLE bool addMark(const QString &name, const QString &note);
    Q_INVOKABLE bool editMark(const QString &id, const QString &name, const QString &note);
    Q_INVOKABLE bool jumpToMark(const QString &id);
    Q_INVOKABLE bool removeMark(const QString &id);

    [[nodiscard]] QUuid id() const;
    [[nodiscard]] TerminalSettings *settings() const;
    [[nodiscard]] QString currentPresetName() const;
    [[nodiscard]] QString presetColorScheme() const;
    [[nodiscard]] QString presetLightColorScheme() const;
    [[nodiscard]] QString presetDarkColorScheme() const;
    [[nodiscard]] QString presetFontFamily() const;
    [[nodiscard]] qreal presetFontPointSize() const;
    [[nodiscard]] qreal presetBackgroundOpacity() const;
    [[nodiscard]] QString presetCursorStyle() const;
    [[nodiscard]] int presetCursorBlinking() const;
    [[nodiscard]] int presetScrollbackLines() const;
    [[nodiscard]] bool backgroundTransparencySuppressed() const;
    Q_INVOKABLE void toggleBackgroundTransparency();
    [[nodiscard]] QString presetPath() const;
    [[nodiscard]] LaunchSettings launchSettings() const;
    bool setCurrentPreset(const QString &name);
    [[nodiscard]] QString title() const;
    void setInitialTitle(const QString &initialTitle);
    [[nodiscard]] QString iconName() const;
    [[nodiscard]] QString customTitle() const;
    [[nodiscard]] QString outputWatchTitle() const { return privatePane() ? QString{} : m_outputWatchTitle; }
    void setCustomTitle(const QString &newTitle);
    [[nodiscard]] QString launchContainerId() const;
    void setLaunchContainerId(const QString &id);
    [[nodiscard]] bool attention() const;
    void setAttention(bool newAttention);
    [[nodiscard]] bool bellPending() const;
    void markBellPending();
    [[nodiscard]] bool hasUnreadOutput() const;
    void setUnreadOutput(bool unread);
    [[nodiscard]] bool holdOpen() const;
    void setHoldOpen(bool hold);
    bool privilegeBoundary() const;
    bool elevationPrivate() const { return !m_requestedElevation.isEmpty(); }
    QString privilegeLabel() const;
    QString contextRevision() const { return QString::number(m_revision); }
    bool elevationAccent() const { return m_elevationAccent; }
    void setElevationAccent(bool on);
    void markElevationRequest(const QString &label);
    Q_INVOKABLE bool mayRememberPaste() const;
    [[nodiscard]] bool privatePane() const;
    void setPrivatePane(bool enabled);
    [[nodiscard]] bool activityOnce() const;
    void setActivityOnce(bool enabled);
    [[nodiscard]] bool silenceOnce() const;
    void setSilenceOnce(bool enabled);

Q_SIGNALS:
    void titleChanged();
    void iconNameChanged();
    void attentionChanged();
    void unreadOutputChanged();
    void currentPresetChanged();
    void backgroundTransparencySuppressedChanged();
    void privilegeChanged();
    void privilegeEntered();
    void privatePaneChanged();
    void onceChanged();
    void recordingChanged();
    void marksChanged();
    void reconnectChanged();
    void commandTimelineChanged();
    void remoteWorkingDirectoryChanged();
    void attentionNotificationRequested(const QString &kind, const QString &title, const QString &body);
    void exitWatchChanged();
    void outputRulesChanged();
    void outputWatchStatusChanged();
    void outputWatchTabColorChanged();
    void outputWatchUserVariablesChanged();
    void outputWatchCapturesChanged();
    void outputWatchDraftsChanged();
    void outputWatchCoprocessChanged();
    void outputWatchSettingsChanged();
    void outputWatchTabColorRequested(const QString &color);
    void outputWatchTabColorResetRequested();
    void outputWatchCredentialVaultRequested(const QString &label);
    void outputWatchTextSendRequested(const QString &text);
    void outputWatchTabGroupRequested(const QString &group);
    void outputWatchWorkgroupRequested(const QString &name);
    void outputWatchWorkgroupExitRequested();
    void outputWatchWorkgroupLeaderExitRequested();
    void outputWatchAlertRequested(const QString &title, const QString &message, bool sessionEnded);
    void outputWatchAttentionRequested();

private:
    [[nodiscard]] bool clipboardPasteEventsAllowed(QClipboard::Mode location) const override;
    [[nodiscard]] bool effectiveSixelScrollsRight() const;
    [[nodiscard]] bool effectiveTerminalClipboardWritesEnabled() const;
    void updateTerminalClipboardWritePolicy();
    [[nodiscard]] GhosttyQt::ClipboardReadReply readTerminalClipboard(const GhosttyQt::ClipboardReadRequest &request);
    [[nodiscard]] int effectiveTerminalClipboardReadPolicy(QClipboard::Mode location) const;
    [[nodiscard]] bool requiresOutputRowCheckpoints() const override;
    void refreshPreset();
    void updatePreset(TerminalPreset preset);
    void updateTitleFormat();
    void finishPendingTitle();
    bool beginRecording(bool wallClock,int segments=1);
    void finishRecording(bool limited);
    void matchOutputRules(const QByteArray &bytes);
    void matchEventOutputRules(const QString &eventType,const QString &value,const QString &secondaryValue = {});
    void queueOutputWatchDraft(const QString &ruleName, const QString &text);
    void ringOutputWatchBell();
    void setOutputWatchTabColor(const QString &color);
    void handleCustomEscapeSequence(const CommandTimeline::CustomEscape &escape);
    void refreshOutputWatchSilence();
    void setOutputWatchTitle(const QString &title);
    void setOutputWatchStatus(const QString &status);
    void reportRemoteWorkingDirectory(const QString &path);
    void setOutputWatchUserVariable(const QString &name, const QString &value);
    void reportOutputWatchUserHost(const QString &value);
    void clearReportedSshIdentity();
    [[nodiscard]] QString effectiveSshUserName() const;
    [[nodiscard]] QString effectiveSshHostName() const;
    void captureOutputWatchLine(const QString &ruleName, const QByteArray &line,
        const QString &annotation = {}, const QString &matchedText = {});
    bool startOutputWatchCoprocess(const QString &command, const QStringList &captures, bool silent);
    void flushOutputWatchCoprocessInput();
    void finishOutputWatchCoprocess();
    void forwardOutputWatchCoprocessOutput();
    void updateOutputWatchIdleInhibition();
    void releaseOutputWatchIdleInhibition(bool notify = true);
    bool addOutputWatchMark(const QString &name, const QString &note, bool stopScrolling, std::optional<int> historyRow = {});
    bool foldOutputToNamedMark(const QString &nameTemplate, const QStringList &captures, int lineIndex);
    bool createNamedMark(const QString &name, const QString &note, bool activeCursor, std::optional<int> historyRow = {});
    void clearOutputWatchEffects();
    void restartSsh();
    void updateReconnectCountdown();
    void updateCommandCompletionWatch(const QString &previousLatestId);
    void clearOutputRules();
    void resetWatchProgress();
    [[nodiscard]] bool hasArmedOutputRule() const;

    const QUuid m_id{QUuid::createUuid()};
    TerminalSettings *m_settings;
    TerminalPresets *m_presets;
    TerminalPreset m_preset{};
    SessionTitleFormatter m_titleFormatter;
    QString m_customTitle;
    QString m_outputWatchTitle;
    QString m_outputWatchStatus;
    QString m_outputWatchTabColor;
    QVariantMap m_outputWatchUserVariables;
    QVariantList m_outputWatchCaptures;
    QVariantList m_outputWatchDrafts;
    QProcess *m_outputWatchCoprocess{};
    QByteArray m_outputWatchCoprocessPendingInput;
    bool m_outputWatchCoprocessSilent{};
    bool m_outputWatchCoprocessStopping{};
    bool m_outputWatchesInInteractiveApps{true};
    bool m_suppressOutputWatchBell{};
    QString m_lastForegroundCommandName;
    QString m_lastSshHostName;
    QString m_lastSshUserName;
    QString m_directoryUrlBeforeChunk;
    QString m_reportedRemoteDirectoryUrl;
    QString m_localDirectoryBeforeChunk;
    QString m_lastReportedLocalDirectory;
    bool m_progressBarWasVisible{};
    int m_eventDispatchDepth{};
    std::optional<QString> m_pendingTitle;
    QString m_launchContainerId;
    enum class Attention { Idle, General, Bell };
    Attention m_attention{Attention::Idle};
    bool m_unreadOutput{false};
    bool m_holdOpen{false};
    void refreshPrivilege();
    QString m_requestedElevation, m_provider;
    quint64 m_revision{};
    bool m_elevationAccent{true};
    bool m_privatePane{false};
    bool m_backgroundTransparencySuppressed{false};
    std::optional<TerminalLaunch> m_reconnectLaunch;
    QElapsedTimer m_reconnectAge;
    QTimer m_reconnectTimer;
    QString m_reconnectStatus;
    int m_reconnectAttempts{};
    int m_reconnectSeconds{};
    bool m_activityOnce{false};
    bool m_silenceOnce{false};
    std::unique_ptr<RecordingStore::Writer> m_recording;
    bool m_recordingPaused{false};
    QString m_recordingStatus;
    QVariantList m_marks;
    struct OutputRowCheckpoint { int row{-1}; bool exact{}; };
    QVector<OutputRowCheckpoint> m_outputRowCheckpoints;
    bool m_programMarksEnabled{};
    QHash<QString, bool> m_outputWatchNotificationOverrides;
    QHash<QString, bool> m_outputWatchProfileOverrides;
    QDBusPendingCallWatcher *m_outputWatchIdleInhibitRequest{};
    std::optional<quint32> m_outputWatchIdleInhibitCookie;
    bool m_outputWatchIdleInhibitActive{};
    bool m_outputWatchIdleInhibitUnavailable{};
    quint64 m_programMarkSequence{};
    CommandTimeline m_commands;
    bool m_commandFailureWatch{};
    bool m_commandCompletionWatch{};
    QString m_commandCompletionWatchId;
    bool m_reportPromptPending{};
    int m_exitWatch{};
    struct OutputRule {
        QString id;
        QString name;
        QList<QByteArray> terms;
        QString pattern;
        QRegularExpression expression;
        QString mode;
        QString eventType;
        QString eventFilter;
        QRegularExpression eventExpression;
        QRegularExpression eventNameExpression;
        QRegularExpression eventValueExpression;
        QString action{QStringLiteral("notify")};
        QString valueTemplate;
        QString variableName;
        bool stopProcessing{};
        QList<qint64> starts{}, ends{};
        bool repeat{};
        bool regex{};
        bool instant{};
        bool instantFiredLine{};
        QString jobFilter;
        bool armed{true};
        quint64 alerts{};
        quint64 skipped{};
        qint64 lastAlert{-1};
        QString lastMatched{};
    };
    QList<OutputRule> m_outputRules;
    QByteArray m_ruleTail;
    QByteArray m_ruleLine;
    bool m_ruleLineOverflowed{};
    qint64 m_ruleBytes{};
    QElapsedTimer m_ruleClock;
    qint64 m_lastRuleNotification{-1};
    QElapsedTimer m_outputWatchSilenceClock;
    QTimer m_outputWatchSilenceTimer;
};
}
