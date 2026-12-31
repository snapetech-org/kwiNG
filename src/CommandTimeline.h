// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#pragma once
#include <QByteArray>
#include <QElapsedTimer>
#include <QSize>
#include <QVariantList>

namespace Kwi
{
// Independent, opt-in interpretation of OSC 133/633 terminal-supplied markers.
// No hook injection, automatic command capture, persistence, or command execution.
class CommandTimeline
{
public:
    static constexpr qsizetype MaxOutputBytes = 32768;
    static constexpr qsizetype MaxCommandBytes = 4096;
    static constexpr int MaxResults = 32;
    [[nodiscard]] static QString setupHook(const QString &shell);
    void start(bool captureOutput, bool captureCommandText);
    void stop();
    void clear();
    [[nodiscard]] bool enabled() const { return m_enabled; }
    [[nodiscard]] bool captureOutput() const { return m_capture; }
    [[nodiscard]] bool captureCommandText() const { return m_captureCommandText; }
    bool feed(const QByteArray &bytes, QSize grid, bool &failed, bool *promptDetected = nullptr, bool *commandStarted = nullptr);
    [[nodiscard]] QVariantList entries() const;
    [[nodiscard]] QVariantMap preview(const QString &id) const;
    bool rename(const QString &id, const QString &label);
    bool remove(const QString &id);
private:
    enum class Parse { Ground, Escape, Osc, OscEscape, OtherString, OtherEscape };
    struct Result {
        QString id, created, label{}, command{};
        QSize grid;
        QByteArray output{};
        qint64 duration{-1};
        qsizetype streamBytes{};
        int status{-1};
        bool running{true}, captured{}, truncated{}, commandCaptured{}, commandTruncated{};
    };
    void resetParser();
    bool marker(const QByteArray &token, qsizetype length, QSize grid, bool &failed, bool *promptDetected, bool *commandStarted);
    void finish(int status);
    void append(char byte);
    void removeMarker(qsizetype length);
    QList<Result> m_results;
    QElapsedTimer m_clock;
    Parse m_parse{Parse::Ground};
    QByteArray m_token;
    qsizetype m_oscLength{};
    QString m_pendingCommand;
    bool m_overflow{}, m_seenPrompt{}, m_enabled{}, m_capture{}, m_captureCommandText{};
    bool m_pendingCommandCaptured{}, m_pendingCommandTruncated{};
};
}
