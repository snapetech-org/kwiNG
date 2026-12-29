// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "ConsoleProbe.h"
#include "WorkflowStore.h"
#include <KLocalizedString>
#include <QStandardPaths>
#include <QFile>

namespace Kwi
{
ConsoleProbe::ConsoleProbe(QObject *parent) : QObject(parent)
{
    m_timeout.setSingleShot(true);
    m_timeout.setInterval(1500);
    connect(&m_timeout, &QTimer::timeout, this, [this] {
        m_aborted = true;
        m_message = m_zellijProbe ? i18n("Zellij discovery timed out.") : i18n("tmux discovery timed out.");
        m_process.kill();
    });
    connect(&m_process, &QProcess::readyReadStandardOutput, this, [this] {
        m_bytes += m_process.readAllStandardOutput();
        if (m_bytes.size() > 65536) {
            m_aborted = true;
            m_message = m_zellijProbe ? i18n("Zellij discovery exceeded its output limit.")
                                      : i18n("tmux discovery exceeded its output limit.");
            m_bytes.clear();
            m_process.kill();
        }
    });
    connect(&m_process, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        m_timeout.stop();
        m_busy = false;
        m_bytes += m_process.readAllStandardOutput();
        if (!m_aborted && code == 0 && status == QProcess::NormalExit && m_bytes.size() <= 65536) {
            if (m_zellijProbe) {
                m_zellijSessions = WorkflowStore::parseZellijSessions(m_bytes);
                m_message = m_zellijSessions.isEmpty() ? i18n("No supported local Zellij session names found.") : QString{};
            } else {
                m_sessions = WorkflowStore::parseMuxSessions(m_bytes);
                m_message = m_sessions.isEmpty() ? i18n("No supported local tmux session names found.") : QString{};
            }
        } else if (!m_aborted) {
            m_message = m_zellijProbe ? i18n("No Zellij session is reachable, or discovery failed.")
                                      : i18n("No tmux server is reachable, or discovery failed.");
        }
        m_bytes.clear();
        Q_EMIT changed();
    });
    connect(&m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            m_timeout.stop();
            m_busy = false;
            m_message = m_zellijProbe ? i18n("Could not start Zellij.") : i18n("Could not start tmux.");
            Q_EMIT changed();
        }
    });
    m_process.setStandardErrorFile(QProcess::nullDevice());
}

void ConsoleProbe::discoverTmux()
{
    if (m_busy || m_process.state() != QProcess::NotRunning) return;
    m_zellijProbe = false;
    m_sessions.clear();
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
    m_zellijSessions.clear();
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

void ConsoleProbe::cancel()
{
    m_timeout.stop();
    m_aborted = true;
    m_sessions.clear();
    m_zellijSessions.clear();
    m_message.clear();
    m_bytes.clear();
    if (m_busy) m_process.kill();
    Q_EMIT changed();
}
}
