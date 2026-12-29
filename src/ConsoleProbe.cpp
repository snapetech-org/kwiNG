// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "ConsoleProbe.h"
#include "WorkflowStore.h"
#include <KLocalizedString>
#include <QStandardPaths>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

namespace Kwi
{
ConsoleProbe::ConsoleProbe(QObject *parent) : QObject(parent)
{
    m_timeout.setSingleShot(true);
    m_timeout.setInterval(1500);
    m_refreshTimer.setSingleShot(true);
    m_refreshTimer.setInterval(500);
    connect(&m_refreshTimer, &QTimer::timeout, this, [this] {
        if (m_previewLive && !m_busy) beginPreview(m_previewZellij, m_previewSession, m_previewPaneId);
    });
    connect(&m_timeout, &QTimer::timeout, this, [this] {
        m_aborted = true;
        m_refreshTimer.stop();
        m_previewLive = false;
        m_message = m_tmuxPreviewProbe ? i18n("tmux preview timed out.")
            : m_zellijPreviewProbe ? i18n("Zellij preview timed out.")
            : m_panesProbe && m_zellijProbe ? i18n("Zellij pane discovery timed out.")
            : m_panesProbe ? i18n("tmux pane discovery timed out.")
            : m_zellijProbe ? i18n("Zellij discovery timed out.") : i18n("tmux discovery timed out.");
        m_process.kill();
    });
    connect(&m_process, &QProcess::readyReadStandardOutput, this, [this] {
        m_bytes += m_process.readAllStandardOutput();
        const bool preview = m_tmuxPreviewProbe || m_zellijPreviewProbe;
        const qsizetype limit = preview ? 16384 : 65536;
        if (m_bytes.size() > limit) {
            m_aborted = true;
            m_message = m_tmuxPreviewProbe ? i18n("tmux preview exceeded its output limit.")
                : m_zellijPreviewProbe ? i18n("Zellij preview exceeded its output limit.")
                : m_panesProbe && m_zellijProbe ? i18n("Zellij pane discovery exceeded its output limit.")
                : m_panesProbe ? i18n("tmux pane discovery exceeded its output limit.")
                : m_zellijProbe ? i18n("Zellij discovery exceeded its output limit.")
                                      : i18n("tmux discovery exceeded its output limit.");
            m_bytes.clear();
            m_process.kill();
        }
    });
    connect(&m_process, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        m_timeout.stop();
        m_busy = false;
        m_bytes += m_process.readAllStandardOutput();
        const bool preview = m_tmuxPreviewProbe || m_zellijPreviewProbe;
        const qsizetype limit = preview ? 16384 : 65536;
        if (!m_aborted && code == 0 && status == QProcess::NormalExit && m_bytes.size() <= limit) {
            if (preview) {
                m_previewText = QString::fromUtf8(m_bytes);
                m_previewReady = true;
                m_message.clear();
            } else if (m_panesProbe && m_zellijProbe) {
                const auto document = QJsonDocument::fromJson(m_bytes);
                if (document.isArray()) {
                    m_panes.clear();
                    for (const auto &value : document.array()) {
                        const auto pane = value.toObject();
                        if (pane.value(QStringLiteral("is_plugin")).toBool()) continue;
                        const auto id = pane.value(QStringLiteral("id")).toVariant().toString();
                        if (!QRegularExpression(QStringLiteral("^[0-9]+$")).match(id).hasMatch()) continue;
                        const auto tabId = pane.value(QStringLiteral("tab_id")).toInt();
                        const auto tabName = pane.value(QStringLiteral("tab_name")).toString();
                        const auto title = pane.value(QStringLiteral("title")).toString();
                        const auto command = pane.value(QStringLiteral("pane_command")).toString();
                        auto label = tabName.isEmpty() ? i18n("Tab %1", tabId + 1) : tabName;
                        if (!title.isEmpty()) label += QStringLiteral(" — ") + title;
                        else if (!command.isEmpty()) label += QStringLiteral(" — ") + command;
                        m_panes.push_back(QVariantMap{{QStringLiteral("id"), id},
                                                     {QStringLiteral("label"), label},
                                                     {QStringLiteral("focused"), pane.value(QStringLiteral("is_focused")).toBool()},
                                                     {QStringLiteral("exited"), pane.value(QStringLiteral("exited")).toBool()}});
                    }
                } else {
                    m_message = i18n("Could not read the Zellij pane list.");
                }
                if (m_message.isEmpty()) m_message = m_panes.isEmpty() ? i18n("No previewable Zellij panes found.") : QString{};
            } else if (m_panesProbe) {
                m_panes.clear();
                const auto lines = m_bytes.split('\n');
                static const QRegularExpression tmuxPaneId(QStringLiteral("^%[0-9]+$"));
                for (const auto &rawLine : lines) {
                    const auto fields = rawLine.split('|');
                    if (fields.size() != 4 || !tmuxPaneId.match(QString::fromUtf8(fields.at(0))).hasMatch()) continue;
                    bool windowOk{false};
                    bool paneOk{false};
                    const auto windowIndex = fields.at(1).toInt(&windowOk);
                    const auto paneIndex = fields.at(2).toInt(&paneOk);
                    if (!windowOk || !paneOk) continue;
                    m_panes.push_back(QVariantMap{{QStringLiteral("id"), QString::fromUtf8(fields.at(0))},
                                                 {QStringLiteral("label"), i18n("Window %1 · pane %2", windowIndex, paneIndex)},
                                                 {QStringLiteral("focused"), fields.at(3) == "1"}});
                }
                m_message = m_panes.isEmpty() ? i18n("No supported local tmux panes found.") : QString{};
            } else if (m_zellijProbe) {
                m_zellijSessions = WorkflowStore::parseZellijSessions(m_bytes);
                m_message = m_zellijSessions.isEmpty() ? i18n("No supported local Zellij session names found.") : QString{};
            } else {
                m_sessions = WorkflowStore::parseMuxSessions(m_bytes);
                m_message = m_sessions.isEmpty() ? i18n("No supported local tmux session names found.") : QString{};
            }
        } else if (!m_aborted) {
            m_message = m_tmuxPreviewProbe ? i18n("Could not read the tmux session preview.")
                : m_zellijPreviewProbe ? i18n("Could not read the Zellij session preview.")
                : m_panesProbe && m_zellijProbe ? i18n("Could not read the Zellij pane list.")
                : m_panesProbe ? i18n("Could not read the tmux pane list.")
                : m_zellijProbe ? i18n("No Zellij session is reachable, or discovery failed.")
                                      : i18n("No tmux server is reachable, or discovery failed.");
        }
        if (m_previewLive) {
            if (!m_aborted && preview && code == 0 && status == QProcess::NormalExit) m_refreshTimer.start();
            else {
                m_refreshTimer.stop();
                m_previewLive = false;
            }
        }
        m_bytes.clear();
        m_panesProbe = false;
        m_tmuxPreviewProbe = false;
        m_zellijPreviewProbe = false;
        m_aborted = false;
        Q_EMIT changed();
    });
    connect(&m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            m_timeout.stop();
            m_busy = false;
            m_refreshTimer.stop();
            m_previewLive = false;
            m_message = m_tmuxPreviewProbe ? i18n("Could not start the tmux preview.")
                : m_zellijPreviewProbe ? i18n("Could not start the Zellij preview.")
                : m_panesProbe && m_zellijProbe ? i18n("Could not start Zellij pane discovery.")
                : m_panesProbe ? i18n("Could not start tmux pane discovery.")
                : m_zellijProbe ? i18n("Could not start Zellij.") : i18n("Could not start tmux.");
            m_panesProbe = false;
            m_tmuxPreviewProbe = false;
            m_zellijPreviewProbe = false;
            Q_EMIT changed();
        }
    });
    m_process.setStandardErrorFile(QProcess::nullDevice());
}

void ConsoleProbe::discoverTmux()
{
    if (m_busy || m_process.state() != QProcess::NotRunning) return;
    m_zellijProbe = false;
    m_panesProbe = false;
    m_tmuxPreviewProbe = false;
    m_zellijPreviewProbe = false;
    m_timeout.setInterval(1500);
    m_sessions.clear();
    m_panes.clear();
    m_message.clear();
    m_bytes.clear();
    m_aborted = false;
    const auto binary = QStandardPaths::findExecutable(QStringLiteral("tmux"));
    if (binary.isEmpty()) {
        m_message = i18n("tmux is not installed.");
        Q_EMIT changed();
        return;
    }
    m_busy = true;
    m_process.setProgram(binary);
    m_process.setArguments({QStringLiteral("list-sessions"), QStringLiteral("-F"),
        QStringLiteral("#{session_name}|#{session_windows}|#{session_attached}")});
    m_timeout.start();
    m_process.start(QIODevice::ReadOnly);
    Q_EMIT changed();
}

void ConsoleProbe::discoverZellij()
{
    if (m_busy || m_process.state() != QProcess::NotRunning) return;
    m_zellijProbe = true;
    m_panesProbe = false;
    m_tmuxPreviewProbe = false;
    m_zellijPreviewProbe = false;
    m_timeout.setInterval(1500);
    m_zellijSessions.clear();
    m_panes.clear();
    m_message.clear();
    m_bytes.clear();
    m_aborted = false;
    const auto binary = QStandardPaths::findExecutable(QStringLiteral("zellij"));
    if (binary.isEmpty()) {
        m_message = i18n("Zellij is not installed.");
        Q_EMIT changed();
        return;
    }
    m_busy = true;
    m_process.setProgram(binary);
    m_process.setArguments({QStringLiteral("list-sessions"), QStringLiteral("--no-formatting")});
    m_timeout.start();
    m_process.start(QIODevice::ReadOnly);
    Q_EMIT changed();
}

void ConsoleProbe::discoverTmuxPanes(const QString &name)
{
    if (m_busy || m_process.state() != QProcess::NotRunning) return;
    m_panes.clear();
    clearPreview();
    m_zellijProbe = false;
    m_panesProbe = true;
    m_tmuxPreviewProbe = false;
    m_zellijPreviewProbe = false;
    m_message.clear();
    m_bytes.clear();
    m_aborted = false;
    if (WorkflowStore::muxCommand(name, false).isEmpty()) {
        m_panesProbe = false;
        m_message = i18n("The tmux session name is invalid.");
        Q_EMIT changed();
        return;
    }
    const auto binary = QStandardPaths::findExecutable(QStringLiteral("tmux"));
    if (binary.isEmpty()) {
        m_panesProbe = false;
        m_message = i18n("tmux is not installed.");
        Q_EMIT changed();
        return;
    }
    m_busy = true;
    m_process.setProgram(binary);
    m_process.setArguments({QStringLiteral("list-panes"), QStringLiteral("-s"), QStringLiteral("-t"), QStringLiteral("=") + name,
                            QStringLiteral("-F"), QStringLiteral("#{pane_id}|#{window_index}|#{pane_index}|#{pane_active}")});
    m_timeout.setInterval(1500);
    m_timeout.start();
    m_process.start(QIODevice::ReadOnly);
    Q_EMIT changed();
}

void ConsoleProbe::discoverZellijPanes(const QString &name)
{
    if (m_busy || m_process.state() != QProcess::NotRunning) return;
    m_panes.clear();
    clearPreview();
    m_zellijProbe = true;
    m_panesProbe = true;
    m_tmuxPreviewProbe = false;
    m_zellijPreviewProbe = false;
    m_message.clear();
    m_bytes.clear();
    m_aborted = false;
    if (WorkflowStore::zellijCommand(name).isEmpty()) {
        m_panesProbe = false;
        m_message = i18n("The Zellij session name is invalid.");
        Q_EMIT changed();
        return;
    }
    const auto binary = QStandardPaths::findExecutable(QStringLiteral("zellij"));
    if (binary.isEmpty()) {
        m_panesProbe = false;
        m_message = i18n("Zellij is not installed.");
        Q_EMIT changed();
        return;
    }
    m_busy = true;
    m_process.setProgram(binary);
    m_process.setArguments({QStringLiteral("--session"), name, QStringLiteral("action"), QStringLiteral("list-panes"), QStringLiteral("--all"), QStringLiteral("--json")});
    m_timeout.setInterval(1500);
    m_timeout.start();
    m_process.start(QIODevice::ReadOnly);
    Q_EMIT changed();
}

void ConsoleProbe::previewZellijPane(const QString &name, const QString &paneId)
{
    clearPreview();
    beginPreview(true, name, paneId);
}

void ConsoleProbe::previewTmuxPane(const QString &name, const QString &paneId)
{
    clearPreview();
    beginPreview(false, name, paneId);
}

void ConsoleProbe::setPreviewLive(bool enabled, const QString &provider, const QString &name, const QString &paneId)
{
    if (m_busy || m_process.state() != QProcess::NotRunning) return;
    if (!enabled) {
        m_refreshTimer.stop();
        m_previewLive = false;
        Q_EMIT changed();
        return;
    }
    if (provider != QLatin1String("tmux") && provider != QLatin1String("zellij")) return;
    m_refreshTimer.stop();
    m_previewText.clear();
    m_previewReady = false;
    m_previewLive = true;
    beginPreview(provider == QLatin1String("zellij"), name, paneId);
}

void ConsoleProbe::beginPreview(bool zellij, const QString &name, const QString &paneId)
{
    if (m_busy || m_process.state() != QProcess::NotRunning) return;
    m_zellijProbe = zellij;
    m_panesProbe = false;
    m_tmuxPreviewProbe = !zellij;
    m_zellijPreviewProbe = zellij;
    m_previewZellij = zellij;
    m_previewSession = name;
    m_previewPaneId = paneId;
    m_message.clear();
    m_bytes.clear();
    m_aborted = false;
    const bool validSession = zellij ? !WorkflowStore::zellijCommand(name).isEmpty()
                                     : !WorkflowStore::muxCommand(name, false).isEmpty();
    const bool validPane = zellij ? QRegularExpression(QStringLiteral("^[0-9]+$")).match(paneId).hasMatch()
                                  : QRegularExpression(QStringLiteral("^%[0-9]+$")).match(paneId).hasMatch();
    if (!validSession || !validPane) {
        m_tmuxPreviewProbe = false;
        m_zellijPreviewProbe = false;
        m_previewLive = false;
        m_refreshTimer.stop();
        m_message = zellij ? i18n("The Zellij session or pane is invalid.") : i18n("The tmux session or pane is invalid.");
        Q_EMIT changed();
        return;
    }
    const auto program = zellij ? QStringLiteral("zellij") : QStringLiteral("tmux");
    const auto binary = QStandardPaths::findExecutable(program);
    if (binary.isEmpty()) {
        m_tmuxPreviewProbe = false;
        m_zellijPreviewProbe = false;
        m_previewLive = false;
        m_refreshTimer.stop();
        m_message = zellij ? i18n("Zellij is not installed.") : i18n("tmux is not installed.");
        Q_EMIT changed();
        return;
    }
    m_busy = true;
    m_process.setProgram(binary);
    if (zellij) {
        m_process.setArguments({QStringLiteral("--session"), name, QStringLiteral("action"), QStringLiteral("dump-screen"),
                                QStringLiteral("--pane-id"), paneId});
    } else {
        m_process.setArguments({QStringLiteral("capture-pane"), QStringLiteral("-p"), QStringLiteral("-t"), paneId});
    }
    m_timeout.setInterval(1000);
    m_timeout.start();
    m_process.start(QIODevice::ReadOnly);
    Q_EMIT changed();
}

void ConsoleProbe::clearPreview()
{
    m_refreshTimer.stop();
    m_previewLive = false;
    if ((m_tmuxPreviewProbe || m_zellijPreviewProbe) && m_busy) {
        m_aborted = true;
        m_process.kill();
    }
    m_previewText.clear();
    m_previewReady = false;
    m_message.clear();
    Q_EMIT changed();
}

void ConsoleProbe::cancel()
{
    m_timeout.stop();
    m_refreshTimer.stop();
    m_previewLive = false;
    m_aborted = true;
    m_sessions.clear();
    m_zellijSessions.clear();
    m_panes.clear();
    m_previewText.clear();
    m_previewReady = false;
    m_message.clear();
    m_bytes.clear();
    if (m_busy) m_process.kill();
    Q_EMIT changed();
}
}
