// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "TerminalSession.h"
#include "WorkflowStore.h"
#include <QDateTime>
#include <QUrl>
#include "settings/TerminalSettings.h"

#include <KLocalizedString>
#include <algorithm>
#include <utility>

namespace Kwi
{
namespace
{
QByteArray plainWatchLine(const QByteArray &line)
{
    enum class State { Text, Escape, Csi, Osc, OscEscape, String, StringEscape };
    State state=State::Text;
    QByteArray visible;
    visible.reserve(line.size());
    for(const char byte:line){
        const auto value=static_cast<unsigned char>(byte);
        switch(state){
        case State::Text:
            if(value==0x1b)state=State::Escape;
            else if(value==0x9b)state=State::Csi;
            else if(value==0x9d)state=State::Osc;
            else if(value==0x9c||value==0x90||value==0x98||value==0x9e||value==0x9f){}
            else if((value>=0x20&&value!=0x7f)||value=='\t')visible.append(byte);
            break;
        case State::Escape:
            if(byte=='[')state=State::Csi;
            else if(byte==']')state=State::Osc;
            else if(byte=='P'||byte=='^'||byte=='_')state=State::String;
            else state=State::Text;
            break;
        case State::Csi:
            if(value>=0x40&&value<=0x7e)state=State::Text;
            break;
        case State::Osc:
            if(value==0x07||value==0x9c)state=State::Text;
            else if(value==0x1b)state=State::OscEscape;
            break;
        case State::OscEscape:
            if(byte=='\\')state=State::Text;
            else if(value==0x9c)state=State::Text;
            else if(value!=0x1b)state=State::Osc;
            break;
        case State::String:
            if(value==0x1b)state=State::StringEscape;
            else if(value==0x9c)state=State::Text;
            break;
        case State::StringEscape:
            if(byte=='\\')state=State::Text;
            else if(value==0x9c)state=State::Text;
            else if(value!=0x1b)state=State::String;
            break;
        }
    }
    return visible;
}
}

TerminalSession::TerminalSession(TerminalSettings *settings, TerminalPresets *presets, QObject *parent)
    : Session{parent}
    , m_settings{settings}
    , m_presets{presets}
{
    Q_ASSERT(settings && presets);
    refreshPreset();
    setScrollbackLines(settings->scrollbackLines());
    setSilenceSeconds(settings->silenceSeconds());
    setQuickPasteRate(settings->quickPasteChunkBytes(), settings->quickPasteDelayMs());
    setSlowPasteRate(settings->slowPasteChunkBytes(), settings->slowPasteDelayMs());
    Session::setSixelScrollsRight(settings->sixelScrollsRight());

    connect(settings, &TerminalSettings::scrollbackLinesChanged, this, [this] {
        setScrollbackLines(m_settings->scrollbackLines());
    });
    connect(settings, &TerminalSettings::sixelScrollsRightChanged, this, [this] {
        Session::setSixelScrollsRight(m_settings->sixelScrollsRight());
    });
    connect(settings, &TerminalSettings::silenceSecondsChanged, this, [this] {
        setSilenceSeconds(m_settings->silenceSeconds());
    });
    connect(settings, &TerminalPreferences::quickPasteChunkBytesChanged, this, [this] {
        setQuickPasteRate(m_settings->quickPasteChunkBytes(), m_settings->quickPasteDelayMs());
    });
    connect(settings, &TerminalPreferences::quickPasteDelayMsChanged, this, [this] {
        setQuickPasteRate(m_settings->quickPasteChunkBytes(), m_settings->quickPasteDelayMs());
    });
    connect(settings, &TerminalPreferences::slowPasteChunkBytesChanged, this, [this] {
        setSlowPasteRate(m_settings->slowPasteChunkBytes(), m_settings->slowPasteDelayMs());
    });
    connect(settings, &TerminalPreferences::slowPasteDelayMsChanged, this, [this] {
        setSlowPasteRate(m_settings->slowPasteChunkBytes(), m_settings->slowPasteDelayMs());
    });
    connect(settings, &TerminalSettings::titleFormatChanged, this, &TerminalSession::updateTitleFormat);
    connect(settings, &TerminalSettings::remoteTitleFormatChanged, this, &TerminalSession::updateTitleFormat);
    connect(settings, &TerminalSettings::activeColorSchemeChanged, this, [this] {
        if (!m_preset.lightColorScheme.isEmpty() || !m_preset.darkColorScheme.isEmpty()) Q_EMIT currentPresetChanged();
    });
    const auto updateScreenTitleMode = [this] {
        using Mode = SessionTitleFormatter::ScreenTitleMode;
        switch (m_settings->screenTitleMode()) {
        case TerminalSettings::PreferScreenSession:
            m_titleFormatter.setScreenTitleMode(Mode::PreferSession);
            break;
        case TerminalSettings::ShowScreenAndApplication:
            m_titleFormatter.setScreenTitleMode(Mode::ShowBoth);
            break;
        default:
            m_titleFormatter.setScreenTitleMode(Mode::FollowApplication);
            break;
        }
    };
    connect(settings, &TerminalSettings::screenTitleModeChanged, this, updateScreenTitleMode);
    updateScreenTitleMode();
    connect(presets, &TerminalPresets::changed, this, &TerminalSession::refreshPreset);
    connect(this, &Session::sshInfoChanged, this, &TerminalSession::updateTitleFormat);
    connect(this, &Session::exitStatusChanged, this, &TerminalSession::iconNameChanged);
    connect(this, &Session::progressChanged, this, &TerminalSession::iconNameChanged);
    connect(this, &Session::readOnlyChanged, this, &TerminalSession::iconNameChanged);
    connect(this, &Session::monitoringChanged, this, &TerminalSession::iconNameChanged);
    connect(this, &Session::monitoringChanged, this, [this] {
        if ((m_activityOnce && !monitorActivity()) || (m_silenceOnce && !monitorSilence())) {
            m_activityOnce &= monitorActivity();
            m_silenceOnce &= monitorSilence();
            Q_EMIT onceChanged();
        }
    });
    connect(this, &Session::activityDetected, this, [this] {
        if (m_activityOnce) {
            setActivityOnce(false);
            setAttention(true);
        }
    });
    connect(this, &Session::silenceDetected, this, [this] {
        if (m_silenceOnce) {
            setSilenceOnce(false);
            setAttention(true);
        }
    });
    connect(this,&Session::bell,this,[this]{matchEventOutputRules(QStringLiteral("bell"));});
    connect(this,&Session::workingDirectoryChanged,this,[this](const QString &directory){
        matchEventOutputRules(QStringLiteral("directory-changed"),directory,-1,{directory});
    });
    m_observedForegroundJobId=foregroundCommandId();
    m_observedForegroundJob=foregroundCommandName();
    m_observedTerminalUser=localUserName();
    m_observedTerminalHost=localHostName();
    m_foregroundJobWatchTimer.setInterval(250);
    m_foregroundJobWatchTimer.setTimerType(Qt::CoarseTimer);
    connect(&m_foregroundJobWatchTimer,&QTimer::timeout,this,[this]{refreshProcessInfo();});
    connect(this,&Session::foregroundCommandChanged,this,[this]{
        const qint64 currentId=foregroundCommandId();
        const QString current=foregroundCommandName();
        if(currentId==m_observedForegroundJobId&&current==m_observedForegroundJob)return;
        const qint64 previousId=m_observedForegroundJobId;
        const QString previous=m_observedForegroundJob;
        m_observedForegroundJobId=currentId;
        m_observedForegroundJob=current;
        if(m_foregroundJobBaselinePending)return;
        if(privatePane()||state()!=State::Running)return;
        if(previousId>0&&!previous.isEmpty())matchEventOutputRules(QStringLiteral("job-ended"),previous,-1,{previous});
        if(currentId>0&&!current.isEmpty())matchEventOutputRules(QStringLiteral("job-started"),current,-1,{current});
    });
    connect(this,&Session::terminalNotificationReceived,this,[this](const QString &title,const QString &body){
        const QString message=title.isEmpty()?body:title+QLatin1Char('\n')+body;
        matchEventOutputRules(QStringLiteral("notification-posted"),message,-1,{title,body});
    });
    m_progressWasVisible=progressState()!=ProgressState::None;
    connect(this,&Session::progressChanged,this,[this]{
        const bool visible=progressState()!=ProgressState::None;
        if(visible==m_progressWasVisible)return;
        m_progressWasVisible=visible;
        const auto value=visible?QStringLiteral("appeared"):QStringLiteral("disappeared");
        matchEventOutputRules(QStringLiteral("progress-changed"),value,-1,{value});
    });
    m_outputIdleClock.start();
    m_idleEventWatchTimer.setInterval(1000);
    connect(&m_idleEventWatchTimer,&QTimer::timeout,this,[this]{
        if(privatePane()||state()!=State::Running){
            m_idleEventWatchTimer.stop();
            return;
        }
        const int idleSeconds=int(qMin<qint64>(m_outputIdleClock.elapsed()/1000,86400));
        matchEventOutputRules(QStringLiteral("idle"),{},idleSeconds,{QString::number(idleSeconds)});
    });
    m_longRunningCommandWatchTimer.setInterval(1000);
    connect(&m_longRunningCommandWatchTimer,&QTimer::timeout,this,[this]{
        if(!m_activeCommandClock.isValid()||privatePane()||!commandTracking()||state()!=State::Running){
            m_longRunningCommandWatchTimer.stop();
            return;
        }
        const int elapsedSeconds=int(qMin<qint64>(m_activeCommandClock.elapsed()/1000,86400));
        QString command;
        const bool capturesRequested=std::any_of(m_outputRules.cbegin(),m_outputRules.cend(),[](const OutputRule &rule){
            return rule.event&&rule.armed&&rule.eventType==QStringLiteral("long-running-command")
                &&(!rule.notificationTemplate.isEmpty()||!rule.sendTextTemplate.isEmpty());
        });
        if(capturesRequested){
            const auto entries=m_commands.entries();
            if(!entries.isEmpty()){
                const auto latest=entries.first().toMap();
                if(latest.value(QStringLiteral("commandCaptured")).toBool())
                    command=latest.value(QStringLiteral("command")).toString();
            }
        }
        matchEventOutputRules(QStringLiteral("long-running-command"),{},elapsedSeconds,
            capturesRequested?QStringList{command,QString::number(elapsedSeconds)}:QStringList{});
    });
    connect(this, &TerminalSession::attentionChanged, this, &TerminalSession::iconNameChanged);
    connect(&m_titleFormatter, &SessionTitleFormatter::textChanged, this, [this] {
        if (!m_outputWatchTitle && m_customTitle.isEmpty() && (!m_pendingTitle || hasApplicationTitle())) {
            m_pendingTitle.reset();
            Q_EMIT titleChanged();
        }
    });
    connect(this, &Session::outputReceived, this, &TerminalSession::finishPendingTitle);
    connect(this,&Session::programMarkRequested,this,[this]{
        if(!m_programMarksEnabled||privatePane()||alternateScreen()||!terminal())return;
        addGeneratedProgramMark(i18n("Application bookmark %1",++m_programMarkSequence));
    });
    connect(this, &Session::stateChanged, this, [this] {
        if (isFinished()) {
            finishPendingTitle();
        }
    });

    connect(this, &Session::outputChunkReceived, this, [this](const QByteArray &bytes) {
        const bool watchesActivityAfterIdle=std::any_of(m_outputRules.cbegin(),m_outputRules.cend(),[](const OutputRule &rule){
            return rule.event&&rule.eventType==QStringLiteral("activity-after-idle")&&rule.armed;
        });
        const int idleSeconds=m_outputIdleClock.isValid()?int(qMin<qint64>(m_outputIdleClock.elapsed()/1000,86400)):0;
        if(watchesActivityAfterIdle)matchEventOutputRules(QStringLiteral("activity-after-idle"),{},idleSeconds);
        m_outputIdleClock.restart();
        if(m_recording&&!m_recordingPaused){
            const int segment=m_recording->segment();
            if(!m_recording->append(bytes))finishRecording(true);
            else if(m_recording->segment()!=segment){
                m_recordingStatus=m_recording->wallClock()
                    ? i18n("Timestamped output capture · segment %1 of up to %2.",m_recording->segment(),m_recording->segmentLimit())
                    : i18n("Visual recording · segment %1 of up to %2.",m_recording->segment(),m_recording->segmentLimit());
                Q_EMIT recordingChanged();
            }
        }
        matchOutputRules(bytes);
        matchOscEvents(bytes);
        if (!privatePane() && commandTracking()) {
            const auto before = m_commands.entries();
            const QString previousLatestId = before.isEmpty() ? QString{} : before.first().toMap().value(QStringLiteral("id")).toString();
            bool failed = false, promptDetected=false, commandStarted=false;
            const bool changed = m_commands.feed(bytes, gridSize(), failed,&promptDetected,&commandStarted);
            if(promptDetected)matchEventOutputRules(QStringLiteral("prompt-detected"));
            if(commandStarted){
                m_activeCommandClock.start();
                updateLongRunningCommandWatchTimer();
                updateIdleEventWatchTimer();
                matchEventOutputRules(QStringLiteral("command-started"));
            }
            if (changed) {
                const auto after=m_commands.entries();
                for(const auto &entry:after){
                    const auto result=entry.toMap();
                    if(result.value(QStringLiteral("running")).toBool())continue;
                    const auto previous=std::ranges::find_if(before,[&](const QVariant &item){
                        return item.toMap().value(QStringLiteral("id")).toString()==result.value(QStringLiteral("id")).toString();
                    });
                    if(previous==before.cend()||previous->toMap().value(QStringLiteral("running")).toBool())
                    {
                        const int exitStatus=result.value(QStringLiteral("status")).toInt();
                        matchEventOutputRules(QStringLiteral("command-finished"),{},exitStatus,
                            {exitStatus<0?QStringLiteral("unknown"):QString::number(exitStatus)});
                    }
                }
                const bool stillRunning=std::any_of(after.cbegin(),after.cend(),[](const QVariant &entry){
                    return entry.toMap().value(QStringLiteral("running")).toBool();
                });
                if(!stillRunning){
                    m_activeCommandClock.invalidate();
                    updateLongRunningCommandWatchTimer();
                    updateIdleEventWatchTimer();
                }
                updateCommandCompletionWatch(previousLatestId);
            }
            if (failed && m_commandFailureWatch) {
                m_commandFailureWatch = false;
                setAttention(true);
                const auto title = i18n("Watched shell command failed");
                const auto body = i18n("The shell reported a nonzero command result. Open the Command Timeline to review it.");
                Q_EMIT notificationRequested(title, body);
                Q_EMIT attentionNotificationRequested(QStringLiteral("command-failure"), title, body);
                Q_EMIT iconNameChanged();
            }
            if (changed || failed) Q_EMIT commandTimelineChanged();
        }
    });
    connect(this, &Session::gridSizeChanged, this, [this] {
        if (m_recording && !m_recordingPaused) {
            const int segment=m_recording->segment();
            if(!m_recording->resize(gridSize()))finishRecording(true);
            else if(m_recording->segment()!=segment){
                m_recordingStatus=m_recording->wallClock()
                    ? i18n("Timestamped output capture · segment %1 of up to %2.",m_recording->segment(),m_recording->segmentLimit())
                    : i18n("Visual recording · segment %1 of up to %2.",m_recording->segment(),m_recording->segmentLimit());
                Q_EMIT recordingChanged();
            }
        }
    });
    connect(this, &Session::stateChanged, this, [this] {
        if(state()==State::Running)m_outputIdleClock.restart();
        if(state()==State::Exited||state()==State::Failed){
            matchEventOutputRules(QStringLiteral("session-ended"));
            clearOutputWatchUserVariables();
        }
        if (state() != State::Running && commandTracking()) stopCommandTracking();
        if (state() != State::Running && m_recording) {
            finishRecording(false);
        }
        if (state() == State::Closing) {
            setExitWatch(0);
        }
        if (state() != State::Running && hasArmedOutputRule()) {
            resetOscEventSequence();
            for (auto &rule : m_outputRules) {
                if(state()==State::Closing&&rule.event&&rule.eventType==QStringLiteral("session-ended"))continue;
                rule.armed = false;
            }
            resetWatchProgress();
            Q_EMIT outputRulesChanged();
            Q_EMIT iconNameChanged();
        }
        updateIdleEventWatchTimer();
        updateForegroundJobWatchTimer();
    });

    connect(this, &Session::historyDiscarded, this, &TerminalSession::clearCommandTimeline);
    connect(this, &Session::exited, this, [this](int code) {
        const int watch = m_exitWatch;
        setExitWatch(0);
        if (!privatePane() && (watch == 1 || (watch == 2 && code == 0 && state() != State::Failed)
                             || (watch == 3 && (code != 0 || state() == State::Failed)))) {
            // This connection runs before TabModel's auto-close handler.
            setHoldOpen(true);
            setAttention(true);
            const auto title = i18n("Watched process finished");
            const auto body = i18n("Process exited with status %1. Its pane is retained for review.", code);
            Q_EMIT notificationRequested(title, body);
            Q_EMIT attentionNotificationRequested(QStringLiteral("process-exit"), title, body);
        }
    });
    m_reconnectTimer.setSingleShot(true);
    connect(&m_reconnectTimer,&QTimer::timeout,this,[this]{
        if(!m_reconnectLaunch||privatePane()||state()!=State::Exited)return;
        m_reconnectStatus=i18n("Opening a fresh SSH shell; earlier commands are not replayed.");
        Q_EMIT reconnectChanged();
        const auto recipe=*m_reconnectLaunch;
        if(!start(recipe))cancelReconnect();
    });
    connect(this,&Session::stateChanged,this,[this]{
        if(!m_reconnectLaunch)return;
        if(state()==State::Running){
            m_reconnectAge.start();
            m_reconnectStatus=i18n("SSH reconnect armed (%1 attempts left).",3-m_reconnectAttempts);
            Q_EMIT reconnectChanged();
        }else if(state()==State::Closing)cancelReconnect();
    });
    connect(this,&TerminalSession::privatePaneChanged,this,[this]{if(privatePane())cancelReconnect();});
    connect(this,&Session::exited,this,[this](int code){
        if(!m_reconnectLaunch)return;
        if(privatePane()||state()!=State::Exited||code!=255||m_reconnectAttempts>=3
            ||(m_reconnectAttempts==0&&(!m_reconnectAge.isValid()||m_reconnectAge.elapsed()<10000))){
            cancelReconnect();return;
        }
        const int delay=2<<m_reconnectAttempts++;
        m_reconnectStatus=i18n("SSH exited with connection/error status 255. Fresh shell in %1 seconds (%2 of 3); cancel to keep the pane idle.",delay,m_reconnectAttempts);
        m_reconnectTimer.start(delay*1000);Q_EMIT reconnectChanged();
    });
    updateTitleFormat();
    m_titleFormatter.setSession(this);
}

void TerminalSession::setSshReconnect(const TerminalLaunch &launch)
{
    if(isActive()||privatePane())return;
    m_reconnectLaunch=launch;m_reconnectAttempts=0;
    m_reconnectStatus=i18n("SSH reconnect armed; a fresh shell may open after interruption.");
    Q_EMIT reconnectChanged();
}
void TerminalSession::cancelReconnect()
{
    if(!m_reconnectLaunch&&!m_reconnectTimer.isActive())return;
    m_reconnectTimer.stop();m_reconnectLaunch.reset();m_reconnectStatus.clear();Q_EMIT reconnectChanged();
}
TerminalSession::~TerminalSession()
{
    if (m_recording) {
        (void)m_recording->finish();
    }
}

bool TerminalSession::startCommandTracking(bool captureOutput, bool captureCommandText)
{
    if (privatePane() || state() != State::Running || commandTracking()) return false;
    m_commands.start(captureOutput, captureCommandText);
    Q_EMIT commandTimelineChanged();
    Q_EMIT iconNameChanged();
    return true;
}
void TerminalSession::stopCommandTracking()
{
    m_commands.stop();
    m_activeCommandClock.invalidate();
    updateLongRunningCommandWatchTimer();
    updateIdleEventWatchTimer();
    m_commandFailureWatch = false;
    m_commandCompletionWatch = false;
    m_commandCompletionWatchId.clear();
    bool disarmedEventWatches=false;
    for(auto &rule:m_outputRules){
        if(rule.event&&(rule.eventType==QStringLiteral("command-finished")||rule.eventType==QStringLiteral("prompt-detected")
                        ||rule.eventType==QStringLiteral("command-started")||rule.eventType==QStringLiteral("long-running-command"))&&rule.armed){
            rule.armed=false;
            disarmedEventWatches=true;
        }
    }
    if(disarmedEventWatches)Q_EMIT outputRulesChanged();
    Q_EMIT commandTimelineChanged();
    Q_EMIT iconNameChanged();
}
void TerminalSession::clearCommandTimeline()
{
    m_commands.clear();
    m_activeCommandClock.invalidate();
    updateLongRunningCommandWatchTimer();
    updateIdleEventWatchTimer();
    m_commandCompletionWatch = false;
    m_commandCompletionWatchId.clear();
    Q_EMIT commandTimelineChanged();
}
void TerminalSession::setCommandFailureWatch(bool watch)
{
    watch = watch && !privatePane() && commandTracking();
    if (m_commandFailureWatch == watch) return;
    m_commandFailureWatch = watch;
    Q_EMIT commandTimelineChanged();
    Q_EMIT iconNameChanged();
}
void TerminalSession::setCommandCompletionWatch(bool watch)
{
    watch = watch && !privatePane() && commandTracking();
    if (m_commandCompletionWatch == watch) return;
    m_commandCompletionWatch = watch;
    m_commandCompletionWatchId.clear();
    if (watch) {
        const auto entries = m_commands.entries();
        if (!entries.isEmpty()) {
            const auto current = entries.first().toMap();
            if (current.value(QStringLiteral("running")).toBool())
                m_commandCompletionWatchId = current.value(QStringLiteral("id")).toString();
        }
    }
    Q_EMIT commandTimelineChanged();
    Q_EMIT iconNameChanged();
}
void TerminalSession::updateCommandCompletionWatch(const QString &previousLatestId)
{
    if (!m_commandCompletionWatch || privatePane()) return;
    const auto entries = m_commands.entries();
    if (entries.isEmpty()) return;
    const auto latest = entries.first().toMap();
    const QString latestId = latest.value(QStringLiteral("id")).toString();
    if (m_commandCompletionWatchId.isEmpty()) {
        if (latestId.isEmpty() || latestId == previousLatestId) return;
        m_commandCompletionWatchId = latestId;
    }
    const auto watched = std::ranges::find_if(entries, [this](const QVariant &entry) {
        return entry.toMap().value(QStringLiteral("id")).toString() == m_commandCompletionWatchId;
    });
    if (watched == entries.cend() || watched->toMap().value(QStringLiteral("running")).toBool()) return;

    const int status = watched->toMap().value(QStringLiteral("status")).toInt();
    m_commandCompletionWatch = false;
    m_commandCompletionWatchId.clear();
    const auto title = i18n("Watched shell command finished");
    const auto body = status >= 0 ? i18n("The shell returned to its prompt after reporting exit status %1.", status)
                                  : i18n("The shell returned to its prompt; its exit status is unknown.");
    setAttention(true);
    Q_EMIT notificationRequested(title, body);
    Q_EMIT attentionNotificationRequested(QStringLiteral("command-complete"), title, body);
    Q_EMIT commandTimelineChanged();
    Q_EMIT iconNameChanged();
}
QVariantList TerminalSession::commandResults() const
{
    return privatePane() ? QVariantList{} : m_commands.entries();
}
QVariantMap TerminalSession::commandResultPreview(const QString &id) const
{
    return privatePane() ? QVariantMap{{QStringLiteral("ok"), false}} : m_commands.preview(id);
}
bool TerminalSession::renameCommandResult(const QString &id, const QString &label)
{
    if (privatePane() || !m_commands.rename(id, label)) return false;
    Q_EMIT commandTimelineChanged();
    return true;
}
bool TerminalSession::removeCommandResult(const QString &id)
{
    if (privatePane() || !m_commands.remove(id)) return false;
    Q_EMIT commandTimelineChanged();
    return true;
}

bool TerminalSession::startRecording(int segments)
{
    return segments>=1&&segments<=RecordingStore::MaxSegments&&beginRecording(false,segments);
}
bool TerminalSession::startTimestampedLog(bool confirmed) { return confirmed && beginRecording(true); }
bool TerminalSession::startRotatingLog(int segments,bool confirmed) { return confirmed&&segments>=2&&segments<=RecordingStore::MaxSegments&&beginRecording(true,segments); }
bool TerminalSession::beginRecording(bool wallClock,int segments)
{
    if (m_recording || privatePane() || state() != State::Running) {
        return false;
    }
    auto writer = std::make_unique<RecordingStore::Writer>();
    if (!writer->start(gridSize(),wallClock,segments)) {
        m_recordingStatus = i18n("Recording unavailable: check local storage and recording limits.");
        Q_EMIT recordingChanged();
        return false;
    }
    m_recording = std::move(writer);
    m_recordingPaused = false;
    setOutputBatchingEnabled(false);
    m_recordingStatus = segments>1
        ? wallClock ? i18n("Capturing timestamped output · up to %1 segments.",segments)
                    : i18n("Capturing visual recording · up to %1 segments.",segments)
        : wallClock ? i18n("Capturing output with UTC receipt timestamps.")
                    : i18n("Recording incoming terminal output.");
    Q_EMIT recordingChanged();
    Q_EMIT iconNameChanged();
    return true;
}

void TerminalSession::pauseRecording(bool pause)
{
    if (!m_recording || m_recordingPaused == pause) {
        return;
    }
    if (!pause && !m_recording->resume(gridSize())) {
        finishRecording(true);
        return;
    }
    m_recordingPaused = pause;
    setOutputBatchingEnabled(pause);
    m_recordingStatus = pause ? i18n("Recording paused; new output is not captured.")
        : m_recording->segmentLimit()>1
            ? m_recording->wallClock() ? i18n("Timestamped output capture · segment %1 of up to %2.",m_recording->segment(),m_recording->segmentLimit())
                                       : i18n("Visual recording · segment %1 of up to %2.",m_recording->segment(),m_recording->segmentLimit())
            : m_recording->wallClock() ? i18n("Capturing output with UTC receipt timestamps.")
                                       : i18n("Recording incoming terminal output.");
    Q_EMIT recordingChanged();
    Q_EMIT iconNameChanged();
}

void TerminalSession::finishRecording(bool limited)
{
    if (!m_recording) {
        return;
    }
    const bool saved = m_recording->finish();
    const int segments=m_recording->savedSegments();
    m_recording.reset();
    m_recordingPaused = false;
    setOutputBatchingEnabled(true);
    m_recordingStatus = saved ? (limited ? i18n("Recording stopped at its limit; captured output saved.") : i18n("Recording saved locally."))
                              : segments>0 ? i18n("Capture stopped. %1 earlier segments saved; the final segment could not be saved or allocated.",segments) : i18n("Recording could not be saved.");
    Q_EMIT recordingChanged();
    Q_EMIT iconNameChanged();
}

void TerminalSession::stopRecording()
{
    finishRecording(false);
}

void TerminalSession::setExitWatch(int mode)
{
    if (mode < 0 || mode > 3 || (mode != 0 && (privatePane() || state() != State::Running))) {
        return;
    }
    if (m_exitWatch != mode) {
        m_exitWatch = mode;
        Q_EMIT exitWatchChanged();
        Q_EMIT iconNameChanged();
    }
}

QVariantList TerminalSession::outputWatchRecipes() const
{
    return privatePane() ? QVariantList{} : WorkflowStore::outputWatchRecipes();
}

bool TerminalSession::saveOutputWatchRecipe(const QString &name, const QString &phrase, bool repeat, const QString &revision)
{
    return !privatePane() && WorkflowStore::saveOutputWatchRecipe(name, phrase, repeat, revision);
}

bool TerminalSession::saveRegexWatchRecipe(const QString &name,const QString &pattern,bool repeat,bool instant,const QString &revision)
{
    return saveRegexWatchRecipeWithJobFilter(name,pattern,repeat,instant,revision,{});
}

bool TerminalSession::saveEventWatchRecipe(const QString &name,const QString &eventType,const QString &filter,bool repeat,const QString &revision)
{
    return saveEventWatchRecipeWithJobFilter(name,eventType,filter,repeat,revision,{},{});
}

bool TerminalSession::saveRegexWatchRecipeWithJobFilter(const QString &name,const QString &pattern,bool repeat,
    bool instant,const QString &revision,const QString &jobFilter,bool captureOutput,bool markOnMatch,
    const QString &sendTextTemplate,const QString &highlightMode,const QString &highlightForegroundColor,
    const QString &highlightBackgroundColor,const QString &titleTemplate,const QString &statusTemplate,
    const QString &statusIndicatorColor,const QString &statusTextColor,bool stopProcessing,
    const QString &userVariableName,const QString &userVariableTemplate)
{
    return !privatePane()&&WorkflowStore::saveRegexWatchRecipe(name,pattern,repeat,instant,revision,jobFilter,
        captureOutput,markOnMatch,sendTextTemplate,highlightMode,highlightForegroundColor,highlightBackgroundColor,
        titleTemplate,statusTemplate,statusIndicatorColor,statusTextColor,stopProcessing,userVariableName,userVariableTemplate);
}

bool TerminalSession::saveEventWatchRecipeWithJobFilter(const QString &name,const QString &eventType,
    const QString &filter,bool repeat,const QString &revision,const QString &jobFilter,
    const QString &notificationTemplate,bool markOnMatch,const QString &sendTextTemplate,const QString &titleTemplate,
    const QString &statusTemplate,const QString &statusIndicatorColor,const QString &statusTextColor,bool stopProcessing,
    const QString &userVariableName,const QString &userVariableTemplate)
{
    return !privatePane()&&WorkflowStore::saveEventWatchRecipe(name,eventType,filter,repeat,revision,
        jobFilter,notificationTemplate,markOnMatch,sendTextTemplate,titleTemplate,statusTemplate,statusIndicatorColor,statusTextColor,
        stopProcessing,userVariableName,userVariableTemplate);
}

bool TerminalSession::removeOutputWatchRecipe(const QString &name, const QString &revision)
{
    return !privatePane() && WorkflowStore::removeOutputWatchRecipe(name, revision);
}

bool TerminalSession::saveComposedOutputWatchRecipe(const QString &name,const QStringList &terms,const QString &mode,bool repeat,const QString &revision)
{
    return saveComposedOutputWatchRecipeWithJobFilter(name,terms,mode,repeat,revision,{});
}

bool TerminalSession::saveComposedOutputWatchRecipeWithJobFilter(const QString &name,const QStringList &terms,
    const QString &mode,bool repeat,const QString &revision,const QString &jobFilter)
{
    return !privatePane()&&WorkflowStore::saveComposedWatchRecipe(name,terms,mode,repeat,revision,jobFilter);
}
namespace {
constexpr qint64 WatchWindow=4096;
constexpr qsizetype MaxRegexWatchLine=4096;
constexpr int MaxRegexWatchLinesPerFeed=64;
QRegularExpression regexWatchExpression(const QString &pattern)
{
    return QRegularExpression(QStringLiteral("(*LIMIT_MATCH=25000)(*LIMIT_DEPTH=64)(?:")+pattern+QLatin1Char(')'));
}
bool regexWatchMatches(const QRegularExpression &expression,const QByteArray &line)
{
    return expression.match(QString::fromUtf8(line)).hasMatch();
}
QStringList regexWatchCaptures(const QRegularExpression &expression,const QByteArray &line)
{
    const auto match=expression.match(QString::fromUtf8(line));
    if(!match.hasMatch())return {};
    QStringList captures;
    const int count=qMin(match.lastCapturedIndex(),9);
    captures.reserve(count+1);
    for(int i=0;i<=count;++i)
        captures.append(QString::fromUtf8(plainWatchLine(match.captured(i).toUtf8())));
    return captures;
}
QStringList sanitizedWatchCaptures(const QStringList &captures)
{
    QStringList result;
    result.reserve(qMin(captures.size(),10));
    for(qsizetype index=0;index<captures.size()&&index<10;++index){
        const auto plain=plainWatchLine(captures[index].toUtf8());
        result.append(QString::fromUtf8(plain.left(1024)));
    }
    return result;
}
QString expandWatchSendTextTemplate(const QString &source,const QStringList &captures,bool eventValues=false)
{
    static const QRegularExpression placeholder(QStringLiteral("\\{([0-9])\\}"));
    QString result;
    result.reserve(qMin(source.size(),2048));
    qsizetype position=0;
    auto matches=placeholder.globalMatch(source);
    const auto appendBounded=[&result](const QString &value){
        for(const QChar character:value){
            if(result.size()>=2048)break;
            if(character.category()!=QChar::Other_Control)result.append(character);
        }
    };
    while(matches.hasNext()&&result.size()<2048){
        const auto match=matches.next();
        appendBounded(source.sliced(position,match.capturedStart()-position));
        const int placeholderIndex=match.captured(1).toInt();
        const int index=eventValues?placeholderIndex-1:placeholderIndex;
        if(index>=0&&index<captures.size())appendBounded(captures[index]);
        position=match.capturedEnd();
    }
    if(result.size()<2048)appendBounded(source.sliced(position));
    return result;
}
QString expandWatchNotificationTemplate(const QString &source,const QStringList &captures)
{
    if(source.isEmpty())return {};
    static const QRegularExpression placeholder(QStringLiteral("\\{([1-9])\\}"));
    QString result;
    qsizetype position=0;
    auto matches=placeholder.globalMatch(source);
    while(matches.hasNext()&&result.size()<512){
        const auto match=matches.next();
        result.append(source.sliced(position,match.capturedStart()-position));
        const int index=match.captured(1).toInt()-1;
        if(index>=0&&index<captures.size()){
            const QString value=captures[index];
            for(const QChar c:value){
                if(result.size()>=512)break;
                if(c==u'\r'||c==u'\n'||c==u'\t')result.append(u' ');
                else if(c.category()!=QChar::Other_Control)result.append(c);
            }
        }
        position=match.capturedEnd();
    }
    const qsizetype remaining=qMax(qsizetype(0),source.size()-position);
    if(result.size()<512)result.append(source.sliced(position,qMin(remaining,512-result.size())));
    return result.left(512).trimmed();
}
bool validBase64VariableValue(QByteArrayView value)
{
    int padding=0;
    bool sawPadding=false;
    for(const char c:value){
        if(c=='='){
            sawPadding=true;
            if(++padding>2)return false;
        }else{
            if(sawPadding||!((c>='A'&&c<='Z')||(c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='+'||c=='/'))return false;
        }
    }
    if(value.isEmpty())return true;
    const auto remainder=value.size()%4;
    return padding>0?remainder==0:(remainder==0||remainder==2||remainder==3);
}
bool eventWatchMatches(const QString &eventType,const QString &filter,const QRegularExpression &expression,
    const QString &value,int status)
{
    if(eventType==QStringLiteral("bell"))return true;
    if(eventType==QStringLiteral("prompt-detected"))return true;
    if(eventType==QStringLiteral("command-started"))return true;
    if(eventType==QStringLiteral("session-ended"))return true;
    if(eventType==QStringLiteral("long-running-command")){
        bool ok=false;
        const int threshold=filter.toInt(&ok);
        return ok&&status>=threshold;
    }
    if(eventType==QStringLiteral("idle")||eventType==QStringLiteral("activity-after-idle")){
        bool ok=false;
        const int threshold=filter.toInt(&ok);
        return ok&&status>=threshold;
    }
    if(eventType==QStringLiteral("progress-changed"))
        return filter==QStringLiteral("either")||filter==value;
    if(eventType==QStringLiteral("job-started")||eventType==QStringLiteral("job-ended"))
        return QString::compare(filter,value,Qt::CaseInsensitive)==0;
    if(eventType==QStringLiteral("variable-changed"))return filter==value;
    if(eventType==QStringLiteral("host-changed")||eventType==QStringLiteral("user-changed")){
        if(value.toUtf8().size()>256)return false;
        return filter.isEmpty()||regexWatchMatches(expression,value.toUtf8());
    }
    if(eventType==QStringLiteral("notification-posted")){
        if(value.toUtf8().size()>4096)return false;
        return filter.isEmpty()||regexWatchMatches(expression,value.toUtf8());
    }
    if(eventType==QStringLiteral("custom-osc-sequence"))
        return value.toUtf8().size()<=256&&(filter.isEmpty()||regexWatchMatches(expression,value.toUtf8()));
    if(eventType==QStringLiteral("custom-escape-sequence"))
        return value.toUtf8().size()<=256&&(filter.isEmpty()||regexWatchMatches(expression,value.toUtf8()));
    if(eventType==QStringLiteral("directory-changed")){
        if(value.toUtf8().size()>4096)return false;
        return filter.isEmpty()||regexWatchMatches(expression,value.toUtf8());
    }
    if(eventType!=QStringLiteral("command-finished"))return false;
    if(filter==QStringLiteral("any"))return true;
    if(filter==QStringLiteral("success"))return status==0;
    if(filter==QStringLiteral("failure"))return status>0;
    bool ok=false;
    const int expected=filter.toInt(&ok);
    return ok&&status==expected;
}
bool matchConditions(const QList<QByteArray> &terms,const QString &mode,QList<qint64> &starts,QList<qint64> &ends,
    const QByteArray &data,qsizetype overlap,qint64 base)
{
    if(terms.isEmpty())return false;
    QList<qsizetype> next;
    for(const auto &term:terms)next.append(data.indexOf(term,qMax(qsizetype(0),overlap-term.size()+1)));
    // Merge occurrence streams in terminal byte order. Only offsets, not
    // matched text, are retained for compound conditions across feeds.
    for(;;){
        int found=-1;
        qsizetype end=data.size()+1;
        for(int i=0;i<next.size();++i)if(next[i]>=0 && next[i]+terms[i].size()<end){
            found=i;end=next[i]+terms[i].size();
        }
        if(found<0)return false;
        const qint64 start=base+next[found], stop=base+end;
        next[found]=data.indexOf(terms[found],next[found]+1);
        if(mode==QStringLiteral("any"))return true;
        if(mode==QStringLiteral("all")){
            starts[found]=start;ends[found]=stop;
            bool complete=true;
            for(int i=0;i<terms.size();++i)if(starts[i]<0 || stop-starts[i]>WatchWindow){complete=false;break;}
            if(complete)return true;
        }else{
            if(found==0){starts[0]=start;ends[0]=stop;}
            else if(starts[found-1]>=0 && ends[found-1]<=start && stop-starts[found-1]<=WatchWindow){
                starts[found]=starts[found-1];ends[found]=stop;
                if(found==terms.size()-1)return true;
            }
            if(terms.size()==1)return true;
        }
    }
}
QList<QByteArray> watchBytes(const QStringList &terms)
{
    QList<QByteArray> result;
    for(const auto &term:terms)result.append(term.toUtf8());
    return result;
}
}
bool TerminalSession::hasArmedOutputRule() const
{
    for (const auto &rule : m_outputRules) {
        if (rule.armed) return true;
    }
    return false;
}

QVariantList TerminalSession::outputRules() const
{
    if (privatePane()) return {};
    QVariantList result;
    for (const auto &rule : m_outputRules) {
        QStringList terms;
        for(const auto &term:rule.terms)terms.append(QString::fromUtf8(term));
        if(rule.regex)terms={rule.pattern};
        result.append(QVariantMap{{QStringLiteral("id"), rule.id}, {QStringLiteral("name"), rule.name},
            {QStringLiteral("phrase"), rule.event?rule.eventFilter:rule.regex?rule.pattern:terms.value(0)}, {QStringLiteral("terms"),terms},
            {QStringLiteral("matchType"),rule.event?QStringLiteral("event"):rule.regex?QStringLiteral("regex"):QStringLiteral("literal")},
            {QStringLiteral("eventType"),rule.eventType},{QStringLiteral("filter"),rule.eventFilter},
            {QStringLiteral("jobFilter"),rule.jobFilter},
            {QStringLiteral("notificationTemplate"),rule.notificationTemplate},
            {QStringLiteral("sendTextTemplate"),rule.sendTextTemplate},
            {QStringLiteral("markOnMatch"),rule.markOnMatch},
            {QStringLiteral("captureOutput"),rule.captureOutput},
            {QStringLiteral("highlightMode"),rule.highlightMode},
            {QStringLiteral("highlightForegroundColor"),rule.highlightForegroundColor},
            {QStringLiteral("highlightBackgroundColor"),rule.highlightBackgroundColor},
            {QStringLiteral("titleTemplate"),rule.titleTemplate},
            {QStringLiteral("statusTemplate"),rule.statusTemplate},
            {QStringLiteral("statusIndicatorColor"),rule.statusIndicatorColor},
            {QStringLiteral("statusTextColor"),rule.statusTextColor},
            {QStringLiteral("stopProcessing"),rule.stopProcessing},
            {QStringLiteral("userVariableName"),rule.userVariableName},
            {QStringLiteral("userVariableTemplate"),rule.userVariableTemplate},
            {QStringLiteral("highlightActivated"),rule.highlightActivated},
            {QStringLiteral("lastCaptures"),rule.lastCaptures},
            {QStringLiteral("mode"),rule.mode}, {QStringLiteral("repeat"), rule.repeat},
            {QStringLiteral("instant"),rule.instant},
            {QStringLiteral("armed"), rule.armed}, {QStringLiteral("alerts"), QVariant::fromValue(rule.alerts)},
            {QStringLiteral("skipped"), QVariant::fromValue(rule.skipped)},
            {QStringLiteral("lastMatched"), rule.lastMatched}});
    }
    return result;
}

QVariantList TerminalSession::outputWatchHighlightRules() const
{
    if(privatePane())return {};
    QVariantList result;
    for(const auto &rule:m_outputRules){
        if(!rule.regex||!rule.highlightActivated||rule.highlightMode.isEmpty())continue;
        result.append(QVariantMap{{QStringLiteral("pattern"),rule.pattern},
            {QStringLiteral("mode"),rule.highlightMode},
            {QStringLiteral("foregroundColor"),rule.highlightForegroundColor},
            {QStringLiteral("backgroundColor"),rule.highlightBackgroundColor}});
    }
    return result;
}

bool TerminalSession::testOutputRule(const QString &phrase,const QString &sample) const
{
    return testComposedOutputRule({phrase},QStringLiteral("any"),sample);
}
bool TerminalSession::testComposedOutputRule(const QStringList &terms,const QString &mode,const QString &sample) const
{
    if(privatePane() || !WorkflowStore::validWatchConditions(terms,mode) || sample.size()>4096)return false;
    QList<qint64> starts(terms.size(),-1),ends(terms.size(),-1);
    return matchConditions(watchBytes(terms),mode,starts,ends,sample.toUtf8(),0,0);
}
bool TerminalSession::validRegexOutputPattern(const QString &pattern) const
{
    return !privatePane()&&WorkflowStore::validWatchPattern(pattern);
}
bool TerminalSession::testRegexOutputRule(const QString &pattern,const QString &sample) const
{
    if(privatePane()||!WorkflowStore::validWatchPattern(pattern)||sample.toUtf8().size()>MaxRegexWatchLine)return false;
    const auto expression=regexWatchExpression(pattern);
    const auto lines=sample.toUtf8().split('\n');
    return std::any_of(lines.cbegin(),lines.cend(),[&](const QByteArray &line){return regexWatchMatches(expression,line);});
}
bool TerminalSession::validEventOutputFilter(const QString &eventType,const QString &filter) const
{
    return !privatePane()&&WorkflowStore::validEventWatch(eventType,filter);
}
bool TerminalSession::validOutputWatchJobFilter(const QString &filter) const
{
    return !privatePane()&&WorkflowStore::validWatchJobFilter(filter);
}
bool TerminalSession::validOutputWatchNotificationTemplate(const QString &text) const
{
    return !privatePane()&&WorkflowStore::validWatchNotificationTemplate(text);
}

bool TerminalSession::validOutputWatchSendTextTemplate(const QString &text) const
{
    return !privatePane()&&WorkflowStore::validWatchSendTextTemplate(text);
}
bool TerminalSession::validOutputWatchHighlightMode(const QString &mode) const
{
    return !privatePane()&&WorkflowStore::validWatchHighlightMode(mode);
}
bool TerminalSession::validOutputWatchHighlightColor(const QString &color) const
{
    return !privatePane()&&WorkflowStore::validWatchHighlightColor(color);
}
bool TerminalSession::validOutputWatchTitleTemplate(const QString &text) const
{
    return !privatePane()&&WorkflowStore::validWatchTitleTemplate(text);
}
bool TerminalSession::validOutputWatchStatusColor(const QString &color) const
{
    return !privatePane()&&WorkflowStore::validWatchStatusColor(color);
}
bool TerminalSession::validOutputWatchUserVariableName(const QString &name) const
{
    return !privatePane()&&WorkflowStore::validWatchUserVariableName(name);
}
bool TerminalSession::testEventOutputRule(const QString &eventType,const QString &filter,const QString &sample) const
{
    if(privatePane()||!WorkflowStore::validEventWatch(eventType,filter))return false;
    if(eventType==QStringLiteral("bell")||eventType==QStringLiteral("prompt-detected")
       ||eventType==QStringLiteral("command-started")||eventType==QStringLiteral("session-ended"))return sample.isEmpty();
    if(eventType==QStringLiteral("long-running-command")||eventType==QStringLiteral("idle")
       ||eventType==QStringLiteral("activity-after-idle")){
        bool ok=false;
        const int elapsed=sample.toInt(&ok);
        return ok&&elapsed>=0&&elapsed<=86400&&QString::number(elapsed)==sample
            &&eventWatchMatches(eventType,filter,{},QString{},elapsed);
    }
    if(eventType==QStringLiteral("directory-changed")){
        if(sample.isEmpty()||sample.toUtf8().size()>4096)return false;
        const auto expression=filter.isEmpty()?QRegularExpression{}:regexWatchExpression(filter);
        return eventWatchMatches(eventType,filter,expression,sample,-1);
    }
    if(eventType==QStringLiteral("notification-posted")){
        if(sample.toUtf8().size()>4096)return false;
        const auto expression=filter.isEmpty()?QRegularExpression{}:regexWatchExpression(filter);
        return eventWatchMatches(eventType,filter,expression,sample,-1);
    }
    if(eventType==QStringLiteral("custom-osc-sequence")){
        if(sample.isEmpty()||sample.toUtf8().size()>256)return false;
        const auto expression=filter.isEmpty()?QRegularExpression{}:regexWatchExpression(filter);
        return eventWatchMatches(eventType,filter,expression,sample,-1);
    }
    if(eventType==QStringLiteral("custom-escape-sequence")){
        const qsizetype separator=sample.indexOf(QLatin1Char(':'));
        if(separator<=0||sample.toUtf8().size()>4096)return false;
        const QString identity=sample.first(separator);
        const QString payload=sample.sliced(separator+1);
        if(identity.toUtf8().size()>256||payload.toUtf8().size()>4096
           ||QString::fromUtf8(identity.toUtf8())!=identity||QString::fromUtf8(payload.toUtf8())!=payload
           ||!WorkflowStore::validText(identity)||!WorkflowStore::validText(payload))return false;
        const auto expression=filter.isEmpty()?QRegularExpression{}:regexWatchExpression(filter);
        return eventWatchMatches(eventType,filter,expression,identity,-1);
    }
    if(eventType==QStringLiteral("job-started")||eventType==QStringLiteral("job-ended"))
        return !sample.isEmpty()&&sample.toUtf8().size()<=256&&eventWatchMatches(eventType,filter,{},sample,-1);
    if(eventType==QStringLiteral("variable-changed"))
        return WorkflowStore::validEventWatch(eventType,sample)&&eventWatchMatches(eventType,filter,{},sample,-1);
    if(eventType==QStringLiteral("host-changed")||eventType==QStringLiteral("user-changed")){
        if(sample.isEmpty()||sample.toUtf8().size()>256)return false;
        const auto expression=filter.isEmpty()?QRegularExpression{}:regexWatchExpression(filter);
        return eventWatchMatches(eventType,filter,expression,sample,-1);
    }
    if(eventType==QStringLiteral("progress-changed"))
        return (sample==QStringLiteral("appeared")||sample==QStringLiteral("disappeared"))
            &&eventWatchMatches(eventType,filter,{},sample,-1);
    bool ok=false;
    const int status=sample==QStringLiteral("unknown")?-1:sample.toInt(&ok);
    if(sample==QStringLiteral("unknown"))ok=true;
    if(!ok||status < -1||status>255||(QString::number(status)!=sample&&sample!=QStringLiteral("unknown")))return false;
    return eventWatchMatches(eventType,filter,{},QString{},status);
}
bool TerminalSession::addOutputRule(const QString &name,const QString &phrase,bool repeat)
{
    return addComposedOutputRule(name,{phrase},QStringLiteral("any"),repeat);
}
bool TerminalSession::addRegexOutputRule(const QString &name,const QString &pattern,bool repeat,bool instant)
{
    return addRegexOutputRuleWithJobFilter(name,pattern,repeat,instant,{});
}
bool TerminalSession::addRegexOutputRuleWithJobFilter(const QString &name,const QString &pattern,bool repeat,
    bool instant,const QString &jobFilter,bool captureOutput,bool markOnMatch,const QString &sendTextTemplate,
    const QString &highlightMode,const QString &highlightForegroundColor,const QString &highlightBackgroundColor,
    const QString &titleTemplate,const QString &statusTemplate,const QString &statusIndicatorColor,
    const QString &statusTextColor,bool stopProcessing,const QString &userVariableName,const QString &userVariableTemplate)
{
    if(privatePane()||state()!=State::Running||m_outputRules.size()>=8||!WorkflowStore::validName(name)
       ||!WorkflowStore::validWatchPattern(pattern)||!WorkflowStore::validWatchJobFilter(jobFilter)
       ||!WorkflowStore::validWatchSendTextTemplate(sendTextTemplate)
       ||!WorkflowStore::validWatchHighlightMode(highlightMode)
       ||!WorkflowStore::validWatchHighlightColor(highlightForegroundColor)
       ||!WorkflowStore::validWatchHighlightColor(highlightBackgroundColor)
       ||((!highlightForegroundColor.isEmpty()||!highlightBackgroundColor.isEmpty())&&highlightMode.isEmpty())
       ||(!titleTemplate.isEmpty()&&!WorkflowStore::validWatchTitleTemplate(titleTemplate))
       ||(!statusTemplate.isEmpty()&&!WorkflowStore::validWatchTitleTemplate(statusTemplate))
       ||!WorkflowStore::validWatchStatusColor(statusIndicatorColor)||!WorkflowStore::validWatchStatusColor(statusTextColor)
       ||((!statusIndicatorColor.isEmpty()||!statusTextColor.isEmpty())&&statusTemplate.isEmpty())
       ||(!userVariableName.isEmpty()&&!WorkflowStore::validWatchUserVariableName(userVariableName))
       ||(userVariableName.isEmpty()&&!userVariableTemplate.isEmpty())
       ||!WorkflowStore::validWatchSendTextTemplate(userVariableTemplate))return false;
    auto expression=regexWatchExpression(pattern);
    if(!expression.isValid())return false;
    m_outputRules.append(OutputRule{.id=QUuid::createUuid().toString(QUuid::WithoutBraces),.name=name,
        .terms={},.pattern=pattern,.expression=std::move(expression),.mode=QStringLiteral("any"),
        .eventType={},.eventFilter={},.jobFilter=jobFilter,.notificationTemplate={},.sendTextTemplate=sendTextTemplate,.lastCaptures={},
        .markOnMatch=markOnMatch,.captureOutput=captureOutput,.highlightMode=highlightMode,
        .highlightForegroundColor=highlightForegroundColor.toLower(),.highlightBackgroundColor=highlightBackgroundColor.toLower(),
        .titleTemplate=titleTemplate,
        .statusTemplate=statusTemplate,.statusIndicatorColor=statusIndicatorColor.toLower(),.statusTextColor=statusTextColor.toLower(),
        .stopProcessing=stopProcessing,
        .userVariableName=userVariableName,.userVariableTemplate=userVariableTemplate,
        .repeat=repeat,.regex=true,.instant=instant});
    resetWatchProgress();
    if(!m_ruleClock.isValid())m_ruleClock.start();
    updateForegroundJobWatchTimer();
    Q_EMIT outputRulesChanged();
    Q_EMIT iconNameChanged();
    return true;
}
bool TerminalSession::addEventOutputRule(const QString &name,const QString &eventType,const QString &filter,bool repeat)
{
    return addEventOutputRuleWithJobFilter(name,eventType,filter,repeat,{},{},false);
}
bool TerminalSession::addEventOutputRuleWithJobFilter(const QString &name,const QString &eventType,const QString &filter,
    bool repeat,const QString &jobFilter,const QString &notificationTemplate,bool markOnMatch,
    const QString &sendTextTemplate,const QString &titleTemplate,const QString &statusTemplate,
    const QString &statusIndicatorColor,const QString &statusTextColor,bool stopProcessing,
    const QString &userVariableName,const QString &userVariableTemplate)
{
    if(privatePane()||state()!=State::Running||m_outputRules.size()>=8||!WorkflowStore::validName(name)
       ||!WorkflowStore::validEventWatch(eventType,filter)||!WorkflowStore::validWatchJobFilter(jobFilter)
       ||!WorkflowStore::validWatchNotificationTemplate(notificationTemplate)
       ||!WorkflowStore::validWatchSendTextTemplate(sendTextTemplate)
       ||(!titleTemplate.isEmpty()&&!WorkflowStore::validWatchTitleTemplate(titleTemplate))
       ||(!statusTemplate.isEmpty()&&!WorkflowStore::validWatchTitleTemplate(statusTemplate))
       ||!WorkflowStore::validWatchStatusColor(statusIndicatorColor)||!WorkflowStore::validWatchStatusColor(statusTextColor)
       ||((!statusIndicatorColor.isEmpty()||!statusTextColor.isEmpty())&&statusTemplate.isEmpty())
       ||(!userVariableName.isEmpty()&&!WorkflowStore::validWatchUserVariableName(userVariableName))
       ||(userVariableName.isEmpty()&&!userVariableTemplate.isEmpty())
       ||!WorkflowStore::validWatchSendTextTemplate(userVariableTemplate)
       ||((eventType==QStringLiteral("command-finished")||eventType==QStringLiteral("prompt-detected")
           ||eventType==QStringLiteral("command-started")||eventType==QStringLiteral("long-running-command"))&&!commandTracking()))return false;
    QRegularExpression expression;
    if((eventType==QStringLiteral("directory-changed")||eventType==QStringLiteral("notification-posted")
        ||eventType==QStringLiteral("custom-osc-sequence")||eventType==QStringLiteral("custom-escape-sequence")
        ||eventType==QStringLiteral("host-changed")
        ||eventType==QStringLiteral("user-changed"))&&!filter.isEmpty()){
        expression=regexWatchExpression(filter);
        if(!expression.isValid())return false;
    }
    if((eventType==QStringLiteral("host-changed")||eventType==QStringLiteral("user-changed"))
       &&std::none_of(m_outputRules.cbegin(),m_outputRules.cend(),[](const OutputRule &rule){
           return rule.event&&rule.armed&&(rule.eventType==QStringLiteral("host-changed")||rule.eventType==QStringLiteral("user-changed"));
       }))m_terminalIdentityBaselinePending=true;
    m_outputRules.append(OutputRule{.id=QUuid::createUuid().toString(QUuid::WithoutBraces),.name=name,
        .terms={},.pattern=filter,.expression=std::move(expression),.mode=QStringLiteral("any"),
        .eventType=eventType,.eventFilter=filter,.jobFilter=jobFilter,.notificationTemplate=notificationTemplate,
        .sendTextTemplate=sendTextTemplate,.lastCaptures={},.markOnMatch=markOnMatch,.highlightMode={},
        .highlightForegroundColor={},.highlightBackgroundColor={},.titleTemplate=titleTemplate,
        .statusTemplate=statusTemplate,.statusIndicatorColor=statusIndicatorColor.toLower(),.statusTextColor=statusTextColor.toLower(),
        .stopProcessing=stopProcessing,
        .userVariableName=userVariableName,.userVariableTemplate=userVariableTemplate,
        .repeat=repeat,.event=true});
    resetOscEventSequence();
    resetWatchProgress();
    if(!m_ruleClock.isValid())m_ruleClock.start();
    updateLongRunningCommandWatchTimer();
    updateIdleEventWatchTimer();
    updateForegroundJobWatchTimer();
    Q_EMIT outputRulesChanged();
    Q_EMIT iconNameChanged();
    return true;
}
bool TerminalSession::addComposedOutputRule(const QString &name,const QStringList &terms,const QString &mode,bool repeat)
{
    return addComposedOutputRuleWithJobFilter(name,terms,mode,repeat,{});
}
bool TerminalSession::addComposedOutputRuleWithJobFilter(const QString &name,const QStringList &terms,const QString &mode,
    bool repeat,const QString &jobFilter)
{
    if(privatePane() || state()!=State::Running || m_outputRules.size()>=8 ||
       !WorkflowStore::validName(name) || !WorkflowStore::validWatchConditions(terms,mode)
       ||!WorkflowStore::validWatchJobFilter(jobFilter))return false;
    m_outputRules.append(OutputRule{.id=QUuid::createUuid().toString(QUuid::WithoutBraces),.name=name,
        .terms=watchBytes(terms),.pattern={},.expression={},.mode=mode,.eventType={},.eventFilter={},.jobFilter=jobFilter,
        .notificationTemplate={},.sendTextTemplate={},.lastCaptures={},.markOnMatch=false,.highlightMode={},
        .highlightForegroundColor={},.highlightBackgroundColor={},.titleTemplate={},.statusTemplate={},
        .statusIndicatorColor={},.statusTextColor={},.userVariableName={},.userVariableTemplate={},
        .repeat=repeat,.regex=false});
    resetWatchProgress();
    if(!m_ruleClock.isValid())m_ruleClock.start();
    updateForegroundJobWatchTimer();
    Q_EMIT outputRulesChanged();
    Q_EMIT iconNameChanged();
    return true;
}
void TerminalSession::resetWatchProgress()
{
    m_ruleTail.clear();m_ruleBytes=0;m_ruleLine.clear();m_ruleLineOverflowed=false;
    for(auto &rule:m_outputRules){
        rule.starts=QList<qint64>(rule.terms.size(),-1);
        rule.ends=QList<qint64>(rule.terms.size(),-1);
        rule.instantMatched=false;
    }
}

bool TerminalSession::removeOutputRule(const QString &id)
{
    if (privatePane()) return false;
    if (m_outputRules.removeIf([&](const auto &rule) { return rule.id == id; }) == 0) return false;
    resetOscEventSequence();
    resetWatchProgress();
    updateLongRunningCommandWatchTimer();
    updateIdleEventWatchTimer();
    updateForegroundJobWatchTimer();
    Q_EMIT outputRulesChanged();
    Q_EMIT iconNameChanged();
    return true;
}

bool TerminalSession::moveOutputRule(const QString &id,int offset)
{
    if(privatePane()||(offset!=-1&&offset!=1))return false;
    qsizetype index=-1;
    for(qsizetype i=0;i<m_outputRules.size();++i){
        if(m_outputRules.at(i).id==id){index=i;break;}
    }
    const qsizetype target=index+offset;
    if(index<0||target<0||target>=m_outputRules.size())return false;
    m_outputRules.swapItemsAt(index,target);
    Q_EMIT outputRulesChanged();
    return true;
}

bool TerminalSession::outputRuleJobGateMatches(const OutputRule &rule) const
{
    return rule.jobFilter.isEmpty()
        ||(!m_foregroundJobBaselinePending&&!m_observedForegroundJob.isEmpty()
           &&QString::compare(rule.jobFilter,m_observedForegroundJob,Qt::CaseInsensitive)==0);
}

bool TerminalSession::armOutputRule(const QString &id, bool enabled)
{
    if (privatePane() || (enabled && state() != State::Running)) return false;
    for (auto &rule : m_outputRules) {
        if (rule.id == id) {
            const bool identityWatchWasArmed=std::any_of(m_outputRules.cbegin(),m_outputRules.cend(),[](const OutputRule &candidate){
                return candidate.event&&candidate.armed&&(candidate.eventType==QStringLiteral("host-changed")||candidate.eventType==QStringLiteral("user-changed"));
            });
            if(enabled&&rule.event&&(rule.eventType==QStringLiteral("command-finished")||rule.eventType==QStringLiteral("prompt-detected")
                                     ||rule.eventType==QStringLiteral("command-started")||rule.eventType==QStringLiteral("long-running-command"))&&!commandTracking())return false;
            if(enabled&&!identityWatchWasArmed&&rule.event
               &&(rule.eventType==QStringLiteral("host-changed")||rule.eventType==QStringLiteral("user-changed")))
                m_terminalIdentityBaselinePending=true;
            if(!enabled)rule.highlightActivated=false;
            rule.armed = enabled;
            rule.lastAlert = -1;
            resetOscEventSequence();
            resetWatchProgress();
            updateLongRunningCommandWatchTimer();
            updateIdleEventWatchTimer();
            updateForegroundJobWatchTimer();
            Q_EMIT outputRulesChanged();
            Q_EMIT iconNameChanged();
            return true;
        }
    }
    return false;
}

void TerminalSession::clearOutputRules()
{
    m_outputRules.clear();
    resetOscEventSequence();
    resetWatchProgress();
    updateLongRunningCommandWatchTimer();
    updateIdleEventWatchTimer();
    updateForegroundJobWatchTimer();
    m_lastRuleNotification = -1;
    m_ruleClock.invalidate();
    Q_EMIT outputRulesChanged();
    Q_EMIT iconNameChanged();
}

void TerminalSession::matchOutputRules(const QByteArray &bytes)
{
    if (privatePane() || state() != State::Running || !hasArmedOutputRule() || bytes.isEmpty()) return;
    constexpr qsizetype maxChunk=65536;
    const qint64 now=m_ruleClock.elapsed();
    bool changed=false;
    const auto fire=[&](OutputRule &rule){
        ++rule.alerts;rule.lastAlert=now;
        rule.lastMatched=QDateTime::currentDateTime().toString(Qt::ISODate);
        rule.starts.fill(-1);rule.ends.fill(-1);
        if(rule.regex&&!rule.highlightMode.isEmpty())rule.highlightActivated=true;
        if(!rule.repeat)rule.armed=false;
        changed=true;
    };
    const auto handleRegexMatch=[&](OutputRule &rule,const QByteArray &line){
        const QStringList captures=(rule.sendTextTemplate.isEmpty()&&rule.titleTemplate.isEmpty()&&rule.statusTemplate.isEmpty()
                &&rule.userVariableName.isEmpty())
            ?QStringList{}:regexWatchCaptures(rule.expression,line);
        if(!rule.titleTemplate.isEmpty())
            setOutputWatchTitle(expandWatchSendTextTemplate(rule.titleTemplate,captures));
        if(!rule.statusTemplate.isEmpty())
            setOutputWatchStatus(expandWatchSendTextTemplate(rule.statusTemplate,captures),
                rule.statusIndicatorColor,rule.statusTextColor);
        if(!rule.userVariableName.isEmpty())
            setOutputWatchUserVariable(rule.userVariableName,expandWatchSendTextTemplate(rule.userVariableTemplate,captures));
        if(rule.captureOutput||!rule.sendTextTemplate.isEmpty())
            captureOutputLine(rule.id,rule.name,line,rule.markOnMatch,
                expandWatchSendTextTemplate(rule.sendTextTemplate,captures));
        else if(rule.markOnMatch)scheduleOutputWatchMark(rule.name);
        fire(rule);
    };
    bool stopProcessingCurrentLine=false;
    // Preserve the small overlap for terms split across PTY packets. Process
    // every byte, including exceptionally large feeds, in bounded chunks.
    for(qsizetype offset=0;offset<bytes.size()&&hasArmedOutputRule();offset+=maxChunk){
        const auto chunk=bytes.mid(offset,maxChunk);
        const auto overlap=m_ruleTail.size();
        const auto base=m_ruleBytes-overlap;
        const QByteArray combined=m_ruleTail+chunk;
        m_ruleBytes+=chunk.size();
        m_ruleTail=combined.right(255);
        for(auto &rule:m_outputRules){
            if(rule.event||rule.regex||!rule.armed||!outputRuleJobGateMatches(rule)
               ||(rule.lastAlert>=0&&now-rule.lastAlert<5000))continue;
            if(!matchConditions(rule.terms,rule.mode,rule.starts,rule.ends,combined,overlap,base))continue;
            fire(rule);
        }
    }
    const bool regexArmed=std::any_of(m_outputRules.cbegin(),m_outputRules.cend(),[](const OutputRule &rule){return rule.regex&&rule.armed;});
    if(regexArmed){
        QList<int> regexChecks(m_outputRules.size(),0);
        const auto evaluateInstantLine=[&]{
            if(stopProcessingCurrentLine)return;
            for(qsizetype index=0;index<m_outputRules.size();++index){
                auto &rule=m_outputRules[index];
                if(!rule.regex||!rule.instant||!rule.armed||!outputRuleJobGateMatches(rule)||rule.instantMatched
                   ||(rule.lastAlert>=0&&now-rule.lastAlert<5000))continue;
                if(m_ruleLineOverflowed)continue; // count this line once when its newline arrives
                if(regexChecks[index]>=MaxRegexWatchLinesPerFeed){++rule.skipped;continue;}
                ++regexChecks[index];
                if(regexWatchMatches(rule.expression,m_ruleLine)){
                    handleRegexMatch(rule,m_ruleLine);
                    if(rule.instant)rule.instantMatched=true;
                    if(rule.stopProcessing){stopProcessingCurrentLine=true;break;}
                }
            }
        };
        bool segmentHasOutput=false;
        for(const char byte:bytes){
            if(byte=='\n'){
                // A non-instant regex waits for newline. Instant regexes get
                // one last check for this line, then cannot fire again on it.
                if(!stopProcessingCurrentLine){
                    for(qsizetype index=0;index<m_outputRules.size();++index){
                        auto &rule=m_outputRules[index];
                        if(!rule.regex||!rule.armed||!outputRuleJobGateMatches(rule)
                           ||(rule.lastAlert>=0&&now-rule.lastAlert<5000))continue;
                        if(rule.instant&&rule.instantMatched)continue;
                        if(m_ruleLineOverflowed||regexChecks[index]>=MaxRegexWatchLinesPerFeed){++rule.skipped;continue;}
                        ++regexChecks[index];
                        if(regexWatchMatches(rule.expression,m_ruleLine)){
                            handleRegexMatch(rule,m_ruleLine);
                            if(rule.instant)rule.instantMatched=true;
                            if(rule.stopProcessing){stopProcessingCurrentLine=true;break;}
                        }
                    }
                }
                m_ruleLine.clear();m_ruleLineOverflowed=false;segmentHasOutput=false;
                for(auto &rule:m_outputRules)rule.instantMatched=false;
                stopProcessingCurrentLine=false;
                if(!hasArmedOutputRule())break;
            }else if(!m_ruleLineOverflowed){
                if(m_ruleLine.size()<MaxRegexWatchLine){m_ruleLine.append(byte);segmentHasOutput=true;}
                else {m_ruleLine.clear();m_ruleLineOverflowed=true;segmentHasOutput=true;}
            }else segmentHasOutput=true;
        }
        if(hasArmedOutputRule()&&segmentHasOutput)evaluateInstantLine();
    }
    if(!hasArmedOutputRule())resetWatchProgress();
    if (changed) {
        updateForegroundJobWatchTimer();
        setAttention(true);
        if (m_lastRuleNotification < 0 || now - m_lastRuleNotification >= 5000) {
            m_lastRuleNotification = now;
            const auto title = i18n("Terminal output watch matched");
            const auto body = i18n("A reviewed output watch matched incoming output. Review the pane for details.");
            Q_EMIT notificationRequested(title, body);
            Q_EMIT attentionNotificationRequested(QStringLiteral("output-watch"), title, body);
        }
        Q_EMIT outputRulesChanged();
        Q_EMIT iconNameChanged();
    }
}

void TerminalSession::matchEventOutputRules(const QString &eventType,const QString &value,int status,
    const QStringList &captures)
{
    if(privatePane()||(state()!=State::Running&&eventType!=QStringLiteral("session-ended"))
       ||((eventType==QStringLiteral("command-finished")||eventType==QStringLiteral("prompt-detected")
           ||eventType==QStringLiteral("command-started")||eventType==QStringLiteral("long-running-command"))&&!commandTracking()))return;
    const qint64 now=m_ruleClock.isValid()?m_ruleClock.elapsed():0;
    bool changed=false;
    QString notificationBody;
    for(auto &rule:m_outputRules){
        if(!rule.event||!rule.armed||rule.eventType!=eventType||!outputRuleJobGateMatches(rule)
           ||(rule.lastAlert>=0&&now-rule.lastAlert<5000))continue;
        if(!eventWatchMatches(rule.eventType,rule.eventFilter,rule.expression,value,status))continue;
        const auto safeCaptures=sanitizedWatchCaptures(captures);
        rule.lastCaptures=(eventType==QStringLiteral("custom-escape-sequence")||!rule.notificationTemplate.isEmpty()
            ||!rule.sendTextTemplate.isEmpty()||!rule.titleTemplate.isEmpty()||!rule.statusTemplate.isEmpty()
            ||!rule.userVariableName.isEmpty())?safeCaptures:QStringList{};
        if(notificationBody.isEmpty()&&!rule.notificationTemplate.isEmpty())
            notificationBody=expandWatchNotificationTemplate(rule.notificationTemplate,safeCaptures);
        if(!rule.titleTemplate.isEmpty())
            setOutputWatchTitle(expandWatchSendTextTemplate(rule.titleTemplate,safeCaptures,true));
        if(!rule.statusTemplate.isEmpty())
            setOutputWatchStatus(expandWatchSendTextTemplate(rule.statusTemplate,safeCaptures,true),
                rule.statusIndicatorColor,rule.statusTextColor);
        if(!rule.userVariableName.isEmpty())
            setOutputWatchUserVariable(rule.userVariableName,
                expandWatchSendTextTemplate(rule.userVariableTemplate,safeCaptures,true));
        if(!rule.sendTextTemplate.isEmpty()){
            const auto proposedText=expandWatchSendTextTemplate(rule.sendTextTemplate,safeCaptures,true);
            if(!proposedText.isEmpty())captureEventValues(rule.id,rule.name,rule.eventType,safeCaptures,proposedText);
        }
        if(rule.markOnMatch)scheduleOutputWatchMark(rule.name);
        ++rule.alerts;
        rule.lastAlert=now;
        rule.lastMatched=QDateTime::currentDateTime().toString(Qt::ISODate);
        if(!rule.repeat)rule.armed=false;
        changed=true;
        if(rule.stopProcessing)break;
    }
    if(!changed)return;
    updateLongRunningCommandWatchTimer();
    updateIdleEventWatchTimer();
    updateForegroundJobWatchTimer();
    setAttention(true);
    if(m_lastRuleNotification<0||now-m_lastRuleNotification>=5000){
        m_lastRuleNotification=now;
        const auto title=i18n("Terminal event watch matched");
        const auto body=notificationBody.isEmpty()
            ?i18n("A reviewed terminal event watch matched. Review the pane for details.")
            :notificationBody;
        Q_EMIT notificationRequested(title,body);
        Q_EMIT attentionNotificationRequested(QStringLiteral("output-watch"),title,body);
    }
    Q_EMIT outputRulesChanged();
    Q_EMIT iconNameChanged();
}

void TerminalSession::updateLongRunningCommandWatchTimer()
{
    const bool armed=std::any_of(m_outputRules.cbegin(),m_outputRules.cend(),[](const OutputRule &rule){
        return rule.event&&rule.eventType==QStringLiteral("long-running-command")&&rule.armed;
    });
    if(!armed||!m_activeCommandClock.isValid()||privatePane()||!commandTracking()||state()!=State::Running){
        m_longRunningCommandWatchTimer.stop();
        return;
    }
    if(!m_longRunningCommandWatchTimer.isActive())m_longRunningCommandWatchTimer.start();
}

void TerminalSession::updateIdleEventWatchTimer()
{
    const bool armed=std::any_of(m_outputRules.cbegin(),m_outputRules.cend(),[](const OutputRule &rule){
        return rule.event&&rule.eventType==QStringLiteral("idle")&&rule.armed;
    });
    if(!armed||privatePane()||state()!=State::Running){
        m_idleEventWatchTimer.stop();
        return;
    }
    if(!m_outputIdleClock.isValid())m_outputIdleClock.start();
    if(!m_idleEventWatchTimer.isActive())m_idleEventWatchTimer.start();
}

void TerminalSession::updateForegroundJobWatchTimer()
{
    const bool armed=std::any_of(m_outputRules.cbegin(),m_outputRules.cend(),[](const OutputRule &rule){
        return rule.armed&&(!rule.jobFilter.isEmpty()
            ||(rule.event&&(rule.eventType==QStringLiteral("job-started")||rule.eventType==QStringLiteral("job-ended"))));
    });
    if(!armed||privatePane()||state()!=State::Running){
        m_foregroundJobWatchTimer.stop();
        m_foregroundJobBaselinePending=false;
        ++m_foregroundJobBaselineGeneration;
        return;
    }
    if(m_foregroundJobWatchTimer.isActive())return;
    m_foregroundJobWatchTimer.start();
    m_foregroundJobBaselinePending=true;
    const quint64 generation=++m_foregroundJobBaselineGeneration;
    refreshProcessInfo([this,generation]{
        if(generation!=m_foregroundJobBaselineGeneration||!m_foregroundJobBaselinePending)return;
        m_observedForegroundJobId=foregroundCommandId();
        m_observedForegroundJob=foregroundCommandName();
        m_foregroundJobBaselinePending=false;
    });
}

void TerminalSession::matchOscEvents(const QByteArray &bytes)
{
    const bool armed=std::any_of(m_outputRules.cbegin(),m_outputRules.cend(),[](const OutputRule &rule){
        return rule.event&&rule.armed&&(rule.eventType==QStringLiteral("custom-osc-sequence")
            ||rule.eventType==QStringLiteral("custom-escape-sequence")
            ||rule.eventType==QStringLiteral("variable-changed")||rule.eventType==QStringLiteral("host-changed")
            ||rule.eventType==QStringLiteral("user-changed"));
    });
    if(!armed||privatePane()||state()!=State::Running){
        resetOscEventSequence();
        return;
    }

    const auto append=[this](char byte){
        if(m_eventOscOverflow)return;
        if(m_eventOscSequence.size()>=4096){
            m_eventOscOverflow=true;
            m_eventOscSequence.clear();
            return;
        }
        m_eventOscSequence.append(byte);
    };
    const auto finish=[this]{
        if(!m_eventOscOverflow&&!m_eventOscSequence.isEmpty()){
            const qsizetype separator=m_eventOscSequence.indexOf(';');
            const QByteArray identifier=separator<0?m_eventOscSequence:m_eventOscSequence.first(separator);
            if(!identifier.isEmpty()&&identifier.size()<=256)
                matchEventOutputRules(QStringLiteral("custom-osc-sequence"),QString::fromLatin1(identifier),-1,
                    {QString::fromLatin1(identifier)});
            if(identifier==QByteArrayLiteral("1337")&&separator>=0){
                const QByteArray payload=m_eventOscSequence.sliced(separator+1);
                constexpr auto customControl=QByteArrayView{"Custom=id="};
                if(payload.startsWith(customControl)){
                    const QByteArray custom=payload.sliced(customControl.size());
                    const qsizetype colon=custom.indexOf(':');
                    if(colon>0&&colon<=256){
                        const QByteArray identityBytes=custom.first(colon);
                        const QByteArray customPayloadBytes=custom.sliced(colon+1);
                        const QString identity=QString::fromUtf8(identityBytes);
                        const QString customPayload=QString::fromUtf8(customPayloadBytes);
                        if(identity.toUtf8()==identityBytes&&customPayload.toUtf8()==customPayloadBytes
                           &&WorkflowStore::validText(identity)&&WorkflowStore::validText(customPayload)
                           &&identity.toUtf8().size()<=256&&customPayload.toUtf8().size()<=4096){
                            matchEventOutputRules(QStringLiteral("custom-escape-sequence"),identity,-1,
                                {identity,customPayload});
                        }
                    }
                }
                constexpr auto setUserVariable=QByteArrayView{"SetUserVar="};
                if(payload.startsWith(setUserVariable)){
                    const QByteArray assignment=payload.sliced(setUserVariable.size());
                    const qsizetype equals=assignment.indexOf('=');
                    if(equals>0&&equals<=128){
                        const auto name=assignment.first(equals);
                        const auto value=assignment.sliced(equals+1);
                        const bool validName=std::all_of(name.cbegin(),name.cend(),[](char c){
                            return (c>='A'&&c<='Z')||(c>='a'&&c<='z')||(c>='0'&&c<='9')
                                ||c=='.'||c=='_'||c=='-';
                        });
                        if(validName&&validBase64VariableValue(value)){
                            const QString variableName=QString::fromLatin1(name);
                            QStringList captures;
                            const bool captureRequested=std::any_of(m_outputRules.cbegin(),m_outputRules.cend(),[&](const OutputRule &rule){
                                return rule.event&&rule.armed&&rule.eventType==QStringLiteral("variable-changed")
                                    &&rule.eventFilter==variableName
                                    &&(!rule.notificationTemplate.isEmpty()||!rule.sendTextTemplate.isEmpty()
                                       ||!rule.titleTemplate.isEmpty()||!rule.statusTemplate.isEmpty()
                                       ||!rule.userVariableName.isEmpty());
                            });
                            if(captureRequested){
                                const auto decoded=QByteArray::fromBase64(value,QByteArray::AbortOnBase64DecodingErrors);
                                const QString variableValue=QString::fromUtf8(decoded);
                                if(decoded.size()<=1024&&variableValue.toUtf8()==decoded&&WorkflowStore::validText(variableValue))
                                    captures={variableValue,variableName};
                            }
                            matchEventOutputRules(QStringLiteral("variable-changed"),variableName,-1,captures);
                        }
                    }
                }
                constexpr auto remoteHost=QByteArrayView{"RemoteHost="};
                if(payload.startsWith(remoteHost)){
                    const QByteArray identity=payload.sliced(remoteHost.size());
                    const qsizetype at=identity.indexOf('@');
                    if(at>0&&at<identity.size()-1&&identity.lastIndexOf('@')==at){
                        const QByteArray userBytes=identity.first(at);
                        const QByteArray hostBytes=identity.sliced(at+1);
                        const QString user=QString::fromUtf8(userBytes);
                        const QString host=QString::fromUtf8(hostBytes);
                        if(user.toUtf8()==userBytes&&host.toUtf8()==hostBytes
                           &&user.toUtf8().size()<=256&&host.toUtf8().size()<=256
                           &&WorkflowStore::validText(user)&&WorkflowStore::validText(host))
                            observeReportedTerminalIdentity(user,host);
                    }
                }
            }
            if(identifier==QByteArrayLiteral("7")&&separator>=0){
                const QUrl url=QUrl::fromEncoded(m_eventOscSequence.sliced(separator+1),QUrl::StrictMode);
                if(url.isValid()&&url.scheme()==QStringLiteral("file")){
                    const QString host=url.host(QUrl::FullyDecoded).isEmpty()?localHostName():url.host(QUrl::FullyDecoded);
                    const QString user=url.userName(QUrl::FullyDecoded).isEmpty()&&host==localHostName()
                        ?localUserName():url.userName(QUrl::FullyDecoded);
                    observeReportedTerminalIdentity(user,host);
                }
            }
        }
        m_eventOscState=EventOscState::Ground;
        m_eventOscSequence.clear();
        m_eventOscOverflow=false;
    };

    for(const char byte:bytes){
        switch(m_eventOscState){
        case EventOscState::Ground:
            if(byte=='\x1b')m_eventOscState=EventOscState::Escape;
            break;
        case EventOscState::Escape:
            if(byte==']'){
                m_eventOscSequence.clear();
                m_eventOscOverflow=false;
                m_eventOscState=EventOscState::Osc;
            }else if(byte!='\x1b')m_eventOscState=EventOscState::Ground;
            break;
        case EventOscState::Osc:
            if(byte=='\a')finish();
            else if(byte=='\x1b')m_eventOscState=EventOscState::OscEscape;
            else append(byte);
            break;
        case EventOscState::OscEscape:
            if(byte=='\\')finish();
            else{
                append('\x1b');
                if(byte=='\x1b')m_eventOscState=EventOscState::OscEscape;
                else{
                    append(byte);
                    m_eventOscState=EventOscState::Osc;
                }
            }
            break;
        }
    }
}

void TerminalSession::resetOscEventSequence()
{
    m_eventOscState=EventOscState::Ground;
    m_eventOscSequence.clear();
    m_eventOscOverflow=false;
}

void TerminalSession::observeReportedTerminalIdentity(const QString &user,const QString &host)
{
    if(privatePane())return;
    if(m_terminalIdentityBaselinePending){
        if(!user.isEmpty())m_observedTerminalUser=user;
        if(!host.isEmpty())m_observedTerminalHost=host;
        m_terminalIdentityBaselinePending=false;
        return;
    }
    if(!user.isEmpty()&&user!=m_observedTerminalUser){
        const bool hadPrevious=!m_observedTerminalUser.isEmpty();
        m_observedTerminalUser=user;
        if(hadPrevious)matchEventOutputRules(QStringLiteral("user-changed"),user,-1,{user});
    }
    if(!host.isEmpty()&&QString::compare(host,m_observedTerminalHost,Qt::CaseInsensitive)!=0){
        const bool hadPrevious=!m_observedTerminalHost.isEmpty();
        m_observedTerminalHost=host;
        if(hadPrevious)matchEventOutputRules(QStringLiteral("host-changed"),host,-1,{host});
    }
}

void TerminalSession::setProgramMarksEnabled(bool enabled)
{
    enabled=enabled&&!privatePane();
    if(m_programMarksEnabled==enabled)return;
    m_programMarksEnabled=enabled;Q_EMIT marksChanged();
}

QString TerminalSession::addGeneratedProgramMark(const QString &name)
{
    if(privatePane()||alternateScreen()||!terminal()||name.isEmpty()||name.size()>100
       ||!WorkflowStore::validText(name))return {};
    int programMarks=0;
    QString oldest;
    for(const auto &entry:std::as_const(m_marks)){
        const auto mark=entry.toMap();
        if(!mark.value(QStringLiteral("program")).toBool())continue;
        if(oldest.isEmpty())oldest=mark.value(QStringLiteral("id")).toString();
        ++programMarks;
    }
    if(programMarks>=16||m_marks.size()>=64){
        if(oldest.isEmpty())return {}; // application marks never evict user marks
        removeMark(oldest);
    }
    const auto id=createProgramMark();
    if(!id)return {};
    m_marks.append(QVariantMap{{QStringLiteral("id"),QString::number(id)},
        {QStringLiteral("name"),name},{QStringLiteral("note"),QString{}},
        {QStringLiteral("program"),true},{QStringLiteral("created"),QDateTime::currentDateTime().toString(Qt::ISODate)}});
    Q_EMIT marksChanged();
    Q_EMIT capturedOutputChanged();
    return QString::number(id);
}

void TerminalSession::scheduleOutputWatchMark(const QString &ruleName)
{
    QString markName=i18n("Watch: %1",ruleName);
    if(markName.size()>100){
        markName.truncate(100);
        if(markName.back().isHighSurrogate())markName.chop(1);
    }
    QTimer::singleShot(0,this,[this,markName]{addGeneratedProgramMark(markName);});
}

void TerminalSession::captureOutputLine(const QString &ruleId,const QString &ruleName,const QByteArray &line,
    bool markOnMatch,const QString &proposedText)
{
    if(privatePane()||state()!=State::Running)return;
    const auto text=QString::fromUtf8(plainWatchLine(line));
    QTimer::singleShot(0,this,[this,ruleId,ruleName,text,markOnMatch,proposedText]{
        if(privatePane()||state()!=State::Running)return;
        QString markName=markOnMatch?i18n("Watch: %1",ruleName):i18n("Capture: %1",ruleName);
        if(markName.size()>100){
            markName.truncate(100);
            if(markName.back().isHighSurrogate())markName.chop(1);
        }
        const auto markId=addGeneratedProgramMark(markName);
        m_capturedOutput.prepend(QVariantMap{
            {QStringLiteral("id"),QUuid::createUuid().toString(QUuid::WithoutBraces)},
            {QStringLiteral("ruleId"),ruleId},{QStringLiteral("ruleName"),ruleName},
            {QStringLiteral("text"),text},{QStringLiteral("markId"),markId},
            {QStringLiteral("proposedText"),proposedText},{QStringLiteral("textSent"),false},
            {QStringLiteral("reviewed"),false},
            {QStringLiteral("created"),QDateTime::currentDateTime().toString(Qt::ISODate)}});
        while(m_capturedOutput.size()>64){
            const auto expired=m_capturedOutput.takeLast().toMap();
            const auto expiredMark=expired.value(QStringLiteral("markId")).toString();
            if(!expiredMark.isEmpty())removeMark(expiredMark);
        }
        Q_EMIT capturedOutputChanged();
    });
}

void TerminalSession::captureEventValues(const QString &ruleId,const QString &ruleName,const QString &eventType,
    const QStringList &captures,const QString &proposedText)
{
    if(privatePane()||proposedText.isEmpty())return;
    m_capturedOutput.prepend(QVariantMap{
        {QStringLiteral("id"),QUuid::createUuid().toString(QUuid::WithoutBraces)},
        {QStringLiteral("ruleId"),ruleId},{QStringLiteral("ruleName"),ruleName},
        {QStringLiteral("eventType"),eventType},{QStringLiteral("values"),captures},
        {QStringLiteral("text"),QString{}},{QStringLiteral("markId"),QString{}},
        {QStringLiteral("proposedText"),proposedText},{QStringLiteral("textSent"),false},
        {QStringLiteral("reviewed"),false},
        {QStringLiteral("created"),QDateTime::currentDateTime().toString(Qt::ISODate)}});
    while(m_capturedOutput.size()>64){
        const auto expired=m_capturedOutput.takeLast().toMap();
        const auto expiredMark=expired.value(QStringLiteral("markId")).toString();
        if(!expiredMark.isEmpty())removeMark(expiredMark);
    }
    Q_EMIT capturedOutputChanged();
}

QVariantList TerminalSession::marks() const
{
    if (privatePane()) {
        return {};
    }
    QVariantList result;
    for (const auto &entry : m_marks) {
        auto mark = entry.toMap();
        mark.insert(QStringLiteral("available"), scrollbackMarkAvailable(mark.value(QStringLiteral("id")).toString().toULongLong()));
        result.append(mark);
    }
    return result;
}

QVariantList TerminalSession::capturedOutput() const
{
    if(privatePane())return {};
    QVariantList result;
    result.reserve(m_capturedOutput.size());
    for(const auto &entry:m_capturedOutput){
        auto item=entry.toMap();
        const auto markId=item.value(QStringLiteral("markId")).toString();
        item.insert(QStringLiteral("available"),!markId.isEmpty()
            &&scrollbackMarkAvailable(markId.toULongLong()));
        result.append(item);
    }
    return result;
}

bool TerminalSession::jumpToCapturedOutput(const QString &id)
{
    if(privatePane())return false;
    for(const auto &entry:m_capturedOutput){
        const auto item=entry.toMap();
        if(item.value(QStringLiteral("id")).toString()!=id)continue;
        const auto markId=item.value(QStringLiteral("markId")).toString();
        return !markId.isEmpty()&&jumpToMark(markId);
    }
    return false;
}

bool TerminalSession::setCapturedOutputReviewed(const QString &id,bool reviewed)
{
    if(privatePane())return false;
    for(auto &entry:m_capturedOutput){
        auto item=entry.toMap();
        if(item.value(QStringLiteral("id")).toString()!=id)continue;
        if(item.value(QStringLiteral("reviewed")).toBool()==reviewed)return true;
        item.insert(QStringLiteral("reviewed"),reviewed);
        entry=item;
        Q_EMIT capturedOutputChanged();
        return true;
    }
    return false;
}

bool TerminalSession::sendCapturedOutputText(const QString &id)
{
    if(privatePane()||state()!=State::Running||isReadOnly())return false;
    for(auto &entry:m_capturedOutput){
        auto item=entry.toMap();
        if(item.value(QStringLiteral("id")).toString()!=id)continue;
        const auto text=item.value(QStringLiteral("proposedText")).toString();
        if(!item.value(QStringLiteral("reviewed")).toBool()||text.isEmpty()||text.size()>2048
           ||std::any_of(text.cbegin(),text.cend(),[](QChar c){return c.category()==QChar::Other_Control;}))return false;
        if(!sendInput(text))return false;
        item.insert(QStringLiteral("proposedText"),QString{});
        item.insert(QStringLiteral("textSent"),true);
        entry=item;
        Q_EMIT capturedOutputChanged();
        return true;
    }
    return false;
}

bool TerminalSession::clearCapturedOutput()
{
    if(privatePane()||m_capturedOutput.isEmpty())return false;
    const auto entries=m_capturedOutput;
    m_capturedOutput.clear();
    for(const auto &entry:entries){
        const auto markId=entry.toMap().value(QStringLiteral("markId")).toString();
        if(!markId.isEmpty())removeMark(markId);
    }
    Q_EMIT capturedOutputChanged();
    return true;
}

bool TerminalSession::addMark(const QString &name, const QString &note)
{
    if (privatePane() || alternateScreen() || !terminal() || !WorkflowStore::validName(name)
        || note.size() > 1024 || !WorkflowStore::validText(note)) {
        return false;
    }
    if(m_marks.size()>=64){
        QString oldest;
        for(const auto &entry:std::as_const(m_marks))if(entry.toMap().value(QStringLiteral("program")).toBool()){
            oldest=entry.toMap().value(QStringLiteral("id")).toString();break;
        }
        if(oldest.isEmpty())return false;
        removeMark(oldest);
    }
    const auto id = createScrollbackMark();
    if (!id) {
        return false;
    }
    m_marks.append(QVariantMap{{QStringLiteral("id"), QString::number(id)}, {QStringLiteral("name"), name},
                               {QStringLiteral("note"), note}, {QStringLiteral("created"), QDateTime::currentDateTime().toString(Qt::ISODate)}});
    Q_EMIT marksChanged();
    return true;
}

bool TerminalSession::editMark(const QString &id, const QString &name, const QString &note)
{
    if (privatePane() || !WorkflowStore::validName(name) || note.size() > 1024 || !WorkflowStore::validText(note)) {
        return false;
    }
    for (auto &entry : m_marks) {
        auto mark = entry.toMap();
        if (mark.value(QStringLiteral("id")).toString() == id) {
            mark.insert(QStringLiteral("name"), name);
            mark.insert(QStringLiteral("note"), note);
            // An explicitly edited program bookmark becomes user-owned.
            mark.remove(QStringLiteral("program"));
            entry = mark;
            Q_EMIT marksChanged();
            return true;
        }
    }
    return false;
}

bool TerminalSession::jumpToMark(const QString &id)
{
    if (privatePane() || !terminal()) {
        return false;
    }
    for (const auto &entry : m_marks) {
        if (entry.toMap().value(QStringLiteral("id")).toString() == id) {
            return scrollToScrollbackMark(id.toULongLong());
        }
    }
    return false;
}

bool TerminalSession::removeMark(const QString &id)
{
    if (privatePane()) {
        return false;
    }
    for (qsizetype i = 0; i < m_marks.size(); ++i) {
        if (m_marks.at(i).toMap().value(QStringLiteral("id")).toString() == id) {
            if (terminal()) {
                removeScrollbackMark(id.toULongLong());
            }
            m_marks.removeAt(i);
            Q_EMIT marksChanged();
            Q_EMIT capturedOutputChanged();
            return true;
        }
    }
    return false;
}

QUuid TerminalSession::id() const
{
    return m_id;
}

TerminalSettings *TerminalSession::settings() const
{
    return m_settings;
}

QString TerminalSession::currentPresetName() const
{
    return m_preset.name;
}

QString TerminalSession::presetColorScheme() const
{
    return m_preset.colorScheme;
}

QString TerminalSession::presetLightColorScheme() const
{
    return m_preset.lightColorScheme;
}

QString TerminalSession::presetDarkColorScheme() const
{
    return m_preset.darkColorScheme;
}

QString TerminalSession::presetUnfocusedColorScheme() const
{
    return m_preset.unfocusedColorScheme;
}

QString TerminalSession::presetUnfocusedLightColorScheme() const
{
    return m_preset.unfocusedLightColorScheme;
}

QString TerminalSession::presetUnfocusedDarkColorScheme() const
{
    return m_preset.unfocusedDarkColorScheme;
}

QString TerminalSession::presetFontFamily() const
{
    return m_preset.fontFamily;
}

qreal TerminalSession::presetFontPointSize() const
{
    return m_preset.fontPointSize;
}

int TerminalSession::presetFontWeight() const
{
    return m_preset.fontWeight;
}

QVariantMap TerminalSession::presetFontFeatures() const
{
    return m_preset.fontFeatures;
}

QVariantMap TerminalSession::presetFontAxes() const
{
    return m_preset.fontAxes;
}

qreal TerminalSession::presetBackgroundOpacity() const
{
    return m_preset.backgroundOpacity;
}

qreal TerminalSession::presetUnfocusedBackgroundOpacity() const
{
    return m_preset.unfocusedBackgroundOpacity;
}

QString TerminalSession::presetPadding() const
{
    return m_preset.padding;
}

QString TerminalSession::presetScrollbarState() const
{
    return m_preset.scrollbarState;
}

QString TerminalSession::presetIntenseTextStyle() const
{
    return m_preset.intenseTextStyle;
}

QString TerminalSession::presetCursorShape() const
{
    return m_preset.cursorShape;
}

int TerminalSession::presetCursorHeight() const
{
    return m_preset.cursorHeight;
}

QString TerminalSession::presetUnfocusedCursorShape() const
{
    return m_preset.unfocusedCursorShape;
}

int TerminalSession::presetUnfocusedCursorHeight() const
{
    return m_preset.unfocusedCursorHeight;
}

QString TerminalSession::presetTabColor() const
{
    return m_preset.tabColor;
}

QString TerminalSession::presetTabTitle() const
{
    return m_preset.tabTitle;
}

bool TerminalSession::presetSuppressApplicationTitle() const
{
    return m_preset.suppressApplicationTitle;
}

QString TerminalSession::presetIcon() const
{
    return m_preset.icon;
}

bool TerminalSession::presetIconIsImage() const
{
    const QString icon{m_preset.icon.toLower()};
    return icon.contains(QLatin1Char('/')) || icon.contains(QLatin1Char('\\')) || icon.endsWith(QLatin1String(".png"))
        || icon.endsWith(QLatin1String(".gif")) || icon.endsWith(QLatin1String(".ico")) || icon.endsWith(QLatin1String(".jpg"))
        || icon.endsWith(QLatin1String(".jpeg")) || icon.endsWith(QLatin1String(".svg"));
}

int TerminalSession::presetUseAcrylic() const
{
    return m_preset.useAcrylic;
}

int TerminalSession::presetUnfocusedUseAcrylic() const
{
    return m_preset.unfocusedUseAcrylic;
}

int TerminalSession::presetRetroTerminalEffect() const
{
    return m_preset.retroTerminalEffect;
}

int TerminalSession::presetUnfocusedRetroTerminalEffect() const
{
    return m_preset.unfocusedRetroTerminalEffect;
}

int TerminalSession::retroTerminalEffectOverride() const
{
    return m_retroTerminalEffectOverride;
}

void TerminalSession::toggleRetroTerminalEffect()
{
    const bool configured{m_preset.retroTerminalEffect == 1};
    const bool enabled{m_retroTerminalEffectOverride >= 0 ? m_retroTerminalEffectOverride == 1 : configured};
    const bool nextEnabled{!enabled};
    const int nextOverride{nextEnabled == configured ? -1 : (nextEnabled ? 1 : 0)};
    if (nextOverride == m_retroTerminalEffectOverride)
        return;

    m_retroTerminalEffectOverride = nextOverride;
    Q_EMIT retroTerminalEffectOverrideChanged();
}

bool TerminalSession::suppressApplicationTitle() const
{
    return m_suppressApplicationTitleOverride.value_or(m_preset.suppressApplicationTitle);
}

void TerminalSession::setSuppressApplicationTitleOverride(std::optional<bool> suppress)
{
    if (m_suppressApplicationTitleOverride == suppress)
        return;

    m_suppressApplicationTitleOverride = suppress;
    Q_EMIT titleChanged();
}

QUrl TerminalSession::presetBackgroundImageSource() const
{
    const QString source{m_preset.backgroundImage.source};
    if (source.isEmpty() || source == QLatin1String("desktopWallpaper"))
        return {};
    const QUrl url{source};
    return url.isLocalFile() ? url : QUrl::fromLocalFile(source);
}

bool TerminalSession::presetBackgroundImageUsesDesktopWallpaper() const
{
    return m_preset.backgroundImage.source == QLatin1String("desktopWallpaper");
}

qreal TerminalSession::presetBackgroundImageOpacity() const
{
    return m_preset.backgroundImage.opacity;
}

QString TerminalSession::presetBackgroundImageStretchMode() const
{
    return m_preset.backgroundImage.stretchMode;
}

QString TerminalSession::presetBackgroundImageAlignment() const
{
    return m_preset.backgroundImage.alignment;
}

bool TerminalSession::presetUnfocusedBackgroundImageOverride() const
{
    return m_preset.unfocusedBackgroundImageOverride;
}

QUrl TerminalSession::presetUnfocusedBackgroundImageSource() const
{
    const QString source{m_preset.unfocusedBackgroundImage.source};
    if (source.isEmpty() || source == QLatin1String("desktopWallpaper"))
        return {};
    const QUrl url{source};
    return url.isLocalFile() ? url : QUrl::fromLocalFile(source);
}

bool TerminalSession::presetUnfocusedBackgroundImageUsesDesktopWallpaper() const
{
    return m_preset.unfocusedBackgroundImage.source == QLatin1String("desktopWallpaper");
}

qreal TerminalSession::presetUnfocusedBackgroundImageOpacity() const
{
    return m_preset.unfocusedBackgroundImage.opacity;
}

QString TerminalSession::presetUnfocusedBackgroundImageStretchMode() const
{
    return m_preset.unfocusedBackgroundImage.stretchMode;
}

QString TerminalSession::presetUnfocusedBackgroundImageAlignment() const
{
    return m_preset.unfocusedBackgroundImage.alignment;
}

bool TerminalSession::backgroundTransparencySuppressed() const
{
    return m_backgroundTransparencySuppressed;
}

void TerminalSession::toggleBackgroundTransparency()
{
    if (m_backgroundTransparencySuppressed) {
        m_backgroundTransparencySuppressed = false;
        Q_EMIT backgroundTransparencySuppressedChanged();
        return;
    }

    const qreal configuredOpacity{m_preset.backgroundOpacity >= 0 ? m_preset.backgroundOpacity : m_settings->backgroundOpacity()};
    if (configuredOpacity < 1) {
        m_backgroundTransparencySuppressed = true;
        Q_EMIT backgroundTransparencySuppressedChanged();
    }
}

QString TerminalSession::presetPath() const
{
    return m_preset.path;
}

LaunchSettings TerminalSession::launchSettings() const
{
    return m_preset.launch;
}

bool TerminalSession::setCurrentPreset(const QString &name)
{
    auto preset = m_presets->preset(name);

    if (!preset) {
        return false;
    }

    updatePreset(std::move(*preset));

    return true;
}

void TerminalSession::refreshPreset()
{
    auto preset = m_presets->presetById(m_preset.id);

    if (!preset) {
        preset = m_presets->preset(m_presets->defaultPresetName());
    }

    Q_ASSERT(preset);
    updatePreset(std::move(*preset));
}

void TerminalSession::updatePreset(TerminalPreset preset)
{
    const bool retroEffectProfileChanged{m_preset.id != preset.id
                                         || m_preset.retroTerminalEffect != preset.retroTerminalEffect
                                         || m_preset.unfocusedRetroTerminalEffect != preset.unfocusedRetroTerminalEffect};
    const bool titleChanged{m_preset.name != preset.name || m_preset.tabTitle != preset.tabTitle
                            || m_preset.suppressApplicationTitle != preset.suppressApplicationTitle};
    const bool changed{m_preset.name != preset.name || m_preset.colorScheme != preset.colorScheme || m_preset.lightColorScheme != preset.lightColorScheme
                       || m_preset.darkColorScheme != preset.darkColorScheme || m_preset.unfocusedColorScheme != preset.unfocusedColorScheme
                       || m_preset.unfocusedLightColorScheme != preset.unfocusedLightColorScheme
                       || m_preset.unfocusedDarkColorScheme != preset.unfocusedDarkColorScheme || m_preset.fontFamily != preset.fontFamily
                       || m_preset.fontWeight != preset.fontWeight || m_preset.fontFeatures != preset.fontFeatures || m_preset.fontAxes != preset.fontAxes
                       || !qFuzzyCompare(m_preset.fontPointSize + 1, preset.fontPointSize + 1)
                       || !qFuzzyCompare(m_preset.backgroundOpacity + 2, preset.backgroundOpacity + 2)
                       || !qFuzzyCompare(m_preset.unfocusedBackgroundOpacity + 2, preset.unfocusedBackgroundOpacity + 2)
                       || m_preset.padding != preset.padding || m_preset.scrollbarState != preset.scrollbarState
                       || m_preset.intenseTextStyle != preset.intenseTextStyle
                       || m_preset.cursorShape != preset.cursorShape || m_preset.cursorHeight != preset.cursorHeight
                       || m_preset.unfocusedCursorShape != preset.unfocusedCursorShape
                       || m_preset.unfocusedCursorHeight != preset.unfocusedCursorHeight
                       || m_preset.tabColor != preset.tabColor
                       || m_preset.tabTitle != preset.tabTitle
                       || m_preset.suppressApplicationTitle != preset.suppressApplicationTitle
                       || m_preset.backgroundImage != preset.backgroundImage
                       || m_preset.unfocusedBackgroundImageOverride != preset.unfocusedBackgroundImageOverride
                       || m_preset.unfocusedBackgroundImage != preset.unfocusedBackgroundImage
                       || m_preset.useAcrylic != preset.useAcrylic || m_preset.unfocusedUseAcrylic != preset.unfocusedUseAcrylic
                       || m_preset.retroTerminalEffect != preset.retroTerminalEffect
                       || m_preset.unfocusedRetroTerminalEffect != preset.unfocusedRetroTerminalEffect};
    m_preset = std::move(preset);

    if (retroEffectProfileChanged && m_retroTerminalEffectOverride != -1) {
        m_retroTerminalEffectOverride = -1;
        Q_EMIT retroTerminalEffectOverrideChanged();
    }

    if (changed) {
        Q_EMIT currentPresetChanged();
    }
    if (titleChanged)
        Q_EMIT this->titleChanged();
}

QString TerminalSession::title() const
{
    if(m_outputWatchTitle)return *m_outputWatchTitle;
    if (!m_customTitle.isEmpty())
        return m_customTitle;
    if (suppressApplicationTitle())
        return m_preset.tabTitle.isEmpty() ? m_preset.name : m_preset.tabTitle;
    if (m_pendingTitle)
        return *m_pendingTitle;
    if (!hasApplicationTitle() && !m_preset.tabTitle.isEmpty())
        return m_preset.tabTitle;
    return m_titleFormatter.text();
}

void TerminalSession::setInitialTitle(const QString &initialTitle)
{
    if (state() != State::NotStarted || !m_customTitle.isEmpty() || hasApplicationTitle()) {
        return;
    }

    // Avoid flashing the launch title before the new shell supplies its own.
    m_pendingTitle = initialTitle;

    Q_EMIT titleChanged();
}

void TerminalSession::finishPendingTitle()
{
    if (m_pendingTitle) {
        m_pendingTitle.reset();
        Q_EMIT titleChanged();
    }
}

QString TerminalSession::iconName() const
{
    if (m_attention) {
        return QStringLiteral("notifications");
    }

    if (state() == State::Failed || (!isFinished() && progressState() == ProgressState::Error)) {
        return QStringLiteral("dialog-error");
    }

    if (!isFinished() && progressState() == ProgressState::Paused) {
        return QStringLiteral("media-playback-pause");
    }

    if (m_recording) {
        return m_recordingPaused ? QStringLiteral("media-playback-pause") : QStringLiteral("media-record");
    }

    if (m_privatePane) {
        return QStringLiteral("security-high");
    }

    if (isReadOnly()) {
        return QStringLiteral("object-locked");
    }

    if (m_commandFailureWatch || monitorActivity() || monitorSilence() || m_exitWatch != 0 || hasArmedOutputRule()) {
        return QStringLiteral("notifications-symbolic");
    }

    if (commandTracking()) return QStringLiteral("view-history");
    return isFinished() ? QStringLiteral("dialog-ok-apply") : QString{};
}

void TerminalSession::updateTitleFormat()
{
    m_titleFormatter.setFormat(hasSshInfo() ? m_settings->remoteTitleFormat() : m_settings->titleFormat());
}

QString TerminalSession::customTitle() const
{
    return m_customTitle;
}

void TerminalSession::setCustomTitle(const QString &newTitle)
{
    QString cleaned{newTitle.simplified().left(128)};

    for (QChar &character : cleaned) {
        if (character.category() == QChar::Other_Control || character.isNonCharacter()) {
            character = QLatin1Char(' ');
        }
    }

    const bool replacedWatchTitle=m_outputWatchTitle.has_value();
    m_outputWatchTitle.reset();
    if (m_customTitle == cleaned) {
        if(replacedWatchTitle)Q_EMIT titleChanged();
        return;
    }

    m_customTitle = cleaned;
    m_pendingTitle.reset();

    Q_EMIT titleChanged();
}

void TerminalSession::setOutputWatchTitle(const QString &title)
{
    QString cleaned{title.simplified().left(128)};
    for(QChar &character:cleaned){
        if(character.category()==QChar::Other_Control||character.isNonCharacter())character=QLatin1Char(' ');
    }
    if(cleaned.isEmpty()||(m_outputWatchTitle&&*m_outputWatchTitle==cleaned))return;
    m_outputWatchTitle=std::move(cleaned);
    Q_EMIT titleChanged();
}

void TerminalSession::clearOutputWatchTitle()
{
    if(!m_outputWatchTitle)return;
    m_outputWatchTitle.reset();
    Q_EMIT titleChanged();
}

void TerminalSession::setOutputWatchStatus(const QString &status,const QString &indicatorColor,const QString &textColor)
{
    QString cleaned{status.simplified().left(128)};
    for(QChar &character:cleaned){
        if(character.category()==QChar::Other_Control||character.isNonCharacter())character=QLatin1Char(' ');
    }
    if(cleaned.isEmpty()){
        clearOutputWatchStatus();
        return;
    }
    const auto safeIndicator=indicatorColor.toLower();
    const auto safeTextColor=textColor.toLower();
    if(m_outputWatchStatusText==cleaned&&m_outputWatchStatusIndicatorColor==safeIndicator
       &&m_outputWatchStatusTextColor==safeTextColor)return;
    m_outputWatchStatusText=std::move(cleaned);
    m_outputWatchStatusIndicatorColor=safeIndicator;
    m_outputWatchStatusTextColor=safeTextColor;
    Q_EMIT outputWatchStatusChanged();
}

bool TerminalSession::clearOutputWatchStatus()
{
    if(m_outputWatchStatusText.isEmpty()&&m_outputWatchStatusIndicatorColor.isEmpty()&&m_outputWatchStatusTextColor.isEmpty())return false;
    m_outputWatchStatusText.clear();
    m_outputWatchStatusIndicatorColor.clear();
    m_outputWatchStatusTextColor.clear();
    Q_EMIT outputWatchStatusChanged();
    return true;
}

bool TerminalSession::setOutputWatchUserVariable(const QString &name,const QString &value)
{
    if(privatePane()||state()!=State::Running||!WorkflowStore::validWatchUserVariableName(name)||value.size()>2048)return false;
    QString safeValue=value;
    for(QChar &character:safeValue){
        const auto code=character.unicode();
        if(character.category()==QChar::Other_Control||character.isNonCharacter()||code==0x2028||code==0x2029)
            character=QLatin1Char(' ');
    }
    if(!WorkflowStore::validText(safeValue))return false;
    if(!m_userVariables.contains(name)&&m_userVariables.size()>=128)return false;
    if(m_userVariables.contains(name)&&m_userVariables.value(name).toString()==safeValue)return true;
    m_userVariables.insert(name,safeValue);
    Q_EMIT userVariablesChanged();
    return true;
}

void TerminalSession::clearOutputWatchUserVariables()
{
    if(m_userVariables.isEmpty())return;
    m_userVariables.clear();
    Q_EMIT userVariablesChanged();
}

bool TerminalSession::clearUserVariables()
{
    if(privatePane()||m_userVariables.isEmpty())return false;
    clearOutputWatchUserVariables();
    return true;
}

QString TerminalSession::launchContainerId() const
{
    return m_launchContainerId;
}

void TerminalSession::setLaunchContainerId(const QString &id)
{
    m_launchContainerId = id;
}

bool TerminalSession::attention() const
{
    return m_attention;
}

void TerminalSession::setAttention(bool newAttention)
{
    if (m_attention == newAttention) {
        return;
    }

    m_attention = newAttention;

    Q_EMIT attentionChanged();
}

bool TerminalSession::hasUnreadOutput() const
{
    return m_unreadOutput;
}

void TerminalSession::setUnreadOutput(bool unread)
{
    if (m_unreadOutput == unread) {
        return;
    }

    m_unreadOutput = unread;

    Q_EMIT unreadOutputChanged();
}

bool TerminalSession::privatePane() const
{
    return m_privatePane;
}

void TerminalSession::setPrivatePane(bool enabled)
{
    if (m_privatePane != enabled) {
        if (enabled) {
            clearOutputWatchTitle();
            clearOutputWatchStatus();
            clearOutputWatchUserVariables();
            if (m_recording) {
                finishRecording(false);
            }
            setExitWatch(0);
            clearOutputRules();
            resetOscEventSequence();
            stopCommandTracking();
            clearCommandTimeline();
            if (terminal()) {
                for (const auto &entry : std::as_const(m_marks)) {
                    removeScrollbackMark(entry.toMap().value(QStringLiteral("id")).toString().toULongLong());
                }
            }
            m_marks.clear();
            m_capturedOutput.clear();
            m_programMarksEnabled=false;
        }
        m_privatePane = enabled;
        m_observedForegroundJobId=foregroundCommandId();
        m_observedForegroundJob=foregroundCommandName();
        m_observedTerminalUser=localUserName();
        m_observedTerminalHost=localHostName();
        m_terminalIdentityBaselinePending=true;
        m_outputIdleClock.restart();
        Q_EMIT marksChanged();
        Q_EMIT capturedOutputChanged();
        Q_EMIT privatePaneChanged();
        Q_EMIT iconNameChanged();
    }
}

bool TerminalSession::activityOnce() const
{
    return m_activityOnce;
}

void TerminalSession::setActivityOnce(bool enabled)
{
    enabled &= state() == State::Running;
    if (m_activityOnce != enabled) {
        m_activityOnce = enabled;
        setMonitorActivity(enabled);
        Q_EMIT onceChanged();
    }
}

bool TerminalSession::silenceOnce() const
{
    return m_silenceOnce;
}

void TerminalSession::setSilenceOnce(bool enabled)
{
    enabled &= state() == State::Running;
    if (m_silenceOnce != enabled) {
        m_silenceOnce = enabled;
        setMonitorSilence(enabled);
        Q_EMIT onceChanged();
    }
}

bool TerminalSession::holdOpen() const
{
    return m_holdOpen;
}

void TerminalSession::setHoldOpen(bool hold)
{
    m_holdOpen = hold;
}
}
