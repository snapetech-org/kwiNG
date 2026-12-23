// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "TerminalSession.h"
#include "WorkflowStore.h"
#include <QDateTime>
#include "settings/TerminalSettings.h"

#include <KLocalizedString>
#include <utility>

namespace Kwi
{
TerminalSession::TerminalSession(TerminalSettings *settings, TerminalPresets *presets, QObject *parent)
    : Session{parent}
    , m_settings{settings}
    , m_presets{presets}
{
    Q_ASSERT(settings && presets);
    refreshPreset();
    setScrollbackLines(settings->scrollbackLines());
    setSilenceSeconds(settings->silenceSeconds());

    connect(settings, &TerminalSettings::scrollbackLinesChanged, this, [this] {
        setScrollbackLines(m_settings->scrollbackLines());
    });
    connect(settings, &TerminalSettings::silenceSecondsChanged, this, [this] {
        setSilenceSeconds(m_settings->silenceSeconds());
    });
    connect(settings, &TerminalSettings::titleFormatChanged, this, &TerminalSession::updateTitleFormat);
    connect(settings, &TerminalSettings::remoteTitleFormatChanged, this, &TerminalSession::updateTitleFormat);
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
    connect(this, &TerminalSession::attentionChanged, this, &TerminalSession::iconNameChanged);
    connect(&m_titleFormatter, &SessionTitleFormatter::textChanged, this, [this] {
        if (m_customTitle.isEmpty() && (!m_pendingTitle || hasApplicationTitle())) {
            m_pendingTitle.reset();
            Q_EMIT titleChanged();
        }
    });
    connect(this, &Session::outputReceived, this, &TerminalSession::finishPendingTitle);
    connect(this, &Session::stateChanged, this, [this] {
        if (isFinished()) {
            finishPendingTitle();
        }
    });

    connect(this, &Session::outputChunkReceived, this, [this](const QByteArray &bytes) {
        if (m_recording && !m_recordingPaused && !m_recording->append(bytes)) {
            finishRecording(true);
        }
    });
    connect(this, &Session::gridSizeChanged, this, [this] {
        if (m_recording && !m_recordingPaused && !m_recording->resize(gridSize())) {
            finishRecording(true);
        }
    });
    connect(this, &Session::stateChanged, this, [this] {
        if (state() != State::Running && m_recording) {
            finishRecording(false);
        }
        if (state() == State::Closing) {
            setExitWatch(0);
        }
    });

    connect(this, &Session::exited, this, [this](int code) {
        const int watch = m_exitWatch;
        setExitWatch(0);
        if (!privatePane() && (watch == 1 || (watch == 2 && code == 0 && state() != State::Failed)
                             || (watch == 3 && (code != 0 || state() == State::Failed)))) {
            // This connection runs before TabModel's auto-close handler.
            setHoldOpen(true);
            setAttention(true);
            Q_EMIT notificationRequested(i18n("Watched process finished"), i18n("Process exited with status %1. Its pane is retained for review.", code));
        }
    });
    updateTitleFormat();
    m_titleFormatter.setSession(this);
}

TerminalSession::~TerminalSession()
{
    if (m_recording) {
        (void)m_recording->finish();
    }
}

bool TerminalSession::startRecording()
{
    if (m_recording || privatePane() || state() != State::Running) {
        return false;
    }
    auto writer = std::make_unique<RecordingStore::Writer>();
    if (!writer->start(gridSize())) {
        m_recordingStatus = i18n("Recording unavailable: check local storage and recording limits.");
        Q_EMIT recordingChanged();
        return false;
    }
    m_recording = std::move(writer);
    m_recordingPaused = false;
    m_recordingStatus = i18n("Recording incoming terminal output.");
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
    m_recordingStatus = pause ? i18n("Recording paused; new output is not captured.") : i18n("Recording incoming terminal output.");
    Q_EMIT recordingChanged();
    Q_EMIT iconNameChanged();
}

void TerminalSession::finishRecording(bool limited)
{
    if (!m_recording) {
        return;
    }
    const bool saved = m_recording->finish();
    m_recording.reset();
    m_recordingPaused = false;
    m_recordingStatus = saved ? (limited ? i18n("Recording stopped at its limit; captured output saved.") : i18n("Recording saved locally."))
                              : i18n("Recording could not be saved.");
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

QVariantList TerminalSession::marks() const
{
    if (privatePane()) {
        return {};
    }
    QVariantList result;
    for (const auto &entry : m_marks) {
        auto mark = entry.toMap();
        mark.insert(QStringLiteral("available"), terminal() && terminal()->markAvailable(mark.value(QStringLiteral("id")).toString().toULongLong()));
        result.append(mark);
    }
    return result;
}

bool TerminalSession::addMark(const QString &name, const QString &note)
{
    if (privatePane() || alternateScreen() || !terminal() || m_marks.size() >= 64 || !WorkflowStore::validName(name)
        || note.size() > 1024 || !WorkflowStore::validText(note)) {
        return false;
    }
    const auto id = terminal()->markSelectionOrViewport();
    if (!id) {
        return false;
    }
    m_marks.append(QVariantMap{{QStringLiteral("id"), QString::number(id)}, {QStringLiteral("name"), name},
                               {QStringLiteral("note"), note}, {QStringLiteral("created"), QDateTime::currentDateTime().toString(Qt::ISODate)}});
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
            entry = mark;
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
            return terminal()->scrollToMark(id.toULongLong());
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
                terminal()->removeMark(id.toULongLong());
            }
            m_marks.removeAt(i);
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
    const bool nameChanged{m_preset.name != preset.name};
    m_preset = std::move(preset);

    if (nameChanged) {
        Q_EMIT currentPresetChanged();
    }
}

QString TerminalSession::title() const
{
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

    if (monitorActivity() || monitorSilence() || m_exitWatch != 0) {
        return QStringLiteral("notifications-symbolic");
    }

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

    if (m_customTitle == cleaned) {
        return;
    }

    m_customTitle = cleaned;
    m_pendingTitle.reset();

    Q_EMIT titleChanged();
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
            if (m_recording) {
                finishRecording(false);
            }
            setExitWatch(0);
            if (terminal()) {
                for (const auto &entry : std::as_const(m_marks)) {
                    terminal()->removeMark(entry.toMap().value(QStringLiteral("id")).toString().toULongLong());
                }
            }
            m_marks.clear();
        }
        m_privatePane = enabled;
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
