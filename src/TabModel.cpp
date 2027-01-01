// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "TabModel.h"
#include "Elevation.h"
#include <QSettings>
#include "CommandTimeline.h"
#include "WorkflowStore.h"
#include "LocalFiles.h"
#include <QFutureWatcher>
#include <QtConcurrentRun>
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
#include <QDateTime>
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
#include <cmath>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QTimer>
#include <QUuid>
#include <algorithm>
#include <iterator>
#include <limits>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

namespace Kwi
{
struct WorkgroupUsageGaugeState {
    QPointer<TerminalSession> session{};
    QString command;
    int interval{60};
    QTimer pollTimer{};
    QTimer timeoutTimer{};
    QProcess process{};
    QByteArray output;
    QVariantMap result{{QStringLiteral("bars"), QVariantList{}},
                       {QStringLiteral("error"), QStringLiteral("Waiting for the first usage update.")},
                       {QStringLiteral("running"), false}};
    bool timedOut{false};
    bool outputTooLarge{false};
    bool privacyInterrupted{false};
    bool running{false};
};

namespace
{
constexpr qsizetype MaxLayoutBytes = 256 * 1024;
constexpr qsizetype MaxLayoutTabs = 128;
constexpr int MaxLayoutPanes = 256;
constexpr int MaxLayoutDepth = 32;
constexpr qsizetype MaxInputRecipientSetKeyCharacters = 4096;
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

QVariantMap workgroupGitSnapshot(const QString &directory, const QString &selectedBase)
{
    constexpr qsizetype MaxGitOutput = 1024 * 1024;
    const auto run = [&](const QStringList &arguments) -> std::optional<QByteArray> {
        QProcess process;
        process.setProgram(QStringLiteral("git"));
        process.setArguments(QStringList{QStringLiteral("-C"), directory} + arguments);
        auto environment = QProcessEnvironment::systemEnvironment();
        environment.insert(QStringLiteral("LC_ALL"), QStringLiteral("C"));
        environment.insert(QStringLiteral("GIT_OPTIONAL_LOCKS"), QStringLiteral("0"));
        environment.insert(QStringLiteral("GIT_PAGER"), QStringLiteral("cat"));
        environment.insert(QStringLiteral("GIT_TERMINAL_PROMPT"), QStringLiteral("0"));
        process.setProcessEnvironment(environment);
        process.setProcessChannelMode(QProcess::SeparateChannels);
        process.start();
        if (!process.waitForStarted(1000)) return std::nullopt;
        QElapsedTimer elapsed;
        elapsed.start();
        QByteArray output;
        while (process.state() != QProcess::NotRunning && elapsed.elapsed() < 2500) {
            process.waitForReadyRead(100);
            output += process.readAllStandardOutput();
            if (output.size() > MaxGitOutput) {
                process.kill();
                process.waitForFinished();
                return std::nullopt;
            }
        }
        if (process.state() != QProcess::NotRunning) {
            process.kill();
            process.waitForFinished();
            return std::nullopt;
        }
        output += process.readAllStandardOutput();
        if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0 || output.size() > MaxGitOutput) return std::nullopt;
        return output;
    };

    const auto rootBytes = run({QStringLiteral("rev-parse"), QStringLiteral("--show-toplevel")});
    if (!rootBytes) return {{QStringLiteral("ok"), false}, {QStringLiteral("message"), QStringLiteral("This session is not inside a Git repository.")}};
    const auto root = QString::fromUtf8(*rootBytes).trimmed();
    if (root.isEmpty() || !QDir::isAbsolutePath(root) || !QFileInfo(root).isDir())
        return {{QStringLiteral("ok"), false}, {QStringLiteral("message"), QStringLiteral("Git returned an invalid repository path.")}};

    const auto branchBytes = run({QStringLiteral("branch"), QStringLiteral("--show-current")});
    const auto refsBytes = run({QStringLiteral("for-each-ref"), QStringLiteral("--format=%(refname)"),
                                QStringLiteral("refs/heads"), QStringLiteral("refs/remotes"), QStringLiteral("refs/tags")});
    if (!branchBytes || !refsBytes)
        return {{QStringLiteral("ok"), false}, {QStringLiteral("message"), QStringLiteral("Git could not read repository references.")}};
    const auto branch = QString::fromUtf8(*branchBytes).trimmed();
    const auto refLines = QString::fromUtf8(*refsBytes).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    QVariantList bases;
    bases.append(QVariantMap{{QStringLiteral("label"), QStringLiteral("HEAD")}, {QStringLiteral("value"), QStringLiteral("HEAD")}});
    QSet<QString> allowed{QStringLiteral("HEAD")};
    for (const auto &ref : refLines) {
        if ((!ref.startsWith(QLatin1String("refs/heads/")) && !ref.startsWith(QLatin1String("refs/remotes/"))
             && !ref.startsWith(QLatin1String("refs/tags/")))
            || ref.toUtf8().size() > 512 || !WorkflowStore::validText(ref) || allowed.contains(ref)) continue;
        allowed.insert(ref);
        bases.append(QVariantMap{{QStringLiteral("label"), ref.mid(ref.indexOf(QLatin1Char('/'), 5) + 1)},
                                 {QStringLiteral("value"), ref}});
        if (bases.size() >= 256) break;
    }
    const QString base = allowed.contains(selectedBase) ? selectedBase : QStringLiteral("HEAD");
    const auto baseOidBytes = run({QStringLiteral("rev-parse"), QStringLiteral("--verify"), base + QStringLiteral("^{commit}")});
    QString baseOid;
    if (baseOidBytes) {
        baseOid = QString::fromLatin1(*baseOidBytes).trimmed();
    } else if (base == QLatin1String("HEAD") && run({QStringLiteral("symbolic-ref"), QStringLiteral("--quiet"), QStringLiteral("HEAD")})) {
        // An unborn branch still has useful untracked files to navigate.
    } else {
        return {{QStringLiteral("ok"), false}, {QStringLiteral("message"), QStringLiteral("Git could not resolve the selected comparison base.")},
                {QStringLiteral("bases"), bases}};
    }
    static const QRegularExpression oidPattern(QStringLiteral(R"(\A[0-9a-fA-F]{40,64}\z)"));
    if (!baseOid.isEmpty() && !oidPattern.match(baseOid).hasMatch())
        return {{QStringLiteral("ok"), false}, {QStringLiteral("message"), QStringLiteral("Git returned an invalid comparison revision.")},
                {QStringLiteral("bases"), bases}};

    const auto diffBytes = baseOid.isEmpty() ? std::optional<QByteArray>{QByteArray{}}
        : run({QStringLiteral("diff"), QStringLiteral("--name-only"), QStringLiteral("--no-renames"),
               QStringLiteral("--no-ext-diff"), QStringLiteral("--no-textconv"), QStringLiteral("-z"), baseOid,
               QStringLiteral("--")});
    const auto untrackedBytes = run({QStringLiteral("ls-files"), QStringLiteral("--others"), QStringLiteral("--exclude-standard"),
                                     QStringLiteral("-z"), QStringLiteral("--")});
    if (!diffBytes || !untrackedBytes)
        return {{QStringLiteral("ok"), false}, {QStringLiteral("message"), QStringLiteral("Git could not read the changed file list.")},
                {QStringLiteral("bases"), bases}};
    QStringList files;
    QSet<QString> seen;
    bool truncated = false;
    const auto appendFiles = [&](const QByteArray &bytes) {
        for (const auto &part : bytes.split('\0')) {
            if (part.isEmpty()) continue;
            const auto path = QString::fromUtf8(part);
            const auto clean = QDir::cleanPath(path);
            if (clean.isEmpty() || clean == QLatin1String(".") || clean == QLatin1String("..")
                || clean.startsWith(QLatin1String("../")) || QDir::isAbsolutePath(clean) || !WorkflowStore::validText(path)
                || path.toUtf8() != part) continue;
            if (seen.contains(path)) continue;
            seen.insert(path);
            if (files.size() == 500) {
                truncated = true;
                return;
            }
            files.append(path);
        }
    };
    appendFiles(*diffBytes);
    appendFiles(*untrackedBytes);
    QString status = branch.isEmpty() ? QStringLiteral("Detached at %1").arg(QString::fromLatin1(
        run({QStringLiteral("rev-parse"), QStringLiteral("--short"), QStringLiteral("HEAD")}).value_or(QByteArray{})).trimmed())
                                      : branch;
    if (status.isEmpty()) status = QStringLiteral("Git repository");
    return {{QStringLiteral("ok"), true}, {QStringLiteral("root"), root}, {QStringLiteral("branch"), status},
            {QStringLiteral("base"), base}, {QStringLiteral("baseOid"), baseOid}, {QStringLiteral("bases"), bases},
            {QStringLiteral("files"), files}, {QStringLiteral("changedCount"), files.size()}, {QStringLiteral("truncated"), truncated}};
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

bool localShellRecipe(const TerminalSession &session, bool forLayout = false)
{
    if (session.privatePane() || session.hasSshInfo() || !session.launchContainerId().isEmpty()) {
        return false;
    }
    static const QStringList shells{QStringLiteral("sh"), QStringLiteral("bash"), QStringLiteral("dash"), QStringLiteral("zsh"),
                                    QStringLiteral("fish"), QStringLiteral("ksh"), QStringLiteral("ash")};
    // Fresh layouts can use additional shells without extending group-input eligibility.
    static const QStringList layoutShells{QStringLiteral("nu"), QStringLiteral("pwsh"), QStringLiteral("pwsh.exe"),
                                          QStringLiteral("powershell.exe"), QStringLiteral("cmd.exe")};
    static const QStringList interactiveOptions{QStringLiteral("-i"), QStringLiteral("-l"), QStringLiteral("-il"), QStringLiteral("-li"),
                                                QStringLiteral("--login"), QStringLiteral("--interactive")};
    const auto arguments = session.arguments();
    // An empty executable requests the system shell. Keep group input opt-in for known shells only.
    if (forLayout && session.executable().isEmpty() && arguments.isEmpty()) return true;
    const auto program = QFileInfo(session.executable()).fileName();
    return (shells.contains(program) || (forLayout && layoutShells.contains(program, Qt::CaseInsensitive)))
        && std::ranges::all_of(arguments, [](const QString &arg) { return interactiveOptions.contains(arg); });
}

QString groupInputHardBlocker(const TerminalSession &session)
{
    if (session.privilegeBoundary() || !session.foregroundHelper().isEmpty())
        return i18n("Privilege changes exclude this pane from group input.");
    if (!localShellRecipe(session)) return i18n("Requires an interactive local shell.");
    if (session.state() != Session::State::Running) return i18n("The shell is not running.");
    if (session.isReadOnly()) return i18n("This pane is read-only.");
    if (session.alternateScreen()) return i18n("Leave the full-screen program first.");
    if (session.inputBuffering() || session.bufferedInputBytes() > 0)
        return i18n("Send or discard this pane’s buffered input before using group input.");
    return {};
}

QString groupInputBlocker(const TerminalSession &session, bool allowPendingInput = false)
{
    if (const QString hardBlocker = groupInputHardBlocker(session); !hardBlocker.isEmpty()) return hardBlocker;
    if (!allowPendingInput && session.isBusy()) return i18n("Wait for the current command to finish.");
    if (session.processId() <= 0 || (session.foregroundCommandId() >= 0 && session.foregroundCommandId() != session.processId()))
        return i18n("Cannot verify the foreground shell.");
    return {};
}

QString inputBroadcastBlocker(const TerminalSession &session)
{
    if (!session.hasSshInfo()) return groupInputBlocker(session);
    if (session.privatePane() || session.privilegeBoundary() || !session.foregroundHelper().isEmpty())
        return i18n("Private and privilege-transition panes cannot receive live input.");
    if (session.state() != Session::State::Running) return i18n("The SSH session is not connected.");
    if (session.isReadOnly()) return i18n("This pane is read-only.");
    if (session.alternateScreen()) return i18n("Leave the full-screen program first.");
    if (session.inputBuffering() || session.bufferedInputBytes() > 0)
        return i18n("Send or discard this pane’s buffered input before using live broadcast.");
    if (!session.launchContainerId().isEmpty()) return i18n("Container sessions cannot be used for SSH input broadcast.");
    if (session.sshUserName().isEmpty() || session.sshHostName().isEmpty() || session.sshPort() < 1
        || !session.sshRemoteCommand().isEmpty()) {
        return i18n("Requires a connected interactive SSH shell with a resolved user, host and port.");
    }
    return {};
}

QString inputBroadcastContext(const TerminalSession &session)
{
    if (!session.hasSshInfo()) return session.workingDirectory();
    QString context = session.sshUserName() + QLatin1Char('@') + session.sshHostName() + QLatin1Char(':')
        + QString::number(session.sshPort());
    if (!session.sshOriginalHostName().isEmpty() && session.sshOriginalHostName() != session.sshHostName())
        context += i18n(" (SSH alias: %1)", session.sshOriginalHostName());
    return context;
}

QString stableInputRecipientKey(TerminalSession &session, TerminalTab *tab, int tabIndex)
{
    if (!tab) return {};
    const auto *pane = tab->paneForSession(&session);
    if (!pane) return {};
    QJsonArray identity{1, tabIndex, tab->group(), tab->customTitle(), tab->indexOf(&session), pane->peerIndex(&session),
        session.currentPresetName(), session.launchContainerId(), session.hasSshInfo()};
    if (session.hasSshInfo()) {
        identity.append(session.sshUserName());
        identity.append(session.sshHostName());
        identity.append(session.sshPort());
        identity.append(session.sshOriginalHostName());
    }
    return QString::fromUtf8(QJsonDocument(identity).toJson(QJsonDocument::Compact));
}

bool safeInputRecipientIdentityText(const QString &text)
{
    if (text.size() > 2048) return false;
    for (const QChar character : text) {
        const auto category = character.category();
        if (character.isNull() || category == QChar::Other_Control || category == QChar::Other_Format) return false;
    }
    return true;
}

bool validInputRecipientTargetKey(const QString &key)
{
    if (key.isEmpty() || key.size() > MaxInputRecipientSetKeyCharacters) return false;
    QJsonParseError error;
    const auto document = QJsonDocument::fromJson(key.toUtf8(), &error);
    if (error.error != QJsonParseError::NoError || !document.isArray()) return false;
    const auto identity = document.array();
    if ((identity.size() != 9 && identity.size() != 13) || !identity.at(0).isDouble() || identity.at(0).toInt(-1) != 1
        || !identity.at(1).isDouble() || identity.at(1).toInt(-1) < 0
        || identity.at(1).toInt(-1) == std::numeric_limits<int>::max() || !identity.at(2).isString()
        || !safeInputRecipientIdentityText(identity.at(2).toString()) || !identity.at(3).isString()
        || !safeInputRecipientIdentityText(identity.at(3).toString())
        || !identity.at(4).isDouble() || identity.at(4).toInt(-1) < 0
        || identity.at(4).toInt(-1) == std::numeric_limits<int>::max() || !identity.at(5).isDouble()
        || identity.at(5).toInt(-1) < 0 || identity.at(5).toInt(-1) == std::numeric_limits<int>::max()
        || !identity.at(6).isString() || !safeInputRecipientIdentityText(identity.at(6).toString())
        || !identity.at(7).isString() || !safeInputRecipientIdentityText(identity.at(7).toString()) || !identity.at(8).isBool()) {
        return false;
    }
    const bool ssh = identity.at(8).toBool();
    if (ssh != (identity.size() == 13)) return false;
    if (!ssh) return true;
    return identity.at(9).isString() && !identity.at(9).toString().isEmpty() && safeInputRecipientIdentityText(identity.at(9).toString())
        && identity.at(10).isString() && !identity.at(10).toString().isEmpty()
        && safeInputRecipientIdentityText(identity.at(10).toString()) && identity.at(11).isDouble()
        && identity.at(11).toInt(-1) > 0 && identity.at(11).toInt(-1) <= 65535 && identity.at(12).isString()
        && safeInputRecipientIdentityText(identity.at(12).toString());
}

QString inputRecipientTargetSummary(const QString &key)
{
    QJsonParseError error;
    const auto identity = QJsonDocument::fromJson(key.toUtf8(), &error).array();
    if (error.error != QJsonParseError::NoError || identity.size() < 9) return {};
    QStringList details{i18nc("Tab number and pane number", "Tab %1, pane %2", identity.at(1).toInt() + 1, identity.at(4).toInt() + 1)};
    const auto group = identity.at(2).toString();
    const auto title = identity.at(3).toString();
    const auto preset = identity.at(6).toString();
    const int peerIndex = identity.at(5).toInt();
    if (!group.isEmpty()) details.append(i18nc("Tab group name", "group %1", group));
    if (!title.isEmpty()) details.append(i18nc("Custom tab title", "title %1", title));
    if (peerIndex > 0) details.append(i18nc("Peer number inside a pane", "peer %1", peerIndex + 1));
    if (identity.at(8).toBool()) {
        details.append(identity.at(9).toString() + QLatin1Char('@') + identity.at(10).toString() + QLatin1Char(':')
            + QString::number(identity.at(11).toInt()));
        const auto alias = identity.at(12).toString();
        if (!alias.isEmpty()) details.append(i18nc("SSH alias", "alias %1", alias));
    } else {
        details.append(i18nc("Local terminal recipient", "local shell"));
    }
    if (!preset.isEmpty()) details.append(i18nc("Terminal preset name", "preset %1", preset));
    const auto container = identity.at(7).toString();
    if (!container.isEmpty()) details.append(i18nc("Container identifier", "container %1", container));
    return details.join(QStringLiteral(" · "));
}

bool validInputRecipientSetName(const QString &name)
{
    const auto cleanName = name.simplified();
    return !cleanName.isEmpty() && cleanName == name && cleanName.size() <= 40 && WorkflowStore::validText(cleanName)
        && !cleanName.contains(QLatin1Char('\n')) && !cleanName.contains(QLatin1Char('\r'))
        && !cleanName.contains(QLatin1Char('\t'));
}

bool validInputRecipientTargetKeys(const QStringList &targetKeys)
{
    if (targetKeys.isEmpty() || targetKeys.size() > TabModel::MaxInputBroadcastRecipients) return false;
    QSet<QString> uniqueKeys;
    for (const auto &key : targetKeys) {
        if (!validInputRecipientTargetKey(key) || uniqueKeys.contains(key)) return false;
        uniqueKeys.insert(key);
    }
    return true;
}

QString inputRevision(const TerminalSession &session)
{
    const auto bytes = QJsonDocument(QJsonArray{session.id().toString(QUuid::WithoutBraces), QString::number(session.processId()),
                                               QString::number(session.foregroundCommandId()), session.workingDirectory(),
                                               session.executable(), session.currentPresetName(), session.contextRevision()}).toJson(QJsonDocument::Compact);
    return revisionOf(bytes);
}

QString inputIdentityRevision(const TerminalSession &session)
{
    const auto bytes = QJsonDocument(QJsonArray{session.id().toString(QUuid::WithoutBraces), QString::number(session.processId()),
                                               session.workingDirectory(), session.executable(), QJsonArray::fromStringList(session.arguments()),
                                               session.currentPresetName(), session.contextRevision(), session.hasSshInfo(),
                                               session.sshUserName(), session.sshHostName(), session.sshOriginalHostName(),
                                               session.sshPort(), session.sshRemoteCommand(), session.launchContainerId()})
                           .toJson(QJsonDocument::Compact);
    return revisionOf(bytes);
}

QString inputBroadcastRevision(const TerminalSession &session)
{
    const auto bytes = QJsonDocument(QJsonArray{inputIdentityRevision(session), static_cast<int>(session.state()),
                                               session.privatePane(), session.privilegeBoundary(), session.foregroundHelper(),
                                               session.isReadOnly(), session.alternateScreen(), session.inputBuffering(),
                                               QString::number(session.bufferedInputBytes())})
                           .toJson(QJsonDocument::Compact);
    return revisionOf(bytes);
}

QString oneShotInputBlocker(const TerminalSession &session, bool allowPendingInput = false)
{
    if (session.hasSshInfo()) return inputBroadcastBlocker(session);
    return groupInputBlocker(session, allowPendingInput);
}

QString oneShotInputRevision(const TerminalSession &session)
{
    return session.hasSshInfo() ? inputBroadcastRevision(session) : inputRevision(session);
}

QVariantMap reviewLayout(const QByteArray &bytes, const QString &name, TerminalPresets *presets)
{
    const auto failure = [] {
        return QVariantMap{{QStringLiteral("valid"), false}};
    };
    const auto layout = QJsonDocument::fromJson(bytes).object();
    const auto entries = layout.value(QStringLiteral("tabs")).toArray();
    if (bytes.isEmpty() || layout.value(QStringLiteral("version")).toInt() != 1 || entries.isEmpty()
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
        QList<QJsonObject> leaves;
        if (!decodePane(value.toObject().value(QStringLiteral("tree")).toObject(), leaves, 0, remaining)) {
            return failure();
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
    if (bytes.isEmpty() || bytes.size() > MaxLayoutBytes || layout.value(QStringLiteral("version")).toInt() != 1
        || tabs.isEmpty() || tabs.size() > MaxLayoutTabs || (!name.isEmpty() && !WorkflowStore::validName(name))) return std::nullopt;
    QJsonArray sanitized;
    int remaining = MaxLayoutPanes;
    for (const auto &item : tabs) {
        const auto entry = item.toObject();
        const auto title = entry.value(QStringLiteral("title")).toString();
        if (title.size() > 128 || !WorkflowStore::validText(title)) return std::nullopt;
        const int before = remaining;
        const auto tree = portablePane(entry.value(QStringLiteral("tree")).toObject(), 0, remaining);
        if (!tree) return std::nullopt;
        const int count = before - remaining;
        if (count <= 0) return std::nullopt;
        const int active = qBound(0, entry.value(QStringLiteral("active")).toInt(), count - 1);
        const auto group = entry.value(QStringLiteral("group")).toString();
        if (group.size() > 48 || (!group.isEmpty() && !WorkflowStore::validName(group))
            || (entry.contains(QStringLiteral("collapsed")) && !entry.value(QStringLiteral("collapsed")).isBool())
            || (!entry.value(QStringLiteral("pinned")).isUndefined() && !entry.value(QStringLiteral("pinned")).isBool())) return std::nullopt;
        const auto launchTitle = entry.value(QStringLiteral("launchTitle")).toString();
        const auto color = entry.value(QStringLiteral("tabColor")).toString();
        const auto icon = entry.value(QStringLiteral("customIcon")).toString();
        for (const auto &key : {QStringLiteral("launchTitle"), QStringLiteral("tabColor"), QStringLiteral("customIcon")}) {
            if (entry.contains(key) && !entry.value(key).isString()) return std::nullopt;
        }
        if (launchTitle.size() > 128 || !WorkflowStore::validText(launchTitle)
            || !TerminalTab::validTabColor(color) || !TerminalTab::validTabIcon(icon)) return std::nullopt;
        sanitized.append(QJsonObject{{QStringLiteral("title"), title}, {QStringLiteral("launchTitle"), launchTitle},
            {QStringLiteral("tabColor"), color}, {QStringLiteral("customIcon"), icon}, {QStringLiteral("active"), active}, {QStringLiteral("tree"), *tree},
            {QStringLiteral("collapsed"), entry.value(QStringLiteral("collapsed")).toBool()},
            {QStringLiteral("group"), group}, {QStringLiteral("pinned"), entry.value(QStringLiteral("pinned")).toBool()}});
    }
    return QJsonObject{{QStringLiteral("version"), 1}, {QStringLiteral("name"), name},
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
                                     QHash<QString, QVariantMap> &choices, TerminalPresets *presets)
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
        ++kept;
        return tree;
    }
    const auto first = choosePane(tree.value(QStringLiteral("first")).toObject(), tab, pane, kept, oldActive, newActive, choices, presets);
    const auto second = choosePane(tree.value(QStringLiteral("second")).toObject(), tab, pane, kept, oldActive, newActive, choices, presets);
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
        const auto tree = choosePane(tab.value(QStringLiteral("tree")).toObject(), ++tabNumber, pane, kept,
                                     tab.value(QStringLiteral("active")).toInt(), newPane, choices, presets);
        if (!tree) return std::nullopt;
        if (tree->isEmpty()) continue;
        if (tabNumber - 1 == oldActive) newActive = static_cast<int>(tabs.size());
        tab.insert(QStringLiteral("tree"), *tree);
        tab.insert(QStringLiteral("active"), qBound(0, newPane >= 0 ? newPane : tab.value(QStringLiteral("active")).toInt(), kept - 1));
        tabs.append(tab);
    }
    if (tabs.isEmpty() || !choices.isEmpty()) return std::nullopt;
    const auto bytes = QJsonDocument(QJsonObject{{QStringLiteral("version"), 1}, {QStringLiteral("name"), name},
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
                                             bool hold = false, bool sshReconnect = false, bool startImmediately = false)
{
    auto session = std::make_unique<TerminalSession>(settings, presets);

    if (!session->setCurrentPreset(presetName.isEmpty() ? presets->defaultPresetName() : presetName)) {
        return {};
    }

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

    if (!request.elevationRequest.isEmpty()) session->markElevationRequest(request.elevationRequest);
    session->setHoldOpen(hold);
    if(sshReconnect)session->setSshReconnect(launch);
    if (startImmediately) {
        if (!session->start(launch)) {
            return {};
        }
    } else {
        QTimer::singleShot(0, session.get(), [target = session.get(), launch] {
            target->start(launch);
        });
    }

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
    connect(m_settings, &TerminalSettings::groupInputCommandHistoryChanged, this, &TabModel::groupCommandHistoryChanged);
    connect(m_settings, &TerminalSettings::savedInputRecipientSetsChanged, this, &TabModel::savedInputRecipientSetsChanged);
    connect(this, &TabModel::currentSessionChanged, this, &TabModel::clearVisibleUnreadOutput);
    connect(this, &TabModel::currentSessionChanged, this, [this] {
        if (inputBroadcastActive()) (void)validateInputBroadcast();
    });
    m_recoveryTimer.setSingleShot(true);
    m_recoveryTimer.setInterval(1500);
    connect(&m_recoveryTimer, &QTimer::timeout, this, &TabModel::writeRecoverySnapshot);
    connect(this, &TabModel::countChanged, this, &TabModel::scheduleRecoverySnapshot);
    connect(this, &TabModel::currentIndexChanged, this, &TabModel::scheduleRecoverySnapshot);
    connect(this, &TabModel::currentSessionChanged, this, &TabModel::scheduleRecoverySnapshot);
}

TabModel::~TabModel()
{
    cancelLocalScan();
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
                                {QStringLiteral("tabColor"), tab->tabColor()}, {QStringLiteral("customIcon"), tab->customIcon()},
                                {QStringLiteral("collapsed"), m_collapsedGroups.contains(tab->group())},
                                {QStringLiteral("group"), tab->group()},
                                {QStringLiteral("pinned"), tab->pinned()},
                                {QStringLiteral("active"), tab->sessions().indexOf(tab->currentSession())},
                                {QStringLiteral("tree"), tree}});
    }
    const auto bytes = QJsonDocument(QJsonObject{{QStringLiteral("version"), 1}, {QStringLiteral("name"), QString{}},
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
        // Explicitly selecting the already-current tab after returning to its
        // window does not otherwise produce a currentSessionChanged signal.
        if (auto *session = currentSession(); session && session->bellPending()) {
            session->setAttention(false);
        }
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
        for (auto *session : tab->sessions()) {
            const auto host = session->hasSshInfo() ? session->sshHostName() : session->localHostName();
            const QString tabTitle = tab->title();
            const QString paneTitle = session->title();
            const QString label = tabTitle == paneTitle ? tabTitle : tabTitle + QStringLiteral(" / ") + paneTitle;
            const QString context = host + QStringLiteral(" · ") + session->workingDirectory();
            result.append(QVariantMap{{QStringLiteral("id"), session->id().toString(QUuid::WithoutBraces)},
                                      {QStringLiteral("session"), QVariant::fromValue(session)},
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

QVariantList TabModel::workgroupRecipes() const
{
    return WorkflowStore::workgroupRecipes();
}

bool TabModel::saveWorkgroupRecipe(const QString &name, const QVariantList &sessions, const QString &revision,
                                   bool autoReviewWhenIdle, bool autoSendClippingsWhenIdle,
                                   const QStringList &mainToolbarItems, bool configureMainToolbar,
                                   const QVariantMap &mainToolbarShortcuts, const QString &mainFileCommand,
                                   const QString &mainUsageCommand, int mainUsageInterval)
{
    if (currentSession() && currentSession()->privatePane()) return false;
    const bool saved = WorkflowStore::saveWorkgroupRecipe(name, sessions, revision, autoReviewWhenIdle,
        autoSendClippingsWhenIdle, mainToolbarItems, configureMainToolbar, mainToolbarShortcuts, mainFileCommand,
        mainUsageCommand, mainUsageInterval);
    if (saved) {
        Q_EMIT workgroupsChanged();
        Q_EMIT workgroupChanged();
    }
    return saved;
}

bool TabModel::removeWorkgroupRecipe(const QString &name, const QString &revision)
{
    if (currentSession() && currentSession()->privatePane()) return false;
    const bool removed = WorkflowStore::removeWorkgroupRecipe(name, revision);
    if (removed) {
        Q_EMIT workgroupsChanged();
        Q_EMIT workgroupChanged();
    }
    return removed;
}

QString TabModel::activeWorkgroup(TerminalSession *session) const
{
    if (!session) session = currentSession();
    for (const auto &workgroup : m_workgroups) {
        if (workgroup.main == session || std::ranges::any_of(workgroup.companions, [session](const auto &companion) {
                return companion == session;
            })) return workgroup.name;
    }
    return {};
}

QStringList TabModel::workgroupToolbarItems(TerminalSession *session) const
{
    if (!session || session->privatePane()) return {};
    const auto it = std::ranges::find_if(m_workgroups, [session](const ActiveWorkgroup &workgroup) {
        return workgroup.main == session || std::ranges::any_of(workgroup.companions, [session](const auto &companion) {
            return companion == session;
        });
    });
    if (it == m_workgroups.end()) return {};
    if (it->main == session) return it->mainToolbarItems;
    const auto toolbar = std::ranges::find_if(it->sessionToolbarItems, [session](const ActiveWorkgroup::SessionToolbarItems &entry) {
        return entry.session == session;
    });
    return toolbar == it->sessionToolbarItems.end() ? QStringList{} : toolbar->items;
}

QVariantMap TabModel::workgroupUsageGauge(TerminalSession *session) const
{
    if (!session) session = currentSession();
    if (!session || session->privatePane())
        return {{QStringLiteral("bars"), QVariantList{}},
                {QStringLiteral("error"), QStringLiteral("Usage is unavailable in a private pane.")},
                {QStringLiteral("running"), false}};
    for (const auto &workgroup : m_workgroups) {
        std::shared_ptr<WorkgroupUsageGaugeState> state;
        if (workgroup.main == session) state = workgroup.mainUsageGauge;
        else {
            const auto toolbar = std::ranges::find_if(workgroup.sessionToolbarItems,
                [session](const ActiveWorkgroup::SessionToolbarItems &entry) { return entry.session == session; });
            if (toolbar != workgroup.sessionToolbarItems.end()) state = toolbar->usageGauge;
        }
        if (state) return state->result;
    }
    return {{QStringLiteral("bars"), QVariantList{}},
            {QStringLiteral("error"), QStringLiteral("Usage gauge is not enabled for this Workgroup session.")},
            {QStringLiteral("running"), false}};
}

void TabModel::refreshWorkgroupUsageGauge(TerminalSession *session)
{
    if (!session) session = currentSession();
    if (!session || session->privatePane()) return;
    runWorkgroupUsageGauge(session);
}

std::shared_ptr<WorkgroupUsageGaugeState> TabModel::startWorkgroupUsageGauge(TerminalSession *session,
                                                                              const QString &command, int interval)
{
    auto state = std::make_shared<WorkgroupUsageGaugeState>();
    state->session = session;
    state->command = command;
    state->interval = qBound(5, interval, 3600);
    state->pollTimer.setInterval(state->interval * 1000);
    state->pollTimer.setTimerType(Qt::CoarseTimer);
    state->timeoutTimer.setSingleShot(true);
    state->timeoutTimer.setInterval(40000);
    const QPointer<TerminalSession> guardedSession{session};
    connect(&state->pollTimer, &QTimer::timeout, this, [this, guardedSession] {
        if (guardedSession) runWorkgroupUsageGauge(guardedSession.data());
    });
    const std::weak_ptr<WorkgroupUsageGaugeState> weakState = state;
    connect(session, &TerminalSession::privatePaneChanged, this, [this, guardedSession, weakState] {
        const auto state = weakState.lock();
        if (!state || !guardedSession) return;
        if (guardedSession->privatePane()) {
            state->pollTimer.stop();
            state->output.clear();
            state->privacyInterrupted = state->process.state() != QProcess::NotRunning;
            if (state->privacyInterrupted) state->process.kill();
            state->result = {{QStringLiteral("bars"), QVariantList{}},
                {QStringLiteral("error"), QStringLiteral("Usage is unavailable in a private pane.")},
                {QStringLiteral("running"), false}};
        } else {
            state->pollTimer.start();
            runWorkgroupUsageGauge(guardedSession.data());
        }
        Q_EMIT workgroupUsageGaugeChanged(guardedSession.data());
    });
    connect(&state->process, &QProcess::readyReadStandardOutput, this, [weakState] {
        const auto state = weakState.lock();
        if (!state) return;
        const QByteArray chunk = state->process.readAllStandardOutput();
        constexpr qsizetype MaxOutputBytes = 16 * 1024;
        if (chunk.size() > MaxOutputBytes - state->output.size()) {
            state->outputTooLarge = true;
            state->process.kill();
            return;
        }
        state->output.append(chunk);
    });
    connect(&state->timeoutTimer, &QTimer::timeout, this, [weakState] {
        const auto state = weakState.lock();
        if (!state) return;
        if (state->process.state() == QProcess::NotRunning) return;
        state->timedOut = true;
        state->process.kill();
    });
    connect(&state->process, &QProcess::finished, this,
        [this, weakState](int exitCode, QProcess::ExitStatus exitStatus) {
            const auto state = weakState.lock();
            if (!state) return;
            state->running = false;
            state->timeoutTimer.stop();
            if (state->privacyInterrupted) {
                state->privacyInterrupted = false;
                state->output.clear();
                if (state->session && !state->session->privatePane()) {
                    const QPointer<TerminalSession> session = state->session;
                    QTimer::singleShot(0, this, [this, session] {
                        if (session) runWorkgroupUsageGauge(session.data());
                    });
                    return;
                }
            }
            if (!state->session || state->session->privatePane()) {
                state->output.clear();
                state->result = {{QStringLiteral("bars"), QVariantList{}},
                    {QStringLiteral("error"), QStringLiteral("Usage is unavailable in a private pane.")},
                    {QStringLiteral("running"), false}};
                if (state->session) Q_EMIT workgroupUsageGaugeChanged(state->session.data());
                return;
            }
            state->pollTimer.start();
            QVariantMap result;
            if (state->timedOut) {
                result = {{QStringLiteral("bars"), QVariantList{}},
                          {QStringLiteral("error"), QStringLiteral("Usage command took longer than 40 seconds and was stopped.")}};
            } else if (state->outputTooLarge) {
                result = {{QStringLiteral("bars"), QVariantList{}},
                          {QStringLiteral("error"), QStringLiteral("Usage command returned oversized output.")}};
            } else if (exitStatus != QProcess::NormalExit || exitCode != 0) {
                result = {{QStringLiteral("bars"), QVariantList{}},
                          {QStringLiteral("error"), QStringLiteral("Usage command failed with exit code %1.").arg(exitCode)}};
            } else {
                result = WorkflowStore::parseWorkgroupUsageOutput(state->output);
            }
            result.insert(QStringLiteral("running"), false);
            result.insert(QStringLiteral("updatedAt"), QDateTime::currentDateTime().toString(Qt::ISODate));
            state->result = std::move(result);
            if (state->session) Q_EMIT workgroupUsageGaugeChanged(state->session.data());
        });
    connect(&state->process, &QProcess::errorOccurred, this,
        [this, weakState](QProcess::ProcessError error) {
            const auto state = weakState.lock();
            if (!state) return;
            if (error != QProcess::FailedToStart) return;
            state->running = false;
            state->timeoutTimer.stop();
            state->pollTimer.start();
            state->result = {{QStringLiteral("bars"), QVariantList{}},
                {QStringLiteral("error"), QStringLiteral("Could not start the local usage command.")},
                {QStringLiteral("running"), false},
                {QStringLiteral("updatedAt"), QDateTime::currentDateTime().toString(Qt::ISODate)}};
            if (state->session) Q_EMIT workgroupUsageGaugeChanged(state->session.data());
        });
    state->pollTimer.start();
    QTimer::singleShot(0, this, [this, guardedSession] {
        if (guardedSession) runWorkgroupUsageGauge(guardedSession.data());
    });
    return state;
}

void TabModel::runWorkgroupUsageGauge(TerminalSession *session)
{
    if (!session || session->privatePane()) return;
    std::shared_ptr<WorkgroupUsageGaugeState> state;
    for (const auto &workgroup : m_workgroups) {
        if (workgroup.main == session) state = workgroup.mainUsageGauge;
        else {
            const auto toolbar = std::ranges::find_if(workgroup.sessionToolbarItems,
                [session](const ActiveWorkgroup::SessionToolbarItems &entry) { return entry.session == session; });
            if (toolbar != workgroup.sessionToolbarItems.end()) state = toolbar->usageGauge;
        }
        if (state) break;
    }
    if (!state || state->running || state->process.state() != QProcess::NotRunning) return;
    if (session->hasSshInfo() || !session->launchContainerId().isEmpty()) {
        state->result = {{QStringLiteral("bars"), QVariantList{}},
            {QStringLiteral("error"), QStringLiteral("The Claude usage command is available for local Workgroup sessions only.")},
            {QStringLiteral("running"), false}};
        Q_EMIT workgroupUsageGaugeChanged(session);
        return;
    }
    state->output.clear();
    state->timedOut = false;
    state->outputTooLarge = false;
    state->running = true;
    state->result.insert(QStringLiteral("running"), true);
    state->result.insert(QStringLiteral("error"), QString{});
    Q_EMIT workgroupUsageGaugeChanged(session);
    state->process.setProcessChannelMode(QProcess::SeparateChannels);
    state->process.setStandardInputFile(QProcess::nullDevice());
    state->process.setStandardErrorFile(QProcess::nullDevice());
    const QString shell = QStandardPaths::findExecutable(QStringLiteral("sh")).isEmpty()
        ? QStringLiteral("/bin/sh") : QStandardPaths::findExecutable(QStringLiteral("sh"));
    const QString command = state->command.trimmed().isEmpty() ? QStringLiteral("claude -p /usage") : state->command;
    const QString directory = session->workingDirectory().isEmpty() ? session->initialDirectory() : session->workingDirectory();
    if (!directory.isEmpty() && QDir(directory).exists()) state->process.setWorkingDirectory(directory);
    state->process.start(shell, {QStringLiteral("-lc"), command});
    state->timeoutTimer.start();
}

bool TabModel::workgroupAutoReviewWhenIdle(TerminalSession *session) const
{
    if (!session || session->privatePane()) return false;
    const auto it = std::ranges::find_if(m_workgroups, [session](const ActiveWorkgroup &workgroup) {
        return workgroup.main == session;
    });
    return it != m_workgroups.end() && it->autoReviewWhenIdle;
}

bool TabModel::workgroupAutoSendClippingsWhenIdle(TerminalSession *session) const
{
    if (!session || session->privatePane()) return false;
    const auto it = std::ranges::find_if(m_workgroups, [session](const ActiveWorkgroup &workgroup) {
        return workgroup.reviewSession == session;
    });
    return it != m_workgroups.end() && it->autoSendClippingsWhenIdle;
}

bool TabModel::canSetWorkgroupAutoReviewWhenIdle(TerminalSession *session) const
{
    if (!session || session->privatePane()) return false;
    const auto it = std::ranges::find_if(m_workgroups, [session](const ActiveWorkgroup &workgroup) {
        return workgroup.main == session;
    });
    if (it == m_workgroups.end() || it->reviewPeers.size() != 1 || !it->main || !it->reviewSession) return false;
    const auto recipes = WorkflowStore::workgroupRecipes();
    const auto recipe = std::ranges::find_if(recipes, [it](const QVariant &entry) {
        const auto value = entry.toMap();
        return value.value(QStringLiteral("name")).toString() == it->name
            && value.value(QStringLiteral("revision")).toString() == it->recipeRevision;
    });
    if (recipe == recipes.cend()) return false;
    if (it->autoReviewWhenIdle) return true;
    const auto *main = it->main.data();
    const auto *review = it->reviewSession.data();
    return !main->privatePane() && !main->isReadOnly() && !main->hasSshInfo() && main->launchContainerId().isEmpty()
        && main->state() == Session::State::Running && !review->privatePane() && !review->isReadOnly()
        && review->state() == Session::State::Running;
}

bool TabModel::canSetWorkgroupAutoSendClippingsWhenIdle(TerminalSession *session) const
{
    if (!session || session->privatePane()) return false;
    const auto it = std::ranges::find_if(m_workgroups, [session](const ActiveWorkgroup &workgroup) {
        return workgroup.reviewSession == session;
    });
    if (it == m_workgroups.end() || it->reviewPeers.size() != 1 || !it->main || !it->reviewSession) return false;
    const auto recipes = WorkflowStore::workgroupRecipes();
    const auto recipe = std::ranges::find_if(recipes, [it](const QVariant &entry) {
        const auto value = entry.toMap();
        return value.value(QStringLiteral("name")).toString() == it->name
            && value.value(QStringLiteral("revision")).toString() == it->recipeRevision;
    });
    if (recipe == recipes.cend()) return false;
    if (it->autoSendClippingsWhenIdle) return true;
    const auto *main = it->main.data();
    const auto *review = it->reviewSession.data();
    return !main->privatePane() && !main->isReadOnly() && main->state() == Session::State::Running
        && !review->privatePane() && !review->isReadOnly() && review->state() == Session::State::Running;
}

bool TabModel::setWorkgroupAutoReviewWhenIdle(TerminalSession *session, bool enabled)
{
    return setWorkgroupAutomaticOption(session, true, enabled);
}

bool TabModel::setWorkgroupAutoSendClippingsWhenIdle(TerminalSession *session, bool enabled)
{
    return setWorkgroupAutomaticOption(session, false, enabled);
}

bool TabModel::setWorkgroupAutomaticOption(TerminalSession *session, bool reviewOption, bool enabled)
{
    if (!session || session->privatePane()) return false;
    auto it = std::ranges::find_if(m_workgroups, [session, reviewOption](const ActiveWorkgroup &workgroup) {
        return reviewOption ? workgroup.main == session : workgroup.reviewSession == session;
    });
    if (it == m_workgroups.end() || it->reviewPeers.size() != 1 || !it->main || !it->reviewSession) return false;

    const auto recipes = WorkflowStore::workgroupRecipes();
    const auto recipeIt = std::ranges::find_if(recipes, [it](const QVariant &entry) {
        const auto value = entry.toMap();
        return value.value(QStringLiteral("name")).toString() == it->name;
    });
    if (recipeIt == recipes.cend()) return false;
    const auto recipe = recipeIt->toMap();
    if (recipe.value(QStringLiteral("revision")).toString() != it->recipeRevision) return false;

    if (enabled && !(reviewOption ? canSetWorkgroupAutoReviewWhenIdle(session)
                                  : canSetWorkgroupAutoSendClippingsWhenIdle(session))) return false;

    const bool storedValue = reviewOption ? recipe.value(QStringLiteral("autoReviewWhenIdle")).toBool()
                                          : recipe.value(QStringLiteral("autoSendClippingsWhenIdle")).toBool();
    if (storedValue == enabled) return true;
    const bool autoReview = reviewOption ? enabled : recipe.value(QStringLiteral("autoReviewWhenIdle")).toBool();
    const bool autoSend = reviewOption ? recipe.value(QStringLiteral("autoSendClippingsWhenIdle")).toBool() : enabled;
    if (!WorkflowStore::saveWorkgroupRecipe(it->name, recipe.value(QStringLiteral("sessions")).toList(), it->recipeRevision,
            autoReview, autoSend, recipe.value(QStringLiteral("mainToolbarItems")).toStringList(),
            recipe.contains(QStringLiteral("mainToolbarItems")), recipe.value(QStringLiteral("mainToolbarShortcuts")).toMap(),
            recipe.value(QStringLiteral("mainFileCommand")).toString())) return false;

    const auto updatedRecipes = WorkflowStore::workgroupRecipes();
    const auto updated = std::ranges::find_if(updatedRecipes, [it](const QVariant &entry) {
        return entry.toMap().value(QStringLiteral("name")).toString() == it->name;
    });
    if (updated == updatedRecipes.cend()) return false;
    it->recipeRevision = updated->toMap().value(QStringLiteral("revision")).toString();
    const auto *main = it->main.data();
    const auto *review = it->reviewSession.data();
    const bool reviewSupported = !main->privatePane() && !main->isReadOnly() && !main->hasSshInfo()
        && main->launchContainerId().isEmpty() && main->state() == Session::State::Running
        && !review->privatePane() && !review->isReadOnly() && review->state() == Session::State::Running;
    const bool clippingSupported = !main->privatePane() && !main->isReadOnly() && main->state() == Session::State::Running
        && !review->privatePane() && !review->isReadOnly() && review->state() == Session::State::Running;
    it->autoReviewWhenIdle = autoReview && reviewSupported;
    it->autoSendClippingsWhenIdle = autoSend && clippingSupported;
    Q_EMIT workgroupsChanged();
    Q_EMIT workgroupChanged();
    return true;
}

QVariantList TabModel::workgroupClippings(TerminalSession *session) const
{
    if (!session || session->privatePane() || session->state() != Session::State::Running) return {};
    const auto it = std::ranges::find_if(m_workgroups, [session](const ActiveWorkgroup &workgroup) {
        return workgroup.main == session || std::ranges::any_of(workgroup.companions, [session](const auto &companion) {
            return companion == session;
        });
    });
    if (it == m_workgroups.end()) return {};

    QVariantList result;
    if (it->clippingArchiveIndex >= 0 && it->clippingArchiveIndex < it->clippingArchives.size()) {
        const auto &archive = it->clippingArchives.at(it->clippingArchiveIndex);
        result.reserve(archive.clippings.size());
        for (const auto &clipping : archive.clippings) {
            if (clipping.source && clipping.source->privatePane()) continue;
            result.append(QVariantMap{{QStringLiteral("id"), clipping.id}, {QStringLiteral("type"), clipping.type},
                {QStringLiteral("title"), clipping.title},
                {QStringLiteral("detail"), clipping.detail}, {QStringLiteral("source"), clipping.sourceName},
                {QStringLiteral("sentToMain"), clipping.sentToMain}, {QStringLiteral("archived"), true}});
        }
        return result;
    }

    result.reserve(it->clippings.size());
    for (const auto &clipping : it->clippings) {
        if (!clipping.source || clipping.source->privatePane()) continue;
        const QString sourceName = clipping.source->customTitle().isEmpty() ? clipping.source->title() : clipping.source->customTitle();
        result.append(QVariantMap{{QStringLiteral("id"), clipping.id}, {QStringLiteral("type"), clipping.type},
            {QStringLiteral("title"), clipping.title},
            {QStringLiteral("detail"), clipping.detail}, {QStringLiteral("source"), sourceName},
            {QStringLiteral("sentToMain"), clipping.sentToMain}, {QStringLiteral("archived"), false}});
    }
    return result;
}

void TabModel::restoreWorkgroupClippingArchives(ActiveWorkgroup &workgroup) const
{
    const auto archived = WorkflowStore::workgroupClippingArchives(workgroup.name, workgroup.recipeRevision);
    workgroup.clippingArchives.clear();
    workgroup.clippingArchives.reserve(archived.size());
    for (const auto &rawArchive : archived) {
        const auto value = rawArchive.toMap();
        ActiveWorkgroup::ClippingArchive archive;
        archive.id = value.value(QStringLiteral("id")).toString();
        archive.archivedAt = value.value(QStringLiteral("archivedAt")).toString();
        for (const auto &rawClipping : value.value(QStringLiteral("clippings")).toList()) {
            const auto clipping = rawClipping.toMap();
            archive.clippings.append({clipping.value(QStringLiteral("id")).toString(),
                clipping.value(QStringLiteral("type")).toString(), clipping.value(QStringLiteral("title")).toString(),
                clipping.value(QStringLiteral("detail")).toString(), clipping.value(QStringLiteral("source")).toString(),
                {}, clipping.value(QStringLiteral("sentToMain")).toBool()});
        }
        if (!archive.clippings.isEmpty()) workgroup.clippingArchives.append(std::move(archive));
    }
    workgroup.clippingArchiveIndex = -1;
}

bool TabModel::persistWorkgroupClippingArchives(const ActiveWorkgroup &workgroup) const
{
    if (workgroup.clippingArchives.isEmpty())
        return WorkflowStore::removeWorkgroupClippingArchives(workgroup.name);
    QVariantList archives;
    archives.reserve(workgroup.clippingArchives.size());
    for (const auto &archive : workgroup.clippingArchives) {
        QVariantList clippings;
        clippings.reserve(archive.clippings.size());
        for (const auto &clipping : archive.clippings) {
            if (clipping.source && clipping.source->privatePane()) continue;
            clippings.append(QVariantMap{{QStringLiteral("id"), clipping.id},
                {QStringLiteral("type"), clipping.type}, {QStringLiteral("title"), clipping.title},
                {QStringLiteral("detail"), clipping.detail}, {QStringLiteral("source"), clipping.sourceName},
                {QStringLiteral("sentToMain"), clipping.sentToMain}});
        }
        if (!clippings.isEmpty())
            archives.append(QVariantMap{{QStringLiteral("id"), archive.id},
                {QStringLiteral("archivedAt"), archive.archivedAt}, {QStringLiteral("clippings"), clippings}});
    }
    return archives.isEmpty() ? WorkflowStore::removeWorkgroupClippingArchives(workgroup.name)
        : WorkflowStore::saveWorkgroupClippingArchives(workgroup.name, workgroup.recipeRevision, archives);
}

QVariantMap TabModel::workgroupClippingArchiveStatus(TerminalSession *session) const
{
    if (!session || session->privatePane() || session->state() != Session::State::Running) return {};
    const auto it = std::ranges::find_if(m_workgroups, [session](const ActiveWorkgroup &workgroup) {
        return workgroup.main == session || std::ranges::any_of(workgroup.companions, [session](const auto &companion) {
            return companion == session;
        });
    });
    if (it == m_workgroups.end()) return {};
    return {{QStringLiteral("live"), it->clippingArchiveIndex < 0},
            {QStringLiteral("index"), it->clippingArchiveIndex < 0 ? 0 : it->clippingArchiveIndex + 1},
            {QStringLiteral("count"), it->clippingArchives.size()}};
}

QString TabModel::addWorkgroupClipping(TerminalSession *session, const QString &title, const QString &detail)
{
    return addTypedWorkgroupClipping(session, QStringLiteral("Note"), title, detail);
}

QString TabModel::addTypedWorkgroupClipping(TerminalSession *session, const QString &type, const QString &title, const QString &detail)
{
    if (!session || session->privatePane() || session->isReadOnly() || session->state() != Session::State::Running
        || type.isEmpty() || type != type.trimmed() || type.toUtf8().size() > 128 || type.contains(QLatin1Char('\n'))
        || type.contains(QLatin1Char('\r')) || !WorkflowStore::validText(type)
        || title.toUtf8().size() > 256 || title != title.trimmed() || title.contains(QLatin1Char('\n'))
        || title.contains(QLatin1Char('\r')) || detail.trimmed().isEmpty()
        || detail.toUtf8().size() > 8192 || !WorkflowStore::validText(title) || !WorkflowStore::validText(detail)) return {};
    auto it = std::ranges::find_if(m_workgroups, [session](const ActiveWorkgroup &workgroup) {
        return workgroup.main == session || std::ranges::any_of(workgroup.companions, [session](const auto &companion) {
            return companion == session;
        });
    });
    if (it == m_workgroups.end() || it->clippings.size() >= 100) return {};

    const QString id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    it->clippings.append({id, type, title, detail, session, false});
    Q_EMIT workgroupClippingsChanged(it->name);
    return id;
}

bool TabModel::removeWorkgroupClipping(TerminalSession *session, const QString &id)
{
    if (!session || session->privatePane() || id.isEmpty()) return false;
    auto it = std::ranges::find_if(m_workgroups, [session](const ActiveWorkgroup &workgroup) {
        return workgroup.main == session || std::ranges::any_of(workgroup.companions, [session](const auto &companion) {
            return companion == session;
        });
    });
    if (it == m_workgroups.end()) return false;
    const auto clipping = std::ranges::find_if(it->clippings, [&id](const ActiveWorkgroup::Clipping &entry) {
        return entry.id == id;
    });
    if (clipping == it->clippings.end()) return false;
    it->clippings.erase(clipping);
    Q_EMIT workgroupClippingsChanged(it->name);
    return true;
}

bool TabModel::archiveWorkgroupClippings(TerminalSession *session)
{
    if (!session || session->privatePane() || session->isReadOnly() || session->state() != Session::State::Running) return false;
    auto it = std::ranges::find_if(m_workgroups, [session](const ActiveWorkgroup &workgroup) {
        return workgroup.main == session || std::ranges::any_of(workgroup.companions, [session](const auto &companion) {
            return companion == session;
        });
    });
    if (it == m_workgroups.end() || it->clippings.isEmpty()) return false;

    constexpr qsizetype MaxArchives = 20;
    constexpr qsizetype MaxArchivedBytes = 256 * 1024;
    ActiveWorkgroup::ClippingArchive snapshot;
    snapshot.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    snapshot.archivedAt = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
    snapshot.clippings.reserve(it->clippings.size());
    qsizetype currentBytes = snapshot.id.toUtf8().size() + snapshot.archivedAt.toUtf8().size();
    for (const auto &clipping : it->clippings) {
        if (!clipping.source || clipping.source->privatePane()) continue;
        const QString sourceName = clipping.source->customTitle().isEmpty() ? clipping.source->title() : clipping.source->customTitle();
        snapshot.clippings.append({clipping.id, clipping.type, clipping.title, clipping.detail, sourceName, clipping.source, clipping.sentToMain});
        currentBytes += clipping.id.toUtf8().size() + clipping.type.toUtf8().size() + clipping.title.toUtf8().size()
            + clipping.detail.toUtf8().size() + sourceName.toUtf8().size();
    }
    if (snapshot.clippings.isEmpty() || currentBytes > MaxArchivedBytes) return false;

    auto archives = it->clippingArchives;
    qsizetype archiveBytes{0};
    for (const auto &archived : archives) {
        archiveBytes += archived.id.toUtf8().size() + archived.archivedAt.toUtf8().size();
        for (const auto &clipping : archived.clippings)
            archiveBytes += clipping.id.toUtf8().size() + clipping.type.toUtf8().size() + clipping.title.toUtf8().size()
                + clipping.detail.toUtf8().size() + clipping.sourceName.toUtf8().size();
    }

    while (!archives.isEmpty() && (archives.size() >= MaxArchives || archiveBytes + currentBytes > MaxArchivedBytes)) {
        archiveBytes -= archives.first().id.toUtf8().size() + archives.first().archivedAt.toUtf8().size();
        for (const auto &clipping : archives.first().clippings)
            archiveBytes -= clipping.id.toUtf8().size() + clipping.type.toUtf8().size() + clipping.title.toUtf8().size()
                + clipping.detail.toUtf8().size() + clipping.sourceName.toUtf8().size();
        archives.removeFirst();
    }

    archives.append(std::move(snapshot));
    ActiveWorkgroup candidate = *it;
    candidate.clippingArchives = archives;
    candidate.clippingArchiveIndex = -1;
    if (!persistWorkgroupClippingArchives(candidate)) return false;
    it->clippingArchives = std::move(archives);
    it->clippings.clear();
    it->clippingArchiveIndex = -1;
    Q_EMIT workgroupClippingsChanged(it->name);
    return true;
}

bool TabModel::previousWorkgroupClippingArchive(TerminalSession *session)
{
    if (!session || session->privatePane() || session->state() != Session::State::Running) return false;
    auto it = std::ranges::find_if(m_workgroups, [session](const ActiveWorkgroup &workgroup) {
        return workgroup.main == session || std::ranges::any_of(workgroup.companions, [session](const auto &companion) {
            return companion == session;
        });
    });
    if (it == m_workgroups.end() || it->clippingArchives.isEmpty()) return false;
    if (it->clippingArchiveIndex < 0) it->clippingArchiveIndex = it->clippingArchives.size() - 1;
    else if (it->clippingArchiveIndex > 0) --it->clippingArchiveIndex;
    else return false;
    Q_EMIT workgroupClippingsChanged(it->name);
    return true;
}

bool TabModel::nextWorkgroupClippingArchive(TerminalSession *session)
{
    if (!session || session->privatePane() || session->state() != Session::State::Running) return false;
    auto it = std::ranges::find_if(m_workgroups, [session](const ActiveWorkgroup &workgroup) {
        return workgroup.main == session || std::ranges::any_of(workgroup.companions, [session](const auto &companion) {
            return companion == session;
        });
    });
    if (it == m_workgroups.end() || it->clippingArchiveIndex < 0) return false;
    if (it->clippingArchiveIndex + 1 >= it->clippingArchives.size()) it->clippingArchiveIndex = -1;
    else ++it->clippingArchiveIndex;
    Q_EMIT workgroupClippingsChanged(it->name);
    return true;
}

bool TabModel::copyWorkgroupClippings(TerminalSession *session, const QStringList &ids) const
{
    QSet<QString> uniqueIds;
    for (const auto &id : ids) uniqueIds.insert(id);
    if (!session || session->privatePane() || session->state() != Session::State::Running || ids.isEmpty() || ids.size() > 100
        || uniqueIds.size() != ids.size()) return false;
    const auto rows = workgroupClippings(session);
    QStringList parts;
    for (const auto &id : ids) {
        const auto clipping = std::ranges::find_if(rows, [&id](const QVariant &entry) {
            return entry.toMap().value(QStringLiteral("id")).toString() == id;
        });
        if (clipping == rows.cend()) return false;
        const auto row = clipping->toMap();
        const auto title = row.value(QStringLiteral("title")).toString();
        const auto detail = row.value(QStringLiteral("detail")).toString();
        parts.append(title.isEmpty() ? detail : QStringLiteral("**%1**\n%2").arg(title, detail));
    }
    const QString text = parts.join(QStringLiteral("\n\n--\n\n"));
    if (text.toUtf8().size() > 32768 || !QGuiApplication::clipboard()) return false;
    QGuiApplication::clipboard()->setText(text, QClipboard::Clipboard);
    return true;
}

bool TabModel::sendWorkgroupClippings(TerminalSession *session, const QStringList &ids)
{
    QSet<QString> uniqueIds;
    for (const auto &id : ids) uniqueIds.insert(id);
    if (!session || session->privatePane() || session->state() != Session::State::Running || ids.isEmpty() || ids.size() > 100
        || uniqueIds.size() != ids.size()) return false;
    auto it = std::ranges::find_if(m_workgroups, [session](const ActiveWorkgroup &workgroup) {
        return workgroup.main == session || std::ranges::any_of(workgroup.companions, [session](const auto &companion) {
            return companion == session;
        });
    });
    if (it == m_workgroups.end() || !it->main || it->main->privatePane() || it->main->isReadOnly()
        || it->main->state() != Session::State::Running) return false;
    const auto rows = workgroupClippings(session);
    QStringList parts;
    QList<QString> selected;
    for (const auto &id : ids) {
        const auto clipping = std::ranges::find_if(rows, [&id](const QVariant &entry) {
            return entry.toMap().value(QStringLiteral("id")).toString() == id;
        });
        if (clipping == rows.cend()) return false;
        const auto row = clipping->toMap();
        const auto title = row.value(QStringLiteral("title")).toString();
        const auto detail = row.value(QStringLiteral("detail")).toString();
        parts.append(title.isEmpty() ? detail : QStringLiteral("**%1**\n%2").arg(title, detail));
        selected.append(id);
    }
    const QString text = parts.join(QStringLiteral("\n\n--\n\n"));
    if (text.toUtf8().size() > 32768 || !it->main->pasteApprovedText(text)) return false;
    if (it->clippingArchiveIndex < 0) {
        for (auto &clipping : it->clippings) if (selected.contains(clipping.id)) clipping.sentToMain = true;
    }
    Q_EMIT workgroupClippingsChanged(it->name);
    return true;
}

void TabModel::requestWorkgroupClippings(TerminalSession *session)
{
    if (!session) session = currentSession();
    if (session && !session->privatePane() && !activeWorkgroup(session).isEmpty()) Q_EMIT workgroupClippingsRequested(session);
}

void TabModel::requestWorkgroupReviewPrompt(TerminalSession *session)
{
    if (!session) session = currentSession();
    if (!session || session->privatePane()) return;
    const auto it = std::ranges::find_if(m_workgroups, [session](const ActiveWorkgroup &workgroup) {
        return workgroup.main == session || std::ranges::any_of(workgroup.companions, [session](const auto &companion) {
            return companion == session;
        });
    });
    if (it != m_workgroups.end() && it->main && !it->main->privatePane())
        Q_EMIT workgroupReviewPromptRequested(it->main, it->name);
}

QVariantList TabModel::activePeerShortcuts() const
{
    QVariantList result;
    for (const auto &workgroup : m_workgroups) {
        for (const auto &shortcut : workgroup.peerShortcuts) {
            if (!shortcut.session || !std::ranges::contains(workgroup.companions, shortcut.session)) continue;
            result.append(QVariantMap{
                {QStringLiteral("session"), QVariant::fromValue(shortcut.session.data())},
                {QStringLiteral("sequence"), shortcut.sequence},
            });
        }
    }
    return result;
}

QVariantList TabModel::activeWorkgroupToolbarShortcuts() const
{
    QVariantList result;
    const auto append = [&result](TerminalSession *session, const QStringList &items, const QVariantMap &shortcuts) {
        if (!session || session->privatePane() || !items.contains(QStringLiteral("git-navigator"))) return;
        for (auto item = shortcuts.cbegin(); item != shortcuts.cend(); ++item) {
            if (item.key() != QLatin1String("git-previous") && item.key() != QLatin1String("git-next")
                && item.key() != QLatin1String("git-refresh")) continue;
            result.append(QVariantMap{{QStringLiteral("session"), QVariant::fromValue(session)},
                {QStringLiteral("action"), item.key()}, {QStringLiteral("sequence"), item.value().toString()}});
        }
    };
    for (const auto &workgroup : m_workgroups) {
        if (workgroup.main && workgroupGitSupported(workgroup.main))
            append(workgroup.main, workgroup.mainToolbarItems, workgroup.mainToolbarShortcuts);
        for (const auto &toolbar : workgroup.sessionToolbarItems) {
            if (toolbar.session && workgroupGitSupported(toolbar.session))
                append(toolbar.session, toolbar.items, toolbar.shortcuts);
        }
    }
    return result;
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
    if (kind == QLatin1String("workgroups")) return Kind::Workgroups;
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

QVariantList TabModel::filterSshHosts(const QString &groupPath, const QString &tagQuery) const
{
    return WorkflowStore::filterSshHosts(groupPath, tagQuery);
}

QStringList TabModel::sshGroupPaths() const
{
    return WorkflowStore::sshGroupPaths();
}

QVariantMap TabModel::sshGroupSettings(const QString &groupPath) const
{
    return WorkflowStore::sshGroupSettings(groupPath);
}

QVariantMap TabModel::resolveSshSettings(const QString &groupPath, const QString &userOverride, int portOverride,
                                         const QString &jumpHostOverride, const QString &destination,
                                         const QString &environmentRules, const QString &identityFileOverride,
                                         bool useDefaultIdentity, const QString &proxyType, const QString &proxyHost,
                                         int proxyPort, bool useDefaultProxy) const
{
    return WorkflowStore::resolveSshSettings(groupPath, userOverride, portOverride, jumpHostOverride, destination,
        environmentRules, identityFileOverride, useDefaultIdentity, proxyType, proxyHost, proxyPort, useDefaultProxy);
}

bool TabModel::validSshEnvironmentRules(const QString &rules) const
{
    return WorkflowStore::validSshEnvironmentRules(rules);
}

QString TabModel::canonicalSshIdentityFilePath(const QString &path) const
{
    return WorkflowStore::canonicalSshIdentityFilePath(path);
}

QString TabModel::canonicalSshProxyHost(const QString &host) const
{
    return WorkflowStore::canonicalSshProxyHost(host);
}

bool TabModel::sshProxyHelperAvailable() const
{
    return WorkflowStore::sshProxyHelperAvailable();
}

QStringList TabModel::sshAliases() const
{
    return WorkflowStore::sshAliases();
}

bool TabModel::saveSshHost(const QString &name, const QString &destination, const QString &groupPath, const QStringList &tags,
                           const QString &userOverride, int portOverride, const QString &jumpHostOverride,
                           const QString &environmentRules, const QString &identityFileOverride, bool useDefaultIdentity,
                           const QString &proxyType, const QString &proxyHost, int proxyPort, bool useDefaultProxy)
{
    return WorkflowStore::saveSshHost(name, destination, groupPath, tags, userOverride, portOverride, jumpHostOverride,
        environmentRules, identityFileOverride, useDefaultIdentity, proxyType, proxyHost, proxyPort, useDefaultProxy);
}

bool TabModel::saveSshGroupSettings(const QString &groupPath, const QString &user, int port, const QString &jumpHost,
                                    const QString &environmentRules, const QString &identityFile, bool useDefaultIdentity,
                                    const QString &proxyType, const QString &proxyHost, int proxyPort, bool useDefaultProxy)
{
    return WorkflowStore::saveSshGroupSettings(groupPath, user, port, jumpHost, environmentRules, identityFile,
        useDefaultIdentity, proxyType, proxyHost, proxyPort, useDefaultProxy);
}

bool TabModel::removeSshHost(const QString &name)
{
    return WorkflowStore::remove(WorkflowStore::Kind::Hosts, name);
}

QVariantMap TabModel::elevationSettings() const
{
    QSettings settings;
    return {{QStringLiteral("provider"), settings.value(QStringLiteral("Elevation/provider"), QStringLiteral("auto"))},
            {QStringLiteral("accent"), settings.value(QStringLiteral("Elevation/accent"), true)}};
}

QStringList TabModel::elevationCommand(const QString &provider, const QString &account, const QString &file) const
{
    return Elevation::command(provider, account, file);
}

bool TabModel::openElevation(const QString &provider, const QString &account, const QString &file,
                             bool split, bool accent, const QStringList &reviewed)
{
    const auto command = elevationCommand(provider, account, file);
    if (command.isEmpty() || command != reviewed || (split && !currentSession())) return false;
    const QString title = i18n("Local %1 → %2", file.isEmpty() ? QFileInfo(command.first()).fileName() : QStringLiteral("sudoedit"), account);
    const LaunchRequest request{.command = command, .directory = QDir::homePath(), .container = QString{}, .elevationRequest = title};
    const auto preset = TerminalPresets::builtinPresetName();
    const bool opened = split ? splitPane(currentSession(), Qt::RightEdge, request, preset)
                              : launchTab(request, preset, false, title);
    if (!opened) return false;
    QSettings settings;
    if (file.isEmpty()) settings.setValue(QStringLiteral("Elevation/provider"), provider);
    settings.setValue(QStringLiteral("Elevation/accent"), accent);
    for (const auto &pane : sessionSnapshot()) if (pane) pane->setElevationAccent(accent);
    return true;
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
bool TabModel::connectSshWithReconnectProfile(const QString &destination, const QString &user, int port,
                                              const QString &jumpHost, const QStringList &environment,
                                              const QString &identityFile, const QString &proxyType,
                                              const QString &proxyHost, int proxyPort)
{
    auto args = WorkflowStore::reconnectingSshCommand(destination, user, port, jumpHost, environment, identityFile,
        proxyType, proxyHost, proxyPort);
    if (args.isEmpty()) return false;
    const auto executable = QStandardPaths::findExecutable(args.first());
    if (executable.isEmpty()) return false;
    args[0] = executable;
    return launchTab({.command = args, .directory = QDir::homePath(), .container = QString{}},
        TerminalPresets::builtinPresetName(), true, i18nc("@title", "SSH: %1", destination), true);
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

bool TabModel::connectRemoteWithSshProfile(const QString &mode, const QString &destination, int localPort,
                                           const QString &targetHost, int targetPort, const QString &user,
                                           int sshPort, const QString &jumpHost, const QStringList &environment,
                                           const QString &identityFile, const QString &proxyType,
                                           const QString &proxyHost, int proxyPort)
{
    return launchProvider(WorkflowStore::remoteCommand(mode, destination, localPort, targetHost, targetPort,
        user, sshPort, jumpHost, environment, identityFile, proxyType, proxyHost, proxyPort),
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

void TabModel::cancelLocalScan()
{
    if (m_scanCancel) m_scanCancel->store(true);
    m_scanCancel.reset();
}

void TabModel::scanLocalFiles(const QString &directory, bool hidden, const QString &filter, const QString &cursor, bool previous)
{
    cancelLocalScan();
    const auto token = m_scanCancel = std::make_shared<std::atomic_bool>(false);
    auto *watcher = new QFutureWatcher<QVariantMap>(this);
    connect(watcher, &QFutureWatcher<QVariantMap>::finished, this, [this, token, watcher] {
        watcher->deleteLater();
        if (token != m_scanCancel) return;
        m_scanCancel.reset();
        Q_EMIT localFilesReady(watcher->result());
    });
    watcher->setFuture(QtConcurrent::run([directory, hidden, filter, cursor, previous, token] {
        return LocalFiles::list(directory, hidden, filter, cursor, previous, token.get());
    }));
}

QVariantMap TabModel::previewLocalFile(const QString &path) const
{
    return LocalFiles::preview(path);
}

QVariantMap TabModel::saveLocalFile(const QString &path, const QString &revision, const QString &text)
{
    return LocalFiles::save(path, revision, text);
}

QVariantMap TabModel::saveLocalCopy(const QString &source, const QString &name, const QString &text, bool crlf, bool bom)
{
    return LocalFiles::saveCopy(source, name, text, crlf, bom);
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

QStringList TabModel::groupCommandHistory() const
{
    QStringList history = m_groupCommandHistory;
    for (const auto &command : m_settings->groupInputCommandHistory()) {
        if (history.size() >= GroupCommandHistoryLimit) break;
        if (!history.contains(command)) history.append(command);
    }
    return history;
}

bool TabModel::addGroupCommandToHistory(const QString &command, bool persistAcrossRestarts)
{
    if (command.isEmpty() || command.size() > 1024 || !validDraft(command) || command.contains(QLatin1Char('\n'))
        || command.contains(QLatin1Char('\r')) || command.contains(QLatin1Char('\t'))) {
        return false;
    }
    QStringList updated = m_groupCommandHistory;
    updated.removeAll(command);
    updated.prepend(command);
    while (updated.size() > GroupCommandHistoryLimit) updated.removeLast();
    if (updated != m_groupCommandHistory) {
        m_groupCommandHistory = std::move(updated);
        Q_EMIT groupCommandHistoryChanged();
    }
    return !persistAcrossRestarts || m_settings->rememberGroupInputCommandHistory(command);
}

bool TabModel::clearGroupCommandHistory()
{
    const auto before = groupCommandHistory();
    const bool persistentCleared = m_settings->clearGroupInputCommandHistory();
    m_groupCommandHistory.clear();
    if (groupCommandHistory() != before) Q_EMIT groupCommandHistoryChanged();
    return persistentCleared;
}

QVariantList TabModel::savedInputRecipientSets() const
{
    QVariantList result;
    result.reserve(SavedInputRecipientSetLimit);
    QSet<QString> seenNames;
    for (const auto &saved : m_savedInputRecipientSets)
    {
        result.append(QVariantMap{{QStringLiteral("name"), saved.name},
                                  {QStringLiteral("recipientIds"), saved.recipientIds},
                                  {QStringLiteral("targetKeys"), saved.targetKeys},
                                  {QStringLiteral("persistent"), saved.persistent}});
        seenNames.insert(saved.name.toCaseFolded());
        if (result.size() >= SavedInputRecipientSetLimit) return result;
    }
    for (const auto &raw : m_settings->savedInputRecipientSets()) {
        const auto saved = raw.toMap();
        const auto name = saved.value(QStringLiteral("name")).toString();
        if (seenNames.contains(name.toCaseFolded())) continue;
        result.append(saved);
        seenNames.insert(name.toCaseFolded());
        if (result.size() >= SavedInputRecipientSetLimit) break;
    }
    return result;
}

bool TabModel::exportInputRecipientSet(const QString &name, const QUrl &file) const
{
    const auto foldedName = name.simplified().toCaseFolded();
    const auto sets = savedInputRecipientSets();
    const auto it = std::ranges::find_if(sets, [&foldedName](const auto &raw) {
        return raw.toMap().value(QStringLiteral("name")).toString().toCaseFolded() == foldedName;
    });
    if (it == sets.cend()) return false;
    const auto saved = it->toMap();
    const auto cleanName = saved.value(QStringLiteral("name")).toString();
    const auto targetKeys = saved.value(QStringLiteral("targetKeys")).toStringList();
    if (!validInputRecipientSetName(cleanName) || !validInputRecipientTargetKeys(targetKeys)) return false;

    const auto path = externalLayoutPath(file);
    const QJsonObject document{{QStringLiteral("application"), QStringLiteral("kwiNG")},
                               {QStringLiteral("kind"), QStringLiteral("live-input-recipient-set")},
                               {QStringLiteral("version"), 1},
                               {QStringLiteral("name"), cleanName},
                               {QStringLiteral("targetKeys"), QJsonArray::fromStringList(targetKeys)}};
    return writeLayoutFile(path, QJsonDocument(document).toJson(QJsonDocument::Indented));
}

QVariantMap TabModel::previewInputRecipientSetImport(const QUrl &file) const
{
    const auto bytes = readPortableLayout(file);
    if (bytes.isEmpty()) return {{QStringLiteral("valid"), false}};
    QJsonParseError error;
    const auto document = QJsonDocument::fromJson(bytes, &error);
    if (error.error != QJsonParseError::NoError || !document.isObject()) return {{QStringLiteral("valid"), false}};
    const auto object = document.object();
    const auto name = object.value(QStringLiteral("name"));
    const auto rawTargetKeys = object.value(QStringLiteral("targetKeys"));
    if (object.size() != 5 || object.value(QStringLiteral("application")).toString() != QLatin1String("kwiNG")
        || object.value(QStringLiteral("kind")).toString() != QLatin1String("live-input-recipient-set")
        || !object.value(QStringLiteral("version")).isDouble() || object.value(QStringLiteral("version")).toInt(-1) != 1
        || !name.isString() || !rawTargetKeys.isArray()
        || !validInputRecipientSetName(name.toString())) {
        return {{QStringLiteral("valid"), false}};
    }
    QStringList targetKeys;
    for (const auto &rawTargetKey : rawTargetKeys.toArray()) {
        if (!rawTargetKey.isString()) return {{QStringLiteral("valid"), false}};
        targetKeys.append(rawTargetKey.toString());
    }
    if (!validInputRecipientTargetKeys(targetKeys)) return {{QStringLiteral("valid"), false}};

    QStringList summaries;
    summaries.reserve(targetKeys.size());
    for (const auto &targetKey : targetKeys) summaries.append(inputRecipientTargetSummary(targetKey));
    return {{QStringLiteral("valid"), true}, {QStringLiteral("name"), name.toString()},
            {QStringLiteral("targetKeys"), targetKeys}, {QStringLiteral("targetSummaries"), summaries}};
}

bool TabModel::importInputRecipientSet(const QString &name, const QStringList &targetKeys, bool persistAcrossRestarts)
{
    if (!validInputRecipientSetName(name) || !validInputRecipientTargetKeys(targetKeys)) return false;
    const auto foldedName = name.toCaseFolded();
    QSet<QString> existingNames;
    for (const auto &saved : m_savedInputRecipientSets) existingNames.insert(saved.name.toCaseFolded());
    for (const auto &raw : m_settings->savedInputRecipientSets())
        existingNames.insert(raw.toMap().value(QStringLiteral("name")).toString().toCaseFolded());
    if (existingNames.contains(foldedName) || existingNames.size() >= SavedInputRecipientSetLimit) return false;
    if (persistAcrossRestarts && !m_settings->saveInputRecipientSet(name, targetKeys)) return false;

    if (!persistAcrossRestarts) {
        m_savedInputRecipientSets.prepend(SavedInputRecipientSet{name, {}, targetKeys, false});
        Q_EMIT savedInputRecipientSetsChanged();
    }
    return true;
}

bool TabModel::saveInputRecipientSet(const QString &name, const QStringList &recipientIds, bool persistAcrossRestarts)
{
    const QString cleanName = name.simplified();
    if (name.contains(QLatin1Char('\n')) || name.contains(QLatin1Char('\r')) || name.contains(QLatin1Char('\t'))
        || cleanName.isEmpty() || cleanName.size() > 40 || !WorkflowStore::validText(cleanName)
        || cleanName.contains(QLatin1Char('\n')) || cleanName.contains(QLatin1Char('\r'))
        || cleanName.contains(QLatin1Char('\t')) || recipientIds.isEmpty() || recipientIds.size() > MaxInputBroadcastRecipients) {
        return false;
    }

    const auto sessions = sessionSnapshot();
    QSet<QUuid> seen;
    QStringList canonicalIds;
    QStringList targetKeys;
    canonicalIds.reserve(recipientIds.size());
    for (const auto &value : recipientIds) {
        const QUuid id(value);
        const auto it = std::ranges::find_if(sessions, [&id](const auto &session) { return session && session->id() == id; });
        if (id.isNull() || seen.contains(id) || it == sessions.cend() || !*it || (*it)->privatePane()
            || !inputBroadcastBlocker(**it).isEmpty()) {
            return false;
        }
        seen.insert(id);
        canonicalIds.append(id.toString(QUuid::WithoutBraces));
        auto *tab = tabForSession(it->data());
        const auto tabIndex = tab ? m_tabs.indexOf(tab) : -1;
        const auto targetKey = stableInputRecipientKey(**it, tab, tabIndex);
        if (targetKey.isEmpty()) return false;
        targetKeys.append(targetKey);
    }
    if (!validInputRecipientTargetKeys(targetKeys)) return false;

    const auto foldedName = cleanName.toCaseFolded();
    const auto durableSets = m_settings->savedInputRecipientSets();
    const bool hasDurableName = std::ranges::any_of(durableSets, [&foldedName](const auto &raw) {
        return raw.toMap().value(QStringLiteral("name")).toString().toCaseFolded() == foldedName;
    });
    if (hasDurableName && !persistAcrossRestarts) return false;
    const auto existing = std::ranges::find_if(m_savedInputRecipientSets, [&foldedName](const auto &saved) {
        return saved.name.toCaseFolded() == foldedName;
    });
    QSet<QString> existingNames;
    for (const auto &saved : m_savedInputRecipientSets) existingNames.insert(saved.name.toCaseFolded());
    for (const auto &raw : durableSets) existingNames.insert(raw.toMap().value(QStringLiteral("name")).toString().toCaseFolded());
    if (existing == m_savedInputRecipientSets.end() && !hasDurableName && existingNames.size() >= SavedInputRecipientSetLimit) return false;
    if (existing != m_savedInputRecipientSets.end() && existing == m_savedInputRecipientSets.begin()
        && existing->name == cleanName && existing->recipientIds == canonicalIds && existing->targetKeys == targetKeys
        && existing->persistent == persistAcrossRestarts) {
        return true;
    }

    if (persistAcrossRestarts && !m_settings->saveInputRecipientSet(cleanName, targetKeys)) return false;
    if (existing != m_savedInputRecipientSets.end()) m_savedInputRecipientSets.erase(existing);
    m_savedInputRecipientSets.prepend(SavedInputRecipientSet{cleanName, canonicalIds, targetKeys, persistAcrossRestarts});
    Q_EMIT savedInputRecipientSetsChanged();
    return true;
}

bool TabModel::removeInputRecipientSet(const QString &name)
{
    const auto foldedName = name.simplified().toCaseFolded();
    const auto existing = std::ranges::find_if(m_savedInputRecipientSets, [&foldedName](const auto &saved) {
        return saved.name.toCaseFolded() == foldedName;
    });
    const auto durableSets = m_settings->savedInputRecipientSets();
    const auto durable = std::ranges::find_if(durableSets, [&foldedName](const auto &raw) {
        return raw.toMap().value(QStringLiteral("name")).toString().toCaseFolded() == foldedName;
    });
    if (existing == m_savedInputRecipientSets.end() && durable == durableSets.cend()) return false;
    if (durable != durableSets.cend() && !m_settings->removeInputRecipientSet(name)) return false;
    if (existing != m_savedInputRecipientSets.end()) {
        m_savedInputRecipientSets.erase(existing);
        Q_EMIT savedInputRecipientSetsChanged();
    }
    return true;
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
        || session->isReadOnly() || session->alternateScreen() || session->privilegeBoundary()
        || !session->foregroundHelper().isEmpty() || !validDraft(text) || text.isEmpty()) {
        return false;
    }
    // The draft dialog explicitly reviews all text and the pinned target.
    // No newline is appended and the existing bracketed paste path is used.
    return session->pasteApprovedText(text);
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
        const QString reason = groupInputBlocker(*session);
        const bool eligible = reason.isEmpty();
        const QString oneShotReason = oneShotInputBlocker(*session);
        const bool oneShotEligible = oneShotReason.isEmpty();
        const QString broadcastReason = inputBroadcastBlocker(*session);
        const bool broadcastEligible = broadcastReason.isEmpty();
        auto *tab = tabForSession(session.data());
        const bool activeInTab = tab && tab->sessions().contains(session.data());
        const int tabIndex = tab ? m_tabs.indexOf(tab) : -1;
        const bool visible = activeInTab && tabIndex == m_currentIndex
            && (!tab->maximized() || tab->currentSession() == session.data());
        result.append(QVariantMap{{QStringLiteral("id"), session->id().toString(QUuid::WithoutBraces)},
                                  {QStringLiteral("label"), session->title()},
                                  {QStringLiteral("context"), session->workingDirectory()},
                                  {QStringLiteral("eligible"), eligible},
                                  {QStringLiteral("reason"), reason},
                                  {QStringLiteral("revision"), eligible ? inputRevision(*session) : QString{}},
                                  {QStringLiteral("oneShotEligible"), oneShotEligible},
                                  {QStringLiteral("oneShotReason"), oneShotReason},
                                  {QStringLiteral("oneShotRevision"), oneShotEligible ? oneShotInputRevision(*session) : QString{}},
                                  {QStringLiteral("broadcastEligible"), broadcastEligible},
                                  {QStringLiteral("broadcastReason"), broadcastReason},
                                  {QStringLiteral("broadcastRevision"), broadcastEligible ? inputBroadcastRevision(*session) : QString{}},
                                  {QStringLiteral("remote"), session->hasSshInfo()},
                                  {QStringLiteral("broadcastContext"), inputBroadcastContext(*session)},
                                  {QStringLiteral("tabIndex"), tabIndex},
                                  {QStringLiteral("activeInTab"), activeInTab},
                                  {QStringLiteral("visible"), visible},
                                  {QStringLiteral("tabGroup"), tab ? tab->group() : QString{}},
                                  {QStringLiteral("targetKey"), tab ? stableInputRecipientKey(*session, tab, tabIndex) : QString{}}});
    }
    return result;
}

QStringList TabModel::inputBroadcastRecipientIds() const
{
    QStringList ids;
    if (!inputBroadcastActive()) return ids;
    ids.reserve(m_inputBroadcastRecipients.size());
    for (const auto &recipient : m_inputBroadcastRecipients) {
        if (recipient.session) ids.append(recipient.session->id().toString(QUuid::WithoutBraces));
    }
    return ids;
}

bool TabModel::startInputBroadcast(const QVariantList &recipients, bool acknowledgeRemoteRisk)
{
    const auto reject = [this](const QString &message) {
        m_inputBroadcastStatus = message;
        Q_EMIT inputBroadcastChanged();
        return false;
    };
    auto *source = currentSession();
    if (!source) return reject(i18nc("@info", "Select a running interactive shell before starting live input broadcast."));
    if (recipients.size() < 2 || recipients.size() > MaxInputBroadcastRecipients)
        return reject(i18nc("@info", "Select between 2 and %1 eligible panes for live input broadcast.", MaxInputBroadcastRecipients));

    const auto sessions = sessionSnapshot();
    QList<InputBroadcastRecipient> reviewed;
    QSet<QUuid> seen;
    bool hasSource = false;
    bool hasRemote = false;
    for (const auto &raw : recipients) {
        const auto request = raw.toMap();
        const QUuid id(request.value(QStringLiteral("id")).toString());
        const auto found = std::ranges::find_if(sessions, [&id](const auto &session) { return session && session->id() == id; });
        if (id.isNull() || seen.contains(id) || found == sessions.cend() || !*found
            || !inputBroadcastBlocker(**found).isEmpty()
            || inputBroadcastRevision(**found) != request.value(QStringLiteral("broadcastRevision")).toString()) {
            return reject(i18nc("@info", "A reviewed pane changed or is no longer eligible. Refresh the list and review the recipients again."));
        }
        seen.insert(id);
        hasSource |= found->data() == source;
        hasRemote |= (*found)->hasSshInfo();
        reviewed.append({*found, inputIdentityRevision(**found)});
    }
    if (!hasSource)
        return reject(i18nc("@info", "Include the focused pane in the reviewed recipient list."));
    if (hasRemote && !acknowledgeRemoteRisk)
        return reject(i18nc("@info", "Confirm the reviewed SSH endpoints and that remote foreground programs cannot be inspected."));

    if (inputBroadcastActive() && m_inputBroadcastSource != source)
        return reject(i18nc("@info", "The focused pane changed. Stop the previous broadcast before starting another."));
    m_inputBroadcastSource = source;
    m_inputBroadcastSourceRevision = inputIdentityRevision(*source);
    m_inputBroadcastRecipients = std::move(reviewed);
    m_inputBroadcastPaused = false;
    m_inputBroadcastStatus = i18ncp("@info", "Live input broadcast active for %1 pane.", "Live input broadcast active for %1 panes.", m_inputBroadcastRecipients.size());
    Q_EMIT inputBroadcastChanged();
    return true;
}

bool TabModel::pauseInputBroadcast()
{
    if (!inputBroadcastActive()) return false;
    if (!m_inputBroadcastPaused || m_inputBroadcastStatus.isEmpty()) {
        m_inputBroadcastPaused = true;
        const int otherPaneCount = qMax(0, static_cast<int>(m_inputBroadcastRecipients.size()) - 1);
        m_inputBroadcastStatus = i18ncp("@info", "Live input broadcast paused. The source pane still receives input; the other %1 pane does not.",
                                        "Live input broadcast paused. The source pane still receives input; the other %1 panes do not.", otherPaneCount)
                                     .arg(otherPaneCount);
        Q_EMIT inputBroadcastChanged();
    }
    return true;
}

bool TabModel::resumeInputBroadcast()
{
    if (!inputBroadcastActive()) return false;
    if (!validateInputBroadcast()) return false;
    if (!m_inputBroadcastPaused) return true;
    m_inputBroadcastPaused = false;
    m_inputBroadcastStatus = i18ncp("@info", "Live input broadcast active for %1 pane.", "Live input broadcast active for %1 panes.", m_inputBroadcastRecipients.size());
    Q_EMIT inputBroadcastChanged();
    return true;
}

void TabModel::stopInputBroadcast(const QString &reason)
{
    if (!inputBroadcastActive() && !m_inputBroadcastPaused && m_inputBroadcastStatus == reason) return;
    m_inputBroadcastSource.clear();
    m_inputBroadcastSourceRevision.clear();
    m_inputBroadcastRecipients.clear();
    m_inputBroadcastPaused = false;
    m_inputBroadcastStatus = reason;
    Q_EMIT inputBroadcastChanged();
}

bool TabModel::validateInputBroadcast(bool allowBusySource)
{
    if (!inputBroadcastActive()) return false;
    auto *source = m_inputBroadcastSource.data();
    if (!source || source != currentSession()) {
        stopInputBroadcast(i18nc("@info", "Live input broadcast stopped because the focused pane changed."));
        return false;
    }
    const auto sessions = sessionSnapshot();
    if (inputIdentityRevision(*source) != m_inputBroadcastSourceRevision) {
        stopInputBroadcast(i18nc("@info", "Live input broadcast stopped because the source pane context changed."));
        return false;
    }
    for (const auto &recipient : m_inputBroadcastRecipients) {
        auto *target = recipient.session.data();
        const bool stillOpen = target && std::ranges::any_of(sessions, [target](const auto &entry) { return entry.data() == target; });
        if (!stillOpen || inputIdentityRevision(*target) != recipient.identityRevision) {
            stopInputBroadcast(i18nc("@info", "Live input broadcast stopped because a reviewed pane closed or changed context."));
            return false;
        }
        if (target->hasSshInfo()) {
            const QString blocker = inputBroadcastBlocker(*target);
            if (!blocker.isEmpty()) {
                stopInputBroadcast(i18nc("@info", "Live input broadcast stopped: %1", blocker));
                return false;
            }
            continue; // The local SSH client cannot report the remote foreground process.
        }
        const QString hardBlocker = groupInputHardBlocker(*target);
        if (!hardBlocker.isEmpty()) {
            stopInputBroadcast(i18nc("@info", "Live input broadcast stopped: %1", hardBlocker));
            return false;
        }
        if (target->isBusy()) {
            if (target == source && allowBusySource) continue;
            m_inputBroadcastPaused = true;
            const int otherPaneCount = qMax(0, static_cast<int>(m_inputBroadcastRecipients.size()) - 1);
            m_inputBroadcastStatus = i18ncp("@info", "Live input broadcast paused because a local recipient is running a command. The source pane still receives input; the other %1 pane does not. Resume when every local recipient is idle.",
                                            "Live input broadcast paused because a local recipient is running a command. The source pane still receives input; the other %1 panes do not. Resume when every local recipient is idle.",
                                            otherPaneCount)
                                         .arg(otherPaneCount);
            Q_EMIT inputBroadcastChanged();
            return false;
        }
        const QString blocker = groupInputBlocker(*target);
        if (!blocker.isEmpty()) {
            stopInputBroadcast(i18nc("@info", "Live input broadcast stopped: %1", blocker));
            return false;
        }
    }
    return true;
}

void TabModel::handleInteractiveInput(TerminalSession &source, const QByteArray &bytes, bool sourceWasBusy)
{
    if (bytes.isEmpty() || !inputBroadcastActive() || m_inputBroadcastSource != &source || m_inputBroadcastPaused) return;
    const int reviewedRecipientCount = m_inputBroadcastRecipients.size();
    if (!validateInputBroadcast(!sourceWasBusy)) {
        if ((!inputBroadcastActive() || m_inputBroadcastPaused) && reviewedRecipientCount > 0) {
            const QString detail = i18nc("@info", "The latest input reached only the source pane (1 of %1 reviewed panes).")
                                       .arg(reviewedRecipientCount);
            m_inputBroadcastStatus = m_inputBroadcastStatus.isEmpty() ? detail : m_inputBroadcastStatus + QLatin1Char(' ') + detail;
            Q_EMIT inputBroadcastChanged();
        }
        return;
    }

    int acceptedRecipientCount = 1; // The focused source receives the key or IME commit first.
    const auto stopWithDeliveryCount = [this, reviewedRecipientCount, &acceptedRecipientCount](const QString &reason) {
        stopInputBroadcast(i18nc("@info", "Live input broadcast stopped after kwiNG accepted the latest input for %1 of %2 panes. %3 Inspect every pane before retrying.")
                               .arg(acceptedRecipientCount).arg(reviewedRecipientCount).arg(reason));
    };
    const auto checkTarget = [this, reviewedRecipientCount, &acceptedRecipientCount, &stopWithDeliveryCount](TerminalSession *target,
                                                                                                            const InputBroadcastRecipient &recipient) {
        if (!target) {
            stopWithDeliveryCount(i18nc("@info", "A reviewed pane closed."));
            return false;
        }
        if (inputIdentityRevision(*target) != recipient.identityRevision) {
            stopWithDeliveryCount(i18nc("@info", "A recipient changed context."));
            return false;
        }
        if (target->hasSshInfo()) {
            const QString blocker = inputBroadcastBlocker(*target);
            if (!blocker.isEmpty()) {
                stopWithDeliveryCount(blocker);
                return false;
            }
        } else {
            const QString hardBlocker = groupInputHardBlocker(*target);
            if (!hardBlocker.isEmpty()) {
                stopWithDeliveryCount(hardBlocker);
                return false;
            }
            if (target->isBusy()) {
                if (acceptedRecipientCount > 1) {
                    stopWithDeliveryCount(i18nc("@info", "A local recipient started a command during this input event."));
                } else {
                    m_inputBroadcastPaused = true;
                    m_inputBroadcastStatus = i18nc("@info", "Live input broadcast paused because a local recipient started a command. The latest input reached only the source pane (1 of %1).")
                                                 .arg(reviewedRecipientCount);
                    Q_EMIT inputBroadcastChanged();
                }
                return false;
            }
            const QString blocker = groupInputBlocker(*target);
            if (!blocker.isEmpty()) {
                stopWithDeliveryCount(blocker);
                return false;
            }
        }
        return true;
    };

    // Validate the complete recipient set before the first fan-out write. Each
    // target is then checked again immediately before it receives these bytes.
    for (const auto &recipient : m_inputBroadcastRecipients) {
        auto *target = recipient.session.data();
        if (target == &source) continue;
        if (!checkTarget(target, recipient)) return;
    }
    for (const auto &recipient : m_inputBroadcastRecipients) {
        auto *target = recipient.session.data();
        if (target == &source) continue;
        if (!checkTarget(target, recipient)) return;
        if (!target->send(bytes)) {
            stopWithDeliveryCount(i18nc("@info", "A pane rejected the latest input chunk."));
            return;
        }
        ++acceptedRecipientCount;
    }
}

QVariantMap TabModel::pasteToPanes(const QVariantList &recipients, const QString &text, bool acknowledgeRemoteRisk)
{
    const auto failure = [](const QString &message) {
        return QVariantMap{{QStringLiteral("accepted"), 0}, {QStringLiteral("failed"), 0}, {QStringLiteral("error"), message}};
    };
    if (recipients.isEmpty() || recipients.size() > 16 || text.isEmpty() || text.size() > 1024
        || !WorkflowStore::validText(text) || text.contains(QLatin1Char('\r')) || text.contains(QLatin1Char('\n')) || text.contains(QLatin1Char('\t'))) {
        return failure(i18nc("@info", "Select up to 16 eligible panes and enter a single line of text without tabs."));
    }
    const auto sessions = sessionSnapshot();
    QList<QPointer<TerminalSession>> targets;
    QStringList revisions;
    bool hasRemote = false;
    for (const auto &recipient : recipients) {
        const auto request = recipient.toMap();
        const QUuid id(request.value(QStringLiteral("id")).toString());
        const auto it = std::ranges::find_if(sessions, [&id](const auto &session) { return session && session->id() == id; });
        const QString revision = it != sessions.cend() && *it ? oneShotInputRevision(**it) : QString{};
        if (id.isNull() || it == sessions.cend() || !*it || targets.contains(*it) || !oneShotInputBlocker(**it).isEmpty()
            || revision != request.value(QStringLiteral("oneShotRevision")).toString()) {
            return failure(i18nc("@info", "A target changed or is no longer eligible. No text was sent; refresh the recipient list."));
        }
        targets.append(*it);
        revisions.append(revision);
        hasRemote |= (*it)->hasSshInfo();
    }
    if (hasRemote && !acknowledgeRemoteRisk)
        return failure(i18nc("@info", "Review the SSH endpoints and acknowledge that remote foreground programs cannot be inspected."));

    // All targets have passed preflight. PTY writes are not transactional:
    // report rejections individually and never send an implicit newline.
    int accepted = 0;
    for (qsizetype i = 0; i < targets.size(); ++i) {
        const auto &target = targets.at(i);
        if (!target || !oneShotInputBlocker(*target).isEmpty() || oneShotInputRevision(*target) != revisions.at(i)) break;
        if (target->pasteApprovedText(text)) {
            ++accepted;
        }
    }
    return {{QStringLiteral("accepted"), accepted}, {QStringLiteral("failed"), targets.size() - accepted}, {QStringLiteral("error"), QString{}}};
}

QVariantMap TabModel::submitToPanes(const QVariantList &recipients, const QString &text, bool acknowledgeRemoteRisk)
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
    bool hasRemote = false;
    for (const auto &recipient : recipients) {
        const auto request = recipient.toMap();
        const QUuid id(request.value(QStringLiteral("id")).toString());
        const auto it = std::ranges::find_if(sessions, [&id](const auto &session) { return session && session->id() == id; });
        const QString revision = it != sessions.cend() && *it ? oneShotInputRevision(**it) : QString{};
        if (id.isNull() || it == sessions.cend() || !*it || targets.contains(*it) || !oneShotInputBlocker(**it).isEmpty()
            || revision != request.value(QStringLiteral("oneShotRevision")).toString()) {
            return result(0, 0, 0, i18nc("@info", "A target changed or is no longer eligible. No command was sent; refresh the recipient list."));
        }
        targets.append(*it);
        revisions.append(revision);
        hasRemote |= (*it)->hasSshInfo();
    }
    if (hasRemote && !acknowledgeRemoteRisk)
        return result(0, 0, 0, i18nc("@info", "Review the SSH endpoints and acknowledge that remote foreground programs cannot be inspected."));

    // Recheck the full reviewed set immediately before the first write. PTY
    // writes cannot be rolled back if a target disappears during dispatch.
    for (qsizetype i = 0; i < targets.size(); ++i) {
        const auto &target = targets.at(i);
        if (!target || !oneShotInputBlocker(*target).isEmpty() || oneShotInputRevision(*target) != revisions.at(i)) {
            return result(0, targets.size(), 0,
                          i18nc("@info", "A target changed before dispatch. No command was sent; refresh the recipient list."));
        }
    }

    int accepted = 0;
    int failed = 0;
    int partial = 0;
    for (qsizetype i = 0; i < targets.size(); ++i) {
        const auto &target = targets.at(i);
        if (!target || !oneShotInputBlocker(*target).isEmpty() || oneShotInputRevision(*target) != revisions.at(i)) {
            failed += targets.size() - i;
            return result(accepted, failed, partial,
                          i18nc("@info", "A target changed during dispatch. Stop and inspect every selected shell before retrying."));
        }
        if (!target->pasteApprovedText(text)) {
            ++failed;
            continue;
        }
        // The accepted paste itself marks process metadata busy before Enter is sent.
        // Permit that expected state while retaining the identity and context checks.
        if (!target || !oneShotInputBlocker(*target, true).isEmpty() || oneShotInputRevision(*target) != revisions.at(i)
            || !target->sendInput(QStringLiteral("\r"))) {
            ++failed;
            ++partial;
            continue;
        }
        ++accepted;
    }
    return result(accepted, failed, partial);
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
    result.append(recoveryEntries());
    return result;
}

QVariantList TabModel::recoveryEntries() const
{
    QVariantList result;
    const auto directory = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    if (directory.isEmpty()) return result;
    const QDir dir(directory);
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
QByteArray TabModel::teamDocument(const QString &kind,const QString &name,bool command,bool directory,bool container,bool appearance) const
{
    if(kind==QLatin1String("host")||kind==QLatin1String("snippet"))
        return WorkflowStore::portableEntry(kind==QLatin1String("host")?WorkflowStore::Kind::Hosts:WorkflowStore::Kind::Snippets,name);
    if(kind==QLatin1String("preset"))return m_presets->portablePreset(name,command,directory,container,appearance);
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
                          bool replace,bool command,bool directory,bool container,bool appearance)
{
    const auto review=teamReview(kind,name,bytes);
    if(!review.value(QStringLiteral("valid")).toBool()||revision.isEmpty()||review.value(QStringLiteral("revision")).toString()!=revision)return false;
    if(kind==QLatin1String("host")||kind==QLatin1String("snippet"))
        return WorkflowStore::importBytes(kind==QLatin1String("host")?WorkflowStore::Kind::Hosts:WorkflowStore::Kind::Snippets,bytes,revision,{name},replace);
    if(kind==QLatin1String("preset"))return m_presets->importPortablePreset(bytes,revision,name,command,directory,container,appearance);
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
                                {QStringLiteral("launchTitle"), tab->launchTitle()},
                                {QStringLiteral("tabColor"), tab->tabColor()}, {QStringLiteral("customIcon"), tab->customIcon()},
                                {QStringLiteral("collapsed"), m_collapsedGroups.contains(tab->group())},
                                {QStringLiteral("group"), tab->group()}, {QStringLiteral("pinned"), tab->pinned()},
                                {QStringLiteral("active"), tab->sessions().indexOf(tab->currentSession())},
                                {QStringLiteral("tree"), tree}});
    }
    return QJsonDocument(QJsonObject{{QStringLiteral("version"), 1}, {QStringLiteral("name"), name},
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

    // Keep the user's current view of an existing group when appending a layout.
    const auto existingGroups = tabGroups();
    QStringList folded;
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
        tab->setLaunchTitle(entry.value(QStringLiteral("launchTitle")).toString());
        tab->setTabColor(entry.value(QStringLiteral("tabColor")).toString());
        tab->setCustomIcon(entry.value(QStringLiteral("customIcon")).toString());
        tab->setCustomTitle(entry.value(QStringLiteral("title")).toString());
        const auto group = entry.value(QStringLiteral("group")).toString();
        if (!group.isEmpty() && group.size() <= 48 && WorkflowStore::validName(group)) {
            tab->setGroup(group);
            if (entry.value(QStringLiteral("collapsed")).toBool() && !existingGroups.contains(group) && !folded.contains(group))
                folded.append(group);
        }
        tab->setPinned(entry.value(QStringLiteral("pinned")).toBool());
        tab->setCurrentSession(handles.value(entry.value(QStringLiteral("active")).toInt(), handles.constFirst()));
        tabs.push_back(std::move(tab));
    }
    auto *active = tabs.at(qBound(0, layout.value(QStringLiteral("active")).toInt(), static_cast<int>(tabs.size()) - 1)).get();
    for (auto &tab : tabs) {
        adoptTab(tab.release(), count());
    }
    setCurrentIndex(indexOfTab(active));
    if (!folded.isEmpty()) {
        m_collapsedGroups.append(folded);
        Q_EMIT collapsedGroupsChanged();
    }
    return true;
}

bool TabModel::launchTab(const LaunchRequest &request,
                         const QString &presetName,
                         bool hold,
                         const QString &title,
                         bool sshReconnect,
                         bool startImmediately)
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
                    startImmediately);
    if (traceStartup) {
        StartupTrace::duration("terminal-session-created", startupPhase.nsecsElapsed());
        startupPhase.restart();
    }

    if (!session) {
        return false;
    }

    auto *tab = new TerminalTab{session.release()};
    tab->setLaunchTitle(title);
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
    const int requested = index < 0 ? m_currentIndex + 1 : qBound(0, index, count());
    const int boundary = pinnedCount();
    const int row = tab->pinned() ? qMin(requested, boundary) : qMax(requested, boundary);
    beginInsertRows({}, row, row);
    m_tabs.insert(row, tab);
    m_currentIndex = m_tabs.indexOf(current);
    endInsertRows();

    connect(tab, &TerminalTab::paneCountChanged, this, &TabModel::tabPaneCountChanged);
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
    if (tab->pinned()) Q_EMIT pinBoundaryChanged();
    setCurrentIndex(row);

    const auto sessions = tab->allSessions();

    for (auto *session : sessions) {
        watchSession(*session);
    }
}

void TabModel::watchSession(TerminalSession &session)
{
    connect(&session, &Session::processInfoChanged, this, [this, &session] {
        if (inputBroadcastActive()) (void)validateInputBroadcast();
        for (auto &workgroup : m_workgroups) {
            if (workgroup.reviewSession == &session && workgroup.reviewRequestPending) {
                if (session.isBusy()) {
                    workgroup.reviewRequestSawBusy = true;
                } else if (workgroup.reviewRequestSawBusy) {
                    workgroup.reviewRequestPending = false;
                    workgroup.reviewRequestSawBusy = false;
                }
            }
            if (workgroup.reviewSession == &session) {
                const bool busy = session.isBusy();
                const bool becameIdle = workgroup.reviewWasBusy && !busy;
                workgroup.reviewWasBusy = busy;
                if (becameIdle && workgroup.autoSendClippingsWhenIdle)
                    requestAutomaticWorkgroupClippings(&session);
            }
            if (workgroup.main != &session) continue;
            const bool busy = session.isBusy();
            const bool becameIdle = workgroup.mainWasBusy && !busy;
            workgroup.mainWasBusy = busy;
            if (becameIdle) {
                requestAutomaticWorkgroupClippings(&session);
                requestAutomaticWorkgroupReview(&session);
            }
            break;
        }
    });
    connect(&session, &TerminalSession::outputWatchCredentialVaultRequested, this,
        [this, &session](const QString &label) { Q_EMIT outputWatchCredentialVaultRequested(&session, label); });
    connect(&session, &TerminalSession::outputWatchTextSendRequested, this,
        [this, &session](const QString &text) { Q_EMIT outputWatchTextSendRequested(&session, text); });
    connect(&session, &TerminalSession::outputWatchTabGroupRequested, this,
        [this, &session](const QString &group) {
            if (session.privatePane() || session.state() != Session::State::Running) return;
            if (auto *tab = tabForSession(&session)) setTabGroup(tab, group);
        });
    connect(&session, &TerminalSession::outputWatchWorkgroupRequested, this,
        [this, &session](const QString &name) {
            if (!session.privatePane() && session.state() == Session::State::Running) enterWorkgroup(&session, name);
        });
    connect(&session, &TerminalSession::outputWatchWorkgroupExitRequested, this, [this, &session] {
        if (!session.privatePane() && session.state() == Session::State::Running) exitWorkgroup(&session);
    });
    connect(&session, &TerminalSession::outputWatchWorkgroupLeaderExitRequested, this, [this, &session] {
        if (session.privatePane() || session.state() != Session::State::Running) return;
        const bool isMainSession = std::ranges::any_of(m_workgroups, [&session](const ActiveWorkgroup &workgroup) {
            return workgroup.main == &session;
        });
        if (isMainSession) exitWorkgroup(&session);
    });
    connect(&session, &TerminalSession::outputWatchAlertRequested, this,
        [this, &session](const QString &title, const QString &message, bool sessionEnded) {
            Q_EMIT outputWatchAlertRequested(sessionEnded ? nullptr : &session, title, message);
        });
    connect(&session, &TerminalSession::outputWatchAttentionRequested, this, [this, &session] {
        if (session.privatePane() || session.state() != Session::State::Running || !tabForSession(&session)) return;
        Q_EMIT outputWatchAttentionRequested();
    });
    connect(&session, &Session::interactiveInputSent, this, [this, &session](const QByteArray &bytes, bool sourceWasBusy) {
        handleInteractiveInput(session, bytes, sourceWasBusy);
    });
    connect(&session, &Session::foregroundCommandChanged, this, [this] {
        if (inputBroadcastActive()) (void)validateInputBroadcast();
    });
    connect(&session, &Session::inputBufferChanged, this, [this] {
        if (inputBroadcastActive()) (void)validateInputBroadcast();
    });
    connect(&session, &Session::alternateScreenChanged, this, [this] {
        if (inputBroadcastActive()) (void)validateInputBroadcast();
    });
    connect(&session, &Session::sshInfoChanged, this, [this] {
        if (inputBroadcastActive()) (void)validateInputBroadcast();
    });
    connect(&session, &TerminalSession::currentPresetChanged, this, [this] {
        if (inputBroadcastActive()) (void)validateInputBroadcast();
    });
    connect(&session, &TerminalSession::privilegeChanged, this, [this] {
        if (inputBroadcastActive()) (void)validateInputBroadcast();
    });
    connect(&session, &Session::workingDirectoryChanged, this, [this] {
        scheduleRecoverySnapshot();
        if (inputBroadcastActive()) (void)validateInputBroadcast();
    });
    connect(&session, &Session::stateChanged, this, [this, &session] {
        if (inputBroadcastActive()) (void)validateInputBroadcast();
        if (!activeWorkgroup(&session).isEmpty()) Q_EMIT workgroupChanged();
    });
    connect(&session, &Session::readOnlyChanged, this, [this, &session] {
        if (inputBroadcastActive()) (void)validateInputBroadcast();
        if (!activeWorkgroup(&session).isEmpty()) Q_EMIT workgroupChanged();
    });
    connect(&session, &TerminalSession::privatePaneChanged, this, [this, &session] {
        if (inputBroadcastActive()) (void)validateInputBroadcast();
        scheduleRecoverySnapshot();
        Q_EMIT workgroupChanged();
        if (!session.privatePane()) return;
        for (auto &workgroup : m_workgroups) {
            bool changed{false};
            if (workgroup.main == &session) {
                changed = !workgroup.clippings.isEmpty() || !workgroup.clippingArchives.isEmpty();
                workgroup.clippings.clear();
                workgroup.clippingArchives.clear();
                workgroup.clippingArchiveIndex = -1;
            } else {
                changed |= workgroup.clippings.removeIf([&session](const ActiveWorkgroup::Clipping &clipping) {
                    return clipping.source == &session;
                }) > 0;
                for (auto &archive : workgroup.clippingArchives) {
                    changed |= archive.clippings.removeIf([&session](const ActiveWorkgroup::ArchivedClipping &clipping) {
                        return clipping.source == &session;
                    }) > 0;
                }
                for (qsizetype index = workgroup.clippingArchives.size(); index-- > 0;) {
                    if (!workgroup.clippingArchives.at(index).clippings.isEmpty()) continue;
                    workgroup.clippingArchives.removeAt(index);
                    if (workgroup.clippingArchiveIndex == index) workgroup.clippingArchiveIndex = -1;
                    else if (workgroup.clippingArchiveIndex > index) --workgroup.clippingArchiveIndex;
                }
            }
            if (changed) {
                if (!persistWorkgroupClippingArchives(workgroup))
                    (void)WorkflowStore::removeWorkgroupClippingArchives(workgroup.name);
                Q_EMIT workgroupClippingsChanged(workgroup.name);
            }
        }
    });
    connect(&session, &TerminalSession::titleChanged, this, &TabModel::scheduleRecoverySnapshot);
    connect(&session, &TerminalSession::exited, this, [this, &session] {
        // Keep the window and its editors alive even if the last shell exits on its own.
        if (m_unsavedWork && count() == 1 && currentTab()->paneCount() == 1) return;
        if (!session.holdOpen() && session.state() != Session::State::Failed
            && (!tabForSession(&session) || !tabForSession(&session)->pinned())) {
            removeSession(&session);
        }
    });
    connect(&session, &Session::outputReceived, this, [this, &session] {
        const auto *tab = currentTab();
        const auto *pane = tab ? tab->paneForSession(&session) : nullptr;
        session.setUnreadOutput(!pane || pane->session() != &session || (tab->maximized() && &session != tab->currentSession()));
    });

    Q_EMIT sessionAdded(&session);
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
    if (inputBroadcastActive()
        && (m_inputBroadcastSource == session
            || std::ranges::any_of(m_inputBroadcastRecipients, [session](const InputBroadcastRecipient &recipient) {
                return recipient.session == session;
            }))) {
        stopInputBroadcast(i18nc("@info", "Live input broadcast stopped because a reviewed pane closed."));
    }
    m_workgroupGitRequests.remove(session);
    for (auto &workgroup : m_workgroups) {
        if (workgroup.clippings.removeIf([session](const ActiveWorkgroup::Clipping &clipping) {
                return clipping.source == session;
            }) > 0) Q_EMIT workgroupClippingsChanged(workgroup.name);
    }
    disconnect(session, nullptr, this, nullptr);
    Q_EMIT sessionRemoved(session);
}

bool TabModel::splitPane(Qt::Edge edge)
{
    auto *target = currentSession();

    return target && splitPane(target, edge, {.contextDirectory = target->workingDirectory()});
}

bool TabModel::splitPane(TerminalSession *target, Qt::Edge edge, const LaunchRequest &request, const QString &presetName, bool hold)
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
                               hold);

    if (!session || !tab->splitPane(target, session.get(), edge)) {
        return false;
    }

    watchSession(*session.release());
    setCurrentIndex(indexOfTab(tab));

    return true;
}

QVariantList TabModel::workgroupReviewPrompts() const
{
    return WorkflowStore::workgroupReviewPrompts();
}

bool TabModel::saveWorkgroupReviewPrompt(const QString &name, const QString &text)
{
    return (!currentSession() || !currentSession()->privatePane()) && WorkflowStore::saveWorkgroupReviewPrompt(name, text);
}

bool TabModel::removeWorkgroupReviewPrompt(const QString &name)
{
    return (!currentSession() || !currentSession()->privatePane()) && WorkflowStore::removeWorkgroupReviewPrompt(name);
}

QString TabModel::workgroupReviewSystemPrompt(TerminalSession *contextSession) const
{
    const auto *privacyContext = contextSession ? contextSession : currentSession();
    if ((contextSession && indexOf(contextSession) < 0) || (privacyContext && privacyContext->privatePane())) return {};
    return WorkflowStore::workgroupReviewSystemPrompt();
}

bool TabModel::saveWorkgroupReviewSystemPrompt(const QString &text, TerminalSession *contextSession)
{
    const auto *privacyContext = contextSession ? contextSession : currentSession();
    if ((contextSession && indexOf(contextSession) < 0) || (privacyContext && privacyContext->privatePane())) return false;
    return WorkflowStore::saveWorkgroupReviewSystemPrompt(text);
}

QString TabModel::workgroupReviewModel() const
{
    return WorkflowStore::workgroupReviewModel();
}

void TabModel::requestWorkgroupGitNavigator(TerminalSession *session)
{
    if (!session) session = currentSession();
    if (session && !session->privatePane() && !activeWorkgroup(session).isEmpty()) Q_EMIT workgroupGitNavigatorRequested(session);
}

void TabModel::requestWorkgroupGitNavigatorAction(TerminalSession *session, const QString &action)
{
    if (!session || !workgroupGitSupported(session)
        || (action != QLatin1String("git-previous") && action != QLatin1String("git-next")
            && action != QLatin1String("git-refresh"))
        || !workgroupToolbarItems(session).contains(QStringLiteral("git-navigator"))) return;
    Q_EMIT workgroupGitNavigatorActionRequested(session, action);
}

bool TabModel::workgroupGitSupported(TerminalSession *session) const
{
    if (!session) session = currentSession();
    return session && !session->privatePane() && !session->hasSshInfo() && session->launchContainerId().isEmpty()
        && session->state() == Session::State::Running && !activeWorkgroup(session).isEmpty();
}

quint64 TabModel::refreshWorkgroupGitSnapshot(TerminalSession *session, const QString &base)
{
    if (!session || session->privatePane() || session->hasSshInfo() || !session->launchContainerId().isEmpty()
        || session->state() != Session::State::Running || activeWorkgroup(session).isEmpty()) return 0;
    const QString directory = session->workingDirectory().isEmpty() ? session->initialDirectory() : session->workingDirectory();
    if (directory.isEmpty() || !QFileInfo(directory).isDir()) return 0;
    const auto requestId = ++m_workgroupGitRequestSerial;
    m_workgroupGitRequests.insert(session, requestId);
    auto *watcher = new QFutureWatcher<QVariantMap>(this);
    const QPointer<TerminalSession> guardedSession{session};
    connect(watcher, &QFutureWatcher<QVariantMap>::finished, this, [this, watcher, guardedSession, requestId] {
        const auto snapshot = watcher->result();
        watcher->deleteLater();
        if (!guardedSession || m_workgroupGitRequests.value(guardedSession.data()) != requestId
            || activeWorkgroup(guardedSession.data()).isEmpty()) return;
        Q_EMIT workgroupGitSnapshotReady(guardedSession.data(), requestId, snapshot);
    });
    watcher->setFuture(QtConcurrent::run([directory, base] { return workgroupGitSnapshot(directory, base); }));
    return requestId;
}

bool TabModel::copyWorkgroupGitBranch(TerminalSession *session, const QString &branch) const
{
    if (!workgroupGitSupported(session) || !workgroupToolbarItems(session).contains(QStringLiteral("git-navigator"))
        || branch.isEmpty() || branch.toUtf8().size() > 512 || !QGuiApplication::clipboard()) return false;
    QGuiApplication::clipboard()->setText(branch, QClipboard::Clipboard);
    return true;
}

QString TabModel::previewWorkgroupFileCommand(TerminalSession *session, const QString &file, const QString &baseRevision) const
{
    if (!session || session->privatePane() || session->hasSshInfo() || !session->launchContainerId().isEmpty()
        || activeWorkgroup(session).isEmpty() || !workgroupToolbarItems(session).contains(QStringLiteral("git-navigator"))) return {};
    for (const auto &workgroup : m_workgroups) {
        if (workgroup.main != session && !std::ranges::any_of(workgroup.companions, [session](const auto &companion) {
                return companion == session;
            })) continue;
        for (const auto &entry : workgroup.fileCommands) {
            if (entry.session == session) return WorkflowStore::workgroupFileCommand(entry.command, file, baseRevision);
        }
    }
    return {};
}

bool TabModel::runWorkgroupFileCommand(TerminalSession *session, const QString &file, const QString &baseRevision)
{
    if (!session || session->privatePane() || session->isReadOnly() || session->hasSshInfo() || !session->launchContainerId().isEmpty()
        || session->state() != Session::State::Running) return false;
    const auto command = previewWorkgroupFileCommand(session, file, baseRevision);
    return !command.isEmpty() && session->sendInput(command + QLatin1Char('\n'));
}

QVariantList TabModel::previewWorkgroupReviewCommands(const QString &name, const QString &prompt, const QString &model,
                                                       TerminalSession *contextSession) const
{
    if (contextSession && (indexOf(contextSession) < 0 || contextSession->privatePane())) return {};
    if (!WorkflowStore::validName(name) || prompt.trimmed().isEmpty()) return {};
    for (const auto &candidate : WorkflowStore::workgroupRecipes()) {
        const auto recipe = candidate.toMap();
        if (recipe.value(QStringLiteral("name")).toString() != name) continue;
        QVariantList previews;
        for (const auto &rawEntry : recipe.value(QStringLiteral("sessions")).toList()) {
            const auto entry = rawEntry.toMap();
            if (entry.value(QStringLiteral("mode")).toString() != QLatin1String("code-review")) continue;
            const auto commandTemplate = entry.value(QStringLiteral("command")).toString();
            const bool usesLocalPromptFile = commandTemplate.contains(QStringLiteral("\\(codeReviewSystemPromptFile)"));
            const bool usesLocalSettingsFile = commandTemplate.contains(QStringLiteral("\\(codeReviewSettingsFile)"));
            if (contextSession && contextSession->hasSshInfo() && (usesLocalPromptFile || usesLocalSettingsFile)) return {};
            const auto systemPromptFile = commandTemplate.contains(QStringLiteral("\\(codeReviewSystemPromptFile)"))
                ? WorkflowStore::workgroupReviewSystemPromptFile() : QString{};
            const auto settingsFile = usesLocalSettingsFile ? WorkflowStore::workgroupReviewSettingsFile() : QString{};
            const QString command = WorkflowStore::workgroupReviewCommand(
                commandTemplate, prompt, model, systemPromptFile, settingsFile);
            if (command.isEmpty()) return {};
            previews.append(QVariantMap{{QStringLiteral("name"), entry.value(QStringLiteral("name"))},
                {QStringLiteral("command"), command}, {QStringLiteral("revision"), recipe.value(QStringLiteral("revision"))}});
        }
        return previews;
    }
    return {};
}

bool TabModel::enterWorkgroup(TerminalSession *session, const QString &name)
{
    return enterWorkgroupWithReviewPrompt(session, name, {}, {}, {});
}

bool TabModel::enterWorkgroupWithReviewPrompt(TerminalSession *session, const QString &name, const QString &prompt, const QString &model,
                                               const QString &revision)
{
    if (!session || session->privatePane() || session->state() != Session::State::Running || indexOf(session) < 0
        || !session->launchContainerId().isEmpty() || !WorkflowStore::validName(name)) return false;
    for (auto &active : m_workgroups) {
        if (active.main == session) {
            if (active.name != name) return false;
            if (prompt.trimmed().isEmpty()) return true;
            if (active.reviewPeers.isEmpty() || session->isReadOnly()) return false;
            const auto previews = previewWorkgroupReviewCommands(name, prompt, model, session);
            if (previews.size() != active.reviewPeers.size() || previews.isEmpty()
                || previews.first().toMap().value(QStringLiteral("revision")).toString() != active.recipeRevision
                || revision != active.recipeRevision) return false;
            QStringList commands;
            commands.reserve(previews.size());
            for (qsizetype index = 0; index < active.reviewPeers.size(); ++index) {
                const auto &peer = active.reviewPeers.at(index);
                if (!peer.session || peer.session->privatePane() || peer.session->isReadOnly()
                    || peer.session->state() != Session::State::Running || peer.session->isBusy()) return false;
                const auto command = previews.at(index).toMap().value(QStringLiteral("command")).toString();
                if (command.isEmpty()) return false;
                commands.append(command);
            }
            for (qsizetype index = 0; index < active.reviewPeers.size(); ++index)
                if (!active.reviewPeers.at(index).session->sendInput(commands.at(index) + QLatin1Char('\n'))) return false;
            active.reviewModel = model;
            (void)WorkflowStore::saveWorkgroupReviewModel(model);
            return true;
        }
        if (std::ranges::any_of(active.companions, [session](const auto &companion) { return companion == session; })) return false;
    }

    QVariantMap recipe;
    for (const auto &candidate : WorkflowStore::workgroupRecipes()) {
        const auto value = candidate.toMap();
        if (value.value(QStringLiteral("name")).toString() == name) {
            recipe = value;
            break;
        }
    }
    const auto entries = recipe.value(QStringLiteral("sessions")).toList();
    if (entries.isEmpty()) return false;
    const bool hasReviewPeer = std::ranges::any_of(entries, [](const QVariant &rawEntry) {
        return rawEntry.toMap().value(QStringLiteral("mode")).toString() == QLatin1String("code-review");
    });
    const bool autoReviewSupported = !session->privatePane() && !session->isReadOnly() && !session->hasSshInfo()
        && session->launchContainerId().isEmpty() && session->state() == Session::State::Running;
    const bool automaticReviewEnabled = hasReviewPeer && recipe.value(QStringLiteral("autoReviewWhenIdle")).toBool()
        && autoReviewSupported;
    const bool automaticClippingSendEnabled = hasReviewPeer && recipe.value(QStringLiteral("autoSendClippingsWhenIdle")).toBool()
        && autoReviewSupported;
    const bool startReviewOnIdle = automaticReviewEnabled && prompt.trimmed().isEmpty();
    const QString effectiveModel = model.isEmpty() && automaticReviewEnabled ? WorkflowStore::workgroupReviewModel() : model;
    if (hasReviewPeer && !startReviewOnIdle && prompt.trimmed().isEmpty()) {
        Q_EMIT workgroupReviewPromptRequested(session, name);
        return false;
    }
    if ((!hasReviewPeer && (!prompt.isEmpty() || !model.isEmpty() || !revision.isEmpty()))
        || (hasReviewPeer && !startReviewOnIdle && (recipe.value(QStringLiteral("revision")).toString() != revision
            || previewWorkgroupReviewCommands(name, prompt, effectiveModel, session).isEmpty()))) return false;

    ActiveWorkgroup active;
    active.main = session;
    active.name = name;
    active.recipeRevision = recipe.value(QStringLiteral("revision")).toString();
    active.mainToolbarItems = recipe.contains(QStringLiteral("mainToolbarItems"))
        ? recipe.value(QStringLiteral("mainToolbarItems")).toStringList()
        : QStringList{QStringLiteral("peer-switcher"), QStringLiteral("git-navigator"), QStringLiteral("clippings")};
    active.mainToolbarShortcuts = recipe.value(QStringLiteral("mainToolbarShortcuts")).toMap();
    active.autoReviewWhenIdle = automaticReviewEnabled;
    active.autoSendClippingsWhenIdle = automaticClippingSendEnabled;
    active.mainWasBusy = session->isBusy();
    restoreWorkgroupClippingArchives(active);
    m_workgroups.append(active);
    if (m_workgroups.last().mainToolbarItems.contains(QStringLiteral("ai-usage"))) {
        m_workgroups.last().mainUsageGauge = startWorkgroupUsageGauge(session,
            recipe.value(QStringLiteral("mainUsageCommand")).toString(),
            recipe.value(QStringLiteral("mainUsageInterval"), 60).toInt());
    }
    const auto mainFileCommand = recipe.value(QStringLiteral("mainFileCommand")).toString();
    if (!mainFileCommand.isEmpty()) m_workgroups.last().fileCommands.append({session, mainFileCommand});
    const auto fail = [this, session] {
        exitWorkgroup(session);
        return false;
    };
    const auto localDirectory = session->workingDirectory().isEmpty() ? session->initialDirectory() : session->workingDirectory();
    QString remoteDirectory;
    QString remoteDestination;
    if (session->hasSshInfo()) {
        const QUrl url(session->remoteWorkingDirectoryUrl(), QUrl::StrictMode);
        if (!url.isValid() || url.scheme() != QLatin1String("file") || !url.path().startsWith(QLatin1Char('/'))) return fail();
        remoteDirectory = url.path(QUrl::FullyDecoded);
        remoteDestination = session->sshOriginalHostName().isEmpty() ? session->sshHostName() : session->sshOriginalHostName();
        if (!remoteDestination.contains(QLatin1Char('@')) && !session->sshUserName().isEmpty())
            remoteDestination.prepend(session->sshUserName() + QLatin1Char('@'));
        if (!WorkflowStore::validDestination(remoteDestination)) return fail();
    }

    QHash<QString, TerminalSession *> handles;
    handles.insert(QStringLiteral("main"), session);
    for (const auto &rawEntry : entries) {
        const auto entry = rawEntry.toMap();
        const auto kind = entry.value(QStringLiteral("kind")).toString();
        const auto id = entry.value(QStringLiteral("id")).toString();
        const auto title = entry.value(QStringLiteral("name")).toString();
        const auto command = entry.value(QStringLiteral("command")).toString();
        const auto companionPresetName = entry.value(QStringLiteral("presetName")).toString();
        const auto peerShortcut = entry.value(QStringLiteral("shortcut")).toString();
        const auto mode = entry.value(QStringLiteral("mode")).toString();
        const bool waitForChanges = mode == QLatin1String("diff");
        const bool codeReview = mode == QLatin1String("code-review");
        QStringList toolbarItems;
        if (entry.contains(QStringLiteral("toolbarItems"))) {
            toolbarItems = entry.value(QStringLiteral("toolbarItems")).toStringList();
        } else {
            toolbarItems = {QStringLiteral("git-navigator"), QStringLiteral("clippings")};
            if (kind == QLatin1String("peer")) toolbarItems.prepend(QStringLiteral("peer-switcher"));
            if (codeReview) toolbarItems.append(QStringLiteral("review-prompt"));
        }
        const QString launchCommand = codeReview
            ? (startReviewOnIdle ? QString{} : WorkflowStore::workgroupReviewCommand(command, prompt, effectiveModel,
                command.contains(QStringLiteral("\\(codeReviewSystemPromptFile)"))
                    ? WorkflowStore::workgroupReviewSystemPromptFile() : QString{},
                command.contains(QStringLiteral("\\(codeReviewSettingsFile)"))
                    ? WorkflowStore::workgroupReviewSettingsFile() : QString{})) : command;
        LaunchRequest request;
        if (session->hasSshInfo()) {
            request.command = WorkflowStore::workgroupSshCommand(remoteDestination, session->sshPort(), remoteDirectory,
                                                                  launchCommand, waitForChanges);
            request.directory = QDir::homePath();
            request.container = QString{};
            if (request.command->isEmpty()) return fail();
        } else {
            request.contextDirectory = localDirectory.isEmpty() ? QDir::homePath() : localDirectory;
            request.container = session->launchContainerId();
            if (!launchCommand.isEmpty()) {
                auto shell = QStandardPaths::findExecutable(QStringLiteral("sh"));
                if (shell.isEmpty()) shell = QStringLiteral("/bin/sh");
                const QString effectiveCommand = waitForChanges ? WorkflowStore::workgroupWaitForChangesCommand(launchCommand) : launchCommand;
                if (effectiveCommand.isEmpty()) return fail();
                request.command = QStringList{shell, QStringLiteral("-lc"), effectiveCommand};
            }
        }

        QString presetName = session->currentPresetName();
        if (!companionPresetName.isEmpty()) {
            const auto preset = m_presets->preset(companionPresetName);
            if (!preset) return fail();
            presetName = preset->name;
        }
        auto companion = makeSession(m_settings, m_presets, request, presetName, m_containers,
                                     session->launchContainerId());
        if (!companion) return fail();
        companion->setCustomTitle(title);
        auto *created = companion.get();
        if (kind == QLatin1String("peer")) {
            auto *mainTab = tabForSession(session);
            if (!mainTab || !mainTab->addPeer(session, created)) return fail();
            watchSession(*companion.release());
        } else if (kind == QLatin1String("split")) {
            auto *target = handles.value(entry.value(QStringLiteral("parentId")).toString());
            auto *targetTab = tabForSession(target);
            const auto sideName = entry.value(QStringLiteral("side")).toString();
            const Qt::Edge side = sideName == QLatin1String("left") ? Qt::LeftEdge
                : sideName == QLatin1String("right") ? Qt::RightEdge
                : sideName == QLatin1String("top") ? Qt::TopEdge : Qt::BottomEdge;
            if (!targetTab || !targetTab->splitPane(target, created, side)) return fail();
            companion.release();
            watchSession(*created);
            if (auto *branch = targetTab->paneForSession(created)->parentNode()) {
                const qreal ratio = entry.value(QStringLiteral("ratio"), 0.5).toDouble();
                branch->setRatio(side == Qt::LeftEdge || side == Qt::TopEdge ? ratio : 1.0 - ratio);
            }
        } else if (kind == QLatin1String("tab")) {
            auto *tab = new TerminalTab{companion.release()};
            adoptTab(tab);
        } else {
            return fail();
        }
        handles.insert(id, created);
        m_workgroups.last().companions.append(created);
        std::shared_ptr<WorkgroupUsageGaugeState> usageGauge;
        if (toolbarItems.contains(QStringLiteral("ai-usage")))
            usageGauge = startWorkgroupUsageGauge(created, entry.value(QStringLiteral("usageCommand")).toString(),
                entry.value(QStringLiteral("usageInterval"), 60).toInt());
        m_workgroups.last().sessionToolbarItems.append({created, toolbarItems,
            entry.value(QStringLiteral("toolbarShortcuts")).toMap(), usageGauge});
        if (codeReview) {
            m_workgroups.last().reviewPeers.append({created, command});
            m_workgroups.last().reviewSession = created;
            m_workgroups.last().reviewCommand = command;
            m_workgroups.last().reviewModel = effectiveModel;
            m_workgroups.last().reviewWasBusy = created->isBusy();
        }
        if (kind == QLatin1String("peer") && !peerShortcut.isEmpty())
            m_workgroups.last().peerShortcuts.append({created, peerShortcut});
        const auto fileCommand = entry.value(QStringLiteral("fileCommand")).toString();
        if (!fileCommand.isEmpty()) m_workgroups.last().fileCommands.append({created, fileCommand});
    }

    if (auto *mainTab = tabForSession(session)) {
        setCurrentIndex(indexOfTab(mainTab));
        mainTab->setCurrentSession(session);
    }
    Q_EMIT workgroupChanged();
    if (hasReviewPeer) (void)WorkflowStore::saveWorkgroupReviewModel(effectiveModel);
    return true;
}

void TabModel::requestAutomaticWorkgroupReview(TerminalSession *mainSession)
{
    const auto it = std::ranges::find_if(m_workgroups, [mainSession](const ActiveWorkgroup &workgroup) {
        return workgroup.main == mainSession;
    });
    if (it == m_workgroups.end() || !it->autoReviewWhenIdle || it->reviewRequestPending
        || !it->main || it->main->privatePane() || it->main->isReadOnly() || it->main->hasSshInfo()
        || !it->main->launchContainerId().isEmpty() || it->main->state() != Session::State::Running
        || !it->reviewSession || it->reviewSession->privatePane() || it->reviewSession->isReadOnly()
        || it->reviewSession->state() != Session::State::Running || it->reviewSession->isBusy()) return;

    QString prompt;
    const auto savedPrompts = WorkflowStore::workgroupReviewPrompts();
    if (!savedPrompts.isEmpty()) prompt = savedPrompts.constLast().toMap().value(QStringLiteral("text")).toString();
    if (prompt.trimmed().isEmpty())
        prompt = i18nc("@info", "Review the current working tree for correctness, regressions, and missing tests.");
    const auto systemPromptFile = it->reviewCommand.contains(QStringLiteral("\\(codeReviewSystemPromptFile)"))
        ? WorkflowStore::workgroupReviewSystemPromptFile() : QString{};
    const auto settingsFile = it->reviewCommand.contains(QStringLiteral("\\(codeReviewSettingsFile)"))
        ? WorkflowStore::workgroupReviewSettingsFile() : QString{};
    const QString command = WorkflowStore::workgroupReviewCommand(it->reviewCommand, prompt, it->reviewModel,
                                                                   systemPromptFile, settingsFile);
    if (command.isEmpty()) return;

    it->reviewRequestPending = true;
    it->reviewRequestSawBusy = false;
    if (!it->reviewSession->sendInput(command + QLatin1Char('\n'))) {
        it->reviewRequestPending = false;
        it->reviewRequestSawBusy = false;
        return;
    }
    if (it->reviewSession->isBusy()) it->reviewRequestSawBusy = true;
}

void TabModel::requestAutomaticWorkgroupClippings(TerminalSession *reviewSession)
{
    const auto it = std::ranges::find_if(m_workgroups, [reviewSession](const ActiveWorkgroup &workgroup) {
        return workgroup.main == reviewSession || workgroup.reviewSession == reviewSession;
    });
    if (it == m_workgroups.end() || !it->autoSendClippingsWhenIdle || !it->main || it->main->privatePane()
        || it->main->isReadOnly() || it->main->state() != Session::State::Running || it->main->isBusy()
        || !it->reviewSession || it->reviewSession->privatePane() || it->reviewSession->isReadOnly()
        || it->reviewSession->state() != Session::State::Running || it->reviewSession->isBusy()) return;
    QStringList ids;
    auto *source = it->reviewSession.data();
    for (const auto &clipping : it->clippings)
        if (clipping.source == source && !clipping.sentToMain) ids.append(clipping.id);
    if (!ids.isEmpty()) (void)sendWorkgroupClippings(source, ids);
}

bool TabModel::exitWorkgroup(TerminalSession *session)
{
    if (!session) session = currentSession();
    const auto it = std::ranges::find_if(m_workgroups, [session](const ActiveWorkgroup &workgroup) {
        return workgroup.main == session || std::ranges::any_of(workgroup.companions, [session](const auto &companion) {
            return companion == session;
        });
    });
    if (it == m_workgroups.end()) return false;
    ActiveWorkgroup workgroup = *it;
    m_workgroups.erase(it);
    if (workgroup.main) m_workgroupGitRequests.remove(workgroup.main.data());
    for (const auto &companion : workgroup.companions) if (companion) m_workgroupGitRequests.remove(companion.data());
    for (auto companion = workgroup.companions.crbegin(); companion != workgroup.companions.crend(); ++companion) {
        if (*companion && tabForSession(companion->data())) removeSession(companion->data(), false);
    }
    if (workgroup.main) {
        if (auto *tab = tabForSession(workgroup.main)) {
            setCurrentIndex(indexOfTab(tab));
            tab->setCurrentSession(workgroup.main.data());
        }
    }
    Q_EMIT workgroupChanged();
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

    QList<QPointer<TerminalSession>> workgroupMains;
    for (const auto &workgroup : m_workgroups) {
        if (workgroup.main && tabForSession(workgroup.main) == tab) workgroupMains.append(workgroup.main);
    }
    for (const auto &main : workgroupMains) if (main) exitWorkgroup(main);
    bool detachedFromWorkgroup = false;
    for (auto &workgroup : m_workgroups) {
        const auto before = workgroup.companions.size();
        for (auto *session : tab->allSessions())
            workgroup.companions.removeIf([session](const auto &companion) { return companion == session; });
        detachedFromWorkgroup |= before != workgroup.companions.size();
    }
    if (detachedFromWorkgroup) Q_EMIT workgroupChanged();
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

    QList<QPointer<TerminalSession>> owningMains;
    for (const auto &workgroup : m_workgroups) {
        if (workgroup.main == session) owningMains.append(workgroup.main);
    }
    for (const auto &main : owningMains) if (main) exitWorkgroup(main);
    tab = tabForSession(session);
    if (!tab) return nullptr;
    bool detachedFromWorkgroup = false;
    for (auto &workgroup : m_workgroups) {
        const auto before = workgroup.companions.size();
        workgroup.companions.removeIf([session](const auto &companion) { return companion == session; });
        detachedFromWorkgroup |= before != workgroup.companions.size();
    }
    if (detachedFromWorkgroup) Q_EMIT workgroupChanged();

    auto *sourcePane = tab->paneForSession(session);
    if (sourcePane && sourcePane->peerCount() > 1) {
        unwatchSession(session);
        auto *pane = tab->takePane(session);
        if (!pane) watchSession(*session);
        checkAllClosed();
        return pane;
    }

    if (tab->paneCount() == 1) {
        eraseTab(tab);
    } else {
        for (auto *entry : sourcePane->allSessions()) unwatchSession(entry);
    }

    auto *pane = tab->takePane(session);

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

    const auto sessions = pane->allSessions();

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
    Q_EMIT pinBoundaryChanged();
    return true;
}

QStringList TabModel::tabGroups() const
{
    QStringList groups;
    for (const auto *tab : m_tabs) {
        if (!tab->group().isEmpty() && !groups.contains(tab->group())) groups.append(tab->group());
    }
    groups.sort(Qt::CaseInsensitive);
    return groups;
}

QString TabModel::localTabDirectory(TerminalSession *session) const
{
    if (!session || indexOf(session) < 0 || session->privatePane() || session->hasSshInfo()
        || !session->launchContainerId().isEmpty()) return {};
    const auto program = QFileInfo(session->executable()).completeBaseName().toLower();
    if (session->reconnectPending() || program == QLatin1String("ssh") || program == QLatin1String("mosh")
        || program == QLatin1String("sftp") || program == QLatin1String("telnet")) return {};
    const QString path = session->workingDirectory().isEmpty() ? session->initialDirectory() : session->workingDirectory();
    return validDirectory(path) && QFileInfo(path).isReadable() ? path : QString{};
}

bool TabModel::copyTabDirectory(TerminalSession *session) const
{
    const auto directory = localTabDirectory(session);
    if (directory.isEmpty()) return false;
    QGuiApplication::clipboard()->setText(QDir::toNativeSeparators(directory));
    return true;
}

bool TabModel::newTabHere(TerminalSession *session)
{
    const auto directory = localTabDirectory(session);
    if (directory.isEmpty()) return false;
    const int after = indexOf(session) + 1;
    if (!launchTab({.command = QStringList{}, .directory = directory, .container = QString{}}, TerminalPresets::builtinPresetName())) return false;
    moveTab(currentIndex(), after);
    return true;
}

bool TabModel::splitTabPane(TerminalSession *session, Qt::Edge edge)
{
    if (!session || indexOf(session) < 0 || (edge != Qt::RightEdge && edge != Qt::BottomEdge)) return false;
    return splitPane(session, edge, {.contextDirectory = session->workingDirectory()});
}

void TabModel::pruneCollapsedGroups()
{
    if (m_collapsedGroups.removeIf([this](const QString &name) {
            return std::ranges::none_of(m_tabs, [&](const TerminalTab *tab) { return tab->group() == name; });
        })) Q_EMIT collapsedGroupsChanged();
}

bool TabModel::toggleTabGroup(const QString &group)
{
    if (!tabGroups().contains(group)) return false;
    if (!m_collapsedGroups.removeOne(group)) m_collapsedGroups.append(group);
    Q_EMIT collapsedGroupsChanged();
    return true;
}

QList<TerminalTab *> TabModel::orderedSelection(const QVariantList &tabs) const
{
    QSet<TerminalTab *> wanted;
    for (const auto &value : tabs) {
        auto *tab = value.value<TerminalTab *>();
        if (!tab || !m_tabs.contains(tab) || wanted.contains(tab)) return {};
        wanted.insert(tab);
    }
    QList<TerminalTab *> result;
    for (auto *tab : m_tabs) if (wanted.contains(tab)) result.append(tab);
    return result;
}

bool TabModel::updateTabs(const QVariantList &tabs, const QString &operation, const QString &group)
{
    const auto selected = orderedSelection(tabs);
    if (selected.isEmpty()) return false;
    if (operation == QLatin1String("group")) {
        if (group.size() > 48 || (!group.isEmpty() && !WorkflowStore::validName(group))) return false;
        for (auto *tab : selected) setTabGroup(tab, group);
    } else if (operation == QLatin1String("pin")) {
        for (auto *tab : selected) setTabPinned(tab, true);
    } else if (operation == QLatin1String("unpin")) {
        for (auto it = selected.crbegin(); it != selected.crend(); ++it) setTabPinned(*it, false);
    } else if (operation == QLatin1String("first") || operation == QLatin1String("last")) {
        const bool first = operation == QLatin1String("first");
        const QSet<TerminalTab *> wanted(selected.cbegin(), selected.cend());
        auto order = m_tabs;
        const int boundary = pinnedCount();
        const auto leading = [&](TerminalTab *tab) { return wanted.contains(tab) == first; };
        std::stable_partition(order.begin(), order.begin() + boundary, leading);
        std::stable_partition(order.begin() + boundary, order.end(), leading);
        for (int i = 0; i < order.size(); ++i) moveTabUnchecked(indexOfTab(order.at(i)), i);
    } else if (operation == QLatin1String("close")) {
        QList<QPointer<TerminalTab>> targets;
        for (auto *tab : selected) if (!tab->pinned()) targets.append(tab);
        if (targets.isEmpty() || (targets.size() == count() && blockUnsavedClose())) return false;
        cancelClose();
        CloseRequest request{m_closeRequestSerial, CloseScope::Tabs, nullptr, nullptr, false, targets};
        request.selectedOnly = true;
        reviewTabClosure(request);
    } else {
        return false;
    }
    return true;
}

bool TabModel::setTabGroup(TerminalTab *tab, const QString &group)
{
    if (indexOfTab(tab) < 0 || group.size() > 48 || (!group.isEmpty() && !WorkflowStore::validName(group))) return false;
    tab->setGroup(group);
    pruneCollapsedGroups();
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
            {QStringLiteral("directories"), item.directories}, {QStringLiteral("pane"), item.layout.isEmpty()},
            {QStringLiteral("available"), std::ranges::all_of(item.directories, validDirectory)}});
    }
    return result;
}

void TabModel::clearClosedTabs()
{
    m_closedTabs.clear();
    Q_EMIT closedTabsChanged();
}

QByteArray TabModel::freshLayout(TerminalTab *tab, QStringList &directories) const
{
    if (!canDuplicateTab(tab)) return {};
    const auto builtin = m_presets->preset(TerminalPresets::builtinPresetName());
    if (!builtin) return {};
    for (auto *session : tab->sessions()) {
        directories.append(localTabDirectory(session));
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
    if (tree.isEmpty()) return {};
    const auto bytes = QJsonDocument(QJsonObject{{QStringLiteral("version"), 1}, {QStringLiteral("active"), 0},
        {QStringLiteral("tabs"), QJsonArray{QJsonObject{{QStringLiteral("title"), tab->customTitle()}, {QStringLiteral("group"), tab->group()},
            {QStringLiteral("launchTitle"), tab->launchTitle()}, {QStringLiteral("tabColor"), tab->tabColor()},
            {QStringLiteral("customIcon"), tab->customIcon()}, {QStringLiteral("active"), tab->sessions().indexOf(tab->currentSession())}, {QStringLiteral("tree"), clean(clean, tree)}}}}}
        ).toJson(QJsonDocument::Compact);
    if (!portableLayout(bytes, {})) return {};
    return bytes;
}

bool TabModel::canDuplicateTab(TerminalTab *tab) const
{
    if (!tab || indexOfTab(tab) < 0 || tab->paneCount() == 0 || tab->paneCount() > MaxLayoutPanes) return false;
    return std::ranges::all_of(tab->sessions(), [this](auto *session) {
        return localShellRecipe(*session, true) && !localTabDirectory(session).isEmpty();
    });
}

bool TabModel::duplicateTab(TerminalTab *tab)
{
    QStringList directories;
    const auto bytes = freshLayout(tab, directories);
    if (bytes.isEmpty()) return false;
    const int after = indexOfTab(tab) + 1;
    if (!restorePreparedWorkspace(bytes, false)) return false;
    moveTab(currentIndex(), after);
    return true;
}

void TabModel::rememberClosedTab(TerminalTab *tab)
{
    if (!tab || tab->paneCount() > 16) return;
    QStringList directories;
    const auto bytes = freshLayout(tab, directories);
    if (bytes.isEmpty()) return;
    const auto label = tab->customTitle().isEmpty() ? QFileInfo(directories.first()).fileName() : tab->customTitle();
    m_closedTabs.prepend({QUuid::createUuid().toString(QUuid::WithoutBraces), label.isEmpty() ? directories.first() : label, directories, bytes});
    while (m_closedTabs.size() > 16) m_closedTabs.removeLast();
    Q_EMIT closedTabsChanged();
}

void TabModel::rememberClosedPane(TerminalTab *tab, TerminalSession *session)
{
    auto *pane = tab->paneForSession(session);
    auto *parent = pane ? pane->parentNode() : nullptr;
    if (!parent || !localShellRecipe(*session, true)) return;
    const auto directory = localTabDirectory(session);
    if (directory.isEmpty()) return;

    const bool first = parent->first() == pane;
    const auto edge = parent->orientation() == Qt::Horizontal ? (first ? Qt::LeftEdge : Qt::RightEdge)
                                                            : (first ? Qt::TopEdge : Qt::BottomEdge);
    const auto label = QFileInfo(directory).fileName();
    m_closedTabs.prepend({QUuid::createUuid().toString(QUuid::WithoutBraces), label.isEmpty() ? directory : label,
                          {directory}, {}, tab, first ? parent->second() : parent->first(), edge, parent->ratio()});
    while (m_closedTabs.size() > 16) m_closedTabs.removeLast();
    Q_EMIT closedTabsChanged();
}

bool TabModel::reopenClosedTab(const QString &id)
{
    const auto found = std::ranges::find_if(m_closedTabs, [&](const auto &item) { return item.id == id; });
    if (found == m_closedTabs.end()) return false;
    const auto item = *found;
    if (!std::ranges::all_of(item.directories, validDirectory)) return false;
    if (!item.layout.isEmpty()) {
        if (!restorePreparedWorkspace(item.layout, false)) return false;
    } else {
        // Always launch a clean local shell. Never inherit a neighbouring SSH or container session.
        const LaunchRequest request{.command = QStringList{}, .directory = item.directories.first()};
        const auto preset = TerminalPresets::builtinPresetName();
        auto *tab = item.tab.data();
        auto *sibling = item.sibling.data();
        if (tab && indexOfTab(tab) >= 0 && sibling && tab->containsNode(sibling)) {
            auto session = makeSession(m_settings, m_presets, request, preset, m_containers);
            if (!session || !tab->restoreSplit(sibling, session.get(), item.edge, item.ratio)) return false;
            watchSession(*session.release());
            setCurrentIndex(indexOfTab(tab));
        } else if (!launchTab(request, preset)) {
            return false;
        }
    }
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

QList<QPointer<TerminalTab>> TabModel::closeCandidates(TerminalTab *keep, bool following) const
{
    QList<QPointer<TerminalTab>> targets;
    const int index = indexOfTab(keep);
    if (index < 0) return targets;
    for (int i = following ? index + 1 : 0; i < count(); ++i) {
        auto *tab = tabAt(i);
        if (tab != keep && !tab->pinned()) targets.append(tab);
    }
    return targets;
}

int TabModel::closeCandidateCount(TerminalTab *keep, bool following) const
{
    return static_cast<int>(closeCandidates(keep, following).size());
}

bool TabModel::matchesCloseRequest(const CloseRequest &request) const
{
    if (request.targets.isEmpty()) return false;
    if (!request.selectedOnly && (!request.tab || request.targets != closeCandidates(request.tab, request.following))) return false;
    QList<QPointer<TerminalSession>> panes;
    for (const auto &tab : request.targets) {
        if (!tab || tab->pinned() || indexOfTab(tab) < 0) return false;
        for (auto *pane : tab->allSessions()) panes.append(pane);
    }
    return panes == request.panes;
}

void TabModel::requestCloseTabs(TerminalTab *keep, bool following)
{
    const auto targets = closeCandidates(keep, following);
    if (targets.isEmpty()) return;
    cancelClose();
    reviewTabClosure({m_closeRequestSerial, CloseScope::Tabs, nullptr, keep, following, targets});
}

void TabModel::reviewTabClosure(CloseRequest request)
{
    for (const auto &tab : request.targets) {
        for (auto *pane : tab->allSessions()) request.panes.append(pane);
    }
    checkRunningCommands(request.panes, this, [this, request](bool running) {
        if (request.id != m_closeRequestSerial || !matchesCloseRequest(request)) return;
        // Always review a bulk operation, even when ordinary close prompts are disabled.
        QStringList labels;
        for (const auto &tab : request.targets) {
            if (labels.size() == 5) {
                labels.append(i18np("and %1 more tab", "and %1 more tabs", request.targets.size() - labels.size()));
                break;
            }
            const auto title = tab->title().simplified().left(48);
            labels.append(title.isEmpty() ? i18n("Terminal") : title);
        }
        const auto message = i18np("Close %1 tab?", "Close %1 tabs?", request.targets.size())
            + QLatin1Char(' ') + (running ? i18n("Running commands will stop.") : i18n("All panes in these tabs will close."))
            + QStringLiteral("\n\n") + labels.join(QLatin1Char('\n'));
        m_pendingClose = request;
        Q_EMIT closeConfirmationRequested(request.id, CloseScope::Tabs, message);
    });
}

void TabModel::confirmClose(quint64 requestId, bool doNotAskAgain)
{
    if (!m_pendingClose || m_pendingClose->id != requestId) {
        return;
    }

    const CloseRequest request{*m_pendingClose};
    cancelClose();

    if ((request.scope == CloseScope::Session && (!request.session || indexOf(request.session) < 0))
        || (request.scope == CloseScope::Tab && (!request.tab || indexOfTab(request.tab) < 0))) {
        return;
    }

    if (doNotAskAgain && request.scope != CloseScope::Tabs && !m_settings->isConfirmCloseRunningImmutable()) {
        m_settings->setConfirmCloseRunning(false);
        if (!m_settings->saveChanges()) {
            m_settings->setConfirmCloseRunning(true);
        }
    }

    switch (request.scope) {
    case CloseScope::Session:
        if (auto *tab = tabForSession(request.session); tab && (tab->paneCount() > 1 || !tab->pinned())) removeSession(request.session, true);
        break;
    case CloseScope::Tab:
        if (!request.tab->pinned()) removeTab(request.tab, true);
        break;
    case CloseScope::Tabs:
        if (!matchesCloseRequest(request) || (request.targets.size() == count() && blockUnsavedClose())) return;
        for (const auto &tab : request.targets) {
            if (tab && !tab->pinned() && indexOfTab(tab) >= 0) removeTab(tab, true);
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

void TabModel::requestCloseConfirmation(CloseScope scope, TerminalSession *session)
{
    auto *tab = tabForSession(session);
    m_pendingClose = CloseRequest{m_closeRequestSerial, scope, session, tab};

    if (tab && (scope == CloseScope::Tab || tab->paneCount() == 1)) {
        Q_EMIT closeConfirmationRequested(m_pendingClose->id, CloseScope::Tab, tab->title());
    } else {
        Q_EMIT closeConfirmationRequested(m_pendingClose->id, scope, session ? session->title() : QString());
    }
}

QList<QPointer<TerminalSession>> TabModel::sessionSnapshot() const
{
    QList<QPointer<TerminalSession>> result;

    for (const auto *tab : m_tabs) {
        std::ranges::copy(tab->allSessions(), std::back_inserter(result));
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
        const auto sessions = tab->allSessions();
        const QList<QPointer<TerminalSession>> snapshot{sessions.cbegin(), sessions.cend()};
        checkRunningCommands(snapshot, this, [this, target, snapshot, serial](bool running) {
            if (serial != m_closeRequestSerial || !target || indexOfTab(target) < 0) {
                return;
            }

            const auto sessions = target->allSessions();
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

bool TabModel::blockUnsavedClose()
{
    if (!m_unsavedWork) return false;
    Q_EMIT unsavedCloseBlocked();
    return true;
}

void TabModel::closeAll(bool force)
{
    cancelClose();
    if (blockUnsavedClose()) return;

    if (!force && m_settings->confirmCloseRunning()) {
        const auto serial = m_closeRequestSerial;
        const auto snapshot = sessionSnapshot();
        checkRunningCommands(snapshot, this, [this, snapshot, serial](bool running) {
            if (serial != m_closeRequestSerial) {
                return;
            }

            if (snapshot != sessionSnapshot()) {
                closeAll();
            } else if (m_settings->confirmCloseRunning() && (running || pinnedCount() > 0)) {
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

    if (m_pendingClose && (m_pendingClose->scope == CloseScope::Tabs || m_pendingClose->tab == tab || tab->indexOf(m_pendingClose->session) >= 0)) {
        cancelClose();
    }

    const auto *current = currentTab();
    beginRemoveRows({}, row, row);
    m_tabs.removeAt(row);
    m_activationHistory.removeOne(tab);
    m_currentIndex = m_tabs.indexOf(current == tab ? m_activationHistory.value(0) : current);
    endRemoveRows();
    pruneCollapsedGroups();
    disconnect(tab, nullptr, this, nullptr);

    const auto sessions = tab->allSessions();

    for (auto *session : sessions) {
        unwatchSession(session);
    }

    Q_EMIT countChanged();
    if (tab->pinned()) Q_EMIT pinBoundaryChanged();
    Q_EMIT currentIndexChanged();
    // Removing a background tab can shift the current index without changing
    // focus. Do not acknowledge a pending bell on the still-selected session.
    if (current == tab) {
        Q_EMIT currentSessionChanged();
    }
}

void TabModel::removeTab(TerminalTab *tab, bool remember)
{
    // A close action can outlive its command check. Protect editors that
    // gained unsaved changes while the confirmation was pending.
    if (remember && count() == 1 && blockUnsavedClose()) {
        return;
    }
    QList<QPointer<TerminalSession>> workgroupMains;
    for (const auto &workgroup : m_workgroups) {
        if (workgroup.main && tabForSession(workgroup.main) == tab) workgroupMains.append(workgroup.main);
    }
    for (const auto &main : workgroupMains) if (main) exitWorkgroup(main);
    if (indexOfTab(tab) < 0) return;
    bool detachedFromWorkgroup = false;
    for (auto &workgroup : m_workgroups) {
        const auto before = workgroup.companions.size();
        for (auto *session : tab->allSessions())
            workgroup.companions.removeIf([session](const auto &companion) { return companion == session; });
        detachedFromWorkgroup |= before != workgroup.companions.size();
    }
    if (detachedFromWorkgroup) Q_EMIT workgroupChanged();
    if (remember) rememberClosedTab(tab);
    eraseTab(tab);
    const auto sessions = tab->allSessions();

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

    bool isWorkgroupMain = false;
    for (const auto &workgroup : m_workgroups) isWorkgroupMain |= workgroup.main == session;
    if (isWorkgroupMain) {
        exitWorkgroup(session);
        tab = tabForSession(session);
        if (!tab) return;
    }

    bool removedCompanion = false;
    for (auto &workgroup : m_workgroups) {
        const auto before = workgroup.companions.size();
        workgroup.companions.removeIf([session](const auto &companion) { return companion == session; });
        removedCompanion |= before != workgroup.companions.size();
        workgroup.sessionToolbarItems.removeIf([session](const ActiveWorkgroup::SessionToolbarItems &entry) {
            return entry.session == session;
        });
    }
    if (removedCompanion) Q_EMIT workgroupChanged();

    auto *paneNode = tab->paneForSession(session);
    if (paneNode && paneNode->peerCount() > 1) {
        if (m_pendingClose && m_pendingClose->session == session) cancelClose();
        if (remember) rememberClosedPane(tab, session);
        unwatchSession(session);
        if (!tab->removePeer(session)) {
            watchSession(*session);
            return;
        }
        session->setParent(this);
        closeProcesses({session});
        return;
    }

    if (tab->paneCount() == 1) {
        removeTab(tab, remember);

        return;
    }

    if (m_pendingClose && m_pendingClose->session == session) {
        cancelClose();
    }

    if (remember) rememberClosedPane(tab, session);
    unwatchSession(session);
    auto *pane = tab->takePane(session);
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
        session->cancelReconnect();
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
