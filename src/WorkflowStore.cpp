// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "WorkflowStore.h"

#include <QDir>
#include <QDirIterator>
#include <QCryptographicHash>
#include <QCoreApplication>
#include <QLockFile>
#include <QSet>
#include <QColor>
#include <QKeySequence>
#include <memory>
#include <KLocalizedString>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QHash>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QUrl>
#include <algorithm>
#include <optional>
#if defined(Q_OS_LINUX) || defined(Q_OS_MACOS)
#include <sys/stat.h>
#endif

namespace Kwi::WorkflowStore
{
namespace
{
constexpr qsizetype MaxBytes = 1024 * 1024;
constexpr qsizetype MaxEntries = 256;

QString path(Kind kind)
{
    const auto directory = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QString filename;
    switch (kind) {
    case Kind::Snippets: filename = QStringLiteral("snippets-v1.json"); break;
    case Kind::Hosts: filename = QStringLiteral("hosts-v1.json"); break;
    case Kind::SerialProfiles: filename = QStringLiteral("serial-profiles-v1.json"); break;
    case Kind::OutputWatchRecipes: filename = QStringLiteral("output-watch-recipes-v1.json"); break;
    case Kind::MacroRecipes: filename = QStringLiteral("macro-recipes-v1.json"); break;
    case Kind::Workgroups: filename = QStringLiteral("workgroups-v1.json"); break;
    }
    return directory.isEmpty() ? QString{} : QDir(directory).filePath(filename);
}

QString workgroupReviewSystemPromptPath()
{
    const auto directory = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
    return directory.isEmpty() ? QString{} : QDir(directory).filePath(QStringLiteral("workgroup-review-system-prompt.md"));
}

QString workgroupReviewSettingsPath()
{
    const auto directory = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
    return directory.isEmpty() ? QString{} : QDir(directory).filePath(QStringLiteral("workgroup-review-settings.json"));
}

constexpr qsizetype MaxWorkgroupClippingArchives = 20;
constexpr qsizetype MaxWorkgroupArchivedClippingBytes = 256 * 1024;
constexpr qsizetype MaxWorkgroupClippingArchiveFileBytes = 1024 * 1024;

QString workgroupClippingArchivePath(const QString &name)
{
    if (!validName(name) || name.size() > 100) return {};
    const auto directory = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
    if (directory.isEmpty()) return {};
    const auto key = QCryptographicHash::hash(name.toUtf8(), QCryptographicHash::Sha256).toHex();
    return QDir(directory).filePath(QStringLiteral("workgroup-clipping-archives/%1.json").arg(QString::fromLatin1(key)));
}

bool validWorkgroupClippingArchiveDocument(const QJsonObject &document, const QString &name)
{
    if (!validName(name) || name.size() > 100 || document.size() != 4
        || document.value(QStringLiteral("version")).toInt(-1) != 1
        || document.value(QStringLiteral("name")).toString() != name
        || !document.value(QStringLiteral("revision")).isString()
        || document.value(QStringLiteral("revision")).toString().isEmpty()
        || document.value(QStringLiteral("revision")).toString().size() > 128
        || !validText(document.value(QStringLiteral("revision")).toString())
        || !document.value(QStringLiteral("archives")).isArray()) return false;
    const auto archives = document.value(QStringLiteral("archives")).toArray();
    if (archives.isEmpty() || archives.size() > MaxWorkgroupClippingArchives) return false;

    qsizetype storedBytes{0};
    QSet<QString> archiveIds;
    QSet<QString> clippingIds;
    for (const auto &archiveValue : archives) {
        if (!archiveValue.isObject()) return false;
        const auto archive = archiveValue.toObject();
        const auto id = archive.value(QStringLiteral("id")).toString();
        const auto archivedAt = archive.value(QStringLiteral("archivedAt")).toString();
        const auto clippingsValue = archive.value(QStringLiteral("clippings"));
        if (archive.size() != 3 || id.isEmpty() || id.size() > 64 || !validText(id)
            || archivedAt.isEmpty() || archivedAt.size() > 64 || !validText(archivedAt)
            || !clippingsValue.isArray() || clippingsValue.toArray().isEmpty()
            || clippingsValue.toArray().size() > 100 || archiveIds.contains(id)) return false;
        archiveIds.insert(id);
        storedBytes += id.toUtf8().size() + archivedAt.toUtf8().size();
        for (const auto &clippingValue : clippingsValue.toArray()) {
            if (!clippingValue.isObject()) return false;
            const auto clipping = clippingValue.toObject();
            const auto clippingId = clipping.value(QStringLiteral("id")).toString();
            const auto type = clipping.value(QStringLiteral("type")).toString();
            const auto title = clipping.value(QStringLiteral("title")).toString();
            const auto detail = clipping.value(QStringLiteral("detail")).toString();
            const auto source = clipping.value(QStringLiteral("source")).toString();
            if (clipping.size() != 6 || clippingId.isEmpty() || clippingId.size() > 64 || !validText(clippingId)
                || clippingIds.contains(clippingId) || !clipping.value(QStringLiteral("type")).isString()
                || type.isEmpty() || type.toUtf8().size() > 128 || !validText(type)
                || !clipping.value(QStringLiteral("title")).isString()
                || title.toUtf8().size() > 256 || !validText(title) || detail.trimmed().isEmpty()
                || !clipping.value(QStringLiteral("detail")).isString()
                || detail.toUtf8().size() > 8192 || !validText(detail)
                || !clipping.value(QStringLiteral("source")).isString() || source.toUtf8().size() > 512
                || !validText(source) || !clipping.value(QStringLiteral("sentToMain")).isBool()) return false;
            clippingIds.insert(clippingId);
            storedBytes += clippingId.toUtf8().size() + type.toUtf8().size() + title.toUtf8().size()
                + detail.toUtf8().size() + source.toUtf8().size();
            if (storedBytes > MaxWorkgroupArchivedClippingBytes) return false;
        }
    }
    return true;
}

std::optional<QJsonObject> readWorkgroupClippingArchiveDocument(const QString &name)
{
    const auto fileName = workgroupClippingArchivePath(name);
    if (fileName.isEmpty()) return std::nullopt;
    const QFileInfo info(fileName);
    if (!info.exists()) return QJsonObject{};
    if (info.isSymLink() || !info.isFile() || info.size() > MaxWorkgroupClippingArchiveFileBytes) return std::nullopt;
    QFile file(fileName);
    if (!file.open(QIODevice::ReadOnly)) return std::nullopt;
    const auto bytes = file.read(MaxWorkgroupClippingArchiveFileBytes + 1);
    if (bytes.size() > MaxWorkgroupClippingArchiveFileBytes || file.error() != QFileDevice::NoError) return std::nullopt;
    const auto parsed = QJsonDocument::fromJson(bytes);
    if (!parsed.isObject() || !validWorkgroupClippingArchiveDocument(parsed.object(), name)) return std::nullopt;
    return parsed.object();
}

const QString &defaultWorkgroupReviewSystemPrompt()
{
    static const QString prompt = QStringLiteral(
        "Review the current working tree for correctness, regressions, and missing tests. Report only actionable findings, ordered by severity. "
        "For each finding, name the affected file and line and explain the concrete impact.\n\n"
        "In kwiNG Workgroups, publish each finding as a Code Review Comment with the session-scoped command:\n"
        "kwing --workgroup-review-add-clipping --clipping-type \"Code Review Comment\" --clipping-title \"<short title>\" --clipping-detail \"<path:line and explanation>\"\n"
        "If you later retract a finding you added, use `kwing --workgroup-review-delete-clipping <clipping-id>`. "
        "These review-scoped commands always target this session; do not add a `--target` option.");
    return prompt;
}

std::optional<QJsonObject> serialProfile(const QString &value)
{
    if (value.size() > 512) return std::nullopt;
    const auto doc = QJsonDocument::fromJson(value.toUtf8());
    if (!doc.isObject()) return std::nullopt;
    const auto object = doc.object();
    if (object.size() != 5 || !object.value(QStringLiteral("parity")).isString()
        || !object.value(QStringLiteral("flow")).isString()
        || !serialFramingValid(object.value(QStringLiteral("baud")).toInt(-1),
            object.value(QStringLiteral("dataBits")).toInt(-1), object.value(QStringLiteral("stopBits")).toInt(-1),
            object.value(QStringLiteral("parity")).toString(), object.value(QStringLiteral("flow")).toString())) return std::nullopt;
    return object;
}

std::optional<QJsonObject> watchRecipe(const QString &value)
{
    if (value.size() > 8192) return std::nullopt;
    const auto doc = QJsonDocument::fromJson(value.toUtf8());
    if (!doc.isObject()) return std::nullopt;
    const auto object = doc.object();
    if (!object.value(QStringLiteral("repeat")).isBool())return std::nullopt;
    const bool hasAction = object.contains(QStringLiteral("action"));
    if (hasAction) {
        const auto action = object.value(QStringLiteral("action")).toObject();
        if (!object.value(QStringLiteral("action")).isObject() || action.size() != 4
            || !action.value(QStringLiteral("type")).isString()
            || !action.value(QStringLiteral("valueTemplate")).isString()
            || !action.value(QStringLiteral("variableName")).isString()
            || !action.value(QStringLiteral("stopProcessing")).isBool()
            || !validWatchAction(action.value(QStringLiteral("type")).toString(),
                action.value(QStringLiteral("valueTemplate")).toString(), action.value(QStringLiteral("variableName")).toString())) {
            return std::nullopt;
        }
        const auto actionType = action.value(QStringLiteral("type")).toString();
        if ((actionType == QStringLiteral("highlight-text") || actionType == QStringLiteral("highlight-line")
                || actionType == QStringLiteral("make-hyperlink") || actionType == QStringLiteral("annotate")
                || actionType == QStringLiteral("open-credential-vault") || actionType == QStringLiteral("change-style")
                || actionType == QStringLiteral("report-directory") || actionType == QStringLiteral("report-user-host")
                || actionType == QStringLiteral("report-prompt"))
            && object.value(QStringLiteral("matchType")).toString() != QStringLiteral("regex")) return std::nullopt;
        if (actionType == QStringLiteral("capture-output")
            && object.value(QStringLiteral("matchType")).toString() != QStringLiteral("regex")
            && object.value(QStringLiteral("matchType")).toString() != QStringLiteral("event")) return std::nullopt;
    }
    if(object.contains(QStringLiteral("matchType"))){
        const auto matchType=object.value(QStringLiteral("matchType")).toString();
        if(matchType==QStringLiteral("regex")){
            const bool hasInstant = object.contains(QStringLiteral("instant"));
            const bool hasJobFilter = object.contains(QStringLiteral("jobFilter"));
            if(object.size()!=3+(hasAction?1:0)+(hasInstant?1:0)+(hasJobFilter?1:0)
               ||!object.value(QStringLiteral("phrase")).isString()
               ||!validWatchPattern(object.value(QStringLiteral("phrase")).toString())
               ||(hasInstant&&!object.value(QStringLiteral("instant")).isBool())
               ||(hasJobFilter&&(!object.value(QStringLiteral("jobFilter")).isString()
                   ||!validWatchJobFilter(object.value(QStringLiteral("jobFilter")).toString()))))return std::nullopt;
            return object;
        }
        if(matchType==QStringLiteral("event")){
            const auto eventType=object.value(QStringLiteral("eventType")).toString();
            const auto eventFilter=object.value(QStringLiteral("eventFilter")).toString();
            if(!hasAction||object.size()!=5||!object.value(QStringLiteral("eventType")).isString()
               ||!object.value(QStringLiteral("eventFilter")).isString()||!validWatchEvent(eventType,eventFilter)
               ||(eventType==QStringLiteral("session-ended")
                   && object.value(QStringLiteral("action")).toObject().value(QStringLiteral("type")).toString()!=QStringLiteral("notify")
                   && object.value(QStringLiteral("action")).toObject().value(QStringLiteral("type")).toString()!=QStringLiteral("show-alert")))
                return std::nullopt;
            return object;
        }
        return std::nullopt;
    }
    if(!validWatchPhrase(object.value(QStringLiteral("phrase")).toString()))return std::nullopt;
    if(object.size()==2+(hasAction?1:0))return object;
    if(object.size()!=4+(hasAction?1:0) || !object.value(QStringLiteral("terms")).isArray())return std::nullopt;
    QStringList terms;
    for(const auto &term:object.value(QStringLiteral("terms")).toArray()){
        if(!term.isString())return std::nullopt;
        terms.append(term.toString());
    }
    if(terms.isEmpty()||terms.first()!=object.value(QStringLiteral("phrase")).toString()
       || !validWatchConditions(terms,object.value(QStringLiteral("mode")).toString()))return std::nullopt;
    return object;
}

std::optional<QJsonObject> macroRecipe(const QString &value)
{
    if(value.size()>65536)return std::nullopt;
    const auto doc=QJsonDocument::fromJson(value.toUtf8());
    if(!doc.isObject())return std::nullopt;
    const auto object=doc.object();
    const auto steps=object.value(QStringLiteral("steps")).toArray();
    if(object.size()!=1||steps.isEmpty()||steps.size()>16)return std::nullopt;
    qsizetype size=0;
    for(const auto &entry:steps){
        const auto step=entry.toObject();
        const auto label=step.value(QStringLiteral("label")).toString();
        const auto kind=step.value(QStringLiteral("kind")).toString();
        const auto text=step.value(QStringLiteral("text")).toString();
        size+=text.size();
        const bool graph=step.contains(QStringLiteral("id"))||step.contains(QStringLiteral("requires"));
        const bool compensation=step.contains(QStringLiteral("rollback"));
        const bool timeout=step.contains(QStringLiteral("timeoutSeconds"));
        const bool undoTimeout=step.contains(QStringLiteral("rollbackTimeoutSeconds"));
        const bool inputs=step.contains(QStringLiteral("inputs"));
        const bool successCodes=step.contains(QStringLiteral("successExitCodes"));
        if(successCodes){
            const auto codes=step.value(QStringLiteral("successExitCodes")).toArray();
            if(kind!=QStringLiteral("command")||codes.isEmpty()||codes.size()>8)return std::nullopt;
            QSet<int> seen;
            for(const auto &entry:codes){
                const int code=entry.toInt(-1);
                if(code<0||code>255||seen.contains(code))return std::nullopt;
                seen.insert(code);
            }
        }
        if(inputs&&(kind!=QStringLiteral("command")||!step.value(QStringLiteral("inputs")).isObject()||
            step.value(QStringLiteral("inputs")).toObject().isEmpty()))return std::nullopt;
        const auto validTimeout=[](const QJsonValue &value){const int seconds=value.toInt(-1);return seconds>=1&&seconds<=3600;};
        if(timeout&&(kind!=QStringLiteral("command")||!validTimeout(step.value(QStringLiteral("timeoutSeconds")))))return std::nullopt;
        if(undoTimeout&&(!compensation||!validTimeout(step.value(QStringLiteral("rollbackTimeoutSeconds")))))return std::nullopt;
        if(compensation){
            const auto undo=step.value(QStringLiteral("rollback")).toString();
            size+=undo.size();
            if(kind!=QStringLiteral("command")||!validText(undo)||undo.trimmed().isEmpty()||undo.size()>4096)return std::nullopt;
        }
        if(graph&&(!step.value(QStringLiteral("id")).isString()||!step.value(QStringLiteral("requires")).isArray()))return std::nullopt;
        if(step.size()!=3+(graph?2:0)+(compensation?1:0)+(timeout?1:0)+(undoTimeout?1:0)+(inputs?1:0)+(successCodes?1:0)||!validName(label)||!validText(text)||text.trimmed().isEmpty()||text.size()>4096||size>16384||
           (kind!=QStringLiteral("draft")&&kind!=QStringLiteral("copy")&&kind!=QStringLiteral("note")&&
            kind!=QStringLiteral("command")&&kind!=QStringLiteral("wait")))return std::nullopt;
        if(kind==QStringLiteral("wait")){
            bool ok=false;const auto seconds=text.toInt(&ok);
            if(!ok||seconds<1||seconds>3600||QString::number(seconds)!=text)return std::nullopt;
        }
    }
    if(!macroInputs(steps.toVariantList())||orderedMacroSteps(steps.toVariantList()).isEmpty())return std::nullopt;
    return object;
}

std::optional<QJsonObject> workgroupRecipe(const QString &value)
{
    if (value.size() > 32768) return std::nullopt;
    const auto doc = QJsonDocument::fromJson(value.toUtf8());
    if (!doc.isObject()) return std::nullopt;
    const auto object = doc.object();
    const auto sessions = object.value(QStringLiteral("sessions")).toArray();
    const bool autoReviewWhenIdle = object.value(QStringLiteral("autoReviewWhenIdle")).toBool();
    const bool autoSendClippingsWhenIdle = object.value(QStringLiteral("autoSendClippingsWhenIdle")).toBool();
    const bool hasMainToolbarItems = object.contains(QStringLiteral("mainToolbarItems"));
    const bool hasMainToolbarShortcuts = object.contains(QStringLiteral("mainToolbarShortcuts"));
    const bool hasMainFileCommand = object.contains(QStringLiteral("mainFileCommand"));
    const bool hasMainUsageCommand = object.contains(QStringLiteral("mainUsageCommand"));
    const bool hasMainUsageInterval = object.contains(QStringLiteral("mainUsageInterval"));
    QSet<QString> shortcuts;
    const auto validToolbarItems = [](const QJsonValue &value) {
        if (!value.isArray() || value.toArray().size() > 8) return false;
        static const QSet<QString> allowedItems{QStringLiteral("peer-switcher"), QStringLiteral("git-navigator"),
            QStringLiteral("clippings"), QStringLiteral("review-prompt"), QStringLiteral("auto-review"),
            QStringLiteral("auto-send-clippings"), QStringLiteral("ai-usage"), QStringLiteral("spacer")};
        QSet<QString> seen;
        for (const auto &item : value.toArray()) {
            if (!item.isString() || !allowedItems.contains(item.toString()) || seen.contains(item.toString())) return false;
            seen.insert(item.toString());
        }
        return true;
    };
    const auto hasGitNavigator = [](const QJsonValue &value) {
        if (!value.isArray()) return false;
        for (const auto &item : value.toArray()) {
            if (item.isString() && item.toString() == QLatin1String("git-navigator")) return true;
        }
        return false;
    };
    const auto hasAiUsage = [](const QJsonValue &value) {
        if (!value.isArray()) return false;
        for (const auto &item : value.toArray()) {
            if (item.isString() && item.toString() == QLatin1String("ai-usage")) return true;
        }
        return false;
    };
    const auto validUsageCommand = [](const QJsonValue &value) {
        const QString text = value.toString();
        return value.isString() && !text.trimmed().isEmpty() && text.toUtf8().size() <= 1024
            && validText(text) && !text.contains(QLatin1Char('\n')) && !text.contains(QLatin1Char('\r'));
    };
    const auto validUsageInterval = [](const QJsonValue &value) {
        return value.isDouble() && value.toInt(-1) >= 5 && value.toInt(-1) <= 3600;
    };
    const auto validFileCommand = [](const QJsonValue &value) {
        const auto text = value.toString();
        return value.isString() && !text.trimmed().isEmpty() && text.toUtf8().size() <= 1024
            && validText(text) && !text.contains(QLatin1Char('\n')) && !text.contains(QLatin1Char('\r'))
            && !text.contains(QLatin1Char('\t')) && text.contains(QStringLiteral("\\(file)"));
    };
    const auto validToolbarShortcuts = [&shortcuts, &hasGitNavigator](const QJsonValue &value, const QJsonValue &items) {
        if (!value.isObject() || !hasGitNavigator(items)) return false;
        const auto toolbarShortcuts = value.toObject();
        if (toolbarShortcuts.size() > 3) return false;
        static const QSet<QString> allowedActions{QStringLiteral("git-previous"), QStringLiteral("git-next"),
            QStringLiteral("git-refresh")};
        for (auto item = toolbarShortcuts.cbegin(); item != toolbarShortcuts.cend(); ++item) {
            const QString text = item.value().toString();
            const QKeySequence sequence = QKeySequence::fromString(text, QKeySequence::PortableText);
            const QString canonical = sequence.toString(QKeySequence::PortableText);
            if (!allowedActions.contains(item.key()) || !item.value().isString() || text.size() > 64
                || canonical.isEmpty() || sequence.count() != 1 || canonical.compare(text, Qt::CaseInsensitive) != 0)
                return false;
            const auto modifiers = sequence[0].keyboardModifiers();
            const int chordModifiers = int(modifiers.testFlag(Qt::ControlModifier))
                + int(modifiers.testFlag(Qt::AltModifier)) + int(modifiers.testFlag(Qt::MetaModifier))
                + int(modifiers.testFlag(Qt::ShiftModifier));
            const QString shortcutKey = canonical.toCaseFolded();
            if (chordModifiers < 2 || shortcuts.contains(shortcutKey)) return false;
            shortcuts.insert(shortcutKey);
        }
        return true;
    };
    const int optionalFields = int(object.contains(QStringLiteral("autoReviewWhenIdle")))
        + int(object.contains(QStringLiteral("autoSendClippingsWhenIdle"))) + int(hasMainToolbarItems)
        + int(hasMainToolbarShortcuts) + int(hasMainFileCommand) + int(hasMainUsageCommand) + int(hasMainUsageInterval);
    if (object.size() != 2 + optionalFields
        || (object.contains(QStringLiteral("autoReviewWhenIdle")) && !object.value(QStringLiteral("autoReviewWhenIdle")).isBool())
        || (object.contains(QStringLiteral("autoSendClippingsWhenIdle"))
            && !object.value(QStringLiteral("autoSendClippingsWhenIdle")).isBool())
        || (hasMainToolbarItems && !validToolbarItems(object.value(QStringLiteral("mainToolbarItems"))))
        || (hasMainToolbarShortcuts && !validToolbarShortcuts(object.value(QStringLiteral("mainToolbarShortcuts")),
            object.value(QStringLiteral("mainToolbarItems"))))
        || (hasMainFileCommand && (!validFileCommand(object.value(QStringLiteral("mainFileCommand")))
            || (hasMainToolbarItems && !hasGitNavigator(object.value(QStringLiteral("mainToolbarItems"))))))
        || (hasMainUsageCommand && (!validUsageCommand(object.value(QStringLiteral("mainUsageCommand")))
            || !hasAiUsage(object.value(QStringLiteral("mainToolbarItems")))))
        || (hasMainUsageInterval && (!validUsageInterval(object.value(QStringLiteral("mainUsageInterval")))
            || !hasAiUsage(object.value(QStringLiteral("mainToolbarItems")))))
        || object.value(QStringLiteral("version")).toInt() != 1
        || !object.value(QStringLiteral("sessions")).isArray() || sessions.isEmpty() || sessions.size() > 32) return std::nullopt;

    static const QRegularExpression idPattern(QStringLiteral(R"(\A[A-Za-z][A-Za-z0-9_-]{0,31}\z)"));
    static const QSet<QString> kinds{QStringLiteral("peer"), QStringLiteral("split"), QStringLiteral("tab")};
    QSet<QString> ids;
    QSet<QString> names;
    QSet<QString> splitTargets{QStringLiteral("main")};
    int codeReviewSessions = 0;
    for (const auto &entryValue : sessions) {
        if (!entryValue.isObject()) return std::nullopt;
        const auto entry = entryValue.toObject();
        const auto kind = entry.value(QStringLiteral("kind")).toString();
        const auto id = entry.value(QStringLiteral("id")).toString();
        const auto name = entry.value(QStringLiteral("name")).toString();
        const auto command = entry.value(QStringLiteral("command")).toString();
        const auto fileCommand = entry.value(QStringLiteral("fileCommand"));
        const auto presetName = entry.value(QStringLiteral("presetName"));
        const auto shortcut = entry.value(QStringLiteral("shortcut"));
        const auto mode = entry.value(QStringLiteral("mode"));
        const auto toolbarItems = entry.value(QStringLiteral("toolbarItems"));
        const auto toolbarShortcuts = entry.value(QStringLiteral("toolbarShortcuts"));
        const auto usageCommand = entry.value(QStringLiteral("usageCommand"));
        const auto usageInterval = entry.value(QStringLiteral("usageInterval"));
        if (mode.toString() == QLatin1String("code-review")) ++codeReviewSessions;
        if (!kinds.contains(kind) || !idPattern.match(id).hasMatch() || ids.contains(id)
            || !validName(name) || name.size() > 48 || names.contains(name.toCaseFolded())
            || !entry.value(QStringLiteral("command")).isString() || command.toUtf8().size() > 1024
            || !validText(command)
            || (entry.contains(QStringLiteral("mode"))
                && (!mode.isString() || (mode.toString() != QLatin1String("regular") && mode.toString() != QLatin1String("diff")
                    && mode.toString() != QLatin1String("code-review"))))
            || (mode.toString() == QLatin1String("diff") && command.trimmed().isEmpty())
            || (mode.toString() == QLatin1String("code-review") && command.trimmed().isEmpty())
            || (entry.contains(QStringLiteral("presetName"))
                && (!presetName.isString() || presetName.toString().size() > 128 || !validText(presetName.toString())))
            || (entry.contains(QStringLiteral("shortcut"))
                && (kind != QLatin1String("peer") || !shortcut.isString() || shortcut.toString().size() > 64
                    || !validText(shortcut.toString()) || shortcut.toString().isEmpty()))) return std::nullopt;
        if (entry.contains(QStringLiteral("toolbarItems")) && !validToolbarItems(toolbarItems)) return std::nullopt;
        if (entry.contains(QStringLiteral("toolbarShortcuts"))
            && !validToolbarShortcuts(toolbarShortcuts, toolbarItems)) return std::nullopt;
        if (entry.contains(QStringLiteral("usageCommand"))
            && (!validUsageCommand(usageCommand) || !hasAiUsage(toolbarItems))) return std::nullopt;
        if (entry.contains(QStringLiteral("usageInterval"))
            && (!validUsageInterval(usageInterval) || !hasAiUsage(toolbarItems))) return std::nullopt;
        if (entry.contains(QStringLiteral("fileCommand"))) {
            if (!validFileCommand(fileCommand)
                || (entry.contains(QStringLiteral("toolbarItems")) && !hasGitNavigator(toolbarItems))) return std::nullopt;
        }

        if (entry.contains(QStringLiteral("shortcut"))) {
            const QString text = shortcut.toString();
            const QKeySequence sequence = QKeySequence::fromString(text, QKeySequence::PortableText);
            const QString canonical = sequence.toString(QKeySequence::PortableText);
            if (sequence.count() != 1 || canonical.isEmpty() || canonical.compare(text, Qt::CaseInsensitive) != 0) return std::nullopt;
            const auto modifiers = sequence[0].keyboardModifiers();
            const int chordModifiers = int(modifiers.testFlag(Qt::ControlModifier))
                + int(modifiers.testFlag(Qt::AltModifier)) + int(modifiers.testFlag(Qt::MetaModifier))
                + int(modifiers.testFlag(Qt::ShiftModifier));
            const QString shortcutKey = canonical.toCaseFolded();
            if (chordModifiers < 2 || shortcuts.contains(shortcutKey)) return std::nullopt;
            shortcuts.insert(shortcutKey);
        }

        if (kind == QLatin1String("peer") || kind == QLatin1String("tab")) {
            if (entry.size() != 4 + (entry.contains(QStringLiteral("presetName")) ? 1 : 0)
                + (entry.contains(QStringLiteral("shortcut")) ? 1 : 0)
                + (entry.contains(QStringLiteral("mode")) ? 1 : 0)
                + (entry.contains(QStringLiteral("fileCommand")) ? 1 : 0)
                + (entry.contains(QStringLiteral("toolbarItems")) ? 1 : 0)
                + (entry.contains(QStringLiteral("toolbarShortcuts")) ? 1 : 0)
                + (entry.contains(QStringLiteral("usageCommand")) ? 1 : 0)
                + (entry.contains(QStringLiteral("usageInterval")) ? 1 : 0)) return std::nullopt;
        } else {
            const auto parentId = entry.value(QStringLiteral("parentId")).toString();
            const auto side = entry.value(QStringLiteral("side")).toString();
            const auto ratio = entry.value(QStringLiteral("ratio"));
            if (entry.size() != 7 + (entry.contains(QStringLiteral("presetName")) ? 1 : 0)
                + (entry.contains(QStringLiteral("shortcut")) ? 1 : 0)
                + (entry.contains(QStringLiteral("mode")) ? 1 : 0)
                + (entry.contains(QStringLiteral("fileCommand")) ? 1 : 0)
                + (entry.contains(QStringLiteral("toolbarItems")) ? 1 : 0)
                + (entry.contains(QStringLiteral("toolbarShortcuts")) ? 1 : 0)
                + (entry.contains(QStringLiteral("usageCommand")) ? 1 : 0)
                + (entry.contains(QStringLiteral("usageInterval")) ? 1 : 0) || !splitTargets.contains(parentId)
                || (side != QLatin1String("left") && side != QLatin1String("right")
                    && side != QLatin1String("top") && side != QLatin1String("bottom"))
                || !ratio.isDouble() || ratio.toDouble() < 0.1 || ratio.toDouble() > 0.9) return std::nullopt;
        }
        ids.insert(id);
        names.insert(name.toCaseFolded());
        if (kind == QLatin1String("split") || kind == QLatin1String("tab")) splitTargets.insert(id);
    }
    if ((autoReviewWhenIdle || autoSendClippingsWhenIdle) && codeReviewSessions != 1) return std::nullopt;
    return object;
}

bool validValue(Kind kind, const QString &value)
{
    switch (kind) {
    case Kind::Snippets: return validText(value) && !value.trimmed().isEmpty();
    case Kind::Hosts: return validDestination(value);
    case Kind::SerialProfiles: return serialProfile(value).has_value();
    case Kind::OutputWatchRecipes: return watchRecipe(value).has_value();
    case Kind::MacroRecipes: return macroRecipe(value).has_value();
    case Kind::Workgroups: return workgroupRecipe(value).has_value();
    }
    return false;
}

bool validSnippetLabel(const QString &value, qsizetype maximum, bool emptyAllowed)
{
    return (emptyAllowed && value.isEmpty())
        || (!value.isEmpty() && value.size() <= maximum && value == value.trimmed() && validText(value)
            && !value.contains(QLatin1Char('\n')) && !value.contains(QLatin1Char('\t')));
}

bool validSnippetMetadata(const QJsonObject &metadata, const QJsonObject &records)
{
    if (metadata.size() > MaxEntries) return false;
    for (auto it = metadata.constBegin(); it != metadata.constEnd(); ++it) {
        if (!records.contains(it.key()) || !validName(it.key()) || !it.value().isObject()) return false;
        const auto fields = it.value().toObject();
        const auto tags = fields.value(QStringLiteral("tags")).toArray();
        if (fields.size() != 2 || !fields.value(QStringLiteral("group")).isString()
            || !fields.value(QStringLiteral("tags")).isArray()
            || !validSnippetLabel(fields.value(QStringLiteral("group")).toString(), 64, true)
            || tags.size() > 8) return false;
        QSet<QString> seen;
        for (const auto &tag : tags) {
            if (!tag.isString() || !validSnippetLabel(tag.toString(), 32, false)) return false;
            const auto normalized = tag.toString().toCaseFolded();
            if (seen.contains(normalized)) return false;
            seen.insert(normalized);
        }
    }
    return true;
}

bool validHostGroupPath(const QString &path)
{
    if (path.isEmpty()) return true;
    if (path.size() > 160 || path != path.trimmed()) return false;
    const auto parts = path.split(QLatin1Char('/'), Qt::KeepEmptyParts);
    if (parts.size() > 5) return false;
    return std::ranges::all_of(parts, [](const QString &part) {
        return validSnippetLabel(part, 48, false) && !part.contains(QLatin1Char('/'));
    });
}

bool validSshUser(const QString &user)
{
    if (user.isEmpty()) return true;
    static const QRegularExpression pattern(QStringLiteral("\\A[a-zA-Z0-9_][a-zA-Z0-9_.-]{0,63}\\z"));
    return pattern.match(user).hasMatch();
}

bool validSshProxyHost(const QString &host)
{
    static const QRegularExpression pattern(QStringLiteral("\\A(?:[a-zA-Z0-9_][a-zA-Z0-9_.-]{0,253}|[a-fA-F0-9:]{2,45})\\z"));
    return pattern.match(host).hasMatch() && !host.contains(QStringLiteral(":::"));
}

bool validSshProxyProfile(const QString &type, const QString &host, int port)
{
    if (type.isEmpty()) return host.isEmpty() && port == 0;
    return (type == QLatin1String("http") || type == QLatin1String("socks5"))
        && validSshProxyHost(host) && port >= 1 && port <= 65535;
}

bool validStoredSshProxy(const QJsonObject &fields)
{
    const auto type = fields.value(QStringLiteral("proxyType"));
    const auto host = fields.value(QStringLiteral("proxyHost"));
    const auto port = fields.value(QStringLiteral("proxyPort"));
    const auto useDefault = fields.value(QStringLiteral("useDefaultProxy"));
    if ((fields.contains(QStringLiteral("proxyType")) && !type.isString())
        || (fields.contains(QStringLiteral("proxyHost")) && !host.isString())
        || (fields.contains(QStringLiteral("proxyPort")) && (!port.isDouble() || port.toInt(-1) < 0 || port.toInt(-1) > 65535
            || port.toDouble() != port.toInt(-1)))
        || (fields.contains(QStringLiteral("useDefaultProxy")) && !useDefault.isBool())) return false;
    const auto proxyType = type.toString();
    const auto proxyHost = host.toString();
    const auto proxyPort = port.toInt();
    return validSshProxyProfile(proxyType, proxyHost, proxyPort)
        && !(useDefault.toBool() && !proxyType.isEmpty());
}

bool validIdentityFileReference(const QString &path)
{
    return path.isEmpty() || (path.size() <= 4096 && path == path.trimmed() && validText(path)
        && QFileInfo(path).isAbsolute() && !path.contains(QLatin1Char('\n')) && !path.contains(QLatin1Char('\r'))
        && !path.contains(QLatin1Char('\t')));
}

QString canonicalSshIdentityFile(const QString &path)
{
    if (path.isEmpty()) return {};
    if (!validIdentityFileReference(path)) return {};
    const QFileInfo info(path);
    if (!info.isFile() || info.isSymLink() || !info.isReadable()) return {};
    const auto canonical = info.canonicalFilePath();
    return canonical.isEmpty() || canonical.size() > 4096 ? QString{} : canonical;
}

struct SshEnvironmentRules {
    QJsonObject assignments;
    QJsonArray removals;
};

bool validEnvironmentName(const QString &name)
{
    static const QRegularExpression pattern(QStringLiteral("\\A[A-Za-z_][A-Za-z0-9_]{0,63}\\z"));
    return pattern.match(name).hasMatch();
}

bool validEnvironmentValue(const QString &value)
{
    return value.toUtf8().size() <= 1024 && validText(value) && !value.contains(QLatin1Char('\n'))
        && !value.contains(QLatin1Char('\r')) && !value.contains(QLatin1Char('\t'));
}

std::optional<SshEnvironmentRules> parseSshEnvironmentRules(const QString &text)
{
    if (text.toUtf8().size() > 8192 || !validText(text) || text.contains(QLatin1Char('\r'))
        || text.contains(QLatin1Char('\t'))) return std::nullopt;
    SshEnvironmentRules result;
    QSet<QString> names;
    qsizetype totalValueBytes = 0;
    const auto lines = text.split(QLatin1Char('\n'), Qt::KeepEmptyParts);
    for (const auto &line : lines) {
        if (line.isEmpty()) continue;
        QString name;
        bool remove = false;
        QString value;
        if (line.startsWith(QLatin1Char('-'))) {
            remove = true;
            name = line.mid(1);
        } else {
            const auto equals = line.indexOf(QLatin1Char('='));
            if (equals <= 0) return std::nullopt;
            name = line.left(equals);
            value = line.mid(equals + 1);
            if (!validEnvironmentValue(value)) return std::nullopt;
            totalValueBytes += value.toUtf8().size();
        }
        if (!validEnvironmentName(name) || names.contains(name)) return std::nullopt;
        names.insert(name);
        if (remove) result.removals.append(name);
        else result.assignments.insert(name, value);
        if (names.size() > 16 || totalValueBytes > 4096) return std::nullopt;
    }
    return result;
}

bool validStoredSshEnvironment(const QJsonObject &assignments, const QJsonArray &removals)
{
    if (assignments.size() > 16 || removals.size() > 16) return false;
    QSet<QString> names;
    qsizetype totalValueBytes = 0;
    for (auto it = assignments.constBegin(); it != assignments.constEnd(); ++it) {
        if (!validEnvironmentName(it.key()) || !it.value().isString() || !validEnvironmentValue(it.value().toString())) return false;
        names.insert(it.key());
        totalValueBytes += it.value().toString().toUtf8().size();
    }
    for (const auto &value : removals) {
        const auto name = value.toString();
        if (!value.isString() || !validEnvironmentName(name) || names.contains(name)) return false;
        names.insert(name);
    }
    return names.size() <= 16 && totalValueBytes <= 4096;
}

QString environmentRulesText(const QJsonObject &assignments, const QJsonArray &removals)
{
    QStringList lines;
    for (const auto &name : assignments.keys()) lines.append(name + QLatin1Char('=') + assignments.value(name).toString());
    for (const auto &value : removals) lines.append(QLatin1Char('-') + value.toString());
    return lines.join(QLatin1Char('\n'));
}

bool validJumpHost(const QString &host)
{
    if (host.isEmpty()) return true;
    const auto hops = host.split(QLatin1Char(','), Qt::KeepEmptyParts);
    return !hops.isEmpty() && std::ranges::all_of(hops, [](const QString &hop) {
        return validDestination(hop) && !hop.startsWith(QLatin1Char('-'));
    });
}

bool validHostMetadata(const QJsonObject &metadata, const QJsonObject &records)
{
    if (metadata.size() > MaxEntries) return false;
    for (auto it = metadata.constBegin(); it != metadata.constEnd(); ++it) {
        if (!records.contains(it.key()) || !validName(it.key()) || !it.value().isObject()) return false;
        const auto fields = it.value().toObject();
        const auto tags = fields.value(QStringLiteral("tags")).toArray();
        const auto environment = fields.value(QStringLiteral("environment"));
        const auto unsetEnvironment = fields.value(QStringLiteral("unsetEnvironment"));
        if (fields.size() < 2 || fields.size() > 13 || !fields.value(QStringLiteral("groupPath")).isString()
            || !fields.value(QStringLiteral("tags")).isArray()
            || !validHostGroupPath(fields.value(QStringLiteral("groupPath")).toString()) || tags.size() > 12) return false;
        if ((fields.contains(QStringLiteral("user"))
                && (!fields.value(QStringLiteral("user")).isString() || !validSshUser(fields.value(QStringLiteral("user")).toString())))
            || (fields.contains(QStringLiteral("port"))
                && (!fields.value(QStringLiteral("port")).isDouble() || fields.value(QStringLiteral("port")).toInt(-1) < 0
                    || fields.value(QStringLiteral("port")).toInt(-1) > 65535
                    || fields.value(QStringLiteral("port")).toDouble() != fields.value(QStringLiteral("port")).toInt(-1)))
            || (fields.contains(QStringLiteral("jumpHost"))
                && (!fields.value(QStringLiteral("jumpHost")).isString() || !validJumpHost(fields.value(QStringLiteral("jumpHost")).toString())))
            || (fields.contains(QStringLiteral("environment")) && !environment.isObject())
            || (fields.contains(QStringLiteral("unsetEnvironment")) && !unsetEnvironment.isArray())
            || (fields.contains(QStringLiteral("identityFile"))
                && (!fields.value(QStringLiteral("identityFile")).isString()
                    || !validIdentityFileReference(fields.value(QStringLiteral("identityFile")).toString())))
            || (fields.contains(QStringLiteral("useDefaultIdentity")) && !fields.value(QStringLiteral("useDefaultIdentity")).isBool())
            || (!fields.value(QStringLiteral("identityFile")).toString().isEmpty()
                && fields.value(QStringLiteral("useDefaultIdentity")).toBool())
            || !validStoredSshProxy(fields)
            || !validStoredSshEnvironment(environment.toObject(), unsetEnvironment.toArray())) return false;
        if (std::ranges::any_of(fields.keys(), [](const QString &key) {
                return key != QLatin1String("groupPath") && key != QLatin1String("tags") && key != QLatin1String("user")
                    && key != QLatin1String("port") && key != QLatin1String("jumpHost")
                    && key != QLatin1String("environment") && key != QLatin1String("unsetEnvironment")
                    && key != QLatin1String("identityFile") && key != QLatin1String("useDefaultIdentity")
                    && key != QLatin1String("proxyType") && key != QLatin1String("proxyHost")
                    && key != QLatin1String("proxyPort") && key != QLatin1String("useDefaultProxy");
            })) return false;
        QSet<QString> seen;
        for (const auto &tag : tags) {
            if (!tag.isString() || !validSnippetLabel(tag.toString(), 32, false)) return false;
            const auto normalized = tag.toString().toCaseFolded();
            if (seen.contains(normalized)) return false;
            seen.insert(normalized);
        }
    }
    return true;
}

bool validHostGroupSettings(const QJsonObject &settings)
{
    if (settings.size() > MaxEntries) return false;
    for (auto it = settings.constBegin(); it != settings.constEnd(); ++it) {
        if (!validHostGroupPath(it.key()) || it.key().isEmpty() || !it.value().isObject()) return false;
        const auto fields = it.value().toObject();
        const auto port = fields.value(QStringLiteral("port"));
        const auto environment = fields.value(QStringLiteral("environment"));
        const auto unsetEnvironment = fields.value(QStringLiteral("unsetEnvironment"));
        if (fields.size() < 3 || fields.size() > 11 || !fields.value(QStringLiteral("user")).isString()
            || !validSshUser(fields.value(QStringLiteral("user")).toString()) || !port.isDouble()
            || port.toInt(-1) < 0 || port.toInt(-1) > 65535 || port.toDouble() != port.toInt(-1)
            || !fields.value(QStringLiteral("jumpHost")).isString()
            || !validJumpHost(fields.value(QStringLiteral("jumpHost")).toString())
            || (fields.contains(QStringLiteral("environment")) && !environment.isObject())
            || (fields.contains(QStringLiteral("unsetEnvironment")) && !unsetEnvironment.isArray())
            || (fields.contains(QStringLiteral("identityFile"))
                && (!fields.value(QStringLiteral("identityFile")).isString()
                    || !validIdentityFileReference(fields.value(QStringLiteral("identityFile")).toString())))
            || (fields.contains(QStringLiteral("useDefaultIdentity")) && !fields.value(QStringLiteral("useDefaultIdentity")).isBool())
            || (!fields.value(QStringLiteral("identityFile")).toString().isEmpty()
                && fields.value(QStringLiteral("useDefaultIdentity")).toBool())
            || !validStoredSshProxy(fields)
            || !validStoredSshEnvironment(environment.toObject(), unsetEnvironment.toArray())) return false;
        if (std::ranges::any_of(fields.keys(), [](const QString &key) {
                return key != QLatin1String("user") && key != QLatin1String("port") && key != QLatin1String("jumpHost")
                    && key != QLatin1String("environment") && key != QLatin1String("unsetEnvironment")
                    && key != QLatin1String("identityFile") && key != QLatin1String("useDefaultIdentity")
                    && key != QLatin1String("proxyType") && key != QLatin1String("proxyHost")
                    && key != QLatin1String("proxyPort") && key != QLatin1String("useDefaultProxy");
            })) return false;
    }
    return true;
}

QJsonObject snippetMetadataValue(const QJsonObject &metadata, const QString &name)
{
    const auto value = metadata.value(name);
    return value.isObject() ? value.toObject()
        : QJsonObject{{QStringLiteral("group"), QString{}}, {QStringLiteral("tags"), QJsonArray{}}};
}

QJsonObject hostMetadataValue(const QJsonObject &metadata, const QString &name)
{
    const auto value = metadata.value(name);
    const auto fields = value.toObject();
    return {{QStringLiteral("groupPath"), fields.value(QStringLiteral("groupPath")).toString()},
        {QStringLiteral("tags"), fields.value(QStringLiteral("tags")).isArray() ? fields.value(QStringLiteral("tags")) : QJsonArray{}},
        {QStringLiteral("user"), fields.value(QStringLiteral("user")).toString()},
        {QStringLiteral("port"), fields.value(QStringLiteral("port")).toInt()},
        {QStringLiteral("jumpHost"), fields.value(QStringLiteral("jumpHost")).toString()},
        {QStringLiteral("environment"), fields.value(QStringLiteral("environment")).toObject()},
        {QStringLiteral("unsetEnvironment"), fields.value(QStringLiteral("unsetEnvironment")).toArray()},
        {QStringLiteral("identityFile"), fields.value(QStringLiteral("identityFile")).toString()},
        {QStringLiteral("useDefaultIdentity"), fields.value(QStringLiteral("useDefaultIdentity")).toBool()},
        {QStringLiteral("proxyType"), fields.value(QStringLiteral("proxyType")).toString()},
        {QStringLiteral("proxyHost"), fields.value(QStringLiteral("proxyHost")).toString()},
        {QStringLiteral("proxyPort"), fields.value(QStringLiteral("proxyPort")).toInt()},
        {QStringLiteral("useDefaultProxy"), fields.value(QStringLiteral("useDefaultProxy")).toBool()}};
}

QStringList hostGroupAncestors(const QString &path)
{
    QStringList result;
    QString current;
    for (const auto &part : path.split(QLatin1Char('/'), Qt::SkipEmptyParts)) {
        current = current.isEmpty() ? part : current + QLatin1Char('/') + part;
        result.append(current);
    }
    return result;
}

QJsonObject groupSettingsForPath(const QJsonObject &settings, const QString &groupPath)
{
    QJsonObject result;
    for (const auto &ancestor : hostGroupAncestors(groupPath)) {
        if (settings.contains(ancestor)) {
            const auto fields = settings.value(ancestor).toObject();
            result.insert(ancestor, QJsonObject{{QStringLiteral("user"), fields.value(QStringLiteral("user"))},
                {QStringLiteral("port"), fields.value(QStringLiteral("port"))},
                {QStringLiteral("jumpHost"), fields.value(QStringLiteral("jumpHost"))},
                {QStringLiteral("environment"), fields.value(QStringLiteral("environment")).toObject()},
                {QStringLiteral("unsetEnvironment"), fields.value(QStringLiteral("unsetEnvironment")).toArray()},
                {QStringLiteral("identityFile"), fields.value(QStringLiteral("identityFile")).toString()},
                {QStringLiteral("useDefaultIdentity"), fields.value(QStringLiteral("useDefaultIdentity")).toBool()},
                {QStringLiteral("proxyType"), fields.value(QStringLiteral("proxyType")).toString()},
                {QStringLiteral("proxyHost"), fields.value(QStringLiteral("proxyHost")).toString()},
                {QStringLiteral("proxyPort"), fields.value(QStringLiteral("proxyPort")).toInt()},
                {QStringLiteral("useDefaultProxy"), fields.value(QStringLiteral("useDefaultProxy")).toBool()}});
        }
    }
    return result;
}

void mergeGroupSettingsForPath(QJsonObject &local, const QJsonObject &incoming, const QString &groupPath, bool complete)
{
    for (const auto &ancestor : hostGroupAncestors(groupPath)) {
        if (incoming.contains(ancestor)) local.insert(ancestor, incoming.value(ancestor));
        else if (complete) local.remove(ancestor);
    }
}

QVariantMap resolvedSshSettings(const QString &groupPath, const QJsonObject &groupSettings,
                                const QString &userOverride, int portOverride, const QString &jumpHostOverride,
                                const QString &destination, const QString &environmentOverride = {},
                                const QString &identityFileOverride = {}, bool useDefaultIdentity = false,
                                const QString &proxyTypeOverride = {}, const QString &proxyHostOverride = {},
                                int proxyPortOverride = 0, bool useDefaultProxy = false)
{
    QVariantMap result{{QStringLiteral("user"), QString{}}, {QStringLiteral("userSource"), QString{}},
        {QStringLiteral("port"), 0}, {QStringLiteral("portSource"), QString{}},
        {QStringLiteral("jumpHost"), QString{}}, {QStringLiteral("jumpHostSource"), QString{}},
        {QStringLiteral("identityFile"), QString{}}, {QStringLiteral("identityFileSource"), QString{}},
        {QStringLiteral("proxyType"), QString{}}, {QStringLiteral("proxyHost"), QString{}},
        {QStringLiteral("proxyPort"), 0}, {QStringLiteral("proxySource"), QString{}}};
    QJsonObject effectiveEnvironment;
    QVariantMap environmentSources;
    for (const auto &ancestor : hostGroupAncestors(groupPath)) {
        const auto fields = groupSettings.value(ancestor).toObject();
        const auto user = fields.value(QStringLiteral("user")).toString();
        const int port = fields.value(QStringLiteral("port")).toInt();
        const auto jump = fields.value(QStringLiteral("jumpHost")).toString();
        const auto identityFile = fields.value(QStringLiteral("identityFile")).toString();
        const auto proxyType = fields.value(QStringLiteral("proxyType")).toString();
        if (!user.isEmpty()) {
            result.insert(QStringLiteral("user"), user);
            result.insert(QStringLiteral("userSource"), ancestor);
        }
        if (port > 0) {
            result.insert(QStringLiteral("port"), port);
            result.insert(QStringLiteral("portSource"), ancestor);
        }
        if (!jump.isEmpty()) {
            result.insert(QStringLiteral("jumpHost"), jump);
            result.insert(QStringLiteral("jumpHostSource"), ancestor);
        }
        if (fields.value(QStringLiteral("useDefaultIdentity")).toBool()) {
            result.insert(QStringLiteral("identityFile"), QString{});
            result.insert(QStringLiteral("identityFileSource"), ancestor);
        } else if (!identityFile.isEmpty()) {
            result.insert(QStringLiteral("identityFile"), identityFile);
            result.insert(QStringLiteral("identityFileSource"), ancestor);
        }
        if (fields.value(QStringLiteral("useDefaultProxy")).toBool()) {
            result.insert(QStringLiteral("proxyType"), QString{});
            result.insert(QStringLiteral("proxyHost"), QString{});
            result.insert(QStringLiteral("proxyPort"), 0);
            result.insert(QStringLiteral("proxySource"), ancestor);
        } else if (!proxyType.isEmpty()) {
            result.insert(QStringLiteral("proxyType"), proxyType);
            result.insert(QStringLiteral("proxyHost"), fields.value(QStringLiteral("proxyHost")).toString());
            result.insert(QStringLiteral("proxyPort"), fields.value(QStringLiteral("proxyPort")).toInt());
            result.insert(QStringLiteral("proxySource"), ancestor);
        }
        for (const auto &nameValue : fields.value(QStringLiteral("unsetEnvironment")).toArray()) {
            const auto name = nameValue.toString();
            effectiveEnvironment.remove(name);
            environmentSources.remove(name);
        }
        const auto groupEnvironment = fields.value(QStringLiteral("environment")).toObject();
        for (auto it = groupEnvironment.constBegin(); it != groupEnvironment.constEnd(); ++it) {
            effectiveEnvironment.insert(it.key(), it.value());
            environmentSources.insert(it.key(), ancestor);
        }
    }
    if (!userOverride.isEmpty()) {
        result.insert(QStringLiteral("user"), userOverride);
        result.insert(QStringLiteral("userSource"), QStringLiteral("host override"));
    }
    if (portOverride > 0) {
        result.insert(QStringLiteral("port"), portOverride);
        result.insert(QStringLiteral("portSource"), QStringLiteral("host override"));
    }
    if (!jumpHostOverride.isEmpty()) {
        result.insert(QStringLiteral("jumpHost"), jumpHostOverride);
        result.insert(QStringLiteral("jumpHostSource"), QStringLiteral("host override"));
    }
    if (useDefaultIdentity) {
        result.insert(QStringLiteral("identityFile"), QString{});
        result.insert(QStringLiteral("identityFileSource"), QStringLiteral("host override"));
    } else if (!identityFileOverride.isEmpty()) {
        result.insert(QStringLiteral("identityFile"), identityFileOverride);
        result.insert(QStringLiteral("identityFileSource"), QStringLiteral("host override"));
    }
    if (useDefaultProxy) {
        result.insert(QStringLiteral("proxyType"), QString{});
        result.insert(QStringLiteral("proxyHost"), QString{});
        result.insert(QStringLiteral("proxyPort"), 0);
        result.insert(QStringLiteral("proxySource"), QStringLiteral("host override"));
    } else if (!proxyTypeOverride.isEmpty()) {
        result.insert(QStringLiteral("proxyType"), proxyTypeOverride);
        result.insert(QStringLiteral("proxyHost"), proxyHostOverride);
        result.insert(QStringLiteral("proxyPort"), proxyPortOverride);
        result.insert(QStringLiteral("proxySource"), QStringLiteral("host override"));
    }
    const auto hostRules = parseSshEnvironmentRules(environmentOverride);
    if (hostRules) {
        for (const auto &nameValue : hostRules->removals) {
            const auto name = nameValue.toString();
            effectiveEnvironment.remove(name);
            environmentSources.remove(name);
        }
        for (auto it = hostRules->assignments.constBegin(); it != hostRules->assignments.constEnd(); ++it) {
            effectiveEnvironment.insert(it.key(), it.value());
            environmentSources.insert(it.key(), QStringLiteral("host override"));
        }
    }
    QStringList effectiveAssignments;
    for (const auto &name : effectiveEnvironment.keys()) {
        effectiveAssignments.append(name + QLatin1Char('=') + effectiveEnvironment.value(name).toString());
    }
    result.insert(QStringLiteral("environment"), effectiveAssignments);
    result.insert(QStringLiteral("environmentSources"), environmentSources);
    const int at = destination.indexOf(QLatin1Char('@'));
    if (at > 0) {
        result.insert(QStringLiteral("user"), destination.left(at));
        result.insert(QStringLiteral("userSource"), QStringLiteral("destination"));
    }
    return result;
}

QJsonObject readSnippetMetadata()
{
    const QString name = path(Kind::Snippets);
    if (name.isEmpty() || QFileInfo(name).isSymLink() || !QFileInfo(name).isFile()) return {};
    QFile file(name);
    if (!file.open(QIODevice::ReadOnly) || file.size() > MaxBytes) return {};
    const auto doc = QJsonDocument::fromJson(file.read(MaxBytes + 1));
    if (!doc.isObject() || doc.object().value(QStringLiteral("version")).toInt() != 1
        || !doc.object().value(QStringLiteral("snippetMetadata")).isObject()) return {};
    return doc.object().value(QStringLiteral("snippetMetadata")).toObject();
}

QJsonObject readHostMetadata()
{
    const QString name = path(Kind::Hosts);
    if (name.isEmpty() || QFileInfo(name).isSymLink() || !QFileInfo(name).isFile()) return {};
    QFile file(name);
    if (!file.open(QIODevice::ReadOnly) || file.size() > MaxBytes) return {};
    const auto doc = QJsonDocument::fromJson(file.read(MaxBytes + 1));
    if (!doc.isObject() || doc.object().value(QStringLiteral("version")).toInt() != 1
        || !doc.object().value(QStringLiteral("hostMetadata")).isObject()) return {};
    return doc.object().value(QStringLiteral("hostMetadata")).toObject();
}

QJsonObject readHostGroupSettings()
{
    const QString name = path(Kind::Hosts);
    if (name.isEmpty() || QFileInfo(name).isSymLink() || !QFileInfo(name).isFile()) return {};
    QFile file(name);
    if (!file.open(QIODevice::ReadOnly) || file.size() > MaxBytes) return {};
    const auto doc = QJsonDocument::fromJson(file.read(MaxBytes + 1));
    if (!doc.isObject() || doc.object().value(QStringLiteral("version")).toInt() != 1
        || !doc.object().value(QStringLiteral("hostGroupSettings")).isObject()) return {};
    const auto settings = doc.object().value(QStringLiteral("hostGroupSettings")).toObject();
    return validHostGroupSettings(settings) ? settings : QJsonObject{};
}

// Distinguish a missing file from a damaged file: never overwrite unreadable data.
std::optional<QJsonObject> load(Kind kind)
{
    const auto name = path(kind);
    if (name.isEmpty() || QFileInfo(name).isSymLink()) {
        return std::nullopt;
    }
    if (!QFileInfo::exists(name)) {
        return QJsonObject{};
    }
    QFile file(name);
    if (!QFileInfo(name).isFile() || !file.open(QIODevice::ReadOnly) || file.size() > MaxBytes) {
        return std::nullopt;
    }
    const auto doc = QJsonDocument::fromJson(file.read(MaxBytes + 1));
    if (!doc.isObject() || doc.object().value(QStringLiteral("version")).toInt() != 1
        || !doc.object().value(QStringLiteral("entries")).isObject()) {
        return std::nullopt;
    }
    const auto records = doc.object().value(QStringLiteral("entries")).toObject();
    if (records.size() > MaxEntries) {
        return std::nullopt;
    }
    for (auto it = records.constBegin(); it != records.constEnd(); ++it) {
        if (!validName(it.key()) || !it.value().isString() || !validValue(kind, it.value().toString())) {
            return std::nullopt;
        }
    }
    if (kind == Kind::Snippets && doc.object().contains(QStringLiteral("snippetMetadata"))) {
        const auto metadata = doc.object().value(QStringLiteral("snippetMetadata"));
        if (!metadata.isObject() || !validSnippetMetadata(metadata.toObject(), records)) return std::nullopt;
    }
    if (kind == Kind::Hosts && doc.object().contains(QStringLiteral("hostMetadata"))) {
        const auto metadata = doc.object().value(QStringLiteral("hostMetadata"));
        if (!metadata.isObject() || !validHostMetadata(metadata.toObject(), records)) return std::nullopt;
    }
    if (kind == Kind::Hosts && doc.object().contains(QStringLiteral("hostGroupSettings"))) {
        const auto settings = doc.object().value(QStringLiteral("hostGroupSettings"));
        if (!settings.isObject() || !validHostGroupSettings(settings.toObject())) return std::nullopt;
    }
    return records;
}

std::unique_ptr<QLockFile> lockStore(Kind kind)
{
    const QString name = path(kind);
    if (name.isEmpty() || !QDir().mkpath(QFileInfo(name).absolutePath())) return {};
    const QString lockPath = name + QStringLiteral(".lock");
    auto lock = std::make_unique<QLockFile>(lockPath);
    return lock->tryLock(0) ? std::move(lock) : nullptr;
}

QString kindName(Kind kind)
{
    switch (kind) {
    case Kind::Snippets: return QStringLiteral("snippets");
    case Kind::Hosts: return QStringLiteral("ssh-hosts");
    case Kind::SerialProfiles: return QStringLiteral("serial-framing");
    case Kind::OutputWatchRecipes: return QStringLiteral("output-watch-recipes");
    case Kind::MacroRecipes: return QStringLiteral("macro-recipes");
    case Kind::Workgroups: return QStringLiteral("workgroups");
    }
    return {};
}

QString portablePath(const QUrl &url)
{
    if (!url.isLocalFile() || (!url.host().isEmpty() && url.host() != QLatin1String("localhost"))) return {};
    const QString file = url.toLocalFile();
    if (!QDir::isAbsolutePath(file) || QFileInfo(file).isSymLink()) return {};
    const QString clean = QDir::cleanPath(file);
    // Never export a portable document over a live application store.
    const QFileInfo info(clean);
    const QString canonicalParent = QFileInfo(info.absolutePath()).canonicalFilePath();
    if (canonicalParent.isEmpty()) return {};
    const QString resolved = QDir(canonicalParent).filePath(info.fileName());
    for (const auto stored : {Kind::Snippets, Kind::Hosts, Kind::SerialProfiles, Kind::OutputWatchRecipes, Kind::MacroRecipes, Kind::Workgroups}) {
        const QFileInfo internal(path(stored));
        if (!internal.fileName().isEmpty()
            && (clean == internal.absoluteFilePath() || resolved == internal.canonicalFilePath()
                || resolved == QDir(QFileInfo(internal.absolutePath()).canonicalFilePath()).filePath(internal.fileName()))) return {};
    }
    return resolved;
}

struct ImportDocument {
    QJsonObject entries;
    QJsonObject snippetMetadata;
    QJsonObject hostMetadata;
    QJsonObject hostGroupSettings;
    bool hostGroupSettingsPresent = false;
    QByteArray bytes;
};

std::optional<ImportDocument> decodePortable(Kind kind,const QByteArray &bytes)
{
    if(bytes.isEmpty()||bytes.size()>MaxBytes)return std::nullopt;
    const auto doc = QJsonDocument::fromJson(bytes);
    if (!doc.isObject() || doc.object().value(QStringLiteral("version")).toInt() != 1
        || doc.object().value(QStringLiteral("format")).toString() != QLatin1String("kwing-workflow")
        || doc.object().value(QStringLiteral("kind")).toString() != kindName(kind)
        || !doc.object().value(QStringLiteral("entries")).isObject()) return std::nullopt;
    const auto records = doc.object().value(QStringLiteral("entries")).toObject();
    if (records.size() > MaxEntries) return std::nullopt;
    for (auto it = records.constBegin(); it != records.constEnd(); ++it) {
        if (!validName(it.key()) || !it.value().isString() || !validValue(kind, it.value().toString())) return std::nullopt;
    }
    QJsonObject metadata;
    if (doc.object().contains(QStringLiteral("snippetMetadata"))) {
        const auto value = doc.object().value(QStringLiteral("snippetMetadata"));
        if (kind != Kind::Snippets || !value.isObject() || !validSnippetMetadata(value.toObject(), records)) return std::nullopt;
        metadata = value.toObject();
    }
    QJsonObject hostMetadata;
    if (doc.object().contains(QStringLiteral("hostMetadata"))) {
        const auto value = doc.object().value(QStringLiteral("hostMetadata"));
        if (kind != Kind::Hosts || !value.isObject() || !validHostMetadata(value.toObject(), records)) return std::nullopt;
        hostMetadata = value.toObject();
    }
    QJsonObject hostGroupSettings;
    if (doc.object().contains(QStringLiteral("hostGroupSettings"))) {
        const auto value = doc.object().value(QStringLiteral("hostGroupSettings"));
        if (kind != Kind::Hosts || !value.isObject() || !validHostGroupSettings(value.toObject())) return std::nullopt;
        hostGroupSettings = value.toObject();
    }
    return ImportDocument{records, metadata, hostMetadata, hostGroupSettings,
        doc.object().contains(QStringLiteral("hostGroupSettings")), bytes};
}

std::optional<ImportDocument> portableDocument(Kind kind, const QUrl &url)
{
    const QString name = portablePath(url);
    const QFileInfo info(name);
    if (name.isEmpty() || !info.isFile() || info.isSymLink() || info.size() > MaxBytes) return std::nullopt;
    QFile file(name);
    if (!file.open(QIODevice::ReadOnly)) return std::nullopt;
    const auto bytes = file.read(MaxBytes + 1);
    if (bytes.size() > MaxBytes || file.error() != QFileDevice::NoError) return std::nullopt;
    return decodePortable(kind,bytes);
}

QString importRevision(const ImportDocument &document, Kind kind, const QJsonObject &local, const QJsonObject &metadata)
{
    QCryptographicHash hash(QCryptographicHash::Sha256);
    hash.addData(document.bytes);
    hash.addData(QByteArrayView("\0", 1));
    QJsonObject snapshot{{QStringLiteral("entries"), local}};
    if (kind == Kind::Snippets) snapshot.insert(QStringLiteral("snippetMetadata"), metadata);
    if (kind == Kind::Hosts) {
        snapshot.insert(QStringLiteral("hostMetadata"), metadata);
        snapshot.insert(QStringLiteral("hostGroupSettings"), readHostGroupSettings());
    }
    hash.addData(QJsonDocument(snapshot).toJson(QJsonDocument::Compact));
    return QString::fromLatin1(hash.result().toHex());
}

bool write(Kind kind, const QJsonObject &records, std::optional<QJsonObject> metadataOverride = std::nullopt,
           std::optional<QJsonObject> groupSettingsOverride = std::nullopt)
{
    const auto name = path(kind);
    if (name.isEmpty() || records.size() > MaxEntries || QFileInfo(name).isSymLink()
        || !QDir().mkpath(QFileInfo(name).absolutePath())) {
        return false;
    }
    QJsonObject document{{QStringLiteral("version"), 1}, {QStringLiteral("entries"), records}};
    if (kind == Kind::Snippets || kind == Kind::Hosts) {
        QJsonObject metadata = metadataOverride.value_or(kind == Kind::Snippets ? readSnippetMetadata() : readHostMetadata());
        for (auto it = metadata.begin(); it != metadata.end();) {
            if (!records.contains(it.key())) it = metadata.erase(it);
            else ++it;
        }
        if (kind == Kind::Snippets) {
            if (!validSnippetMetadata(metadata, records)) return false;
            if (!metadata.isEmpty()) document.insert(QStringLiteral("snippetMetadata"), metadata);
        } else {
            if (!validHostMetadata(metadata, records)) return false;
            if (!metadata.isEmpty()) document.insert(QStringLiteral("hostMetadata"), metadata);
            const QJsonObject groupSettings = groupSettingsOverride.value_or(readHostGroupSettings());
            if (!validHostGroupSettings(groupSettings)) return false;
            if (!groupSettings.isEmpty()) document.insert(QStringLiteral("hostGroupSettings"), groupSettings);
        }
    }
    const auto bytes = QJsonDocument(document).toJson(QJsonDocument::Compact);
    if (bytes.size() > MaxBytes) {
        return false;
    }
    QSaveFile file(name);
    file.setDirectWriteFallback(false);
    return file.open(QIODevice::WriteOnly)
        && file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner)
        && file.write(bytes) == bytes.size() && file.commit();
}
}

bool validText(const QString &text)
{
    if (text.size() > MaxText) {
        return false;
    }
    for (const QChar character : text) {
        const auto code = character.unicode();
        // Do not silently transform the reviewed text. Reject control characters
        // (other than ordinary editor whitespace) and bidi formatting controls.
        if ((code < 0x20 && code != '\n' && code != '\t') || (code >= 0x7f && code <= 0x9f)
            || code == 0x061c || code == 0x200e || code == 0x200f
            || (code >= 0x202a && code <= 0x202e) || (code >= 0x2066 && code <= 0x2069)) {
            return false;
        }
    }
    return true;
}

bool validWatchPhrase(const QString &phrase)
{
    return !phrase.isEmpty() && phrase.toUtf8().size() <= 256 && validText(phrase)
        && !phrase.contains(QLatin1Char('\n')) && !phrase.contains(QLatin1Char('\t'));
}

bool validWatchPattern(const QString &pattern)
{
    if(pattern.isEmpty()||pattern.toUtf8().size()>256||!validText(pattern)
       ||pattern.contains(QLatin1Char('\n'))||pattern.contains(QLatin1Char('\r'))||pattern.contains(QLatin1Char('\t'))
       ||pattern.contains(QStringLiteral("(*")))return false;
    const QRegularExpression expression(QStringLiteral("(*LIMIT_MATCH=25000)(*LIMIT_DEPTH=64)(?:")+pattern+QLatin1Char(')'));
    return expression.isValid();
}

bool validWatchJobFilter(const QString &jobName)
{
    return jobName.isEmpty() || (jobName.size() <= 128 && jobName == jobName.trimmed() && validText(jobName)
        && !jobName.contains(QLatin1Char('\n')) && !jobName.contains(QLatin1Char('\r'))
        && !jobName.contains(QLatin1Char('\t')));
}

bool validName(const QString &name)
{
    return !name.isEmpty() && name.size() <= 100 && name == name.trimmed()
        && validText(name) && !name.contains(QLatin1Char('\n')) && !name.contains(QLatin1Char('\t'));
}

namespace
{
const QRegularExpression &templatePattern()
{
    static const QRegularExpression pattern(QStringLiteral(R"(\{\{([a-zA-Z_][a-zA-Z0-9_]{0,31})(?::(arg|host|int|path|port|powershell|secret|raw|choice:[^{}]{1,512}))?\}\})"));
    return pattern;
}

QVariantMap invalidTemplate()
{
    return {{QStringLiteral("valid"), false}, {QStringLiteral("parameters"), QVariantList{}},
            {QStringLiteral("hasRaw"), false}, {QStringLiteral("hasSecret"), false}};
}
}

QVariantMap templateInfo(const QString &text)
{
    if (!validText(text)) {
        return invalidTemplate();
    }
    QVariantList parameters;
    QHash<QString, QVariantMap> definitions;
    bool raw = false;
    bool secret = false;
    qsizetype last = 0;
    auto matches = templatePattern().globalMatch(text);
    while (matches.hasNext()) {
        const auto m = matches.next();
        if (text.mid(last, m.capturedStart() - last).contains(QStringLiteral("{{"))) {
            return invalidTemplate();
        }
        const auto name = m.captured(1);
        const QString declaration = m.captured(2).isEmpty() ? QStringLiteral("arg") : m.captured(2);
        QString type = declaration;
        QStringList choices;
        if (declaration.startsWith(QLatin1String("choice:"))) {
            type = QStringLiteral("choice");
            choices = declaration.mid(7).split(QLatin1Char('|'), Qt::KeepEmptyParts);
            if (choices.size() < 2 || choices.size() > 16) return invalidTemplate();
            QSet<QString> seenChoices;
            for (const auto &choice : choices) {
                if (choice.isEmpty() || choice.size() > 128 || choice != choice.trimmed()
                    || !validText(choice) || choice.contains(QLatin1Char('\n')) || choice.contains(QLatin1Char('\t'))
                    || choice.contains(QLatin1Char('{')) || choice.contains(QLatin1Char('}'))) return invalidTemplate();
                const auto normalized = choice.toCaseFolded();
                if (seenChoices.contains(normalized)) return invalidTemplate();
                seenChoices.insert(normalized);
            }
        }
        QVariantMap definition{{QStringLiteral("name"), name}, {QStringLiteral("type"), type}};
        if (type == QLatin1String("choice")) {
            definition.insert(QStringLiteral("choices"), choices);
            definition.insert(QStringLiteral("default"), choices.first());
        }
        if (definitions.contains(name)) {
            if (definitions.value(name) != definition) {
                return invalidTemplate();
            }
        } else {
            if (parameters.size() >= 16) {
                return invalidTemplate();
            }
            definitions.insert(name, definition);
            parameters.append(definition);
        }
        last = m.capturedEnd();
        raw |= type == QLatin1String("raw");
        secret |= type == QLatin1String("secret");
    }
    if (text.mid(last).contains(QStringLiteral("{{"))) {
        return invalidTemplate();
    }
    return {{QStringLiteral("valid"), true}, {QStringLiteral("parameters"), parameters},
            {QStringLiteral("hasRaw"), raw}, {QStringLiteral("hasSecret"), secret}};
}

QVariantMap expandTemplate(const QString &text, const QStringList &values, bool rawAccepted)
{
    const auto invalid = QVariantMap{{QStringLiteral("valid"), false}, {QStringLiteral("text"), QString{}}};
    const auto info = templateInfo(text);
    const auto params = info.value(QStringLiteral("parameters")).toList();
    if (!info.value(QStringLiteral("valid")).toBool() || values.size() != params.size()
        || (info.value(QStringLiteral("hasRaw")).toBool() && !rawAccepted)) {
        return invalid;
    }
    QHash<QString, QString> replacements;
    static const QRegularExpression integer(QStringLiteral(R"(\A-?[0-9]{1,19}\z)"));
    for (qsizetype i = 0; i < params.size(); ++i) {
        const auto parameter = params.at(i).toMap();
        const auto name = parameter.value(QStringLiteral("name")).toString();
        const auto type = parameter.value(QStringLiteral("type")).toString();
        QString value = values.at(i);
        if (value.isEmpty() || value.size() > 4096 || !validText(value) || value.contains(QLatin1Char('\n')) || value.contains(QLatin1Char('\t'))) {
            return invalid;
        }
        if (type == QLatin1String("int")) {
            if (!integer.match(value).hasMatch()) {
                return invalid;
            }
        } else if (type == QLatin1String("port")) {
            bool ok = false;
            const int port = value.toInt(&ok);
            if (!ok || port < 1 || port > 65535 || QString::number(port) != value) return invalid;
        } else if (type == QLatin1String("host")) {
            if (!validDestination(value) || value.contains(QLatin1Char('@'))) return invalid;
        } else if (type == QLatin1String("choice")) {
            if (!parameter.value(QStringLiteral("choices")).toStringList().contains(value)) return invalid;
        }
        if (type == QLatin1String("powershell")) {
            // PowerShell single-quoted string literal, independent of the
            // POSIX quoting used by the default arg/host/path parameter types.
            value.replace(QLatin1Char('\''), QStringLiteral("''"));
            value.prepend(QLatin1Char('\''));
            value.append(QLatin1Char('\''));
        } else if (type != QLatin1String("raw") && type != QLatin1String("int") && type != QLatin1String("port")) {
            // POSIX single-quoted word, intended for an unquoted argument position.
            // This is not a shell parser or protection in another syntactic context.
            value.replace(QLatin1Char('\''), QStringLiteral("'\\''"));
            value.prepend(QLatin1Char('\''));
            value.append(QLatin1Char('\''));
        }
        replacements.insert(name, value);
    }
    QString result;
    qsizetype last = 0;
    auto matches = templatePattern().globalMatch(text);
    while (matches.hasNext()) {
        const auto m = matches.next();
        result.append(text.mid(last, m.capturedStart() - last));
        result.append(replacements.value(m.captured(1)));
        if (result.size() > MaxText) {
            return invalid;
        }
        last = m.capturedEnd();
    }
    result.append(text.mid(last));
    if (!validText(result)) {
        return invalid;
    }
    return {{QStringLiteral("valid"), true}, {QStringLiteral("text"), result}};
}

bool validDestination(const QString &destination)
{
    // One OpenSSH operand only. No option, URI, whitespace, password or
    // shell expansion. IPv6 literals and user@host are supported.
    static const QRegularExpression pattern(QStringLiteral("\\A(?:[a-zA-Z0-9_][a-zA-Z0-9_.-]{0,63}@)?(?:[a-zA-Z0-9_][a-zA-Z0-9_.-]*|[a-fA-F0-9:]+)\\z"));
    return destination.size() <= 255 && pattern.match(destination).hasMatch()
        && !destination.contains(QStringLiteral(":::" ));
}

QString canonicalSshIdentityFilePath(const QString &path)
{
    return canonicalSshIdentityFile(path);
}

QString canonicalSshProxyHost(const QString &host)
{
    return validSshProxyHost(host) ? host : QString{};
}

bool sshProxyHelperAvailable()
{
#ifdef Q_OS_UNIX
    return !QCoreApplication::applicationFilePath().isEmpty();
#else
    return false;
#endif
}

QVariantList entries(Kind kind)
{
    const auto records = load(kind);
    const auto metadata = kind == Kind::Snippets ? readSnippetMetadata()
        : kind == Kind::Hosts ? readHostMetadata() : QJsonObject{};
    const auto groupSettings = kind == Kind::Hosts ? readHostGroupSettings() : QJsonObject{};
    QVariantList result;
    if (!records) {
        return result;
    }
    for (auto it = records->constBegin(); it != records->constEnd(); ++it) {
        QVariantMap entry{{QStringLiteral("name"), it.key()}, {QStringLiteral("value"), it.value().toString()}};
        if (kind == Kind::Snippets) {
            const auto fields = metadata.value(it.key()).toObject();
            entry.insert(QStringLiteral("group"), fields.value(QStringLiteral("group")).toString());
            entry.insert(QStringLiteral("tags"), fields.value(QStringLiteral("tags")).toArray().toVariantList());
        } else if (kind == Kind::Hosts) {
            const auto fields = hostMetadataValue(metadata, it.key());
            entry.insert(QStringLiteral("groupPath"), fields.value(QStringLiteral("groupPath")).toString());
            entry.insert(QStringLiteral("tags"), fields.value(QStringLiteral("tags")).toArray().toVariantList());
            entry.insert(QStringLiteral("userOverride"), fields.value(QStringLiteral("user")).toString());
            entry.insert(QStringLiteral("portOverride"), fields.value(QStringLiteral("port")).toInt());
            entry.insert(QStringLiteral("jumpHostOverride"), fields.value(QStringLiteral("jumpHost")).toString());
            entry.insert(QStringLiteral("identityFileOverride"), fields.value(QStringLiteral("identityFile")).toString());
            entry.insert(QStringLiteral("useDefaultIdentity"), fields.value(QStringLiteral("useDefaultIdentity")).toBool());
            entry.insert(QStringLiteral("proxyTypeOverride"), fields.value(QStringLiteral("proxyType")).toString());
            entry.insert(QStringLiteral("proxyHostOverride"), fields.value(QStringLiteral("proxyHost")).toString());
            entry.insert(QStringLiteral("proxyPortOverride"), fields.value(QStringLiteral("proxyPort")).toInt());
            entry.insert(QStringLiteral("useDefaultProxy"), fields.value(QStringLiteral("useDefaultProxy")).toBool());
            const auto environmentRules = environmentRulesText(fields.value(QStringLiteral("environment")).toObject(),
                fields.value(QStringLiteral("unsetEnvironment")).toArray());
            entry.insert(QStringLiteral("environmentOverride"), environmentRules);
            const auto effective = resolvedSshSettings(fields.value(QStringLiteral("groupPath")).toString(), groupSettings,
                fields.value(QStringLiteral("user")).toString(), fields.value(QStringLiteral("port")).toInt(),
                fields.value(QStringLiteral("jumpHost")).toString(), it.value().toString(), environmentRules,
                fields.value(QStringLiteral("identityFile")).toString(), fields.value(QStringLiteral("useDefaultIdentity")).toBool(),
                fields.value(QStringLiteral("proxyType")).toString(), fields.value(QStringLiteral("proxyHost")).toString(),
                fields.value(QStringLiteral("proxyPort")).toInt(), fields.value(QStringLiteral("useDefaultProxy")).toBool());
            entry.insert(QStringLiteral("connectionUser"), effective.value(QStringLiteral("user")));
            entry.insert(QStringLiteral("connectionUserSource"), effective.value(QStringLiteral("userSource")));
            entry.insert(QStringLiteral("connectionPort"), effective.value(QStringLiteral("port")));
            entry.insert(QStringLiteral("connectionPortSource"), effective.value(QStringLiteral("portSource")));
            entry.insert(QStringLiteral("connectionJumpHost"), effective.value(QStringLiteral("jumpHost")));
            entry.insert(QStringLiteral("connectionJumpHostSource"), effective.value(QStringLiteral("jumpHostSource")));
            entry.insert(QStringLiteral("connectionIdentityFile"), effective.value(QStringLiteral("identityFile")));
            entry.insert(QStringLiteral("connectionIdentityFileSource"), effective.value(QStringLiteral("identityFileSource")));
            entry.insert(QStringLiteral("connectionProxyType"), effective.value(QStringLiteral("proxyType")));
            entry.insert(QStringLiteral("connectionProxyHost"), effective.value(QStringLiteral("proxyHost")));
            entry.insert(QStringLiteral("connectionProxyPort"), effective.value(QStringLiteral("proxyPort")));
            entry.insert(QStringLiteral("connectionProxySource"), effective.value(QStringLiteral("proxySource")));
            entry.insert(QStringLiteral("connectionEnvironment"), effective.value(QStringLiteral("environment")));
            entry.insert(QStringLiteral("connectionEnvironmentSources"), effective.value(QStringLiteral("environmentSources")));
        }
        result.append(entry);
    }
    return result;
}

QVariantList filterSshHosts(const QString &groupPath, const QString &tagQuery)
{
    if (!validHostGroupPath(groupPath) || tagQuery.size() > 256) return {};
    const auto query = tagQuery.toCaseFolded().split(QRegularExpression(QStringLiteral("[\\s,]+")), Qt::SkipEmptyParts);
    QVariantList result;
    for (const auto &candidate : entries(Kind::Hosts)) {
        const auto entry = candidate.toMap();
        const auto path = entry.value(QStringLiteral("groupPath")).toString();
        if (!groupPath.isEmpty() && path != groupPath && !path.startsWith(groupPath + QLatin1Char('/'))) continue;
        const auto tags = entry.value(QStringLiteral("tags")).toStringList();
        const bool matches = std::ranges::all_of(query, [&tags](const QString &term) {
            return std::ranges::any_of(tags, [&term](const QString &tag) { return tag.toCaseFolded().contains(term); });
        });
        if (matches) result.append(entry);
    }
    return result;
}

QStringList sshGroupPaths()
{
    QSet<QString> paths;
    for (const auto &candidate : entries(Kind::Hosts)) {
        const auto groupPath = candidate.toMap().value(QStringLiteral("groupPath")).toString();
        for (const auto &path : hostGroupAncestors(groupPath)) paths.insert(path);
    }
    const auto settings = readHostGroupSettings();
    for (auto it = settings.constBegin(); it != settings.constEnd(); ++it) {
        for (const auto &path : hostGroupAncestors(it.key())) paths.insert(path);
    }
    QStringList result = paths.values();
    std::ranges::sort(result, [](const QString &left, const QString &right) {
        const int depthLeft = left.count(QLatin1Char('/'));
        const int depthRight = right.count(QLatin1Char('/'));
        return depthLeft == depthRight ? left.localeAwareCompare(right) < 0 : depthLeft < depthRight;
    });
    return result;
}

QVariantMap sshGroupSettings(const QString &groupPath)
{
    if (!validHostGroupPath(groupPath) || groupPath.isEmpty()) return {};
    const auto fields = readHostGroupSettings().value(groupPath).toObject();
    return {{QStringLiteral("groupPath"), groupPath}, {QStringLiteral("user"), fields.value(QStringLiteral("user")).toString()},
        {QStringLiteral("port"), fields.value(QStringLiteral("port")).toInt()},
        {QStringLiteral("jumpHost"), fields.value(QStringLiteral("jumpHost")).toString()},
        {QStringLiteral("identityFile"), fields.value(QStringLiteral("identityFile")).toString()},
        {QStringLiteral("useDefaultIdentity"), fields.value(QStringLiteral("useDefaultIdentity")).toBool()},
        {QStringLiteral("proxyType"), fields.value(QStringLiteral("proxyType")).toString()},
        {QStringLiteral("proxyHost"), fields.value(QStringLiteral("proxyHost")).toString()},
        {QStringLiteral("proxyPort"), fields.value(QStringLiteral("proxyPort")).toInt()},
        {QStringLiteral("useDefaultProxy"), fields.value(QStringLiteral("useDefaultProxy")).toBool()},
        {QStringLiteral("environmentRules"), environmentRulesText(fields.value(QStringLiteral("environment")).toObject(),
            fields.value(QStringLiteral("unsetEnvironment")).toArray())}};
}

QVariantMap resolveSshSettings(const QString &groupPath, const QString &userOverride, int portOverride,
                               const QString &jumpHostOverride, const QString &destination, const QString &environmentRules,
                               const QString &identityFileOverride, bool useDefaultIdentity,
                               const QString &proxyType, const QString &proxyHost, int proxyPort, bool useDefaultProxy)
{
    if (!validHostGroupPath(groupPath) || !validSshUser(userOverride) || portOverride < 0 || portOverride > 65535
        || !validJumpHost(jumpHostOverride) || !validDestination(destination) || !parseSshEnvironmentRules(environmentRules)
        || !validIdentityFileReference(identityFileOverride) || (!identityFileOverride.isEmpty() && useDefaultIdentity)
        || !validSshProxyProfile(proxyType, proxyHost, proxyPort) || (useDefaultProxy && !proxyType.isEmpty())) return {};
    return resolvedSshSettings(groupPath, readHostGroupSettings(), userOverride, portOverride, jumpHostOverride, destination,
        environmentRules, identityFileOverride, useDefaultIdentity, proxyType, proxyHost, proxyPort, useDefaultProxy);
}

bool save(Kind kind, const QString &name, const QString &value)
{
    const auto lock = lockStore(kind);
    if (!lock) return false;
    auto records = load(kind);
    if (!records || !validName(name) || !validValue(kind, value)) {
        return false;
    }
    records->insert(name, value);
    return write(kind, *records);
}

bool saveSnippet(const QString &name, const QString &text, const QString &group, const QStringList &tags)
{
    if (!validName(name) || !validValue(Kind::Snippets, text)
        || !validSnippetLabel(group, 64, true) || tags.size() > 8) return false;
    QSet<QString> seen;
    QJsonArray tagArray;
    for (const auto &tag : tags) {
        if (!validSnippetLabel(tag, 32, false)) return false;
        const auto normalized = tag.toCaseFolded();
        if (seen.contains(normalized)) return false;
        seen.insert(normalized);
        tagArray.append(tag);
    }
    const auto lock = lockStore(Kind::Snippets);
    if (!lock) return false;
    auto records = load(Kind::Snippets);
    if (!records) return false;
    records->insert(name, text);
    auto metadata = readSnippetMetadata();
    if (group.isEmpty() && tags.isEmpty()) metadata.remove(name);
    else metadata.insert(name, QJsonObject{{QStringLiteral("group"), group}, {QStringLiteral("tags"), tagArray}});
    return write(Kind::Snippets, *records, metadata);
}

bool saveSshHost(const QString &name, const QString &destination, const QString &groupPath, const QStringList &tags,
                 const QString &userOverride, int portOverride, const QString &jumpHostOverride, const QString &environmentRules,
                 const QString &identityFileOverride, bool useDefaultIdentity, const QString &proxyType,
                 const QString &proxyHost, int proxyPort, bool useDefaultProxy)
{
    if (!validName(name) || !validValue(Kind::Hosts, destination) || !validHostGroupPath(groupPath) || tags.size() > 12
        || !validSshUser(userOverride) || portOverride < 0 || portOverride > 65535 || !validJumpHost(jumpHostOverride)
        || (!identityFileOverride.isEmpty() && useDefaultIdentity) || !validSshProxyProfile(proxyType, proxyHost, proxyPort)
        || (useDefaultProxy && !proxyType.isEmpty())) return false;
    const auto canonicalIdentity = canonicalSshIdentityFile(identityFileOverride);
    if (!identityFileOverride.isEmpty() && canonicalIdentity.isEmpty()) return false;
    const auto parsedEnvironment = parseSshEnvironmentRules(environmentRules);
    if (!parsedEnvironment) return false;
    QSet<QString> seen;
    QJsonArray tagArray;
    for (const auto &tag : tags) {
        if (!validSnippetLabel(tag, 32, false)) return false;
        const auto normalized = tag.toCaseFolded();
        if (seen.contains(normalized)) return false;
        seen.insert(normalized);
        tagArray.append(tag);
    }
    const auto lock = lockStore(Kind::Hosts);
    if (!lock) return false;
    auto records = load(Kind::Hosts);
    if (!records) return false;
    records->insert(name, destination);
    auto metadata = readHostMetadata();
    if (groupPath.isEmpty() && tags.isEmpty() && userOverride.isEmpty() && portOverride == 0 && jumpHostOverride.isEmpty()
        && canonicalIdentity.isEmpty() && !useDefaultIdentity
        && proxyType.isEmpty() && !useDefaultProxy
        && parsedEnvironment->assignments.isEmpty() && parsedEnvironment->removals.isEmpty()) metadata.remove(name);
    else metadata.insert(name, QJsonObject{{QStringLiteral("groupPath"), groupPath}, {QStringLiteral("tags"), tagArray},
        {QStringLiteral("user"), userOverride}, {QStringLiteral("port"), portOverride}, {QStringLiteral("jumpHost"), jumpHostOverride},
        {QStringLiteral("environment"), parsedEnvironment->assignments}, {QStringLiteral("unsetEnvironment"), parsedEnvironment->removals},
        {QStringLiteral("identityFile"), canonicalIdentity}, {QStringLiteral("useDefaultIdentity"), useDefaultIdentity},
        {QStringLiteral("proxyType"), proxyType}, {QStringLiteral("proxyHost"), proxyHost},
        {QStringLiteral("proxyPort"), proxyPort}, {QStringLiteral("useDefaultProxy"), useDefaultProxy}});
    return write(Kind::Hosts, *records, metadata);
}

bool saveSshGroupSettings(const QString &groupPath, const QString &user, int port, const QString &jumpHost,
                          const QString &environmentRules, const QString &identityFile, bool useDefaultIdentity,
                          const QString &proxyType, const QString &proxyHost, int proxyPort, bool useDefaultProxy)
{
    if (!validHostGroupPath(groupPath) || groupPath.isEmpty() || !validSshUser(user)
        || port < 0 || port > 65535 || !validJumpHost(jumpHost) || (!identityFile.isEmpty() && useDefaultIdentity)
        || !validSshProxyProfile(proxyType, proxyHost, proxyPort) || (useDefaultProxy && !proxyType.isEmpty())) return false;
    const auto canonicalIdentity = canonicalSshIdentityFile(identityFile);
    if (!identityFile.isEmpty() && canonicalIdentity.isEmpty()) return false;
    const auto parsedEnvironment = parseSshEnvironmentRules(environmentRules);
    if (!parsedEnvironment) return false;
    const auto lock = lockStore(Kind::Hosts);
    if (!lock) return false;
    const auto records = load(Kind::Hosts);
    if (!records) return false;
    auto settings = readHostGroupSettings();
    if (user.isEmpty() && port == 0 && jumpHost.isEmpty() && canonicalIdentity.isEmpty() && !useDefaultIdentity
        && proxyType.isEmpty() && !useDefaultProxy
        && parsedEnvironment->assignments.isEmpty()
        && parsedEnvironment->removals.isEmpty()) settings.remove(groupPath);
    else settings.insert(groupPath, QJsonObject{{QStringLiteral("user"), user}, {QStringLiteral("port"), port},
        {QStringLiteral("jumpHost"), jumpHost}, {QStringLiteral("environment"), parsedEnvironment->assignments},
        {QStringLiteral("unsetEnvironment"), parsedEnvironment->removals}, {QStringLiteral("identityFile"), canonicalIdentity},
        {QStringLiteral("useDefaultIdentity"), useDefaultIdentity}, {QStringLiteral("proxyType"), proxyType},
        {QStringLiteral("proxyHost"), proxyHost}, {QStringLiteral("proxyPort"), proxyPort},
        {QStringLiteral("useDefaultProxy"), useDefaultProxy}});
    return write(Kind::Hosts, *records, readHostMetadata(), settings);
}

bool saveNew(Kind kind, const QString &name, const QString &value)
{
    if (!validName(name) || !validValue(kind, value)) return false;
    const auto lock = lockStore(kind);
    if (!lock) return false;
    auto records = load(kind);
    if (!records || records->contains(name)) return false;
    records->insert(name, value);
    return write(kind, *records);
}

bool validMacroRecipe(const QString &value) { return macroRecipe(value).has_value(); }
bool validWorkgroupRecipe(const QString &value) { return workgroupRecipe(value).has_value(); }

bool remove(Kind kind, const QString &name)
{
    const auto lock = lockStore(kind);
    if (!lock) return false;
    auto records = load(kind);
    if (!records || !records->contains(name)) {
        return false;
    }
    records->remove(name);
    return write(kind, *records);
}

bool exportFile(Kind kind, const QUrl &url)
{
    const auto records = load(kind);
    const QString name = portablePath(url);
    if (!records || name.isEmpty() || QFileInfo(name).isSymLink()
        || (QFileInfo::exists(name) && !QFileInfo(name).isFile())) return false;
    QJsonObject document{{QStringLiteral("format"), QStringLiteral("kwing-workflow")},
        {QStringLiteral("version"), 1}, {QStringLiteral("kind"), kindName(kind)}, {QStringLiteral("entries"), *records}};
    if (kind == Kind::Snippets || kind == Kind::Hosts) {
        const auto metadata = kind == Kind::Snippets ? readSnippetMetadata() : readHostMetadata();
        if (!metadata.isEmpty()) document.insert(kind == Kind::Snippets ? QStringLiteral("snippetMetadata")
            : QStringLiteral("hostMetadata"), metadata);
        if (kind == Kind::Hosts) document.insert(QStringLiteral("hostGroupSettings"), readHostGroupSettings());
    }
    const auto bytes = QJsonDocument(document).toJson(QJsonDocument::Compact);
    if (bytes.size() > MaxBytes) return false;
    QSaveFile file(name);
    file.setDirectWriteFallback(false);
    return file.open(QIODevice::WriteOnly) && file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner)
        && file.write(bytes) == bytes.size() && file.commit();
}

QByteArray portableEntry(Kind kind,const QString &name)
{
    const auto entries=load(kind);
    if(!entries||!entries->contains(name))return {};
    QJsonObject document{{QStringLiteral("format"),QStringLiteral("kwing-workflow")},
        {QStringLiteral("version"),1},{QStringLiteral("kind"),kindName(kind)},
        {QStringLiteral("entries"),QJsonObject{{name,entries->value(name)}}}};
    if (kind == Kind::Snippets || kind == Kind::Hosts) {
        const auto metadata = kind == Kind::Snippets ? readSnippetMetadata() : readHostMetadata();
        if (metadata.contains(name)) document.insert(kind == Kind::Snippets ? QStringLiteral("snippetMetadata")
            : QStringLiteral("hostMetadata"), QJsonObject{{name, metadata.value(name)}});
        if (kind == Kind::Hosts) {
            const QString groupPath = hostMetadataValue(metadata, name).value(QStringLiteral("groupPath")).toString();
            const auto allSettings = readHostGroupSettings();
            QJsonObject relevantSettings;
            for (const auto &ancestor : hostGroupAncestors(groupPath)) {
                if (allSettings.contains(ancestor)) relevantSettings.insert(ancestor, allSettings.value(ancestor));
            }
            document.insert(QStringLiteral("hostGroupSettings"), relevantSettings);
        }
    }
    return QJsonDocument(document).toJson(QJsonDocument::Compact);
}

QVariantMap reviewImport(Kind kind,const QUrl &url)
{
    const auto document=portableDocument(kind,url);
    return reviewImportBytes(kind,document?document->bytes:QByteArray{});
}
bool importFile(Kind kind,const QUrl &url,const QString &revision,const QStringList &selected,bool replace)
{
    const auto document=portableDocument(kind,url);
    return document && importBytes(kind,document->bytes,revision,selected,replace);
}

QVariantMap reviewImportBytes(Kind kind,const QByteArray &bytes)
{
    const auto document = decodePortable(kind, bytes);
    const auto local = load(kind);
    if (!document || !local) {
        return {{QStringLiteral("valid"), false}, {QStringLiteral("error"), i18n("The file is invalid, the wrong workflow type, or the local store is unreadable.")}};
    }
    const auto localMetadata = kind == Kind::Snippets ? readSnippetMetadata()
        : kind == Kind::Hosts ? readHostMetadata() : QJsonObject{};
    const auto localGroupSettings = kind == Kind::Hosts ? readHostGroupSettings() : QJsonObject{};
    QVariantList review;
    for (auto it = document->entries.constBegin(); it != document->entries.constEnd(); ++it) {
        const bool exists = local->contains(it.key());
        const auto importedMetadata = kind == Kind::Snippets ? document->snippetMetadata : document->hostMetadata;
        const bool metadataKind = kind == Kind::Snippets || kind == Kind::Hosts;
        const bool incomingHasMetadata = metadataKind && importedMetadata.contains(it.key());
        const auto localEntryMetadata = kind == Kind::Snippets ? snippetMetadataValue(localMetadata, it.key())
            : hostMetadataValue(localMetadata, it.key());
        const auto incomingEntryMetadata = kind == Kind::Snippets ? snippetMetadataValue(importedMetadata, it.key())
            : hostMetadataValue(importedMetadata, it.key());
        const QString localGroupPath = kind == Kind::Hosts ? localEntryMetadata.value(QStringLiteral("groupPath")).toString() : QString{};
        const auto incomingHostMetadata = incomingHasMetadata ? incomingEntryMetadata : localEntryMetadata;
        const QString incomingGroupPath = kind == Kind::Hosts
            ? incomingHostMetadata.value(QStringLiteral("groupPath")).toString() : QString{};
        const auto existingGroupSettings = kind == Kind::Hosts ? groupSettingsForPath(localGroupSettings, localGroupPath) : QJsonObject{};
        const auto incomingGroupSettings = kind == Kind::Hosts
            ? groupSettingsForPath(document->hostGroupSettings, incomingGroupPath) : QJsonObject{};
        const bool sameMetadata = (!incomingHasMetadata || localEntryMetadata == incomingEntryMetadata)
            && (!document->hostGroupSettingsPresent || existingGroupSettings == incomingGroupSettings);
        const bool same = exists && local->value(it.key()) == it.value() && sameMetadata;
        const auto existingMetadata = localEntryMetadata;
        const auto incomingMetadata = incomingEntryMetadata;
        QVariantMap entry{{QStringLiteral("name"), it.key()}, {QStringLiteral("incoming"), it.value().toString()},
            {QStringLiteral("existing"), local->value(it.key()).toString()},
            {QStringLiteral("status"), same ? QStringLiteral("same") : exists ? QStringLiteral("conflict") : QStringLiteral("new")}};
        if (kind == Kind::Snippets) {
            entry.insert(QStringLiteral("incomingGroup"), incomingMetadata.value(QStringLiteral("group")).toString());
            entry.insert(QStringLiteral("incomingTags"), incomingMetadata.value(QStringLiteral("tags")).toArray().toVariantList());
            entry.insert(QStringLiteral("existingGroup"), existingMetadata.value(QStringLiteral("group")).toString());
            entry.insert(QStringLiteral("existingTags"), existingMetadata.value(QStringLiteral("tags")).toArray().toVariantList());
        } else if (kind == Kind::Hosts) {
            entry.insert(QStringLiteral("incomingGroupPath"), incomingHostMetadata.value(QStringLiteral("groupPath")).toString());
            entry.insert(QStringLiteral("incomingTags"), incomingHostMetadata.value(QStringLiteral("tags")).toArray().toVariantList());
            entry.insert(QStringLiteral("existingGroupPath"), existingMetadata.value(QStringLiteral("groupPath")).toString());
            entry.insert(QStringLiteral("existingTags"), existingMetadata.value(QStringLiteral("tags")).toArray().toVariantList());
            const auto incomingSettings = resolvedSshSettings(incomingGroupPath, document->hostGroupSettings,
                incomingHostMetadata.value(QStringLiteral("user")).toString(), incomingHostMetadata.value(QStringLiteral("port")).toInt(),
                incomingHostMetadata.value(QStringLiteral("jumpHost")).toString(), it.value().toString(),
                environmentRulesText(incomingHostMetadata.value(QStringLiteral("environment")).toObject(),
                    incomingHostMetadata.value(QStringLiteral("unsetEnvironment")).toArray()),
                incomingHostMetadata.value(QStringLiteral("identityFile")).toString(),
                incomingHostMetadata.value(QStringLiteral("useDefaultIdentity")).toBool(),
                incomingHostMetadata.value(QStringLiteral("proxyType")).toString(),
                incomingHostMetadata.value(QStringLiteral("proxyHost")).toString(),
                incomingHostMetadata.value(QStringLiteral("proxyPort")).toInt(),
                incomingHostMetadata.value(QStringLiteral("useDefaultProxy")).toBool());
            const auto existingSettings = resolvedSshSettings(localGroupPath, localGroupSettings,
                existingMetadata.value(QStringLiteral("user")).toString(), existingMetadata.value(QStringLiteral("port")).toInt(),
                existingMetadata.value(QStringLiteral("jumpHost")).toString(), local->value(it.key()).toString(),
                environmentRulesText(existingMetadata.value(QStringLiteral("environment")).toObject(),
                    existingMetadata.value(QStringLiteral("unsetEnvironment")).toArray()),
                existingMetadata.value(QStringLiteral("identityFile")).toString(),
                existingMetadata.value(QStringLiteral("useDefaultIdentity")).toBool(),
                existingMetadata.value(QStringLiteral("proxyType")).toString(),
                existingMetadata.value(QStringLiteral("proxyHost")).toString(),
                existingMetadata.value(QStringLiteral("proxyPort")).toInt(),
                existingMetadata.value(QStringLiteral("useDefaultProxy")).toBool());
            entry.insert(QStringLiteral("incomingConnectionSettings"), incomingSettings);
            entry.insert(QStringLiteral("existingConnectionSettings"), existingSettings);
            entry.insert(QStringLiteral("incomingGroupSettings"), incomingGroupSettings.toVariantMap());
            entry.insert(QStringLiteral("existingGroupSettings"), existingGroupSettings.toVariantMap());
        }
        review.append(entry);
    }
    return {{QStringLiteral("valid"), true}, {QStringLiteral("entries"), review}, {QStringLiteral("revision"), importRevision(*document, kind, *local, localMetadata)}};
}

bool importBytes(Kind kind,const QByteArray &bytes,const QString &revision,const QStringList &selected,bool replace)
{
    if (selected.isEmpty() || selected.size() > MaxEntries) return false;
    const auto lock = lockStore(kind);
    if (!lock) return false;
    const auto document = decodePortable(kind, bytes);
    auto local = load(kind);
    auto metadata = kind == Kind::Snippets ? readSnippetMetadata()
        : kind == Kind::Hosts ? readHostMetadata() : QJsonObject{};
    auto groupSettings = kind == Kind::Hosts ? readHostGroupSettings() : QJsonObject{};
    if (!document || !local || importRevision(*document, kind, *local, metadata) != revision) return false;
    QSet<QString> seen;
    for (const auto &name : selected) {
        if (seen.contains(name) || !document->entries.contains(name)) return false;
        seen.insert(name);
        const auto incoming = document->entries.value(name);
        const auto importedMetadata = kind == Kind::Snippets ? document->snippetMetadata : document->hostMetadata;
        const bool metadataKind = kind == Kind::Snippets || kind == Kind::Hosts;
        const auto currentEntryMetadata = kind == Kind::Snippets ? snippetMetadataValue(metadata, name) : hostMetadataValue(metadata, name);
        const auto importedEntryMetadata = kind == Kind::Snippets ? snippetMetadataValue(importedMetadata, name) : hostMetadataValue(importedMetadata, name);
        const QString localGroupPath = kind == Kind::Hosts ? currentEntryMetadata.value(QStringLiteral("groupPath")).toString() : QString{};
        const bool incomingHasMetadata = metadataKind && importedMetadata.contains(name);
        const auto incomingHostMetadata = incomingHasMetadata ? importedEntryMetadata : currentEntryMetadata;
        const QString incomingGroupPath = kind == Kind::Hosts
            ? incomingHostMetadata.value(QStringLiteral("groupPath")).toString() : QString{};
        const auto existingGroupSettings = kind == Kind::Hosts ? groupSettingsForPath(groupSettings, localGroupPath) : QJsonObject{};
        const auto incomingGroupSettings = kind == Kind::Hosts
            ? groupSettingsForPath(document->hostGroupSettings, incomingGroupPath) : QJsonObject{};
        const bool metadataConflict = (metadataKind && incomingHasMetadata && currentEntryMetadata != importedEntryMetadata)
            || (kind == Kind::Hosts && document->hostGroupSettingsPresent && existingGroupSettings != incomingGroupSettings);
        if (local->contains(name) && (local->value(name) != incoming || metadataConflict) && !replace) return false;
        local->insert(name, incoming);
        if (metadataKind && importedMetadata.contains(name)) metadata.insert(name, importedMetadata.value(name));
        if (kind == Kind::Hosts && document->hostGroupSettingsPresent)
            mergeGroupSettingsForPath(groupSettings, document->hostGroupSettings, incomingGroupPath, true);
    }
    return write(kind, *local, (kind == Kind::Snippets || kind == Kind::Hosts)
        ? std::optional<QJsonObject>{metadata} : std::nullopt,
        kind == Kind::Hosts ? std::optional<QJsonObject>{groupSettings} : std::nullopt);
}

QString remoteProgram(const QString &mode)
{
    if (mode == QLatin1String("ssh") || mode == QLatin1String("forward") || mode == QLatin1String("socks")) {
        return QStringLiteral("ssh");
    }
    if (mode == QLatin1String("sftp")) {
        return QStringLiteral("sftp");
    }
    if (mode == QLatin1String("mosh")) {
        return QStringLiteral("mosh");
    }
    return {};
}

bool validSshProfile(const QString &destination, const QString &user, int port, const QString &jumpHost)
{
    return validDestination(destination) && validSshUser(user) && port >= 0 && port <= 65535 && validJumpHost(jumpHost);
}

bool validSshEnvironmentRules(const QString &rules)
{
    return parseSshEnvironmentRules(rules).has_value();
}

bool validSshEnvironment(const QStringList &environment)
{
    if (environment.size() > 16) return false;
    QSet<QString> names;
    qsizetype totalValueBytes = 0;
    for (const auto &assignment : environment) {
        const auto equals = assignment.indexOf(QLatin1Char('='));
        if (equals <= 0) return false;
        const auto name = assignment.left(equals);
        const auto value = assignment.mid(equals + 1);
        if (!validEnvironmentName(name) || names.contains(name) || !validEnvironmentValue(value)) return false;
        names.insert(name);
        totalValueBytes += value.toUtf8().size();
    }
    return totalValueBytes <= 4096;
}

namespace {
QString identityFileOption(const QString &identityFile)
{
    QString result = identityFile;
    result.replace(QLatin1Char('%'), QStringLiteral("%%"));
    return result;
}

QString setEnvironmentOption(const QStringList &environment)
{
    QStringList values;
    for (const auto &assignment : environment) {
        const auto equals = assignment.indexOf(QLatin1Char('='));
        auto value = assignment.mid(equals + 1);
        value.replace(QLatin1Char('\\'), QStringLiteral("\\\\"));
        value.replace(QLatin1Char('"'), QStringLiteral("\\\""));
        values.append(assignment.left(equals) + QStringLiteral("=\"") + value + QLatin1Char('"'));
    }
    return QStringLiteral("SetEnv=") + values.join(QLatin1Char(' '));
}

QString shellQuote(const QString &value)
{
    QString quoted = value;
    quoted.replace(QLatin1Char('\''), QStringLiteral("'\\''"));
    return QLatin1Char('\'') + quoted + QLatin1Char('\'');
}

QString escapedSshToken(const QString &token, int depth)
{
    QString result;
    result.reserve((1 << depth) + token.size());
    result.append(QString(1 << depth, QLatin1Char('%')));
    result.append(token);
    return result;
}

QString directProxyCommand(const QString &type, const QString &host, int port, int tokenDepth)
{
    const auto application = QCoreApplication::applicationFilePath();
    if (application.isEmpty()) return {};
    const auto targetHost = escapedSshToken(QStringLiteral("h"), tokenDepth);
    const auto targetPort = escapedSshToken(QStringLiteral("p"), tokenDepth);
    const QStringList args{application, QStringLiteral("--kwing-internal-ssh-proxy"), QStringLiteral("--type"), type,
        QStringLiteral("--proxy-host"), host, QStringLiteral("--proxy-port"), QString::number(port),
        QStringLiteral("--target-host"), targetHost, QStringLiteral("--target-port"), targetPort};
    QStringList quoted;
    quoted.reserve(args.size());
    for (const auto &arg : args) quoted.append(shellQuote(arg));
    return quoted.join(QLatin1Char(' '));
}

QString sshProxyCommand(const QString &type, const QString &host, int port, const QString &jumpHost)
{
    if (type.isEmpty()) return {};
    if (!validSshProxyProfile(type, host, port) || !sshProxyHelperAvailable()) return {};
    const auto hops = jumpHost.split(QLatin1Char(','), Qt::SkipEmptyParts);
    if (hops.size() > 8) return {};
    QString command = directProxyCommand(type, host, port, hops.size());
    if (command.isEmpty()) return {};
    for (qsizetype i = 0; i < hops.size(); ++i) {
        const int depth = int(hops.size() - i - 1);
        const QString forwardedDestination = escapedSshToken(QStringLiteral("h"), depth)
            + QLatin1Char(':') + escapedSshToken(QStringLiteral("p"), depth);
        const QStringList args{QStringLiteral("ssh"), QStringLiteral("-o"), QStringLiteral("ProxyCommand=") + command,
            QStringLiteral("-W"), forwardedDestination, hops.at(i)};
        QStringList quoted;
        quoted.reserve(args.size());
        for (const auto &arg : args) quoted.append(shellQuote(arg));
        command = quoted.join(QLatin1Char(' '));
    }
    return command;
}
}

QStringList sshProfileArguments(const QString &destination, const QString &user, int port, const QString &jumpHost,
                                const QStringList &environment, const QString &identityFile, const QString &proxyType,
                                const QString &proxyHost, int proxyPort)
{
    const auto canonicalIdentity = canonicalSshIdentityFile(identityFile);
    if (!validSshProfile(destination, user, port, jumpHost) || !validSshEnvironment(environment)
        || (!identityFile.isEmpty() && canonicalIdentity.isEmpty()) || !validSshProxyProfile(proxyType, proxyHost, proxyPort)) return {};
    QStringList arguments;
    // An explicit user in the destination wins over inherited profile defaults.
    if (!user.isEmpty() && !destination.contains(QLatin1Char('@'))) arguments.append({QStringLiteral("-l"), user});
    if (port > 0) arguments.append({QStringLiteral("-p"), QString::number(port)});
    if (!proxyType.isEmpty()) {
        const auto proxy = sshProxyCommand(proxyType, proxyHost, proxyPort, jumpHost);
        if (proxy.isEmpty()) return {};
        arguments.append({QStringLiteral("-o"), QStringLiteral("ProxyCommand=") + proxy});
    } else if (!jumpHost.isEmpty()) arguments.append({QStringLiteral("-J"), jumpHost});
    if (!canonicalIdentity.isEmpty()) arguments.append({QStringLiteral("-i"), identityFileOption(canonicalIdentity),
        QStringLiteral("-o"), QStringLiteral("IdentitiesOnly=yes")});
    if (!environment.isEmpty()) arguments.append({QStringLiteral("-o"), setEnvironmentOption(environment)});
    return arguments;
}

QStringList reconnectingSshCommand(const QString &destination, const QString &user, int port, const QString &jumpHost,
                                   const QStringList &environment, const QString &identityFile, const QString &proxyType,
                                   const QString &proxyHost, int proxyPort)
{
    if (!validSshProfile(destination, user, port, jumpHost) || !validSshEnvironment(environment)
        || (!identityFile.isEmpty() && canonicalSshIdentityFile(identityFile).isEmpty())
        || !validSshProxyProfile(proxyType, proxyHost, proxyPort)) return {};
    // A fresh interactive shell only. Never replay remote commands, inherited
    // forwarding, authentication prompts, agent forwarding or local shell hooks.
    QStringList command{QStringLiteral("ssh"),QStringLiteral("-tt"),
        QStringLiteral("-o"),QStringLiteral("BatchMode=yes"),
        QStringLiteral("-o"),QStringLiteral("StrictHostKeyChecking=yes"),
        QStringLiteral("-o"),QStringLiteral("RemoteCommand=none"),
        QStringLiteral("-o"),QStringLiteral("PermitLocalCommand=no"),
        QStringLiteral("-o"),QStringLiteral("ClearAllForwardings=yes"),
        QStringLiteral("-o"),QStringLiteral("ForwardAgent=no"),
        QStringLiteral("-o"),QStringLiteral("ForwardX11=no"),
        QStringLiteral("-o"),QStringLiteral("ControlMaster=no"),
        QStringLiteral("-o"),QStringLiteral("ControlPath=none"),
        QStringLiteral("-o"),QStringLiteral("ServerAliveInterval=15"),
        QStringLiteral("-o"),QStringLiteral("ServerAliveCountMax=3"),
        QStringLiteral("-o"),QStringLiteral("ConnectTimeout=15")};
    const auto profileArguments = sshProfileArguments(destination, user, port, jumpHost, environment, identityFile,
        proxyType, proxyHost, proxyPort);
    if (!proxyType.isEmpty() && profileArguments.isEmpty()) return {};
    command.append(profileArguments);
    command.append(destination);
    return command;
}
namespace {
bool remoteDirectory(const QString &directory){
    return directory.size()<=4096&&directory.startsWith(QLatin1Char('/'))&&validText(directory)
        &&!directory.contains(QLatin1Char('\n'))&&!directory.contains(QLatin1Char('\t'))
        &&!QRegularExpression(QStringLiteral("^/[A-Za-z]:")).match(directory).hasMatch()
        &&!directory.split(QLatin1Char('/')).contains(QStringLiteral(".."));
}
bool exactToken(const QString &text,const QString &pattern){
    const auto match=QRegularExpression(pattern).match(text);return match.hasMatch()&&match.capturedLength()==text.size();
}
}
QStringList remoteProjectCommand(const QString &destination,const QString &directory)
{
    // Accept only a reviewed absolute remote POSIX directory. A failed cd
    // must never silently open a shell in another project.
    if(!validDestination(destination)||!remoteDirectory(directory))return {};
    auto quoted=directory;
    quoted.replace(QLatin1Char('\''),QStringLiteral("'\\''"));
    const QString command=QStringLiteral("cd -- '")+quoted+QStringLiteral("' && exec \"${SHELL:-/bin/sh}\" -i");
    return {QStringLiteral("ssh"),QStringLiteral("-tt"),QStringLiteral("-o"),QStringLiteral("StrictHostKeyChecking=ask"),
        QStringLiteral("-o"),QStringLiteral("RemoteCommand=none"),QStringLiteral("-o"),QStringLiteral("PermitLocalCommand=no"),
        QStringLiteral("-o"),QStringLiteral("ClearAllForwardings=yes"),QStringLiteral("-o"),QStringLiteral("ForwardAgent=no"),
        QStringLiteral("-o"),QStringLiteral("ForwardX11=no"),QStringLiteral("-o"),QStringLiteral("ControlMaster=no"),
        QStringLiteral("-o"),QStringLiteral("ControlPath=none"),QStringLiteral("--"),destination,command};
}
QString workgroupWaitForChangesCommand(const QString &command)
{
    if (command.trimmed().isEmpty() || command.toUtf8().size() > 1024 || !validText(command)) return {};
    const auto quote = [](QString value) {
        value.replace(QLatin1Char('\''), QStringLiteral("'\\''"));
        return QStringLiteral("'") + value + QLatin1Char('\'');
    };
    return QStringLiteral("if git rev-parse --is-inside-work-tree >/dev/null 2>&1; then "
                          "printf '%s\\n' 'Waiting for repository changes...'; "
                          "while git diff --quiet && git diff --cached --quiet && "
                          "[ -z \"$(git ls-files --others --exclude-standard)\" ]; do sleep 1; done; "
                          "printf '%s\\n' 'Changes detected; launching companion command.'; "
                          "else printf '%s\\n' 'No repository found; launching companion command.'; fi; "
                          "exec /bin/sh -lc ") + quote(command);
}

QString workgroupReviewCommand(const QString &command, const QString &prompt, const QString &model,
                               const QString &systemPromptFile, const QString &settingsFile)
{
    if (command.trimmed().isEmpty() || command.toUtf8().size() > 1024 || !validText(command)
        || prompt.trimmed().isEmpty() || prompt.toUtf8().size() > 4096 || !validText(prompt)) return {};
    static const QRegularExpression modelPattern(QStringLiteral(R"(\A[A-Za-z0-9._:/-]{1,128}\z)"));
    if (!model.isEmpty() && !modelPattern.match(model).hasMatch()) return {};
    const QString systemPromptToken = QStringLiteral("\\(codeReviewSystemPromptFile)");
    if (command.contains(systemPromptToken)
        && (systemPromptFile.isEmpty() || systemPromptFile.toUtf8().size() > 4096 || !validText(systemPromptFile))) return {};
    const QString settingsToken = QStringLiteral("\\(codeReviewSettingsFile)");
    if (command.contains(settingsToken)
        && (settingsFile.isEmpty() || settingsFile.toUtf8().size() > 4096 || !validText(settingsFile))) return {};
    const auto quote = [](QString text) {
        text.replace(QLatin1Char('\''), QStringLiteral("'\\''"));
        return QLatin1Char('\'') + text + QLatin1Char('\'');
    };
    auto expanded = command;
    expanded.replace(QStringLiteral("\\(codeReviewPrompt)"), quote(prompt));
    QString modelFlag;
    if (!model.isEmpty()) {
        modelFlag = QStringLiteral("--model ") + quote(model);
    }
    expanded.replace(QStringLiteral("\\(codeReviewModelFlag)"), modelFlag);
    expanded.replace(systemPromptToken, systemPromptFile.isEmpty() ? QString{} : quote(systemPromptFile));
    expanded.replace(settingsToken, settingsFile.isEmpty() ? QString{} : quote(settingsFile));
    return expanded.toUtf8().size() <= 8192 ? expanded : QString{};
}

QString workgroupFileCommand(const QString &command, const QString &file, const QString &baseRevision)
{
    static const QRegularExpression revisionPattern(QStringLiteral(R"(\A[0-9a-fA-F]{40,64}\z)"));
    const auto cleanFile = QDir::cleanPath(file);
    const bool usesBase = command.contains(QStringLiteral("\\(gitBase)"));
    if (command.trimmed().isEmpty() || command.toUtf8().size() > 1024 || !validText(command)
        || command.contains(QLatin1Char('\n')) || command.contains(QLatin1Char('\r')) || command.contains(QLatin1Char('\t'))
        || !command.contains(QStringLiteral("\\(file)")) || file.isEmpty() || file.toUtf8().size() > 4096 || !validText(file)
        || cleanFile.isEmpty() || cleanFile == QLatin1String(".") || cleanFile == QLatin1String("..")
        || cleanFile.startsWith(QLatin1String("../")) || QDir::isAbsolutePath(cleanFile)
        || (usesBase && !revisionPattern.match(baseRevision).hasMatch())
        || (!baseRevision.isEmpty() && !revisionPattern.match(baseRevision).hasMatch())) return {};
    const auto quote = [](QString value) {
        value.replace(QLatin1Char('\''), QStringLiteral("'\\''"));
        return QLatin1Char('\'') + value + QLatin1Char('\'');
    };
    auto expanded = command;
    expanded.replace(QStringLiteral("\\(file)"), quote(file));
    expanded.replace(QStringLiteral("\\(gitBase)"), baseRevision.isEmpty() ? QString{} : quote(baseRevision));
    return expanded.toUtf8().size() <= 8192 ? expanded : QString{};
}

QStringList workgroupSshCommand(const QString &destination, int port, const QString &directory, const QString &command,
                                bool waitForChanges)
{
    if (!validDestination(destination) || port < 0 || port > 65535 || !remoteDirectory(directory)
        || command.toUtf8().size() > 8192 || !validText(command)) return {};
    const QString effectiveCommand = waitForChanges ? workgroupWaitForChangesCommand(command) : command;
    if (waitForChanges && effectiveCommand.isEmpty()) return {};
    const auto quote = [](QString value) {
        value.replace(QLatin1Char('\''), QStringLiteral("'\\''"));
        return QStringLiteral("'") + value + QLatin1Char('\'');
    };
    QString remote = QStringLiteral("cd -- ") + quote(directory) + QStringLiteral(" && ");
    remote += effectiveCommand.isEmpty() ? QStringLiteral("exec \"${SHELL:-/bin/sh}\" -i")
                                         : QStringLiteral("exec /bin/sh -lc ") + quote(effectiveCommand);
    QStringList args{QStringLiteral("ssh"), QStringLiteral("-tt"),
        QStringLiteral("-o"), QStringLiteral("StrictHostKeyChecking=ask"),
        QStringLiteral("-o"), QStringLiteral("RemoteCommand=none"),
        QStringLiteral("-o"), QStringLiteral("PermitLocalCommand=no"),
        QStringLiteral("-o"), QStringLiteral("ClearAllForwardings=yes"),
        QStringLiteral("-o"), QStringLiteral("ForwardAgent=no"),
        QStringLiteral("-o"), QStringLiteral("ForwardX11=no"),
        QStringLiteral("-o"), QStringLiteral("ControlMaster=no"),
        QStringLiteral("-o"), QStringLiteral("ControlPath=none")};
    if (port > 0) args << QStringLiteral("-p") << QString::number(port);
    args << QStringLiteral("--") << destination << remote;
    return args;
}
QStringList wslProjectCommand(const QString &distro,const QString &directory){
    // Validation is platform independent for policy tests; the CLI rejects the
    // WSL transport on non-Windows hosts.
    if(!exactToken(distro,QStringLiteral("^[A-Za-z0-9][A-Za-z0-9._-]{0,79}$"))||!remoteDirectory(directory))return {};
    return {QStringLiteral("wsl.exe"),QStringLiteral("--distribution"),distro,QStringLiteral("--cd"),directory,
        QStringLiteral("--exec"),QStringLiteral("/bin/sh"),QStringLiteral("-l")};
}
QStringList containerProjectCommand(const QString &runtime,const QString &context,const QString &container,const QString &directory){
    if(!remoteDirectory(directory)||!exactToken(container,QStringLiteral("^[a-f0-9]{12,64}$"))
        ||!exactToken(context,QStringLiteral("^[A-Za-z0-9][A-Za-z0-9_.-]{0,79}$")))return {};
    QStringList args;
    if(runtime==QLatin1String("docker"))args={QStringLiteral("docker"),QStringLiteral("--context"),context};
    else if(runtime==QLatin1String("podman")){
        if(context==QLatin1String("local")){
#ifdef Q_OS_LINUX
            args={QStringLiteral("podman"),QStringLiteral("--remote=false")};
#else
            return {};
#endif
        }else args={QStringLiteral("podman"),QStringLiteral("--connection"),context};
    }else return {};
    return args+QStringList{QStringLiteral("exec"),QStringLiteral("-it"),QStringLiteral("--workdir"),directory,QStringLiteral("--"),container,QStringLiteral("/bin/sh"),QStringLiteral("-l")};
}
QStringList remoteCommand(const QString &mode, const QString &destination, int localPort, const QString &targetHost,
                          int targetPort, const QString &user, int sshPort, const QString &jumpHost,
                          const QStringList &environment, const QString &identityFile, const QString &proxyType,
                          const QString &proxyHost, int proxyPort)
{
    const auto program = remoteProgram(mode);
    const auto canonicalIdentity = canonicalSshIdentityFile(identityFile);
    if (program.isEmpty() || !validSshProfile(destination, user, sshPort, jumpHost) || !validSshEnvironment(environment)
        || !validSshProxyProfile(proxyType, proxyHost, proxyPort)) {
        return {};
    }
    if (!identityFile.isEmpty() && canonicalIdentity.isEmpty()) return {};
    QStringList command{program};
    const auto portValid = [](int value) { return value >= 1 && value <= 65535; };
    if (mode == QLatin1String("forward") || mode == QLatin1String("socks")) {
        if (!portValid(localPort)) {
            return {};
        }
        command.append({QStringLiteral("-N"), QStringLiteral("-T"), QStringLiteral("-o"), QStringLiteral("ExitOnForwardFailure=yes")});
        const QString listen = QStringLiteral("127.0.0.1:") + QString::number(localPort);
        if (mode == QLatin1String("forward")) {
            if (!portValid(targetPort) || !validDestination(targetHost) || targetHost.contains(QLatin1Char('@'))) {
                return {};
            }
            const QString host = targetHost.contains(QLatin1Char(':')) ? QStringLiteral("[") + targetHost + QStringLiteral("]") : targetHost;
            command.append({QStringLiteral("-L"), listen + QLatin1Char(':') + host + QLatin1Char(':') + QString::number(targetPort)});
        } else {
            command.append({QStringLiteral("-D"), listen});
        }
    }
    if (mode == QLatin1String("mosh")) {
        QStringList sshCommand{QStringLiteral("ssh")};
        const auto profileArguments = sshProfileArguments(destination, user, sshPort, jumpHost, environment,
            canonicalIdentity, proxyType, proxyHost, proxyPort);
        if (!proxyType.isEmpty() && profileArguments.isEmpty()) return {};
        sshCommand.append(profileArguments);
        if (sshCommand.size() > 1) {
            QStringList rendered;
            for (const auto &argument : sshCommand) rendered.append(shellQuote(argument));
            command.append(QStringLiteral("--ssh=") + rendered.join(QLatin1Char(' ')));
        }
    } else if (mode == QLatin1String("sftp")) {
        if (!user.isEmpty() && !destination.contains(QLatin1Char('@'))) command.append({QStringLiteral("-o"), QStringLiteral("User=") + user});
        if (sshPort > 0) command.append({QStringLiteral("-P"), QString::number(sshPort)});
        if (!proxyType.isEmpty()) {
            const auto proxy = sshProxyCommand(proxyType, proxyHost, proxyPort, jumpHost);
            if (proxy.isEmpty()) return {};
            command.append({QStringLiteral("-o"), QStringLiteral("ProxyCommand=") + proxy});
        } else if (!jumpHost.isEmpty()) command.append({QStringLiteral("-o"), QStringLiteral("ProxyJump=") + jumpHost});
        if (!canonicalIdentity.isEmpty()) command.append({QStringLiteral("-i"), identityFileOption(canonicalIdentity),
            QStringLiteral("-o"), QStringLiteral("IdentitiesOnly=yes")});
        if (!environment.isEmpty()) command.append({QStringLiteral("-o"), setEnvironmentOption(environment)});
    } else {
        // Saved profile values are explicit OpenSSH runtime options. Remaining
        // settings and host identity verification stay with the installed client.
        const auto profileArguments = sshProfileArguments(destination, user, sshPort, jumpHost,
            mode == QLatin1String("ssh") ? environment : QStringList{}, canonicalIdentity, proxyType, proxyHost, proxyPort);
        if (!proxyType.isEmpty() && profileArguments.isEmpty()) return {};
        command.append(profileArguments);
    }
    // sftp requires brackets around an IPv6 literal because a colon denotes
    // its remote path separator. The user and host are still one operand.
    if (mode == QLatin1String("sftp") && destination.contains(QLatin1Char(':'))) {
        const auto at = destination.indexOf(QLatin1Char('@'));
        command.append(destination.left(at + 1) + QLatin1Char('[') + destination.mid(at + 1) + QLatin1Char(']'));
    } else {
        command.append(destination);
    }
    return command;
}

namespace
{
bool validMuxSessionName(const QString &name)
{
    static const QRegularExpression pattern(QStringLiteral("\\A[a-zA-Z0-9_][a-zA-Z0-9_-]{0,63}\\z"));
    return pattern.match(name).hasMatch();
}
}

QStringList muxCommand(const QString &name, bool create)
{
    if (!validMuxSessionName(name)) return {};
    return create ? QStringList{QStringLiteral("tmux"), QStringLiteral("new-session"), QStringLiteral("-A"), QStringLiteral("-s"), name}
                  : QStringList{QStringLiteral("tmux"), QStringLiteral("attach-session"), QStringLiteral("-t"), QStringLiteral("=") + name};
}

QStringList muxSessionNames()
{
    const auto binary = QStandardPaths::findExecutable(QStringLiteral("tmux"));
    if (binary.isEmpty()) return {};
    QProcess process;
    process.setStandardInputFile(QProcess::nullDevice());
    process.setStandardErrorFile(QProcess::nullDevice());
    process.start(binary, {QStringLiteral("list-sessions"), QStringLiteral("-F"),
                           QStringLiteral("#{session_name}|#{session_windows}|#{session_attached}")}, QIODevice::ReadOnly);
    if (!process.waitForStarted(250) || !process.waitForFinished(500)) {
        if (process.state() != QProcess::NotRunning) {
            process.kill();
            process.waitForFinished(250);
        }
        return {};
    }
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0) return {};
    QStringList result;
    for (const auto &session : parseMuxSessions(process.readAllStandardOutput()))
        result.append(session.toMap().value(QStringLiteral("name")).toString());
    return result;
}

bool muxSessionExists(const QString &name)
{
    return muxSessionsExist({name});
}

bool muxSessionsExist(const QStringList &names)
{
    if (names.isEmpty()) return true;
    QSet<QString> required;
    for (const auto &name : names) {
        if (muxCommand(name, false).isEmpty()) return false;
        required.insert(name);
    }
    const auto sessionNames = muxSessionNames();
    QSet<QString> found;
    for (const auto &session : sessionNames) found.insert(session);
    return std::all_of(required.cbegin(), required.cend(), [&found](const QString &name) { return found.contains(name); });
}

QStringList zellijCommand(const QString &name)
{
    if (!validMuxSessionName(name)) return {};
    return {QStringLiteral("zellij"), QStringLiteral("attach"), name};
}

QVariantList parseZellijSessions(const QByteArray &bytes)
{
    if (bytes.size() > 65536) return {};
    QVariantList sessions;
    QSet<QString> seen;
    for (const auto &rawLine : bytes.split('\n')) {
        const auto line = QString::fromUtf8(rawLine).trimmed();
        const auto details = line.indexOf(QStringLiteral(" [Created "));
        if (details <= 0) continue;
        const auto name = line.left(details);
        if (!validMuxSessionName(name) || seen.contains(name)) continue;
        const bool exited = line.contains(QStringLiteral("EXITED"), Qt::CaseInsensitive);
        seen.insert(name);
        sessions.append(QVariantMap{{QStringLiteral("name"), name},
                                    {QStringLiteral("exited"), exited},
                                    {QStringLiteral("label"), exited ? name + QStringLiteral(" · exited; resurrect") : name}});
        if (sessions.size() >= 256) break;
    }
    return sessions;
}

bool zellijSessionExists(const QString &name)
{
    return zellijSessionsExist({name});
}

QStringList zellijSessionNames()
{
    const auto binary = QStandardPaths::findExecutable(QStringLiteral("zellij"));
    if (binary.isEmpty()) return {};
    QProcess process;
    process.setStandardInputFile(QProcess::nullDevice());
    process.setStandardErrorFile(QProcess::nullDevice());
    process.start(binary, {QStringLiteral("list-sessions"), QStringLiteral("--no-formatting")}, QIODevice::ReadOnly);
    if (!process.waitForStarted(250) || !process.waitForFinished(500)) {
        if (process.state() != QProcess::NotRunning) {
            process.kill();
            process.waitForFinished(250);
        }
        return {};
    }
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0) return {};
    QStringList result;
    for (const auto &session : parseZellijSessions(process.readAllStandardOutput()))
        result.append(session.toMap().value(QStringLiteral("name")).toString());
    return result;
}

bool zellijSessionsExist(const QStringList &names)
{
    if (names.isEmpty()) return true;
    QSet<QString> required;
    for (const auto &name : names) {
        if (zellijCommand(name).isEmpty()) return false;
        required.insert(name);
    }
    const auto sessionNames = zellijSessionNames();
    QSet<QString> found;
    for (const auto &session : sessionNames) found.insert(session);
    return std::all_of(required.cbegin(), required.cend(), [&found](const QString &name) {
        return found.contains(name);
    });
}

namespace
{
QString serialTarget(const QString &device)
{
#if defined(Q_OS_LINUX) || defined(Q_OS_MACOS)
    const QString path = QFileInfo(device).canonicalFilePath();
#ifdef Q_OS_MACOS
    // cu.* is the preferred call-out endpoint. Only real serial character
    // devices beneath /dev may be selected; never arbitrary paths or PTYs.
    static const QRegularExpression pattern(QStringLiteral("\\A/dev/(?:cu|tty)\\.[A-Za-z0-9_.-]{1,120}\\z"));
#else
    static const QRegularExpression pattern(QStringLiteral("\\A/dev/(?:ttyUSB|ttyACM|ttyS|ttyAMA|ttyXRUSB|rfcomm)[0-9]+\\z"));
#endif
    if (!device.startsWith(QStringLiteral("/dev/")) || !pattern.match(path).hasMatch()) return {};
    struct stat info{};
    if (::stat(QFile::encodeName(path).constData(), &info) == 0 && S_ISCHR(info.st_mode)) return path;
#elif defined(Q_OS_WIN)
    const QString port=device.toUpper();
    if(!exactToken(port,QStringLiteral("^COM[1-9][0-9]{0,3}$")))return {};
    // Enumerate the operating system's serial-device map without opening any
    // device or using administrator privileges. Never accept a device path.
    QSettings ports(QStringLiteral("HKEY_LOCAL_MACHINE\\HARDWARE\\DEVICEMAP\\SERIALCOMM"),QSettings::NativeFormat);
    for(const auto &key:ports.allKeys())if(ports.value(key).toString().compare(port,Qt::CaseInsensitive)==0)return port;
#else
    Q_UNUSED(device);
#endif
    return {};
}
}
QString serialProvider()
{
#ifdef Q_OS_WIN
    return QStringLiteral("plink");
#elif defined(Q_OS_LINUX) || defined(Q_OS_MACOS)
    return QStringLiteral("picocom");
#else
    return {};
#endif
}
QStringList serialDevices()
{
    QStringList result;
#ifdef Q_OS_WIN
    QSettings ports(QStringLiteral("HKEY_LOCAL_MACHINE\\HARDWARE\\DEVICEMAP\\SERIALCOMM"),QSettings::NativeFormat);
    for(const auto &key:ports.allKeys()){
        const auto port=ports.value(key).toString().toUpper();
        if(exactToken(port,QStringLiteral("^COM[1-9][0-9]{0,3}$"))&&!result.contains(port))result.append(port);
    }
    result.sort();
#elif defined(Q_OS_LINUX) || defined(Q_OS_MACOS)
#ifdef Q_OS_LINUX
    for (const auto &entry : QDir(QStringLiteral("/dev/serial/by-id")).entryInfoList(QDir::Files | QDir::System | QDir::NoDotAndDotDot)) {
        if (!serialTarget(entry.absoluteFilePath()).isEmpty()) result.append(entry.absoluteFilePath());
    }
    const QStringList filters{QStringLiteral("ttyUSB*"),QStringLiteral("ttyACM*"),QStringLiteral("ttyS*"),QStringLiteral("ttyAMA*"),QStringLiteral("ttyXRUSB*"),QStringLiteral("rfcomm*")};
#else
    const QStringList filters{QStringLiteral("cu.*"),QStringLiteral("tty.*")};
#endif
    for (const auto &entry : QDir(QStringLiteral("/dev")).entryInfoList(filters,QDir::System | QDir::Files)) {
        if (!serialTarget(entry.absoluteFilePath()).isEmpty() && !result.contains(entry.absoluteFilePath())) result.append(entry.absoluteFilePath());
    }
#endif
    return result;
}

bool serialFramingValid(int baud, int dataBits, int stopBits, const QString &parity, const QString &flow)
{
    return baud >= 50 && baud <= 4000000 && dataBits >= 5 && dataBits <= 8 && (stopBits == 1 || stopBits == 2)
        && (parity == QLatin1String("n") || parity == QLatin1String("e") || parity == QLatin1String("o"))
        && (flow == QLatin1String("n") || flow == QLatin1String("x") || flow == QLatin1String("h"));
}

namespace {
QString recipeRevision(const QString &value)
{
    return QString::fromLatin1(QCryptographicHash::hash(value.toUtf8(), QCryptographicHash::Sha256).toHex());
}

QVariantList namedRecipes(Kind kind)
{
    QVariantList recipes;
    const auto records = load(kind);
    if (!records) return recipes;
    for (auto it = records->constBegin(); it != records->constEnd(); ++it) {
        const auto value = it.value().toString();
        const auto decoded = kind == Kind::SerialProfiles ? serialProfile(value)
            : kind == Kind::MacroRecipes ? macroRecipe(value)
            : kind == Kind::Workgroups ? workgroupRecipe(value) : watchRecipe(value);
        if (!decoded) return {};
        auto recipe = decoded->toVariantMap();
        if(kind==Kind::MacroRecipes){
            recipe.insert(QStringLiteral("executionSteps"),orderedMacroSteps(recipe.value(QStringLiteral("steps")).toList()));
            recipe.insert(QStringLiteral("paletteId"),QString(QStringLiteral("macro:")+recipeRevision(it.key())));
        }
        recipe.insert(QStringLiteral("name"), it.key());
        recipe.insert(QStringLiteral("revision"), recipeRevision(value));
        recipes.append(recipe);
    }
    return recipes;
}

bool saveRecipe(Kind kind, const QString &name, const QJsonObject &recipe, const QString &revision)
{
    const auto value = QString::fromUtf8(QJsonDocument(recipe).toJson(QJsonDocument::Compact));
    if (!validName(name) || !validValue(kind, value)) return false;
    const auto lock = lockStore(kind);
    if (!lock) return false;
    auto records = load(kind);
    if (!records) return false;
    const auto existing = records->value(name);
    if (existing.isUndefined() ? !revision.isEmpty() : revision != recipeRevision(existing.toString())) return false;
    records->insert(name, value);
    return write(kind, *records);
}

bool removeRecipe(Kind kind, const QString &name, const QString &revision)
{
    const auto lock = lockStore(kind);
    if (!lock) return false;
    auto records = load(kind);
    if (!records || !records->contains(name) || revision != recipeRevision(records->value(name).toString())) return false;
    records->remove(name);
    return write(kind, *records);
}
}

QVariantList serialProfiles() { return namedRecipes(Kind::SerialProfiles); }

bool saveSerialProfile(const QString &name, int baud, int dataBits, int stopBits, const QString &parity,
                       const QString &flow, const QString &revision)
{
    return saveRecipe(Kind::SerialProfiles, name,
        {{QStringLiteral("baud"), baud}, {QStringLiteral("dataBits"), dataBits},
         {QStringLiteral("stopBits"), stopBits}, {QStringLiteral("parity"), parity}, {QStringLiteral("flow"), flow}}, revision);
}

bool removeSerialProfile(const QString &name, const QString &revision)
{
    return removeRecipe(Kind::SerialProfiles, name, revision);
}

// Stable topological order, preserving authored order whenever multiple nodes
// are available. Legacy linear recipes have no IDs and retain exact order.
std::optional<QVariantMap> macroInputs(const QVariantList &steps)
{
    QVariantMap result;
    const QRegularExpression namePattern(QStringLiteral("^[A-Z][A-Z0-9_]{0,31}$"));
    const QStringList kinds{QStringLiteral("text"),QStringLiteral("integer"),QStringLiteral("boolean"),QStringLiteral("path")};
    for(const auto &entry:steps){
        const auto step=entry.toMap();
        if(!step.contains(QStringLiteral("inputs")))continue;
        const auto declarations=QJsonValue::fromVariant(step.value(QStringLiteral("inputs")));
        if(step.value(QStringLiteral("kind")).toString()!=QStringLiteral("command")||!declarations.isObject()||declarations.toObject().isEmpty())return {};
        const auto object=declarations.toObject();
        for(auto it=object.constBegin();it!=object.constEnd();++it){
            if(!namePattern.match(it.key()).hasMatch()||!it.value().isString()||!kinds.contains(it.value().toString())||
                (result.contains(it.key())&&result.value(it.key()).toString()!=it.value().toString()))return {};
            result.insert(it.key(),it.value().toString());
            if(result.size()>8)return {};
        }
    }
    return result;
}

QVariantList orderedMacroSteps(const QVariantList &steps)
{
    if(steps.isEmpty()||steps.size()>16)return {};
    bool graph=false;
    for(const auto &entry:steps){
        const auto step=entry.toMap();
        graph|=step.contains(QStringLiteral("id"))||step.contains(QStringLiteral("requires"));
    }
    if(!graph)return steps;
    const QRegularExpression idPattern(QStringLiteral("^[A-Za-z0-9_-]{1,40}$"));
    QSet<QString> ids;
    QHash<QString,QStringList> dependencies;
    for(const auto &entry:steps){
        const auto step=entry.toMap();
        const auto id=step.value(QStringLiteral("id")).toString();
        const auto requirements=QJsonValue::fromVariant(step.value(QStringLiteral("requires")));
        if(!idPattern.match(id).hasMatch()||ids.contains(id)||!requirements.isArray())return {};
        ids.insert(id);
        QStringList required;
        for(const auto &dependency:requirements.toArray()){
            const auto key=dependency.toString();
            if(!dependency.isString()||!idPattern.match(key).hasMatch()||key==id||required.contains(key))return {};
            required.append(key);
        }
        dependencies.insert(id,required);
    }
    for(const auto &required:dependencies)for(const auto &key:required)if(!ids.contains(key))return {};
    QVariantList ordered;
    QSet<QString> emitted;
    while(ordered.size()<steps.size()){
        bool found=false;
        for(const auto &entry:steps){
            const auto id=entry.toMap().value(QStringLiteral("id")).toString();
            if(emitted.contains(id))continue;
            const auto required=dependencies.value(id);
            if(!std::all_of(required.cbegin(),required.cend(),[&](const QString &key){return emitted.contains(key);}))continue;
            ordered.append(entry);emitted.insert(id);found=true;break;
        }
        if(!found)return {}; // cycles
    }
    return ordered;
}

QVariantList macroRecipes(){return namedRecipes(Kind::MacroRecipes);}
bool saveMacroRecipe(const QString &name,const QVariantList &steps,const QString &revision)
{
    return saveRecipe(Kind::MacroRecipes,name,{{QStringLiteral("steps"),QJsonArray::fromVariantList(steps)}},revision);
}
bool removeMacroRecipe(const QString &name,const QString &revision)
{
    return removeRecipe(Kind::MacroRecipes,name,revision);
}

QVariantList workgroupRecipes() { return namedRecipes(Kind::Workgroups); }

QVariantList workgroupClippingArchives(const QString &name, const QString &revision)
{
    if (revision.isEmpty()) return {};
    const auto document = readWorkgroupClippingArchiveDocument(name);
    if (!document || document->value(QStringLiteral("revision")).toString() != revision) return {};
    return document->value(QStringLiteral("archives")).toArray().toVariantList();
}

bool saveWorkgroupClippingArchives(const QString &name, const QString &revision, const QVariantList &archives)
{
    if (revision.isEmpty()) return false;
    const auto recipes = workgroupRecipes();
    const auto recipe = std::find_if(recipes.cbegin(), recipes.cend(), [&](const QVariant &entry) {
        const auto value = entry.toMap();
        return value.value(QStringLiteral("name")).toString() == name
            && value.value(QStringLiteral("revision")).toString() == revision;
    });
    if (recipe == recipes.cend()) return false;

    const QJsonObject document{{QStringLiteral("version"), 1}, {QStringLiteral("name"), name},
        {QStringLiteral("revision"), revision}, {QStringLiteral("archives"), QJsonArray::fromVariantList(archives)}};
    if (!validWorkgroupClippingArchiveDocument(document, name)) return false;
    const auto fileName = workgroupClippingArchivePath(name);
    if (fileName.isEmpty() || QFileInfo(fileName).isSymLink()
        || !QDir().mkpath(QFileInfo(fileName).absolutePath())) return false;
    QLockFile lock(fileName + QStringLiteral(".lock"));
    if (!lock.tryLock(0)) return false;
    QSaveFile file(fileName);
    file.setDirectWriteFallback(false);
    const auto bytes = QJsonDocument(document).toJson(QJsonDocument::Compact);
    return bytes.size() <= MaxWorkgroupClippingArchiveFileBytes
        && file.open(QIODevice::WriteOnly)
        && file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner)
        && file.write(bytes) == bytes.size() && file.commit();
}

bool removeWorkgroupClippingArchives(const QString &name)
{
    const auto fileName = workgroupClippingArchivePath(name);
    if (fileName.isEmpty()) return false;
    const QFileInfo info(fileName);
    if (info.isSymLink()) return false;
    if (!info.exists()) return true;
    if (!info.isFile()) return false;
    QLockFile lock(fileName + QStringLiteral(".lock"));
    if (!lock.tryLock(0)) return false;
    return QFile::remove(fileName);
}

bool saveWorkgroupRecipe(const QString &name, const QVariantList &sessions, const QString &revision,
                         bool autoReviewWhenIdle, bool autoSendClippingsWhenIdle,
                         const QStringList &mainToolbarItems, bool configureMainToolbar,
                         const QVariantMap &mainToolbarShortcuts, const QString &mainFileCommand,
                         const QString &mainUsageCommand, int mainUsageInterval)
{
    QJsonObject recipe{{QStringLiteral("version"), 1}, {QStringLiteral("sessions"), QJsonArray::fromVariantList(sessions)}};
    if (autoReviewWhenIdle) recipe.insert(QStringLiteral("autoReviewWhenIdle"), true);
    if (autoSendClippingsWhenIdle) recipe.insert(QStringLiteral("autoSendClippingsWhenIdle"), true);
    if (configureMainToolbar) {
        QJsonArray items;
        for (const auto &item : mainToolbarItems) items.append(item);
        recipe.insert(QStringLiteral("mainToolbarItems"), items);
    }
    if (!mainToolbarShortcuts.isEmpty())
        recipe.insert(QStringLiteral("mainToolbarShortcuts"), QJsonObject::fromVariantMap(mainToolbarShortcuts));
    if (!mainFileCommand.trimmed().isEmpty()) recipe.insert(QStringLiteral("mainFileCommand"), mainFileCommand);
    if (configureMainToolbar && mainToolbarItems.contains(QStringLiteral("ai-usage"))) {
        if (!mainUsageCommand.trimmed().isEmpty()) recipe.insert(QStringLiteral("mainUsageCommand"), mainUsageCommand);
        recipe.insert(QStringLiteral("mainUsageInterval"), mainUsageInterval);
    }
    return saveRecipe(Kind::Workgroups, name, recipe, revision);
}

QVariantMap parseWorkgroupUsageOutput(const QByteArray &output)
{
    constexpr qsizetype MaxOutputBytes = 16 * 1024;
    constexpr int MaxBars = 12;
    const auto failure = [](const QString &message) {
        return QVariantMap{{QStringLiteral("bars"), QVariantList{}}, {QStringLiteral("error"), message}};
    };
    if (output.isEmpty() || output.size() > MaxOutputBytes) return failure(QStringLiteral("Usage command returned empty or oversized output."));

    const auto cleanText = [](QString text) {
        static const QRegularExpression ansi(QStringLiteral(R"(\x1b\[[0-?]*[ -/]*[@-~])"));
        static const QRegularExpression controls(QStringLiteral(R"([\x00-\x09\x0b-\x1f\x7f])"));
        text.remove(ansi);
        text.remove(controls);
        return text;
    };
    const QByteArray trimmed = output.trimmed();
    const auto document = QJsonDocument::fromJson(trimmed);
    if (document.isObject()) {
        const auto object = document.object();
        const auto errorValue = object.value(QStringLiteral("error"));
        if (!errorValue.isNull()) {
            if (!errorValue.isString()) return failure(QStringLiteral("Usage command returned an invalid error field."));
            const QString error = cleanText(errorValue.toString()).trimmed().left(256);
            if (error.isEmpty()) return failure(QStringLiteral("Usage command returned an invalid error field."));
            return failure(error);
        }
        const auto sourceBars = object.value(QStringLiteral("bars"));
        if (!sourceBars.isArray() || sourceBars.toArray().isEmpty() || sourceBars.toArray().size() > MaxBars)
            return failure(QStringLiteral("Usage command must return between 1 and 12 bars."));
        QVariantList bars;
        for (const auto &value : sourceBars.toArray()) {
            if (!value.isObject()) return failure(QStringLiteral("Usage command returned an invalid bar."));
            const auto bar = value.toObject();
            const QString label = cleanText(bar.value(QStringLiteral("label")).toString()).trimmed();
            const QString shortLabel = cleanText(bar.value(QStringLiteral("short")).toString()).trimmed();
            const QJsonValue fraction = bar.value(QStringLiteral("fraction"));
            const QString detail = cleanText(bar.value(QStringLiteral("detail")).toString()).trimmed();
            if (label.isEmpty() || label.size() > 48 || shortLabel.isEmpty() || shortLabel.size() > 8
                || !fraction.isDouble() || fraction.toDouble() < 0.0 || fraction.toDouble() > 1.0
                || detail.size() > 200) return failure(QStringLiteral("Usage command returned an invalid bar."));
            bars.append(QVariantMap{{QStringLiteral("label"), label}, {QStringLiteral("short"), shortLabel},
                {QStringLiteral("fraction"), fraction.toDouble()}, {QStringLiteral("detail"), detail}});
        }
        return {{QStringLiteral("bars"), bars}, {QStringLiteral("error"), QString{}}};
    }

    // Claude Code's non-interactive /usage response is text. Read only the stable
    // weekly lines; keep custom providers on the documented JSON contract above.
    const QString text = cleanText(QString::fromUtf8(output));
    const QStringList lines = text.split(QLatin1Char('\n'));
    static const QRegularExpression weeklyLine(
        QStringLiteral(R"(^\s*(Current\s+week(?:\s*\(([^)]*)\))?)\s*:?\s*(\d{1,3}(?:\.\d+)?)\s*%\s*used\b(.*)$)"),
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression resetText(QStringLiteral(R"(\bResets?\s+(.+)$)"),
        QRegularExpression::CaseInsensitiveOption);
    const auto resetDetail = [&resetText](const QString &text) {
        QString normalized = text.trimmed();
        if (normalized.startsWith(QLatin1Char('(')) && normalized.endsWith(QLatin1Char(')')))
            normalized = normalized.mid(1, normalized.size() - 2).trimmed();
        const auto reset = resetText.match(normalized);
        if (!reset.hasMatch()) return QString{};
        return reset.captured(1).trimmed().left(200);
    };
    QVariantList bars;
    int previousBar = -1;
    for (const QString &line : lines) {
        const auto match = weeklyLine.match(line);
        if (match.hasMatch()) {
            bool ok = false;
            const double percent = match.captured(3).toDouble(&ok);
            if (!ok || percent < 0.0 || percent > 100.0 || bars.size() >= MaxBars) continue;
            const QString group = match.captured(2).trimmed();
            const bool aggregate = group.isEmpty() || group.compare(QStringLiteral("all models"), Qt::CaseInsensitive) == 0;
            const QString label = aggregate ? QStringLiteral("Week") : QStringLiteral("Week (%1)").arg(group.left(40));
            const QString shortLabel = aggregate ? QStringLiteral("W") : group.left(8).toUpper();
            const QString detail = resetDetail(match.captured(4));
            bars.append(QVariantMap{{QStringLiteral("label"), label}, {QStringLiteral("short"), shortLabel},
                {QStringLiteral("fraction"), percent / 100.0},
                {QStringLiteral("detail"), detail}});
            previousBar = bars.size() - 1;
            continue;
        }
        if (previousBar >= 0 && bars.at(previousBar).toMap().value(QStringLiteral("detail")).toString().isEmpty()) {
            const QString detail = resetDetail(line.trimmed());
            if (!detail.isEmpty()) {
                auto bar = bars.at(previousBar).toMap();
                bar.insert(QStringLiteral("detail"), detail);
                bars[previousBar] = bar;
            }
        }
    }
    if (bars.isEmpty()) return failure(QStringLiteral("Claude Code did not report weekly usage. Check that it is installed, signed in, and using a subscription."));
    return {{QStringLiteral("bars"), bars}, {QStringLiteral("error"), QString{}}};
}

bool removeWorkgroupRecipe(const QString &name, const QString &revision)
{
    const auto recipes = workgroupRecipes();
    const auto recipe = std::find_if(recipes.cbegin(), recipes.cend(), [&](const QVariant &entry) {
        const auto value = entry.toMap();
        return value.value(QStringLiteral("name")).toString() == name
            && value.value(QStringLiteral("revision")).toString() == revision;
    });
    if (recipe == recipes.cend() || !removeWorkgroupClippingArchives(name)) return false;
    return removeRecipe(Kind::Workgroups, name, revision);
}

QVariantList workgroupReviewPrompts()
{
    QSettings settings;
    settings.beginGroup(QStringLiteral("WorkgroupReview"));
    const auto stored = settings.value(QStringLiteral("Prompts")).toList();
    settings.endGroup();
    QVariantList prompts;
    QSet<QString> names;
    for (const auto &entry : stored) {
        const auto prompt = entry.toMap();
        const auto name = prompt.value(QStringLiteral("name")).toString();
        const auto text = prompt.value(QStringLiteral("text")).toString();
        const auto key = name.toCaseFolded();
        if (!validName(name) || name.size() > 48 || text.trimmed().isEmpty() || text.toUtf8().size() > 4096 || !validText(text)
            || names.contains(key) || prompts.size() >= 32) continue;
        names.insert(key);
        prompts.append(QVariantMap{{QStringLiteral("name"), name}, {QStringLiteral("text"), text}});
    }
    return prompts;
}

QString workgroupReviewSystemPromptFile()
{
    const auto name = workgroupReviewSystemPromptPath();
    if (name.isEmpty()) return {};
    const QFileInfo info{name};
    if (info.isSymLink() || (info.exists() && (!info.isFile() || info.size() > MaxText))) return {};
    if (!info.exists() && !saveWorkgroupReviewSystemPrompt(defaultWorkgroupReviewSystemPrompt())) return {};
    const QFileInfo saved{name};
    return saved.isFile() && !saved.isSymLink() && saved.size() <= MaxText ? name : QString{};
}

QString workgroupReviewSystemPrompt()
{
    const auto name = workgroupReviewSystemPromptFile();
    if (name.isEmpty()) return {};
    QFile file{name};
    if (!file.open(QIODevice::ReadOnly) || file.size() > MaxText) return {};
    const auto bytes = file.readAll();
    const auto text = QString::fromUtf8(bytes);
    return bytes.size() <= MaxText && text.toUtf8() == bytes && validText(text) ? text : QString{};
}

bool saveWorkgroupReviewSystemPrompt(const QString &text)
{
    const auto bytes = text.toUtf8();
    const auto name = workgroupReviewSystemPromptPath();
    if (name.isEmpty() || bytes.size() > MaxText || !validText(text)
        || QFileInfo(name).isSymLink() || !QDir().mkpath(QFileInfo(name).absolutePath())) return false;
    QSaveFile file{name};
    file.setDirectWriteFallback(false);
    return file.open(QIODevice::WriteOnly) && file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner)
        && file.write(bytes) == bytes.size() && file.commit();
}

QString workgroupReviewSettingsFile()
{
    const auto name = workgroupReviewSettingsPath();
    if (name.isEmpty() || QFileInfo(name).isSymLink() || !QDir().mkpath(QFileInfo(name).absolutePath())) return {};
    QJsonObject permissions;
    permissions.insert(QStringLiteral("allow"), QJsonArray{
        QStringLiteral("Bash(kwing --workgroup-review-add-clipping *)"),
        QStringLiteral("Bash(kwing --workgroup-review-delete-clipping *)")});
    QJsonObject settings;
    settings.insert(QStringLiteral("permissions"), permissions);
    const auto bytes = QJsonDocument(settings).toJson(QJsonDocument::Compact);
    if (bytes.isEmpty() || bytes.size() > 4096) return {};
    QSaveFile file{name};
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly) || !file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner)
        || file.write(bytes) != bytes.size() || !file.commit()) return {};
    const QFileInfo saved{name};
    return saved.isFile() && !saved.isSymLink() && saved.size() == bytes.size() ? name : QString{};
}

bool saveWorkgroupReviewPrompt(const QString &name, const QString &text)
{
    if (!validName(name) || name.size() > 48 || text.trimmed().isEmpty() || text.toUtf8().size() > 4096 || !validText(text)) return false;
    auto prompts = workgroupReviewPrompts();
    const auto key = name.toCaseFolded();
    const auto existing = std::find_if(prompts.begin(), prompts.end(), [&](const QVariant &entry) {
        return entry.toMap().value(QStringLiteral("name")).toString().toCaseFolded() == key;
    });
    if (existing != prompts.end()) prompts.erase(existing);
    else if (prompts.size() >= 32) return false;
    prompts.append(QVariantMap{{QStringLiteral("name"), name}, {QStringLiteral("text"), text}});
    QSettings settings;
    settings.beginGroup(QStringLiteral("WorkgroupReview"));
    settings.setValue(QStringLiteral("Prompts"), prompts);
    settings.endGroup();
    settings.sync();
    return settings.status() == QSettings::NoError;
}

bool removeWorkgroupReviewPrompt(const QString &name)
{
    if (!validName(name)) return false;
    auto prompts = workgroupReviewPrompts();
    const auto key = name.toCaseFolded();
    const auto existing = std::find_if(prompts.begin(), prompts.end(), [&](const QVariant &entry) {
        return entry.toMap().value(QStringLiteral("name")).toString().toCaseFolded() == key;
    });
    if (existing == prompts.end()) return false;
    prompts.erase(existing);
    QSettings settings;
    settings.beginGroup(QStringLiteral("WorkgroupReview"));
    settings.setValue(QStringLiteral("Prompts"), prompts);
    settings.endGroup();
    settings.sync();
    return settings.status() == QSettings::NoError;
}

QString workgroupReviewModel()
{
    QSettings settings;
    settings.beginGroup(QStringLiteral("WorkgroupReview"));
    const auto model = settings.value(QStringLiteral("Model")).toString();
    settings.endGroup();
    static const QRegularExpression pattern(QStringLiteral(R"(\A[A-Za-z0-9._:/-]{1,128}\z)"));
    return pattern.match(model).hasMatch() ? model : QString{};
}

bool saveWorkgroupReviewModel(const QString &model)
{
    static const QRegularExpression pattern(QStringLiteral(R"(\A[A-Za-z0-9._:/-]{1,128}\z)"));
    if (!model.isEmpty() && !pattern.match(model).hasMatch()) return false;
    QSettings settings;
    settings.beginGroup(QStringLiteral("WorkgroupReview"));
    if (model.isEmpty()) settings.remove(QStringLiteral("Model"));
    else settings.setValue(QStringLiteral("Model"), model);
    settings.endGroup();
    settings.sync();
    return settings.status() == QSettings::NoError;
}

QVariantList outputWatchRecipes() { return namedRecipes(Kind::OutputWatchRecipes); }

bool validWatchConditions(const QStringList &phrases,const QString &mode)
{
    if(phrases.isEmpty()||phrases.size()>4 || (mode!=QStringLiteral("any")&&mode!=QStringLiteral("all")&&mode!=QStringLiteral("ordered")))return false;
    QSet<QString> seen;
    for(const auto &phrase:phrases){
        if(!validWatchPhrase(phrase)||seen.contains(phrase))return false;
        seen.insert(phrase);
    }
    return true;
}

std::optional<OutputWatchStyle> parseOutputWatchStyle(const QString &value)
{
    if (value.isEmpty() || value.size() > 256) return std::nullopt;
    OutputWatchStyle style;
    QSet<QString> seen;
    for (const auto &part : value.split(QLatin1Char(';'), Qt::KeepEmptyParts)) {
        const auto pair = part.split(QLatin1Char('='), Qt::KeepEmptyParts);
        if (pair.size() != 2) return std::nullopt;
        const auto key = pair.at(0).trimmed().toLower();
        const auto field = pair.at(1).trimmed();
        if (key.isEmpty() || field.isEmpty() || seen.contains(key)) return std::nullopt;
        seen.insert(key);
        if (key == QLatin1String("fg") || key == QLatin1String("bg")) {
            static const QRegularExpression colorPattern(QStringLiteral("^#[0-9A-Fa-f]{6}$"));
            if (!colorPattern.match(field).hasMatch()) return std::nullopt;
            const QColor color(field);
            if (!color.isValid()) return std::nullopt;
            if (key == QLatin1String("fg")) style.foreground = color;
            else style.background = color;
            continue;
        }
        if (key != QLatin1String("bold") && key != QLatin1String("italic")
            && key != QLatin1String("underline") && key != QLatin1String("strike")) return std::nullopt;
        if (field != QLatin1String("on") && field != QLatin1String("off")) return std::nullopt;
        const bool enabled = field == QLatin1String("on");
        if (key == QLatin1String("bold")) style.bold = enabled;
        else if (key == QLatin1String("italic")) style.italic = enabled;
        else if (key == QLatin1String("underline")) style.underline = enabled;
        else style.strike = enabled;
    }
    return seen.isEmpty() ? std::nullopt : std::optional<OutputWatchStyle>(style);
}

std::optional<QByteArray> expandOutputWatchInjectedData(const QString &valueTemplate, const QStringList &captures)
{
    constexpr qsizetype MaxExpandedBytes = 1024;
    if (valueTemplate.size() > MaxExpandedBytes || !validText(valueTemplate)
        || valueTemplate.contains(QLatin1Char('\n')) || valueTemplate.contains(QLatin1Char('\r'))) {
        return std::nullopt;
    }

    QByteArray bytes;
    const auto append = [&bytes](const QByteArray &part) {
        if (part.size() > MaxExpandedBytes - bytes.size()) return false;
        bytes.append(part);
        return true;
    };
    for (qsizetype index = 0; index < valueTemplate.size();) {
        if (valueTemplate[index] != QLatin1Char('\\')) {
            const auto escape = valueTemplate.indexOf(QLatin1Char('\\'), index);
            const auto length = escape < 0 ? valueTemplate.size() - index : escape - index;
            if (!append(valueTemplate.mid(index, length).toUtf8())) return std::nullopt;
            index += length;
            continue;
        }

        if (++index >= valueTemplate.size()) return std::nullopt;
        const QChar code = valueTemplate[index++];
        if (code.isDigit() && code.unicode() <= QLatin1Char('9').unicode()) {
            if (!append(captures.value(code.digitValue()).toUtf8())) return std::nullopt;
            continue;
        }
        switch (code.unicode()) {
        case 'a': bytes.append('\a'); break;
        case 'b': bytes.append('\b'); break;
        case 'e': bytes.append(char(0x1b)); break;
        case 'n': bytes.append('\n'); break;
        case 'r': bytes.append('\r'); break;
        case 't': bytes.append('\t'); break;
        case '\\': bytes.append('\\'); break;
        case 'x': {
            if (index + 1 >= valueTemplate.size()) return std::nullopt;
            bool valid = false;
            const int value = valueTemplate.mid(index, 2).toInt(&valid, 16);
            if (!valid) return std::nullopt;
            bytes.append(char(value));
            index += 2;
            break;
        }
        default: return std::nullopt;
        }
        if (bytes.size() > MaxExpandedBytes) return std::nullopt;
    }
    return bytes;
}

bool validWatchAction(const QString &action,const QString &valueTemplate,const QString &variableName)
{
    if(valueTemplate.size()>1024||!validText(valueTemplate)
       ||valueTemplate.contains(QLatin1Char('\n'))||valueTemplate.contains(QLatin1Char('\r')))return false;
    if(action==QStringLiteral("notify")||action==QStringLiteral("set-mark")
       ||action==QStringLiteral("set-mark-stop-scroll"))return variableName.isEmpty();
    if(action==QStringLiteral("set-named-mark")){
        if(valueTemplate.isEmpty()||!variableName.isEmpty())return false;
        auto sample=valueTemplate;
        static const QRegularExpression captureToken(QStringLiteral(R"(\{[0-9]\})"));
        sample.replace(captureToken,QStringLiteral("capture"));
        return !sample.contains(QLatin1Char('{'))&&!sample.contains(QLatin1Char('}'))
            &&validName(sample);
    }
    if(action==QStringLiteral("fold-to-named-mark")){
        if(valueTemplate.isEmpty()||!variableName.isEmpty())return false;
        auto sample=valueTemplate;
        static const QRegularExpression captureToken(QStringLiteral(R"(\{[0-9]\})"));
        sample.replace(captureToken,QStringLiteral("capture"));
        return !sample.contains(QLatin1Char('{'))&&!sample.contains(QLatin1Char('}'))
            &&validName(sample);
    }
    if(action==QStringLiteral("ring-bell"))return valueTemplate.isEmpty()&&variableName.isEmpty();
    if(action==QStringLiteral("request-attention"))return valueTemplate.isEmpty()&&variableName.isEmpty();
    if(action==QStringLiteral("buffer-input"))return variableName.isEmpty()
        &&(valueTemplate==QLatin1String("start")||valueTemplate==QLatin1String("stop"));
    if(action==QStringLiteral("set-tab-color")){
        static const QRegularExpression color(QStringLiteral(R"(\A(?:#[a-fA-F0-9]{6})?\z)"));
        return variableName.isEmpty()&&color.match(valueTemplate).hasMatch();
    }
    if(action==QStringLiteral("highlight-text")||action==QStringLiteral("highlight-line")){
        static const QRegularExpression color(QStringLiteral(R"(\A#[a-fA-F0-9]{6}\z)"));
        return variableName.isEmpty()&&color.match(valueTemplate).hasMatch()&&QColor(valueTemplate).isValid();
    }
    if(action==QStringLiteral("make-hyperlink")){
        if(variableName.size()||valueTemplate.isEmpty())return false;
        auto sample=valueTemplate;
        static const QRegularExpression captureToken(QStringLiteral(R"(\{[0-9]\})"));
        sample.replace(captureToken,QStringLiteral("x"));
        if(sample.contains(QLatin1Char('{'))||sample.contains(QLatin1Char('}')))return false;
        const QUrl url(sample,QUrl::StrictMode);
        const auto scheme=url.scheme().toLower();
        return url.isValid()&&(scheme==QLatin1String("http")||scheme==QLatin1String("https"))
            &&!url.host().isEmpty()&&url.userInfo().isEmpty();
    }
    if(action==QStringLiteral("annotate"))return !valueTemplate.isEmpty()&&variableName.isEmpty();
    if(action==QStringLiteral("report-directory"))return !valueTemplate.isEmpty()&&variableName.isEmpty();
    if(action==QStringLiteral("report-user-host"))return !valueTemplate.isEmpty()&&valueTemplate.size()<=512&&variableName.isEmpty();
    if(action==QStringLiteral("report-prompt"))return valueTemplate.isEmpty()&&variableName.isEmpty();
    if(action==QStringLiteral("change-style"))return variableName.isEmpty()&&parseOutputWatchStyle(valueTemplate).has_value();
    if(action==QStringLiteral("show-alert"))return !valueTemplate.isEmpty()&&variableName.isEmpty();
    if(action==QStringLiteral("set-profile-setting")){
        static const QSet<QString> settings{QStringLiteral("command-timeline"),QStringLiteral("command-text-capture"),
            QStringLiteral("command-output-capture"),QStringLiteral("show-scrollbar"),QStringLiteral("auto-hide-scrollbar"),
            QStringLiteral("visual-bell"),QStringLiteral("cursor-blink"),QStringLiteral("bold-font"),
            QStringLiteral("bold-bright-colors"),QStringLiteral("sixel-scrolls-right"),QStringLiteral("confirm-multiline-paste"),
            QStringLiteral("confirm-control-code-paste"),QStringLiteral("confirm-large-paste"),
            QStringLiteral("copy-on-select"),QStringLiteral("require-ctrl-for-links"),QStringLiteral("program-marks"),
            QStringLiteral("command-failure-watch"),
            QStringLiteral("command-completion-watch"),QStringLiteral("monitor-activity"),QStringLiteral("monitor-silence"),
            QStringLiteral("read-only"),QStringLiteral("prevent-idle-sleep"),QStringLiteral("allow-bracketed-paste"),
            QStringLiteral("allow-terminal-clipboard-writes"),
            QStringLiteral("allow-alternate-scroll"),QStringLiteral("allow-application-title"),
            QStringLiteral("allow-mouse-reporting"),QStringLiteral("allow-mouse-wheel-reporting"),
            QStringLiteral("restrict-mouse-reporting-to-alternate-screen"),
            QStringLiteral("allow-mouse-clicks-and-drags"),
            QStringLiteral("interactive-app-output-watches"),
            QStringLiteral("notify-bell"),QStringLiteral("notify-activity"),QStringLiteral("notify-silence"),
            QStringLiteral("notify-output-watch"),QStringLiteral("notify-process-exit"),
            QStringLiteral("notify-command-failure"),QStringLiteral("notify-command-completion"),
            QStringLiteral("notify-while-focused")};
        return settings.contains(variableName)&&(valueTemplate==QLatin1String("on")||valueTemplate==QLatin1String("off"));
    }
    if(action==QStringLiteral("open-credential-vault"))return variableName.isEmpty()
        &&(valueTemplate.isEmpty()||(valueTemplate.size()<=80&&validName(valueTemplate)
            &&!valueTemplate.contains(QLatin1Char('{'))&&!valueTemplate.contains(QLatin1Char('}'))));
    if(action==QStringLiteral("review-send-text")||action==QStringLiteral("send-text"))
        return !valueTemplate.isEmpty()&&variableName.isEmpty();
    if(action==QStringLiteral("run-command"))
        return !valueTemplate.trimmed().isEmpty()&&valueTemplate.toUtf8().size()<=1024&&variableName.isEmpty();
    if(action==QStringLiteral("run-coprocess")||action==QStringLiteral("run-silent-coprocess")){
        if(valueTemplate.trimmed().isEmpty()||valueTemplate.toUtf8().size()>1024||!variableName.isEmpty())return false;
        const auto arguments=QProcess::splitCommand(valueTemplate);
        if(arguments.isEmpty()||arguments.size()>32||arguments.constFirst().isEmpty())return false;
        auto sample=valueTemplate;
        static const QRegularExpression captureToken(QStringLiteral(R"(\{[0-9]\})"));
        if(captureToken.match(arguments.constFirst()).hasMatch())return false;
        sample.replace(captureToken,QStringLiteral("capture"));
        return !sample.contains(QLatin1Char('{'))&&!sample.contains(QLatin1Char('}'));
    }
    if(action==QStringLiteral("inject-data"))
        return !valueTemplate.isEmpty()&&variableName.isEmpty()
            &&expandOutputWatchInjectedData(valueTemplate, {}).has_value();
    if(action==QStringLiteral("enter-tab-group")){
        if(valueTemplate.isEmpty()||!variableName.isEmpty())return false;
        auto sample=valueTemplate;
        static const QRegularExpression captureToken(QStringLiteral(R"(\{[0-9]\})"));
        sample.replace(captureToken,QStringLiteral("capture"));
        return !sample.contains(QLatin1Char('{'))&&!sample.contains(QLatin1Char('}'))
            &&sample.size()<=48&&validName(sample);
    }
    if(action==QStringLiteral("exit-tab-group"))return valueTemplate.isEmpty()&&variableName.isEmpty();
    if(action==QStringLiteral("enter-workgroup")){
        if(valueTemplate.isEmpty()||!variableName.isEmpty())return false;
        auto sample=valueTemplate;
        static const QRegularExpression captureToken(QStringLiteral(R"(\{[0-9]\})"));
        sample.replace(captureToken,QStringLiteral("capture"));
        return !sample.contains(QLatin1Char('{'))&&!sample.contains(QLatin1Char('}'))
            &&sample.size()<=100&&validName(sample);
    }
    if(action==QStringLiteral("exit-workgroup")||action==QStringLiteral("exit-workgroup-leader"))
        return valueTemplate.isEmpty()&&variableName.isEmpty();
    if(action==QStringLiteral("set-title")||action==QStringLiteral("set-status"))
        return !valueTemplate.isEmpty()&&variableName.isEmpty();
    if(action==QStringLiteral("capture-output"))return valueTemplate.isEmpty()&&variableName.isEmpty();
    if(action!=QStringLiteral("set-variable")||variableName.size()>64)return false;
    static const QRegularExpression namePattern(QStringLiteral(R"(^[A-Za-z_][A-Za-z0-9_.-]{0,63}$)"));
    return namePattern.match(variableName).hasMatch();
}
bool validWatchEvent(const QString &eventType,const QString &eventFilter)
{
    static const QSet<QString> eventTypes{
        QStringLiteral("activity-after-idle"),QStringLiteral("bell"),QStringLiteral("command-finished"),QStringLiteral("command-failed"),
        QStringLiteral("directory-changed"),QStringLiteral("foreground-job-started"),
        QStringLiteral("foreground-job-ended"),QStringLiteral("host-changed"),QStringLiteral("long-running-command"),
        QStringLiteral("notification-posted"),QStringLiteral("progress-changed"),QStringLiteral("prompt-detected"),
        QStringLiteral("custom-escape-sequence"),
        QStringLiteral("custom-control-string"),
        QStringLiteral("session-ended"),QStringLiteral("silence"),QStringLiteral("user-changed"),QStringLiteral("variable-changed")};
    if(!eventTypes.contains(eventType))return false;
    if(eventType==QStringLiteral("activity-after-idle")||eventType==QStringLiteral("silence")){
        if(eventFilter.isEmpty())return true;
        bool valid=false;
        const int seconds=eventFilter.toInt(&valid);
        return valid&&seconds>=1&&seconds<=3600;
    }
    if(eventType==QStringLiteral("long-running-command")){
        if(eventFilter.isEmpty())return true;
        const auto separator=eventFilter.indexOf(QLatin1Char(';'));
        const auto thresholdText=separator<0?eventFilter:eventFilter.left(separator);
        const auto commandPattern=separator<0?QString{}:eventFilter.mid(separator+1);
        bool valid=false;
        const int seconds=thresholdText.toInt(&valid);
        return valid&&seconds>=1&&seconds<=3600
            &&(commandPattern.isEmpty()||validWatchPattern(commandPattern));
    }
    if(eventType==QStringLiteral("command-finished")||eventType==QStringLiteral("command-failed")){
        if(eventFilter.isEmpty()||eventFilter==QLatin1String("failure")||eventFilter==QLatin1String("unknown"))return true;
        if(eventFilter==QLatin1String("success"))return eventType==QLatin1String("command-finished");
        if(eventFilter.startsWith(QLatin1String("exit:"))){
            const auto codeText=eventFilter.mid(QStringLiteral("exit:").size());
            static const QRegularExpression codePattern(QStringLiteral(R"(\A[0-9]{1,3}\z)"));
            if(!codePattern.match(codeText).hasMatch())return false;
            bool valid=false;
            const int code=codeText.toInt(&valid);
            return valid&&code<=255&&(eventType!=QLatin1String("command-failed")||code>0);
        }
        return validWatchPattern(eventFilter);
    }
    if(eventType==QStringLiteral("variable-changed")){
        const auto prefix=QStringLiteral("variable:");
        if(!eventFilter.startsWith(prefix))return eventFilter.isEmpty()||validWatchPattern(eventFilter);
        const auto marker=QStringLiteral(";value:");
        const auto separator=eventFilter.indexOf(marker,prefix.size());
        if(separator<0)return false;
        const auto namePattern=eventFilter.mid(prefix.size(),separator-prefix.size());
        const auto valuePattern=eventFilter.mid(separator+marker.size());
        return eventFilter.size()<=512&&validWatchPattern(namePattern)
            &&(valuePattern.isEmpty()||validWatchPattern(valuePattern));
    }
    if(eventType==QStringLiteral("bell")||eventType==QStringLiteral("prompt-detected")||eventType==QStringLiteral("session-ended"))
        return eventFilter.isEmpty();
    return eventFilter.isEmpty()||validWatchPattern(eventFilter);
}
bool saveComposedWatchRecipe(const QString &name,const QStringList &phrases,const QString &mode,bool repeat,const QString &revision)
{
    return saveComposedWatchRecipe(name,phrases,mode,repeat,QStringLiteral("notify"),{}, {},false,revision);
}

bool saveComposedWatchRecipe(const QString &name,const QStringList &phrases,const QString &mode,bool repeat,
    const QString &action,const QString &valueTemplate,const QString &variableName,bool stopProcessing,const QString &revision)
{
    if(!validWatchConditions(phrases,mode)||action==QStringLiteral("capture-output")
       ||action==QStringLiteral("make-hyperlink")||action==QStringLiteral("annotate")||action==QStringLiteral("change-style")
       ||action==QStringLiteral("fold-to-named-mark")
       ||action==QStringLiteral("report-directory")||action==QStringLiteral("report-user-host")
       ||action==QStringLiteral("report-prompt")
       ||action==QStringLiteral("open-credential-vault")
       ||action==QStringLiteral("highlight-text")||action==QStringLiteral("highlight-line"))return false;
    if(!validWatchAction(action,valueTemplate,variableName))return false;
    const QJsonObject actionObject{{QStringLiteral("type"),action},{QStringLiteral("valueTemplate"),valueTemplate},
        {QStringLiteral("variableName"),variableName},{QStringLiteral("stopProcessing"),stopProcessing}};
    QJsonObject recipe{{QStringLiteral("phrase"),phrases.first()},{QStringLiteral("repeat"),repeat},
        {QStringLiteral("action"),actionObject}};
    if(phrases.size()>1){
        recipe.insert(QStringLiteral("terms"),QJsonArray::fromStringList(phrases));
        recipe.insert(QStringLiteral("mode"),mode);
    }
    return saveRecipe(Kind::OutputWatchRecipes,name,recipe,revision);
}

bool saveOutputWatchRecipe(const QString &name, const QString &phrase, bool repeat, const QString &revision)
{
    return saveRecipe(Kind::OutputWatchRecipes, name,
        {{QStringLiteral("phrase"), phrase}, {QStringLiteral("repeat"), repeat}}, revision);
}

bool saveRegexWatchRecipe(const QString &name,const QString &pattern,bool repeat,const QString &revision)
{
    return saveRegexWatchRecipe(name,pattern,repeat,QStringLiteral("notify"),{}, {},false,revision);
}

bool saveRegexWatchRecipe(const QString &name,const QString &pattern,bool repeat,const QString &action,
    const QString &valueTemplate,const QString &variableName,bool stopProcessing,const QString &revision,
    bool instant,const QString &jobFilter)
{
    if(!validWatchPattern(pattern)||!validWatchAction(action,valueTemplate,variableName)||!validWatchJobFilter(jobFilter)
       ||(action==QLatin1String("report-prompt")&&!instant))return false;
    const QJsonObject actionObject{{QStringLiteral("type"),action},{QStringLiteral("valueTemplate"),valueTemplate},
        {QStringLiteral("variableName"),variableName},{QStringLiteral("stopProcessing"),stopProcessing}};
    QJsonObject recipe{{QStringLiteral("matchType"),QStringLiteral("regex")},
        {QStringLiteral("phrase"),pattern},{QStringLiteral("repeat"),repeat},{QStringLiteral("action"),actionObject}};
    if (instant) recipe.insert(QStringLiteral("instant"), true);
    if (!jobFilter.isEmpty()) recipe.insert(QStringLiteral("jobFilter"), jobFilter);
    return saveRecipe(Kind::OutputWatchRecipes,name,recipe,revision);
}

bool saveEventWatchRecipe(const QString &name,const QString &eventType,const QString &eventFilter,bool repeat,
    const QString &action,const QString &valueTemplate,const QString &variableName,bool stopProcessing,const QString &revision)
{
    if(!validWatchEvent(eventType,eventFilter)||!validWatchAction(action,valueTemplate,variableName)
       ||action==QStringLiteral("highlight-text")||action==QStringLiteral("highlight-line")
       ||action==QStringLiteral("fold-to-named-mark")
       ||action==QStringLiteral("make-hyperlink")||action==QStringLiteral("annotate")||action==QStringLiteral("change-style")
       ||action==QStringLiteral("report-directory")||action==QStringLiteral("report-user-host")
       ||action==QStringLiteral("report-prompt")
       ||action==QStringLiteral("open-credential-vault")
       ||(eventType==QStringLiteral("session-ended")&&action!=QStringLiteral("notify")
          &&action!=QStringLiteral("show-alert")))return false;
    const QJsonObject actionObject{{QStringLiteral("type"),action},{QStringLiteral("valueTemplate"),valueTemplate},
        {QStringLiteral("variableName"),variableName},{QStringLiteral("stopProcessing"),stopProcessing}};
    return saveRecipe(Kind::OutputWatchRecipes,name,{{QStringLiteral("matchType"),QStringLiteral("event")},
        {QStringLiteral("eventType"),eventType},{QStringLiteral("eventFilter"),eventFilter},{QStringLiteral("repeat"),repeat},
        {QStringLiteral("action"),actionObject}},revision);
}

bool removeOutputWatchRecipe(const QString &name, const QString &revision)
{
    return removeRecipe(Kind::OutputWatchRecipes, name, revision);
}

QStringList serialCommand(const QString &device, int baud, int dataBits, int stopBits, const QString &parity, const QString &flow)
{
    const auto path = serialTarget(device);
    if (path.isEmpty() || !serialFramingValid(baud, dataBits, stopBits, parity, flow)) return {};
#ifdef Q_OS_WIN
    const auto flowControl=flow==QLatin1String("h")?QStringLiteral("R"):flow.toUpper();
    const auto config=QStringList{QString::number(baud),QString::number(dataBits),parity,QString::number(stopBits),flowControl}.join(QLatin1Char(','));
    return {QStringLiteral("plink"),QStringLiteral("-serial"),path,QStringLiteral("-sercfg"),config};
#else
    if(!QFileInfo(path).isReadable()||!QFileInfo(path).isWritable())return {};
    return {QStringLiteral("picocom"), QStringLiteral("--baud"), QString::number(baud),
        QStringLiteral("--databits"), QString::number(dataBits), QStringLiteral("--stopbits"), QString::number(stopBits),
        QStringLiteral("--parity"), parity, QStringLiteral("--flow"), flow, path};
#endif
}

QVariantList terminalAdvice(const QString &reviewedText,const QString &shell)
{
    // Deliberately deterministic, bounded and local. No text is interpolated
    // into a command, persisted, sent to a provider, or automatically pasted.
    if(reviewedText.isEmpty()||reviewedText.size()>8192||!validText(reviewedText)
        ||(shell!=QLatin1String("posix")&&shell!=QLatin1String("powershell")&&shell!=QLatin1String("unknown")))return {};
    const auto text=reviewedText.toCaseFolded();
    QVariantList rows;
    auto contains=[&](const QStringList &patterns){return std::any_of(patterns.cbegin(),patterns.cend(),[&](const auto &p){return text.contains(p);});};
    auto add=[&](const QString &id,const QStringList &patterns,const QString &title,const QString &detail,const QString &posix={},const QString &powershell={}){
        if(rows.size()>=8||!contains(patterns))return;
        const auto draft=shell==QLatin1String("posix")?posix:shell==QLatin1String("powershell")?powershell:QString{};
        rows.append(QVariantMap{{QStringLiteral("id"),id},{QStringLiteral("title"),title},{QStringLiteral("detail"),detail},{QStringLiteral("draft"),draft}});
    };
    add(QStringLiteral("ssh-host-key"),{QStringLiteral("remote host identification has changed"),QStringLiteral("host key verification failed")},
        i18n("SSH host identity"),i18n("The saved or expected host key may differ. Verify the server fingerprint through a trusted independent channel before accepting it. Do not remove the saved key or disable host checking just to connect."));
    add(QStringLiteral("ssh-key"),{QStringLiteral("permission denied (publickey"),QStringLiteral("no supported authentication methods available")},
        i18n("SSH authentication"),i18n("Check the intended user and host, public-key authorization and the configured key agent. Listing loaded public fingerprints does not disclose the private key."),
        QStringLiteral("ssh-add -l"),QStringLiteral("ssh-add -l"));
    add(QStringLiteral("disk"),{QStringLiteral("no space left on device"),QStringLiteral("disk quota exceeded"),QStringLiteral("not enough space on the disk")},
        i18n("Filesystem capacity or quota"),i18n("Check free space and the filesystem or account quota. A filesystem can also run out of inodes. Inspect before deleting any files."),
        QStringLiteral("df -h"),QStringLiteral("Get-PSDrive -PSProvider FileSystem"));
    add(QStringLiteral("git-nonfastforward"),{QStringLiteral("non-fast-forward"),QStringLiteral("failed to push some refs")},
        i18n("Git push rejected"),i18n("Inspect the current branch and its tracking state; remote changes or policy may have prevented the push. Avoid a force push until you understand the divergence."),
        QStringLiteral("git status --short --branch"),QStringLiteral("git status --short --branch"));
    add(QStringLiteral("git-context"),{QStringLiteral("not a git repository"),QStringLiteral("detected dubious ownership")},
        i18n("Git working directory or ownership"),i18n("Verify the current directory, repository worktree and owner. Do not blanket-disable Git's ownership check."),
        QStringLiteral("pwd"),QStringLiteral("Get-Location"));
    add(QStringLiteral("command-not-found"),{QStringLiteral("command not found"),QStringLiteral("not recognized as the name of a cmdlet"),QStringLiteral("is not recognized as an internal or external command")},
        i18n("Command or PATH resolution"),i18n("Check the command spelling, the current shell and whether it is installed and on PATH. Choose the actual command rather than copying it from untrusted output."),
        QStringLiteral("command -v {{command:arg}}"),QStringLiteral("Get-Command"));
    add(QStringLiteral("connection"),{QStringLiteral("connection refused"),QStringLiteral("could not resolve hostname"),QStringLiteral("temporary failure in name resolution")},
        i18n("Connection or name resolution"),i18n("Confirm the reviewed destination, DNS or local configuration, service state and required network route. A refused TCP connection is not the same as a failed login."));
    add(QStringLiteral("tls"),{QStringLiteral("certificate verify failed"),QStringLiteral("certificate verification failed"),QStringLiteral("certificate has expired"),QStringLiteral("unable to get local issuer certificate")},
        i18n("Certificate trust or validity"),i18n("Check your system clock and the expected trusted certificate chain. Do not bypass TLS verification to work around this error."),
        QStringLiteral("date"),QStringLiteral("Get-Date"));
    add(QStringLiteral("container"),{QStringLiteral("cannot connect to the docker daemon"),QStringLiteral("is the docker daemon running"),QStringLiteral("cannot connect to podman")},
        i18n("Container runtime connection"),i18n("Check the intended container runtime, context/connection and daemon or machine status. Do not broaden access to the runtime socket."),
        {},{});
    add(QStringLiteral("kubernetes"),{QStringLiteral("crashloopbackoff"),QStringLiteral("imagepullbackoff"),QStringLiteral("errimagepull")},
        i18n("Kubernetes pod state"),i18n("Verify the intended Kubernetes context and namespace, then inspect the exact pod, its container events and bounded logs. Do not delete workloads or restart them automatically."),
        QStringLiteral("kubectl config current-context"),QStringLiteral("kubectl config current-context"));
    add(QStringLiteral("wsl"),{QStringLiteral("wslregisterdistribution failed"),QStringLiteral("wsl/service/")},
        i18n("WSL distribution or service"),i18n("Inspect registered distributions and their state. A registration or service error can have several causes; do not unregister a distribution as a diagnostic step."),
        {},QStringLiteral("wsl.exe --list --verbose"));
    if(!contains({QStringLiteral("permission denied (publickey"),QStringLiteral("no supported authentication methods available")}))
        add(QStringLiteral("permissions"),{QStringLiteral("permission denied"),QStringLiteral("access is denied")},
            i18n("Permissions or policy"),i18n("Inspect the current identity and the intended resource's permissions. Avoid granting global write access or automatically elevating the command."),
            QStringLiteral("id"),QStringLiteral("whoami"));
    return rows;
}

QStringList telnetCommand(const QString &host, int port, bool confirmed)
{
    if (!confirmed || !validDestination(host) || host.contains(QLatin1Char('@')) || port < 1 || port > 65535) return {};
    // No credential or automatic login option. The legacy client owns the protocol.
    return {QStringLiteral("telnet"), host, QString::number(port)};
}

QVariantList parseMuxSessions(const QByteArray &bytes)
{
    if (bytes.size() > 65536) return {};
    QVariantList sessions;
    QSet<QString> seen;
    for (const auto &line : bytes.split('\n')) {
        const auto columns = line.split(line.contains('|')?'|':'\t');
        if (columns.size() != 3) continue;
        const auto name = QString::fromUtf8(columns.at(0));
        bool windowsOk = false;
        bool attachedOk = false;
        const int windows = columns.at(1).toInt(&windowsOk);
        const int attached = columns.at(2).toInt(&attachedOk);
        if (muxCommand(name, false).isEmpty() || !windowsOk || !attachedOk || windows < 0 || attached < 0 || seen.contains(name)) continue;
        seen.insert(name);
        sessions.append(QVariantMap{{QStringLiteral("name"), name}, {QStringLiteral("label"), name},
                                    {QStringLiteral("windows"), windows}, {QStringLiteral("attached"), attached}});
        if (sessions.size() >= 256) break;
    }
    return sessions;
}

namespace
{
QStringList configTokens(const QString &text)
{
    QStringList tokens;
    QString token;
    bool quoted = false;
    bool escaped = false;
    for (const QChar c : text) {
        if (escaped) {
            token.append(c);
            escaped = false;
        } else if (c == QLatin1Char('\\')) {
            escaped = true;
        } else if (c == QLatin1Char('"')) {
            quoted = !quoted;
        } else if (!quoted && c == QLatin1Char('#')) {
            break;
        } else if (!quoted && c.isSpace()) {
            if (!token.isEmpty()) tokens.append(token);
            token.clear();
        } else {
            token.append(c);
        }
    }
    if (quoted || escaped) return {};
    if (!token.isEmpty()) tokens.append(token);
    return tokens;
}

QStringList staticIncludes(QString pattern, const QString &base)
{
    // Index static paths and globs only. Never expand environment or %-tokens,
    // resolve other users' home directories, or evaluate conditional execution.
    if (pattern.isEmpty() || pattern.size() > 4096 || !validText(pattern)
        || pattern.contains(QLatin1Char('$')) || pattern.contains(QLatin1Char('%'))) return {};
    if (pattern.startsWith(QStringLiteral("~/"))) {
        pattern = QDir::home().filePath(pattern.mid(2));
    } else if (pattern.startsWith(QLatin1Char('~'))) {
        return {};
    } else if (!QDir::isAbsolutePath(pattern)) {
        pattern = QDir(base).filePath(pattern);
    }
    pattern = QDir::cleanPath(pattern);
    if (!pattern.startsWith(QLatin1Char('/'))) return {};
    const auto components = pattern.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    if (components.size() > 32) return {};
    QStringList candidates{QStringLiteral("/")};
    for (const auto &component : components) {
        QStringList next;
        const bool wildcard = component.contains(QLatin1Char('*')) || component.contains(QLatin1Char('?')) || component.contains(QLatin1Char('['));
        for (const auto &candidate : candidates) {
            if (!wildcard) {
                next.append(QDir(candidate).filePath(component));
            } else {
                QDirIterator it(candidate, {component}, QDir::Dirs | QDir::Files | QDir::NoDotAndDotDot, QDirIterator::NoIteratorFlags);
                while (it.hasNext() && next.size() < 128) next.append(it.next());
            }
            if (next.size() >= 128) break;
        }
        std::ranges::sort(next);
        candidates = next;
        if (candidates.isEmpty()) break;
    }
    return candidates;
}

struct AliasIndex {
    QStringList aliases;
    QSet<QString> visited;
    qsizetype totalBytes{};
    int includePatterns{};

    void scan(const QString &filename, const QString &base, int depth)
    {
        if (depth > 8 || visited.size() >= 32 || totalBytes >= MaxBytes || aliases.size() >= MaxEntries) return;
        const QFileInfo info(filename);
        const QString path = info.canonicalFilePath();
        if (path.isEmpty() || visited.contains(path) || !QFileInfo(path).isFile()) return;
        visited.insert(path);
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly) || file.size() > MaxBytes - totalBytes) return;
        const auto bytes = file.read(MaxBytes - totalBytes + 1);
        if (bytes.size() > MaxBytes - totalBytes || file.error() != QFileDevice::NoError) return;
        totalBytes += bytes.size();
        static const QRegularExpression linePattern(QStringLiteral(R"(^\s*(Host|Include)(?:\s*=\s*|\s+)(.*)$)"), QRegularExpression::CaseInsensitiveOption);
        for (const auto &line : QString::fromUtf8(bytes).split(QLatin1Char('\n'))) {
            if (aliases.size() >= MaxEntries) return;
            const auto match = linePattern.match(line);
            if (!match.hasMatch()) continue;
            const auto tokens = configTokens(match.captured(2).trimmed());
            if (match.captured(1).compare(QLatin1String("Host"), Qt::CaseInsensitive) == 0) {
                for (const auto &token : tokens) {
                    if (validDestination(token) && !token.contains(QLatin1Char('@')) && !aliases.contains(token, Qt::CaseInsensitive)) {
                        aliases.append(token);
                        if (aliases.size() >= MaxEntries) return;
                    }
                }
            } else {
                for (const auto &token : tokens) {
                    if (visited.size() >= 32 || includePatterns++ >= 64) break;
                    for (const auto &included : staticIncludes(token, base)) scan(included, base, depth + 1);
                }
            }
        }
    }
};
}

QStringList sshAliasesFrom(const QString &file, const QString &baseDirectory)
{
    AliasIndex index;
    index.scan(file, baseDirectory, 0);
    std::ranges::sort(index.aliases);
    return index.aliases;
}

QStringList sshAliases()
{
    // A literal alias index, not an interpreter of effective SSH routes.
    // Conditional Host/Match includes may contribute names, but no Match exec,
    // ProxyCommand, environment expansion or SSH connections run during discovery.
    const QString base = QDir::home().filePath(QStringLiteral(".ssh"));
    return sshAliasesFrom(QDir(base).filePath(QStringLiteral("config")), base);
}
}
