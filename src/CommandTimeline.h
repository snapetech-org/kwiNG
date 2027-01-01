// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#pragma once
#include "TerminalContext.h"
#include <QByteArray>
#include <QElapsedTimer>
#include <QList>
#include <QSize>
#include <QStringList>
#include <QVariantList>

namespace Kwi
{
// Independent, opt-in interpretation of OSC 133/633 terminal-supplied markers.
// No hook injection, automatic command capture, persistence, or command execution.
class CommandTimeline
{
public:
    struct CustomEscape {
        char introducer{']'};
        QByteArray identifier;
        QByteArray payload;
    };
    using CustomEscapes = QList<CustomEscape>;

    static constexpr qsizetype MaxOutputBytes = 32768;
    static constexpr qsizetype MaxCommandBytes = 4096;
    static constexpr int MaxResults = 32;
    [[nodiscard]] static QString setupHook(const QString &shell);
    void start(bool captureOutput, bool captureCommandText);
    void stop();
    void clear();
    void setCaptureOutput(bool enabled);
    void setCaptureCommandText(bool enabled);
    void reportRemoteDirectoryUrl(const QString &directoryUrl);
    void clearRemoteDirectoryUrl();
    [[nodiscard]] bool enabled() const { return m_enabled; }
    [[nodiscard]] bool captureOutput() const { return m_capture; }
    [[nodiscard]] bool captureCommandText() const { return m_captureCommandText; }
    [[nodiscard]] bool hasNativePromptMarkers() const { return m_nativePromptMarkersSeen; }
    bool reportPromptBoundary();
    [[nodiscard]] QString localDirectory() const { return m_observedLocalDirectory; }
    [[nodiscard]] QString remoteDirectoryUrl() const { return m_observedDirectoryUrl; }
    [[nodiscard]] bool hasLocalDirectoryReport() const { return m_hasLocalDirectoryReport; }
    const TerminalContext &context() const { return m_context; }
    void resetContext();
    bool setLocalBoundary(bool value)
    {
        m_localBoundary = value;
        if (!value || m_results.isEmpty() || !m_results.first().running || m_results.first().boundary) return false;
        m_results.first().boundary = true;
        return true;
    }
    bool feed(const QByteArray &bytes, QSize grid, bool &failed, bool *promptDetected = nullptr,
        CustomEscapes *customEscapes = nullptr, bool captureOscEscapes = true, bool captureControlStrings = true,
        const QString &directory = {}, const QString &sshUser = {}, const QString &sshHost = {},
        const QString &directoryUrl = {}, bool remoteSsh = false);
    [[nodiscard]] QVariantList entries() const;
    [[nodiscard]] QVariantMap preview(const QString &id) const;
    bool rename(const QString &id, const QString &label);
    bool remove(const QString &id);
private:
    enum class Parse { Ground, Escape, Osc, OscEscape, OtherString, OtherEscape };
    struct Result {
        QString id, created, label{}, command{};
        QSize grid;
        QString promptKind{}, shellId{};
        QStringList promptKinds;
        QString directory{}, remoteDirectory{}, sshUser{}, sshHost{};
        QByteArray output{};
        qint64 duration{-1};
        qsizetype streamBytes{};
        int status{-1};
        bool boundary{}, running{true}, captured{}, truncated{}, commandCaptured{}, commandTruncated{};
    };
    void resetParser();
    void resetOtherString();
    bool marker(const QByteArray &token, qsizetype length, QSize grid, bool &failed, bool *promptDetected,
        CustomEscapes *customEscapes, const QString &sshUser, const QString &sshHost);
    void finish(int status);
    void append(char byte);
    void removeMarker(qsizetype length);
    QList<Result> m_results;
    QElapsedTimer m_clock;
    TerminalContext m_context;
    std::string m_contextCommand;
    bool m_localBoundary{}, m_hasShellMarks{}, m_nativePromptMarkersSeen{};
    Parse m_parse{Parse::Ground};
    QByteArray m_token;
    QByteArray m_otherPayload;
    char m_otherIntroducer{};
    qsizetype m_oscLength{};
    QString m_pendingCommand;
    QString m_pendingPromptKind, m_pendingShellId;
    QString m_observedDirectoryUrl;
    QString m_remoteHost;
    QString m_observedLocalDirectory;
    QStringList m_pendingPromptKinds;
    bool m_overflow{}, m_seenPrompt{}, m_enabled{}, m_capture{}, m_captureCommandText{};
    bool m_remoteSsh{}, m_hasLocalDirectoryReport{};
    bool m_pendingCommandCaptured{}, m_pendingCommandTruncated{};
    bool m_otherOverflow{}, m_captureOtherString{};
};
}
