// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: LGPL-2.1-only OR LGPL-3.0-only OR LicenseRef-KDE-Accepted-LGPL

#include "Session.h"
#include <HistoryReader.h>
#include "ProcessLaunch.h"
#include "process/SshMetadataResolver_p.h"
#include <KLocalizedString>
#include <KUser>
#include <QClipboard>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QMetaType>
#include <QMimeData>
#include <QRegularExpression>
#include <QSysInfo>
#include <QUrl>
#include <algorithm>
#include <cmath>
#include <utility>

namespace Kwi
{
namespace
{
QString terminalErrorMessage(GhosttyQt::Terminal::Error error)
{
    switch (error) {
    case GhosttyQt::Terminal::Error::None:
        return {};
    case GhosttyQt::Terminal::Error::AllocationFailed:
        return i18nd("kwi-terminal", "Could not allocate terminal state.");
    case GhosttyQt::Terminal::Error::RenderStateFailed:
        return i18nd("kwi-terminal", "Could not capture terminal render state.");
    }

    Q_UNREACHABLE();
}

bool stableOutputRowPosition(const QByteArray &segment)
{
    QString controls = QString::fromLatin1(segment);
    static const QRegularExpression sgr(QStringLiteral("\\x1B\\[[0-?]*[ -/]*m"));
    static const QRegularExpression osc(QStringLiteral("\\x1B\\][^\\x07\\x1B]*(?:\\x07|\\x1B\\\\)"));
    controls.remove(sgr);
    controls.remove(osc);
    for (qsizetype i = 0; i < controls.size(); ++i) {
        const QChar character = controls.at(i);
        const ushort code = character.unicode();
        if (code == '\r' && controls.value(i + 1) == QLatin1Char('\n')) continue;
        if ((code < 0x20 && code != '\n' && code != '\t' && code != '\a') || code == '\r' || code == '\b') return false;
    }
    return !controls.contains(QChar(0x1b));
}

QString safeWindowTitleReport(const QString &title)
{
    QString safe;
    safe.reserve(std::min<qsizetype>(title.size(), 256));
    for (const QChar character : title) {
        const bool allowed = character.isLetterOrNumber() || character.isSpace() || QStringLiteral("-_./:@+").contains(character);
        safe.append(allowed ? character : QLatin1Char(' '));
        if (safe.size() >= 256) break;
    }
    safe = safe.simplified();
    if (safe.size() > 256) {
        safe.truncate(256);
        if (!safe.isEmpty() && safe.back().isHighSurrogate()) safe.chop(1);
    }
    return safe;
}
}

Session::Session(QObject *parent)
    : QObject{parent}
    , m_sshMetadata{std::make_unique<SshMetadataResolver>()}
    , m_launchedProgramName{i18nd("kwi-terminal", "Terminal")}
    , m_localUserName{KUser().loginName()}
    , m_localHostName{QSysInfo::machineHostName()}
    , m_homeDirectory{QDir::homePath()}
{
    connect(m_sshMetadata.get(), &SshMetadataResolver::changed, this, &Session::sshInfoChanged);
    m_terminal = std::make_unique<GhosttyQt::Terminal>(m_columns, m_rows, m_scrollbackLines);

    if (!m_terminal->isValid()) {
        m_error = terminalErrorMessage(m_terminal->error());
        m_terminal.reset();
        m_state = State::Failed;
    } else {
        m_terminal->setTerminfoName("xterm-256color");
        m_terminal->setApplicationIdentity(QByteArray("Kwi (libghostty " + GhosttyQt::Terminal::version().toUtf8() + ")"));
        m_terminal->setClipboardWriteHandler([](std::unique_ptr<QMimeData> contents, QClipboard::Mode mode) {
            auto *clipboard = QGuiApplication::clipboard();

            if (mode == QClipboard::Selection && !clipboard->supportsSelection()) {
                return false;
            }

            if (contents) {
                clipboard->setMimeData(contents.release(), mode);
            } else {
                clipboard->clear(mode);
            }

            return true;
        });

        // Read-only mode still allows terminal protocol replies.
        connect(m_terminal.get(), &GhosttyQt::Terminal::writeRequested, &m_process, &PtyProcess::write);
        connect(this, &Session::protocolReplyRequested, &m_process, &PtyProcess::write);
        connect(m_terminal.get(), &GhosttyQt::Terminal::titleChanged, this, [this](const QString &value) {
            if (!applicationTitleChangesEnabled()) return;
            QString title{value.left(256)};

            for (QChar &character : title) {
                if (character.isNonCharacter() || character.category() == QChar::Other_Control) {
                    character = QLatin1Char(' ');
                }
            }

            if (!title.isEmpty() && title.back().isHighSurrogate()) {
                title.chop(1);
            }

            if (!m_hasApplicationTitle || m_applicationTitle != title) {
                m_hasApplicationTitle = true;
                m_applicationTitle = title;

                Q_EMIT applicationTitleChanged();
            }
        });

        connect(m_terminal.get(), &GhosttyQt::Terminal::workingDirectoryChanged, this, [this] {
            m_reportedWorkingDirectory.clear();
            m_directoryObservedBeforeReport.clear();
            refreshSessionMetadata();
        });
        connect(m_terminal.get(), &GhosttyQt::Terminal::bell, this, &Session::bell);
        connect(m_terminal.get(), &GhosttyQt::Terminal::programMarkRequested, this, &Session::programMarkRequested);
        connect(m_terminal.get(), &GhosttyQt::Terminal::programStatusReported, this, &Session::updateProgramStatus);
        connect(m_terminal.get(), &GhosttyQt::Terminal::frameChanged, &m_events, &SessionEvents::frameChanged);
        connect(m_terminal.get(), &GhosttyQt::Terminal::errorOccurred, this, [this](GhosttyQt::Terminal::Error error) {
            reportError(terminalErrorMessage(error));
        });
    }

    connect(&m_process, &PtyProcess::processInfoChanged, this, &Session::refreshSessionMetadata);
    connect(&m_process, &PtyProcess::dataReceived, this, &Session::feed);
    m_silenceTimer.setSingleShot(true);
    m_silenceTimer.setTimerType(Qt::PreciseTimer);

    connect(&m_silenceTimer, &QTimer::timeout, this, [this] {
        if (m_monitorSilence && !isFinished() && !m_closeRequested) {
            Q_EMIT silenceDetected();
        }
    });

    connect(&m_process, &PtyProcess::started, this, [this] {
        m_started = true;
        const QString name{QFileInfo(m_process.program()).fileName()};

        if (!name.isEmpty() && m_launchedProgramName != name) {
            m_launchedProgramName = name;

            Q_EMIT launchedProgramNameChanged();
        }

        if (!m_closeRequested) {
            setState(State::Running);
        }

        if (m_monitorSilence) {
            m_silenceTimer.start(silenceSeconds() * 1000);
        }

        refreshSessionMetadata();

        Q_EMIT started();
    });

    connect(&m_process, &PtyProcess::errorOccurred, this, &Session::reportError);
    connect(&m_process, &PtyProcess::exited, this, &Session::finish);
}

Session::~Session() = default;

QString Session::executable() const
{
    return m_executable;
}

void Session::setExecutable(const QString &newExecutable)
{
    if (isActive() || m_closeRequested || m_executable == newExecutable) {
        return;
    }

    m_executable = newExecutable;

    Q_EMIT launchChanged();
}

QStringList Session::arguments() const
{
    return m_arguments;
}

void Session::setArguments(const QStringList &newArguments)
{
    if (isActive() || m_closeRequested || m_arguments == newArguments) {
        return;
    }

    m_arguments = newArguments;

    Q_EMIT launchChanged();
}

QString Session::initialDirectory() const
{
    return m_initialDirectory;
}

void Session::setInitialDirectory(const QString &directory)
{
    if (isActive() || m_closeRequested || m_initialDirectory == directory) {
        return;
    }

    m_initialDirectory = directory;

    Q_EMIT launchChanged();
}

QVariantMap Session::environmentChanges() const
{
    return m_environmentChanges;
}

void Session::setEnvironmentChanges(const QVariantMap &changes)
{
    if (isActive() || m_closeRequested || m_environmentChanges == changes) {
        return;
    }

    m_environmentChanges = changes;

    Q_EMIT launchChanged();
}

bool Session::start()
{
    if (isActive() || m_closeRequested || !m_terminal) {
        return false;
    }

    TerminalLaunch launch;
    launch.program = m_executable;
    launch.arguments = m_arguments;
    launch.directory = m_initialDirectory;

    for (auto it = m_environmentChanges.cbegin(); it != m_environmentChanges.cend(); ++it) {
        const QVariant &value = it.value();

        if (!value.isNull() && value.metaType().id() != QMetaType::QString) {
            reportError(i18nd("kwi-terminal", "The terminal environment contains an invalid assignment."));

            return false;
        }

        launch.environmentChanges.insert(it.key(), value.isNull() ? std::nullopt : std::optional<QString>{value.toString()});
    }

    return start(launch);
}

bool Session::start(const TerminalLaunch &launch, int masterFd)
{
    if (!m_terminal || m_closeRequested || isActive()) {
        return false;
    }

    const QString error{launch.validationError()};

    if (!error.isEmpty()) {
        reportError(error);

        return false;
    }

    QVariantMap changes;

    for (auto it = launch.environmentChanges.cbegin(); it != launch.environmentChanges.cend(); ++it) {
        changes.insert(it.key(), it.value() ? QVariant{*it.value()} : QVariant::fromValue(nullptr));
    }

    const bool recipeChanged{m_executable != launch.program || m_arguments != launch.arguments || m_initialDirectory != launch.directory
                             || m_environmentChanges != changes};
    m_titleReportParserState = TitleReportParserState::Ground;
    m_titleReportCsi.clear();
    m_executable = launch.program;
    m_arguments = launch.arguments;
    m_initialDirectory = launch.directory;
    m_environmentChanges = std::move(changes);

    m_terminal->clearProcessMetadata();
    m_reportedWorkingDirectory.clear();
    m_directoryObservedBeforeReport.clear();
    m_started = false;
    const bool exitCodeChanged{std::exchange(m_exitCode, 0) != 0};
    const QString name{launch.program.isEmpty() ? i18nd("kwi-terminal", "Terminal") : QFileInfo(launch.program).fileName()};
    const bool nameChanged{std::exchange(m_launchedProgramName, name) != name};
    const QString directory{launch.directory.isEmpty() ? QDir::homePath() : launch.directory};
    const bool directoryChanged{std::exchange(m_currentDirectory, directory) != directory};
    const bool hadTitle{std::exchange(m_hasApplicationTitle, false)};
    m_applicationTitle.clear();
    const bool hadError{!m_error.isEmpty()};
    m_error.clear();

    setState(State::Starting);

    if (recipeChanged) {
        Q_EMIT launchChanged();
    }

    if (exitCodeChanged) {
        Q_EMIT exitStatusChanged();
    }

    if (hadError) {
        Q_EMIT errorChanged();
    }

    if (nameChanged) {
        Q_EMIT launchedProgramNameChanged();
    }

    if (directoryChanged) {
        Q_EMIT workingDirectoryChanged(m_currentDirectory);
    }

    if (hadTitle) {
        Q_EMIT applicationTitleChanged();
    }

    if (m_closeRequested) {
        return false;
    }

    m_terminal->setTerminfoName(launch.environment().value(QStringLiteral("TERM")).toUtf8());
    TerminalLaunch resolved{launch};
    resolved.directory = directory;
    const bool accepted{m_process.start(resolved, m_columns, m_rows, masterFd)};

    if (!accepted) {
        finish(127);

        return false;
    }

    m_process.resize(m_columns, m_rows, m_cellPixels);

    return true;
}

bool Session::attachTeletype(int masterFd)
{
    if (!m_terminal || m_closeRequested || isActive()) {
        return false;
    }

    m_titleReportParserState = TitleReportParserState::Ground;
    m_titleReportCsi.clear();
    m_started = false;
    m_exitCode = 0;
    m_error.clear();

    setState(State::Starting);

    if (m_closeRequested) {
        return false;
    }

    const bool attached{m_process.attach(masterFd, m_columns, m_rows)};

    if (attached) {
        m_process.resize(m_columns, m_rows, m_cellPixels);
    } else {
        finish(127);
    }

    return attached;
}

Session::State Session::state() const
{
    return m_state;
}

void Session::setState(State newState)
{
    if (m_state == newState) {
        return;
    }

    const bool wasActive{isActive()};
    const bool wasFinished{isFinished()};
    m_state = newState;

    if (newState != State::Running) {
        m_sshMetadata->setProcess({});
    }

    Q_EMIT stateChanged();

    if (wasActive != isActive()) {
        Q_EMIT activeChanged();
    }

    if (wasFinished != isFinished()) {
        Q_EMIT exitStatusChanged();
    }
}

void Session::finish(int code, QProcess::ExitStatus status)
{
    if (isFinished()) {
        return;
    }

    const bool crashed{status == QProcess::CrashExit && !m_closeRequested};
    m_titleReportParserState = TitleReportParserState::Ground;
    m_titleReportCsi.clear();
    const State result{crashed || (!m_started && !m_error.isEmpty()) ? State::Failed : State::Exited};
    discardInputBuffer();
    m_exitCode = code;
    m_progress = {};

    if (crashed) {
        reportError(i18nd("kwi-terminal", "Program '%1' crashed.", m_launchedProgramName));
    }

    setMonitorActivity(false);
    setMonitorSilence(false);

    refreshSessionMetadata();

    Q_EMIT progressChanged();
    if (m_programStatuses.removeIf([](const auto &status) {
            using State = GhosttyQt::ProgramStatus::State;
            return status.state != State::Done && status.state != State::Error;
        })) {
        Q_EMIT programStatusChanged();
    }

    setState(result);

    Q_EMIT exited(code);
}

bool Session::isActive() const
{
    return m_state == State::Starting || m_state == State::Running || m_state == State::Closing;
}

bool Session::isFinished() const
{
    return m_state == State::Exited || m_state == State::Failed;
}

int Session::exitCode() const
{
    return m_exitCode;
}

void Session::close()
{
    if (std::exchange(m_closeRequested, true)) {
        return;
    }

    setMonitorActivity(false);
    setMonitorSilence(false);

    if (m_state == State::Starting && !m_started && !m_process.isRunning()) {
        // A host can cancel the launch from the Starting state notification.
        finish(0);
    } else if (isActive()) {
        setState(State::Closing);

        m_process.close();
    } else if (!isFinished()) {
        finish(0);
    }
}

SessionEvents *Session::events()
{
    return &m_events;
}

void Session::refreshProcessInfo()
{
    m_process.refreshProcessInfo([this] {
        Q_EMIT processInfoRefreshed();
    });
}

void Session::refreshProcessInfo(std::function<void()> completed)
{
    m_process.refreshProcessInfo(std::move(completed));
}

void Session::refreshSessionMetadata()
{
    if (!isFinished() && !m_closeRequested && (m_started || !isActive())) {
        const QString observed{observedDirectory()};
        QString directory{observed};
        if (!m_reportedWorkingDirectory.isEmpty()) {
            if (observed == m_reportedWorkingDirectory || observed != m_directoryObservedBeforeReport) {
                m_reportedWorkingDirectory.clear();
                m_directoryObservedBeforeReport.clear();
            } else {
                directory = m_reportedWorkingDirectory;
            }
        }

        if (directory != m_currentDirectory) {
            m_currentDirectory = directory;

            Q_EMIT workingDirectoryChanged(directory);
        }
    }

    const qint64 foregroundId{foregroundCommandId()};
    const QString foregroundName{foregroundId > 0 ? foregroundCommandName() : QString()};
    const bool foregroundChanged{foregroundId != m_notifiedForegroundId || foregroundName != m_notifiedForegroundName};
    m_notifiedForegroundId = foregroundId;
    m_notifiedForegroundName = foregroundName;
    m_sshMetadata->setProcess(m_state == State::Running ? m_process.sshProcessInfo() : SshProcessInfo{});

    Q_EMIT processInfoChanged();

    if (foregroundChanged) {
        Q_EMIT foregroundCommandChanged();
    }
}

QString Session::applicationTitle() const
{
    return m_applicationTitle;
}

void Session::clearApplicationTitle()
{
    if (!m_hasApplicationTitle && m_applicationTitle.isEmpty()) return;
    m_hasApplicationTitle = false;
    m_applicationTitle.clear();
    Q_EMIT applicationTitleChanged();
}

bool Session::hasApplicationTitle() const
{
    return m_hasApplicationTitle;
}

QString Session::launchedProgramName() const
{
    return m_launchedProgramName;
}

QString Session::workingDirectory() const
{
    return m_currentDirectory;
}

bool Session::reportLocalWorkingDirectory(const QString &path)
{
    if (m_state != State::Running || m_closeRequested || !QDir::isAbsolutePath(path)) return false;
    const QFileInfo info{path};
    if (!info.isDir()) return false;
    const QString directory{QDir::cleanPath(info.absoluteFilePath())};
    m_directoryObservedBeforeReport = observedDirectory();
    m_reportedWorkingDirectory = directory;
    if (directory == m_currentDirectory) return true;
    m_currentDirectory = directory;
    Q_EMIT workingDirectoryChanged(directory);
    return true;
}

QString Session::localUserName() const
{
    return m_localUserName;
}

QString Session::localHostName() const
{
    return m_localHostName;
}

QString Session::homeDirectory() const
{
    return m_homeDirectory;
}

bool Session::hasSshInfo() const
{
    return m_sshMetadata->available();
}

QString Session::sshUserName() const
{
    return m_sshMetadata->info().userName;
}

QString Session::sshHostName() const
{
    return m_sshMetadata->info().hostName;
}

QString Session::sshOriginalHostName() const
{
    return m_sshMetadata->info().originalHostName;
}

int Session::sshPort() const
{
    return m_sshMetadata->info().port;
}

QString Session::sshRemoteCommand() const
{
    return m_sshMetadata->info().remoteCommand;
}

bool Session::alternateScreen() const
{
    return m_terminal && m_terminal->isModeEnabled(GhosttyQt::Mode::AlternateScreen);
}

int Session::scrollbackLines() const
{
    return m_scrollbackLines;
}

void Session::setScrollbackLines(int lines)
{
    if (lines < -1 || lines > 100000 || m_scrollbackLines == lines) {
        return;
    }

    m_scrollbackLines = lines;

    if (m_terminal) {
        m_terminal->setScrollbackLines(lines);
    }

    Q_EMIT scrollbackLinesChanged();
    Q_EMIT m_events.historyChanged();
}

int Session::silenceSeconds() const
{
    return m_silenceSeconds;
}

void Session::setSilenceSeconds(int seconds)
{
    if (seconds < 1 || seconds > 3600 || m_silenceSeconds == seconds) {
        return;
    }

    m_silenceSeconds = seconds;

    if (m_silenceTimer.isActive()) {
        m_silenceTimer.start(seconds * 1000);
    }

    Q_EMIT silenceSecondsChanged();
}

bool Session::sendInput(const QString &text)
{
    return sendInteractiveInput(text.toUtf8());
}

bool Session::pasteApprovedText(const QString &text)
{
    if (!m_terminal || m_readOnly) {
        return false;
    }

    const QString clean = sanitizedPasteText(text);

    const bool accepted{sendInteractiveInput(m_terminal->encodePaste(clean.toUtf8(), bracketedPasteEnabled()))};

    if (accepted) {
        m_terminal->scrollBottom();
        m_terminal->clearSelection();
    }

    return accepted;
}

bool Session::pasteClipboard(QClipboard::Mode location, const QString &clipboardText)
{
    if (!m_terminal || m_readOnly || !clipboardPasteEventsAllowed(location) || sanitizedPasteText(clipboardText) != clipboardText) return false;
    const QByteArray bytes = m_terminal->encodeClipboardPaste(location);
    if (bytes.isEmpty() || !sendInteractiveInput(bytes)) return false;
    m_terminal->scrollBottom();
    m_terminal->clearSelection();
    return true;
}

bool Session::clipboardPasteEventsAllowed(QClipboard::Mode) const
{
    return true;
}

QString Session::sanitizedPasteText(const QString &text) const
{
    QString clean{text};
    clean.replace(QStringLiteral("\r\n"), QStringLiteral("\r"));
    clean.replace(QLatin1Char('\n'), QLatin1Char('\r'));
    clean.removeIf([](QChar character) {
        const auto code = character.unicode();
        return (code < 0x20 && code != '\t' && code != '\r') || (code >= 0x7f && code <= 0x9f);
    });
    return clean;
}

bool Session::containsUnsafePasteControlCodes(const QString &text)
{
    return std::ranges::any_of(text, [](QChar character) {
        const auto code = character.unicode();
        return (code < 0x20 && code != '\t' && code != '\r' && code != '\n') || (code >= 0x7f && code <= 0x9f);
    });
}

Session::ProgressState Session::progressState() const
{
    switch (m_progress.state) {
    case GhosttyQt::Progress::State::None:
        return ProgressState::None;
    case GhosttyQt::Progress::State::Normal:
        return ProgressState::Normal;
    case GhosttyQt::Progress::State::Error:
        return ProgressState::Error;
    case GhosttyQt::Progress::State::Indeterminate:
        return ProgressState::Indeterminate;
    case GhosttyQt::Progress::State::Paused:
        return ProgressState::Paused;
    }

    Q_UNREACHABLE();
}

int Session::progressPercent() const
{
    return m_progress.percent;
}

QSize Session::gridSize() const
{
    return {m_columns, m_rows};
}

qint64 Session::processId() const
{
    return qMax<qint64>(0, m_process.processId());
}

qint64 Session::foregroundCommandId() const
{
    return m_process.foregroundProcessId();
}

QString Session::foregroundHelper() const
{
    return m_process.foregroundHelper();
}

QString Session::pasteContext() const
{
    // Read the helper again at confirmation, even before the next process poll.
    return foregroundHelper() + (alternateScreen() ? QStringLiteral("/alt") : QStringLiteral("/normal"))
        + (bracketedPasteEnabled() ? QStringLiteral("/bracketed") : QStringLiteral("/plain"));
}

bool Session::safeForPasteHistory() const
{
    return m_terminal && m_process.safeForPasteHistory(bracketedPasteEnabled());
}

bool Session::bracketedPasteEnabled() const
{
    return m_terminal && m_terminal->isModeEnabled(GhosttyQt::Mode::BracketedPaste);
}

void Session::setClipboardWritesEnabled(bool enabled)
{
    if (m_terminal) m_terminal->setClipboardWritesEnabled(enabled);
}

void Session::setClipboardReadHandler(GhosttyQt::Terminal::ClipboardReadHandler handler)
{
    if (m_terminal) m_terminal->setClipboardReadHandler(std::move(handler));
}

bool Session::alternateScrollEnabled() const
{
    return m_terminal && m_terminal->isModeEnabled(GhosttyQt::Mode::AlternateScroll);
}

bool Session::alternateScrollHorizontalEnabled() const
{
    return false;
}

bool Session::selectionAutoscrollEnabled() const
{
    return true;
}

bool Session::applicationTitleChangesEnabled() const
{
    return true;
}

bool Session::mouseReportingEnabled() const
{
    return m_terminal && m_terminal->mouseTracking();
}

bool Session::mouseClickReportingEnabled() const
{
    return mouseReportingEnabled();
}

bool Session::mouseWheelReportingEnabled() const
{
    return mouseReportingEnabled();
}

QString Session::foregroundCommandName() const
{
    return m_process.foregroundProcessName();
}

void Session::setCellScale(qreal devicePixelRatio)
{
    if(m_terminal)m_terminal->setCellScale(devicePixelRatio);
}

void Session::resize(int columns, int rows, QSize cellPixels)
{
    columns = qBound(2, columns, 1000);
    rows = qBound(1, rows, 500);

    if (!m_terminal || (columns == m_columns && rows == m_rows && cellPixels == m_cellPixels)) {
        return;
    }

    if (!m_terminal->resize(columns, rows, cellPixels)) {
        reportError(i18nd("kwi-terminal", "Could not resize the terminal."));

        return;
    }

    m_columns = columns;
    m_rows = rows;
    m_cellPixels = cellPixels;
    m_process.resize(columns, rows, cellPixels);

    Q_EMIT gridSizeChanged();

    Q_EMIT m_events.historyChanged();
}

bool Session::send(const QByteArray &bytes)
{
    return !m_readOnly && m_process.write(bytes);
}

bool Session::sendInteractiveInput(const QByteArray &bytes, bool notifyBroadcast)
{
    if (bytes.isEmpty()) return true;
    if (m_readOnly || !m_process.isRunning() || m_closeRequested) return false;
    if (!m_inputBuffering) {
        const bool sourceWasBusy = isBusy();
        const bool accepted = send(bytes);
        if (accepted && notifyBroadcast) Q_EMIT interactiveInputSent(bytes, sourceWasBusy);
        return accepted;
    }
    if (bytes.size() > MaxInputBufferBytes - m_bufferedInput.size()) {
        if (!m_inputBufferOverflowed) {
            m_inputBufferOverflowed = true;
            Q_EMIT inputBufferChanged();
        }
        return false;
    }
    m_bufferedInput.append(bytes);
    Q_EMIT inputBufferChanged();
    return true;
}

bool Session::setInputBuffering(bool enabled)
{
    if (enabled) {
        if (m_state != State::Running || m_readOnly || m_closeRequested) return false;
        if (m_inputBuffering) return true;
        m_bufferedInput.reserve(MaxInputBufferBytes);
        m_inputBuffering = true;
        m_inputBufferOverflowed = false;
        Q_EMIT inputBufferChanged();
        return true;
    }
    if (!m_inputBuffering) return true;
    if (m_state != State::Running || m_closeRequested) return false;
    if (!m_bufferedInput.isEmpty() && !send(m_bufferedInput)) return false;
    discardInputBuffer();
    return true;
}

void Session::discardInputBuffer()
{
    const bool changed = m_inputBuffering || !m_bufferedInput.isEmpty() || m_inputBufferOverflowed;
    m_inputBuffering = false;
    if (!m_bufferedInput.isEmpty()) m_bufferedInput.fill('\0');
    m_bufferedInput.clear();
    m_inputBufferOverflowed = false;
    if (changed) Q_EMIT inputBufferChanged();
}

void Session::feed(const QByteArray &bytes)
{
    const bool wasAlternateScreen{alternateScreen()};
    if (!bytes.isEmpty()) {
        Q_EMIT outputChunkReceived(bytes);
    }

    const bool needsRowCheckpoints = !m_terminalOutputSuppressed && m_terminal && requiresOutputRowCheckpoints();
    if (needsRowCheckpoints && bytes.count('\n') <= 4096) {
        int lineIndex{};
        qsizetype start{};
        int lineStartRow = m_outputCheckpointLineStartRow;
        bool lineStartExact = m_outputCheckpointLineExact;
        if (lineStartRow < 0) {
            const auto activeRow = m_terminal->activeCursorHistoryRow();
            lineStartRow = activeRow ? *activeRow : -1;
            lineStartExact = lineStartExact && activeRow.has_value();
        }
        while (start < bytes.size()) {
            const qsizetype newline = bytes.indexOf('\n', start);
            const bool newlineTerminated = newline >= 0;
            const qsizetype end = newlineTerminated ? newline + 1 : bytes.size();
            const QByteArray segment = bytes.mid(start, end - start);
            const bool processed = feedTerminalBytes(segment);
            if (!processed)
                reportError(i18nd("kwi-terminal", "The terminal could not process output."));
            const auto activeRow = m_terminal->activeCursorHistoryRow();
            const bool exact = processed && lineStartExact && stableOutputRowPosition(segment);
            Q_EMIT outputRowCheckpoint(lineIndex, lineStartRow, exact);
            ++lineIndex;
            if (newlineTerminated) {
                lineStartRow = processed && activeRow ? *activeRow : -1;
                lineStartExact = processed && activeRow.has_value();
            } else {
                lineStartExact = exact;
            }
            start = end;
        }
        m_outputCheckpointLineStartRow = lineStartRow;
        m_outputCheckpointLineExact = lineStartExact;
    } else {
        if (!m_terminalOutputSuppressed && m_terminal && !feedTerminalBytes(bytes))
            reportError(i18nd("kwi-terminal", "The terminal could not process output."));
        if (needsRowCheckpoints) Q_EMIT outputRowCheckpoint(-1, -1, false);
        m_outputCheckpointLineStartRow = -1;
        m_outputCheckpointLineExact = !needsRowCheckpoints;
    }

    if (!bytes.isEmpty()) Q_EMIT outputChunkProcessed(bytes);

    updateProgress();

    if (alternateScreen() != wasAlternateScreen) {
        Q_EMIT alternateScreenChanged();
    }

    Q_EMIT m_events.historyChanged();

    if (m_terminal) {
        if (const auto notification = m_terminal->takeNotification()) {
            Q_EMIT notificationRequested(notification->title, notification->body);
        }
    }

    if (!bytes.isEmpty() && !isFinished() && !m_closeRequested) {
        if (m_monitorSilence) {
            m_silenceTimer.start(silenceSeconds() * 1000);
        }

        if (m_monitorActivity && (!m_lastActivity.isValid() || m_lastActivity.elapsed() >= 2000)) {
            m_lastActivity.start();

            Q_EMIT activityDetected();
        }

        Q_EMIT outputReceived();
    }
}

QList<qsizetype> Session::processTitleReportRequests(const QByteArray &bytes)
{
    QList<qsizetype> offsets;
    if (m_terminalOutputSuppressed || !applicationTitleReportingEnabled()) {
        m_titleReportParserState = TitleReportParserState::Ground;
        m_titleReportCsi.clear();
        return offsets;
    }
    for (qsizetype index = 0; index < bytes.size(); ++index) {
        const char rawByte = bytes.at(index);
        const auto byte = static_cast<unsigned char>(rawByte);
        switch (m_titleReportParserState) {
        case TitleReportParserState::Ground:
            if (byte == 0x1b) m_titleReportParserState = TitleReportParserState::Escape;
            break;
        case TitleReportParserState::Escape:
            if (byte == '[') {
                m_titleReportCsi.clear();
                m_titleReportParserState = TitleReportParserState::Csi;
            } else if (byte == ']') {
                m_titleReportParserState = TitleReportParserState::Osc;
            } else if (byte == 'P' || byte == 'X' || byte == '^' || byte == '_') {
                m_titleReportParserState = TitleReportParserState::ControlString;
            } else if (byte != 0x1b) {
                m_titleReportParserState = TitleReportParserState::Ground;
            }
            break;
        case TitleReportParserState::Csi:
            if (byte == 0x1b) {
                m_titleReportCsi.clear();
                m_titleReportParserState = TitleReportParserState::Escape;
            } else if (byte == 0x18 || byte == 0x1a) {
                m_titleReportCsi.clear();
                m_titleReportParserState = TitleReportParserState::Ground;
            } else if (byte >= 0x40 && byte <= 0x7e) {
                const bool reportsTitle = byte == 't' && m_titleReportCsi == QByteArrayLiteral("21");
                m_titleReportCsi.clear();
                m_titleReportParserState = TitleReportParserState::Ground;
                if (reportsTitle) offsets.append(index + 1);
            } else if (byte >= 0x20 && byte <= 0x3f && m_titleReportCsi.size() < 16) {
                m_titleReportCsi.append(char(byte));
            } else {
                m_titleReportCsi.clear();
                m_titleReportParserState = TitleReportParserState::Ground;
            }
            break;
        case TitleReportParserState::Osc:
            if (byte == 0x07 || byte == 0x18 || byte == 0x1a) m_titleReportParserState = TitleReportParserState::Ground;
            else if (byte == 0x1b) m_titleReportParserState = TitleReportParserState::OscEscape;
            break;
        case TitleReportParserState::OscEscape:
            if (byte == '\\' || byte == 0x18 || byte == 0x1a) m_titleReportParserState = TitleReportParserState::Ground;
            else m_titleReportParserState = byte == 0x1b ? TitleReportParserState::OscEscape : TitleReportParserState::Osc;
            break;
        case TitleReportParserState::ControlString:
            if (byte == 0x18 || byte == 0x1a) m_titleReportParserState = TitleReportParserState::Ground;
            else if (byte == 0x1b) m_titleReportParserState = TitleReportParserState::ControlStringEscape;
            break;
        case TitleReportParserState::ControlStringEscape:
            if (byte == '\\' || byte == 0x18 || byte == 0x1a) m_titleReportParserState = TitleReportParserState::Ground;
            else m_titleReportParserState = byte == 0x1b ? TitleReportParserState::ControlStringEscape : TitleReportParserState::ControlString;
            break;
        }
    }
    return offsets;
}

bool Session::feedTerminalBytes(const QByteArray &bytes)
{
    const auto titleQueries = processTitleReportRequests(bytes);
    qsizetype start{};
    bool processed = true;
    for (const qsizetype end : titleQueries) {
        if (end <= start || end > bytes.size()) continue;
        const auto segment = bytes.mid(start, end - start);
        const bool segmentProcessed = m_terminal->feed(segment);
        if (!segmentProcessed) processed = false;
        if (segmentProcessed && applicationTitleReportingEnabled()) {
            QByteArray reply{"\x1b]l"};
            reply += safeWindowTitleReport(applicationTitle()).toUtf8();
            reply += "\x1b\\";
            Q_EMIT protocolReplyRequested(reply);
        }
        start = end;
    }
    if (start < bytes.size() && !m_terminal->feed(bytes.mid(start))) processed = false;
    return processed;
}

void Session::setTerminalOutputSuppressed(bool suppressed)
{
    if (suppressed) {
        m_titleReportParserState = TitleReportParserState::Ground;
        m_titleReportCsi.clear();
    }
    m_terminalOutputSuppressed = suppressed;
}

bool Session::monitorActivity() const
{
    return m_monitorActivity;
}

void Session::setMonitorActivity(bool enabled)
{
    enabled = enabled && !isFinished() && !m_closeRequested;

    if (m_monitorActivity == enabled) {
        return;
    }

    m_monitorActivity = enabled;
    m_lastActivity.invalidate();

    Q_EMIT monitoringChanged();
}

bool Session::monitorSilence() const
{
    return m_monitorSilence;
}

void Session::setMonitorSilence(bool enabled)
{
    enabled = enabled && !isFinished() && !m_closeRequested;

    if (m_monitorSilence == enabled) {
        return;
    }

    m_monitorSilence = enabled;

    if (enabled && m_started) {
        m_silenceTimer.start(silenceSeconds() * 1000);
    } else {
        m_silenceTimer.stop();
    }

    Q_EMIT monitoringChanged();
}

bool Session::snapshot(GhosttyQt::Frame &frame)
{
    return m_terminal && m_terminal->snapshotWithHistoryFolds(frame);
}

void Session::addOutputWatchHighlight(const QString &text, const QColor &background, bool wholeLine)
{
    if (text.isEmpty() || text.size() > 512 || !background.isValid()) return;
    const auto existing = std::find_if(m_outputWatchHighlights.begin(), m_outputWatchHighlights.end(),
        [&](const OutputWatchHighlight &highlight) {
            return !highlight.styleChange && highlight.text == text && highlight.wholeLine == wholeLine
                && highlight.background == background;
        });
    if (existing != m_outputWatchHighlights.end()) m_outputWatchHighlights.erase(existing);
    m_outputWatchHighlights.append({.text = text, .background = background, .overrideForeground = true,
        .overrideBackground = true, .wholeLine = wholeLine});
    while (m_outputWatchHighlights.size() > 16) m_outputWatchHighlights.removeFirst();
    Q_EMIT m_events.frameChanged();
    Q_EMIT outputWatchHighlightsChanged();
}

void Session::addOutputWatchStyle(const QString &text, const QColor &foreground, const QColor &background,
    quint16 styleMask, quint16 styleFlags)
{
    if (text.isEmpty() || text.size() > 512 || (foreground.isValid() && foreground.alpha() != 255)
        || (background.isValid() && background.alpha() != 255)
        || (!foreground.isValid() && !background.isValid() && styleMask == 0)) return;
    const auto existing = std::find_if(m_outputWatchHighlights.begin(), m_outputWatchHighlights.end(),
        [&](const OutputWatchHighlight &highlight) { return highlight.styleChange && highlight.text == text; });
    if (existing != m_outputWatchHighlights.end()) m_outputWatchHighlights.erase(existing);
    m_outputWatchHighlights.append({.text = text, .foreground = foreground, .background = background,
        .styleMask = styleMask, .styleFlags = styleFlags, .overrideForeground = foreground.isValid(),
        .overrideBackground = background.isValid(), .wholeLine = false, .styleChange = true});
    while (m_outputWatchHighlights.size() > 16) m_outputWatchHighlights.removeFirst();
    Q_EMIT m_events.frameChanged();
    Q_EMIT outputWatchHighlightsChanged();
}

void Session::clearOutputWatchHighlights()
{
    if (m_outputWatchHighlights.isEmpty()) return;
    m_outputWatchHighlights.clear();
    Q_EMIT m_events.frameChanged();
    Q_EMIT outputWatchHighlightsChanged();
}

QVector<GhosttyQt::CellHighlight> Session::outputWatchHighlightRegions(const GhosttyQt::Frame &frame) const
{
    QVector<GhosttyQt::CellHighlight> result;
    if (frame.rows.isEmpty() || frame.columns <= 0 || m_outputWatchHighlights.isEmpty()) return result;
    result.reserve(m_outputWatchHighlights.size());
    for (const auto &highlight : m_outputWatchHighlights) {
        GhosttyQt::CellHighlight region;
        region.foreground = highlight.foreground;
        region.background = highlight.background;
        if (!highlight.styleChange) {
            region.foreground = highlight.background.lightnessF() > 0.5 ? QColor(Qt::black) : QColor(Qt::white);
        }
        region.styleMask = highlight.styleMask;
        region.styleFlags = highlight.styleFlags;
        region.overrideForeground = highlight.overrideForeground;
        region.overrideBackground = highlight.overrideBackground;
        QString logicalLine;
        QVector<QRect> characterCells;
        const auto finishLine = [&] {
            if (logicalLine.isEmpty()) return;
            qsizetype next = 0;
            int occurrences = 0;
            while (occurrences < 32) {
                const auto start = logicalLine.indexOf(highlight.text, next, Qt::CaseSensitive);
                if (start < 0) break;
                ++occurrences;
                if (highlight.wholeLine) {
                    for (const auto &cell : characterCells) region.cells += cell;
                } else {
                    for (qsizetype offset = start; offset < start + highlight.text.size() && offset < characterCells.size(); ++offset) {
                        region.cells += characterCells.at(offset);
                    }
                }
                next = start + qMax<qsizetype>(1, highlight.text.size());
            }
            logicalLine.clear();
            characterCells.clear();
        };
        for (qsizetype y = 0; y < frame.rows.size(); ++y) {
            if (y < frame.foldIds.size() && frame.foldIds.at(y)) {
                finishLine();
                continue;
            }
            const auto &row = frame.rows.at(y);
            for (qsizetype x = 0; x < row.size(); ++x) {
                const auto &cell = row.at(x);
                if (cell.width == 0) continue;
                const auto text = cell.text.isEmpty() ? QStringLiteral(" ") : cell.text;
                logicalLine += text;
                for (qsizetype index = 0; index < text.size(); ++index)
                    characterCells.append(QRect(int(x), int(y), qMax(1, int(cell.width)), 1));
            }
            if (y >= frame.rowWrapped.size() || !frame.rowWrapped.at(y)) finishLine();
        }
        finishLine();
        if (!region.cells.isEmpty()) result.append(std::move(region));
    }
    return result;
}

bool Session::addOutputWatchLink(const QString &text, const QUrl &url)
{
    const auto scheme = url.scheme().toLower();
    if (text.isEmpty() || text.size() > 512 || text.contains(QChar::Null) || text.contains(QLatin1Char('\n'))
        || text.contains(QLatin1Char('\r')) || (scheme != QLatin1String("http") && scheme != QLatin1String("https"))
        || !url.isValid() || url.host().isEmpty() || !url.userInfo().isEmpty()
        || url.toString(QUrl::FullyEncoded).size() > 2048) {
        return false;
    }

    const auto existing = std::find_if(m_outputWatchLinks.begin(), m_outputWatchLinks.end(),
        [&](const OutputWatchLink &link) { return link.text == text && link.url == url; });
    if (existing != m_outputWatchLinks.end()) m_outputWatchLinks.erase(existing);
    m_outputWatchLinks.append({text, url});
    while (m_outputWatchLinks.size() > 16) m_outputWatchLinks.removeFirst();
    Q_EMIT m_events.frameChanged();
    Q_EMIT outputWatchLinksChanged();
    return true;
}

void Session::clearOutputWatchLinks()
{
    if (m_outputWatchLinks.isEmpty()) return;
    m_outputWatchLinks.clear();
    Q_EMIT m_events.frameChanged();
    Q_EMIT outputWatchLinksChanged();
}

QVector<Session::OutputWatchLinkRegion> Session::outputWatchLinkRegions(const GhosttyQt::Frame &frame) const
{
    QVector<OutputWatchLinkRegion> result;
    if (frame.rows.isEmpty() || frame.columns <= 0 || m_outputWatchLinks.isEmpty()) return result;
    result.reserve(m_outputWatchLinks.size());
    for (const auto &link : m_outputWatchLinks) {
        OutputWatchLinkRegion region;
        region.url = link.url;
        QString logicalLine;
        QVector<QRect> characterCells;
        const auto finishLine = [&] {
            if (logicalLine.isEmpty()) return;
            qsizetype next = 0;
            int occurrences = 0;
            while (occurrences < 32) {
                const auto start = logicalLine.indexOf(link.text, next, Qt::CaseSensitive);
                if (start < 0) break;
                ++occurrences;
                for (qsizetype offset = start; offset < start + link.text.size() && offset < characterCells.size(); ++offset)
                    region.cells += characterCells.at(offset);
                next = start + qMax<qsizetype>(1, link.text.size());
            }
            logicalLine.clear();
            characterCells.clear();
        };
        for (qsizetype y = 0; y < frame.rows.size(); ++y) {
            if (y < frame.foldIds.size() && frame.foldIds.at(y)) {
                finishLine();
                continue;
            }
            const auto &row = frame.rows.at(y);
            for (qsizetype x = 0; x < row.size(); ++x) {
                const auto &cell = row.at(x);
                if (cell.width == 0) continue;
                const auto text = cell.text.isEmpty() ? QStringLiteral(" ") : cell.text;
                logicalLine += text;
                for (qsizetype index = 0; index < text.size(); ++index)
                    characterCells.append(QRect(int(x), int(y), qMax(1, int(cell.width)), 1));
            }
            if (y >= frame.rowWrapped.size() || !frame.rowWrapped.at(y)) finishLine();
        }
        finishLine();
        if (!region.cells.isEmpty()) result.append(std::move(region));
    }
    return result;
}

quint64 Session::createScrollbackMark()
{
    return m_terminal ? m_terminal->markSelectionOrViewport() : 0;
}

quint64 Session::createProgramMark()
{
    return m_terminal ? m_terminal->markActiveCursor() : 0;
}

bool Session::scrollbackMarkAvailable(quint64 id) const
{
    return m_terminal && m_terminal->markAvailable(id);
}

bool Session::scrollToScrollbackMark(quint64 id)
{
    return m_terminal && m_terminal->scrollToMark(id);
}

void Session::removeScrollbackMark(quint64 id)
{
    if (m_terminal) {
        m_terminal->removeMark(id);
    }
}

GhosttyQt::Terminal *Session::terminal() const
{
    return m_terminal.get();
}

void Session::setSixelScrollsRight(bool enabled)
{
    if (m_terminal) m_terminal->setSixelScrollsRight(enabled);
}

qreal Session::zoomOffset() const
{
    return m_zoomOffset;
}

void Session::setZoomOffset(qreal offset)
{
    if (!std::isfinite(offset) || m_zoomOffset == offset) {
        return;
    }

    m_zoomOffset = qBound(-255.0, offset, 255.0);

    Q_EMIT m_events.zoomChanged();
}

bool Session::isReadOnly() const
{
    return m_readOnly;
}

void Session::setReadOnly(bool readOnly)
{
    if (m_readOnly == readOnly) {
        return;
    }

    m_readOnly = readOnly;
    if (m_readOnly) discardInputBuffer();

    Q_EMIT readOnlyChanged();
}

bool Session::isBusy() const
{
    return m_process.isBusy();
}

QString Session::errorString() const
{
    return m_error;
}

QString Session::observedDirectory() const
{
    if (m_terminal) {
        const QUrl url{m_terminal->workingDirectoryUrl()};
        const QString host{url.host()};

        // Ignore remote OSC 7 directories when resolving a local working directory.
        if (url.isLocalFile()
            && (host.isEmpty() || host.compare(QLatin1String("localhost"), Qt::CaseInsensitive) == 0
                || host.compare(QSysInfo::machineHostName(), Qt::CaseInsensitive) == 0)) {
            const QString path{url.path()};

            if (QDir::isAbsolutePath(path) && QFileInfo(path).isDir()) {
                return path;
            }
        }
    }

    return m_process.workingDirectory();
}

void Session::updateProgress()
{
    const auto progress = m_terminal ? m_terminal->progress() : GhosttyQt::Progress{};

    if (progress.state != m_progress.state || progress.percent != m_progress.percent) {
        m_progress = progress;

        Q_EMIT progressChanged();
    }
}

void Session::updateProgramStatus(const GhosttyQt::ProgramStatus &report)
{
    using State = GhosttyQt::ProgramStatus::State;
    const auto childPrefix = report.id + QLatin1Char('/');
    m_programStatuses.removeIf([&](const auto &entry) {
        return entry.id == report.id || (report.state == State::Clear && (report.id.isEmpty() || entry.id.startsWith(childPrefix)));
    });

    if (report.state != State::Clear) {
        if (m_programStatuses.size() == 64) {
            m_programStatuses.removeFirst();
        }
        m_programStatuses.append(report);
    }
    Q_EMIT programStatusChanged();
}

const GhosttyQt::ProgramStatus *Session::currentProgramStatus() const
{
    const GhosttyQt::ProgramStatus *best = nullptr;
    for (const auto &status : m_programStatuses) {
        if (!best || status.state >= best->state) {
            best = &status;
        }
    }
    return best;
}

QString Session::programStatusIcon() const
{
    using State = GhosttyQt::ProgramStatus::State;
    const auto *status = currentProgramStatus();
    if (status) {
        switch (status->state) {
        case State::Working:
            return QStringLiteral("task-process-2");
        case State::Blocked:
            return QStringLiteral("dialog-question");
        case State::Done:
            return QStringLiteral("task-complete");
        case State::Error:
            return QStringLiteral("dialog-error");
        default:
            break;
        }
    }
    return {};
}

QString Session::programStatusDescription() const
{
    using State = GhosttyQt::ProgramStatus::State;
    const auto *status = currentProgramStatus();
    if (!status || status->state == State::Idle) {
        return {};
    }
    QString label;
    switch (status->state) {
    case State::Working:
        label = i18nd("kwi-terminal", "Working");
        break;
    case State::Blocked:
        label = i18nd("kwi-terminal", "Waiting for input");
        break;
    case State::Done:
        label = i18nd("kwi-terminal", "Finished");
        break;
    case State::Error:
        label = i18nd("kwi-terminal", "Failed");
        break;
    default:
        break;
    }
    return status->message.isEmpty() ? label : i18nd("kwi-terminal", "%1: %2", label, status->message);
}

QString Session::commandOutput() const
{
    if (!m_terminal) {
        return {};
    }

    return m_terminal->commandOutput();
}

void Session::scrollPrompt(int delta)
{
    if (!m_terminal) {
        return;
    }

    m_terminal->scrollPrompt(delta);
}

void Session::clearScrollback()
{
    if (!m_terminal) {
        return;
    }

    m_terminal->clearScrollback();
    Q_EMIT historyDiscarded();

    Q_EMIT m_events.historyChanged();
}

void Session::resetTerminal()
{
    if (!m_terminal) {
        return;
    }

    const bool wasAlternateScreen{alternateScreen()};
    m_terminal->reset();
    Q_EMIT historyDiscarded();
    updateProgress();

    if (alternateScreen() != wasAlternateScreen) {
        Q_EMIT alternateScreenChanged();
    }

    Q_EMIT m_events.historyChanged();
}

QString Session::selectionText() const
{
    if (!m_terminal) {
        return {};
    }

    return m_terminal->selectionText();
}

QString Session::historyText() const
{
    if (!m_terminal) {
        return {};
    }

    return m_terminal->historyText();
}

QString Session::recentHistorySample(bool &complete)
{
    complete = false;
    if (!m_terminal || alternateScreen()) {
        return {};
    }
    auto reader = m_terminal->createRecentHistoryReader(256);
    if (!reader) {
        return {};
    }
    QByteArray bytes;
    constexpr qsizetype maxBytes = 128 * 1024;
    // The reader chunks by row and byte limits. Cap calls as well for
    // adversarial scrollback containing extremely wide rows.
    for (int i = 0; i < 32 && bytes.size() < maxBytes; ++i) {
        const auto chunk = reader->read();
        if (!chunk) {
            return {};
        }
        const auto remaining = maxBytes - bytes.size();
        bytes.append(chunk->bytes.first(qMin(remaining, chunk->bytes.size())));
        if (chunk->finished) {
            complete = chunk->bytes.size() <= remaining;
            break;
        }
    }
    return QString::fromUtf8(bytes);
}

void Session::setColors(QColor foreground, QColor background, const QVector<QRgb> &palette, QColor boldForeground)
{
    if (!m_terminal || palette.size() != 16) {
        return;
    }

    m_terminal->setColors(foreground, background, palette, boldForeground);
}

void Session::reportError(const QString &message)
{
    m_error = message;

    Q_EMIT errorChanged();
}
}
