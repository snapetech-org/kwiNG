// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "CommandTimeline.h"
#include "ShellHooks.generated.h"
#include "WorkflowStore.h"
#include "ReplayBuffer.h"
#include <QDateTime>
#include <QUuid>
#include <algorithm>
#include <limits>

namespace Kwi
{
QString CommandTimeline::setupHook(const QString &shell)
{
    if(shell==QLatin1String("bash"))return ShellHooks::bash();
    if(shell==QLatin1String("zsh"))return ShellHooks::zsh();
    if(shell==QLatin1String("fish"))return ShellHooks::fish();
    if(shell==QLatin1String("powershell"))return ShellHooks::powershell();
    return {};
}
void CommandTimeline::resetParser()
{
    m_parse = Parse::Ground;
    m_token.clear();
    m_oscLength = 0;
    m_overflow = false;
    m_seenPrompt = false;
}
void CommandTimeline::start(bool captureOutput)
{
    if (m_enabled) return;
    m_capture = captureOutput;
    m_enabled = true;
    resetParser();
}
void CommandTimeline::stop()
{
    finish(-1);
    m_enabled = false;
    m_capture = false;
    resetParser();
}
void CommandTimeline::clear()
{
    m_results.clear();
    m_clock.invalidate();
    resetParser();
}
void CommandTimeline::finish(int status)
{
    if (m_results.isEmpty() || !m_results.first().running) return;
    auto &result = m_results.first();
    result.running = false;
    result.status = status;
    result.duration = m_clock.isValid() ? m_clock.elapsed() : -1;
    m_clock.invalidate();
}
void CommandTimeline::append(char byte)
{
    if (m_results.isEmpty() || !m_results.first().running || !m_results.first().captured) return;
    auto &result = m_results.first();
    if (result.streamBytes < std::numeric_limits<qsizetype>::max()) ++result.streamBytes;
    if (result.output.size() < MaxOutputBytes) result.output.append(byte);
    else result.truncated = true;
}
void CommandTimeline::removeMarker(qsizetype length)
{
    if (m_results.isEmpty() || !m_results.first().running || !m_results.first().captured) return;
    auto &result = m_results.first();
    const auto actual = qMax<qsizetype>(0, result.streamBytes - length);
    result.output.truncate(qMin(actual, result.output.size()));
    result.streamBytes = actual;
    result.truncated = actual > MaxOutputBytes;
}
bool CommandTimeline::marker(const QByteArray &token, qsizetype length, QSize grid, bool &failed)
{
    if (!token.startsWith("133;") || token.size() < 5 || (token.size() > 5 && token.at(5) != ';')) return false;
    const char kind = token.at(4);
    if (kind == 'A') {
        const bool active = !m_results.isEmpty() && m_results.first().running;
        if (active) { removeMarker(length); finish(-1); }
        m_seenPrompt = true;
        return active;
    }
    if (kind == 'B') return false;
    if (kind == 'C') {
        if (!m_seenPrompt) return false;
        const bool active = !m_results.isEmpty() && m_results.first().running;
        if (active) { removeMarker(length); finish(-1); }
        m_seenPrompt = false;
        m_results.prepend(Result{.id = QUuid::createUuid().toString(QUuid::WithoutBraces),
            .created = QDateTime::currentDateTime().toString(Qt::ISODate), .grid = QSize(qBound(10, grid.width(), 240), qBound(4, grid.height(), 100)),
            .captured = m_capture});
        if (m_results.size() > MaxResults) m_results.removeLast();
        m_clock.start();
        return true;
    }
    if (kind == 'D' && !m_results.isEmpty() && m_results.first().running) {
        int status = -1;
        // Accept a numeric shell exit status only, not arbitrary OSC properties.
        const auto value = token.mid(6).split(';').value(0);
        bool ok = false;
        if (!value.isEmpty() && value.size() <= 3 && std::ranges::all_of(value, [](char c) { return c >= '0' && c <= '9'; })) {
            const int parsed = value.toInt(&ok);
            if (ok && parsed <= 255) status = parsed;
        }
        removeMarker(length);
        finish(status);
        failed |= status > 0;
        return true;
    }
    return false;
}
bool CommandTimeline::feed(const QByteArray &bytes, QSize grid, bool &failed)
{
    failed = false;
    if (!m_enabled || bytes.isEmpty()) return false;
    // Preserve bounded memory even for exceptional bulk feeds. A discontinuity is
    // marked unknown rather than inferring a command result from incomplete data.
    if (bytes.size() > 1024 * 1024) {
        const bool active = !m_results.isEmpty() && m_results.first().running;
        if (active) { m_results.first().truncated = m_results.first().captured; finish(-1); }
        resetParser();
        return active;
    }
    bool changed = false;
    for (const char ch : bytes) {
        append(ch);
        switch (m_parse) {
        case Parse::Ground:
            if (ch == '\x1b') m_parse = Parse::Escape;
            break;
        case Parse::Escape:
            if (ch == ']') {
                m_parse = Parse::Osc; m_token.clear(); m_oscLength = 2; m_overflow = false;
            } else if (ch == 'P' || ch == '_' || ch == '^' || ch == 'X') m_parse = Parse::OtherString;
            else if (ch != '\x1b') m_parse = Parse::Ground;
            break;
        case Parse::Osc:
            if (m_oscLength < 1024) ++m_oscLength;
            if (ch == '\a') {
                if (!m_overflow) changed |= marker(m_token, m_oscLength, grid, failed);
                m_parse = Parse::Ground;
            } else if (ch == '\x1b') m_parse = Parse::OscEscape;
            else if (ch == '\x18' || ch == '\x1a') m_parse = Parse::Ground;
            else if (m_token.size() < 128) m_token.append(ch);
            else m_overflow = true;
            break;
        case Parse::OscEscape:
            if (ch == '\\') {
                if (!m_overflow) changed |= marker(m_token, m_oscLength + 1, grid, failed);
                m_parse = Parse::Ground;
            } else {
                // A string containing another escape is not a trusted marker.
                m_overflow = true;
                m_parse = ch == '\x1b' ? Parse::OscEscape : Parse::Osc;
            }
            break;
        case Parse::OtherString:
            if (ch == '\x1b') m_parse = Parse::OtherEscape;
            else if (ch == '\x18' || ch == '\x1a') m_parse = Parse::Ground;
            break;
        case Parse::OtherEscape:
            if (ch == '\\' || ch == '\x18' || ch == '\x1a') m_parse = Parse::Ground;
            else if (ch != '\x1b') m_parse = Parse::OtherString;
            break;
        }
    }
    return changed;
}
QVariantList CommandTimeline::entries() const
{
    QVariantList result;
    for (const auto &entry : m_results) {
        result.append(QVariantMap{{QStringLiteral("id"), entry.id}, {QStringLiteral("created"), entry.created},
            {QStringLiteral("label"), entry.label}, {QStringLiteral("running"), entry.running},
            {QStringLiteral("status"), entry.status}, {QStringLiteral("duration"), entry.running && m_clock.isValid() ? m_clock.elapsed() : entry.duration},
            {QStringLiteral("captured"), entry.captured}, {QStringLiteral("bytes"), entry.output.size()}, {QStringLiteral("truncated"), entry.truncated}});
    }
    return result;
}
QVariantMap CommandTimeline::preview(const QString &id) const
{
    const auto it = std::ranges::find_if(m_results, [&](const auto &item) { return item.id == id; });
    if (it == m_results.end() || it->running || !it->captured) return {{QStringLiteral("ok"), false}};
    ReplayBuffer replay(it->grid.width(), it->grid.height());
    if (!replay.isValid() || !replay.feed(it->output)) return {{QStringLiteral("ok"), false}};
    return {{QStringLiteral("ok"), true}, {QStringLiteral("text"), replay.historyText()}, {QStringLiteral("truncated"), it->truncated}};
}
bool CommandTimeline::rename(const QString &id, const QString &label)
{
    if (label.size() > 100 || (!label.isEmpty() && !WorkflowStore::validName(label))) return false;
    for (auto &entry : m_results) if (entry.id == id) { entry.label = label; return true; }
    return false;
}
bool CommandTimeline::remove(const QString &id)
{
    return m_results.removeIf([&](const auto &entry) { return !entry.running && entry.id == id; }) > 0;
}
}
