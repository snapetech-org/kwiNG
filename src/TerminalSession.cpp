// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "TerminalSession.h"
#include <QSettings>
#include "PaneNode.h"
#include "WorkflowStore.h"
#include <QDateTime>
#include <QUrl>
#include "settings/TerminalSettings.h"

#include <KLocalizedString>
#include <QCoreApplication>
#include <QAbstractButton>
#include <QApplication>
#include <QBuffer>
#include <QClipboard>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QProcess>
#include <QPointer>
#include <QMessageBox>
#include <QMimeData>
#include <QImageReader>
#include <QPixmap>
#include <QPushButton>
#include <QThread>
#include <QTimer>
#include <QVector>
#include <algorithm>
#include <utility>

namespace Kwi
{
namespace
{
constexpr qsizetype MaxCoprocessPipeBytes{64 * 1024};
constexpr qsizetype MaxCoprocessExpandedBytes{4 * 1024};
constexpr qsizetype MaxTerminalClipboardReadBytes{64 * 1024 * 1024};

std::optional<QStringList> outputWatchProcessArguments(const QString &command, const QStringList &captures)
{
    if (command.toUtf8().size() > 1024) return std::nullopt;
    const auto arguments = QProcess::splitCommand(command);
    if (arguments.isEmpty() || arguments.size() > 32 || arguments.constFirst().isEmpty()) return std::nullopt;
    static const QRegularExpression captureToken(QStringLiteral(R"(\{[0-9]\})"));
    if (captureToken.match(arguments.constFirst()).hasMatch()) return std::nullopt;

    QStringList expanded;
    expanded.reserve(arguments.size());
    qsizetype totalBytes = 0;
    for (const auto &argument : arguments) {
        QString value;
        value.reserve(argument.size());
        for (qsizetype index = 0; index < argument.size(); ++index) {
            if (argument[index] == QLatin1Char('{') && index + 2 < argument.size()
                && argument[index + 1] >= QLatin1Char('0') && argument[index + 1] <= QLatin1Char('9')
                && argument[index + 2] == QLatin1Char('}')) {
                const auto capture = captures.value(argument[index + 1].digitValue());
                if (capture.contains(QChar::Null)) return std::nullopt;
                value.append(capture);
                index += 2;
            } else if (argument[index] == QLatin1Char('{') || argument[index] == QLatin1Char('}')) {
                return std::nullopt;
            } else {
                value.append(argument[index]);
            }
            if (value.toUtf8().size() > MaxCoprocessExpandedBytes) return std::nullopt;
        }
        totalBytes += value.toUtf8().size();
        if (totalBytes > MaxCoprocessExpandedBytes) return std::nullopt;
        expanded.append(std::move(value));
    }
    if (expanded.constFirst().isEmpty()) return std::nullopt;
    return expanded;
}

QString safeRemoteDirectoryPath(const QString &path)
{
    if (path.isEmpty() || path.toUtf8().size() > 4096) return {};
    const char driveLetter = path.at(0).toLatin1();
    const bool windowsDrive = path.size() >= 3
        && ((driveLetter >= 'A' && driveLetter <= 'Z') || (driveLetter >= 'a' && driveLetter <= 'z'))
        && path.at(1) == QLatin1Char(':')
        && (path.at(2) == QLatin1Char('/') || path.at(2) == QLatin1Char('\\'));
    if (!path.startsWith(QLatin1Char('/')) && !windowsDrive) return {};
    QString normalizedPath = path;
    normalizedPath.replace(QLatin1Char('\\'), QLatin1Char('/'));
    if (windowsDrive) normalizedPath.prepend(QLatin1Char('/'));
    for (const QChar character : normalizedPath) {
        if (character.isNull() || character.isNonCharacter() || character.category() == QChar::Other_Control
            || character.category() == QChar::Other_Format) return {};
    }
    const auto components = normalizedPath.split(QLatin1Char('/'));
    if (components.contains(QStringLiteral(".")) || components.contains(QStringLiteral(".."))) return {};
    return normalizedPath;
}

QString remoteDirectoryUrl(const QString &path, const QString &host)
{
    if (host.isEmpty() || host.contains(QLatin1Char('/')) || host.contains(QLatin1Char('@'))) return {};
    for (const QChar character : host) {
        const auto value = character.unicode();
        const bool asciiLetterOrDigit = (value >= 'A' && value <= 'Z') || (value >= 'a' && value <= 'z')
            || (value >= '0' && value <= '9');
        if (!asciiLetterOrDigit && value != '.' && value != '-' && value != '_' && value != ':' && value != '['
            && value != ']') return {};
    }
    QUrl url;
    url.setScheme(QStringLiteral("file"));
    url.setHost(host);
    url.setPath(path);
    if (!url.isValid() || url.host().isEmpty() || !url.userInfo().isEmpty()
        || !url.query().isEmpty() || !url.fragment().isEmpty()) return {};
    const auto encoded = url.toString(QUrl::FullyEncoded);
    return encoded.size() <= 4096 ? encoded : QString{};
}

QString clipboardTextPreview(QString text)
{
    for (QChar &character : text) {
        if (character.isNonCharacter() || character == QLatin1Char('<') || character == QLatin1Char('>') || character == QLatin1Char('&')
            || character.category() == QChar::Other_Format
            || (character.category() == QChar::Other_Control && character != QLatin1Char('\n') && character != QLatin1Char('\r')
                && character != QLatin1Char('\t'))) {
            if (character == QLatin1Char('<')) character = QChar(0x2039);
            else if (character == QLatin1Char('>')) character = QChar(0x203A);
            else if (character == QLatin1Char('&')) character = QChar(0xFF06);
            else character = QLatin1Char(' ');
        }
    }
    text.replace(QLatin1Char('\r'), QLatin1Char(' '));
    text.replace(QLatin1Char('\n'), QLatin1Char(' '));
    if (text.size() > 240) {
        text.truncate(240);
        if (!text.isEmpty() && text.back().isHighSurrogate()) text.chop(1);
        text.append(QChar(0x2026));
    }
    return text;
}
}

TerminalSession::TerminalSession(TerminalSettings *settings, TerminalPresets *presets, QObject *parent)
    : Session{parent}
    , m_settings{settings}
    , m_presets{presets}
{
    Q_ASSERT(settings && presets);
    Session::setClipboardReadHandler([this](const GhosttyQt::ClipboardReadRequest &request) { return readTerminalClipboard(request); });
    refreshPreset();
    setSilenceSeconds(settings->silenceSeconds());
    Session::setSixelScrollsRight(effectiveSixelScrollsRight());

    connect(settings, &TerminalSettings::scrollbackLinesChanged, this, [this] {
        if (m_preset.scrollbackLines == -2) setScrollbackLines(m_settings->scrollbackLines());
    });
    connect(settings, &TerminalSettings::sixelScrollsRightChanged, this, [this] {
        Session::setSixelScrollsRight(effectiveSixelScrollsRight());
    });
    connect(settings, &TerminalSettings::silenceSecondsChanged, this, [this] {
        setSilenceSeconds(m_settings->silenceSeconds());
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
    m_elevationAccent = QSettings().value(QStringLiteral("Elevation/accent"), true).toBool();
    connect(this, &Session::foregroundCommandChanged, this, &TerminalSession::refreshPrivilege);
    connect(this, &Session::foregroundCommandChanged, this, [this] {
        const auto previous = m_lastForegroundCommandName;
        const auto current = foregroundCommandName();
        if (previous == current) return;
        m_lastForegroundCommandName = current;
        if (!previous.isEmpty()) matchEventOutputRules(QStringLiteral("foreground-job-ended"), previous);
        if (!current.isEmpty()) matchEventOutputRules(QStringLiteral("foreground-job-started"), current);
        updateOutputWatchIdleInhibition();
    });
    connect(this, &Session::processInfoChanged, this, &TerminalSession::updateOutputWatchIdleInhibition);
    connect(this, &Session::alternateScreenChanged, this, &TerminalSession::refreshPrivilege);
    connect(this, &Session::stateChanged, this, [this] {
        if (state() == State::Starting || isFinished()) {
            m_commands.resetContext();
            clearReportedSshIdentity();
            if (!m_reportedRemoteDirectoryUrl.isEmpty()) {
                m_reportedRemoteDirectoryUrl.clear();
                Q_EMIT remoteWorkingDirectoryChanged();
            }
        }
        if (state() == State::Starting) m_lastReportedLocalDirectory = workingDirectory();
        if (state() == State::Starting || isFinished()) stopOutputWatchCoprocess();
        if (state() == State::Starting) m_progressBarWasVisible = false;
        updateOutputWatchIdleInhibition();
        refreshPrivilege();
    });
    connect(this, &Session::outputChunkReceived, this, [this](const QByteArray &bytes) {
        m_outputRowCheckpoints.clear();
        m_directoryUrlBeforeChunk = !m_reportedRemoteDirectoryUrl.isEmpty() ? m_reportedRemoteDirectoryUrl
            : terminal() ? terminal()->workingDirectoryUrl() : QString{};
        m_localDirectoryBeforeChunk = commandHistoryDirectory();
        if (privatePane() || !m_outputWatchCoprocess || m_outputWatchCoprocessStopping || bytes.isEmpty()) return;
        const auto queuedBytes = m_outputWatchCoprocessPendingInput.size() + m_outputWatchCoprocess->bytesToWrite();
        if (bytes.size() > MaxCoprocessPipeBytes || queuedBytes > MaxCoprocessPipeBytes - bytes.size()) {
            stopOutputWatchCoprocess();
        } else if (m_outputWatchCoprocess->state() == QProcess::Starting) {
            m_outputWatchCoprocessPendingInput.append(bytes);
        } else if (m_outputWatchCoprocess->state() != QProcess::Running
            || m_outputWatchCoprocess->write(bytes) != bytes.size()) {
            stopOutputWatchCoprocess();
        }
    });
    connect(this, &Session::sshInfoChanged, this, &TerminalSession::refreshPrivilege);
    connect(this, &Session::sshInfoChanged, this, &TerminalSession::updateTitleFormat);
    connect(this, &Session::sshInfoChanged, this, &TerminalSession::remoteWorkingDirectoryChanged);
    connect(this, &Session::sshInfoChanged, this, &TerminalSession::commandTimelineChanged);
    if (terminal()) {
        connect(terminal(), &GhosttyQt::Terminal::workingDirectoryChanged, this, [this] {
            m_reportedRemoteDirectoryUrl.clear();
            m_commands.clearRemoteDirectoryUrl();
            Q_EMIT remoteWorkingDirectoryChanged();
        });
    }
    connect(this, &Session::sshInfoChanged, this, [this] {
        const auto host = hasSshInfo() ? sshHostName() : QString{};
        const auto user = hasSshInfo() ? sshUserName() : QString{};
        if (host != m_lastSshHostName) {
            if (!m_reportedRemoteDirectoryUrl.isEmpty()) {
                m_reportedRemoteDirectoryUrl.clear();
                m_commands.clearRemoteDirectoryUrl();
            }
            m_lastSshHostName = host;
            if (!host.isEmpty()) matchEventOutputRules(QStringLiteral("host-changed"), host);
        }
        if (user != m_lastSshUserName) {
            m_lastSshUserName = user;
            if (!user.isEmpty()) matchEventOutputRules(QStringLiteral("user-changed"), user);
        }
    });
    connect(this, &Session::exitStatusChanged, this, &TerminalSession::iconNameChanged);
    connect(this, &Session::progressChanged, this, &TerminalSession::iconNameChanged);
    connect(this, &Session::bell, this, [this] {
        if (!m_suppressOutputWatchBell) matchEventOutputRules(QStringLiteral("bell"), QStringLiteral("bell"));
    });
    connect(this, &Session::workingDirectoryChanged, this, [this](const QString &directory) {
        if (!hasSshInfo() && m_lastReportedLocalDirectory != directory) {
            m_lastReportedLocalDirectory = directory;
            Q_EMIT commandTimelineChanged();
        }
        matchEventOutputRules(QStringLiteral("directory-changed"), directory);
    });
    connect(this, &Session::progressChanged, this, [this] {
        const bool visible = progressState() != ProgressState::None;
        if (visible == m_progressBarWasVisible) return;
        m_progressBarWasVisible = visible;
        matchEventOutputRules(QStringLiteral("progress-changed"),
            visible ? QStringLiteral("appeared") : QStringLiteral("disappeared"));
    });
    connect(this, &Session::notificationRequested, this, [this](const QString &title, const QString &body) {
        matchEventOutputRules(QStringLiteral("notification-posted"), title + QLatin1Char('\n') + body);
    });
    m_outputWatchSilenceTimer.setInterval(1000);
    m_outputWatchSilenceTimer.setTimerType(Qt::CoarseTimer);
    connect(&m_outputWatchSilenceTimer, &QTimer::timeout, this, [this] {
        if (privatePane() || state() != State::Running) return;
        if (m_outputWatchSilenceClock.isValid()) {
            matchEventOutputRules(QStringLiteral("silence"), QString::number(m_outputWatchSilenceClock.elapsed() / 1000));
        }
        if (commandTracking()) {
            const auto entries = m_commands.entries();
            if (!entries.isEmpty()) {
                const auto command = entries.first().toMap();
                if (command.value(QStringLiteral("running")).toBool()) {
                    QString commandName = foregroundCommandName();
                    if (command.value(QStringLiteral("commandCaptured")).toBool()
                        && !command.value(QStringLiteral("commandTruncated")).toBool()) {
                        const auto captured = command.value(QStringLiteral("command")).toString();
                        if (!captured.isEmpty()) commandName = captured;
                    }
                    matchEventOutputRules(QStringLiteral("long-running-command"),
                        QString::number(command.value(QStringLiteral("duration")).toLongLong() / 1000), commandName);
                }
            }
        }
    });
    connect(this, &Session::outputReceived, this, [this] {
        if (m_outputWatchSilenceClock.isValid()) {
            const auto idleSeconds = QString::number(m_outputWatchSilenceClock.elapsed() / 1000);
            matchEventOutputRules(QStringLiteral("activity-after-idle"), idleSeconds);
            for (auto &rule : m_outputRules) {
                if (rule.eventType == QStringLiteral("silence")) rule.lastAlert = -1;
            }
            m_outputWatchSilenceClock.restart();
        }
        refreshOutputWatchSilence();
    });
    connect(this, &Session::readOnlyChanged, this, &TerminalSession::iconNameChanged);
    connect(this, &Session::readOnlyChanged, this, [this] {
        if (isReadOnly()) stopOutputWatchCoprocess();
    });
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
    connect(this, &TerminalSession::attentionChanged, this, &TerminalSession::iconNameChanged);
    connect(&m_titleFormatter, &SessionTitleFormatter::textChanged, this, [this] {
        if (m_customTitle.isEmpty() && (!m_pendingTitle || hasApplicationTitle())) {
            m_pendingTitle.reset();
            Q_EMIT titleChanged();
        }
    });
    connect(this, &Session::outputReceived, this, &TerminalSession::finishPendingTitle);
    connect(this,&Session::programMarkRequested,this,[this]{
        if(!m_programMarksEnabled||privatePane()||alternateScreen()||!terminal())return;
        int programMarks=0;QString oldest;
        for(const auto &entry:std::as_const(m_marks)){
            const auto mark=entry.toMap();
            if(!mark.value(QStringLiteral("program")).toBool())continue;
            if(oldest.isEmpty())oldest=mark.value(QStringLiteral("id")).toString();
            ++programMarks;
        }
        if(programMarks>=16||m_marks.size()>=64){
            if(oldest.isEmpty())return; // no application mark may displace a user mark
            removeMark(oldest);
        }
        const auto id=createProgramMark();
        if(!id)return;
        m_marks.append(QVariantMap{{QStringLiteral("id"),QString::number(id)},
            {QStringLiteral("name"),i18n("Application bookmark %1",++m_programMarkSequence)},
            {QStringLiteral("note"),QString{}},{QStringLiteral("program"),true},
            {QStringLiteral("created"),QDateTime::currentDateTime().toString(Qt::ISODate)}});
        Q_EMIT marksChanged();
    });
    connect(this, &Session::stateChanged, this, [this] {
        if (isFinished()) {
            finishPendingTitle();
            clearOutputWatchEffects();
        }
    });

    connect(this, &Session::outputChunkReceived, this, [this](const QByteArray &bytes) {
        if(m_recording&&!m_recordingPaused){
            const int segment=m_recording->segment();
            if(!m_recording->append(bytes))finishRecording(true);
            else if(m_recording->segment()!=segment){
                m_recordingStatus=i18n("Timestamped output capture · segment %1 (earlier segments saved).",m_recording->segment());
                Q_EMIT recordingChanged();
            }
        }
    });
    connect(this, &Session::outputRowCheckpoint, this, [this](int lineIndex, int physicalRow, bool exact) {
        if (lineIndex < 0 || lineIndex > 4096) return;
        if (m_outputRowCheckpoints.size() <= lineIndex) m_outputRowCheckpoints.resize(lineIndex + 1);
        m_outputRowCheckpoints[lineIndex] = {physicalRow, exact};
    });
    connect(this, &Session::outputChunkProcessed, this, [this](const QByteArray &bytes) {
        matchOutputRules(bytes);
        m_outputRowCheckpoints.clear();
        const auto previousContext = m_commands.context().revision;
        const auto previousEntriesIntoPrivilege = m_commands.context().privilegeEntries;
        bool failed = false;
        const auto previousEntries = commandTracking() ? m_commands.entries() : QVariantList{};
        bool promptDetected=false;
        CommandTimeline::CustomEscapes customEscapes;
        const bool observesCustomOsc = !privatePane()
            && std::any_of(m_outputRules.cbegin(), m_outputRules.cend(), [](const OutputRule &rule) {
                return rule.armed && (rule.eventType == QStringLiteral("custom-escape-sequence")
                    || rule.eventType == QStringLiteral("variable-changed"));
            });
        const bool observesControlStrings = !privatePane()
            && std::any_of(m_outputRules.cbegin(), m_outputRules.cend(), [](const OutputRule &rule) {
                return rule.armed && rule.eventType == QStringLiteral("custom-control-string");
            });
        const QString sshUser = effectiveSshUserName();
        const QString sshHost = effectiveSshHostName();
        const bool remoteSsh = hasSshInfo() || !sshHost.isEmpty();
        const QString previousHistoryDirectory = commandHistoryDirectory();
        bool syntheticPromptChanged = false;
        const bool changed = m_commands.feed(bytes, gridSize(), failed, &promptDetected,
            observesCustomOsc || observesControlStrings ? &customEscapes : nullptr,
            observesCustomOsc, observesControlStrings,
            remoteSsh ? QString{} : m_localDirectoryBeforeChunk, sshUser, sshHost,
            m_directoryUrlBeforeChunk, remoteSsh);
        if (m_reportPromptPending) {
            m_reportPromptPending = false;
            if (!privatePane() && !alternateScreen() && terminal() && !m_commands.hasNativePromptMarkers()) {
                const QByteArray semanticPrompt = QByteArrayLiteral("\x1b]133;A\a");
                if (terminal()->feed(semanticPrompt)) {
                    if (commandTracking()) m_commands.reportPromptBoundary();
                    syntheticPromptChanged = true;
                }
            }
        }
        const QString remoteDirectory = remoteSsh ? m_commands.remoteDirectoryUrl() : QString{};
        if (!remoteDirectory.isEmpty() && remoteDirectory != m_reportedRemoteDirectoryUrl) {
            m_reportedRemoteDirectoryUrl = remoteDirectory;
            Q_EMIT remoteWorkingDirectoryChanged();
        }
        if (!remoteSsh && !m_commands.localDirectory().isEmpty())
            m_lastReportedLocalDirectory = m_commands.localDirectory();
        if (!commandTracking() && previousHistoryDirectory != commandHistoryDirectory())
            Q_EMIT commandTimelineChanged();
        if(promptDetected&&!privatePane())matchEventOutputRules(QStringLiteral("prompt-detected"),{});
        if (!privatePane()) {
            for (const auto &escape : customEscapes) handleCustomEscapeSequence(escape);
        }
        if (m_commands.context().privilegeEntries != previousEntriesIntoPrivilege) Q_EMIT privilegeEntered();
        if (m_commands.context().revision != previousContext) refreshPrivilege();
        if (!privatePane() && commandTracking()) {
            const auto &before = previousEntries;
            const QString previousLatestId = before.isEmpty() ? QString{} : before.first().toMap().value(QStringLiteral("id")).toString();
            if (changed) {
                updateCommandCompletionWatch(previousLatestId);
                const auto after=m_commands.entries();
                bool failureDispatched=false;
                for(const auto &entry:after){
                    const auto completed=entry.toMap();
                    if(completed.value(QStringLiteral("running")).toBool())continue;
                    const auto id=completed.value(QStringLiteral("id")).toString();
                    const auto previous=std::find_if(before.cbegin(),before.cend(),[&](const QVariant &candidate){
                        return candidate.toMap().value(QStringLiteral("id")).toString()==id;
                    });
                    if(previous!=before.cend()&&!previous->toMap().value(QStringLiteral("running")).toBool())continue;
                    if (m_settings->persistCommandHistory()
                        && completed.value(QStringLiteral("commandCaptured")).toBool()
                        && !completed.value(QStringLiteral("privilegeBoundary")).toBool()) {
                        m_settings->rememberCommandHistory(completed.value(QStringLiteral("command")).toString(),
                            completed.value(QStringLiteral("directory")).toString(), completed.value(QStringLiteral("sshUser")).toString(),
                            completed.value(QStringLiteral("sshHost")).toString(), completed.value(QStringLiteral("remoteDirectory")).toString());
                    }
                    const int status=completed.value(QStringLiteral("status"), -1).toInt();
                    const auto value=status<0?QStringLiteral("unknown"):QString::number(status);
                    matchEventOutputRules(QStringLiteral("command-finished"),value);
                    if(status>0){
                        matchEventOutputRules(QStringLiteral("command-failed"),value);
                        failureDispatched=true;
                    }
                }
                if(failed&&!failureDispatched)matchEventOutputRules(QStringLiteral("command-failed"),QStringLiteral("unknown"));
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
            if (changed || failed || syntheticPromptChanged) Q_EMIT commandTimelineChanged();
        }
    });
    connect(this, &Session::gridSizeChanged, this, [this] {
        if (m_recording && !m_recordingPaused && !m_recording->resize(gridSize())) {
            finishRecording(true);
        }
    });
    connect(this, &Session::stateChanged, this, [this] {
        if (state() != State::Running && commandTracking()) stopCommandTracking();
        if (state() != State::Running && m_recording) {
            finishRecording(false);
        }
        if (state() == State::Closing) {
            setExitWatch(0);
        }
        if (state() != State::Running) {
            bool disarmedTextRule=false;
            for(auto &rule:m_outputRules)if(rule.eventType.isEmpty()&&rule.armed){rule.armed=false;disarmedTextRule=true;}
            if(disarmedTextRule){
                resetWatchProgress();
                Q_EMIT outputRulesChanged();
                Q_EMIT iconNameChanged();
            }
        }
        refreshOutputWatchSilence();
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
        matchEventOutputRules(QStringLiteral("session-ended"),QString::number(code));
        clearOutputWatchEffects();
        bool disarmedEventRule = false;
        for (auto &rule : m_outputRules) {
            if (!rule.eventType.isEmpty() && rule.armed) {
                rule.armed = false;
                disarmedEventRule = true;
            }
        }
        if (disarmedEventRule) {
            Q_EMIT outputRulesChanged();
            Q_EMIT iconNameChanged();
        }
        refreshOutputWatchSilence();
    });
    m_reconnectTimer.setInterval(1000);
    m_reconnectTimer.setTimerType(Qt::PreciseTimer);
    connect(&m_reconnectTimer, &QTimer::timeout, this, [this] {
        if (!canRetryReconnect()) {
            cancelReconnect();
        } else if (--m_reconnectSeconds == 0) {
            restartSsh();
        } else {
            updateReconnectCountdown();
        }
    });
    connect(this, &Session::stateChanged, this, [this] {
        if (!m_reconnectLaunch) return;
        if (state() == State::Starting) {
            if (executable() != m_reconnectLaunch->program || arguments() != m_reconnectLaunch->arguments) {
                cancelReconnect();
                return;
            }
            m_reconnectTimer.stop();
            m_reconnectAge.invalidate();
            m_reconnectStatus = i18n("Opening a fresh SSH shell. Earlier commands are not replayed.");
            Q_EMIT reconnectChanged();
        } else if (state() == State::Running) {
            m_reconnectAge.start();
            m_reconnectStatus = i18n("Automatic SSH reconnect is on.");
            Q_EMIT reconnectChanged();
        } else if (state() == State::Closing || state() == State::Failed) {
            cancelReconnect();
        }
    });
    connect(this, &TerminalSession::privatePaneChanged, this, [this] {
        if (privatePane()) cancelReconnect();
    });
    connect(this, &Session::exited, this, [this](int code) {
        if (!m_reconnectLaunch) return;
        if (code != 255 || !canRetryReconnect()) {
            cancelReconnect();
            return;
        }
        const auto elapsed = m_reconnectAge.isValid() ? m_reconnectAge.elapsed() : 0;
        // A brief failure may be authentication or host policy. Never loop on the initial failure.
        if (elapsed >= 60000) m_reconnectAttempts = 0;
        if (m_reconnectAttempts == 0 && elapsed < 10000) {
            m_reconnectStatus = i18n("SSH exited early (255). Check the host and authentication before retrying.");
        } else if (m_reconnectAttempts >= 3) {
            m_reconnectStatus = i18n("SSH reconnect stopped after three attempts. You can retry when the host is available.");
        } else {
            m_reconnectSeconds = 2 << m_reconnectAttempts++;
            m_reconnectTimer.start();
            updateReconnectCountdown();
            return;
        }
        Q_EMIT reconnectChanged();
    });
    updateTitleFormat();
    m_titleFormatter.setSession(this);
}

void TerminalSession::setSshReconnect(const TerminalLaunch &launch)
{
    if (isActive() || privatePane()) return;
    m_reconnectTimer.stop();
    m_reconnectLaunch = launch;
    m_reconnectAttempts = 0;
    m_reconnectStatus = i18n("Automatic SSH reconnect is on.");
    Q_EMIT reconnectChanged();
}

void TerminalSession::updateReconnectCountdown()
{
    m_reconnectStatus = i18np("SSH disconnected (255). Opening a fresh shell in %1 second (attempt %2 of 3).",
                              "SSH disconnected (255). Opening a fresh shell in %1 seconds (attempt %2 of 3).",
                              m_reconnectSeconds, m_reconnectAttempts);
    Q_EMIT reconnectChanged();
}

bool TerminalSession::canRetryReconnect() const
{
    return m_reconnectLaunch && !privatePane() && state() == State::Exited && exitCode() == 255;
}

void TerminalSession::restartSsh()
{
    m_reconnectTimer.stop();
    if (!canRetryReconnect()) return;
    const auto recipe = *m_reconnectLaunch;
    if (!start(recipe)) cancelReconnect();
}

void TerminalSession::retryReconnect()
{
    if (!canRetryReconnect()) return;
    m_reconnectAttempts = 0;
    restartSsh();
}

void TerminalSession::cancelReconnect()
{
    if (!m_reconnectLaunch && !m_reconnectTimer.isActive()) return;
    m_reconnectTimer.stop();
    m_reconnectLaunch.reset();
    m_reconnectStatus.clear();
    Q_EMIT reconnectChanged();
}

TerminalSession::~TerminalSession()
{
    releaseOutputWatchIdleInhibition(false);
    if (m_recording) {
        (void)m_recording->finish();
    }
}

bool TerminalSession::startCommandTracking(bool captureOutput, bool captureCommandText)
{
    if (privatePane() || state() != State::Running || commandTracking()) return false;
    m_commands.start(captureOutput, captureCommandText);
    refreshOutputWatchSilence();
    Q_EMIT commandTimelineChanged();
    Q_EMIT iconNameChanged();
    return true;
}
void TerminalSession::stopCommandTracking()
{
    m_commands.stop();
    m_commandFailureWatch = false;
    m_commandCompletionWatch = false;
    m_commandCompletionWatchId.clear();
    bool disarmedEventRule = false;
    for (auto &rule : m_outputRules) {
        const bool requiresTracking = rule.eventType == QStringLiteral("prompt-detected")
            || rule.eventType == QStringLiteral("command-finished") || rule.eventType == QStringLiteral("command-failed")
            || rule.eventType == QStringLiteral("long-running-command");
        if (requiresTracking && rule.armed) {
            rule.armed = false;
            disarmedEventRule = true;
        }
    }
    refreshOutputWatchSilence();
    Q_EMIT commandTimelineChanged();
    Q_EMIT iconNameChanged();
    if (disarmedEventRule) Q_EMIT outputRulesChanged();
}
void TerminalSession::clearCommandTimeline()
{
    m_commands.clear();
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

bool TerminalSession::startRecording() { return beginRecording(false); }
bool TerminalSession::startTimestampedLog(bool confirmed) { return confirmed && beginRecording(true); }
bool TerminalSession::startRotatingLog(int segments,bool confirmed) { return confirmed&&segments>=2&&segments<=RecordingStore::MaxSegments&&beginRecording(true,segments); }
bool TerminalSession::beginRecording(bool wallClock,int segments)
{
    if (m_recording || privatePane() || state() != State::Running) {
        return false;
    }
    auto writer = std::make_unique<RecordingStore::Writer>();
    const auto recordingHost=hasSshInfo()?sshHostName():QString{};
    if (!writer->start(gridSize(),wallClock,segments,recordingHost)) {
        m_recordingStatus = i18n("Recording unavailable: check local storage and recording limits.");
        Q_EMIT recordingChanged();
        return false;
    }
    m_recording = std::move(writer);
    m_recordingPaused = false;
    setOutputBatchingEnabled(false);
    m_recordingStatus = segments>1 ? i18n("Capturing timestamped output · up to %1 segments.",segments) : wallClock ? i18n("Capturing output with UTC receipt timestamps.") : i18n("Recording incoming terminal output.");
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
    m_recordingStatus = pause ? i18n("Recording paused; new output is not captured.") : m_recording->wallClock() ? i18n("Capturing output with UTC receipt timestamps.") : i18n("Recording incoming terminal output.");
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

bool TerminalSession::saveRegexWatchRecipe(const QString &name,const QString &pattern,bool repeat,const QString &revision)
{
    return !privatePane()&&WorkflowStore::saveRegexWatchRecipe(name,pattern,repeat,revision);
}

bool TerminalSession::saveConfiguredRegexWatchRecipe(const QString &name,const QString &pattern,bool repeat,
    const QString &action,const QString &valueTemplate,const QString &variableName,bool stopProcessing,const QString &revision,
    bool instant,const QString &jobFilter)
{
    return !privatePane()&&WorkflowStore::saveRegexWatchRecipe(name,pattern,repeat,action,valueTemplate,variableName,
        stopProcessing,revision,instant,jobFilter);
}

bool TerminalSession::removeOutputWatchRecipe(const QString &name, const QString &revision)
{
    return !privatePane() && WorkflowStore::removeOutputWatchRecipe(name, revision);
}

bool TerminalSession::saveComposedOutputWatchRecipe(const QString &name,const QStringList &terms,const QString &mode,bool repeat,const QString &revision)
{
    return !privatePane() && WorkflowStore::saveComposedWatchRecipe(name,terms,mode,repeat,revision);
}

bool TerminalSession::saveConfiguredComposedOutputWatchRecipe(const QString &name,const QStringList &terms,const QString &mode,
    bool repeat,const QString &action,const QString &valueTemplate,const QString &variableName,bool stopProcessing,const QString &revision)
{
    return !privatePane()&&WorkflowStore::saveComposedWatchRecipe(name,terms,mode,repeat,action,valueTemplate,variableName,stopProcessing,revision);
}
bool TerminalSession::saveConfiguredEventWatchRecipe(const QString &name,const QString &eventType,const QString &eventFilter,bool repeat,
    const QString &action,const QString &valueTemplate,const QString &variableName,bool stopProcessing,const QString &revision)
{
    return !privatePane()&&WorkflowStore::saveEventWatchRecipe(name,eventType,eventFilter,repeat,action,valueTemplate,variableName,stopProcessing,revision);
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
    for(int index=0;index<=qMin(9,match.lastCapturedIndex());++index)captures.append(match.captured(index));
    return captures;
}
bool regexWatchMatchesAtCursor(const QRegularExpression &expression, const QByteArray &line)
{
    const auto text = QString::fromUtf8(line);
    const auto match = expression.match(text);
    return match.hasMatch() && match.capturedEnd(0) == text.size();
}
QString longRunningCommandPattern(const QString &filter)
{
    const auto separator=filter.indexOf(QLatin1Char(';'));
    return separator<0?QString{}:filter.mid(separator+1);
}
bool isCommandStatusFilter(const QString &filter)
{
    return filter == QLatin1String("success") || filter == QLatin1String("failure")
        || filter == QLatin1String("unknown") || filter.startsWith(QLatin1String("exit:"));
}
bool matchesCommandStatusFilter(const QString &eventType, const QString &filter, const QString &value)
{
    if (filter == QLatin1String("success")) return eventType == QLatin1String("command-finished") && value == QLatin1String("0");
    if (filter == QLatin1String("failure")) {
        bool valid = false;
        const int status = value.toInt(&valid);
        return valid && status > 0;
    }
    if (filter == QLatin1String("unknown")) return value == QLatin1String("unknown");
    if (filter.startsWith(QLatin1String("exit:"))) {
        bool expectedValid = false;
        bool actualValid = false;
        const int expected = filter.mid(QStringLiteral("exit:").size()).toInt(&expectedValid);
        const int actual = value.toInt(&actualValid);
        return expectedValid && actualValid && actual == expected;
    }
    return false;
}
QString expandOutputWatchTemplate(const QString &valueTemplate,const QStringList &captures,qsizetype limit,
    bool preserveWhitespace = false)
{
    QString expanded;
    expanded.reserve(qMin(limit,valueTemplate.size()));
    for(qsizetype index=0;index<valueTemplate.size()&&expanded.size()<limit;++index){
        if(valueTemplate[index]==QLatin1Char('{')&&index+2<valueTemplate.size()
           &&valueTemplate[index+1].isDigit()&&valueTemplate[index+2]==QLatin1Char('}')){
            const int captureIndex=valueTemplate[index+1].digitValue();
            const auto capture=captures.value(captureIndex);
            expanded.append(capture.left(limit-expanded.size()));
            index+=2;
        }else expanded.append(valueTemplate[index]);
    }
    if (!preserveWhitespace) expanded=expanded.simplified();
    for(QChar &character:expanded){
        if(character.category()==QChar::Other_Control||character.isNonCharacter()){
            if (preserveWhitespace) return {};
            character=QLatin1Char(' ');
        }
    }
    return expanded.left(limit);
}
QString safeOutputWatchCapture(const QByteArray &line)
{
    auto text=QString::fromUtf8(line);
    for(QChar &character:text){
        const auto category=character.category();
        if(character.isNull()||category==QChar::Other_Control||category==QChar::Other_Format
           ||category==QChar::Separator_Line||category==QChar::Separator_Paragraph||character.isNonCharacter())
            character=QLatin1Char(' ');
    }
    return text.simplified().left(2048);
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

bool TerminalSession::requiresOutputRowCheckpoints() const
{
    return !privatePane() && std::any_of(m_outputRules.cbegin(), m_outputRules.cend(), [](const OutputRule &rule) {
        return rule.armed && rule.regex
            && (rule.action == QLatin1String("fold-to-named-mark") || rule.action == QLatin1String("set-named-mark")
                || rule.action == QLatin1String("set-mark") || rule.action == QLatin1String("set-mark-stop-scroll"));
    });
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
            {QStringLiteral("phrase"), rule.regex?rule.pattern:terms.value(0)}, {QStringLiteral("terms"),terms},
            {QStringLiteral("matchType"),!rule.eventType.isEmpty()?QStringLiteral("event"):rule.regex?QStringLiteral("regex"):QStringLiteral("literal")},
            {QStringLiteral("eventType"),rule.eventType},{QStringLiteral("eventFilter"),rule.eventFilter},
            {QStringLiteral("instant"),rule.instant},{QStringLiteral("jobFilter"),rule.jobFilter},
            {QStringLiteral("mode"),rule.mode}, {QStringLiteral("repeat"), rule.repeat},
            {QStringLiteral("action"),rule.action},{QStringLiteral("valueTemplate"),rule.valueTemplate},
            {QStringLiteral("variableName"),rule.variableName},{QStringLiteral("stopProcessing"),rule.stopProcessing},
            {QStringLiteral("armed"), rule.armed}, {QStringLiteral("alerts"), QVariant::fromValue(rule.alerts)},
            {QStringLiteral("skipped"), QVariant::fromValue(rule.skipped)},
            {QStringLiteral("lastMatched"), rule.lastMatched}});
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
bool TerminalSession::validRegexOutputJobFilter(const QString &jobName) const
{
    return !privatePane()&&WorkflowStore::validWatchJobFilter(jobName);
}
bool TerminalSession::testRegexOutputRule(const QString &pattern,const QString &sample) const
{
    if(privatePane()||!WorkflowStore::validWatchPattern(pattern)||sample.toUtf8().size()>MaxRegexWatchLine)return false;
    const auto expression=regexWatchExpression(pattern);
    const auto lines=sample.toUtf8().split('\n');
    return std::any_of(lines.cbegin(),lines.cend(),[&](const QByteArray &line){return regexWatchMatches(expression,line);});
}
bool TerminalSession::addOutputRule(const QString &name,const QString &phrase,bool repeat)
{
    return addComposedOutputRule(name,{phrase},QStringLiteral("any"),repeat);
}
bool TerminalSession::addRegexOutputRule(const QString &name,const QString &pattern,bool repeat)
{
    return addConfiguredRegexOutputRule(name,pattern,repeat,QStringLiteral("notify"),{}, {},false);
}

bool TerminalSession::addConfiguredRegexOutputRule(const QString &name,const QString &pattern,bool repeat,
    const QString &action,const QString &valueTemplate,const QString &variableName,bool stopProcessing,
    bool instant,const QString &jobFilter)
{
    if(privatePane()||state()!=State::Running||m_outputRules.size()>=8||!WorkflowStore::validName(name)
       ||!WorkflowStore::validWatchPattern(pattern)||!WorkflowStore::validWatchJobFilter(jobFilter)
       ||!WorkflowStore::validWatchAction(action,valueTemplate,variableName)
       ||(action==QLatin1String("report-prompt")&&!instant))return false;
    auto expression=regexWatchExpression(pattern);
    if(!expression.isValid())return false;
    if (action == QLatin1String("report-prompt") && !commandTracking() && !startCommandTracking(false, false)) return false;
    m_outputRules.append(OutputRule{.id=QUuid::createUuid().toString(QUuid::WithoutBraces),.name=name,
        .terms={},.pattern=pattern,.expression=std::move(expression),.mode=QStringLiteral("any"),
        .action=action,.valueTemplate=valueTemplate,.variableName=variableName,.stopProcessing=stopProcessing,
        .repeat=repeat,.regex=true,.instant=instant,.jobFilter=jobFilter});
    resetWatchProgress();
    if(!m_ruleClock.isValid())m_ruleClock.start();
    refreshOutputWatchSilence();
    Q_EMIT outputRulesChanged();
    Q_EMIT iconNameChanged();
    return true;
}
bool TerminalSession::addComposedOutputRule(const QString &name,const QStringList &terms,const QString &mode,bool repeat)
{
    return addConfiguredComposedOutputRule(name,terms,mode,repeat,QStringLiteral("notify"),{}, {},false);
}

bool TerminalSession::addConfiguredComposedOutputRule(const QString &name,const QStringList &terms,const QString &mode,bool repeat,
    const QString &action,const QString &valueTemplate,const QString &variableName,bool stopProcessing)
{
    if(privatePane() || state()!=State::Running || m_outputRules.size()>=8 ||
       !WorkflowStore::validName(name) || !WorkflowStore::validWatchConditions(terms,mode)
       ||!WorkflowStore::validWatchAction(action,valueTemplate,variableName)||action==QStringLiteral("capture-output")
       ||action==QStringLiteral("make-hyperlink")||action==QStringLiteral("annotate")||action==QStringLiteral("change-style")
       ||action==QStringLiteral("fold-to-named-mark")
       ||action==QStringLiteral("report-directory")||action==QStringLiteral("report-user-host")
       ||action==QStringLiteral("report-prompt")
       ||action==QStringLiteral("open-credential-vault")
       ||action==QStringLiteral("highlight-text")||action==QStringLiteral("highlight-line"))return false;
    m_outputRules.append(OutputRule{.id=QUuid::createUuid().toString(QUuid::WithoutBraces),.name=name,
        .terms=watchBytes(terms),.pattern={},.expression={},.mode=mode,.action=action,.valueTemplate=valueTemplate,
        .variableName=variableName,.stopProcessing=stopProcessing,.repeat=repeat,.regex=false});
    resetWatchProgress();
    if(!m_ruleClock.isValid())m_ruleClock.start();
    refreshOutputWatchSilence();
    Q_EMIT outputRulesChanged();
    Q_EMIT iconNameChanged();
    return true;
}

bool TerminalSession::addConfiguredEventOutputRule(const QString &name, const QString &eventType, const QString &eventFilter, bool repeat,
    const QString &action, const QString &valueTemplate, const QString &variableName, bool stopProcessing)
{
    if (privatePane() || state() != State::Running || m_outputRules.size() >= 8 || !WorkflowStore::validName(name)
        || !WorkflowStore::validWatchEvent(eventType, eventFilter)
        || !WorkflowStore::validWatchAction(action, valueTemplate, variableName)
        || action == QStringLiteral("fold-to-named-mark")
        || action == QStringLiteral("make-hyperlink")
        || action == QStringLiteral("annotate")
        || action == QStringLiteral("change-style")
        || action == QStringLiteral("report-directory")
        || action == QStringLiteral("report-user-host")
        || action == QStringLiteral("report-prompt")
        || action == QStringLiteral("open-credential-vault")
        || action == QStringLiteral("highlight-text") || action == QStringLiteral("highlight-line")
        || (eventType == QStringLiteral("session-ended") && action != QStringLiteral("notify")
            && action != QStringLiteral("show-alert"))) {
        return false;
    }

    QRegularExpression expression;
    QRegularExpression eventNameExpression;
    QRegularExpression eventValueExpression;
    const bool structuredVariableFilter = eventType == QLatin1String("variable-changed")
        && eventFilter.startsWith(QLatin1String("variable:"));
    if (structuredVariableFilter) {
        const auto marker = QStringLiteral(";value:");
        const auto separator = eventFilter.indexOf(marker, QStringLiteral("variable:").size());
        if (separator < 0) return false;
        eventNameExpression = regexWatchExpression(eventFilter.mid(QStringLiteral("variable:").size(),
            separator - QStringLiteral("variable:").size()));
        const auto valuePattern = eventFilter.mid(separator + marker.size());
        if (!valuePattern.isEmpty()) eventValueExpression = regexWatchExpression(valuePattern);
        if (!eventNameExpression.isValid() || (!valuePattern.isEmpty() && !eventValueExpression.isValid())) return false;
    }
    const bool numericThresholdEvent = eventType == QStringLiteral("silence")
        || eventType == QStringLiteral("activity-after-idle") || eventType == QStringLiteral("long-running-command");
    const bool commandStatusFilter = (eventType == QStringLiteral("command-finished")
        || eventType == QStringLiteral("command-failed")) && isCommandStatusFilter(eventFilter);
    const auto eventPattern = eventType == QStringLiteral("long-running-command")
        ? longRunningCommandPattern(eventFilter) : numericThresholdEvent || commandStatusFilter ? QString{} : eventFilter;
    if (!eventPattern.isEmpty() && !structuredVariableFilter) {
        expression = regexWatchExpression(eventPattern);
        if (!expression.isValid()) return false;
    }
    const bool needsCommandTracking = eventType == QStringLiteral("prompt-detected")
        || eventType == QStringLiteral("command-finished") || eventType == QStringLiteral("command-failed")
        || eventType == QStringLiteral("long-running-command");
    if (needsCommandTracking && !commandTracking() && !startCommandTracking(false, false)) return false;

    m_outputRules.append(OutputRule{.id = QUuid::createUuid().toString(QUuid::WithoutBraces),
        .name = name,
        .terms = {},
        .pattern = {},
        .expression = {},
        .mode = QStringLiteral("any"),
        .eventType = eventType,
        .eventFilter = eventFilter,
        .eventExpression = std::move(expression),
        .eventNameExpression = std::move(eventNameExpression),
        .eventValueExpression = std::move(eventValueExpression),
        .action = action,
        .valueTemplate = valueTemplate,
        .variableName = variableName,
        .stopProcessing = stopProcessing,
        .repeat = repeat});
    if (!m_ruleClock.isValid()) m_ruleClock.start();
    refreshOutputWatchSilence();
    Q_EMIT outputRulesChanged();
    Q_EMIT iconNameChanged();
    return true;
}

bool TerminalSession::moveOutputRule(const QString &id,int direction)
{
    if(privatePane()||(direction!=-1&&direction!=1))return false;
    const auto index=std::find_if(m_outputRules.begin(),m_outputRules.end(),[&](const OutputRule &rule){return rule.id==id;});
    if(index==m_outputRules.end())return false;
    const auto current=std::distance(m_outputRules.begin(),index);
    const auto destination=current+direction;
    if(destination<0||destination>=m_outputRules.size())return false;
    m_outputRules.move(current,destination);
    Q_EMIT outputRulesChanged();
    return true;
}

bool TerminalSession::validOutputWatchAction(const QString &action,const QString &valueTemplate,const QString &variableName) const
{
    return !privatePane()&&WorkflowStore::validWatchAction(action,valueTemplate,variableName);
}
bool TerminalSession::validOutputWatchEvent(const QString &eventType, const QString &eventFilter) const
{
    return !privatePane() && WorkflowStore::validWatchEvent(eventType, eventFilter);
}
void TerminalSession::ringOutputWatchBell()
{
    if (privatePane()) return;
    const bool previous = m_suppressOutputWatchBell;
    m_suppressOutputWatchBell = true;
    Q_EMIT bell();
    m_suppressOutputWatchBell = previous;
}
void TerminalSession::setOutputWatchTabColor(const QString &color)
{
    if (privatePane() || m_outputWatchTabColor == color) return;
    m_outputWatchTabColor = color;
    if (color.isEmpty()) Q_EMIT outputWatchTabColorResetRequested();
    else Q_EMIT outputWatchTabColorRequested(color);
    Q_EMIT outputWatchTabColorChanged();
}
void TerminalSession::refreshOutputWatchSilence()
{
    const bool eligible = state() == State::Running && !privatePane();
    const bool needsClock = eligible
        && std::any_of(m_outputRules.cbegin(), m_outputRules.cend(), [](const OutputRule &rule) {
            return rule.armed
                && (rule.eventType == QStringLiteral("silence") || rule.eventType == QStringLiteral("activity-after-idle"));
        });
    const bool needsSilenceTimer = needsClock
        && std::any_of(m_outputRules.cbegin(), m_outputRules.cend(), [](const OutputRule &rule) {
            return rule.armed && rule.eventType == QStringLiteral("silence");
    });
    const bool needsLongCommandTimer = eligible && commandTracking()
        && std::any_of(m_outputRules.cbegin(), m_outputRules.cend(), [](const OutputRule &rule) {
            return rule.armed && rule.eventType == QStringLiteral("long-running-command");
    });
    if (needsClock && !m_outputWatchSilenceClock.isValid()) m_outputWatchSilenceClock.start();
    else if (!needsClock) m_outputWatchSilenceClock.invalidate();
    if (needsSilenceTimer || needsLongCommandTimer) {
        if (!m_outputWatchSilenceTimer.isActive()) m_outputWatchSilenceTimer.start();
    } else {
        m_outputWatchSilenceTimer.stop();
    }
}
void TerminalSession::resetWatchProgress()
{
    m_ruleTail.clear();m_ruleBytes=0;m_ruleLine.clear();m_ruleLineOverflowed=false;
    for(auto &rule:m_outputRules){
        rule.starts=QList<qint64>(rule.terms.size(),-1);
        rule.ends=QList<qint64>(rule.terms.size(),-1);
        rule.instantFiredLine=false;
    }
}

bool TerminalSession::removeOutputRule(const QString &id)
{
    if (privatePane()) return false;
    if (m_outputRules.removeIf([&](const auto &rule) { return rule.id == id; }) == 0) return false;
    resetWatchProgress();
    refreshOutputWatchSilence();
    Q_EMIT outputRulesChanged();
    Q_EMIT iconNameChanged();
    return true;
}

bool TerminalSession::armOutputRule(const QString &id, bool enabled)
{
    if (privatePane() || (enabled && state() != State::Running)) return false;
    for (auto &rule : m_outputRules) {
        if (rule.id == id) {
            const bool requiresTracking = rule.eventType == QStringLiteral("prompt-detected")
                || rule.eventType == QStringLiteral("command-finished") || rule.eventType == QStringLiteral("command-failed")
                || rule.eventType == QStringLiteral("long-running-command")
                || rule.action == QStringLiteral("report-prompt");
            if (enabled && requiresTracking && !commandTracking() && !startCommandTracking(false, false)) return false;
            rule.armed = enabled;
            rule.lastAlert = -1;
            resetWatchProgress();
            refreshOutputWatchSilence();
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
    resetWatchProgress();
    m_lastRuleNotification = -1;
    m_ruleClock.invalidate();
    refreshOutputWatchSilence();
    Q_EMIT outputRulesChanged();
    Q_EMIT iconNameChanged();
}

void TerminalSession::matchOutputRules(const QByteArray &bytes)
{
    const bool textRuleArmed=std::any_of(m_outputRules.cbegin(),m_outputRules.cend(),[](const OutputRule &rule){
        return rule.eventType.isEmpty()&&rule.armed;
    });
    if (privatePane() || state() != State::Running || !textRuleArmed || bytes.isEmpty()) return;
    if (alternateScreen() && !m_outputWatchesInInteractiveApps) {
        resetWatchProgress();
        return;
    }
    constexpr qsizetype maxChunk=65536;
    const qint64 now=m_ruleClock.elapsed();
    const bool needsForegroundName=std::any_of(m_outputRules.cbegin(),m_outputRules.cend(),[](const OutputRule &rule){
        return rule.regex&&rule.armed&&!rule.jobFilter.isEmpty();
    });
    const QString foregroundName=needsForegroundName?foregroundCommandName():QString{};
    struct Match { bool matched{}; QStringList captures; QString line; int lineIndex{-1}; };
    QVector<Match> matches(m_outputRules.size());
    QList<int> regexChecks(m_outputRules.size(),0);
    bool changed=false;
    bool notificationMatched=false;
    QString notificationBody;
    const auto eligible=[&](const OutputRule &rule){
        return rule.armed&&(rule.action==QLatin1String("report-prompt")
                ||!(rule.lastAlert>=0&&now-rule.lastAlert<5000))
            &&(rule.jobFilter.isEmpty()||QString::compare(rule.jobFilter,foregroundName,Qt::CaseInsensitive)==0);
    };
    // Keep matching bounded while collecting one decision per rule. Actions
    // are applied afterward in the user's visible priority order.
    for(qsizetype offset=0;offset<bytes.size();offset+=maxChunk){
        const auto chunk=bytes.mid(offset,maxChunk);
        const auto overlap=m_ruleTail.size();
        const auto base=m_ruleBytes-overlap;
        const QByteArray combined=m_ruleTail+chunk;
        m_ruleBytes+=chunk.size();
        m_ruleTail=combined.right(255);
        for(qsizetype index=0;index<m_outputRules.size();++index){
            const auto &rule=m_outputRules[index];
            if(!rule.eventType.isEmpty()||rule.regex||matches[index].matched||!eligible(rule))continue;
            if(matchConditions(rule.terms,rule.mode,m_outputRules[index].starts,m_outputRules[index].ends,combined,overlap,base)){
                matches[index]={true,{QString::fromUtf8(rule.terms.value(0))}};
            }
        }
    }
    const bool regexArmed=std::any_of(m_outputRules.cbegin(),m_outputRules.cend(),[](const OutputRule &rule){return rule.regex&&rule.armed;});
    if(regexArmed){
        int lineIndex{};
        for(qsizetype byteIndex=0;byteIndex<bytes.size();++byteIndex){
            const char byte=bytes.at(byteIndex);
            if(byte=='\n'){
                for(qsizetype index=0;index<m_outputRules.size();++index){
                    const auto &rule=m_outputRules[index];
                    if(!rule.regex||matches[index].matched||!eligible(rule)
                        ||(rule.instant&&rule.instantFiredLine))continue;
                    if(m_ruleLineOverflowed||regexChecks[index]>=MaxRegexWatchLinesPerFeed){++m_outputRules[index].skipped;continue;}
                    ++regexChecks[index];
                    const auto captures=regexWatchCaptures(rule.expression,m_ruleLine);
                    if(!captures.isEmpty()){
                        matches[index]={true,captures,
                            rule.action==QStringLiteral("capture-output")||rule.action==QStringLiteral("annotate")
                                ? QString::fromUtf8(m_ruleLine) : QString{},lineIndex};
                        if(rule.instant)m_outputRules[index].instantFiredLine=true;
                    }
                }
                m_ruleLine.clear();m_ruleLineOverflowed=false;
                for(auto &rule:m_outputRules)rule.instantFiredLine=false;
                ++lineIndex;
            }else if(!m_ruleLineOverflowed){
                if(m_ruleLine.size()<MaxRegexWatchLine)m_ruleLine.append(byte);
                else {m_ruleLine.clear();m_ruleLineOverflowed=true;}
            }
        }
        if(!m_ruleLineOverflowed){
            for(qsizetype index=0;index<m_outputRules.size();++index){
                auto &rule=m_outputRules[index];
                if(!rule.regex||!rule.instant||rule.instantFiredLine||matches[index].matched||!eligible(rule))continue;
                if(regexChecks[index]>=MaxRegexWatchLinesPerFeed){++rule.skipped;continue;}
                ++regexChecks[index];
                const auto captures=regexWatchCaptures(rule.expression,m_ruleLine);
                if(!captures.isEmpty()){
                    matches[index]={true,captures,
                        rule.action==QStringLiteral("capture-output")||rule.action==QStringLiteral("annotate")
                            ? QString::fromUtf8(m_ruleLine) : QString{},lineIndex};
                    rule.instantFiredLine=true;
                }
            }
        }
    }
    const auto fire=[&](OutputRule &rule,const QStringList &captures,const QString &line,int lineIndex){
        ++rule.alerts;rule.lastAlert=now;
        rule.lastMatched=QDateTime::currentDateTime().toString(Qt::ISODate);
        rule.starts.fill(-1);rule.ends.fill(-1);
        if(!rule.repeat && rule.action!=QLatin1String("report-prompt"))rule.armed=false;
        changed=true;
        std::optional<int> matchedHistoryRow;
        if (rule.regex && lineIndex >= 0 && lineIndex < m_outputRowCheckpoints.size()) {
            const auto checkpoint = m_outputRowCheckpoints.at(lineIndex);
            if (checkpoint.exact && checkpoint.row >= 0) matchedHistoryRow = checkpoint.row;
        }
        if(rule.action==QStringLiteral("set-title")){
            setOutputWatchTitle(expandOutputWatchTemplate(rule.valueTemplate,captures,128));
        }else if(rule.action==QStringLiteral("set-status")){
            setOutputWatchStatus(expandOutputWatchTemplate(rule.valueTemplate,captures,128));
        }else if(rule.action==QStringLiteral("set-variable")){
            setOutputWatchUserVariable(rule.variableName,expandOutputWatchTemplate(rule.valueTemplate,captures,2048));
        }else if(rule.action==QStringLiteral("set-mark")||rule.action==QStringLiteral("set-mark-stop-scroll")){
            addOutputWatchMark(rule.name,expandOutputWatchTemplate(rule.valueTemplate,captures,1024),
                rule.action==QStringLiteral("set-mark-stop-scroll"), matchedHistoryRow);
        }else if(rule.action==QStringLiteral("set-named-mark")){
            const auto markName=expandOutputWatchTemplate(rule.valueTemplate,captures,100);
            if(WorkflowStore::validName(markName))addOutputWatchMark(markName,{},false, matchedHistoryRow);
        }else if(rule.action==QStringLiteral("fold-to-named-mark")){
            if(!foldOutputToNamedMark(rule.valueTemplate,captures,lineIndex))++rule.skipped;
        }else if(rule.action==QStringLiteral("capture-output")){
            captureOutputWatchLine(rule.name,line.toUtf8());
        }else if(rule.action==QStringLiteral("annotate")){
            captureOutputWatchLine(rule.name,line.toUtf8(),
                expandOutputWatchTemplate(rule.valueTemplate,captures,1024),captures.value(0));
        }else if(rule.action==QStringLiteral("ring-bell")){
            ringOutputWatchBell();
        }else if(rule.action==QStringLiteral("request-attention")){
            Q_EMIT outputWatchAttentionRequested();
        }else if(rule.action==QStringLiteral("buffer-input")){
            setInputBuffering(rule.valueTemplate==QLatin1String("start"));
        }else if(rule.action==QStringLiteral("set-tab-color")){
            setOutputWatchTabColor(rule.valueTemplate);
        }else if(rule.action==QStringLiteral("review-send-text")){
            queueOutputWatchDraft(rule.name,expandOutputWatchTemplate(rule.valueTemplate,captures,1024));
        }else if(rule.action==QStringLiteral("send-text")){
            Q_EMIT outputWatchTextSendRequested(expandOutputWatchTemplate(rule.valueTemplate,captures,1024,true));
        }else if(rule.action==QStringLiteral("run-command")){
            const auto command=expandOutputWatchTemplate(rule.valueTemplate,captures,1024,true).toUtf8();
            if(!command.isEmpty()&&command.size()<=1024){
                auto submitted=command;
                submitted.append('\n');
                sendInteractiveInput(submitted);
            }
        }else if(rule.action==QStringLiteral("run-coprocess")||rule.action==QStringLiteral("run-silent-coprocess")){
            startOutputWatchCoprocess(rule.valueTemplate,captures,
                rule.action==QStringLiteral("run-silent-coprocess"));
        }else if(rule.action==QStringLiteral("inject-data")){
            const auto data=WorkflowStore::expandOutputWatchInjectedData(rule.valueTemplate,captures);
            if(data&&!data->isEmpty()&&!privatePane())sendInteractiveInput(*data);
        }else if(rule.action==QStringLiteral("enter-tab-group")){
            const auto group=expandOutputWatchTemplate(rule.valueTemplate,captures,49);
            if(!group.isEmpty())Q_EMIT outputWatchTabGroupRequested(group);
        }else if(rule.action==QStringLiteral("exit-tab-group")){
            Q_EMIT outputWatchTabGroupRequested({});
        }else if(rule.action==QStringLiteral("enter-workgroup")){
            const auto name=expandOutputWatchTemplate(rule.valueTemplate,captures,101);
            if(!name.isEmpty())Q_EMIT outputWatchWorkgroupRequested(name);
        }else if(rule.action==QStringLiteral("exit-workgroup")){
            Q_EMIT outputWatchWorkgroupExitRequested();
        }else if(rule.action==QStringLiteral("exit-workgroup-leader")){
            Q_EMIT outputWatchWorkgroupLeaderExitRequested();
        }else if(rule.action==QStringLiteral("highlight-text")||rule.action==QStringLiteral("highlight-line")){
            addOutputWatchHighlight(captures.value(0),QColor(rule.valueTemplate),rule.action==QStringLiteral("highlight-line"));
        }else if(rule.action==QStringLiteral("change-style")){
            const auto style = WorkflowStore::parseOutputWatchStyle(rule.valueTemplate);
            if (!style) return;
            quint16 styleMask = 0;
            quint16 styleFlags = 0;
            const auto setFlag = [&](const std::optional<bool> &enabled, GhosttyQt::CellFlag flag) {
                if (!enabled) return;
                const auto value = quint16(flag);
                styleMask |= value;
                if (*enabled) styleFlags |= value;
            };
            setFlag(style->bold, GhosttyQt::BoldFont);
            setFlag(style->italic, GhosttyQt::Italic);
            setFlag(style->underline, GhosttyQt::Underline);
            setFlag(style->strike, GhosttyQt::Strike);
            addOutputWatchStyle(captures.value(0), style->foreground.value_or(QColor{}),
                style->background.value_or(QColor{}), styleMask, styleFlags);
        }else if(rule.action==QStringLiteral("make-hyperlink")){
            const QUrl url(expandOutputWatchTemplate(rule.valueTemplate,captures,2048),QUrl::StrictMode);
            addOutputWatchLink(captures.value(0),url);
        }else if(rule.action==QStringLiteral("open-credential-vault")){
            Q_EMIT outputWatchCredentialVaultRequested(rule.valueTemplate);
        }else if(rule.action==QStringLiteral("show-alert")){
            Q_EMIT outputWatchAlertRequested(rule.name,
                expandOutputWatchTemplate(rule.valueTemplate,captures,1024),false);
        }else if(rule.action==QStringLiteral("set-profile-setting")){
            applyOutputWatchProfileSetting(rule.variableName, rule.valueTemplate == QLatin1String("on"));
        }else if(rule.action==QStringLiteral("report-directory")){
            const auto directory = expandOutputWatchTemplate(rule.valueTemplate, captures, 1024, true);
            if (!privatePane()) {
                if (!effectiveSshHostName().isEmpty()) reportRemoteWorkingDirectory(directory);
                else reportLocalWorkingDirectory(directory);
            }
        }else if(rule.action==QStringLiteral("report-user-host")){
            reportOutputWatchUserHost(expandOutputWatchTemplate(rule.valueTemplate, captures, 512));
        }else if(rule.action==QStringLiteral("report-prompt")){
            // The terminal marker is added after this output chunk has been parsed,
            // once native shell markers in the same chunk have had a chance to win.
            m_reportPromptPending = true;
            matchEventOutputRules(QStringLiteral("prompt-detected"), QString{});
        }else{
            notificationMatched=true;
            if(notificationBody.isEmpty()&&!rule.valueTemplate.isEmpty())
                notificationBody=expandOutputWatchTemplate(rule.valueTemplate,captures,1024);
        }
    };
    bool stopped=false;
    for(qsizetype index=0;index<m_outputRules.size();++index){
        auto &rule=m_outputRules[index];
        if(stopped){rule.starts.fill(-1);rule.ends.fill(-1);continue;}
        if(!matches[index].matched)continue;
        if (rule.action == QLatin1String("report-prompt") && !regexWatchMatchesAtCursor(rule.expression, m_ruleLine)) continue;
        fire(rule,matches[index].captures,matches[index].line,matches[index].lineIndex);
        stopped=rule.stopProcessing;
    }
    if(!std::any_of(m_outputRules.cbegin(),m_outputRules.cend(),[](const OutputRule &rule){return rule.eventType.isEmpty()&&rule.armed;}))
        resetWatchProgress();
    if (changed) {
        if(notificationMatched)setAttention(true);
        if (notificationMatched&&(m_lastRuleNotification < 0 || now - m_lastRuleNotification >= 5000)) {
            m_lastRuleNotification = now;
            const auto title = i18n("Terminal output watch matched");
            const auto body = notificationBody.isEmpty()
                ? i18n("A reviewed output watch matched incoming output. Review the pane for details.") : notificationBody;
            Q_EMIT notificationRequested(title, body);
            Q_EMIT attentionNotificationRequested(QStringLiteral("output-watch"), title, body);
        }
        Q_EMIT outputRulesChanged();
        Q_EMIT iconNameChanged();
    }
}

void TerminalSession::matchEventOutputRules(const QString &eventType, const QString &value, const QString &secondaryValue)
{
    if (privatePane() || eventType.isEmpty() || value.toUtf8().size() > MaxRegexWatchLine
        || secondaryValue.toUtf8().size() > MaxRegexWatchLine || m_eventDispatchDepth >= 8) {
        return;
    }
    const qint64 now = m_ruleClock.isValid() ? m_ruleClock.elapsed() : 0;
    struct Match { bool matched{}; QStringList captures; };
    QVector<Match> matches(m_outputRules.size());
    const QByteArray eventBytes = eventType == QStringLiteral("custom-control-string")
        ? value.toUtf8() + QByteArrayLiteral(":") + secondaryValue.toUtf8()
        : eventType == QStringLiteral("variable-changed")
            ? value.toUtf8() + QByteArrayLiteral("\n") + secondaryValue.toUtf8() : value.toUtf8();
    if (eventBytes.size() > MaxRegexWatchLine) return;
    for (qsizetype index = 0; index < m_outputRules.size(); ++index) {
        const auto &rule = m_outputRules[index];
        if (rule.eventType != eventType || !rule.armed || (rule.lastAlert >= 0 && now - rule.lastAlert < 5000)) continue;
        QStringList captures;
        const bool thresholdEvent = eventType == QStringLiteral("silence")
            || eventType == QStringLiteral("activity-after-idle") || eventType == QStringLiteral("long-running-command");
        if (thresholdEvent) {
            bool valid = false;
            const int elapsed = value.toInt(&valid);
            const int defaultThreshold = eventType == QStringLiteral("long-running-command") ? 60 : 30;
            const auto separator = eventType == QStringLiteral("long-running-command")
                ? rule.eventFilter.indexOf(QLatin1Char(';')) : -1;
            const auto thresholdText = separator < 0 ? rule.eventFilter : rule.eventFilter.left(separator);
            const int threshold = thresholdText.isEmpty() ? defaultThreshold : thresholdText.toInt();
            if (valid && elapsed >= threshold) {
                if (eventType == QStringLiteral("long-running-command")) {
                    if (longRunningCommandPattern(rule.eventFilter).isEmpty()
                        || regexWatchMatches(rule.eventExpression, secondaryValue.toUtf8())) {
                        captures = {secondaryValue, QString::number(elapsed)};
                    }
                } else {
                    captures = {QString::number(elapsed)};
                }
            }
        } else if (eventType == QStringLiteral("command-finished") || eventType == QStringLiteral("command-failed")) {
            if (rule.eventFilter.isEmpty() || (isCommandStatusFilter(rule.eventFilter)
                    && matchesCommandStatusFilter(eventType, rule.eventFilter, value))) {
                captures = {value};
            } else if (!isCommandStatusFilter(rule.eventFilter)) {
                captures = regexWatchCaptures(rule.eventExpression, eventBytes);
            }
        } else if (eventType == QStringLiteral("custom-escape-sequence")) {
            if (rule.eventFilter.isEmpty() || regexWatchMatches(rule.eventExpression, eventBytes)) {
                captures = {value, secondaryValue};
            }
        } else if (eventType == QStringLiteral("custom-control-string")) {
            if (rule.eventFilter.isEmpty()) captures = {value, secondaryValue};
            else captures = regexWatchCaptures(rule.eventExpression, eventBytes);
        } else if (eventType == QStringLiteral("variable-changed")
            && rule.eventFilter.startsWith(QLatin1String("variable:"))) {
            if (regexWatchMatches(rule.eventNameExpression, value.toUtf8())
                && (rule.eventValueExpression.pattern().isEmpty()
                    || regexWatchMatches(rule.eventValueExpression, secondaryValue.toUtf8()))) {
                captures = {secondaryValue, value};
            }
        } else if (eventType == QStringLiteral("variable-changed")) {
            captures = rule.eventFilter.isEmpty() ? QStringList{value + QLatin1Char('\n') + secondaryValue}
                : regexWatchCaptures(rule.eventExpression, eventBytes);
        } else {
            captures = rule.eventFilter.isEmpty() ? QStringList{value} : regexWatchCaptures(rule.eventExpression, eventBytes);
        }
        if (!captures.isEmpty()) matches[index] = {true, captures};
    }
    bool changed = false;
    bool notificationMatched = false;
    QString notificationBody;
    bool stopped = false;
    ++m_eventDispatchDepth;
    for (qsizetype index = 0; index < m_outputRules.size(); ++index) {
        auto &rule = m_outputRules[index];
        if (!rule.eventType.isEmpty() && rule.eventType != eventType) continue;
        if (stopped || !matches[index].matched) continue;
        ++rule.alerts;
        rule.lastAlert = now;
        rule.lastMatched = QDateTime::currentDateTime().toString(Qt::ISODate);
        if (!rule.repeat) rule.armed = false;
        changed = true;
        if (rule.action == QStringLiteral("set-title")) {
            setOutputWatchTitle(expandOutputWatchTemplate(rule.valueTemplate, matches[index].captures, 128));
        } else if (rule.action == QStringLiteral("set-status")) {
            setOutputWatchStatus(expandOutputWatchTemplate(rule.valueTemplate, matches[index].captures, 128));
        } else if (rule.action == QStringLiteral("set-variable")) {
            setOutputWatchUserVariable(rule.variableName, expandOutputWatchTemplate(rule.valueTemplate, matches[index].captures, 2048));
        } else if (rule.action == QStringLiteral("set-mark") || rule.action == QStringLiteral("set-mark-stop-scroll")) {
            addOutputWatchMark(rule.name, expandOutputWatchTemplate(rule.valueTemplate, matches[index].captures, 1024),
                rule.action == QStringLiteral("set-mark-stop-scroll"));
        } else if (rule.action == QStringLiteral("set-named-mark")) {
            const auto markName = expandOutputWatchTemplate(rule.valueTemplate, matches[index].captures, 100);
            if (WorkflowStore::validName(markName)) addOutputWatchMark(markName, {}, false);
        } else if (rule.action == QStringLiteral("capture-output")) {
            const auto captureValue = eventType == QStringLiteral("custom-escape-sequence")
                ? value + QLatin1Char(';') + secondaryValue
                : eventType == QStringLiteral("custom-control-string")
                    ? value + QLatin1Char(':') + secondaryValue
                : eventType == QStringLiteral("variable-changed")
                    ? value + QLatin1Char('\n') + secondaryValue
                : eventType == QStringLiteral("long-running-command")
                    ? secondaryValue + QStringLiteral(" · ") + value + QStringLiteral(" s")
                : value;
            captureOutputWatchLine(rule.name, captureValue.toUtf8());
        } else if (rule.action == QStringLiteral("ring-bell")) {
            ringOutputWatchBell();
        } else if (rule.action == QStringLiteral("request-attention")) {
            Q_EMIT outputWatchAttentionRequested();
        } else if (rule.action == QStringLiteral("buffer-input")) {
            setInputBuffering(rule.valueTemplate == QLatin1String("start"));
        } else if (rule.action == QStringLiteral("set-tab-color")) {
            setOutputWatchTabColor(rule.valueTemplate);
        } else if (rule.action == QStringLiteral("review-send-text")) {
            queueOutputWatchDraft(rule.name, expandOutputWatchTemplate(rule.valueTemplate, matches[index].captures, 1024));
        } else if (rule.action == QStringLiteral("send-text")) {
            Q_EMIT outputWatchTextSendRequested(expandOutputWatchTemplate(rule.valueTemplate, matches[index].captures, 1024, true));
        } else if (rule.action == QStringLiteral("run-command")) {
            const auto command = expandOutputWatchTemplate(rule.valueTemplate, matches[index].captures, 1024, true).toUtf8();
            if (!command.isEmpty() && command.size() <= 1024) {
                auto submitted = command;
                submitted.append('\n');
                sendInteractiveInput(submitted);
            }
        } else if (rule.action == QStringLiteral("run-coprocess") || rule.action == QStringLiteral("run-silent-coprocess")) {
            startOutputWatchCoprocess(rule.valueTemplate, matches[index].captures,
                rule.action == QStringLiteral("run-silent-coprocess"));
        } else if (rule.action == QStringLiteral("inject-data")) {
            const auto data = WorkflowStore::expandOutputWatchInjectedData(rule.valueTemplate, matches[index].captures);
            if (data && !data->isEmpty() && !privatePane()) sendInteractiveInput(*data);
        } else if (rule.action == QStringLiteral("enter-tab-group")) {
            const auto group = expandOutputWatchTemplate(rule.valueTemplate, matches[index].captures, 49);
            if (!group.isEmpty()) Q_EMIT outputWatchTabGroupRequested(group);
        } else if (rule.action == QStringLiteral("exit-tab-group")) {
            Q_EMIT outputWatchTabGroupRequested({});
        } else if (rule.action == QStringLiteral("enter-workgroup")) {
            const auto name = expandOutputWatchTemplate(rule.valueTemplate, matches[index].captures, 101);
            if (!name.isEmpty()) Q_EMIT outputWatchWorkgroupRequested(name);
        } else if (rule.action == QStringLiteral("exit-workgroup")) {
            Q_EMIT outputWatchWorkgroupExitRequested();
        } else if (rule.action == QStringLiteral("exit-workgroup-leader")) {
            Q_EMIT outputWatchWorkgroupLeaderExitRequested();
        } else if (rule.action == QStringLiteral("show-alert")) {
            Q_EMIT outputWatchAlertRequested(rule.name,
                expandOutputWatchTemplate(rule.valueTemplate, matches[index].captures, 1024),
                eventType == QStringLiteral("session-ended"));
        } else if (rule.action == QStringLiteral("set-profile-setting")) {
            applyOutputWatchProfileSetting(rule.variableName, rule.valueTemplate == QLatin1String("on"));
        } else if (rule.action == QStringLiteral("highlight-text") || rule.action == QStringLiteral("highlight-line")) {
            addOutputWatchHighlight(matches[index].captures.value(0), QColor(rule.valueTemplate),
                rule.action == QStringLiteral("highlight-line"));
        } else {
            notificationMatched = true;
            if (notificationBody.isEmpty() && !rule.valueTemplate.isEmpty()) {
                notificationBody = expandOutputWatchTemplate(rule.valueTemplate, matches[index].captures, 1024);
            }
        }
        stopped = rule.stopProcessing;
    }
    if (changed) {
        if (notificationMatched) setAttention(true);
        if (notificationMatched && (m_lastRuleNotification < 0 || now - m_lastRuleNotification >= 5000)) {
            m_lastRuleNotification = now;
            const auto title = i18n("Terminal event watch matched");
            const auto body = notificationBody.isEmpty()
                ? i18n("A reviewed event watch matched. Review the pane for details.")
                : notificationBody;
            Q_EMIT notificationRequested(title, body);
            Q_EMIT attentionNotificationRequested(QStringLiteral("output-watch"), title, body);
        }
        Q_EMIT outputRulesChanged();
        Q_EMIT iconNameChanged();
    }
    refreshOutputWatchSilence();
    --m_eventDispatchDepth;
}

void TerminalSession::handleCustomEscapeSequence(const CommandTimeline::CustomEscape &escape)
{
    if (escape.introducer != ']') {
        const auto payload = QString::fromUtf8(escape.payload);
        if (payload.toUtf8() != escape.payload) return;
        const auto family = escape.introducer == 'P' ? QStringLiteral("DCS")
            : escape.introducer == '_' ? QStringLiteral("APC")
            : escape.introducer == '^' ? QStringLiteral("PM") : QStringLiteral("SOS");
        matchEventOutputRules(QStringLiteral("custom-control-string"), family, payload);
        return;
    }
    const auto identifier = QString::fromLatin1(escape.identifier);
    const auto payload = QString::fromUtf8(escape.payload);
    matchEventOutputRules(QStringLiteral("custom-escape-sequence"), identifier, payload);

    constexpr auto SetUserVariablePrefix = "SetUserVar=";
    if (identifier != QStringLiteral("1337") || !escape.payload.startsWith(SetUserVariablePrefix)) return;

    constexpr qsizetype nameStart = static_cast<qsizetype>(sizeof("SetUserVar=") - 1);
    const auto separator = escape.payload.indexOf('=', nameStart);
    if (separator <= nameStart) return;
    const auto name = escape.payload.mid(nameStart, separator - nameStart);
    const auto encodedValue = escape.payload.mid(separator + 1);
    if (encodedValue.size() > 5464) return;

    static const QRegularExpression variableNamePattern(QStringLiteral(R"(^[A-Za-z_][A-Za-z0-9_.-]{0,63}$)"));
    static const QRegularExpression base64Pattern(QStringLiteral(R"(^[A-Za-z0-9+/]*={0,2}$)"));
    if (!variableNamePattern.match(QString::fromLatin1(name)).hasMatch()
        || !base64Pattern.match(QString::fromLatin1(encodedValue)).hasMatch()) {
        return;
    }

    const auto decodedValue = QByteArray::fromBase64(encodedValue);
    if (decodedValue.size() > MaxRegexWatchLine || decodedValue.toBase64() != encodedValue) return;
    matchEventOutputRules(QStringLiteral("variable-changed"),
        QString::fromLatin1(name), QString::fromUtf8(decodedValue));
}

void TerminalSession::setOutputWatchTitle(const QString &title)
{
    if(privatePane()||m_outputWatchTitle==title)return;
    m_outputWatchTitle=title;
    Q_EMIT titleChanged();
}

void TerminalSession::setOutputWatchStatus(const QString &status)
{
    if(privatePane()||m_outputWatchStatus==status)return;
    m_outputWatchStatus=status;
    Q_EMIT outputWatchStatusChanged();
}

void TerminalSession::setOutputWatchUserVariable(const QString &name,const QString &value)
{
    if(privatePane()||name.isEmpty()||value.size()>2048)return;
    if(!m_outputWatchUserVariables.contains(name)&&m_outputWatchUserVariables.size()>=128)return;
    if(m_outputWatchUserVariables.value(name).toString()==value)return;
    m_outputWatchUserVariables.insert(name,value);
    Q_EMIT outputWatchUserVariablesChanged();
    matchEventOutputRules(QStringLiteral("variable-changed"),name,value);
}

void TerminalSession::reportOutputWatchUserHost(const QString &value)
{
    if (privatePane() || value.size() > 512) return;
    const qsizetype separator = value.indexOf(QLatin1Char('@'));
    if (separator < 0 || value.indexOf(QLatin1Char('@'), separator + 1) >= 0) return;

    const QString user = value.left(separator);
    const QString host = value.mid(separator + 1);
    if (user.isEmpty() && host.isEmpty()) return;

    static const QRegularExpression userPattern(QStringLiteral(R"(\A[A-Za-z0-9_.-]{1,128}\z)"));
    static const QRegularExpression hostPattern(QStringLiteral(
        R"(\A(?:(?:[A-Za-z0-9](?:[A-Za-z0-9-]{0,61}[A-Za-z0-9])?)(?:\.(?:[A-Za-z0-9](?:[A-Za-z0-9-]{0,61}[A-Za-z0-9])?))*\.?|\[[0-9A-Fa-f:.]+\])\z)"));
    if ((!user.isEmpty() && !userPattern.match(user).hasMatch())
        || (!host.isEmpty() && (host.size() > 255 || !hostPattern.match(host).hasMatch()))) return;

    const QString userVariable = QStringLiteral("reported.ssh.user");
    const QString hostVariable = QStringLiteral("reported.ssh.host");
    const QString previousHost = m_outputWatchUserVariables.value(hostVariable).toString();
    const bool hostReportChanged = !host.isEmpty() && previousHost != host;
    const bool effectiveHostChanged = !host.isEmpty() && effectiveSshHostName() != host;
    if (effectiveHostChanged) {
        m_reportedRemoteDirectoryUrl.clear();
        m_directoryUrlBeforeChunk.clear();
        m_commands.clearRemoteDirectoryUrl();
        Q_EMIT remoteWorkingDirectoryChanged();
        Q_EMIT commandTimelineChanged();
    }
    if (!user.isEmpty() && m_outputWatchUserVariables.value(userVariable).toString() != user) {
        setOutputWatchUserVariable(userVariable, user);
        matchEventOutputRules(QStringLiteral("user-changed"), user);
    }
    if (hostReportChanged) {
        setOutputWatchUserVariable(hostVariable, host);
        matchEventOutputRules(QStringLiteral("host-changed"), host);
    }
}

void TerminalSession::clearReportedSshIdentity()
{
    const bool userChanged = m_outputWatchUserVariables.remove(QStringLiteral("reported.ssh.user")) > 0;
    const bool hostChanged = m_outputWatchUserVariables.remove(QStringLiteral("reported.ssh.host")) > 0;
    if (userChanged || hostChanged) Q_EMIT outputWatchUserVariablesChanged();
}

QString TerminalSession::effectiveSshUserName() const
{
    const auto reported = m_outputWatchUserVariables.value(QStringLiteral("reported.ssh.user")).toString();
    return !reported.isEmpty() ? reported : (hasSshInfo() ? sshUserName() : QString{});
}

QString TerminalSession::effectiveSshHostName() const
{
    const auto reported = m_outputWatchUserVariables.value(QStringLiteral("reported.ssh.host")).toString();
    return !reported.isEmpty() ? reported : (hasSshInfo() ? sshHostName() : QString{});
}

void TerminalSession::reportRemoteWorkingDirectory(const QString &path)
{
    if (privatePane()) return;
    const auto host = effectiveSshHostName();
    if (host.isEmpty()) return;
    const auto safePath = safeRemoteDirectoryPath(path);
    if (safePath.isEmpty()) return;
    const auto url = remoteDirectoryUrl(safePath, host);
    if (url.isEmpty() || url == m_reportedRemoteDirectoryUrl) return;

    m_reportedRemoteDirectoryUrl = url;
    m_directoryUrlBeforeChunk = url;
    m_commands.reportRemoteDirectoryUrl(url);
    Q_EMIT remoteWorkingDirectoryChanged();
    Q_EMIT commandTimelineChanged();
    matchEventOutputRules(QStringLiteral("directory-changed"), safePath);
}

void TerminalSession::clearOutputWatchStatus()
{
    setOutputWatchStatus({});
}

void TerminalSession::clearOutputWatchTabColor()
{
    setOutputWatchTabColor({});
}

void TerminalSession::clearOutputWatchTitle()
{
    if(privatePane()||m_outputWatchTitle.isEmpty())return;
    m_outputWatchTitle.clear();
    Q_EMIT titleChanged();
}

void TerminalSession::clearOutputWatchUserVariables()
{
    if(m_outputWatchUserVariables.isEmpty())return;
    m_outputWatchUserVariables.clear();
    Q_EMIT outputWatchUserVariablesChanged();
}

void TerminalSession::captureOutputWatchLine(const QString &ruleName,const QByteArray &line,
    const QString &annotation,const QString &matchedText)
{
    if(privatePane())return;
    QVariantList captures;
    captures.reserve(32);
    captures.append(QVariantMap{{QStringLiteral("ruleName"),ruleName},
        {QStringLiteral("capturedAt"),QDateTime::currentDateTime().toString(Qt::ISODate)},
        {QStringLiteral("line"),safeOutputWatchCapture(line)},
        {QStringLiteral("annotation"),safeOutputWatchCapture(annotation.toUtf8()).left(1024)},
        {QStringLiteral("match"),safeOutputWatchCapture(matchedText.toUtf8()).left(512)}});
    for(qsizetype index=0;index<m_outputWatchCaptures.size()&&captures.size()<32;++index)
        captures.append(m_outputWatchCaptures[index]);
    m_outputWatchCaptures=std::move(captures);
    Q_EMIT outputWatchCapturesChanged();
}

void TerminalSession::queueOutputWatchDraft(const QString &ruleName, const QString &text)
{
    if (privatePane()) return;
    const auto cleaned = safeOutputWatchCapture(text.toUtf8()).left(1024);
    if (cleaned.isEmpty()) return;
    QVariantList drafts;
    drafts.reserve(16);
    drafts.append(QVariantMap{{QStringLiteral("id"),QUuid::createUuid().toString(QUuid::WithoutBraces)},
        {QStringLiteral("ruleName"),ruleName},{QStringLiteral("created"),QDateTime::currentDateTime().toString(Qt::ISODate)},
        {QStringLiteral("text"),cleaned}});
    for (qsizetype index = 0; index < m_outputWatchDrafts.size() && drafts.size() < 16; ++index)
        drafts.append(m_outputWatchDrafts[index]);
    m_outputWatchDrafts = std::move(drafts);
    Q_EMIT outputWatchDraftsChanged();
    setAttention(true);
}

bool TerminalSession::removeOutputWatchDraft(const QString &id)
{
    if (privatePane() || id.isEmpty()) return false;
    const auto it = std::find_if(m_outputWatchDrafts.begin(), m_outputWatchDrafts.end(), [&](const QVariant &entry) {
        return entry.toMap().value(QStringLiteral("id")).toString() == id;
    });
    if (it == m_outputWatchDrafts.end()) return false;
    m_outputWatchDrafts.erase(it);
    Q_EMIT outputWatchDraftsChanged();
    return true;
}

void TerminalSession::clearOutputWatchDrafts()
{
    if (m_outputWatchDrafts.isEmpty()) return;
    m_outputWatchDrafts.clear();
    Q_EMIT outputWatchDraftsChanged();
}

void TerminalSession::clearOutputWatchCaptures()
{
    if(m_outputWatchCaptures.isEmpty())return;
    m_outputWatchCaptures.clear();
    Q_EMIT outputWatchCapturesChanged();
}

void TerminalSession::clearOutputWatchEffects()
{
    if (!m_outputWatchProfileOverrides.isEmpty()) {
        const bool restoreSixelSetting = m_outputWatchProfileOverrides.contains(QStringLiteral("sixel-scrolls-right"));
        const bool restoreClipboardWritePolicy = m_outputWatchProfileOverrides.contains(QStringLiteral("allow-terminal-clipboard-writes"));
        m_outputWatchProfileOverrides.clear();
        if (restoreSixelSetting) Session::setSixelScrollsRight(effectiveSixelScrollsRight());
        if (restoreClipboardWritePolicy) updateTerminalClipboardWritePolicy();
        Q_EMIT outputWatchSettingsChanged();
    }
    updateOutputWatchIdleInhibition();
    stopOutputWatchCoprocess();
    clearOutputWatchHighlights();
    clearOutputWatchLinks();
    clearOutputWatchTabColor();
    if(!m_outputWatchTitle.isEmpty()){
        m_outputWatchTitle.clear();
        Q_EMIT titleChanged();
    }
    clearOutputWatchStatus();
    clearOutputWatchUserVariables();
    clearOutputWatchCaptures();
    clearOutputWatchDrafts();
}

bool TerminalSession::startOutputWatchCoprocess(const QString &command, const QStringList &captures, bool silent)
{
    if (privatePane() || isReadOnly() || state() != State::Running || m_outputWatchCoprocess) return false;
    const auto arguments = outputWatchProcessArguments(command, captures);
    if (!arguments) return false;

    auto *process = new QProcess(this);
    process->setProcessChannelMode(QProcess::SeparateChannels);
    m_outputWatchCoprocess = process;
    m_outputWatchCoprocessPendingInput.clear();
    m_outputWatchCoprocessSilent = silent;
    m_outputWatchCoprocessStopping = false;
    connect(process, &QProcess::started, this, [this, process] {
        if (m_outputWatchCoprocess != process) return;
        if (m_outputWatchCoprocessSilent) setTerminalOutputSuppressed(true);
        flushOutputWatchCoprocessInput();
    });
    connect(process, &QProcess::readyReadStandardOutput, this, &TerminalSession::forwardOutputWatchCoprocessOutput);
    connect(process, &QProcess::readyReadStandardError, process, [process] {
        process->readAllStandardError();
    });
    connect(process, &QProcess::finished, this,
        [this, process](int, QProcess::ExitStatus) {
            if (m_outputWatchCoprocess == process) {
                forwardOutputWatchCoprocessOutput();
                finishOutputWatchCoprocess();
            }
            process->deleteLater();
        });
    connect(process, &QProcess::errorOccurred, this, [this, process](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart || m_outputWatchCoprocess != process) return;
        finishOutputWatchCoprocess();
        process->deleteLater();
    });

    Q_EMIT outputWatchCoprocessChanged();
    Q_EMIT iconNameChanged();
    process->start(arguments->constFirst(), arguments->mid(1));
    return true;
}

void TerminalSession::flushOutputWatchCoprocessInput()
{
    if (!m_outputWatchCoprocess || m_outputWatchCoprocessStopping
        || m_outputWatchCoprocess->state() != QProcess::Running || m_outputWatchCoprocessPendingInput.isEmpty()) return;
    const auto pending = std::exchange(m_outputWatchCoprocessPendingInput, {});
    if (m_outputWatchCoprocess->write(pending) != pending.size()) stopOutputWatchCoprocess();
}

void TerminalSession::forwardOutputWatchCoprocessOutput()
{
    if (!m_outputWatchCoprocess || m_outputWatchCoprocessStopping) return;
    const auto bytes = m_outputWatchCoprocess->readAllStandardOutput();
    if (bytes.isEmpty()) return;
    if (bytes.size() > MaxCoprocessPipeBytes || privatePane() || isReadOnly()
        || state() != State::Running || !sendInteractiveInput(bytes)) {
        stopOutputWatchCoprocess();
    }
}

void TerminalSession::finishOutputWatchCoprocess()
{
    if (!m_outputWatchCoprocess) return;
    m_outputWatchCoprocess = nullptr;
    m_outputWatchCoprocessPendingInput.clear();
    m_outputWatchCoprocessSilent = false;
    m_outputWatchCoprocessStopping = false;
    setTerminalOutputSuppressed(false);
    Q_EMIT outputWatchCoprocessChanged();
    Q_EMIT iconNameChanged();
}

bool TerminalSession::stopOutputWatchCoprocess()
{
    auto *process = m_outputWatchCoprocess;
    if (!process) return false;
    m_outputWatchCoprocessStopping = true;
    m_outputWatchCoprocessPendingInput.clear();
    m_outputWatchCoprocessSilent = false;
    setTerminalOutputSuppressed(false);
    if (process->state() == QProcess::Running) {
        process->terminate();
        const QPointer<QProcess> guard{process};
        QTimer::singleShot(1000, this, [guard] {
            if (guard && guard->state() != QProcess::NotRunning) guard->kill();
        });
    } else if (process->state() == QProcess::Starting) {
        process->kill();
    } else {
        finishOutputWatchCoprocess();
        process->deleteLater();
    }
    return true;
}

void TerminalSession::setProgramMarksEnabled(bool enabled)
{
    enabled=enabled&&!privatePane();
    if(m_programMarksEnabled==enabled)return;
    m_programMarksEnabled=enabled;Q_EMIT marksChanged();
}

bool TerminalSession::applyOutputWatchProfileSetting(const QString &setting, bool enabled)
{
    if (privatePane() || state() != State::Running) return false;
    if (setting == QLatin1String("command-timeline")) {
        if (enabled) return commandTracking() || startCommandTracking(false, false);
        if (commandTracking()) stopCommandTracking();
        return !commandTracking();
    }
    if (setting == QLatin1String("command-text-capture") || setting == QLatin1String("command-output-capture")) {
        const bool captureText = setting == QLatin1String("command-text-capture");
        bool started = false;
        if (enabled && !commandTracking()) {
            started = startCommandTracking(!captureText, captureText);
            if (!started) return false;
        }
        if (!commandTracking()) return !enabled;
        const bool previous = captureText ? m_commands.captureCommandText() : m_commands.captureOutput();
        if (captureText) m_commands.setCaptureCommandText(enabled);
        else m_commands.setCaptureOutput(enabled);
        if (!started && previous != enabled) {
            Q_EMIT commandTimelineChanged();
            Q_EMIT iconNameChanged();
        }
        return captureText ? m_commands.captureCommandText() == enabled : m_commands.captureOutput() == enabled;
    }
    if (setting == QLatin1String("prevent-idle-sleep")) {
        const auto existing = m_outputWatchProfileOverrides.constFind(setting);
        if (existing == m_outputWatchProfileOverrides.cend() || existing.value() != enabled) {
            m_outputWatchProfileOverrides.insert(setting, enabled);
            m_outputWatchIdleInhibitUnavailable = false;
            updateOutputWatchIdleInhibition();
            Q_EMIT outputWatchSettingsChanged();
        }
        return m_outputWatchProfileOverrides.value(setting) == enabled;
    }
    if (setting == QLatin1String("interactive-app-output-watches")) {
        if (m_outputWatchesInInteractiveApps != enabled) {
            m_outputWatchesInInteractiveApps = enabled;
            if (!enabled) resetWatchProgress();
            Q_EMIT outputWatchSettingsChanged();
        }
        return m_outputWatchesInInteractiveApps == enabled;
    }
    if (setting == QLatin1String("program-marks")) {
        setProgramMarksEnabled(enabled);
        return m_programMarksEnabled == enabled;
    }
    if (setting == QLatin1String("command-failure-watch")) {
        if (enabled && !commandTracking() && !startCommandTracking(false, false)) return false;
        setCommandFailureWatch(enabled);
        return m_commandFailureWatch == enabled;
    }
    if (setting == QLatin1String("command-completion-watch")) {
        if (enabled && !commandTracking() && !startCommandTracking(false, false)) return false;
        setCommandCompletionWatch(enabled);
        return m_commandCompletionWatch == enabled;
    }
    if (setting == QLatin1String("monitor-activity")) {
        setMonitorActivity(enabled);
        return monitorActivity() == enabled;
    }
    if (setting == QLatin1String("monitor-silence")) {
        setMonitorSilence(enabled);
        return monitorSilence() == enabled;
    }
    if (setting == QLatin1String("read-only")) {
        setReadOnly(enabled);
        return isReadOnly() == enabled;
    }
    static const QSet<QString> liveTerminalSettings{
        QStringLiteral("show-scrollbar"), QStringLiteral("auto-hide-scrollbar"),
        QStringLiteral("visual-bell"), QStringLiteral("cursor-blink"),
        QStringLiteral("bold-font"), QStringLiteral("bold-bright-colors"),
        QStringLiteral("sixel-scrolls-right"), QStringLiteral("confirm-multiline-paste"), QStringLiteral("copy-on-select"),
        QStringLiteral("confirm-control-code-paste"), QStringLiteral("confirm-large-paste"),
        QStringLiteral("require-ctrl-for-links"), QStringLiteral("allow-bracketed-paste"),
        QStringLiteral("allow-terminal-clipboard-writes"), QStringLiteral("allow-terminal-clipboard-reads"),
        QStringLiteral("allow-terminal-primary-reads"),
        QStringLiteral("allow-alternate-scroll"), QStringLiteral("allow-application-title"),
        QStringLiteral("allow-mouse-reporting"), QStringLiteral("allow-mouse-wheel-reporting"),
        QStringLiteral("restrict-mouse-reporting-to-alternate-screen"),
        QStringLiteral("allow-mouse-clicks-and-drags")};
    if (liveTerminalSettings.contains(setting)) {
        const auto existing = m_outputWatchProfileOverrides.constFind(setting);
        if (existing == m_outputWatchProfileOverrides.cend() || existing.value() != enabled) {
            m_outputWatchProfileOverrides.insert(setting, enabled);
            if (setting == QLatin1String("sixel-scrolls-right")) Session::setSixelScrollsRight(enabled);
            if (setting == QLatin1String("allow-terminal-clipboard-writes")) updateTerminalClipboardWritePolicy();
            if (setting == QLatin1String("allow-application-title") && !enabled) clearApplicationTitle();
            Q_EMIT outputWatchSettingsChanged();
        }
        return m_outputWatchProfileOverrides.value(setting) == enabled;
    }
    static const QHash<QString, QString> notificationSettings{
        {QStringLiteral("notify-bell"), QStringLiteral("bell")},
        {QStringLiteral("notify-activity"), QStringLiteral("activity")},
        {QStringLiteral("notify-silence"), QStringLiteral("silence")},
        {QStringLiteral("notify-output-watch"), QStringLiteral("output-watch")},
        {QStringLiteral("notify-process-exit"), QStringLiteral("process-exit")},
        {QStringLiteral("notify-command-failure"), QStringLiteral("command-failure")},
        {QStringLiteral("notify-command-completion"), QStringLiteral("command-complete")},
    };
    if (notificationSettings.contains(setting)) {
        m_outputWatchNotificationOverrides.insert(setting, enabled);
        return true;
    }
    if (setting == QLatin1String("notify-while-focused")) {
        m_outputWatchNotificationOverrides.insert(setting, enabled);
        return true;
    }
    return false;
}

void TerminalSession::updateOutputWatchIdleInhibition()
{
    const bool requested = !privatePane() && state() == State::Running && isBusy()
        && m_outputWatchProfileOverrides.value(QStringLiteral("prevent-idle-sleep"), false);
    if (!requested) {
        m_outputWatchIdleInhibitUnavailable = false;
        releaseOutputWatchIdleInhibition();
        return;
    }
    if (m_outputWatchIdleInhibitCookie.has_value() || m_outputWatchIdleInhibitRequest || m_outputWatchIdleInhibitUnavailable) return;

    auto request = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.ScreenSaver"),
        QStringLiteral("/org/freedesktop/ScreenSaver"), QStringLiteral("org.freedesktop.ScreenSaver"),
        QStringLiteral("Inhibit"));
    request << QStringLiteral("io.github.snapetech_org.kwing")
            << i18n("A foreground terminal job is running.");
    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(request), QCoreApplication::instance());
    m_outputWatchIdleInhibitRequest = watcher;
    const QPointer<TerminalSession> session{this};
    connect(watcher, &QDBusPendingCallWatcher::finished, QCoreApplication::instance(), [session, watcher] {
        const QDBusPendingReply<quint32> reply = *watcher;
        watcher->deleteLater();
        const bool succeeded = !reply.isError();
        const quint32 cookie = succeeded ? reply.value() : 0;
        if (!session) {
            if (succeeded) {
                auto release = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.ScreenSaver"),
                    QStringLiteral("/org/freedesktop/ScreenSaver"), QStringLiteral("org.freedesktop.ScreenSaver"),
                    QStringLiteral("UnInhibit"));
                release << cookie;
                QDBusConnection::sessionBus().asyncCall(release);
            }
            return;
        }
        if (session->m_outputWatchIdleInhibitRequest == watcher)
            session->m_outputWatchIdleInhibitRequest = nullptr;
        if (!succeeded) {
            session->m_outputWatchIdleInhibitUnavailable = true;
            return;
        }
        const bool stillRequested = !session->privatePane() && session->state() == State::Running
            && session->isBusy()
            && session->m_outputWatchProfileOverrides.value(QStringLiteral("prevent-idle-sleep"), false);
        if (!stillRequested) {
            auto release = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.ScreenSaver"),
                QStringLiteral("/org/freedesktop/ScreenSaver"), QStringLiteral("org.freedesktop.ScreenSaver"),
                QStringLiteral("UnInhibit"));
            release << cookie;
            QDBusConnection::sessionBus().asyncCall(release);
            return;
        }
        session->m_outputWatchIdleInhibitCookie = cookie;
        session->m_outputWatchIdleInhibitActive = true;
        Q_EMIT session->outputWatchSettingsChanged();
    });
}

void TerminalSession::releaseOutputWatchIdleInhibition(bool notify)
{
    if (m_outputWatchIdleInhibitCookie.has_value()) {
        auto release = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.ScreenSaver"),
            QStringLiteral("/org/freedesktop/ScreenSaver"), QStringLiteral("org.freedesktop.ScreenSaver"),
            QStringLiteral("UnInhibit"));
        release << *m_outputWatchIdleInhibitCookie;
        QDBusConnection::sessionBus().asyncCall(release);
        m_outputWatchIdleInhibitCookie.reset();
    }
    if (m_outputWatchIdleInhibitActive) {
        m_outputWatchIdleInhibitActive = false;
        if (notify) Q_EMIT outputWatchSettingsChanged();
    }
}

QVariantMap TerminalSession::outputWatchProfileSettings() const
{
    QVariantMap result;
    if (privatePane()) return result;
    for (auto it = m_outputWatchProfileOverrides.cbegin(); it != m_outputWatchProfileOverrides.cend(); ++it)
        result.insert(it.key(), it.value());
    return result;
}

QVariantMap TerminalSession::presetProfileSettings() const
{
    QVariantMap result;
    const auto add = [&result](const QString &name, int value) {
        if (value >= 0) result.insert(name, value == 1);
    };
    add(QStringLiteral("show-scrollbar"), m_preset.interaction.showScrollbar);
    add(QStringLiteral("auto-hide-scrollbar"), m_preset.interaction.autoHideScrollbar);
    add(QStringLiteral("visual-bell"), m_preset.interaction.visualBell);
    add(QStringLiteral("bold-font"), m_preset.interaction.boldFont);
    add(QStringLiteral("bold-bright-colors"), m_preset.interaction.boldBrightColors);
    add(QStringLiteral("sixel-scrolls-right"), m_preset.interaction.sixelScrollsRight);
    add(QStringLiteral("confirm-multiline-paste"), m_preset.interaction.confirmMultilinePaste);
    add(QStringLiteral("confirm-control-code-paste"), m_preset.interaction.confirmControlCodePaste);
    add(QStringLiteral("confirm-large-paste"), m_preset.interaction.confirmLargePaste);
    add(QStringLiteral("copy-on-select"), m_preset.interaction.copyOnSelect);
    add(QStringLiteral("require-ctrl-for-links"), m_preset.interaction.requireCtrlForLinks);
    add(QStringLiteral("allow-bracketed-paste"), m_preset.interaction.allowBracketedPaste);
    add(QStringLiteral("allow-terminal-clipboard-writes"), m_preset.interaction.allowTerminalClipboardWrites);
    add(QStringLiteral("allow-terminal-clipboard-reads"), m_preset.interaction.allowTerminalClipboardReads);
    add(QStringLiteral("allow-terminal-primary-reads"), m_preset.interaction.allowTerminalPrimaryReads);
    return result;
}

bool TerminalSession::effectiveSixelScrollsRight() const
{
    const auto override = m_outputWatchProfileOverrides.constFind(QStringLiteral("sixel-scrolls-right"));
    if (override != m_outputWatchProfileOverrides.cend()) return override.value();
    if (m_preset.interaction.sixelScrollsRight >= 0) return m_preset.interaction.sixelScrollsRight == 1;
    return m_settings->sixelScrollsRight();
}

bool TerminalSession::bracketedPasteEnabled() const
{
    if (!Session::bracketedPasteEnabled()) return false;
    const auto override = m_outputWatchProfileOverrides.constFind(QStringLiteral("allow-bracketed-paste"));
    if (override != m_outputWatchProfileOverrides.cend()) return override.value();
    return m_preset.interaction.allowBracketedPaste != 0;
}

bool TerminalSession::effectiveTerminalClipboardWritesEnabled() const
{
    const auto override = m_outputWatchProfileOverrides.constFind(QStringLiteral("allow-terminal-clipboard-writes"));
    if (override != m_outputWatchProfileOverrides.cend()) return override.value();
    return m_preset.interaction.allowTerminalClipboardWrites != 0;
}

int TerminalSession::effectiveTerminalClipboardReadPolicy(QClipboard::Mode location) const
{
    const bool primary = location == QClipboard::Selection;
    const QString key = primary ? QStringLiteral("allow-terminal-primary-reads") : QStringLiteral("allow-terminal-clipboard-reads");
    const auto override = m_outputWatchProfileOverrides.constFind(key);
    if (override != m_outputWatchProfileOverrides.cend()) return override.value() ? 1 : 0;
    return primary ? m_preset.interaction.allowTerminalPrimaryReads : m_preset.interaction.allowTerminalClipboardReads;
}

bool TerminalSession::clipboardPasteEventsAllowed(QClipboard::Mode location) const
{
    return !privatePane() && effectiveTerminalClipboardReadPolicy(location) != 0;
}

GhosttyQt::ClipboardReadReply TerminalSession::readTerminalClipboard(const GhosttyQt::ClipboardReadRequest &request)
{
    using ReadReply = GhosttyQt::ClipboardReadReply;
    ReadReply denied;
    denied.result = ReadReply::Result::Denied;

    auto *clipboard = QGuiApplication::clipboard();
    if (!clipboard) return denied;
    if (request.location == QClipboard::Selection && !clipboard->supportsSelection()) {
        denied.result = ReadReply::Result::Unsupported;
        return denied;
    }

    const int policy = effectiveTerminalClipboardReadPolicy(request.location);
    if (privatePane() || policy == 0) return denied;

    const QMimeData *mimeData = clipboard->mimeData(request.location);
    const QStringList available = mimeData ? mimeData->formats() : QStringList{};
    if (request.listAvailable && request.mimeTypes.isEmpty()) {
        ReadReply response;
        response.result = ReadReply::Result::Success;
        response.available = available;
        return response;
    }

    ReadReply response;
    response.available = available;
    qsizetype totalBytes{};
    if (mimeData) {
        for (const QString &mime : request.mimeTypes) {
            if (!mimeData->hasFormat(mime) && !(mime == QLatin1String("text/plain") && mimeData->hasText())) continue;
            QByteArray bytes = mime == QLatin1String("text/plain") && !mimeData->hasFormat(mime)
                ? mimeData->text().toUtf8()
                : mimeData->data(mime);
            if (bytes.size() > MaxTerminalClipboardReadBytes - totalBytes) {
                denied.result = ReadReply::Result::IoError;
                return denied;
            }
            totalBytes += bytes.size();
            response.contents.insert(mime, std::move(bytes));
        }
    }

    if (!request.granted && policy != 1) {
        auto *application = qobject_cast<QApplication *>(QCoreApplication::instance());
        if (!application || QThread::currentThread() != application->thread()) return denied;

        QStringList requestedTypes = request.mimeTypes;
        for (QString &mime : requestedTypes) mime = clipboardTextPreview(std::move(mime));
        if (requestedTypes.isEmpty()) requestedTypes.append(i18nd("kwi", "no specific format"));
        if (requestedTypes.size() > 12) {
            const int remaining = requestedTypes.size() - 12;
            requestedTypes = requestedTypes.mid(0, 12);
            requestedTypes.append(i18nd("kwi", "and %1 more formats", remaining));
        }
        QString description = i18nd("kwi", "Requested formats: %1", requestedTypes.join(QStringLiteral(", ")));
        if (mimeData && mimeData->hasText()) {
            const QString preview = clipboardTextPreview(mimeData->text());
            if (!preview.isEmpty()) description += QStringLiteral("\n\n") + i18nd("kwi", "Text preview: %1", preview);
        }
        QImage previewImage;
        for (const QString &mime : request.mimeTypes) {
            if (!mime.startsWith(QLatin1String("image/")) || mime == QLatin1String("image/svg+xml")) continue;
            const auto imageData = response.contents.constFind(mime);
            if (imageData == response.contents.cend() || imageData->isEmpty()) continue;
            QBuffer buffer;
            buffer.setData(*imageData);
            if (!buffer.open(QIODevice::ReadOnly)) continue;
            QImageReader reader(&buffer);
            const QSize dimensions = reader.size();
            if (!dimensions.isValid() || qint64(dimensions.width()) * dimensions.height() > 4'000'000) continue;
            reader.setScaledSize(dimensions.scaled(QSize(256, 192), Qt::KeepAspectRatio));
            previewImage = reader.read();
            if (!previewImage.isNull()) {
                description += QStringLiteral("\n\n")
                    + i18nd("kwi", "Image preview: %1 × %2 pixels", dimensions.width(), dimensions.height());
                break;
            }
        }

        const QPointer<TerminalSession> guard{this};
        const quint64 revision = m_revision;
        const qint64 process = processId();
        const qint64 foregroundProcess = foregroundProcessId();
        const QString context = pasteContext();
        const QString requester = clipboardTextPreview(request.name).trimmed();
        QMessageBox dialog{QMessageBox::Question,
                           i18nd("kwi", "Clipboard access requested"),
                           i18nd("kwi", "%1 wants to read your clipboard.", requester.isEmpty() ? i18nd("kwi", "A terminal program") : requester),
                           QMessageBox::NoButton};
        dialog.setTextFormat(Qt::PlainText);
        dialog.setInformativeText(description);
        dialog.setWindowModality(Qt::ApplicationModal);
        if (!previewImage.isNull()) dialog.setIconPixmap(QPixmap::fromImage(previewImage));
        auto *denyButton = dialog.addButton(i18ndc("kwi", "@action:button", "Deny"), QMessageBox::RejectRole);
        auto *allowButton = dialog.addButton(i18ndc("kwi", "@action:button", "Allow once"), QMessageBox::AcceptRole);
        QAbstractButton *rememberButton = nullptr;
        if (request.canRemember) {
            rememberButton = dialog.addButton(i18ndc("kwi", "@action:button", "Allow for this session"), QMessageBox::AcceptRole);
        }
        dialog.setDefaultButton(qobject_cast<QPushButton *>(denyButton));
        dialog.exec();
        if (!guard) return denied;
        auto *current = guard.data();
        if (current->m_revision != revision || current->processId() != process || current->foregroundProcessId() != foregroundProcess
            || current->pasteContext() != context || current->state() != State::Running || current->privatePane()) return denied;
        if (dialog.clickedButton() != allowButton && dialog.clickedButton() != rememberButton) return denied;
        response.remember = dialog.clickedButton() == rememberButton;
    }

    response.result = ReadReply::Result::Success;
    return response;
}

void TerminalSession::updateTerminalClipboardWritePolicy()
{
    Session::setClipboardWritesEnabled(effectiveTerminalClipboardWritesEnabled());
}

bool TerminalSession::alternateScrollEnabled() const
{
    const auto override = m_outputWatchProfileOverrides.constFind(QStringLiteral("allow-alternate-scroll"));
    const bool permitted = override == m_outputWatchProfileOverrides.cend() ? m_preset.alternateScroll != 0 : override.value();
    if (!permitted) return false;
    const bool applicationRequested = Session::alternateScrollEnabled();
    const bool automatic = m_preset.automaticAlternateScroll == 1 && terminal()
        && terminal()->isModeEnabled(GhosttyQt::Mode::AlternateScreen);
    return applicationRequested || automatic;
}

bool TerminalSession::alternateScrollHorizontalEnabled() const
{
    return alternateScrollEnabled() && m_preset.restrictAlternateScrollToVertical == 0;
}

bool TerminalSession::selectionAutoscrollEnabled() const
{
    return m_preset.disableAlternateScreenDragAutoscroll != 1 || !terminal()
        || !terminal()->isModeEnabled(GhosttyQt::Mode::AlternateScreen);
}

bool TerminalSession::applicationTitleChangesEnabled() const
{
    const auto override = m_outputWatchProfileOverrides.constFind(QStringLiteral("allow-application-title"));
    if (override != m_outputWatchProfileOverrides.cend()) return override.value();
    return m_preset.applicationTitleChanges < 0 || m_preset.applicationTitleChanges == 1;
}

bool TerminalSession::applicationTitleReportingEnabled() const
{
    return !privatePane() && m_preset.titleReporting == 1;
}

bool TerminalSession::mouseReportingEnabled() const
{
    if (!Session::mouseReportingEnabled()) return false;
    const auto override = m_outputWatchProfileOverrides.constFind(QStringLiteral("allow-mouse-reporting"));
    const bool permitted = override == m_outputWatchProfileOverrides.cend() ? m_preset.mouseReporting != 0 : override.value();
    if (!permitted) return false;
    const auto alternateOnly = m_outputWatchProfileOverrides.constFind(QStringLiteral("restrict-mouse-reporting-to-alternate-screen"));
    const bool restrictToAlternate = alternateOnly == m_outputWatchProfileOverrides.cend()
        ? m_preset.mouseAlternateScreenOnly == 1 : alternateOnly.value();
    return !restrictToAlternate
        || (terminal() && terminal()->isModeEnabled(GhosttyQt::Mode::AlternateScreen));
}

bool TerminalSession::mouseClickReportingEnabled() const
{
    if (!Session::mouseClickReportingEnabled()) return false;
    const auto override = m_outputWatchProfileOverrides.constFind(QStringLiteral("allow-mouse-clicks-and-drags"));
    return override == m_outputWatchProfileOverrides.cend() ? m_preset.mouseClickReporting != 0 : override.value();
}

bool TerminalSession::mouseWheelReportingEnabled() const
{
    if (!Session::mouseWheelReportingEnabled()) return false;
    const auto override = m_outputWatchProfileOverrides.constFind(QStringLiteral("allow-mouse-wheel-reporting"));
    return override == m_outputWatchProfileOverrides.cend() ? m_preset.mouseWheelReporting != 0 : override.value();
}

bool TerminalSession::desktopNotificationEnabled(const QString &event) const
{
    const auto setting = event == QLatin1String("command-complete")
        ? QStringLiteral("notify-command-completion") : QStringLiteral("notify-") + event;
    const auto override = m_outputWatchNotificationOverrides.constFind(setting);
    return override == m_outputWatchNotificationOverrides.cend()
        ? m_settings->desktopNotificationEnabled(event) : override.value();
}

bool TerminalSession::notifyWhileFocused() const
{
    const auto override = m_outputWatchNotificationOverrides.constFind(QStringLiteral("notify-while-focused"));
    return override == m_outputWatchNotificationOverrides.cend() ? m_settings->notifyWhileFocused() : override.value();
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

bool TerminalSession::addMark(const QString &name, const QString &note)
{
    return createNamedMark(name, note, false);
}

bool TerminalSession::createNamedMark(const QString &name, const QString &note, bool activeCursor, std::optional<int> historyRow)
{
    if (privatePane() || alternateScreen() || !terminal() || !WorkflowStore::validName(name)
        || note.size() > 1024 || !WorkflowStore::validText(note)) return false;
    if(m_marks.size()>=64){
        QString oldest;
        for(const auto &entry:std::as_const(m_marks))if(entry.toMap().value(QStringLiteral("program")).toBool()){
            oldest=entry.toMap().value(QStringLiteral("id")).toString();break;
        }
        if(oldest.isEmpty())return false;
        removeMark(oldest);
    }
    const auto id = historyRow ? terminal()->markHistoryRow(*historyRow) : activeCursor ? createProgramMark() : createScrollbackMark();
    if (!id) {
        return false;
    }
    m_marks.append(QVariantMap{{QStringLiteral("id"), QString::number(id)}, {QStringLiteral("name"), name},
                               {QStringLiteral("note"), note}, {QStringLiteral("created"), QDateTime::currentDateTime().toString(Qt::ISODate)}});
    Q_EMIT marksChanged();
    return true;
}

bool TerminalSession::addOutputWatchMark(const QString &name, const QString &note, bool stopScrolling, std::optional<int> historyRow)
{
    if (!createNamedMark(name, note, true, historyRow)) return false;
    if (stopScrolling && !m_marks.isEmpty()) {
        const QString id = m_marks.constLast().toMap().value(QStringLiteral("id")).toString();
        if (!jumpToMark(id)) return false;
        // Leave the viewport just above the marked row so a terminal that was
        // following output does not immediately resume following new output.
        if (terminal()) terminal()->scroll(-1);
    }
    return true;
}

bool TerminalSession::foldOutputToNamedMark(const QString &nameTemplate, const QStringList &captures, int lineIndex)
{
    if (privatePane() || alternateScreen() || terminalOutputSuppressed() || !terminal()
        || lineIndex < 0 || lineIndex >= m_outputRowCheckpoints.size()) return false;
    const auto checkpoint = m_outputRowCheckpoints.at(lineIndex);
    if (!checkpoint.exact || checkpoint.row < 0) return false;
    const QString name = expandOutputWatchTemplate(nameTemplate, captures, 100);
    if (!WorkflowStore::validName(name)) return false;

    quint64 closestMark{};
    int closestRow{-1};
    for (const auto &entry : std::as_const(m_marks)) {
        const auto mark = entry.toMap();
        if (mark.value(QStringLiteral("name")).toString() != name) continue;
        bool validId{};
        const quint64 id = mark.value(QStringLiteral("id")).toString().toULongLong(&validId);
        if (!validId) continue;
        const auto row = terminal()->historyRowForMark(id);
        if (row && *row < checkpoint.row && *row > closestRow) {
            closestMark = id;
            closestRow = *row;
        }
    }
    if (!closestMark) return false;
    return terminal()->foldHistoryFromMark(closestMark, checkpoint.row, name) != 0;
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

QString TerminalSession::presetFontFamily() const
{
    return m_preset.fontFamily;
}

qreal TerminalSession::presetFontPointSize() const
{
    return m_preset.fontPointSize;
}

qreal TerminalSession::presetBackgroundOpacity() const
{
    return m_preset.backgroundOpacity;
}

QString TerminalSession::presetCursorStyle() const
{
    return m_preset.cursorStyle;
}

int TerminalSession::presetCursorBlinking() const
{
    return m_preset.cursorBlinking;
}

int TerminalSession::presetScrollbackLines() const
{
    return m_preset.scrollbackLines;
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
    const bool titleChangesWereEnabled = applicationTitleChangesEnabled();
    const bool changed{m_preset.name != preset.name || m_preset.colorScheme != preset.colorScheme
                       || m_preset.lightColorScheme != preset.lightColorScheme || m_preset.darkColorScheme != preset.darkColorScheme
                       || m_preset.fontFamily != preset.fontFamily
                       || !qFuzzyCompare(m_preset.fontPointSize + 1, preset.fontPointSize + 1)
                       || !qFuzzyCompare(m_preset.backgroundOpacity + 2, preset.backgroundOpacity + 2)
                       || m_preset.cursorStyle != preset.cursorStyle || m_preset.cursorBlinking != preset.cursorBlinking
                       || m_preset.scrollbackLines != preset.scrollbackLines
                       || m_preset.applicationTitleChanges != preset.applicationTitleChanges
                       || m_preset.titleReporting != preset.titleReporting || m_preset.mouseReporting != preset.mouseReporting
                       || m_preset.mouseWheelReporting != preset.mouseWheelReporting || m_preset.mouseClickReporting != preset.mouseClickReporting
                       || m_preset.mouseAlternateScreenOnly != preset.mouseAlternateScreenOnly
                       || m_preset.alternateScroll != preset.alternateScroll
                       || m_preset.automaticAlternateScroll != preset.automaticAlternateScroll
                       || m_preset.restrictAlternateScrollToVertical != preset.restrictAlternateScrollToVertical
                       || m_preset.disableAlternateScreenDragAutoscroll != preset.disableAlternateScreenDragAutoscroll
                       || m_preset.interaction != preset.interaction};
    m_preset = std::move(preset);
    setScrollbackLines(m_preset.scrollbackLines == -2 ? m_settings->scrollbackLines() : m_preset.scrollbackLines);
    Session::setSixelScrollsRight(effectiveSixelScrollsRight());
    updateTerminalClipboardWritePolicy();
    if (titleChangesWereEnabled && !applicationTitleChangesEnabled()) clearApplicationTitle();

    if (changed) {
        Q_EMIT currentPresetChanged();
    }
}

QString TerminalSession::title() const
{
    if(!m_outputWatchTitle.isEmpty())return m_outputWatchTitle;
    return m_customTitle.isEmpty() ? m_pendingTitle.value_or(m_titleFormatter.text()) : m_customTitle;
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
    if (attention()) {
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

    if (m_outputWatchCoprocess) {
        return QStringLiteral("network-transmit-receive");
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

    if (m_customTitle == cleaned&&m_outputWatchTitle.isEmpty()) {
        return;
    }

    m_customTitle = cleaned;
    m_outputWatchTitle.clear();
    m_pendingTitle.reset();

    Q_EMIT titleChanged();
}

QString TerminalSession::launchContainerId() const
{
    return m_launchContainerId;
}

QString TerminalSession::remoteWorkingDirectoryUrl() const
{
    if (!m_reportedRemoteDirectoryUrl.isEmpty()) return m_reportedRemoteDirectoryUrl;
    if (!hasSshInfo()) return {};
    if (!terminal()) return {};
    const QUrl url(terminal()->workingDirectoryUrl(), QUrl::StrictMode);
    if (!url.isValid() || url.scheme().compare(QLatin1String("file"), Qt::CaseInsensitive) != 0
        || !url.path().startsWith(QLatin1Char('/')) || !url.userInfo().isEmpty()
        || !url.query().isEmpty() || !url.fragment().isEmpty()) return {};
    const QString encoded = url.toString(QUrl::FullyEncoded);
    return encoded.size() <= 4096 ? encoded : QString{};
}

QString TerminalSession::commandHistoryDirectory() const
{
    if (hasSshInfo()) return {};
    if (m_commands.hasLocalDirectoryReport()) return m_commands.localDirectory();
    return m_lastReportedLocalDirectory.isEmpty() ? workingDirectory() : m_lastReportedLocalDirectory;
}

void TerminalSession::setLaunchContainerId(const QString &id)
{
    m_launchContainerId = id;
}

bool TerminalSession::attention() const
{
    return m_attention != Attention::Idle;
}

void TerminalSession::setAttention(bool newAttention)
{
    // General alerts must not downgrade a bell that has not been acknowledged.
    if (attention() == newAttention) {
        return;
    }

    m_attention = newAttention ? Attention::General : Attention::Idle;

    Q_EMIT attentionChanged();
}

bool TerminalSession::bellPending() const
{
    return m_attention == Attention::Bell;
}

void TerminalSession::markBellPending()
{
    if (bellPending()) {
        return;
    }

    m_attention = Attention::Bell;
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

void TerminalSession::setElevationAccent(bool on)
{
    if (m_elevationAccent == on) return;
    m_elevationAccent = on;
    Q_EMIT privilegeChanged();
}

void TerminalSession::markElevationRequest(const QString &label)
{
    m_requestedElevation = label;
    setPrivatePane(true);
    refreshPrivilege();
}

void TerminalSession::refreshPrivilege()
{
    ++m_revision;
    m_provider.clear();
    if (state() == State::Running) {
        const auto program = foregroundHelper();
        if (!program.isEmpty()) m_provider = program;
    }
    if (m_commands.setLocalBoundary(!m_provider.isEmpty() || !m_requestedElevation.isEmpty()))
        Q_EMIT commandTimelineChanged();
    Q_EMIT privilegeChanged();
}

bool TerminalSession::privilegeBoundary() const
{
    return !isFinished() && (!m_requestedElevation.isEmpty() || !m_provider.isEmpty() || m_commands.context().sensitive());
}

QString TerminalSession::privilegeLabel() const
{
    if (isFinished()) return {};
    QStringList parts;
    if (!m_requestedElevation.isEmpty()) parts << m_requestedElevation;
    else if (!m_provider.isEmpty()) parts << i18n("%1 active", m_provider);
    const auto reported = m_commands.context().trail();
    if (!reported.empty()) parts << i18n("Reported %1", QString::fromStdString(reported));
    return parts.join(QStringLiteral(" · "));
}

bool TerminalSession::mayRememberPaste() const
{
    return !privatePane() && state() == State::Running && !privilegeBoundary() && !isBusy()
        && !hasSshInfo() && launchContainerId().isEmpty() && !alternateScreen() && safeForPasteHistory();
}

bool TerminalSession::privatePane() const
{
    return m_privatePane;
}

QString TerminalSession::bellLocation() const
{
    const auto *pane = qobject_cast<PaneNode *>(parent());
    return pane ? pane->bellLocation() : QString{};
}

void TerminalSession::setPrivatePane(bool enabled)
{
    if (!enabled && !m_requestedElevation.isEmpty()) return;
    if (m_privatePane != enabled) {
        ++m_revision;
        Q_EMIT privilegeChanged();
        if (enabled) {
            discardInputBuffer();
            m_outputWatchNotificationOverrides.clear();
            if (!m_reportedRemoteDirectoryUrl.isEmpty()) {
                m_reportedRemoteDirectoryUrl.clear();
                m_commands.clearRemoteDirectoryUrl();
                Q_EMIT remoteWorkingDirectoryChanged();
            }
            if (m_recording) {
                finishRecording(false);
            }
            clearOutputWatchEffects();
            setExitWatch(0);
            clearOutputRules();
            stopCommandTracking();
            clearCommandTimeline();
            if (terminal()) {
                for (const auto &entry : std::as_const(m_marks)) {
                    removeScrollbackMark(entry.toMap().value(QStringLiteral("id")).toString().toULongLong());
                }
            }
            m_marks.clear();
            m_programMarksEnabled=false;
        }
        m_privatePane = enabled;
        Q_EMIT marksChanged();
        Q_EMIT privatePaneChanged();
        Q_EMIT iconNameChanged();
    }
}

bool TerminalSession::setInputBuffering(bool enabled)
{
    if (privatePane()) return false;
    const bool wasBuffering = inputBuffering();
    if (!Session::setInputBuffering(enabled)) return false;
    if (wasBuffering != inputBuffering()) Q_EMIT iconNameChanged();
    return true;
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
