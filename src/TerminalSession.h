// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#pragma once

#include "RecordingStore.h"
#include "CommandTimeline.h"
#include "settings/LaunchSettings.h"
#include "settings/TerminalPresets.h"

#include <QString>
#include <QElapsedTimer>
#include <QRegularExpression>
#include <QTimer>
#include <QUrl>
#include <QVariantMap>
#include <ProcessLaunch.h>
#include <QUuid>
#include <QtQmlIntegration/qqmlintegration.h>
#include <Session.h>
#include <SessionTitleFormatter.h>
#include <optional>

Q_MOC_INCLUDE("settings/TerminalSettings.h")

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
    Q_PROPERTY(QString presetColorScheme READ presetColorScheme NOTIFY currentPresetChanged)
    Q_PROPERTY(QString presetLightColorScheme READ presetLightColorScheme NOTIFY currentPresetChanged)
    Q_PROPERTY(QString presetDarkColorScheme READ presetDarkColorScheme NOTIFY currentPresetChanged)
    Q_PROPERTY(QString presetUnfocusedColorScheme READ presetUnfocusedColorScheme NOTIFY currentPresetChanged)
    Q_PROPERTY(QString presetUnfocusedLightColorScheme READ presetUnfocusedLightColorScheme NOTIFY currentPresetChanged)
    Q_PROPERTY(QString presetUnfocusedDarkColorScheme READ presetUnfocusedDarkColorScheme NOTIFY currentPresetChanged)
    Q_PROPERTY(QString presetFontFamily READ presetFontFamily NOTIFY currentPresetChanged)
    Q_PROPERTY(qreal presetFontPointSize READ presetFontPointSize NOTIFY currentPresetChanged)
    Q_PROPERTY(int presetFontWeight READ presetFontWeight NOTIFY currentPresetChanged)
    Q_PROPERTY(QVariantMap presetFontFeatures READ presetFontFeatures NOTIFY currentPresetChanged)
    Q_PROPERTY(QVariantMap presetFontAxes READ presetFontAxes NOTIFY currentPresetChanged)
    Q_PROPERTY(qreal presetBackgroundOpacity READ presetBackgroundOpacity NOTIFY currentPresetChanged)
    Q_PROPERTY(qreal presetUnfocusedBackgroundOpacity READ presetUnfocusedBackgroundOpacity NOTIFY currentPresetChanged)
    Q_PROPERTY(QString presetPadding READ presetPadding NOTIFY currentPresetChanged)
    Q_PROPERTY(QString presetScrollbarState READ presetScrollbarState NOTIFY currentPresetChanged)
    Q_PROPERTY(QString presetIntenseTextStyle READ presetIntenseTextStyle NOTIFY currentPresetChanged)
    Q_PROPERTY(QString presetCursorShape READ presetCursorShape NOTIFY currentPresetChanged)
    Q_PROPERTY(int presetCursorHeight READ presetCursorHeight NOTIFY currentPresetChanged)
    Q_PROPERTY(QString presetUnfocusedCursorShape READ presetUnfocusedCursorShape NOTIFY currentPresetChanged)
    Q_PROPERTY(int presetUnfocusedCursorHeight READ presetUnfocusedCursorHeight NOTIFY currentPresetChanged)
    Q_PROPERTY(QString presetTabColor READ presetTabColor NOTIFY currentPresetChanged)
    Q_PROPERTY(QString presetTabTitle READ presetTabTitle NOTIFY currentPresetChanged)
    Q_PROPERTY(bool presetSuppressApplicationTitle READ presetSuppressApplicationTitle NOTIFY currentPresetChanged)
    Q_PROPERTY(QString presetIcon READ presetIcon NOTIFY currentPresetChanged)
    Q_PROPERTY(bool presetIconIsImage READ presetIconIsImage NOTIFY currentPresetChanged)
    Q_PROPERTY(int presetUseAcrylic READ presetUseAcrylic NOTIFY currentPresetChanged)
    Q_PROPERTY(int presetUnfocusedUseAcrylic READ presetUnfocusedUseAcrylic NOTIFY currentPresetChanged)
    Q_PROPERTY(int presetRetroTerminalEffect READ presetRetroTerminalEffect NOTIFY currentPresetChanged)
    Q_PROPERTY(int presetUnfocusedRetroTerminalEffect READ presetUnfocusedRetroTerminalEffect NOTIFY currentPresetChanged)
    Q_PROPERTY(int retroTerminalEffectOverride READ retroTerminalEffectOverride NOTIFY retroTerminalEffectOverrideChanged)
    Q_PROPERTY(bool suppressApplicationTitle READ suppressApplicationTitle NOTIFY titleChanged)
    Q_PROPERTY(QUrl presetBackgroundImageSource READ presetBackgroundImageSource NOTIFY currentPresetChanged)
    Q_PROPERTY(bool presetBackgroundImageUsesDesktopWallpaper READ presetBackgroundImageUsesDesktopWallpaper NOTIFY currentPresetChanged)
    Q_PROPERTY(qreal presetBackgroundImageOpacity READ presetBackgroundImageOpacity NOTIFY currentPresetChanged)
    Q_PROPERTY(QString presetBackgroundImageStretchMode READ presetBackgroundImageStretchMode NOTIFY currentPresetChanged)
    Q_PROPERTY(QString presetBackgroundImageAlignment READ presetBackgroundImageAlignment NOTIFY currentPresetChanged)
    Q_PROPERTY(bool presetUnfocusedBackgroundImageOverride READ presetUnfocusedBackgroundImageOverride NOTIFY currentPresetChanged)
    Q_PROPERTY(QUrl presetUnfocusedBackgroundImageSource READ presetUnfocusedBackgroundImageSource NOTIFY currentPresetChanged)
    Q_PROPERTY(bool presetUnfocusedBackgroundImageUsesDesktopWallpaper READ presetUnfocusedBackgroundImageUsesDesktopWallpaper NOTIFY currentPresetChanged)
    Q_PROPERTY(qreal presetUnfocusedBackgroundImageOpacity READ presetUnfocusedBackgroundImageOpacity NOTIFY currentPresetChanged)
    Q_PROPERTY(QString presetUnfocusedBackgroundImageStretchMode READ presetUnfocusedBackgroundImageStretchMode NOTIFY currentPresetChanged)
    Q_PROPERTY(QString presetUnfocusedBackgroundImageAlignment READ presetUnfocusedBackgroundImageAlignment NOTIFY currentPresetChanged)
    Q_PROPERTY(bool backgroundTransparencySuppressed READ backgroundTransparencySuppressed NOTIFY backgroundTransparencySuppressedChanged)
    Q_PROPERTY(QString customTitle READ customTitle WRITE setCustomTitle NOTIFY titleChanged)
    Q_PROPERTY(bool attention READ attention WRITE setAttention NOTIFY attentionChanged)
    Q_PROPERTY(bool hasUnreadOutput READ hasUnreadOutput NOTIFY unreadOutputChanged)
    Q_PROPERTY(bool privatePane READ privatePane WRITE setPrivatePane NOTIFY privatePaneChanged)
    Q_PROPERTY(bool activityOnce READ activityOnce WRITE setActivityOnce NOTIFY onceChanged)
    Q_PROPERTY(bool silenceOnce READ silenceOnce WRITE setSilenceOnce NOTIFY onceChanged)
    Q_PROPERTY(int exitWatch READ exitWatch WRITE setExitWatch NOTIFY exitWatchChanged)
    Q_PROPERTY(bool commandTracking READ commandTracking NOTIFY commandTimelineChanged)
    Q_PROPERTY(bool commandFailureWatch READ commandFailureWatch WRITE setCommandFailureWatch NOTIFY commandTimelineChanged)
    Q_PROPERTY(bool commandCompletionWatch READ commandCompletionWatch WRITE setCommandCompletionWatch NOTIFY commandTimelineChanged)
    Q_PROPERTY(bool commandOutputCapture READ commandOutputCapture NOTIFY commandTimelineChanged)
    Q_PROPERTY(bool commandTextCapture READ commandTextCapture NOTIFY commandTimelineChanged)
    Q_PROPERTY(bool reconnectPending READ reconnectPending NOTIFY reconnectChanged)
    Q_PROPERTY(QString reconnectStatus READ reconnectStatus NOTIFY reconnectChanged)
    Q_PROPERTY(bool programMarksEnabled READ programMarksEnabled WRITE setProgramMarksEnabled NOTIFY marksChanged)
    Q_PROPERTY(QVariantList capturedOutput READ capturedOutput NOTIFY capturedOutputChanged)
    Q_PROPERTY(QVariantList outputWatchHighlightRules READ outputWatchHighlightRules NOTIFY outputRulesChanged)
    Q_PROPERTY(QString outputWatchStatusText READ outputWatchStatusText NOTIFY outputWatchStatusChanged)
    Q_PROPERTY(QString outputWatchStatusIndicatorColor READ outputWatchStatusIndicatorColor NOTIFY outputWatchStatusChanged)
    Q_PROPERTY(QString outputWatchStatusTextColor READ outputWatchStatusTextColor NOTIFY outputWatchStatusChanged)
    Q_PROPERTY(QVariantMap userVariables READ userVariables NOTIFY userVariablesChanged)
    Q_PROPERTY(bool recording READ recording NOTIFY recordingChanged)
    Q_PROPERTY(bool recordingPaused READ recordingPaused NOTIFY recordingChanged)
    Q_PROPERTY(QString recordingStatus READ recordingStatus NOTIFY recordingChanged)

public:
    explicit TerminalSession(TerminalSettings *settings, TerminalPresets *presets, QObject *parent = nullptr);
    ~TerminalSession() override;
    [[nodiscard]] bool recording() const { return m_recording != nullptr; }
    [[nodiscard]] bool recordingPaused() const { return m_recordingPaused; }
    [[nodiscard]] QString recordingStatus() const { return m_recordingStatus; }
    Q_INVOKABLE bool startRecording(int segments = 1);
    Q_INVOKABLE bool startTimestampedLog(bool confirmed);
    Q_INVOKABLE bool startRotatingLog(int segments,bool confirmed);
    void setSshReconnect(const TerminalLaunch &launch);
    bool reconnectPending() const {return m_reconnectTimer.isActive();}
    QString reconnectStatus() const {return m_reconnectStatus;}
    Q_INVOKABLE void cancelReconnect();
    [[nodiscard]] bool commandTracking() const { return m_commands.enabled(); }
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
    [[nodiscard]] QVariantList outputWatchHighlightRules() const;
    Q_INVOKABLE QVariantList outputWatchRecipes() const;
    Q_INVOKABLE bool saveOutputWatchRecipe(const QString &name, const QString &phrase, bool repeat, const QString &revision);
    Q_INVOKABLE bool saveRegexWatchRecipe(const QString &name, const QString &pattern, bool repeat, bool instant, const QString &revision);
    Q_INVOKABLE bool saveEventWatchRecipe(const QString &name, const QString &eventType, const QString &filter,
                                          bool repeat, const QString &revision);
    Q_INVOKABLE bool saveEventWatchRecipeWithJobFilter(const QString &name, const QString &eventType,
        const QString &filter, bool repeat, const QString &revision, const QString &jobFilter,
        const QString &notificationTemplate = {}, bool markOnMatch = false,
        const QString &sendTextTemplate = {}, const QString &titleTemplate = {},
        const QString &statusTemplate = {}, const QString &statusIndicatorColor = {},
        const QString &statusTextColor = {}, bool stopProcessing = false,
        const QString &userVariableName = {}, const QString &userVariableTemplate = {});
    Q_INVOKABLE bool removeOutputWatchRecipe(const QString &name, const QString &revision);
    Q_INVOKABLE bool addComposedOutputRule(const QString &name, const QStringList &terms, const QString &mode, bool repeat);
    Q_INVOKABLE bool addComposedOutputRuleWithJobFilter(const QString &name, const QStringList &terms,
        const QString &mode, bool repeat, const QString &jobFilter);
    Q_INVOKABLE bool testComposedOutputRule(const QStringList &terms, const QString &mode, const QString &sample) const;
    Q_INVOKABLE bool saveComposedOutputWatchRecipe(const QString &name, const QStringList &terms, const QString &mode, bool repeat, const QString &revision);
    Q_INVOKABLE bool saveComposedOutputWatchRecipeWithJobFilter(const QString &name, const QStringList &terms,
        const QString &mode, bool repeat, const QString &revision, const QString &jobFilter);
    Q_INVOKABLE bool addOutputRule(const QString &name, const QString &phrase, bool repeat);
    Q_INVOKABLE bool removeOutputRule(const QString &id);
    Q_INVOKABLE bool moveOutputRule(const QString &id, int offset);
    Q_INVOKABLE bool armOutputRule(const QString &id, bool enabled);
    Q_INVOKABLE bool testOutputRule(const QString &phrase, const QString &sample) const;
    Q_INVOKABLE bool validRegexOutputPattern(const QString &pattern) const;
    Q_INVOKABLE bool testRegexOutputRule(const QString &pattern, const QString &sample) const;
    Q_INVOKABLE bool addRegexOutputRule(const QString &name, const QString &pattern, bool repeat, bool instant);
    Q_INVOKABLE bool addRegexOutputRuleWithJobFilter(const QString &name, const QString &pattern, bool repeat,
        bool instant, const QString &jobFilter, bool captureOutput = false, bool markOnMatch = false,
        const QString &sendTextTemplate = {}, const QString &highlightMode = {},
        const QString &highlightForegroundColor = {}, const QString &highlightBackgroundColor = {},
        const QString &titleTemplate = {}, const QString &statusTemplate = {},
        const QString &statusIndicatorColor = {}, const QString &statusTextColor = {}, bool stopProcessing = false,
        const QString &userVariableName = {}, const QString &userVariableTemplate = {});
    Q_INVOKABLE bool validEventOutputFilter(const QString &eventType, const QString &filter) const;
    Q_INVOKABLE bool validOutputWatchJobFilter(const QString &filter) const;
    Q_INVOKABLE bool validOutputWatchNotificationTemplate(const QString &text) const;
    Q_INVOKABLE bool validOutputWatchSendTextTemplate(const QString &text) const;
    Q_INVOKABLE bool validOutputWatchHighlightMode(const QString &mode) const;
    Q_INVOKABLE bool validOutputWatchHighlightColor(const QString &color) const;
    Q_INVOKABLE bool validOutputWatchTitleTemplate(const QString &text) const;
    Q_INVOKABLE bool validOutputWatchStatusColor(const QString &color) const;
    Q_INVOKABLE bool validOutputWatchUserVariableName(const QString &name) const;
    Q_INVOKABLE bool testEventOutputRule(const QString &eventType, const QString &filter, const QString &sample) const;
    Q_INVOKABLE bool addEventOutputRule(const QString &name, const QString &eventType, const QString &filter, bool repeat);
    Q_INVOKABLE bool addEventOutputRuleWithJobFilter(const QString &name, const QString &eventType,
        const QString &filter, bool repeat, const QString &jobFilter, const QString &notificationTemplate = {},
        bool markOnMatch = false, const QString &sendTextTemplate = {}, const QString &titleTemplate = {},
        const QString &statusTemplate = {}, const QString &statusIndicatorColor = {},
        const QString &statusTextColor = {}, bool stopProcessing = false,
        const QString &userVariableName = {}, const QString &userVariableTemplate = {});
    Q_INVOKABLE bool saveRegexWatchRecipeWithJobFilter(const QString &name, const QString &pattern, bool repeat,
        bool instant, const QString &revision, const QString &jobFilter, bool captureOutput = false,
        bool markOnMatch = false, const QString &sendTextTemplate = {}, const QString &highlightMode = {},
        const QString &highlightForegroundColor = {}, const QString &highlightBackgroundColor = {},
        const QString &titleTemplate = {}, const QString &statusTemplate = {},
        const QString &statusIndicatorColor = {}, const QString &statusTextColor = {}, bool stopProcessing = false,
        const QString &userVariableName = {}, const QString &userVariableTemplate = {});
    bool programMarksEnabled() const {return m_programMarksEnabled;}
    void setProgramMarksEnabled(bool enabled);
    Q_INVOKABLE QVariantList marks() const;
    Q_INVOKABLE QVariantList capturedOutput() const;
    [[nodiscard]] QString outputWatchStatusText() const { return m_outputWatchStatusText; }
    [[nodiscard]] QString outputWatchStatusIndicatorColor() const { return m_outputWatchStatusIndicatorColor; }
    [[nodiscard]] QString outputWatchStatusTextColor() const { return m_outputWatchStatusTextColor; }
    Q_INVOKABLE bool clearOutputWatchStatus();
    [[nodiscard]] QVariantMap userVariables() const { return m_userVariables; }
    Q_INVOKABLE bool clearUserVariables();
    Q_INVOKABLE bool jumpToCapturedOutput(const QString &id);
    Q_INVOKABLE bool setCapturedOutputReviewed(const QString &id, bool reviewed);
    Q_INVOKABLE bool sendCapturedOutputText(const QString &id);
    Q_INVOKABLE bool clearCapturedOutput();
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
    [[nodiscard]] QString presetUnfocusedColorScheme() const;
    [[nodiscard]] QString presetUnfocusedLightColorScheme() const;
    [[nodiscard]] QString presetUnfocusedDarkColorScheme() const;
    [[nodiscard]] QString presetFontFamily() const;
    [[nodiscard]] qreal presetFontPointSize() const;
    [[nodiscard]] int presetFontWeight() const;
    [[nodiscard]] QVariantMap presetFontFeatures() const;
    [[nodiscard]] QVariantMap presetFontAxes() const;
    [[nodiscard]] qreal presetBackgroundOpacity() const;
    [[nodiscard]] qreal presetUnfocusedBackgroundOpacity() const;
    [[nodiscard]] QString presetPadding() const;
    [[nodiscard]] QString presetScrollbarState() const;
    [[nodiscard]] QString presetIntenseTextStyle() const;
    [[nodiscard]] QString presetCursorShape() const;
    [[nodiscard]] int presetCursorHeight() const;
    [[nodiscard]] QString presetUnfocusedCursorShape() const;
    [[nodiscard]] int presetUnfocusedCursorHeight() const;
    [[nodiscard]] QString presetTabColor() const;
    [[nodiscard]] QString presetTabTitle() const;
    [[nodiscard]] bool presetSuppressApplicationTitle() const;
    [[nodiscard]] QString presetIcon() const;
    [[nodiscard]] bool presetIconIsImage() const;
    [[nodiscard]] int presetUseAcrylic() const;
    [[nodiscard]] int presetUnfocusedUseAcrylic() const;
    [[nodiscard]] int presetRetroTerminalEffect() const;
    [[nodiscard]] int presetUnfocusedRetroTerminalEffect() const;
    [[nodiscard]] int retroTerminalEffectOverride() const;
    Q_INVOKABLE void toggleRetroTerminalEffect();
    [[nodiscard]] bool suppressApplicationTitle() const;
    void setSuppressApplicationTitleOverride(std::optional<bool> suppress);
    [[nodiscard]] QUrl presetBackgroundImageSource() const;
    [[nodiscard]] bool presetBackgroundImageUsesDesktopWallpaper() const;
    [[nodiscard]] qreal presetBackgroundImageOpacity() const;
    [[nodiscard]] QString presetBackgroundImageStretchMode() const;
    [[nodiscard]] QString presetBackgroundImageAlignment() const;
    [[nodiscard]] bool presetUnfocusedBackgroundImageOverride() const;
    [[nodiscard]] QUrl presetUnfocusedBackgroundImageSource() const;
    [[nodiscard]] bool presetUnfocusedBackgroundImageUsesDesktopWallpaper() const;
    [[nodiscard]] qreal presetUnfocusedBackgroundImageOpacity() const;
    [[nodiscard]] QString presetUnfocusedBackgroundImageStretchMode() const;
    [[nodiscard]] QString presetUnfocusedBackgroundImageAlignment() const;
    [[nodiscard]] bool backgroundTransparencySuppressed() const;
    Q_INVOKABLE void toggleBackgroundTransparency();
    [[nodiscard]] QString presetPath() const;
    [[nodiscard]] LaunchSettings launchSettings() const;
    bool setCurrentPreset(const QString &name);
    [[nodiscard]] QString title() const;
    void setInitialTitle(const QString &initialTitle);
    [[nodiscard]] QString iconName() const;
    [[nodiscard]] QString customTitle() const;
    void setCustomTitle(const QString &newTitle);
    [[nodiscard]] QString launchContainerId() const;
    void setLaunchContainerId(const QString &id);
    [[nodiscard]] bool attention() const;
    void setAttention(bool newAttention);
    [[nodiscard]] bool hasUnreadOutput() const;
    void setUnreadOutput(bool unread);
    [[nodiscard]] bool holdOpen() const;
    void setHoldOpen(bool hold);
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
    void retroTerminalEffectOverrideChanged();
    void backgroundTransparencySuppressedChanged();
    void privatePaneChanged();
    void onceChanged();
    void recordingChanged();
    void marksChanged();
    void capturedOutputChanged();
    void outputWatchStatusChanged();
    void userVariablesChanged();
    void reconnectChanged();
    void commandTimelineChanged();
    void attentionNotificationRequested(const QString &kind, const QString &title, const QString &body);
    void exitWatchChanged();
    void outputRulesChanged();

private:
    void refreshPreset();
    void updatePreset(TerminalPreset preset);
    void updateTitleFormat();
    void finishPendingTitle();
    bool beginRecording(bool wallClock,int segments=1);
    void finishRecording(bool limited);
    void matchOutputRules(const QByteArray &bytes);
    void matchEventOutputRules(const QString &eventType, const QString &value = {}, int status = -1,
        const QStringList &captures = {});
    QString addGeneratedProgramMark(const QString &name);
    void scheduleOutputWatchMark(const QString &ruleName);
    void captureOutputLine(const QString &ruleId, const QString &ruleName, const QByteArray &line,
                           bool markOnMatch, const QString &proposedText = {});
    void captureEventValues(const QString &ruleId, const QString &ruleName, const QString &eventType,
                            const QStringList &captures, const QString &proposedText);
    void matchOscEvents(const QByteArray &bytes);
    void resetOscEventSequence();
    void observeReportedTerminalIdentity(const QString &user, const QString &host);
    void updateLongRunningCommandWatchTimer();
    void updateIdleEventWatchTimer();
    void updateForegroundJobWatchTimer();
    void updateCommandCompletionWatch(const QString &previousLatestId);
    void clearOutputRules();
    void setOutputWatchTitle(const QString &title);
    void clearOutputWatchTitle();
    void setOutputWatchStatus(const QString &status, const QString &indicatorColor, const QString &textColor);
    bool setOutputWatchUserVariable(const QString &name, const QString &value);
    void clearOutputWatchUserVariables();
    void resetWatchProgress();
    [[nodiscard]] bool hasArmedOutputRule() const;

    const QUuid m_id{QUuid::createUuid()};
    TerminalSettings *m_settings;
    TerminalPresets *m_presets;
    TerminalPreset m_preset{};
    SessionTitleFormatter m_titleFormatter;
    QString m_customTitle;
    std::optional<QString> m_outputWatchTitle;
    QString m_outputWatchStatusText;
    QString m_outputWatchStatusIndicatorColor;
    QString m_outputWatchStatusTextColor;
    std::optional<QString> m_pendingTitle;
    std::optional<bool> m_suppressApplicationTitleOverride;
    QString m_launchContainerId;
    bool m_attention{false};
    bool m_unreadOutput{false};
    bool m_holdOpen{false};
    bool m_privatePane{false};
    bool m_backgroundTransparencySuppressed{false};
    int m_retroTerminalEffectOverride{-1};
    std::optional<TerminalLaunch> m_reconnectLaunch;
    QElapsedTimer m_reconnectAge;
    QTimer m_reconnectTimer;
    QString m_reconnectStatus;
    int m_reconnectAttempts{};
    bool m_activityOnce{false};
    bool m_silenceOnce{false};
    std::unique_ptr<RecordingStore::Writer> m_recording;
    bool m_recordingPaused{false};
    QString m_recordingStatus;
    QVariantList m_marks;
    bool m_programMarksEnabled{};
    quint64 m_programMarkSequence{};
    CommandTimeline m_commands;
    qint64 m_observedForegroundJobId{-1};
    QString m_observedForegroundJob;
    QString m_observedTerminalUser;
    QString m_observedTerminalHost;
    QElapsedTimer m_activeCommandClock;
    QElapsedTimer m_outputIdleClock;
    bool m_progressWasVisible{};
    enum class EventOscState { Ground, Escape, Osc, OscEscape };
    EventOscState m_eventOscState{EventOscState::Ground};
    QByteArray m_eventOscSequence;
    bool m_eventOscOverflow{};
    QTimer m_longRunningCommandWatchTimer;
    QTimer m_idleEventWatchTimer;
    QTimer m_foregroundJobWatchTimer;
    quint64 m_foregroundJobBaselineGeneration{};
    bool m_foregroundJobBaselinePending{};
    bool m_terminalIdentityBaselinePending{};
    bool m_commandFailureWatch{};
    bool m_commandCompletionWatch{};
    QString m_commandCompletionWatchId;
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
        QString jobFilter;
        QString notificationTemplate;
        QString sendTextTemplate;
        QStringList lastCaptures;
        bool markOnMatch{};
        bool captureOutput{};
        QString highlightMode;
        QString highlightForegroundColor;
        QString highlightBackgroundColor;
        QString titleTemplate;
        QString statusTemplate;
        QString statusIndicatorColor;
        QString statusTextColor;
        bool stopProcessing{};
        QString userVariableName;
        QString userVariableTemplate;
        QList<qint64> starts{}, ends{};
        bool repeat{};
        bool regex{};
        bool event{};
        bool instant{};
        bool instantMatched{};
        bool highlightActivated{};
        bool armed{true};
        quint64 alerts{};
        quint64 skipped{};
        qint64 lastAlert{-1};
        QString lastMatched{};
    };
    [[nodiscard]] bool outputRuleJobGateMatches(const OutputRule &rule) const;
    QList<OutputRule> m_outputRules;
    QVariantList m_capturedOutput;
    QVariantMap m_userVariables;
    QByteArray m_ruleTail;
    QByteArray m_ruleLine;
    bool m_ruleLineOverflowed{};
    qint64 m_ruleBytes{};
    QElapsedTimer m_ruleClock;
    qint64 m_lastRuleNotification{-1};
};
}
