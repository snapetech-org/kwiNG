// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "TabModel.h"
#include "CommandTimeline.h"
#include "WorkflowStore.h"
#include "LocalFiles.h"
#include "LocalSystem.h"
#include "SshAgent.h"
#include "PaneNode.h"
#include "RunningCommandCheck.h"
#include "Session.h"
#include "StartupTrace.h"
#include "TerminalSession.h"
#include "TerminalTab.h"
#include "containers/ContainerInfo.h"
#include "containers/ContainerRegistry.h"
#include "settings/LaunchSettings.h"
#include "settings/TerminalPresets.h"
#include "settings/TerminalSettings.h"

#include <KLocalizedString>
#include <QCryptographicHash>
#include <QDir>
#include <QClipboard>
#include <QFile>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QLocale>
#include <QRectF>
#include <cmath>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <QTimer>
#include <QUuid>
#include <algorithm>
#include <iterator>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

namespace Kwi
{
namespace
{
constexpr qsizetype MaxLayoutBytes = 256 * 1024;
constexpr qsizetype MaxLayoutTabs = 128;
constexpr int MaxLayoutPanes = 256;
constexpr int MaxLayoutDepth = 32;
constexpr int MaxRecoverySnapshots = 16;
const QString RecoveryNamePrefix = QStringLiteral("recovery:");

QString layoutPath(const QString &name = {})
{
    const auto dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    if (dir.isEmpty()) {
        return {};
    }
    if (name.isEmpty()) {
        return QDir(dir).filePath(QStringLiteral("terminal-layout.json"));
    }
    if (!WorkflowStore::validName(name)) {
        return {};
    }
    // A user-visible name is data, never a filesystem path.
    const auto hash = QString::fromLatin1(QCryptographicHash::hash(name.toUtf8(), QCryptographicHash::Sha256).toHex());
    return QDir(dir).filePath(QStringLiteral("workspace-") + hash + QStringLiteral(".json"));
}

QString recoveryId(const QString &name)
{
    if (!name.startsWith(RecoveryNamePrefix)) return {};
    const auto id = name.mid(RecoveryNamePrefix.size());
    const QUuid uuid{id};
    return !uuid.isNull() && uuid.toString(QUuid::WithoutBraces) == id ? id : QString{};
}

QString recoveryPath(const QString &id)
{
    const QUuid uuid{id};
    if (id.isEmpty() || uuid.isNull() || uuid.toString(QUuid::WithoutBraces) != id) return {};
    const auto directory = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    return directory.isEmpty() ? QString{} : QDir(directory).filePath(QStringLiteral("workspace-recovery-") + id + QStringLiteral(".json"));
}

QByteArray readRecoveryFile(const QString &id)
{
    const auto path = recoveryPath(id);
    QFile file(path);
    if (path.isEmpty() || !QFileInfo(path).isFile() || QFileInfo(path).isSymLink()
        || !file.open(QIODevice::ReadOnly) || file.size() > MaxLayoutBytes) return {};
    const auto bytes = file.read(MaxLayoutBytes + 1);
    return bytes.size() <= MaxLayoutBytes && file.error() == QFileDevice::NoError ? bytes : QByteArray{};
}

int savedWorkspaceCount(const QVariantList &entries)
{
    return static_cast<int>(std::ranges::count_if(entries, [](const QVariant &value) {
        return value.toMap().value(QStringLiteral("kind")).toString() != QLatin1String("recovery");
    }));
}

QByteArray readLayout(const QString &name)
{
    const auto path = layoutPath(name);
    QFile file(path);
    if (path.isEmpty() || QFileInfo(path).isSymLink() || !file.open(QIODevice::ReadOnly) || file.size() > MaxLayoutBytes) {
        return {};
    }
    const auto bytes = file.read(MaxLayoutBytes + 1);
    return bytes.size() <= MaxLayoutBytes ? bytes : QByteArray{};
}

QString revisionOf(const QByteArray &bytes)
{
    return QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
}

bool validDirectory(const QString &directory)
{
    return QDir::isAbsolutePath(directory) && QFileInfo(directory).isDir();
}

std::optional<TerminalPreset> layoutPreset(const QJsonObject &leaf, TerminalPresets *presets)
{
    const auto id = leaf.value(QStringLiteral("presetId")).toString();
    return id.isEmpty() ? presets->preset(leaf.value(QStringLiteral("preset")).toString()) : presets->presetById(id);
}

QJsonObject exportPane(PaneNode *node, TerminalPresets *presets, int depth, int &panes)
{
    if (!node || depth > MaxLayoutDepth) {
        return {};
    }
    if (auto *session = node->session()) {
        if (++panes > MaxLayoutPanes) {
            return {};
        }
        const auto preset = presets->preset(session->currentPresetName());
        const auto directory = session->workingDirectory().isEmpty() ? session->initialDirectory() : session->workingDirectory();
        return {{QStringLiteral("directory"), directory},
                {QStringLiteral("preset"), session->currentPresetName()},
                {QStringLiteral("presetId"), preset ? preset->id : QString{}},
                {QStringLiteral("title"), session->customTitle()},
                {QStringLiteral("readOnly"), session->isReadOnly()},
                {QStringLiteral("context"), session->hasSshInfo() ? QStringLiteral("ssh") : !session->launchContainerId().isEmpty()
                    ? QStringLiteral("container") : QStringLiteral("local")}};
    }
    const auto first = exportPane(node->first(), presets, depth + 1, panes);
    const auto second = exportPane(node->second(), presets, depth + 1, panes);
    if (first.isEmpty() || second.isEmpty()) {
        return {};
    }
    return {{QStringLiteral("first"), first},
            {QStringLiteral("second"), second},
            {QStringLiteral("orientation"), node->orientation() == Qt::Horizontal ? QStringLiteral("horizontal") : QStringLiteral("vertical")},
            {QStringLiteral("ratio"), node->ratio()}};
}

QJsonArray exportFloatingPanes(const TerminalTab *tab)
{
    QJsonArray floatingPanes;
    if (!tab) return floatingPanes;
    const auto sessions = tab->sessions();
    for (qsizetype index = 0; index < sessions.size(); ++index) {
        auto *session = sessions.at(index);
        if (!tab->isPaneFloating(session)) continue;
        const auto geometry = tab->floatingPaneGeometry(session);
        floatingPanes.append(QJsonObject{{QStringLiteral("pane"), static_cast<int>(index)},
            {QStringLiteral("x"), geometry.x()}, {QStringLiteral("y"), geometry.y()},
            {QStringLiteral("width"), geometry.width()}, {QStringLiteral("height"), geometry.height()},
            {QStringLiteral("pinned"), tab->floatingPanePinned(session)},
            {QStringLiteral("stack"), tab->floatingPaneStackId(session)}});
    }
    return floatingPanes;
}

bool decodePane(const QJsonObject &node, QList<QJsonObject> &leaves, int depth, int &remaining)
{
    if (node.isEmpty() || depth > MaxLayoutDepth) {
        return false;
    }
    if (node.value(QStringLiteral("directory")).isString() && node.value(QStringLiteral("preset")).isString()) {
        if (node.contains(QStringLiteral("first")) || node.contains(QStringLiteral("second")) || remaining-- <= 0) {
            return false;
        }
        leaves.append(node);
        return true;
    }
    const auto orientation = node.value(QStringLiteral("orientation")).toString();
    if (orientation != QLatin1String("horizontal") && orientation != QLatin1String("vertical")) {
        return false;
    }
    return decodePane(node.value(QStringLiteral("first")).toObject(), leaves, depth + 1, remaining)
        && decodePane(node.value(QStringLiteral("second")).toObject(), leaves, depth + 1, remaining);
}

bool localShellRecipe(const TerminalSession &session)
{
    if (session.privatePane() || session.hasSshInfo() || !session.launchContainerId().isEmpty()) {
        return false;
    }
    static const QStringList shells{QStringLiteral("sh"), QStringLiteral("bash"), QStringLiteral("dash"), QStringLiteral("zsh"),
                                    QStringLiteral("fish"), QStringLiteral("ksh"), QStringLiteral("ash")};
    static const QStringList interactiveOptions{QStringLiteral("-i"), QStringLiteral("-l"), QStringLiteral("-il"), QStringLiteral("-li"),
                                                QStringLiteral("--login"), QStringLiteral("--interactive")};
    const auto arguments = session.arguments();
    return shells.contains(QFileInfo(session.executable()).fileName())
        && std::ranges::all_of(arguments, [](const QString &arg) { return interactiveOptions.contains(arg); });
}

bool acceptsGroupInput(const TerminalSession &session)
{
    return localShellRecipe(session) && session.state() == Session::State::Running && !session.isReadOnly()
        && !session.alternateScreen() && !session.isBusy() && session.processId() > 0
        // Idle process backends deliberately report no foreground PID after
        // verifying that the shell owns the foreground terminal group.
        && (session.foregroundCommandId() < 0 || session.foregroundCommandId() == session.processId());
}

bool acceptsKeyboardBroadcastInput(const TerminalSession &session)
{
    if (!localShellRecipe(session) || session.state() != Session::State::Running || session.isReadOnly() || session.alternateScreen()
        || session.processId() <= 0) {
        return false;
    }
    const auto foreground = session.foregroundCommandId();
    // The caller refreshes process metadata immediately before checking. An
    // unknown foreground is accepted only for an idle shell; a child process
    // or failed observation must stop delivery.
    return foreground == session.processId() || (foreground < 0 && !session.isBusy());
}

QString inputRevision(const TerminalSession &session)
{
    // Backends can briefly report an unknown foreground PID (-1) before
    // confirming that the shell itself owns the foreground terminal group.
    // Treat those equivalent idle-shell states as one target revision.
    const auto foreground = session.foregroundCommandId() < 0 || session.foregroundCommandId() == session.processId()
        ? QStringLiteral("shell")
        : QString::number(session.foregroundCommandId());
    const auto bytes = QJsonDocument(QJsonArray{session.id().toString(QUuid::WithoutBraces), QString::number(session.processId()), foreground,
                                               session.workingDirectory(),
                                               session.executable(), session.currentPresetName()}).toJson(QJsonDocument::Compact);
    return revisionOf(bytes);
}

bool acceptsRemoteKeyboardBroadcastInput(const TerminalSession &session)
{
    return !session.privatePane() && session.hasSshInfo() && session.state() == Session::State::Running && !session.isReadOnly()
        && session.processId() > 0 && !session.sshUserName().isEmpty() && !session.sshHostName().isEmpty() && session.sshPort() > 0
        && session.sshPort() <= 65535 && session.sshRemoteCommand().isEmpty() && !session.reconnectPending()
        && session.launchContainerId().isEmpty();
}

QString remoteInputRevision(const TerminalSession &session)
{
    const auto bytes = QJsonDocument(QJsonArray{session.id().toString(QUuid::WithoutBraces), QString::number(session.processId()),
                                                session.sshUserName(), session.sshHostName(), session.sshOriginalHostName(),
                                                session.sshPort(), session.executable(), session.currentPresetName(), session.alternateScreen()})
                            .toJson(QJsonDocument::Compact);
    return revisionOf(bytes);
}

QString remoteRecipientContext(const TerminalSession &session)
{
    const auto destination = session.sshOriginalHostName().isEmpty() ? session.sshHostName() : session.sshOriginalHostName();
    const auto resolved = destination == session.sshHostName() ? QString{} : QStringLiteral(" → %1").arg(session.sshHostName());
    return QStringLiteral("%1@%2:%3%4").arg(session.sshUserName(), destination).arg(session.sshPort()).arg(resolved);
}

QVariantMap reviewLayout(const QByteArray &bytes, const QString &name, TerminalPresets *presets)
{
    const auto failure = [] {
        return QVariantMap{{QStringLiteral("valid"), false}};
    };
    const auto layout = QJsonDocument::fromJson(bytes).object();
    const auto entries = layout.value(QStringLiteral("tabs")).toArray();
    const int version = layout.value(QStringLiteral("version")).toInt();
    if (bytes.isEmpty() || (version < 1 || version > 4) || entries.isEmpty()
        || entries.size() > MaxLayoutTabs || (!name.isEmpty() && layout.value(QStringLiteral("name")).toString() != name)) {
        return failure();
    }

    int remaining = MaxLayoutPanes;
    int tabNumber = 0;
    bool needsReplacement = false;
    int muxAttachments = 0;
    QVariantList rows;
    for (const auto &value : entries) {
        ++tabNumber;
        const auto entry = value.toObject();
        QList<QJsonObject> leaves;
        if ((version >= 2 && !entry.value(QStringLiteral("stacked")).isBool())
            || (version >= 3 && (!entry.value(QStringLiteral("floatingPanes")).isArray()
                || !entry.value(QStringLiteral("floatingPanesVisible")).isBool()))
            || !decodePane(entry.value(QStringLiteral("tree")).toObject(), leaves, 0, remaining)) {
            return failure();
        }
        if (version >= 3) {
            QSet<int> floatingIndices;
            QHash<QString, int> stackMembers;
            QHash<QString, QRectF> stackGeometry;
            for (const auto &floatingValue : entry.value(QStringLiteral("floatingPanes")).toArray()) {
                const auto floating = floatingValue.toObject();
                const auto paneValue = floating.value(QStringLiteral("pane"));
                const double paneIndex = paneValue.toDouble(std::numeric_limits<double>::quiet_NaN());
                const double x = floating.value(QStringLiteral("x")).toDouble(std::numeric_limits<double>::quiet_NaN());
                const double y = floating.value(QStringLiteral("y")).toDouble(std::numeric_limits<double>::quiet_NaN());
                const double width = floating.value(QStringLiteral("width")).toDouble(std::numeric_limits<double>::quiet_NaN());
                const double height = floating.value(QStringLiteral("height")).toDouble(std::numeric_limits<double>::quiet_NaN());
                const auto stack = floating.value(QStringLiteral("stack")).toString();
                if (!paneValue.isDouble() || !std::isfinite(paneIndex) || std::floor(paneIndex) != paneIndex
                    || paneIndex < 0 || paneIndex >= leaves.size() || floatingIndices.contains(static_cast<int>(paneIndex))
                    || !floating.value(QStringLiteral("pinned")).isBool() || !std::isfinite(x) || !std::isfinite(y)
                    || !std::isfinite(width) || !std::isfinite(height) || width < 0.2 || height < 0.2
                    || x < 0 || y < 0 || x + width > 1 || y + height > 1
                    || (version >= 4 && !floating.value(QStringLiteral("stack")).isString())
                    || (!stack.isEmpty() && QUuid(stack).isNull())
                    || (!stack.isEmpty() && stackGeometry.contains(stack)
                        && stackGeometry.value(stack) != QRectF{x, y, width, height})) return failure();
                if (!stack.isEmpty()) {
                    ++stackMembers[stack];
                    stackGeometry.insert(stack, QRectF{x, y, width, height});
                }
                floatingIndices.insert(static_cast<int>(paneIndex));
            }
            if (floatingIndices.size() >= leaves.size()
                || std::ranges::any_of(stackMembers, [](int count) { return count < 2; })) return failure();
        }
        int paneNumber = 0;
        for (const auto &leaf : leaves) {
            ++paneNumber;
            const auto directory = leaf.value(QStringLiteral("directory")).toString();
            const auto preset = layoutPreset(leaf, presets);
            const auto context = leaf.value(QStringLiteral("context")).toString();
            const bool tmuxAttach = context == QLatin1String("tmux");
            const bool zellijAttach = context == QLatin1String("zellij");
            const bool muxAttach = tmuxAttach || zellijAttach;
            const auto muxSession = leaf.value(QStringLiteral("muxSession")).toString();
            if ((tmuxAttach && WorkflowStore::muxCommand(muxSession, false).isEmpty())
                || (zellijAttach && WorkflowStore::zellijCommand(muxSession).isEmpty())) return failure();
            muxAttachments += muxAttach ? 1 : 0;
            QStringList issues;
            if (!muxAttach && !validDirectory(directory)) {
                issues.append(i18nc("@info", "Missing directory: use Home"));
            }
            if (!preset) {
                issues.append(i18nc("@info", "Missing preset: use default preset"));
            }
            if (context == QLatin1String("ssh") || context == QLatin1String("container")) {
                issues.append(i18nc("@info", "Former remote or container pane: open local shell"));
            }
            needsReplacement |= !issues.isEmpty();
            const auto title = i18nc("@info", "Tab %1, pane %2", tabNumber, paneNumber);
            const auto description = tmuxAttach
                ? i18nc("@info", "Attach tmux session %1 · %2", muxSession, preset ? preset->name : leaf.value(QStringLiteral("preset")).toString())
                : zellijAttach
                ? i18nc("@info", "Attach or resurrect Zellij session %1 · %2", muxSession, preset ? preset->name : leaf.value(QStringLiteral("preset")).toString())
                : i18nc("@info", "%1 · %2", directory, preset ? preset->name : leaf.value(QStringLiteral("preset")).toString());
            const QString key = QString::number(tabNumber) + QLatin1Char(':') + QString::number(paneNumber);
            rows.append(QVariantMap{{QStringLiteral("key"), key}, {QStringLiteral("directory"), directory},
                                    {QStringLiteral("presetId"), preset ? preset->id : leaf.value(QStringLiteral("presetId")).toString()},
                                    {QStringLiteral("context"), context},
                                    {QStringLiteral("title"), title},
                                    {QStringLiteral("description"), description},
                                    {QStringLiteral("issue"), issues.join(QStringLiteral(" · "))}});
        }
    }
    return {{QStringLiteral("valid"), true}, {QStringLiteral("revision"), revisionOf(bytes)}, {QStringLiteral("needsReplacement"), needsReplacement},
            {QStringLiteral("muxAttachments"), muxAttachments},
            {QStringLiteral("panes"), rows}, {QStringLiteral("tabs"), entries.size()}};
}

// Portable documents carry only layout data, never commands or environment.
std::optional<QJsonObject> portablePane(const QJsonObject &node, int depth, int &remaining)
{
    if (node.isEmpty() || depth > MaxLayoutDepth) return std::nullopt;
    const auto bounded = [&](const QString &key, qsizetype max) {
        const auto value = node.value(key);
        return (value.isUndefined() || value.isString()) && value.toString().size() <= max && WorkflowStore::validText(value.toString());
    };
    if (node.value(QStringLiteral("directory")).isString() && node.value(QStringLiteral("preset")).isString()) {
        if (remaining-- <= 0 || node.contains(QStringLiteral("first")) || node.contains(QStringLiteral("second"))
            || !bounded(QStringLiteral("directory"), 4096) || !bounded(QStringLiteral("preset"), 256)
            || !bounded(QStringLiteral("presetId"), 128) || !bounded(QStringLiteral("title"), 128)
            || !bounded(QStringLiteral("context"), 16)) return std::nullopt;
        const auto context = node.value(QStringLiteral("context")).toString();
        if (!context.isEmpty() && context != QLatin1String("local") && context != QLatin1String("ssh") && context != QLatin1String("container")) return std::nullopt;
        const auto readOnly = node.value(QStringLiteral("readOnly"));
        if (!readOnly.isUndefined() && !readOnly.isBool()) return std::nullopt;
        return QJsonObject{{QStringLiteral("directory"), node.value(QStringLiteral("directory"))}, {QStringLiteral("preset"), node.value(QStringLiteral("preset"))},
            {QStringLiteral("presetId"), node.value(QStringLiteral("presetId")).toString()}, {QStringLiteral("title"), node.value(QStringLiteral("title")).toString()},
            {QStringLiteral("context"), context}, {QStringLiteral("readOnly"), readOnly.toBool()}};
    }
    const auto orientation = node.value(QStringLiteral("orientation")).toString();
    const double ratio = node.value(QStringLiteral("ratio")).toDouble(0.5);
    if ((orientation != QLatin1String("horizontal") && orientation != QLatin1String("vertical"))
        || !std::isfinite(ratio) || ratio <= 0 || ratio >= 1) return std::nullopt;
    const auto first = portablePane(node.value(QStringLiteral("first")).toObject(), depth + 1, remaining);
    const auto second = portablePane(node.value(QStringLiteral("second")).toObject(), depth + 1, remaining);
    if (!first || !second) return std::nullopt;
    return QJsonObject{{QStringLiteral("first"), *first}, {QStringLiteral("second"), *second},
        {QStringLiteral("orientation"), orientation}, {QStringLiteral("ratio"), ratio}};
}

std::optional<QJsonObject> portableLayout(const QByteArray &bytes, const QString &name)
{
    const auto layout = QJsonDocument::fromJson(bytes).object();
    const auto tabs = layout.value(QStringLiteral("tabs")).toArray();
    const int version = layout.value(QStringLiteral("version")).toInt();
    if (bytes.isEmpty() || bytes.size() > MaxLayoutBytes || (version < 1 || version > 4)
        || tabs.isEmpty() || tabs.size() > MaxLayoutTabs || (!name.isEmpty() && !WorkflowStore::validName(name))) return std::nullopt;
    QJsonArray sanitized;
    int remaining = MaxLayoutPanes;
    for (const auto &item : tabs) {
        const auto entry = item.toObject();
        const auto title = entry.value(QStringLiteral("title")).toString();
        if (title.size() > 128 || !WorkflowStore::validText(title)) return std::nullopt;
        if (version >= 2 && !entry.value(QStringLiteral("stacked")).isBool()) return std::nullopt;
        if (version >= 3 && (!entry.value(QStringLiteral("floatingPanes")).isArray()
            || !entry.value(QStringLiteral("floatingPanesVisible")).isBool())) return std::nullopt;
        const int before = remaining;
        const auto tree = portablePane(entry.value(QStringLiteral("tree")).toObject(), 0, remaining);
        if (!tree) return std::nullopt;
        const int count = before - remaining;
        if (count <= 0) return std::nullopt;
        const int active = qBound(0, entry.value(QStringLiteral("active")).toInt(), count - 1);
        const auto group = entry.value(QStringLiteral("group")).toString();
        if (group.size() > 48 || (!group.isEmpty() && !WorkflowStore::validName(group))
            || (!entry.value(QStringLiteral("pinned")).isUndefined() && !entry.value(QStringLiteral("pinned")).isBool())) return std::nullopt;
        QJsonObject clean{{QStringLiteral("title"), title}, {QStringLiteral("active"), active}, {QStringLiteral("tree"), *tree},
            {QStringLiteral("group"), group}, {QStringLiteral("pinned"), entry.value(QStringLiteral("pinned")).toBool()}};
        if (version >= 2) clean.insert(QStringLiteral("stacked"), entry.value(QStringLiteral("stacked")));
        if (version >= 3) {
            QJsonArray floatingPanes;
            QSet<int> floatingIndices;
            QHash<QString, int> stackMembers;
            QHash<QString, QRectF> stackGeometry;
            for (const auto &floatingValue : entry.value(QStringLiteral("floatingPanes")).toArray()) {
                const auto floating = floatingValue.toObject();
                const auto paneValue = floating.value(QStringLiteral("pane"));
                const double paneIndex = paneValue.toDouble(std::numeric_limits<double>::quiet_NaN());
                const double x = floating.value(QStringLiteral("x")).toDouble(std::numeric_limits<double>::quiet_NaN());
                const double y = floating.value(QStringLiteral("y")).toDouble(std::numeric_limits<double>::quiet_NaN());
                const double width = floating.value(QStringLiteral("width")).toDouble(std::numeric_limits<double>::quiet_NaN());
                const double height = floating.value(QStringLiteral("height")).toDouble(std::numeric_limits<double>::quiet_NaN());
                const auto stack = floating.value(QStringLiteral("stack")).toString();
                if (!paneValue.isDouble() || !std::isfinite(paneIndex) || std::floor(paneIndex) != paneIndex
                    || paneIndex < 0 || paneIndex >= count || floatingIndices.contains(static_cast<int>(paneIndex))
                    || !floating.value(QStringLiteral("pinned")).isBool() || !std::isfinite(x) || !std::isfinite(y)
                    || !std::isfinite(width) || !std::isfinite(height) || width < 0.2 || height < 0.2
                    || x < 0 || y < 0 || x + width > 1 || y + height > 1
                    || (version >= 4 && !floating.value(QStringLiteral("stack")).isString())
                    || (!stack.isEmpty() && QUuid(stack).isNull())
                    || (!stack.isEmpty() && stackGeometry.contains(stack)
                        && stackGeometry.value(stack) != QRectF{x, y, width, height})) return std::nullopt;
                if (!stack.isEmpty()) {
                    ++stackMembers[stack];
                    stackGeometry.insert(stack, QRectF{x, y, width, height});
                }
                floatingIndices.insert(static_cast<int>(paneIndex));
                floatingPanes.append(floating);
            }
            if (floatingIndices.size() >= count
                || std::ranges::any_of(stackMembers, [](int memberCount) { return memberCount < 2; })) return std::nullopt;
            clean.insert(QStringLiteral("floatingPanes"), floatingPanes);
            clean.insert(QStringLiteral("floatingPanesVisible"), entry.value(QStringLiteral("floatingPanesVisible")));
        }
        sanitized.append(clean);
    }
    return QJsonObject{{QStringLiteral("version"), version}, {QStringLiteral("name"), name},
        {QStringLiteral("active"), qBound(0, layout.value(QStringLiteral("active")).toInt(), static_cast<int>(tabs.size()) - 1)},
        {QStringLiteral("tabs"), sanitized}};
}

QString externalLayoutPath(const QUrl &url)
{
    if (!url.isLocalFile() || !url.host().isEmpty()) return {};
    const QFileInfo file(url.toLocalFile());
    if (!file.isAbsolute() || file.isSymLink()) return {};
    const QString parent = QFileInfo(file.absolutePath()).canonicalFilePath();
    const QString data = QFileInfo(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)).canonicalFilePath();
    if (parent.isEmpty() || (!data.isEmpty() && (parent == data || parent.startsWith(data + QLatin1Char('/'))))) return {};
    return QDir(parent).filePath(file.fileName());
}

QByteArray readPortableLayout(const QUrl &url)
{
    const auto path = externalLayoutPath(url);
    const QFileInfo info(path);
    QFile file(path);
    if (path.isEmpty() || !info.isFile() || info.isSymLink() || info.size() > MaxLayoutBytes || !file.open(QIODevice::ReadOnly)) return {};
    const auto bytes = file.read(MaxLayoutBytes + 1);
    return bytes.size() <= MaxLayoutBytes && file.error() == QFileDevice::NoError ? bytes : QByteArray{};
}

QString workspaceImportRevision(const QByteArray &source, const QString &name)
{
    const auto bytes = QJsonDocument(QJsonArray{revisionOf(source), name, revisionOf(readLayout(name)), QFileInfo::exists(layoutPath(name))}).toJson(QJsonDocument::Compact);
    return revisionOf(bytes);
}

bool writeLayoutFile(const QString &path, const QByteArray &bytes)
{
    if (path.isEmpty() || bytes.isEmpty() || bytes.size() > MaxLayoutBytes || QFileInfo(path).isSymLink()
        || (QFileInfo::exists(path) && !QFileInfo(path).isFile())) return false;
    QSaveFile file(path);
    file.setDirectWriteFallback(false);
    return file.open(QIODevice::WriteOnly) && file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner)
        && file.write(bytes) == bytes.size() && file.commit();
}

struct WorkspacePlan {
    QByteArray bytes;
    QVariantMap review;
};

std::optional<QJsonObject> choosePane(QJsonObject tree, int tab, int &pane, int &kept, int oldActive, int &newActive,
                                     QHash<int, int> &paneIndexRemap, QHash<QString, QVariantMap> &choices, TerminalPresets *presets)
{
    if (tree.value(QStringLiteral("directory")).isString() && tree.value(QStringLiteral("preset")).isString()) {
        const int oldIndex = pane++;
        const QString key = QString::number(tab) + QLatin1Char(':') + QString::number(pane);
        const auto choice = choices.take(key);
        if (choice.value(QStringLiteral("skip")).toBool()) return QJsonObject{};
        const auto directory = choice.value(QStringLiteral("directory")).toString();
        if (!directory.isEmpty()) {
            if (directory.size() > 4096 || !WorkflowStore::validText(directory) || !validDirectory(directory)) return std::nullopt;
            tree.insert(QStringLiteral("directory"), directory);
        }
        const auto presetId = choice.value(QStringLiteral("presetId")).toString();
        if (!presetId.isEmpty()) {
            const auto preset = presets->presetById(presetId);
            if (!preset) return std::nullopt;
            tree.insert(QStringLiteral("presetId"), preset->id);
            tree.insert(QStringLiteral("preset"), preset->name);
        }
        const auto muxSession = choice.value(QStringLiteral("muxSession")).toString();
        if (!muxSession.isEmpty()) {
            const auto muxProvider = choice.value(QStringLiteral("muxProvider")).toString().isEmpty()
                ? QStringLiteral("tmux") : choice.value(QStringLiteral("muxProvider")).toString();
            if ((muxProvider == QLatin1String("tmux") && WorkflowStore::muxCommand(muxSession, false).isEmpty())
                || (muxProvider == QLatin1String("zellij") && WorkflowStore::zellijCommand(muxSession).isEmpty())
                || (muxProvider != QLatin1String("tmux") && muxProvider != QLatin1String("zellij"))) return std::nullopt;
            tree.insert(QStringLiteral("context"), muxProvider);
            tree.insert(QStringLiteral("muxSession"), muxSession);
        } else {
            tree.remove(QStringLiteral("muxSession"));
            const auto context = tree.value(QStringLiteral("context")).toString();
            if (context == QLatin1String("tmux") || context == QLatin1String("zellij")) tree.insert(QStringLiteral("context"), QStringLiteral("local"));
        }
        if (oldIndex == oldActive) newActive = kept;
        paneIndexRemap.insert(oldIndex, kept);
        ++kept;
        return tree;
    }
    const auto first = choosePane(tree.value(QStringLiteral("first")).toObject(), tab, pane, kept, oldActive, newActive,
                                  paneIndexRemap, choices, presets);
    const auto second = choosePane(tree.value(QStringLiteral("second")).toObject(), tab, pane, kept, oldActive, newActive,
                                   paneIndexRemap, choices, presets);
    if (!first || !second) return std::nullopt;
    if (first->isEmpty()) return second;
    if (second->isEmpty()) return first;
    tree.insert(QStringLiteral("first"), *first);
    tree.insert(QStringLiteral("second"), *second);
    return tree;
}

std::optional<WorkspacePlan> prepareWorkspacePlan(const QByteArray &source, const QString &name, const QVariantList &requested, TerminalPresets *presets)
{
    const auto layout = portableLayout(source, name);
    if (!layout || requested.size() > MaxLayoutPanes) return std::nullopt;
    QHash<QString, QVariantMap> choices;
    for (const auto &entry : requested) {
        const auto choice = entry.toMap();
        const auto key = choice.value(QStringLiteral("key")).toString();
        if (key.isEmpty() || choices.contains(key)) return std::nullopt;
        choices.insert(key, choice);
    }
    QJsonArray tabs;
    const auto initial = layout->value(QStringLiteral("tabs")).toArray();
    const int oldActive = layout->value(QStringLiteral("active")).toInt();
    int newActive = -1;
    int tabNumber = 0;
    for (const auto &entry : initial) {
        auto tab = entry.toObject();
        int pane = 0;
        int kept = 0;
        int newPane = -1;
        QHash<int, int> paneIndexRemap;
        const auto tree = choosePane(tab.value(QStringLiteral("tree")).toObject(), ++tabNumber, pane, kept,
                                     tab.value(QStringLiteral("active")).toInt(), newPane, paneIndexRemap, choices, presets);
        if (!tree) return std::nullopt;
        if (tree->isEmpty()) continue;
        if (tabNumber - 1 == oldActive) newActive = static_cast<int>(tabs.size());
        tab.insert(QStringLiteral("tree"), *tree);
        tab.insert(QStringLiteral("active"), qBound(0, newPane >= 0 ? newPane : tab.value(QStringLiteral("active")).toInt(), kept - 1));
        if (layout->value(QStringLiteral("version")).toInt() >= 3) {
            QJsonArray floatingPanes;
            QHash<QString, int> stackMembers;
            for (const auto &floatingValue : tab.value(QStringLiteral("floatingPanes")).toArray()) {
                auto floating = floatingValue.toObject();
                const int originalIndex = floating.value(QStringLiteral("pane")).toInt(-1);
                if (!paneIndexRemap.contains(originalIndex)) continue;
                floating.insert(QStringLiteral("pane"), paneIndexRemap.value(originalIndex));
                const auto stack = floating.value(QStringLiteral("stack")).toString();
                if (!stack.isEmpty()) ++stackMembers[stack];
                floatingPanes.append(floating);
            }
            for (qsizetype index = 0; index < floatingPanes.size(); ++index) {
                auto floating = floatingPanes.at(index).toObject();
                const auto stack = floating.value(QStringLiteral("stack")).toString();
                if (!stack.isEmpty() && stackMembers.value(stack) < 2) {
                    if (layout->value(QStringLiteral("version")).toInt() >= 4) floating.insert(QStringLiteral("stack"), QString{});
                    else floating.remove(QStringLiteral("stack"));
                }
                floatingPanes[index] = floating;
            }
            tab.insert(QStringLiteral("floatingPanes"), floatingPanes);
        }
        tabs.append(tab);
    }
    if (tabs.isEmpty() || !choices.isEmpty()) return std::nullopt;
    const auto bytes = QJsonDocument(QJsonObject{{QStringLiteral("version"), layout->value(QStringLiteral("version"))}, {QStringLiteral("name"), name},
        {QStringLiteral("active"), qBound(0, newActive >= 0 ? newActive : oldActive, static_cast<int>(tabs.size()) - 1)},
        {QStringLiteral("tabs"), tabs}}).toJson(QJsonDocument::Compact);
    auto review = reviewLayout(bytes, name, presets);
    if (!review.value(QStringLiteral("valid")).toBool() || bytes.size() > MaxLayoutBytes) return std::nullopt;
    // Include current resolution issues in the reviewed plan signature.
    const auto planRevision = revisionOf(QJsonDocument::fromVariant(review).toJson(QJsonDocument::Compact));
    review.insert(QStringLiteral("planRevision"), planRevision);
    return WorkspacePlan{bytes, review};
}

int rightLeafOffset(const QJsonObject &node)
{
    if (node.value(QStringLiteral("directory")).isString() && node.value(QStringLiteral("preset")).isString()) {
        return 1;
    }
    return rightLeafOffset(node.value(QStringLiteral("first")).toObject()) + rightLeafOffset(node.value(QStringLiteral("second")).toObject());
}

bool restorePane(TerminalTab &tab,
                 const QJsonObject &node,
                 const QList<TerminalSession *> &handles,
                 std::vector<std::unique_ptr<TerminalSession>> &sessions,
                 int first)
{
    if (node.value(QStringLiteral("directory")).isString() && node.value(QStringLiteral("preset")).isString()) {
        return true;
    }
    const auto left = node.value(QStringLiteral("first")).toObject();
    const auto right = node.value(QStringLiteral("second")).toObject();
    const int second = first + rightLeafOffset(left);
    const auto side = node.value(QStringLiteral("orientation")).toString() == QLatin1String("horizontal") ? Qt::RightEdge : Qt::BottomEdge;
    if (!tab.splitPane(handles.at(first), handles.at(second), side)) {
        return false;
    }
    sessions.at(second).release();
    tab.paneForSession(handles.at(second))->parentNode()->setRatio(node.value(QStringLiteral("ratio")).toDouble(0.5));
    return restorePane(tab, left, handles, sessions, first) && restorePane(tab, right, handles, sessions, second);
}

std::unique_ptr<TerminalSession> makeSession(TerminalSettings *settings,
                                             TerminalPresets *presets,
                                             const LaunchRequest &request,
                                             const QString &presetName,
                                             ContainerRegistry *containers,
                                             const QString &inheritedContainer = {},
                                             bool hold = false,
                                             bool sshReconnect = false,
                                             std::optional<bool> suppressApplicationTitle = {})
{
    auto session = std::make_unique<TerminalSession>(settings, presets);

    if (!session->setCurrentPreset(presetName.isEmpty() ? presets->defaultPresetName() : presetName)) {
        return {};
    }
    session->setSuppressApplicationTitleOverride(suppressApplicationTitle);

    // Capture the launch before observers can change presets or move the session.
    const auto launchSettings = session->launchSettings();
    LaunchRequest effective = request;
    // Explicit commands (including fresh shells during layout restore) bypass preset launch contexts.
    if (!effective.command || effective.container.has_value()) {
        const auto container = effective.container.value_or(launchSettings.inheritContainerContext && !inheritedContainer.isEmpty() ? inheritedContainer
                                                                                                                                    : launchSettings.container);
        if (!container.isEmpty()) {
            const auto entry = containers->entryCommandForId(container);
            if (entry.isEmpty()) {
                return {};
            }
            effective.command = entry;
            session->setLaunchContainerId(container);
        }
    }
    TerminalLaunch launch{resolveLaunch(launchSettings, effective)};
    launch.environmentChanges.insert(QStringLiteral("KWI_SESSION_ID"), session->id().toString(QUuid::WithoutBraces));

    // Keep the atlas size set in main() from terminal sessions, unless a preset sets its own.
    for (const auto &name : {QStringLiteral("QSG_ATLAS_WIDTH"), QStringLiteral("QSG_ATLAS_HEIGHT")}) {
        if (!launch.environmentChanges.contains(name)) {
            launch.environmentChanges.insert(name, std::nullopt);
        }
    }

    session->setHoldOpen(hold);
    if(sshReconnect)session->setSshReconnect(launch);
    QTimer::singleShot(0, session.get(), [target = session.get(), launch] {
        target->start(launch);
    });

    return session;
}
}

TabModel::TabModel(TerminalSettings *settings, TerminalPresets *presets, QObject *parent)
    : QAbstractListModel{parent}
    , m_settings{settings}
    , m_presets{presets}
    , m_containers{new ContainerRegistry(this)}
{
    connect(m_containers, &ContainerRegistry::containersChanged, this, &TabModel::availableContainersChanged);
    connect(this, &TabModel::currentSessionChanged, this, &TabModel::clearVisibleUnreadOutput);
    m_recoveryTimer.setSingleShot(true);
    m_recoveryTimer.setInterval(1500);
    connect(&m_recoveryTimer, &QTimer::timeout, this, &TabModel::writeRecoverySnapshot);
    connect(this, &TabModel::countChanged, this, &TabModel::scheduleRecoverySnapshot);
    connect(this, &TabModel::currentIndexChanged, this, &TabModel::scheduleRecoverySnapshot);
    connect(this, &TabModel::currentSessionChanged, this, &TabModel::scheduleRecoverySnapshot);
}

TabModel::~TabModel()
{
    m_recoveryTimer.stop();
    removeRecoverySnapshot();
}

void TabModel::scheduleRecoverySnapshot()
{
    if (m_tabs.isEmpty() || hasPrivatePanes()) {
        m_recoveryTimer.stop();
        removeRecoverySnapshot();
        return;
    }
    if (!m_recoveryTimer.isActive()) m_recoveryTimer.start();
}

void TabModel::removeRecoverySnapshot()
{
    // The lock stays held while the window is alive so another instance cannot
    // mistake an in-progress checkpoint for crash recovery.
    if (!m_recoveryPath.isEmpty()) QFile::remove(m_recoveryPath);
}

void TabModel::writeRecoverySnapshot()
{
    if (m_tabs.isEmpty() || hasPrivatePanes()) {
        removeRecoverySnapshot();
        return;
    }
    m_recoveryTimer.start(5000);

    const auto directory = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    if (directory.isEmpty() || !QDir().mkpath(directory)) return;

    if (m_recoveryPath.isEmpty()) {
        QDir dir(directory);
        const auto existing = dir.entryInfoList({QStringLiteral("workspace-recovery-*.json")}, QDir::Files | QDir::NoSymLinks, QDir::Time);
        int remaining = existing.size();
        for (auto it = existing.crbegin(); remaining >= MaxRecoverySnapshots && it != existing.crend(); ++it) {
            const auto path = it->absoluteFilePath();
            QLockFile lock(path + QStringLiteral(".lock"));
            if (!lock.tryLock(0)) continue;
            if (QFile::remove(path)) --remaining;
        }
        if (remaining >= MaxRecoverySnapshots) return;

        for (int attempt = 0; attempt < 8 && m_recoveryPath.isEmpty(); ++attempt) {
            const auto id = QUuid::createUuid().toString(QUuid::WithoutBraces);
            const auto path = recoveryPath(id);
            auto lock = std::make_unique<QLockFile>(path + QStringLiteral(".lock"));
            if (!lock->tryLock(0)) continue;
            m_recoveryPath = path;
            m_recoveryLock = std::move(lock);
        }
        if (m_recoveryPath.isEmpty()) return;
    }

    QJsonArray tabs;
    int panes = 0;
    // exportPane records only launch context and split structure. It never
    // captures commands, environment, terminal bytes, or process identifiers.
    for (const auto *tab : m_tabs) {
        const auto tree = exportPane(tab->root(), m_presets, 0, panes);
        if (tree.isEmpty()) return;
        tabs.append(QJsonObject{{QStringLiteral("title"), tab->customTitle()},
                                {QStringLiteral("group"), tab->group()},
                                {QStringLiteral("pinned"), tab->pinned()},
                                {QStringLiteral("active"), tab->sessions().indexOf(tab->currentSession())},
                                {QStringLiteral("stacked"), tab->stacked()},
                                {QStringLiteral("floatingPanes"), exportFloatingPanes(tab)},
                                {QStringLiteral("floatingPanesVisible"), tab->floatingPanesVisible()},
                                {QStringLiteral("tree"), tree}});
    }
    const auto bytes = QJsonDocument(QJsonObject{{QStringLiteral("version"), 4}, {QStringLiteral("name"), QString{}},
                                                {QStringLiteral("active"), m_currentIndex}, {QStringLiteral("tabs"), tabs}})
                           .toJson(QJsonDocument::Compact);
    if (bytes.size() > MaxLayoutBytes || !writeLayoutFile(m_recoveryPath, bytes)) return;
}

QString TabModel::refreshRecoverySnapshot()
{
    writeRecoverySnapshot();
    if (m_recoveryPath.isEmpty()) return {};
    const auto base = QFileInfo(m_recoveryPath).completeBaseName();
    const auto prefix = QStringLiteral("workspace-recovery-");
    if (!base.startsWith(prefix)) return {};
    const auto id = base.mid(prefix.size());
    return readRecoveryFile(id).isEmpty() ? QString{} : id;
}

bool TabModel::removeRecoverySnapshotById(const QString &id)
{
    const auto path = recoveryPath(id);
    if (path.isEmpty() || QFileInfo(path).isSymLink()) return false;
    QLockFile lock(path + QStringLiteral(".lock"));
    return lock.tryLock(0) && !readRecoveryFile(id).isEmpty() && QFile::remove(path);
}

QByteArray TabModel::readWorkspaceSource(const QString &name) const
{
    const auto id = recoveryId(name);
    if (id.isEmpty()) return readLayout(name);
    const auto path = recoveryPath(id);
    if (path.isEmpty()) return {};
    QLockFile lock(path + QStringLiteral(".lock"));
    return lock.tryLock(0) ? readRecoveryFile(id) : QByteArray{};
}

int TabModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : count();
}

int TabModel::count() const
{
    return m_tabs.size();
}

bool TabModel::desktopWallpaperRequired() const
{
    return std::ranges::any_of(m_tabs, [](const TerminalTab *tab) {
        return std::ranges::any_of(tab->sessions(), [](const TerminalSession *session) {
            return session->presetBackgroundImageUsesDesktopWallpaper() || session->presetUnfocusedBackgroundImageUsesDesktopWallpaper();
        });
    });
}

QVariant TabModel::data(const QModelIndex &index, int role) const
{
    auto *tab = index.isValid() ? tabAt(index.row()) : nullptr;

    if (!tab || role != TabRole) {
        return {};
    }

    return QVariant::fromValue(tab);
}

QHash<int, QByteArray> TabModel::roleNames() const
{
    return {{TabRole, "tab"}};
}

int TabModel::currentIndex() const
{
    return m_currentIndex;
}

void TabModel::setCurrentIndex(int index)
{
    if (index < 0 || index >= count()) {
        return;
    }

    finishHistoryTraversal();

    if (m_currentIndex == index) {
        return;
    }

    m_currentIndex = index;
    auto *tab = currentTab();
    m_activationHistory.removeOne(tab);
    m_activationHistory.prepend(tab);

    Q_EMIT currentIndexChanged();
    Q_EMIT currentSessionChanged();
}

TerminalTab *TabModel::currentTab() const
{
    return tabAt(m_currentIndex);
}

TerminalSession *TabModel::currentSession() const
{
    const auto *tab = currentTab();

    return tab ? tab->currentSession() : nullptr;
}

TerminalTab *TabModel::tabAt(int index) const
{
    return m_tabs.value(index);
}

TerminalTab *TabModel::tabForSession(TerminalSession *session) const
{
    const auto found = std::ranges::find_if(m_tabs, [session](const auto *tab) {
        return tab->paneForSession(session);
    });

    return found == m_tabs.cend() ? nullptr : *found;
}

int TabModel::indexOfTab(TerminalTab *tab) const
{
    return m_tabs.indexOf(tab);
}

int TabModel::indexOf(TerminalSession *session) const
{
    return indexOfTab(tabForSession(session));
}

void TabModel::activateSession(TerminalSession *session)
{
    if (auto *tab = tabForSession(session)) {
        tab->setCurrentSession(session);
        setCurrentIndex(indexOfTab(tab));
    }
}

QVariantList TabModel::entries() const
{
    QVariantList result;
    result.reserve(m_tabs.size());

    for (auto *tab : m_tabs) {
        result.append(QVariantMap{{QStringLiteral("label"), tab->group().isEmpty() ? tab->title() : tab->group() + QStringLiteral(" / ") + tab->title()}, {QStringLiteral("tab"), QVariant::fromValue(tab)}});
    }

    return result;
}

QVariantList TabModel::paneEntries() const
{
    QVariantList result;
    for (const auto *tab : m_tabs) {
        for (const auto *session : tab->sessions()) {
            const auto host = session->hasSshInfo() ? session->sshHostName() : session->localHostName();
            const QString label = tab->title() + QStringLiteral(" / ") + session->title();
            const QString context = host + QStringLiteral(" · ") + session->workingDirectory();
            result.append(QVariantMap{{QStringLiteral("id"), session->id().toString(QUuid::WithoutBraces)},
                                      {QStringLiteral("label"), label},
                                      {QStringLiteral("context"), context}});
        }
    }
    return result;
}

bool TabModel::activatePaneId(const QString &id)
{
    const QUuid uuid(id);
    if (uuid.isNull()) {
        return false;
    }
    for (const auto &session : sessionSnapshot()) {
        if (session && session->id() == uuid) {
            activateSession(session);
            return true;
        }
    }
    return false;
}

QVariantList TabModel::macroRecipes() const
{
    return currentSession()&&!currentSession()->privatePane()?WorkflowStore::macroRecipes():QVariantList{};
}
bool TabModel::saveMacroRecipe(const QString &name,const QVariantList &steps,const QString &revision)
{
    return currentSession()&&!currentSession()->privatePane()&&WorkflowStore::saveMacroRecipe(name,steps,revision);
}
bool TabModel::removeMacroRecipe(const QString &name,const QString &revision)
{
    return currentSession()&&!currentSession()->privatePane()&&WorkflowStore::removeMacroRecipe(name,revision);
}

QVariantList TabModel::snippets() const
{
    return WorkflowStore::entries(WorkflowStore::Kind::Snippets);
}

bool TabModel::saveSnippet(const QString &name, const QString &text, const QString &group, const QStringList &tags)
{
    return WorkflowStore::saveSnippet(name, text, group, tags);
}

bool TabModel::removeSnippet(const QString &name)
{
    return WorkflowStore::remove(WorkflowStore::Kind::Snippets, name);
}

bool TabModel::exportWorkflow(bool hosts, const QUrl &file) const
{
    return WorkflowStore::exportFile(hosts ? WorkflowStore::Kind::Hosts : WorkflowStore::Kind::Snippets, file);
}

QVariantMap TabModel::reviewWorkflowImport(bool hosts, const QUrl &file) const
{
    return WorkflowStore::reviewImport(hosts ? WorkflowStore::Kind::Hosts : WorkflowStore::Kind::Snippets, file);
}

bool TabModel::importWorkflow(bool hosts, const QUrl &file, const QString &revision, const QStringList &selected, bool replace)
{
    return WorkflowStore::importFile(hosts ? WorkflowStore::Kind::Hosts : WorkflowStore::Kind::Snippets, file, revision, selected, replace);
}

namespace {
std::optional<WorkflowStore::Kind> portableWorkflowKind(const QString &kind)
{
    using Kind = WorkflowStore::Kind;
    if (kind == QLatin1String("snippets")) return Kind::Snippets;
    if (kind == QLatin1String("hosts")) return Kind::Hosts;
    if (kind == QLatin1String("serial")) return Kind::SerialProfiles;
    if (kind == QLatin1String("watches")) return Kind::OutputWatchRecipes;
    if (kind == QLatin1String("macros")) return Kind::MacroRecipes;
    if (kind == QLatin1String("tunnels")) return Kind::TunnelRecipes;
    return {};
}
}

QVariantList TabModel::portableWorkflowEntries(const QString &kind) const
{
    const auto type = portableWorkflowKind(kind);
    return type && currentSession() && !currentSession()->privatePane()
        ? WorkflowStore::entries(*type) : QVariantList{};
}
bool TabModel::exportPortableWorkflow(const QString &kind, const QUrl &file) const
{
    const auto type = portableWorkflowKind(kind);
    return type && currentSession() && !currentSession()->privatePane() && WorkflowStore::exportFile(*type, file);
}
QVariantMap TabModel::reviewPortableWorkflow(const QString &kind, const QUrl &file) const
{
    const auto type = portableWorkflowKind(kind);
    if (type && currentSession() && !currentSession()->privatePane()) return WorkflowStore::reviewImport(*type, file);
    return {{QStringLiteral("valid"), false}, {QStringLiteral("error"), i18n("Select a normal pane and supported workflow type first.")}};
}
bool TabModel::importPortableWorkflow(const QString &kind, const QUrl &file, const QString &revision, const QStringList &selected, bool replace)
{
    const auto type = portableWorkflowKind(kind);
    return type && currentSession() && !currentSession()->privatePane()
        && WorkflowStore::importFile(*type, file, revision, selected, replace);
}

QVariantList TabModel::sshHosts() const
{
    return WorkflowStore::entries(WorkflowStore::Kind::Hosts);
}

QStringList TabModel::sshAliases() const
{
    return WorkflowStore::sshAliases();
}

bool TabModel::saveSshHost(const QString &name, const QString &destination, const QString &group, const QStringList &tags,
                           const QString &identityFile, const QString &certificateFile, const QString &identityAgent, int port,
                           bool replaceExisting)
{
    return WorkflowStore::saveHost(name, destination, group, tags, identityFile, certificateFile, identityAgent, port, replaceExisting);
}

bool TabModel::removeSshHost(const QString &name)
{
    return WorkflowStore::remove(WorkflowStore::Kind::Hosts, name);
}

QVariantList TabModel::sshHostGroups() const { return WorkflowStore::hostGroups(); }

QVariantMap TabModel::sshHostGroupSettings(const QString &group) const { return WorkflowStore::hostGroupSettings(group); }

bool TabModel::saveSshHostGroup(const QString &group, const QString &user, int port, const QString &jumpHost)
{
    return WorkflowStore::saveHostGroup(group, user, port, jumpHost);
}

bool TabModel::connectSavedSshHost(const QString &name, bool reconnect)
{
    const auto args = WorkflowStore::savedSshCommand(name, reconnect);
    if (args.isEmpty()) return false;
    const auto executable = QStandardPaths::findExecutable(args.first());
    if (executable.isEmpty()) return false;
    auto command = args;
    command[0] = executable;
    return launchTab({.command=command,.directory=QDir::homePath(),.container=QString{}},
        TerminalPresets::builtinPresetName(),true,i18nc("@title","SSH: %1",name),reconnect);
}

bool TabModel::connectSavedRemoteHost(const QString &name, const QString &mode, int localPort,
                                      const QString &targetHost, int targetPort)
{
    const auto args = WorkflowStore::savedRemoteCommand(name, mode, localPort, targetHost, targetPort);
    if (args.isEmpty()) return false;
    const QString title = mode == QLatin1String("sftp") ? i18nc("@title", "SFTP: %1", name)
        : mode == QLatin1String("mosh") ? i18nc("@title", "Mosh: %1", name)
        : mode == QLatin1String("forward") ? i18nc("@title", "SSH local tunnel: %1", name)
        : i18nc("@title", "SSH SOCKS proxy: %1", name);
    return launchProvider(args, title);
}

QVariantList TabModel::defaultKnownHostFiles() const
{
    return WorkflowStore::defaultKnownHostFiles();
}

QVariantMap TabModel::inspectKnownHost(const QString &destination, int port, const QString &knownHostsFile,
                                       const QString &hostKeyAlias) const
{
    return WorkflowStore::knownHostKeyReview(destination, port, knownHostsFile, hostKeyAlias);
}

bool TabModel::removeKnownHost(const QString &destination, int port, const QString &revision, bool confirmed,
                               const QString &knownHostsFile, const QString &hostKeyAlias)
{
    return WorkflowStore::removeKnownHostKeys(destination, port, revision, confirmed, knownHostsFile, hostKeyAlias);
}

bool TabModel::launchReviewedProvider(const QStringList &args,const QString &title) { return launchProvider(args,title); }

bool TabModel::launchProvider(QStringList command, const QString &title)
{
    if (command.isEmpty()) {
        return false;
    }
    const auto executable = QStandardPaths::findExecutable(command.constFirst());
    if (executable.isEmpty()) {
        return false;
    }
    command[0] = executable;
    // The installed provider owns transport and authentication. Commands and
    // arguments are separate, and no shell expands the user-supplied operand.
    return launchTab({.command = command, .directory = QDir::homePath(), .container = QString{}}, {}, true, title);
}

bool TabModel::openAgentAction(const QString &mode, const QUrl &file, int lifetime, bool confirmEach, bool confirmed)
{
    auto command = SshAgent::command(mode, file, lifetime, confirmEach, confirmed);
    if (command.isEmpty()) return false;
    const auto binary = QStandardPaths::findExecutable(command.first());
    if (binary.isEmpty()) return false;
    command[0] = binary;
    // Use the app's own agent environment, not a preset that may point at a
    // different agent. Mark private before the queued process can start.
    if (!launchTab({.command = command, .directory = QDir::homePath(), .container = QString{}},
                   TerminalPresets::builtinPresetName(), true, i18nc("@title", "SSH agent action"))) return false;
    if (auto *session = currentSession()) session->setPrivatePane(true);
    return true;
}

bool TabModel::connectSsh(const QString &destination)
{
    return connectRemote(QStringLiteral("ssh"), destination, 0, {}, 0);
}

bool TabModel::connectSshWithReconnect(const QString &destination)
{
    auto args=WorkflowStore::reconnectingSshCommand(destination);
    if(args.isEmpty())return false;
    const auto executable=QStandardPaths::findExecutable(args.first());
    if(executable.isEmpty())return false;
    args[0]=executable;
    return launchTab({.command=args,.directory=QDir::homePath(),.container=QString{}},
        TerminalPresets::builtinPresetName(),true,i18nc("@title","SSH: %1",destination),true);
}
bool TabModel::remoteProviderAvailable(const QString &mode) const
{
    const auto program = WorkflowStore::remoteProgram(mode);
    return !program.isEmpty() && !QStandardPaths::findExecutable(program).isEmpty();
}

bool TabModel::connectRemote(const QString &mode, const QString &destination, int localPort, const QString &targetHost, int targetPort)
{
    return launchProvider(WorkflowStore::remoteCommand(mode, destination, localPort, targetHost, targetPort),
                          mode == QLatin1String("forward") ? i18nc("@title", "SSH local tunnel")
                          : mode == QLatin1String("socks") ? i18nc("@title", "SSH SOCKS proxy") : QString{});
}

bool TabModel::consoleProviderAvailable(const QString &mode) const
{
    const QString program = mode == QLatin1String("tmux") ? QStringLiteral("tmux")
        : mode == QLatin1String("serial") ? QStringLiteral("picocom")
        : mode == QLatin1String("telnet") ? QStringLiteral("telnet") : QString{};
    return !program.isEmpty() && !QStandardPaths::findExecutable(program).isEmpty();
}

QStringList TabModel::serialDevices() const
{
    return WorkflowStore::serialDevices();
}

QString TabModel::serialProvider() const { return WorkflowStore::serialProvider(); }

QVariantList TabModel::serialProfiles() const { return WorkflowStore::serialProfiles(); }

bool TabModel::saveSerialProfile(const QString &name, int baud, int dataBits, int stopBits,
                                 const QString &parity, const QString &flow, const QString &revision)
{
    return WorkflowStore::saveSerialProfile(name, baud, dataBits, stopBits, parity, flow, revision);
}

bool TabModel::removeSerialProfile(const QString &name, const QString &revision)
{
    return WorkflowStore::removeSerialProfile(name, revision);
}


bool TabModel::openMux(const QString &name, bool create)
{
    return launchProvider(WorkflowStore::muxCommand(name, create), i18nc("@title", "tmux: %1", name));
}

bool TabModel::openSerial(const QString &device, int baud, int dataBits, int stopBits, const QString &parity, const QString &flow)
{
    return launchProvider(WorkflowStore::serialCommand(device, baud, dataBits, stopBits, parity, flow), i18nc("@title", "Serial console"));
}

bool TabModel::openTelnet(const QString &host, int port, bool confirmed)
{
    return launchProvider(WorkflowStore::telnetCommand(host, port, confirmed), i18nc("@title", "Unencrypted Telnet console"));
}

QVariantMap TabModel::localSystemSnapshot() const
{
    const auto *session = currentSession();
    const bool local = session && !session->privatePane() && !session->hasSshInfo() && session->launchContainerId().isEmpty();
    return LocalSystem::snapshot(localBrowserStart(), local ? session->processId() : 0, local ? session->foregroundCommandId() : 0);
}

QString TabModel::localBrowserStart() const
{
    const auto *session = currentSession();
    if (session && !session->privatePane() && !session->hasSshInfo() && session->launchContainerId().isEmpty()) {
        const QFileInfo directory(session->workingDirectory());
        if (directory.isAbsolute() && directory.isDir() && directory.isReadable()) {
            return directory.absoluteFilePath();
        }
    }
    return QDir::homePath();
}

QVariantMap TabModel::localFiles(const QString &directory, bool hidden) const
{
    return LocalFiles::list(directory, hidden);
}

QVariantMap TabModel::previewLocalFile(const QString &path) const
{
    return LocalFiles::preview(path);
}

QVariantMap TabModel::saveLocalFile(const QString &path, const QString &revision, const QString &text)
{
    return LocalFiles::save(path, revision, text);
}

bool TabModel::openLocalShell(const QString &directory)
{
    const QFileInfo info(directory);
    if (!info.isAbsolute() || !info.isDir() || !info.isReadable()) {
        return false;
    }
    return launchTab({.command = QStringList{}, .directory = info.absoluteFilePath(), .container = QString{}});
}

bool TabModel::validDraft(const QString &text) const
{
    return WorkflowStore::validText(text);
}

QVariantMap TabModel::templateInfo(const QString &text) const
{
    return WorkflowStore::templateInfo(text);
}

QVariantMap TabModel::expandTemplate(const QString &text, const QStringList &values, bool rawAccepted) const
{
    return WorkflowStore::expandTemplate(text, values, rawAccepted);
}

QString TabModel::commandTimelineHook(const QString &shell) const { return CommandTimeline::setupHook(shell); }
QString TabModel::previewPaneOutput(const QString &paneId,bool confirmed)
{
    auto *session=currentSession();
    if(!confirmed||paneId.isEmpty()||paneId!=currentPaneId()||!session||session->privatePane()||session->alternateScreen())return {};
    bool complete=false;const auto sample=session->recentHistorySample(complete);
    if(!complete)return {};
    QString text=sample.right(8192);
    if(!text.isEmpty()&&text.at(0).isLowSurrogate())text.remove(0,1);
    return WorkflowStore::validText(text)?text:QString{};
}
QVariantList TabModel::terminalAdvice(const QString &reviewedText,const QString &shell) const
{
    return WorkflowStore::terminalAdvice(reviewedText,shell);
}

bool TabModel::copyDraft(const QString &text) const
{
    if (validDraft(text) && QGuiApplication::clipboard()) {
        QGuiApplication::clipboard()->setText(text);
        return true;
    }
    return false;
}

QString TabModel::currentPaneId() const
{
    const auto *session = currentSession();
    return session ? session->id().toString(QUuid::WithoutBraces) : QString{};
}

bool TabModel::pasteDraft(const QString &paneId, const QString &text)
{
    auto *session = currentSession();
    if (!session || paneId != currentPaneId() || session->state() != Session::State::Running
        || session->isReadOnly() || session->alternateScreen() || !validDraft(text) || text.isEmpty()) {
        return false;
    }
    // The draft dialog explicitly reviews all text and the pinned target.
    // No newline is appended and the existing bracketed paste path is used.
    return session->pasteApprovedText(text);
}

bool TabModel::sendReviewedInput(const QString &paneId, const QString &text)
{
    auto *session = currentSession();
    if (!session || paneId != currentPaneId() || session->state() != Session::State::Running
        || session->isReadOnly() || text.isEmpty() || text.size() > 8192 || text.contains(QChar::Null)) {
        return false;
    }
    return session->sendInput(text);
}

bool TabModel::hasPrivatePanes() const
{
    const auto sessions = sessionSnapshot();
    return std::ranges::any_of(sessions, [](const auto &entry) { return entry && entry->privatePane(); });
}

QVariantList TabModel::inputRecipients() const
{
    QVariantList result;
    for (const auto &session : sessionSnapshot()) {
        if (!session || session->privatePane()) {
            continue;
        }
        const bool eligible = acceptsGroupInput(*session);
        const bool remoteEligible = acceptsRemoteKeyboardBroadcastInput(*session);
        const QString revision = eligible ? inputRevision(*session) : remoteEligible ? remoteInputRevision(*session) : QString{};
        result.append(QVariantMap{{QStringLiteral("id"), session->id().toString(QUuid::WithoutBraces)},
                                  {QStringLiteral("label"), session->title()},
                                  {QStringLiteral("context"), remoteEligible ? remoteRecipientContext(*session) : session->workingDirectory()},
                                  {QStringLiteral("eligible"), eligible},
                                  {QStringLiteral("remote"), remoteEligible},
                                  {QStringLiteral("remoteEligible"), remoteEligible},
                                  {QStringLiteral("revision"), revision}});
    }
    return result;
}

QVariantMap TabModel::pasteToPanes(const QVariantList &recipients, const QString &text)
{
    const auto failure = [](const QString &message) {
        return QVariantMap{{QStringLiteral("accepted"), 0}, {QStringLiteral("failed"), 0}, {QStringLiteral("error"), message}};
    };
    if (recipients.isEmpty() || recipients.size() > 16 || text.isEmpty() || text.size() > 1024
        || !WorkflowStore::validText(text) || text.contains(QLatin1Char('\n')) || text.contains(QLatin1Char('\t'))) {
        return failure(i18nc("@info", "Select up to 16 eligible panes and enter a single line of text without tabs."));
    }
    const auto sessions = sessionSnapshot();
    QList<QPointer<TerminalSession>> targets;
    for (const auto &recipient : recipients) {
        const auto request = recipient.toMap();
        const QUuid id(request.value(QStringLiteral("id")).toString());
        const auto it = std::ranges::find_if(sessions, [&id](const auto &session) { return session && session->id() == id; });
        if (id.isNull() || it == sessions.cend() || !*it || targets.contains(*it) || !acceptsGroupInput(**it)
            || inputRevision(**it) != request.value(QStringLiteral("revision")).toString()) {
            return failure(i18nc("@info", "A target changed or is no longer eligible. No text was sent; refresh the recipient list."));
        }
        targets.append(*it);
    }

    // All targets have passed preflight. PTY writes are not transactional:
    // report rejections individually and never send an implicit newline.
    int accepted = 0;
    for (const auto &target : targets) {
        if (target && acceptsGroupInput(*target) && target->pasteApprovedText(text)) {
            ++accepted;
        }
    }
    return {{QStringLiteral("accepted"), accepted}, {QStringLiteral("failed"), targets.size() - accepted}, {QStringLiteral("error"), QString{}}};
}

QVariantMap TabModel::submitToPanes(const QVariantList &recipients, const QString &text)
{
    const auto result = [](int accepted, int failed, int partial, const QString &error = QString{}) {
        return QVariantMap{{QStringLiteral("accepted"), accepted}, {QStringLiteral("failed"), failed},
                           {QStringLiteral("partial"), partial}, {QStringLiteral("error"), error}};
    };
    if (recipients.isEmpty() || recipients.size() > 16 || text.isEmpty() || text.size() > 1024
        || !WorkflowStore::validText(text) || text.contains(QLatin1Char('\n')) || text.contains(QLatin1Char('\r'))
        || text.contains(QLatin1Char('\t'))) {
        return result(0, 0, 0, i18nc("@info", "Select up to 16 eligible panes and enter a single-line command without tabs."));
    }

    const auto sessions = sessionSnapshot();
    QList<QPointer<TerminalSession>> targets;
    QStringList revisions;
    for (const auto &recipient : recipients) {
        const auto request = recipient.toMap();
        const QUuid id(request.value(QStringLiteral("id")).toString());
        const auto it = std::ranges::find_if(sessions, [&id](const auto &session) { return session && session->id() == id; });
        if (id.isNull() || it == sessions.cend() || !*it || targets.contains(*it) || !acceptsGroupInput(**it)
            || inputRevision(**it) != request.value(QStringLiteral("revision")).toString()) {
            return result(0, 0, 0, i18nc("@info", "A target changed or is no longer eligible. No command was sent; refresh the recipient list."));
        }
        targets.append(*it);
        revisions.append(request.value(QStringLiteral("revision")).toString());
    }

    // Recheck the full reviewed set immediately before the first write. PTY
    // writes cannot be rolled back if a target disappears during dispatch.
    for (qsizetype i = 0; i < targets.size(); ++i) {
        const auto &target = targets.at(i);
        if (!target || !acceptsGroupInput(*target) || inputRevision(*target) != revisions.at(i)) {
            return result(0, targets.size(), 0,
                          i18nc("@info", "A target changed before dispatch. No command was sent; refresh the recipient list."));
        }
    }

    int accepted = 0;
    int failed = 0;
    int partial = 0;
    for (qsizetype i = 0; i < targets.size(); ++i) {
        const auto &target = targets.at(i);
        if (!target || !acceptsGroupInput(*target) || inputRevision(*target) != revisions.at(i)) {
            failed += targets.size() - i;
            return result(accepted, failed, partial,
                          i18nc("@info", "A target changed during dispatch. Stop and inspect every selected shell before retrying."));
        }
        if (!target->pasteApprovedText(text)) {
            ++failed;
            continue;
        }
        if (!target->sendInput(QStringLiteral("\r"))) {
            ++failed;
            ++partial;
            continue;
        }
        ++accepted;
    }
    return result(accepted, failed, partial);
}

bool TabModel::keyboardBroadcastActive() const
{
    return m_keyboardBroadcastActive;
}

bool TabModel::keyboardBroadcastPaused() const
{
    return m_keyboardBroadcastPaused;
}

QVariantMap TabModel::beginKeyboardBroadcast(const QVariantList &recipients, bool remoteConfirmed)
{
    const auto failure = [](const QString &message) {
        return QVariantMap{{QStringLiteral("ok"), false}, {QStringLiteral("error"), message}};
    };
    if (recipients.isEmpty() || recipients.size() > 16) {
        return failure(i18nc("@info", "Select between one and sixteen eligible local shells."));
    }

    const auto sessions = sessionSnapshot();
    QList<KeyboardBroadcastTarget> targets;
    QSet<TerminalSession *> unique;
    bool containsRemote = false;
    for (const auto &recipient : recipients) {
        const auto request = recipient.toMap();
        const QUuid id{request.value(QStringLiteral("id")).toString()};
        const auto it = std::ranges::find_if(sessions, [&id](const auto &session) { return session && session->id() == id; });
        const bool remote = request.value(QStringLiteral("remote")).toBool();
        const bool eligible = it != sessions.cend() && *it
            && (remote ? acceptsRemoteKeyboardBroadcastInput(**it) : acceptsGroupInput(**it));
        const QString currentRevision = eligible ? (remote ? remoteInputRevision(**it) : inputRevision(**it)) : QString{};
        if (id.isNull() || it == sessions.cend() || !*it || unique.contains(*it) || !eligible
            || currentRevision != request.value(QStringLiteral("revision")).toString()) {
            return failure(i18nc("@info", "A target changed or is no longer eligible. Review the recipients again."));
        }
        unique.insert(*it);
        targets.append({*it, currentRevision, remote});
        containsRemote = containsRemote || remote;
    }
    if (containsRemote && !remoteConfirmed) {
        return failure(i18nc("@info", "SSH recipients need a separate explicit review before broadcast can start."));
    }

    stopKeyboardBroadcast();
    m_keyboardBroadcastTargets = std::move(targets);
    m_keyboardBroadcastActive = true;
    m_keyboardBroadcastPaused = false;
    Q_EMIT keyboardBroadcastChanged();
    return {{QStringLiteral("ok"), true}, {QStringLiteral("recipients"), m_keyboardBroadcastTargets.size()}};
}

QVariantMap TabModel::sendKeyboardBroadcastKey(int key, int modifiers, const QString &text)
{
    const auto failure = [](const QString &message, int delivered = 0) {
        return QVariantMap{{QStringLiteral("ok"), false}, {QStringLiteral("delivered"), delivered}, {QStringLiteral("error"), message}};
    };
    if (!m_keyboardBroadcastActive || m_keyboardBroadcastPaused || m_keyboardBroadcastTargets.isEmpty()) {
        return failure(i18nc("@info", "Live keyboard broadcast is stopped or paused."));
    }
    if (key == Qt::Key_unknown || text.size() > 32 || text.contains(QChar::Null)) {
        return failure(i18nc("@info", "This key event cannot be broadcast."));
    }

    for (const auto &target : std::as_const(m_keyboardBroadcastTargets)) {
        if (target.session) {
            target.session->refreshProcessInfo();
        }
    }

    for (const auto &target : std::as_const(m_keyboardBroadcastTargets)) {
        const bool eligible = target.session && (target.remote ? acceptsRemoteKeyboardBroadcastInput(*target.session)
                                                               : acceptsKeyboardBroadcastInput(*target.session));
        const QString currentRevision = eligible ? (target.remote ? remoteInputRevision(*target.session) : inputRevision(*target.session)) : QString{};
        if (!eligible || currentRevision != target.revision) {
            stopKeyboardBroadcast();
            return failure(i18nc("@info", "A recipient changed or became ineligible. Broadcast stopped before sending this key."));
        }
    }

    int delivered = 0;
    for (const auto &target : std::as_const(m_keyboardBroadcastTargets)) {
        const bool eligible = target.session && (target.remote ? acceptsRemoteKeyboardBroadcastInput(*target.session)
                                                               : acceptsKeyboardBroadcastInput(*target.session));
        const QString currentRevision = eligible ? (target.remote ? remoteInputRevision(*target.session) : inputRevision(*target.session)) : QString{};
        if (!eligible || currentRevision != target.revision) {
            stopKeyboardBroadcast();
            return failure(i18nc("@info", "A recipient changed during delivery. Broadcast stopped; inspect every selected shell."), delivered);
        }

        if (!target.session->sendKeyEvent(key, modifiers, text)) {
            stopKeyboardBroadcast();
            return failure(i18nc("@info", "Input was rejected by a recipient. Broadcast stopped; inspect every selected shell."), delivered + 1);
        }
        ++delivered;
    }

    const auto qtModifiers = Qt::KeyboardModifiers(modifiers);
    const bool commandBoundary = key == Qt::Key_Return || key == Qt::Key_Enter || text.contains(QLatin1Char('\r'))
        || text.contains(QLatin1Char('\n')) || qtModifiers.testFlag(Qt::ControlModifier) || qtModifiers.testFlag(Qt::AltModifier)
        || qtModifiers.testFlag(Qt::MetaModifier);
    if (commandBoundary) {
        stopKeyboardBroadcast();
    }

    return {{QStringLiteral("ok"), true}, {QStringLiteral("delivered"), delivered}, {QStringLiteral("stoppedAfterKey"), commandBoundary},
            {QStringLiteral("error"), QString{}}};
}

bool TabModel::pauseKeyboardBroadcast()
{
    if (!m_keyboardBroadcastActive || m_keyboardBroadcastPaused) {
        return false;
    }
    m_keyboardBroadcastPaused = true;
    Q_EMIT keyboardBroadcastChanged();
    return true;
}

bool TabModel::resumeKeyboardBroadcast()
{
    if (!m_keyboardBroadcastActive || !m_keyboardBroadcastPaused) {
        return false;
    }
    for (const auto &target : std::as_const(m_keyboardBroadcastTargets)) {
        const bool eligible = target.session && (target.remote ? acceptsRemoteKeyboardBroadcastInput(*target.session)
                                                               : acceptsKeyboardBroadcastInput(*target.session));
        const QString currentRevision = eligible ? (target.remote ? remoteInputRevision(*target.session) : inputRevision(*target.session)) : QString{};
        if (!eligible || currentRevision != target.revision) {
            stopKeyboardBroadcast();
            return false;
        }
    }
    m_keyboardBroadcastPaused = false;
    Q_EMIT keyboardBroadcastChanged();
    return true;
}

bool TabModel::excludeKeyboardBroadcastPane(const QString &id)
{
    if (!m_keyboardBroadcastActive || !m_keyboardBroadcastPaused) {
        return false;
    }
    const auto removeFrom = std::remove_if(m_keyboardBroadcastTargets.begin(), m_keyboardBroadcastTargets.end(), [&id](const auto &target) {
        return target.session && target.session->id().toString(QUuid::WithoutBraces) == id;
    });
    const auto removed = m_keyboardBroadcastTargets.end() - removeFrom;
    if (removed == 0) {
        return false;
    }
    m_keyboardBroadcastTargets.erase(removeFrom, m_keyboardBroadcastTargets.end());
    if (m_keyboardBroadcastTargets.isEmpty()) {
        stopKeyboardBroadcast();
    } else {
        Q_EMIT keyboardBroadcastChanged();
    }
    return true;
}

void TabModel::stopKeyboardBroadcast()
{
    if (!m_keyboardBroadcastActive && m_keyboardBroadcastTargets.isEmpty()) {
        return;
    }
    m_keyboardBroadcastTargets.clear();
    m_keyboardBroadcastActive = false;
    m_keyboardBroadcastPaused = false;
    Q_EMIT keyboardBroadcastChanged();
}

QVariantMap TabModel::searchPaneHistory(const QString &query, bool matchCase, bool wholeWord)
{
    if (query.isEmpty() || query.size() > 256 || query.contains(QLatin1Char('\n')) || !WorkflowStore::validText(query)) {
        return {{QStringLiteral("valid"), false}};
    }
    const auto sessions = sessionSnapshot();
    const auto sensitivity = matchCase ? Qt::CaseSensitive : Qt::CaseInsensitive;
    const auto word = [](QChar ch) { return ch.isLetterOrNumber() || ch == QLatin1Char('_'); };
    QVariantList hits;
    int searched = 0;
    int excluded = 0;
    bool limited = false;
    QElapsedTimer timer;
    timer.start();
    for (const auto &session : sessions) {
        if (!session || session->privatePane() || session->alternateScreen()) {
            ++excluded;
            continue;
        }
        if (searched >= 16 || timer.elapsed() > 200) {
            limited = true;
            break;
        }
        ++searched;
        bool complete = false;
        const auto sample = session->recentHistorySample(complete);
        limited |= !complete;
        qsizetype cursor = 0;
        qsizetype first = -1;
        int count = 0;
        int checks = 0;
        while (count < 500 && checks++ < 131072) {
            const auto match = sample.indexOf(query, cursor, sensitivity);
            if (match < 0) {
                break;
            }
            const auto end = match + query.size();
            cursor = end;
            if (wholeWord && ((match > 0 && word(sample.at(match - 1))) || (end < sample.size() && word(sample.at(end))))) {
                continue;
            }
            if (first < 0) {
                first = match;
            }
            ++count;
        }
        if (count) {
            const auto begin = qMax(qsizetype(0), first - 60);
            const auto preview = sample.mid(begin, qMin(qsizetype(240), sample.size() - begin)).simplified();
            hits.append(QVariantMap{{QStringLiteral("id"), session->id().toString(QUuid::WithoutBraces)},
                                    {QStringLiteral("label"), session->title()},
                                    {QStringLiteral("preview"), preview},
                                    {QStringLiteral("count"), count}});
        }
    }
    return {{QStringLiteral("valid"), true}, {QStringLiteral("hits"), hits}, {QStringLiteral("searched"), searched},
            {QStringLiteral("excluded"), excluded}, {QStringLiteral("limited"), limited}};
}

QVariantList TabModel::availableContainers() const
{
    return m_containers->menuEntries();
}

bool TabModel::containersRefreshing() const
{
    return m_containers->refreshing();
}

void TabModel::refreshContainers()
{
    m_containers->refresh();
}

bool TabModel::newTabInContainer(const QString &type, const QString &name)
{
    const auto id = containerId(type, name);
    if (!isValidContainerId(id)) {
        return false;
    }
    const auto *current = currentSession();
    return launchTab({.contextDirectory = current ? current->workingDirectory() : QDir::currentPath(), .container = id},
                     current ? current->currentPresetName() : m_presets->defaultPresetName());
}

void TabModel::newTab()
{
    const auto *current = currentSession();
    launchTab({.contextDirectory = current ? current->workingDirectory() : QDir::currentPath()},
              current ? current->currentPresetName() : m_presets->defaultPresetName());
}

bool TabModel::newTabWithPreset(const QString &name)
{
    return launchTab({.contextDirectory = currentSession() ? currentSession()->workingDirectory() : QDir::currentPath()}, name);
}

bool TabModel::saveLayout() const
{
    return saveWorkspace({});
}

QVariantList TabModel::workspaceEntries() const
{
    QVariantList result;
    if (!readLayout({}).isEmpty()) {
        result.append(QVariantMap{{QStringLiteral("name"), QString{}}, {QStringLiteral("label"), i18nc("@item", "Last saved layout")}});
    }
    const auto directory = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    if (directory.isEmpty()) {
        return result;
    }
    const QDir dir(directory);
    const auto files = dir.entryInfoList({QStringLiteral("workspace-*.json")}, QDir::Files | QDir::NoSymLinks, QDir::Name);
    for (const auto &file : files) {
        QFile handle(file.absoluteFilePath());
        if (!handle.open(QIODevice::ReadOnly) || handle.size() > MaxLayoutBytes) {
            continue;
        }
        const auto bytes = handle.read(MaxLayoutBytes + 1);
        const auto layout = QJsonDocument::fromJson(bytes).object();
        const auto name = layout.value(QStringLiteral("name")).toString();
        if (!name.isEmpty() && WorkflowStore::validName(name) && QFileInfo(layoutPath(name)).absoluteFilePath() == file.absoluteFilePath()) {
            result.append(QVariantMap{{QStringLiteral("name"), name}, {QStringLiteral("label"), name}});
            if (result.size() >= MaxLayoutTabs) {
                break;
            }
        }
    }
    const auto snapshots = dir.entryInfoList({QStringLiteral("workspace-recovery-*.json")}, QDir::Files | QDir::NoSymLinks, QDir::Time);
    int recoveries = 0;
    for (const auto &file : snapshots) {
        const auto prefix = QStringLiteral("workspace-recovery-");
        const auto base = file.completeBaseName();
        if (!base.startsWith(prefix)) continue;
        const auto id = base.mid(prefix.size());
        const auto path = recoveryPath(id);
        QLockFile lock(path + QStringLiteral(".lock"));
        if (path.isEmpty() || !lock.tryLock(0)) continue;
        const auto bytes = readRecoveryFile(id);
        const auto review = reviewLayout(bytes, {}, m_presets);
        if (!review.value(QStringLiteral("valid")).toBool()) continue;
        const auto time = QLocale().toString(file.lastModified().toLocalTime(), QLocale::ShortFormat);
        result.append(QVariantMap{{QStringLiteral("name"), QStringLiteral("recovery:%1").arg(id)},
                                  {QStringLiteral("label"), i18nc("@item", "Recovered workspace · %1", time)},
                                  {QStringLiteral("kind"), QStringLiteral("recovery")}});
        if (++recoveries >= MaxRecoverySnapshots) break;
    }
    return result;
}

QVariantMap TabModel::reviewWorkspace(const QString &name) const
{
    const auto id = recoveryId(name);
    const auto bytes = readWorkspaceSource(name);
    return reviewLayout(bytes, id.isEmpty() ? name : QString{}, m_presets);
}

QStringList TabModel::syncableProfiles() const
{
    QStringList names;
    for(const auto &entry:m_presets->entries()){
        const auto row=entry.toMap();
        if(row.value(QStringLiteral("editable")).toBool())names.append(row.value(QStringLiteral("name")).toString());
    }
    return names;
}
QStringList TabModel::teamNames(const QString &kind) const
{
    QStringList names;
    if(kind==QLatin1String("preset")) {
        names=m_presets->names();names.removeAll(TerminalPresets::builtinPresetName());return names;
    }
    QVariantList entries;
    if(kind==QLatin1String("workspace"))entries=workspaceEntries();
    else if(kind==QLatin1String("host"))entries=sshHosts();
    else if(kind==QLatin1String("snippet"))entries=snippets();
    else return {};
    for(const auto &row:entries) {
        const auto item=row.toMap();
        if(item.value(QStringLiteral("kind")).toString()!=QLatin1String("recovery"))names.append(item.value(QStringLiteral("name")).toString());
    }
    return names;
}
QByteArray TabModel::teamDocument(const QString &kind,
                                  const QString &name,
                                  bool command,
                                  bool directory,
                                  bool container,
                                  bool appearance,
                                  bool profileKeyboardMappings) const
{
    if(kind==QLatin1String("host")||kind==QLatin1String("snippet"))
        return WorkflowStore::portableEntry(kind==QLatin1String("host")?WorkflowStore::Kind::Hosts:WorkflowStore::Kind::Snippets,name);
    if(kind==QLatin1String("preset"))return m_presets->portablePreset(name,command,directory,container,appearance,profileKeyboardMappings);
    if(kind==QLatin1String("workspace")) {
        if(!recoveryId(name).isEmpty())return {};
        const auto doc=portableLayout(readLayout(name),name);
        return doc?QJsonDocument(*doc).toJson(QJsonDocument::Compact):QByteArray{};
    }
    return {};
}
QVariantMap TabModel::teamReview(const QString &kind,const QString &name,const QByteArray &bytes) const
{
    if(!WorkflowStore::validName(name))return {{QStringLiteral("valid"),false}};
    if(kind==QLatin1String("host")||kind==QLatin1String("snippet")) {
        auto review=WorkflowStore::reviewImportBytes(kind==QLatin1String("host")?WorkflowStore::Kind::Hosts:WorkflowStore::Kind::Snippets,bytes);
        const auto entries=review.value(QStringLiteral("entries")).toList();
        if(entries.size()!=1||entries.first().toMap().value(QStringLiteral("name")).toString()!=name)return {{QStringLiteral("valid"),false}};
        review.insert(QStringLiteral("conflict"),entries.first().toMap().value(QStringLiteral("status")).toString()==QLatin1String("conflict"));
        return review;
    }
    if(kind==QLatin1String("preset")) {
        auto review=m_presets->reviewPortablePreset(bytes);
        if(review.value(QStringLiteral("name")).toString()!=name)return {{QStringLiteral("valid"),false}};
        return review;
    }
    if(kind==QLatin1String("workspace")) {
        if(!recoveryId(name).isEmpty())return {{QStringLiteral("valid"),false}};
        const auto path=layoutPath(name);
        const auto layout=portableLayout(bytes,name);
        if(path.isEmpty()||!layout||QFileInfo(path).isSymLink()||(QFileInfo::exists(path)&&readLayout(name).isEmpty()))return {{QStringLiteral("valid"),false}};
        auto review=reviewLayout(QJsonDocument(*layout).toJson(QJsonDocument::Compact),name,m_presets);
        review.insert(QStringLiteral("revision"),workspaceImportRevision(bytes,name));
        review.insert(QStringLiteral("conflict"),QFileInfo::exists(path));
        return review;
    }
    return {{QStringLiteral("valid"),false}};
}
bool TabModel::applySyncedPreset(const QString &name,const QByteArray &expected,const QByteArray &incoming)
{
    return m_presets->applySyncedPreset(name,expected,incoming);
}
bool TabModel::teamImport(const QString &kind,const QString &name,const QByteArray &bytes,const QString &revision,
                          bool replace,bool command,bool directory,bool container,bool appearance,bool profileKeyboardMappings)
{
    const auto review=teamReview(kind,name,bytes);
    if(!review.value(QStringLiteral("valid")).toBool()||revision.isEmpty()||review.value(QStringLiteral("revision")).toString()!=revision)return false;
    if(kind==QLatin1String("host")||kind==QLatin1String("snippet"))
        return WorkflowStore::importBytes(kind==QLatin1String("host")?WorkflowStore::Kind::Hosts:WorkflowStore::Kind::Snippets,bytes,revision,{name},replace);
    if(kind==QLatin1String("preset"))return m_presets->importPortablePreset(bytes,revision,name,command,directory,container,appearance,profileKeyboardMappings);
    if(kind==QLatin1String("workspace")) {
        if(!recoveryId(name).isEmpty())return false;
        const auto path=layoutPath(name);
        if(!QDir().mkpath(QFileInfo(path).absolutePath()))return false;
        QLockFile lock(path+QStringLiteral(".lock"));
        if(!lock.tryLock(0)||(QFileInfo::exists(path)&&(!replace||readLayout(name).isEmpty()))
            ||(!QFileInfo::exists(path)&&savedWorkspaceCount(workspaceEntries())>=MaxLayoutTabs)||workspaceImportRevision(bytes,name)!=revision)return false;
        const auto layout=portableLayout(bytes,name);
        return layout&&writeLayoutFile(path,QJsonDocument(*layout).toJson(QJsonDocument::Compact));
    }
    return false;
}

bool TabModel::exportWorkspace(const QString &name, const QString &revision, const QUrl &file) const
{
    const auto id = recoveryId(name);
    const auto bytes = readWorkspaceSource(name);
    const auto layout = portableLayout(bytes, id.isEmpty() ? name : QStringLiteral("Recovered workspace"));
    const auto path = externalLayoutPath(file);
    return !revision.isEmpty() && revisionOf(bytes) == revision && layout && writeLayoutFile(path, QJsonDocument(*layout).toJson(QJsonDocument::Compact));
}

QVariantMap TabModel::reviewWorkspaceImport(const QString &name, const QUrl &file) const
{
    const auto destination = layoutPath(name);
    const auto raw = readPortableLayout(file);
    const auto layout = portableLayout(raw, name);
    if (name.isEmpty() || !recoveryId(name).isEmpty() || destination.isEmpty() || !layout || QFileInfo(destination).isSymLink()
        || (QFileInfo::exists(destination) && readLayout(name).isEmpty())) {
        return {{QStringLiteral("valid"), false}};
    }
    auto review = reviewLayout(QJsonDocument(*layout).toJson(QJsonDocument::Compact), name, m_presets);
    if (review.value(QStringLiteral("valid")).toBool()) {
        review.insert(QStringLiteral("revision"), workspaceImportRevision(raw, name));
        review.insert(QStringLiteral("exists"), QFileInfo::exists(destination));
    }
    return review;
}

bool TabModel::importWorkspace(const QString &name, const QUrl &file, const QString &revision, bool replace) const
{
    const auto path = layoutPath(name);
    if (name.isEmpty() || !recoveryId(name).isEmpty() || path.isEmpty() || revision.isEmpty() || QFileInfo(path).isSymLink()
        || !QDir().mkpath(QFileInfo(path).absolutePath())) return false;
    QLockFile lock(path + QStringLiteral(".lock"));
    if (!lock.tryLock(0) || (QFileInfo::exists(path) && (!replace || readLayout(name).isEmpty()))
        || (!QFileInfo::exists(path) && savedWorkspaceCount(workspaceEntries()) >= MaxLayoutTabs)) return false;
    const auto raw = readPortableLayout(file);
    const auto layout = portableLayout(raw, name);
    if (!layout || workspaceImportRevision(raw, name) != revision) return false;
    return writeLayoutFile(path, QJsonDocument(*layout).toJson(QJsonDocument::Compact));
}

bool TabModel::removeWorkspace(const QString &name, const QString &revision) const
{
    if (name.isEmpty() || revision.isEmpty()) {
        return false;
    }
    const auto id = recoveryId(name);
    if (!id.isEmpty()) {
        const auto path = recoveryPath(id);
        if (path.isEmpty()) return false;
        QLockFile lock(path + QStringLiteral(".lock"));
        if (!lock.tryLock(0)) return false;
        const auto bytes = readRecoveryFile(id);
        return !bytes.isEmpty() && revisionOf(bytes) == revision && QFile::remove(path);
    }
    const auto path = layoutPath(name);
    if (path.isEmpty()) return false;
    QLockFile lock(path + QStringLiteral(".lock"));
    if (!lock.tryLock(0)) return false;
    const auto bytes = readLayout(name);
    return !bytes.isEmpty() && revisionOf(bytes) == revision && QFile::remove(path);
}

QByteArray TabModel::workspaceDocument(const QString &name) const
{
    if (hasPrivatePanes() || m_tabs.isEmpty() || m_tabs.size() > MaxLayoutTabs) {
        return {};
    }
    QJsonArray tabs;
    int panes = 0;
    for (const auto *tab : m_tabs) {
        const auto tree = exportPane(tab->root(), m_presets, 0, panes);
        if (tree.isEmpty()) {
            return {};
        }
        tabs.append(QJsonObject{{QStringLiteral("title"), tab->customTitle()},
                                {QStringLiteral("group"), tab->group()}, {QStringLiteral("pinned"), tab->pinned()},
                                {QStringLiteral("active"), tab->sessions().indexOf(tab->currentSession())},
                                {QStringLiteral("stacked"), tab->stacked()},
                                {QStringLiteral("floatingPanes"), exportFloatingPanes(tab)},
                                {QStringLiteral("floatingPanesVisible"), tab->floatingPanesVisible()},
                                {QStringLiteral("tree"), tree}});
    }
    return QJsonDocument(QJsonObject{{QStringLiteral("version"), 4}, {QStringLiteral("name"), name},
                                     {QStringLiteral("active"), m_currentIndex}, {QStringLiteral("tabs"), tabs}})
        .toJson(QJsonDocument::Compact);
}

QVariantMap TabModel::reviewWorkspaceDocument(const QByteArray &bytes) const
{
    return reviewLayout(bytes, {}, m_presets);
}

QByteArray TabModel::portableWorkspaceDocument(const QByteArray &bytes) const
{
    const auto layout = portableLayout(bytes, {});
    return layout ? QJsonDocument(*layout).toJson(QJsonDocument::Compact) : QByteArray{};
}

bool TabModel::restoreWorkspaceDocument(const QByteArray &bytes, const QString &revision, bool allowReplacement)
{
    const auto review = reviewWorkspaceDocument(bytes);
    if (revision.isEmpty() || revisionOf(bytes) != revision || !review.value(QStringLiteral("valid")).toBool()
        || (review.value(QStringLiteral("needsReplacement")).toBool() && !allowReplacement)) {
        return false;
    }
    return restorePreparedWorkspace(bytes, allowReplacement);
}

bool TabModel::saveWorkspace(const QString &name) const
{
    if (!recoveryId(name).isEmpty()) {
        return false;
    }
    const auto bytes = workspaceDocument(name);
    if (bytes.isEmpty()) {
        return false;
    }
    const auto path = layoutPath(name);
    if (path.isEmpty() || QFileInfo(path).isSymLink() || bytes.size() > MaxLayoutBytes
        || (!name.isEmpty() && !QFileInfo::exists(path) && savedWorkspaceCount(workspaceEntries()) >= MaxLayoutTabs)
        || !QDir().mkpath(QFileInfo(path).absolutePath())) {
        return false;
    }
    QLockFile lock(path + QStringLiteral(".lock"));
    if (!lock.tryLock(0)) return false;
    return writeLayoutFile(path, bytes);
}

bool TabModel::restoreLayout()
{
    const auto review = reviewWorkspace({});
    return restoreWorkspace({}, review.value(QStringLiteral("revision")).toString(), false);
}

QVariantList TabModel::workspacePresets() const
{
    return m_presets->entries();
}

QVariantMap TabModel::reviewWorkspacePlan(const QString &name, const QString &sourceRevision, const QVariantList &choices) const
{
    const auto id = recoveryId(name);
    const auto source = readWorkspaceSource(name);
    if (sourceRevision.isEmpty() || revisionOf(source) != sourceRevision) return {{QStringLiteral("valid"), false}};
    const auto plan = prepareWorkspacePlan(source, id.isEmpty() ? name : QString{}, choices, m_presets);
    return plan ? plan->review : QVariantMap{{QStringLiteral("valid"), false}};
}

bool TabModel::restoreWorkspacePlan(const QString &name, const QString &sourceRevision, const QString &planRevision,
                                   const QVariantList &choices, bool allowReplacement)
{
    const auto id = recoveryId(name);
    const auto path = recoveryPath(id);
    std::unique_ptr<QLockFile> recoveryLock;
    if (!id.isEmpty()) {
        recoveryLock = std::make_unique<QLockFile>(path + QStringLiteral(".lock"));
        if (!recoveryLock->tryLock(0)) return false;
    }
    const auto source = id.isEmpty() ? readLayout(name) : readRecoveryFile(id);
    if (sourceRevision.isEmpty() || revisionOf(source) != sourceRevision || planRevision.isEmpty()) return false;
    const auto plan = prepareWorkspacePlan(source, id.isEmpty() ? name : QString{}, choices, m_presets);
    if (!plan || plan->review.value(QStringLiteral("planRevision")).toString() != planRevision
        || (plan->review.value(QStringLiteral("needsReplacement")).toBool() && !allowReplacement)) return false;
    const bool restored = restorePreparedWorkspace(plan->bytes, allowReplacement);
    if (restored && !id.isEmpty()) QFile::remove(path);
    return restored;
}

bool TabModel::restoreWorkspace(const QString &name, const QString &revision, bool allowReplacement)
{
    const auto id = recoveryId(name);
    const auto path = recoveryPath(id);
    std::unique_ptr<QLockFile> recoveryLock;
    if (!id.isEmpty()) {
        recoveryLock = std::make_unique<QLockFile>(path + QStringLiteral(".lock"));
        if (!recoveryLock->tryLock(0)) return false;
    }
    const auto bytes = id.isEmpty() ? readLayout(name) : readRecoveryFile(id);
    const auto review = reviewLayout(bytes, id.isEmpty() ? name : QString{}, m_presets);
    if (revision.isEmpty() || revisionOf(bytes) != revision || !review.value(QStringLiteral("valid")).toBool()
        || (review.value(QStringLiteral("needsReplacement")).toBool() && !allowReplacement)) {
        return false;
    }
    const bool restored = restorePreparedWorkspace(bytes, allowReplacement);
    if (restored && !id.isEmpty()) QFile::remove(path);
    return restored;
}

bool TabModel::restorePreparedWorkspace(const QByteArray &bytes, bool allowReplacement)
{
    const auto layout = QJsonDocument::fromJson(bytes).object();
    const auto entries = layout.value(QStringLiteral("tabs")).toArray();
    QSet<QString> requestedTmuxSessions;
    QSet<QString> requestedZellijSessions;
    int preflightRemaining = MaxLayoutPanes;
    for (const auto &value : entries) {
        QList<QJsonObject> leaves;
        if (!decodePane(value.toObject().value(QStringLiteral("tree")).toObject(), leaves, 0, preflightRemaining)) return false;
        for (const auto &leaf : leaves) {
            const auto context = leaf.value(QStringLiteral("context")).toString();
            if (context != QLatin1String("tmux") && context != QLatin1String("zellij")) continue;
            const auto name = leaf.value(QStringLiteral("muxSession")).toString();
            if (context == QLatin1String("tmux")) {
                if (WorkflowStore::muxCommand(name, false).isEmpty()) return false;
                requestedTmuxSessions.insert(name);
            } else {
                if (WorkflowStore::zellijCommand(name).isEmpty()) return false;
                requestedZellijSessions.insert(name);
            }
        }
    }
    if (!WorkflowStore::muxSessionsExist(requestedTmuxSessions.values())) return false;
    if (!WorkflowStore::zellijSessionsExist(requestedZellijSessions.values())) return false;

    int remaining = MaxLayoutPanes;
    std::vector<std::unique_ptr<TerminalTab>> tabs;
    for (const auto &value : entries) {
        const auto entry = value.toObject();
        const auto tree = entry.value(QStringLiteral("tree")).toObject();
        QList<QJsonObject> leaves;
        if (!decodePane(tree, leaves, 0, remaining)) {
            return false;
        }
        std::vector<std::unique_ptr<TerminalSession>> owners;
        QList<TerminalSession *> handles;
        for (const auto &leaf : leaves) {
            const auto context = leaf.value(QStringLiteral("context")).toString();
            const bool muxAttach = context == QLatin1String("tmux") || context == QLatin1String("zellij");
            const auto path = leaf.value(QStringLiteral("directory")).toString();
            const bool directoryExists = muxAttach || validDirectory(path);
            const auto directory = muxAttach ? QDir::homePath() : directoryExists ? path : QDir::homePath();
            const auto preset = layoutPreset(leaf, m_presets);
            if ((!directoryExists || !preset) && !allowReplacement) {
                return false;
            }
            const auto muxSession = muxAttach ? leaf.value(QStringLiteral("muxSession")).toString() : QString{};
            const auto command = muxSession.isEmpty() ? QStringList{}
                : context == QLatin1String("tmux") ? WorkflowStore::muxCommand(muxSession, false) : WorkflowStore::zellijCommand(muxSession);
            auto session = makeSession(m_settings,
                                       m_presets,
                                       {.command = command, .directory = directory},
                                       preset ? preset->name : QString{},
                                       m_containers);
            if (!session) {
                return false;
            }
            session->setCustomTitle(leaf.value(QStringLiteral("title")).toString());
            session->setReadOnly(leaf.value(QStringLiteral("readOnly")).toBool());
            handles.append(session.get());
            owners.push_back(std::move(session));
        }
        auto tab = std::make_unique<TerminalTab>(owners.front().release());
        if (!restorePane(*tab, tree, handles, owners, 0)) {
            return false;
        }
        tab->setCustomTitle(entry.value(QStringLiteral("title")).toString());
        const auto group = entry.value(QStringLiteral("group")).toString();
        if (group.size() <= 48 && (group.isEmpty() || WorkflowStore::validName(group))) tab->setGroup(group);
        tab->setPinned(entry.value(QStringLiteral("pinned")).toBool());
        tab->setStacked(entry.value(QStringLiteral("stacked")).toBool());
        QHash<QString, TerminalSession *> stackLeaders;
        for (const auto &floatingValue : entry.value(QStringLiteral("floatingPanes")).toArray()) {
            const auto floating = floatingValue.toObject();
            auto *session = handles.value(floating.value(QStringLiteral("pane")).toInt(-1), nullptr);
            const QRectF geometry{floating.value(QStringLiteral("x")).toDouble(), floating.value(QStringLiteral("y")).toDouble(),
                                  floating.value(QStringLiteral("width")).toDouble(), floating.value(QStringLiteral("height")).toDouble()};
            if (!session || !tab->setPaneFloating(session, true) || !tab->setFloatingPaneGeometry(session, geometry)) return false;
            if (floating.value(QStringLiteral("pinned")).toBool()) tab->setFloatingPanePinned(session, true);
            const auto stack = floating.value(QStringLiteral("stack")).toString();
            if (!stack.isEmpty()) {
                if (stackLeaders.contains(stack)) {
                    if (!tab->stackFloatingPane(session, stackLeaders.value(stack))) return false;
                } else {
                    stackLeaders.insert(stack, session);
                }
            }
        }
        tab->setFloatingPanesVisible(entry.value(QStringLiteral("floatingPanesVisible")).toBool(true));
        auto *activeSession = handles.value(entry.value(QStringLiteral("active")).toInt(), handles.constFirst());
        if (!tab->floatingPanesVisible() && tab->isPaneFloating(activeSession) && !tab->floatingPanePinned(activeSession)) {
            const auto tiled = std::ranges::find_if(handles, [&tab](TerminalSession *session) { return !tab->isPaneFloating(session); });
            if (tiled != handles.cend()) activeSession = *tiled;
        }
        tab->setCurrentSession(activeSession);
        tabs.push_back(std::move(tab));
    }
    auto *active = tabs.at(qBound(0, layout.value(QStringLiteral("active")).toInt(), static_cast<int>(tabs.size()) - 1)).get();
    for (auto &tab : tabs) {
        adoptTab(tab.release(), count());
    }
    setCurrentIndex(indexOfTab(active));
    return true;
}

bool TabModel::launchTab(const LaunchRequest &request,
                         const QString &presetName,
                         bool hold,
                         const QString &title,
                         bool sshReconnect,
                         std::optional<bool> suppressApplicationTitle)
{
    const bool traceStartup{StartupTrace::enabled()};
    QElapsedTimer startupPhase;
    if (traceStartup) {
        startupPhase.start();
    }
    auto session =
        makeSession(m_settings,
                    m_presets,
                    request,
                    presetName,
                    m_containers,
                    currentSession() ? currentSession()->launchContainerId() : QString{},
                    hold,
                    sshReconnect,
                    suppressApplicationTitle);
    if (traceStartup) {
        StartupTrace::duration("terminal-session-created", startupPhase.nsecsElapsed());
        startupPhase.restart();
    }

    if (!session) {
        return false;
    }

    auto *tab = new TerminalTab{session.release()};
    tab->setCustomTitle(title);
    adoptTab(tab);
    if (traceStartup) {
        StartupTrace::duration("terminal-tab-adopted", startupPhase.nsecsElapsed());
    }

    return true;
}

void TabModel::adoptSession(TerminalSession *session, int index)
{
    if (session && !qobject_cast<PaneNode *>(session->parent())) {
        adoptTab(new TerminalTab{session}, index);
    }
}

void TabModel::adoptTab(TerminalTab *tab, int index)
{
    if (!tab || tab->paneCount() == 0 || tab->parent()) {
        return;
    }

    finishHistoryTraversal();
    tab->setParent(this);
    const auto *current = currentTab();
    const int defaultIndex = m_settings->newTabPosition() == TerminalSettings::AtEnd ? count() : m_currentIndex + 1;
    const int requested = index < 0 ? defaultIndex : qBound(0, index, count());
    const int boundary = pinnedCount();
    const int row = tab->pinned() ? qMin(requested, boundary) : qMax(requested, boundary);
    beginInsertRows({}, row, row);
    m_tabs.insert(row, tab);
    m_currentIndex = m_tabs.indexOf(current);
    endInsertRows();

    connect(tab, &TerminalTab::currentSessionChanged, this, [this, tab] {
        if (tab == currentTab()) {
            Q_EMIT currentSessionChanged();
        }
    });

    connect(tab, &TerminalTab::maximizedChanged, this, [this, tab] {
        if (tab == currentTab()) {
            clearVisibleUnreadOutput();
        }
    });
    connect(tab, &TerminalTab::rootChanged, this, &TabModel::scheduleRecoverySnapshot);
    connect(tab, &TerminalTab::titleChanged, this, &TabModel::scheduleRecoverySnapshot);
    connect(tab, &TerminalTab::organizationChanged, this, &TabModel::scheduleRecoverySnapshot);
    connect(tab, &TerminalTab::currentSessionChanged, this, &TabModel::scheduleRecoverySnapshot);

    Q_EMIT countChanged();
    setCurrentIndex(row);

    const auto sessions = tab->sessions();

    for (auto *session : sessions) {
        watchSession(*session);
    }
}

void TabModel::watchSession(TerminalSession &session)
{
    connect(&session, &TerminalSession::currentPresetChanged, this, &TabModel::desktopWallpaperRequiredChanged);
    connect(&session, &Session::workingDirectoryChanged, this, [this] { scheduleRecoverySnapshot(); });
    connect(&session, &TerminalSession::privatePaneChanged, this, &TabModel::scheduleRecoverySnapshot);
    connect(&session, &TerminalSession::titleChanged, this, &TabModel::scheduleRecoverySnapshot);
    connect(&session, &TerminalSession::exited, this, [this, &session] {
        if (!session.holdOpen() && session.state() != Session::State::Failed
            && (!tabForSession(&session) || !tabForSession(&session)->pinned())) {
            removeSession(&session);
        }
    });
    connect(&session, &Session::outputReceived, this, [this, &session] {
        const auto *tab = currentTab();
        session.setUnreadOutput(!tab || !tab->paneForSession(&session) || (tab->maximized() && &session != tab->currentSession()));
    });

    Q_EMIT sessionAdded(&session);
    Q_EMIT desktopWallpaperRequiredChanged();
}

void TabModel::clearVisibleUnreadOutput()
{
    const auto *tab = currentTab();

    if (!tab) {
        return;
    }

    const auto sessions = tab->sessions();

    for (auto *session : sessions) {
        if (!tab->maximized() || session == tab->currentSession()) {
            session->setUnreadOutput(false);
        }
    }
}

void TabModel::unwatchSession(TerminalSession *session)
{
    if (m_keyboardBroadcastActive
        && std::ranges::any_of(m_keyboardBroadcastTargets, [session](const auto &target) { return target.session == session; })) {
        stopKeyboardBroadcast();
    }
    disconnect(session, nullptr, this, nullptr);
    Q_EMIT sessionRemoved(session);
}

bool TabModel::splitPane(Qt::Edge edge)
{
    auto *target = currentSession();

    return target && splitPane(target, edge, {.contextDirectory = target->workingDirectory()});
}

bool TabModel::splitPane(TerminalSession *target,
                         Qt::Edge edge,
                         const LaunchRequest &request,
                         const QString &presetName,
                         bool hold,
                         std::optional<bool> suppressApplicationTitle)
{
    auto *tab = tabForSession(target);

    if (!tab || (edge != Qt::LeftEdge && edge != Qt::RightEdge && edge != Qt::TopEdge && edge != Qt::BottomEdge)) {
        return false;
    }

    auto session = makeSession(m_settings,
                               m_presets,
                               request,
                               presetName.isEmpty() ? target->currentPresetName() : presetName,
                               m_containers,
                               target->launchContainerId(),
                               hold,
                               false,
                               suppressApplicationTitle);

    if (!session || !tab->splitPane(target, session.get(), edge)) {
        return false;
    }

    watchSession(*session.release());
    setCurrentIndex(indexOfTab(tab));

    return true;
}

void TabModel::movePaneToTab(TerminalSession *session)
{
    auto *tab = tabForSession(session);

    if (!tab || tab->paneCount() < 2) {
        return;
    }

    const int index{indexOfTab(tab) + 1};
    auto *newTab = new TerminalTab{nullptr};
    newTab->insertPane(takePane(session), nullptr, Qt::RightEdge);
    adoptTab(newTab, index);
}

void TabModel::newWindow()
{
    const auto *current = currentSession();

    Q_EMIT newWindowRequested(current ? current->currentPresetName() : m_presets->defaultPresetName(),
                              current ? current->workingDirectory() : QDir::homePath(),
                              current && current->launchSettings().inheritContainerContext ? current->launchContainerId() : QString{});
}

void TabModel::closeApplication(bool force)
{
    Q_EMIT quitRequested(force);
}

void TabModel::detachTab(int index)
{
    if (auto *tab = tabAt(index)) {
        Q_EMIT detachRequested(tab);
    }
}

TerminalTab *TabModel::takeTab(int index)
{
    auto *tab = tabAt(index);

    if (!tab) {
        return nullptr;
    }

    eraseTab(tab);
    tab->setParent(nullptr);
    checkAllClosed();

    return tab;
}

PaneNode *TabModel::takePane(TerminalSession *session)
{
    auto *tab = tabForSession(session);

    if (!tab) {
        return nullptr;
    }

    if (m_pendingClose && (m_pendingClose->session == session || m_pendingClose->tab == tab)) {
        cancelClose();
    }

    if (tab->paneCount() == 1) {
        eraseTab(tab);
    } else {
        unwatchSession(session);
    }

    auto *pane = tab->takePane(session);
    Q_EMIT desktopWallpaperRequiredChanged();

    if (tab->paneCount() == 0) {
        tab->deleteLater();
    }

    checkAllClosed();

    return pane;
}

bool TabModel::adoptPane(PaneNode *pane, TerminalSession *target, Qt::Edge edge)
{
    auto *tab = tabForSession(target);

    if (!tab || !tab->insertPane(pane, target, edge)) {
        return false;
    }

    const auto sessions = pane->sessions();

    for (auto *session : sessions) {
        watchSession(*session);
    }

    setCurrentIndex(indexOfTab(tab));

    return true;
}

void TabModel::moveTab(int from, int to)
{
    if (from < 0 || from >= count() || to < 0 || to >= count()) return;
    const int boundary = pinnedCount();
    const int target = m_tabs.at(from)->pinned() ? qMin(to, boundary - 1) : qMax(to, boundary);
    moveTabUnchecked(from, target);
}

void TabModel::moveTabUnchecked(int from, int to)
{
    if (from == to) return;
    const auto *current = currentTab();
    beginMoveRows({}, from, from, {}, to > from ? to + 1 : to);
    m_tabs.move(from, to);
    endMoveRows();
    m_currentIndex = m_tabs.indexOf(current);

    Q_EMIT currentIndexChanged();
}

int TabModel::pinnedCount() const
{
    return static_cast<int>(std::ranges::count_if(m_tabs, [](const auto *tab) { return tab->pinned(); }));
}

bool TabModel::setTabPinned(TerminalTab *tab, bool pinned)
{
    const int from = indexOfTab(tab);
    if (from < 0) return false;
    if (tab->pinned() == pinned) return true;
    // A pending asynchronous close must not bypass a newly applied pin.
    cancelClose();
    const int boundary = pinnedCount();
    tab->setPinned(pinned);
    moveTabUnchecked(from, pinned ? boundary : boundary - 1);
    return true;
}

bool TabModel::setTabGroup(TerminalTab *tab, const QString &group)
{
    if (indexOfTab(tab) < 0 || group.size() > 48 || (!group.isEmpty() && !WorkflowStore::validName(group))) return false;
    tab->setGroup(group);
    return true;
}

bool TabModel::sortTabs(const QString &mode)
{
    if (mode != QLatin1String("group") && mode != QLatin1String("title") && mode != QLatin1String("recent")) return false;
    finishHistoryTraversal();
    auto sorted = m_tabs;
    std::stable_sort(sorted.begin(), sorted.end(), [&](auto *a, auto *b) {
        if (a->pinned() != b->pinned()) return a->pinned();
        if (mode == QLatin1String("recent")) return m_activationHistory.indexOf(a) < m_activationHistory.indexOf(b);
        if (mode == QLatin1String("group")) {
            if (a->group().isEmpty() != b->group().isEmpty()) return !a->group().isEmpty();
            const int compare = QString::localeAwareCompare(a->group(), b->group());
            if (compare != 0) return compare < 0;
        }
        return QString::localeAwareCompare(a->title(), b->title()) < 0;
    });
    for (int i = 0; i < sorted.size(); ++i) moveTabUnchecked(indexOfTab(sorted.at(i)), i);
    return true;
}

QVariantList TabModel::closedTabs() const
{
    QVariantList result;
    for (const auto &item : m_closedTabs) {
        result.append(QVariantMap{{QStringLiteral("id"), item.id}, {QStringLiteral("label"), item.label},
            {QStringLiteral("directories"), item.directories},
            {QStringLiteral("available"), std::ranges::all_of(item.directories, validDirectory)}});
    }
    return result;
}

void TabModel::clearClosedTabs()
{
    m_closedTabs.clear();
    Q_EMIT closedTabsChanged();
}

void TabModel::rememberClosedTab(TerminalTab *tab)
{
    if (!tab || tab->paneCount() > 16) return;
    const auto builtin = m_presets->preset(TerminalPresets::builtinPresetName());
    if (!builtin) return;
    QStringList directories;
    for (const auto *session : tab->sessions()) {
        if (!localShellRecipe(*session)) return;
        const auto directory = session->workingDirectory().isEmpty() ? session->initialDirectory() : session->workingDirectory();
        if (!validDirectory(directory)) return;
        directories.append(directory);
    }
    int panes = 0;
    const auto tree = exportPane(tab->root(), m_presets, 0, panes);
    // Replace every original preset with the built-in shell. No preset environment or previous commands are carried forward.
    const auto clean = [&](auto &&self, QJsonObject leaf) -> QJsonObject {
        if (leaf.contains(QStringLiteral("directory"))) {
            leaf.insert(QStringLiteral("preset"), builtin->name);
            leaf.insert(QStringLiteral("presetId"), builtin->id);
            return leaf;
        }
        leaf.insert(QStringLiteral("first"), self(self, leaf.value(QStringLiteral("first")).toObject()));
        leaf.insert(QStringLiteral("second"), self(self, leaf.value(QStringLiteral("second")).toObject()));
        return leaf;
    };
    if (tree.isEmpty()) return;
    const auto bytes = QJsonDocument(QJsonObject{{QStringLiteral("version"), 4}, {QStringLiteral("active"), 0},
        {QStringLiteral("tabs"), QJsonArray{QJsonObject{{QStringLiteral("title"), tab->customTitle()}, {QStringLiteral("group"), tab->group()},
            {QStringLiteral("active"), tab->sessions().indexOf(tab->currentSession())}, {QStringLiteral("stacked"), tab->stacked()},
            {QStringLiteral("floatingPanes"), exportFloatingPanes(tab)},
            {QStringLiteral("floatingPanesVisible"), tab->floatingPanesVisible()},
            {QStringLiteral("tree"), clean(clean, tree)}}}}}
        ).toJson(QJsonDocument::Compact);
    if (!portableLayout(bytes, {})) return;
    const auto label = tab->customTitle().isEmpty() ? QFileInfo(directories.first()).fileName() : tab->customTitle();
    m_closedTabs.prepend({QUuid::createUuid().toString(QUuid::WithoutBraces), label.isEmpty() ? directories.first() : label, directories, bytes});
    while (m_closedTabs.size() > 16) m_closedTabs.removeLast();
    Q_EMIT closedTabsChanged();
}

bool TabModel::reopenClosedTab(const QString &id)
{
    const auto found = std::ranges::find_if(m_closedTabs, [&](const auto &item) { return item.id == id; });
    if (found == m_closedTabs.end()) return false;
    const auto bytes = found->layout;
    if (!std::ranges::all_of(found->directories, validDirectory) || !restorePreparedWorkspace(bytes, false)) return false;
    // Use stable ID in case signal handlers changed the list.
    m_closedTabs.removeIf([&](const auto &item) { return item.id == id; });
    Q_EMIT closedTabsChanged();
    return true;
}

void TabModel::activateLastUsed(bool reverse)
{
    const int size{static_cast<int>(m_activationHistory.size())};

    if (size < 2) {
        return;
    }

    // Keep recent-use order until the navigation modifiers are released.
    m_historyIndex = (qMax(0, m_historyIndex) + (reverse ? size - 1 : 1)) % size;
    m_currentIndex = m_tabs.indexOf(m_activationHistory.at(m_historyIndex));

    if (QGuiApplication::keyboardModifiers() == Qt::NoModifier) {
        finishHistoryTraversal();
    }

    Q_EMIT currentIndexChanged();
    Q_EMIT currentSessionChanged();
}

void TabModel::finishHistoryTraversal()
{
    if (m_historyIndex < 0) {
        return;
    }

    auto *tab = m_activationHistory.takeAt(std::exchange(m_historyIndex, -1));
    m_activationHistory.prepend(tab);
}

void TabModel::confirmClose(quint64 requestId, bool doNotAskAgain)
{
    if (!m_pendingClose || m_pendingClose->id != requestId) {
        return;
    }

    const CloseRequest request{*m_pendingClose};
    cancelClose();

    if ((request.scope == CloseScope::Session && (!request.session || indexOf(request.session) < 0))
        || (request.scope == CloseScope::Tab && (!request.tab || indexOfTab(request.tab) < 0))
        || (request.scope == CloseScope::Tabs
            && std::ranges::none_of(request.tabs, [this](const auto &tab) { return tab && indexOfTab(tab) >= 0 && !tab->pinned(); }))) {
        return;
    }

    if (doNotAskAgain) {
        if (request.confirmsMultipleTabs)
            m_settings->setConfirmCloseAllTabs(false);
        else
            m_settings->setConfirmCloseRunning(false);
        m_settings->save();
    }

    switch (request.scope) {
    case CloseScope::Session:
        if (auto *tab = tabForSession(request.session); tab && (tab->paneCount() > 1 || !tab->pinned())) removeSession(request.session, true);
        break;
    case CloseScope::Tab:
        if (!request.tab->pinned()) removeTab(request.tab, true);
        break;
    case CloseScope::Tabs:
        for (const auto &tab : request.tabs) {
            if (tab && indexOfTab(tab) >= 0 && !tab->pinned())
                removeTab(tab, true);
        }
        break;
    case CloseScope::Window:
        closeAll(true);
        break;
    case CloseScope::Application:
        closeApplication(true);
        break;
    }
}

void TabModel::cancelClose(quint64 requestId)
{
    if (requestId && (!m_pendingClose || m_pendingClose->id != requestId)) {
        return;
    }

    const auto pending = std::exchange(m_pendingClose, std::nullopt);
    ++m_closeRequestSerial;

    Q_EMIT closeRequestCancelled();

    if (pending) {
        Q_EMIT closeConfirmationCancelled(pending->id);
    }
}

void TabModel::requestCloseConfirmation(CloseScope scope, TerminalSession *session, bool confirmsMultipleTabs)
{
    auto *tab = tabForSession(session);
    m_pendingClose = CloseRequest{m_closeRequestSerial, scope, session, tab, confirmsMultipleTabs, {}};

    if (tab && (scope == CloseScope::Tab || tab->paneCount() == 1)) {
        Q_EMIT closeConfirmationRequested(m_pendingClose->id, CloseScope::Tab, tab->title(), confirmsMultipleTabs);
    } else {
        Q_EMIT closeConfirmationRequested(m_pendingClose->id, scope, session ? session->title() : QString(), confirmsMultipleTabs);
    }
}

void TabModel::requestCloseTabsConfirmation(const QList<QPointer<TerminalTab>> &tabs,
                                            const QString &description,
                                            bool confirmsMultipleTabs)
{
    CloseRequest request;
    request.id = m_closeRequestSerial;
    request.scope = CloseScope::Tabs;
    request.confirmsMultipleTabs = confirmsMultipleTabs;
    request.tabs = tabs;
    m_pendingClose = std::move(request);
    Q_EMIT closeConfirmationRequested(m_pendingClose->id, CloseScope::Tabs, description, confirmsMultipleTabs);
}

QList<QPointer<TerminalSession>> TabModel::sessionSnapshot() const
{
    QList<QPointer<TerminalSession>> result;

    for (const auto *tab : m_tabs) {
        std::ranges::copy(tab->sessions(), std::back_inserter(result));
    }

    return result;
}

void TabModel::closePane(TerminalSession *session)
{
    const auto *tab = tabForSession(session);
    if (!tab || (tab->pinned() && tab->paneCount() == 1)) return;

    cancelClose();

    if (m_settings->confirmCloseRunning()) {
        const auto serial = m_closeRequestSerial;
        const QPointer<TerminalSession> target{session};
        checkRunningCommands({target}, this, [this, target, serial](bool running) {
            if (serial != m_closeRequestSerial || !target || indexOf(target) < 0) {
                return;
            }

            if (m_settings->confirmCloseRunning() && running) {
                requestCloseConfirmation(CloseScope::Session, target);
            } else {
                if (auto *tab = tabForSession(target); tab && (!tab->pinned() || tab->paneCount() > 1)) removeSession(target, true);
            }
        });

        return;
    }

    removeSession(session, true);
}

void TabModel::closeTab(int index)
{
    if (auto *tab = tabAt(index)) {
        closeTab(tab, false);
    }
}

void TabModel::closeTab(TerminalTab *tab, bool force)
{
    if (tab->pinned()) return;
    cancelClose();

    if (!force && m_settings->confirmCloseRunning()) {
        const auto serial = m_closeRequestSerial;
        const QPointer<TerminalTab> target{tab};
        const auto sessions = tab->sessions();
        const QList<QPointer<TerminalSession>> snapshot{sessions.cbegin(), sessions.cend()};
        checkRunningCommands(snapshot, this, [this, target, snapshot, serial](bool running) {
            if (serial != m_closeRequestSerial || !target || indexOfTab(target) < 0) {
                return;
            }

            const auto sessions = target->sessions();
            const QList<QPointer<TerminalSession>> current{sessions.cbegin(), sessions.cend()};

            if (snapshot != current) {
                closeTab(target, false);
            } else if (m_settings->confirmCloseRunning() && running) {
                requestCloseConfirmation(CloseScope::Tab, target->currentSession());
            } else {
                closeTab(target, true);
            }
        });

        return;
    }

    removeTab(tab, true);
}

void TabModel::closeOtherTabs()
{
    auto *current = currentTab();
    if (!current)
        return;
    QList<TerminalTab *> targets;
    for (auto *tab : m_tabs) {
        if (tab != current && !tab->pinned())
            targets.append(tab);
    }
    closeTabSet(targets, i18nc("@info", "the other tabs"));
}

void TabModel::closeTabsAfter()
{
    const int current = currentIndex();
    if (current < 0 || current + 1 >= m_tabs.size())
        return;
    QList<TerminalTab *> targets;
    for (int index = current + 1; index < m_tabs.size(); ++index) {
        auto *tab = m_tabs.at(index);
        if (!tab->pinned())
            targets.append(tab);
    }
    closeTabSet(targets, i18nc("@info", "tabs after the current tab"));
}

void TabModel::closeTabSet(const QList<TerminalTab *> &requestedTabs, const QString &description)
{
    cancelClose();
    QList<QPointer<TerminalTab>> targets;
    for (auto *tab : requestedTabs) {
        if (tab && indexOfTab(tab) >= 0 && !tab->pinned() && !targets.contains(tab))
            targets.append(tab);
    }
    if (targets.isEmpty())
        return;

    const bool confirmsMultipleTabs = m_settings->confirmCloseAllTabs() && targets.size() > 1;
    const bool confirmsRunning = m_settings->confirmCloseRunning();
    if (confirmsMultipleTabs && !confirmsRunning) {
        requestCloseTabsConfirmation(targets, description, true);
        return;
    }
    if (!confirmsRunning) {
        for (const auto &tab : targets) {
            if (tab && indexOfTab(tab) >= 0 && !tab->pinned())
                removeTab(tab, true);
        }
        return;
    }

    QList<QPointer<TerminalSession>> snapshot;
    for (const auto &tab : targets) {
        if (tab) {
            for (auto *session : tab->sessions())
                snapshot.append(session);
        }
    }
    const auto serial = m_closeRequestSerial;
    checkRunningCommands(snapshot, this, [this, targets, snapshot, serial, description](bool running) {
        if (serial != m_closeRequestSerial)
            return;

        QList<QPointer<TerminalTab>> currentTargets;
        QList<QPointer<TerminalSession>> currentSessions;
        QList<TerminalTab *> retryTargets;
        for (const auto &tab : targets) {
            if (!tab || indexOfTab(tab) < 0 || tab->pinned())
                continue;
            currentTargets.append(tab);
            retryTargets.append(tab);
            for (auto *session : tab->sessions())
                currentSessions.append(session);
        }
        if (currentTargets.isEmpty())
            return;
        if (currentTargets != targets || currentSessions != snapshot) {
            closeTabSet(retryTargets, description);
            return;
        }

        const bool confirmsMultiple = m_settings->confirmCloseAllTabs() && currentTargets.size() > 1;
        if (confirmsMultiple || (m_settings->confirmCloseRunning() && running)) {
            requestCloseTabsConfirmation(currentTargets, description, confirmsMultiple);
            return;
        }
        for (const auto &tab : currentTargets) {
            if (tab && indexOfTab(tab) >= 0 && !tab->pinned())
                removeTab(tab, true);
        }
    });
}

void TabModel::closeAll(bool force)
{
    cancelClose();

    if (!force && m_settings->confirmCloseAllTabs() && m_tabs.size() > 1) {
        requestCloseConfirmation(CloseScope::Window, nullptr, true);
        return;
    }

    if (!force && m_settings->confirmCloseRunning()) {
        const auto serial = m_closeRequestSerial;
        const auto snapshot = sessionSnapshot();
        checkRunningCommands(snapshot, this, [this, snapshot, serial](bool running) {
            if (serial != m_closeRequestSerial) {
                return;
            }

            if (snapshot != sessionSnapshot()) {
                closeAll();
            } else if (m_settings->confirmCloseRunning() && running) {
                requestCloseConfirmation(CloseScope::Window);
            } else {
                closeAll(true);
            }
        });

        return;
    }

    if (m_tabs.isEmpty()) {
        checkAllClosed();

        return;
    }

    while (!m_tabs.isEmpty()) {
        removeTab(m_tabs.constLast());
    }
}

void TabModel::eraseTab(TerminalTab *tab)
{
    const int row{indexOfTab(tab)};
    finishHistoryTraversal();

    if (m_pendingClose && (m_pendingClose->tab == tab || tab->indexOf(m_pendingClose->session) >= 0)) {
        cancelClose();
    }

    const auto *current = currentTab();
    beginRemoveRows({}, row, row);
    m_tabs.removeAt(row);
    m_activationHistory.removeOne(tab);
    m_currentIndex = m_tabs.indexOf(current == tab ? m_activationHistory.value(0) : current);
    endRemoveRows();
    disconnect(tab, nullptr, this, nullptr);

    const auto sessions = tab->sessions();

    for (auto *session : sessions) {
        unwatchSession(session);
    }

    Q_EMIT desktopWallpaperRequiredChanged();
    Q_EMIT countChanged();
    Q_EMIT currentIndexChanged();
    Q_EMIT currentSessionChanged();
}

void TabModel::removeTab(TerminalTab *tab, bool remember)
{
    if (remember) rememberClosedTab(tab);
    eraseTab(tab);
    const auto sessions = tab->sessions();

    for (auto *session : sessions) {
        session->setParent(this);
    }

    tab->deleteLater();

    closeProcesses(sessions);
}

void TabModel::removeSession(TerminalSession *session, bool remember)
{
    auto *tab = tabForSession(session);

    if (!tab) {
        return;
    }

    if (tab->paneCount() == 1) {
        removeTab(tab, remember);

        return;
    }

    if (m_pendingClose && m_pendingClose->session == session) {
        cancelClose();
    }

    unwatchSession(session);
    auto *pane = tab->takePane(session);
    Q_EMIT desktopWallpaperRequiredChanged();
    pane->setParent(this);
    session->setParent(this);
    pane->deleteLater();
    closeProcesses({session});
}

void TabModel::closeProcesses(const QList<TerminalSession *> &sessions)
{
    // Keep the process owner alive through asynchronous termination and reaping.
    std::ranges::copy(sessions, std::back_inserter(m_closing));

    for (auto *session : sessions) {
        if (session->isActive()) {
            connect(session, &TerminalSession::exited, this, [this, session] {
                m_closing.removeAll(session);
                session->deleteLater();
                checkAllClosed();
            });
            session->close();
        } else {
            session->close(); // Also cancels a launch queued before the first event-loop turn.
            m_closing.removeAll(session);
            session->deleteLater();
            checkAllClosed();
        }
    }
}

void TabModel::checkAllClosed()
{
    if (m_tabs.isEmpty() && m_closing.isEmpty()) {
        Q_EMIT allClosed();
    }
}
}
