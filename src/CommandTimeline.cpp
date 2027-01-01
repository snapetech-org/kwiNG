// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "CommandTimeline.h"
#include "ShellHooks.generated.h"
#include "WorkflowStore.h"
#include "ReplayBuffer.h"
#include <QDir>
#include <QDateTime>
#include <QFileInfo>
#include <QSysInfo>
#include <QUrl>
#include <QUuid>
#include <algorithm>
#include <limits>
#include <utility>

namespace Kwi
{
namespace
{
constexpr qsizetype MaxOscPayloadBytes = 32768;
constexpr qsizetype MaxCustomStringPayloadBytes = 4092;
constexpr qsizetype MaxCustomEscapesPerFeed = 64;

int hexDigit(char value)
{
    if (value >= '0' && value <= '9') return value - '0';
    if (value >= 'a' && value <= 'f') return value - 'a' + 10;
    if (value >= 'A' && value <= 'F') return value - 'A' + 10;
    return -1;
}

QByteArray decodeCommandLine(const QByteArray &encoded, bool &valid, bool &truncated)
{
    QByteArray decoded;
    decoded.reserve(qMin<qsizetype>(encoded.size(), CommandTimeline::MaxCommandBytes));
    valid = true;
    truncated = false;
    for (qsizetype i = 0; i < encoded.size(); ++i) {
        char value = encoded.at(i);
        if (value == '\\') {
            if (++i >= encoded.size()) { valid = false; return {}; }
            value = encoded.at(i);
            if (value == '\\') {
                value = '\\';
            } else if (value == 'x' && i + 2 < encoded.size()) {
                const int high = hexDigit(encoded.at(i + 1));
                const int low = hexDigit(encoded.at(i + 2));
                if (high < 0 || low < 0) { valid = false; return {}; }
                value = static_cast<char>((high << 4) | low);
                i += 2;
            } else {
                valid = false;
                return {};
            }
        }
        if (decoded.size() < CommandTimeline::MaxCommandBytes) decoded.append(value);
        else truncated = true;
    }
    return decoded;
}

QString safeCommandText(const QByteArray &bytes)
{
    QString result = QString::fromUtf8(bytes);
    for (QChar &character : result) {
        const auto code = character.unicode();
        if ((code < 0x20 && code != '\n' && code != '\t') || code == 0x7f) character = QChar::ReplacementCharacter;
    }
    return result;
}

QString safeDirectoryUrl(const QUrl &url)
{
    if (!url.isValid() || url.scheme().compare(QLatin1String("file"), Qt::CaseInsensitive) != 0
        || !url.path().startsWith(QLatin1Char('/')) || !url.userInfo().isEmpty()
        || !url.query().isEmpty() || !url.fragment().isEmpty()) return {};
    const QString encoded = url.toString(QUrl::FullyEncoded);
    return encoded.size() <= 4096 ? encoded : QString{};
}

QString localDirectoryFromUrl(const QString &encodedUrl, const QString &fallback)
{
    if (encodedUrl.isEmpty()) return fallback;
    const QUrl url(encodedUrl, QUrl::StrictMode);
    const QString host = url.host();
    if (url.scheme().compare(QLatin1String("file"), Qt::CaseInsensitive) != 0
        || (!host.isEmpty() && host.compare(QLatin1String("localhost"), Qt::CaseInsensitive) != 0
            && host.compare(QSysInfo::machineHostName(), Qt::CaseInsensitive) != 0)) return fallback;
    const QString path = url.toLocalFile();
    if (!QDir::isAbsolutePath(path) || !QFileInfo(path).isDir()) return fallback;
    return QDir::cleanPath(QFileInfo(path).absoluteFilePath());
}

QString safeReportedDirectory(const QByteArray &encodedPath)
{
    if (encodedPath.isEmpty() || encodedPath.size() > 4096) return {};
    QString path = QString::fromUtf8(encodedPath);
    if (path.toUtf8() != encodedPath) return {};
    if (path.startsWith(QLatin1Char('"')) && path.endsWith(QLatin1Char('"')) && path.size() >= 2)
        path = path.mid(1, path.size() - 2);
    else if (path.startsWith(QLatin1Char('"')) || path.endsWith(QLatin1Char('"'))) return {};
    if (path.isEmpty() || path.size() > 4096 || !QDir::isAbsolutePath(path)) return {};
    for (const QChar character : path) {
        if (character.isNull() || character.isNonCharacter() || character.category() == QChar::Other_Control
            || character.category() == QChar::Other_Format) return {};
    }
    return path;
}

QString remoteReportedDirectoryUrl(const QByteArray &encodedPath, const QString &host)
{
    if (host.isEmpty() || host.size() > 255 || host.contains(QLatin1Char('/')) || host.contains(QLatin1Char('@')))
        return {};
    for (const QChar character : host) {
        const auto value = character.unicode();
        const bool asciiLetterOrDigit = (value >= 'A' && value <= 'Z') || (value >= 'a' && value <= 'z')
            || (value >= '0' && value <= '9');
        if (!asciiLetterOrDigit && value != '.' && value != '-' && value != '_' && value != ':' && value != '['
            && value != ']') return {};
    }
    if (encodedPath.isEmpty() || encodedPath.size() > 4096) return {};
    QString path = QString::fromUtf8(encodedPath);
    if (path.toUtf8() != encodedPath) return {};
    if (path.startsWith(QLatin1Char('"')) && path.endsWith(QLatin1Char('"')) && path.size() >= 2)
        path = path.mid(1, path.size() - 2);
    else if (path.startsWith(QLatin1Char('"')) || path.endsWith(QLatin1Char('"'))) return {};

    const char driveLetter = path.isEmpty() ? '\0' : path.at(0).toLatin1();
    const bool windowsDrive = path.size() >= 3
        && ((driveLetter >= 'A' && driveLetter <= 'Z') || (driveLetter >= 'a' && driveLetter <= 'z'))
        && path.at(1) == QLatin1Char(':')
        && (path.at(2) == QLatin1Char('/') || path.at(2) == QLatin1Char('\\'));
    if (!path.startsWith(QLatin1Char('/')) && !windowsDrive) return {};
    for (const QChar character : path) {
        if (character.isNull() || character.isNonCharacter() || character.category() == QChar::Other_Control
            || character.category() == QChar::Other_Format) return {};
    }
    path.replace(QLatin1Char('\\'), QLatin1Char('/'));
    if (windowsDrive) path.prepend(QLatin1Char('/'));
    const auto components = path.split(QLatin1Char('/'));
    if (components.contains(QStringLiteral(".")) || components.contains(QStringLiteral(".."))) return {};

    QUrl url;
    url.setScheme(QStringLiteral("file"));
    url.setHost(host);
    url.setPath(path);
    if (url.host().isEmpty()) return {};
    return safeDirectoryUrl(url);
}
}

QString CommandTimeline::setupHook(const QString &shell)
{
    if(shell==QLatin1String("bash"))return ShellHooks::bash();
    if(shell==QLatin1String("zsh"))return ShellHooks::zsh();
    if(shell==QLatin1String("fish"))return ShellHooks::fish();
    if(shell==QLatin1String("powershell"))return ShellHooks::powershell();
    if(shell==QLatin1String("nushell"))return ShellHooks::nushell();
    if(shell==QLatin1String("elvish"))return ShellHooks::elvish();
    if(shell==QLatin1String("tcsh"))return ShellHooks::tcsh();
    if(shell==QLatin1String("xonsh"))return ShellHooks::xonsh();
    return {};
}
void CommandTimeline::resetContext()
{
    m_context.clear();
    m_hasShellMarks = false;
    m_localBoundary = false;
    resetParser();
}
void CommandTimeline::resetParser()
{
    m_contextCommand.clear();
    m_parse = Parse::Ground;
    m_token.clear();
    m_oscLength = 0;
    m_overflow = false;
    resetOtherString();
    m_seenPrompt = false;
    m_pendingCommand.clear();
    m_pendingPromptKind.clear();
    m_pendingShellId.clear();
    m_observedDirectoryUrl.clear();
    m_observedLocalDirectory.clear();
    m_remoteSsh = false;
    m_remoteHost.clear();
    m_hasLocalDirectoryReport = false;
    m_pendingPromptKinds.clear();
    m_pendingCommandCaptured = false;
    m_pendingCommandTruncated = false;
}
void CommandTimeline::resetOtherString()
{
    m_otherPayload.clear();
    m_otherIntroducer = 0;
    m_otherOverflow = false;
    m_captureOtherString = false;
}
void CommandTimeline::start(bool captureOutput, bool captureCommandText)
{
    if (m_enabled) return;
    m_capture = captureOutput;
    m_captureCommandText = captureCommandText;
    m_enabled = true;
    resetParser();
}
void CommandTimeline::stop()
{
    finish(-1);
    m_enabled = false;
    m_capture = false;
    m_captureCommandText = false;
    resetParser();
}
void CommandTimeline::setCaptureOutput(bool enabled)
{
    if (!m_enabled || m_capture == enabled) return;
    m_capture = enabled;
    if (!enabled && !m_results.isEmpty() && m_results.first().running && m_results.first().captured) {
        auto &result = m_results.first();
        result.captured = false;
        result.output.clear();
        result.streamBytes = 0;
        result.truncated = false;
    }
}
void CommandTimeline::setCaptureCommandText(bool enabled)
{
    if (!m_enabled || m_captureCommandText == enabled) return;
    m_captureCommandText = enabled;
    if (enabled) return;
    m_pendingCommand.clear();
    m_pendingCommandCaptured = false;
    m_pendingCommandTruncated = false;
    if (!m_results.isEmpty() && m_results.first().running && m_results.first().commandCaptured) {
        auto &result = m_results.first();
        result.command.clear();
        result.commandCaptured = false;
        result.commandTruncated = false;
    }
}
void CommandTimeline::clear()
{
    m_results.clear();
    m_clock.invalidate();
    resetParser();
}
bool CommandTimeline::reportPromptBoundary()
{
    if (!m_enabled || m_nativePromptMarkersSeen) return false;
    m_hasShellMarks = true;
    m_contextCommand.clear();
    const bool active = !m_results.isEmpty() && m_results.first().running;
    if (active) finish(-1);
    m_pendingCommand.clear();
    m_pendingCommandCaptured = false;
    m_pendingCommandTruncated = false;
    m_pendingPromptKind = QStringLiteral("i");
    m_pendingShellId.clear();
    m_pendingPromptKinds = {QStringLiteral("i")};
    m_seenPrompt = true;
    return true;
}
void CommandTimeline::reportRemoteDirectoryUrl(const QString &directoryUrl)
{
    const auto safe = safeDirectoryUrl(QUrl(directoryUrl, QUrl::StrictMode));
    if (!safe.isEmpty()) m_observedDirectoryUrl = safe;
}
void CommandTimeline::clearRemoteDirectoryUrl()
{
    m_observedDirectoryUrl.clear();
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
bool CommandTimeline::marker(const QByteArray &token, qsizetype length, QSize grid, bool &failed, bool *promptDetected,
    CustomEscapes *customEscapes, const QString &sshUser, const QString &sshHost)
{
    // Surface bounded OSC identifier/payload pairs to event watches. Keep the
    // parser's existing shell-integration behavior independent of this feed.
    if (customEscapes && customEscapes->size() < MaxCustomEscapesPerFeed) {
        const auto separator = token.indexOf(';');
        if (separator > 0 && separator <= 64) {
            const auto identifier = token.first(separator);
            const bool validIdentifier = std::all_of(identifier.cbegin(), identifier.cend(), [](char ch) {
                return ch >= 0x21 && ch <= 0x7e && ch != ';';
            });
            if (validIdentifier) customEscapes->append(CustomEscape{']', identifier, token.mid(separator + 1)});
        }
    }
    if (token.startsWith("7;")) {
        const auto directoryUrl = safeDirectoryUrl(QUrl::fromEncoded(token.mid(2), QUrl::StrictMode));
        if (!directoryUrl.isEmpty()) {
            m_observedDirectoryUrl = directoryUrl;
            if (!m_remoteSsh) {
                const auto localDirectory = localDirectoryFromUrl(directoryUrl, {});
                if (!localDirectory.isEmpty()) {
                    m_observedLocalDirectory = localDirectory;
                    m_hasLocalDirectoryReport = true;
                }
            }
        }
        const bool active = !m_results.isEmpty() && m_results.first().running;
        if (m_enabled) removeMarker(length);
        return active;
    }
    if (token.startsWith("9;9;")) {
        if (m_remoteSsh) {
            const auto directoryUrl = remoteReportedDirectoryUrl(token.mid(4), m_remoteHost);
            const bool changed = !directoryUrl.isEmpty() && directoryUrl != m_observedDirectoryUrl;
            if (!directoryUrl.isEmpty()) {
                m_observedDirectoryUrl = directoryUrl;
                m_observedLocalDirectory.clear();
                m_hasLocalDirectoryReport = false;
            }
            const bool active = !m_results.isEmpty() && m_results.first().running;
            if (m_enabled) removeMarker(length);
            return active || changed;
        }
        const auto directory = safeReportedDirectory(token.mid(4));
        const bool changed = !directory.isEmpty() && directory != m_observedLocalDirectory;
        if (!directory.isEmpty()) {
            m_observedLocalDirectory = directory;
            m_hasLocalDirectoryReport = true;
        }
        const bool active = !m_results.isEmpty() && m_results.first().running;
        if (m_enabled) removeMarker(length);
        return active || changed;
    }
    if (token.startsWith("3008;")) {
        const auto event = m_context.consume(std::string_view(token.constData(), token.size()));
        if (!m_enabled) return false;
        removeMarker(length); // Keep command metadata out of captured output.
        bool changed = false;
        if (!m_results.isEmpty() && m_results.first().running && m_context.sensitive()) {
            m_results.first().boundary = true;
            changed = true;
        }
        if (!m_contextCommand.empty() && !m_context.contains(m_contextCommand)) {
            finish(event.status);
            failed |= event.status > 0;
            m_contextCommand.clear();
            changed = true;
        }
        // Explicit shell integration owns marks if both protocols are present.
        if (!m_hasShellMarks && !event.command.empty() && m_contextCommand.empty()) {
            Result result;
            result.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
            result.created = QDateTime::currentDateTime().toString(Qt::ISODate);
            result.grid = grid.boundedTo(QSize(240, 100)).expandedTo(QSize(10, 4));
            result.captured = m_capture;
            result.boundary = m_localBoundary || m_context.sensitive();
            m_results.prepend(std::move(result));
            if (m_results.size() > MaxResults) m_results.removeLast();
            m_contextCommand = event.command;
            m_clock.start();
            changed = true;
        }
        return changed;
    }
    const bool validSemanticPromptPrefix = token.startsWith("133;") && token.size() >= 5
        && (token.size() == 5 || token.at(5) == ';')
        && (token.at(4) == 'A' || token.at(4) == 'N' || token.at(4) == 'P');
    const bool validLegacyPromptPrefix = token.startsWith("633;A")
        && (token.size() == 5 || token.at(5) == ';');
    if (validSemanticPromptPrefix || validLegacyPromptPrefix) m_nativePromptMarkersSeen = true;
    if (!m_enabled) return false;
    if ((!token.startsWith("133;") && !token.startsWith("633;")) || token.size() < 5 || (token.size() > 5 && token.at(5) != ';')) return false;
    const bool semantic133 = token.startsWith("133;");
    const auto fields = token.split(';');
    bool invalidSemanticField = false;
    auto fieldValue = [&](const QByteArray &name, qsizetype maximum) -> QString {
        QByteArray prefix{name};
        prefix.append('=');
        QString value;
        for (qsizetype i = 2; i < fields.size(); ++i) {
            if (!fields.at(i).startsWith(prefix)) continue;
            const auto bytes = fields.at(i).mid(name.size() + 1);
            if (bytes.isEmpty() || bytes.size() > maximum
                || !std::all_of(bytes.cbegin(), bytes.cend(), [](char ch) { return ch >= 0x21 && ch <= 0x7e; })) {
                invalidSemanticField = true;
                return {};
            }
            if (!value.isEmpty()) {
                invalidSemanticField = true;
                return {};
            }
            value = QString::fromLatin1(bytes);
        }
        return value;
    };
    const char kind = token.at(4);
    const bool shellMarker = kind == 'A' || kind == 'N' || kind == 'P' || kind == 'B' || kind == 'C'
        || kind == 'D' || kind == 'E';
    if (shellMarker && !m_results.isEmpty() && m_results.first().running) removeMarker(length);
    if (semantic133 && (kind == 'A' || kind == 'N' || kind == 'P')) {
        const auto promptKind = fieldValue("k", 1);
        const auto shellId = fieldValue("aid", 64);
        if (invalidSemanticField) return false;
        if ((!promptKind.isEmpty() && promptKind != QLatin1String("i") && promptKind != QLatin1String("s")
                && promptKind != QLatin1String("c") && promptKind != QLatin1String("r"))) return false;
        // OSC 133 A/N retain their historical initial-prompt meaning when k is
        // absent. P is semantic and defaults to an initial prompt as well.
        const auto effectiveKind = promptKind.isEmpty() ? QStringLiteral("i") : promptKind;
        const bool active = !m_results.isEmpty() && m_results.first().running;
        if (effectiveKind != QLatin1String("i")) {
            bool updated = false;
            if (m_seenPrompt && (m_pendingShellId.isEmpty() || shellId.isEmpty() || m_pendingShellId == shellId)
                && !m_pendingPromptKinds.contains(effectiveKind) && m_pendingPromptKinds.size() < 4) {
                m_pendingPromptKinds.append(effectiveKind);
            } else if (active && (m_results.first().shellId.isEmpty() || shellId.isEmpty()
                    || m_results.first().shellId == shellId)
                && !m_results.first().promptKinds.contains(effectiveKind) && m_results.first().promptKinds.size() < 4) {
                m_results.first().promptKinds.append(effectiveKind);
                updated = true;
            }
            return updated;
        }
        if (active && !m_results.first().shellId.isEmpty() && !shellId.isEmpty()
            && m_results.first().shellId != shellId) return false;
        if (promptDetected) *promptDetected = true;
        m_hasShellMarks = true;
        m_contextCommand.clear();
        if (active) finish(-1);
        m_pendingCommand.clear();
        m_pendingCommandCaptured = false;
        m_pendingCommandTruncated = false;
        m_pendingPromptKind = effectiveKind;
        m_pendingShellId = shellId;
        m_pendingPromptKinds = {effectiveKind};
        m_seenPrompt = true;
        return active;
    }
    if (kind == 'A') {
        if (promptDetected) *promptDetected = true;
        m_hasShellMarks = true;
        m_contextCommand.clear();
        const bool active = !m_results.isEmpty() && m_results.first().running;
        if (active) finish(-1);
        m_pendingCommand.clear();
        m_pendingCommandCaptured = false;
        m_pendingCommandTruncated = false;
        m_pendingPromptKind = QStringLiteral("i");
        m_pendingShellId.clear();
        m_pendingPromptKinds = {QStringLiteral("i")};
        m_seenPrompt = true;
        return active;
    }
    if (kind == 'B') return false;
    if (kind == 'C') {
        if (!m_seenPrompt) return false;
        const auto shellId = semantic133 ? fieldValue("aid", 64) : QString{};
        if (invalidSemanticField) return false;
        if (semantic133 && !m_pendingShellId.isEmpty() && !shellId.isEmpty() && m_pendingShellId != shellId) return false;
        const bool active = !m_results.isEmpty() && m_results.first().running;
        if (active) finish(-1);
        m_seenPrompt = false;
        Result result{.id = QUuid::createUuid().toString(QUuid::WithoutBraces),
            .created = QDateTime::currentDateTime().toString(Qt::ISODate), .command = m_pendingCommand,
            .grid = QSize(qBound(10, grid.width(), 240), qBound(4, grid.height(), 100)),
            .promptKind = m_pendingPromptKind.isEmpty() ? QStringLiteral("i") : m_pendingPromptKind,
            .shellId = shellId.isEmpty() ? m_pendingShellId : shellId,
            .promptKinds = m_pendingPromptKinds.isEmpty() ? QStringList{QStringLiteral("i")} : m_pendingPromptKinds,
            .directory = m_remoteSsh ? QString{} : m_observedLocalDirectory,
            .remoteDirectory = m_remoteSsh ? m_observedDirectoryUrl : QString{},
            .sshUser = sshUser, .sshHost = sshHost,
            .captured = m_capture,
            .commandCaptured = m_pendingCommandCaptured, .commandTruncated = m_pendingCommandTruncated};
        result.boundary = m_localBoundary || m_context.sensitive();
        m_results.prepend(std::move(result));
        m_pendingCommand.clear();
        m_pendingPromptKind.clear();
        m_pendingShellId.clear();
        m_pendingPromptKinds.clear();
        m_pendingCommandCaptured = false;
        m_pendingCommandTruncated = false;
        if (m_results.size() > MaxResults) m_results.removeLast();
        m_clock.start();
        return true;
    }
    if (kind == 'E') {
        const bool active = !m_results.isEmpty() && m_results.first().running;
        if (m_captureCommandText) {
            if (active) {
                m_results.first().command.clear();
                m_results.first().commandCaptured = false;
                m_results.first().commandTruncated = false;
            } else {
                m_pendingCommand.clear();
                m_pendingCommandCaptured = false;
                m_pendingCommandTruncated = false;
            }
            const auto nonceSeparator = token.indexOf(';', 6);
            const auto encoded = token.size() <= 6 ? QByteArray{} : token.mid(6, nonceSeparator < 0 ? -1 : nonceSeparator - 6);
            bool valid = false;
            bool truncated = false;
            const auto decoded = decodeCommandLine(encoded, valid, truncated);
            if (valid) {
                const auto command = safeCommandText(decoded);
                if (active) {
                    m_results.first().command = command;
                    m_results.first().commandCaptured = true;
                    m_results.first().commandTruncated = truncated;
                } else {
                    m_pendingCommand = command;
                    m_pendingCommandCaptured = true;
                    m_pendingCommandTruncated = truncated;
                }
            }
        }
        return active && m_captureCommandText;
    }
    if (kind == 'D' && !m_results.isEmpty() && m_results.first().running) {
        if (semantic133) {
            const auto shellId = fieldValue("aid", 64);
            if (invalidSemanticField) return false;
            if (!m_results.first().shellId.isEmpty() && !shellId.isEmpty() && m_results.first().shellId != shellId)
                return false;
        }
        int status = -1;
        // Accept a numeric shell exit status only, not arbitrary OSC properties.
        const auto value = token.mid(6).split(';').value(0);
        bool ok = false;
        if (!value.isEmpty() && value.size() <= 3 && std::ranges::all_of(value, [](char c) { return c >= '0' && c <= '9'; })) {
            const int parsed = value.toInt(&ok);
            if (ok && parsed <= 255) status = parsed;
        }
        finish(status);
        m_pendingCommand.clear();
        m_pendingPromptKind.clear();
        m_pendingShellId.clear();
        m_pendingPromptKinds.clear();
        m_pendingCommandCaptured = false;
        m_pendingCommandTruncated = false;
        failed |= status > 0;
        return true;
    }
    return false;
}
bool CommandTimeline::feed(const QByteArray &bytes, QSize grid, bool &failed, bool *promptDetected,
    CustomEscapes *customEscapes, bool captureOscEscapes, bool captureControlStrings,
    const QString &directory, const QString &sshUser, const QString &sshHost,
    const QString &directoryUrl, bool remoteSsh)
{
    failed = false;
    if (promptDetected) *promptDetected = false;
    if (bytes.isEmpty()) return false;
    if (!m_enabled && m_parse == Parse::Ground && !bytes.contains('\x1b')) return false;
    // Preserve bounded memory even for exceptional bulk feeds. A discontinuity is
    // marked unknown rather than inferring a command result from incomplete data.
    if (bytes.size() > 1024 * 1024) {
        const bool active = !m_results.isEmpty() && m_results.first().running;
        if (active) { m_results.first().truncated = m_results.first().captured; finish(-1); }
        resetParser();
        return active;
    }
    m_remoteSsh = remoteSsh;
    m_remoteHost = remoteSsh ? sshHost : QString{};
    if (!m_remoteSsh && !m_hasLocalDirectoryReport) m_observedLocalDirectory = directory;
    if (m_observedDirectoryUrl.isEmpty() && !directoryUrl.isEmpty()) {
        const auto candidate = safeDirectoryUrl(QUrl(directoryUrl, QUrl::StrictMode));
        const QUrl candidateUrl(candidate, QUrl::StrictMode);
        const QString candidateHost = candidateUrl.host();
        const bool localUrlInRemoteContext = m_remoteSsh
            && (candidateHost.isEmpty() || candidateHost.compare(QLatin1String("localhost"), Qt::CaseInsensitive) == 0
                || candidateHost.compare(QSysInfo::machineHostName(), Qt::CaseInsensitive) == 0);
        if (!localUrlInRemoteContext) m_observedDirectoryUrl = candidate;
        if (!m_remoteSsh && !m_observedDirectoryUrl.isEmpty()) {
            const auto localDirectory = localDirectoryFromUrl(m_observedDirectoryUrl, {});
            if (!localDirectory.isEmpty()) {
                m_observedLocalDirectory = localDirectory;
                m_hasLocalDirectoryReport = true;
            }
        }
    }
    bool changed = false;
    for (const char ch : bytes) {
        if (m_enabled) append(ch);
        switch (m_parse) {
        case Parse::Ground:
            if (ch == '\x1b') m_parse = Parse::Escape;
            break;
        case Parse::Escape:
            if (ch == ']') {
                m_parse = Parse::Osc; m_token.clear(); m_oscLength = 2; m_overflow = false;
            } else if (ch == 'P' || ch == '_' || ch == '^' || ch == 'X') {
                m_parse = Parse::OtherString;
                m_otherIntroducer = ch;
                m_otherPayload.clear();
                m_otherOverflow = false;
                m_captureOtherString = customEscapes != nullptr && captureControlStrings;
            }
            else if (ch != '\x1b') m_parse = Parse::Ground;
            break;
        case Parse::Osc:
            if (m_oscLength < MaxOscPayloadBytes) ++m_oscLength;
            else m_overflow = true;
            if (ch == '\a') {
                if (!m_overflow) changed |= marker(m_token, m_oscLength, grid, failed, promptDetected,
                    captureOscEscapes ? customEscapes : nullptr, sshUser, sshHost);
                m_token.clear();
                m_parse = Parse::Ground;
            } else if (ch == '\x1b') m_parse = Parse::OscEscape;
            else if (ch == '\x18' || ch == '\x1a') m_parse = Parse::Ground;
            else if (!m_enabled && !customEscapes && m_token.size() >= 5 && !m_token.startsWith("3008;")
                && !m_token.startsWith("133;A") && !m_token.startsWith("133;N") && !m_token.startsWith("133;P")
                && !m_token.startsWith("633;A")) m_overflow = true;
            else if (m_token.size() < MaxOscPayloadBytes) m_token.append(ch);
            else m_overflow = true;
            break;
        case Parse::OscEscape:
            if (ch == '\\') {
                if (!m_overflow) changed |= marker(m_token, m_oscLength + 1, grid, failed, promptDetected,
                    captureOscEscapes ? customEscapes : nullptr, sshUser, sshHost);
                m_token.clear();
                m_parse = Parse::Ground;
            } else {
                // A string containing another escape is not a trusted marker.
                m_overflow = true;
                m_parse = ch == '\x1b' ? Parse::OscEscape : Parse::Osc;
            }
            break;
        case Parse::OtherString:
            if (ch == '\x1b') m_parse = Parse::OtherEscape;
            else if (ch == '\x18' || ch == '\x1a') {
                m_parse = Parse::Ground;
                resetOtherString();
            } else if (m_captureOtherString && !m_otherOverflow) {
                if (m_otherPayload.size() < MaxCustomStringPayloadBytes) m_otherPayload.append(ch);
                else m_otherOverflow = true;
            }
            break;
        case Parse::OtherEscape:
            if (ch == '\\') {
                if (m_captureOtherString && !m_otherOverflow && customEscapes && captureControlStrings
                    && customEscapes->size() < MaxCustomEscapesPerFeed) {
                    customEscapes->append(CustomEscape{m_otherIntroducer, {}, m_otherPayload});
                }
                m_parse = Parse::Ground;
                resetOtherString();
            } else if (ch == '\x18' || ch == '\x1a') {
                m_parse = Parse::Ground;
                resetOtherString();
            } else if (ch != '\x1b') {
                m_otherOverflow = true;
                m_parse = Parse::OtherString;
            }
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
            {QStringLiteral("privilegeBoundary"), entry.boundary}, {QStringLiteral("status"), entry.status}, {QStringLiteral("duration"), entry.running && m_clock.isValid() ? m_clock.elapsed() : entry.duration},
            {QStringLiteral("captured"), entry.captured}, {QStringLiteral("bytes"), entry.output.size()}, {QStringLiteral("truncated"), entry.truncated},
            {QStringLiteral("command"), entry.command}, {QStringLiteral("commandCaptured"), entry.commandCaptured}, {QStringLiteral("commandTruncated"), entry.commandTruncated},
            {QStringLiteral("promptKind"), entry.promptKind}, {QStringLiteral("promptKinds"), entry.promptKinds},
            {QStringLiteral("shellId"), entry.shellId}, {QStringLiteral("directory"), entry.directory},
            {QStringLiteral("remoteDirectory"), entry.remoteDirectory},
            {QStringLiteral("sshUser"), entry.sshUser}, {QStringLiteral("sshHost"), entry.sshHost}});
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
