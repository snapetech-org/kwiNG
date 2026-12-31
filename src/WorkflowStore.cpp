// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "WorkflowStore.h"

#include <QDir>
#include <QDirIterator>
#include <QCryptographicHash>
#include <QLockFile>
#include <QSet>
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
#include <QStandardPaths>
#include <QTemporaryFile>
#include <algorithm>
#include <optional>
#if defined(Q_OS_LINUX) || defined(Q_OS_MACOS)
#include <sys/stat.h>
#endif
#ifdef Q_OS_WIN
#include <QSettings>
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
    case Kind::TunnelRecipes: filename = QStringLiteral("tunnel-recipes-v1.json"); break;
    }
    return directory.isEmpty() ? QString{} : QDir(directory).filePath(filename);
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

std::optional<QJsonObject> tunnelRecipe(const QString &value)
{
    if (value.size() > 4096) return std::nullopt;
    const auto document = QJsonDocument::fromJson(value.toUtf8());
    if (!document.isObject()) return std::nullopt;
    const auto object = document.object();
    const auto type = object.value(QStringLiteral("type")).toString();
    const auto destination = object.value(QStringLiteral("destination")).toString();
    const auto listenPort = object.value(QStringLiteral("listenPort")).toInt(-1);
    const auto target = object.value(QStringLiteral("target")).toString();
    const auto targetPort = object.value(QStringLiteral("targetPort")).toInt(-1);
    const bool sourcePath = object.contains(QStringLiteral("sourcePath"));
    const bool sourceRevision = object.contains(QStringLiteral("sourceRevision"));
    if ((object.size() != 6 && object.size() != 8) || sourcePath != sourceRevision
        || !object.value(QStringLiteral("type")).isString()
        || !object.value(QStringLiteral("destination")).isString()
        || !object.value(QStringLiteral("listenPort")).isDouble()
        || !object.value(QStringLiteral("target")).isString()
        || !object.value(QStringLiteral("targetPort")).isDouble()
        || !object.value(QStringLiteral("reconnect")).isBool()
        || (type != QLatin1String("local") && type != QLatin1String("socks") && type != QLatin1String("reverse"))
        || !validDestination(destination) || listenPort < 1 || listenPort > 65535) return std::nullopt;
    if (type == QLatin1String("socks")) {
        if (!target.isEmpty() || targetPort != 0) return std::nullopt;
    } else if (!validDestination(target) || target.contains(QLatin1Char('@')) || targetPort < 1 || targetPort > 65535) {
        return std::nullopt;
    }
    if (sourcePath) {
        static const QRegularExpression revisionPattern(QStringLiteral("\\A[a-f0-9]{64}\\z"));
        if (!object.value(QStringLiteral("sourcePath")).isString()
            || !QDir::isAbsolutePath(object.value(QStringLiteral("sourcePath")).toString())
            || object.value(QStringLiteral("sourcePath")).toString().size() > 4096
            || !object.value(QStringLiteral("sourceRevision")).isString()
            || !revisionPattern.match(object.value(QStringLiteral("sourceRevision")).toString()).hasMatch()) return std::nullopt;
    }
    return object;
}

QJsonObject portableEntries(Kind kind, const QJsonObject &records)
{
    if (kind != Kind::TunnelRecipes) return records;
    QJsonObject result = records;
    for (auto it = result.begin(); it != result.end(); ++it) {
        const auto recipe = QJsonDocument::fromJson(it.value().toString().toUtf8()).object();
        auto portable = recipe;
        portable.remove(QStringLiteral("sourcePath"));
        portable.remove(QStringLiteral("sourceRevision"));
        it.value() = QString::fromUtf8(QJsonDocument(portable).toJson(QJsonDocument::Compact));
    }
    return result;
}

std::optional<QJsonObject> watchRecipe(const QString &value)
{
    if (value.size() > 8192) return std::nullopt;
    const auto doc = QJsonDocument::fromJson(value.toUtf8());
    if (!doc.isObject()) return std::nullopt;
    const auto object = doc.object();
    if (!object.value(QStringLiteral("repeat")).isBool())return std::nullopt;
    const bool hasJobFilter=object.contains(QStringLiteral("jobFilter"));
    if(hasJobFilter&&(!object.value(QStringLiteral("jobFilter")).isString()
       ||!validWatchJobFilter(object.value(QStringLiteral("jobFilter")).toString())))return std::nullopt;
    const bool hasNotificationTemplate=object.contains(QStringLiteral("notificationTemplate"));
    if(hasNotificationTemplate&&(!object.value(QStringLiteral("notificationTemplate")).isString()
       ||!validWatchNotificationTemplate(object.value(QStringLiteral("notificationTemplate")).toString())))return std::nullopt;
    const bool hasMarkOnMatch=object.contains(QStringLiteral("markOnMatch"));
    if(hasMarkOnMatch&&!object.value(QStringLiteral("markOnMatch")).isBool())return std::nullopt;
    const bool hasCaptureOutput=object.contains(QStringLiteral("captureOutput"));
    if(hasCaptureOutput&&!object.value(QStringLiteral("captureOutput")).isBool())return std::nullopt;
    const bool hasSendTextTemplate=object.contains(QStringLiteral("sendTextTemplate"));
    if(hasSendTextTemplate&&(!object.value(QStringLiteral("sendTextTemplate")).isString()
       ||!validWatchSendTextTemplate(object.value(QStringLiteral("sendTextTemplate")).toString())))return std::nullopt;
    const bool hasTitleTemplate=object.contains(QStringLiteral("titleTemplate"));
    if(hasTitleTemplate&&(!object.value(QStringLiteral("titleTemplate")).isString()
       ||!validWatchTitleTemplate(object.value(QStringLiteral("titleTemplate")).toString())))return std::nullopt;
    const bool hasStatusTemplate=object.contains(QStringLiteral("statusTemplate"));
    if(hasStatusTemplate&&(!object.value(QStringLiteral("statusTemplate")).isString()
       ||!validWatchTitleTemplate(object.value(QStringLiteral("statusTemplate")).toString())))return std::nullopt;
    const bool hasStatusIndicatorColor=object.contains(QStringLiteral("statusIndicatorColor"));
    if(hasStatusIndicatorColor&&(!object.value(QStringLiteral("statusIndicatorColor")).isString()
       ||object.value(QStringLiteral("statusIndicatorColor")).toString().isEmpty()
       ||!validWatchStatusColor(object.value(QStringLiteral("statusIndicatorColor")).toString())||!hasStatusTemplate))return std::nullopt;
    const bool hasStatusTextColor=object.contains(QStringLiteral("statusTextColor"));
    if(hasStatusTextColor&&(!object.value(QStringLiteral("statusTextColor")).isString()
       ||object.value(QStringLiteral("statusTextColor")).toString().isEmpty()
       ||!validWatchStatusColor(object.value(QStringLiteral("statusTextColor")).toString())||!hasStatusTemplate))return std::nullopt;
    const bool hasStopProcessing=object.contains(QStringLiteral("stopProcessing"));
    if(hasStopProcessing&&!object.value(QStringLiteral("stopProcessing")).isBool())return std::nullopt;
    const bool hasUserVariableName=object.contains(QStringLiteral("userVariableName"));
    const bool hasUserVariableTemplate=object.contains(QStringLiteral("userVariableTemplate"));
    if(hasUserVariableName!=hasUserVariableTemplate
       ||(hasUserVariableName&&(!object.value(QStringLiteral("userVariableName")).isString()
           ||!validWatchUserVariableName(object.value(QStringLiteral("userVariableName")).toString())
           ||!object.value(QStringLiteral("userVariableTemplate")).isString()
           ||!validWatchSendTextTemplate(object.value(QStringLiteral("userVariableTemplate")).toString()))))return std::nullopt;
    const bool hasHighlightMode=object.contains(QStringLiteral("highlightMode"));
    if(hasHighlightMode&&(!object.value(QStringLiteral("highlightMode")).isString()
       ||!validWatchHighlightMode(object.value(QStringLiteral("highlightMode")).toString())
       ||object.value(QStringLiteral("highlightMode")).toString().isEmpty()))return std::nullopt;
    const bool hasHighlightForegroundColor=object.contains(QStringLiteral("highlightForegroundColor"));
    if(hasHighlightForegroundColor&&(!object.value(QStringLiteral("highlightForegroundColor")).isString()
       ||!validWatchHighlightColor(object.value(QStringLiteral("highlightForegroundColor")).toString())
       ||object.value(QStringLiteral("highlightForegroundColor")).toString().isEmpty()||!hasHighlightMode))return std::nullopt;
    const bool hasHighlightBackgroundColor=object.contains(QStringLiteral("highlightBackgroundColor"));
    if(hasHighlightBackgroundColor&&(!object.value(QStringLiteral("highlightBackgroundColor")).isString()
       ||!validWatchHighlightColor(object.value(QStringLiteral("highlightBackgroundColor")).toString())
       ||object.value(QStringLiteral("highlightBackgroundColor")).toString().isEmpty()||!hasHighlightMode))return std::nullopt;
    if(object.contains(QStringLiteral("matchType"))){
        if(!object.value(QStringLiteral("matchType")).isString())return std::nullopt;
        const auto type=object.value(QStringLiteral("matchType")).toString();
        if(type==QStringLiteral("regex")){
            const bool hasInstant=object.contains(QStringLiteral("instant"));
            if(hasNotificationTemplate
               ||object.size()!=3+int(hasInstant)+int(hasJobFilter)+int(hasCaptureOutput)+int(hasMarkOnMatch)
                    +int(hasSendTextTemplate)+int(hasTitleTemplate)+int(hasStatusTemplate)
                    +int(hasStatusIndicatorColor)+int(hasStatusTextColor)+int(hasStopProcessing)
                    +int(hasUserVariableName)+int(hasUserVariableTemplate)+int(hasHighlightMode)
                    +int(hasHighlightForegroundColor)+int(hasHighlightBackgroundColor)
               ||(hasInstant&&!object.value(QStringLiteral("instant")).isBool())
               ||!object.value(QStringLiteral("phrase")).isString()||!validWatchPattern(object.value(QStringLiteral("phrase")).toString()))return std::nullopt;
            return object;
        }
        if(type==QStringLiteral("event")&&!hasCaptureOutput&&!hasHighlightMode&&!hasHighlightForegroundColor&&!hasHighlightBackgroundColor
            &&object.size()==4+int(hasJobFilter)+int(hasNotificationTemplate)+int(hasMarkOnMatch)+int(hasSendTextTemplate)
                +int(hasTitleTemplate)+int(hasStatusTemplate)+int(hasStatusIndicatorColor)+int(hasStatusTextColor)
                +int(hasStopProcessing)+int(hasUserVariableName)+int(hasUserVariableTemplate)
           &&object.value(QStringLiteral("eventType")).isString()&&object.value(QStringLiteral("filter")).isString()
           &&validEventWatch(object.value(QStringLiteral("eventType")).toString(),object.value(QStringLiteral("filter")).toString()))return object;
        return std::nullopt;
    }
    if(hasNotificationTemplate||hasMarkOnMatch||hasCaptureOutput||hasSendTextTemplate||hasHighlightMode
       ||hasHighlightForegroundColor||hasHighlightBackgroundColor||hasTitleTemplate||hasStatusTemplate
       ||hasStatusIndicatorColor||hasStatusTextColor||hasStopProcessing||hasUserVariableName
       ||hasUserVariableTemplate)return std::nullopt;
    if(!validWatchPhrase(object.value(QStringLiteral("phrase")).toString()))return std::nullopt;
    if(!object.contains(QStringLiteral("terms"))&&object.size()==2+int(hasJobFilter))return object;
    if(object.size()!=4+int(hasJobFilter) || !object.value(QStringLiteral("terms")).isArray())return std::nullopt;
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
bool validValue(Kind kind, const QString &value)
{
    switch (kind) {
    case Kind::Snippets: return validText(value) && !value.trimmed().isEmpty();
    case Kind::Hosts: return validDestination(value);
    case Kind::SerialProfiles: return serialProfile(value).has_value();
    case Kind::OutputWatchRecipes: return watchRecipe(value).has_value();
    case Kind::MacroRecipes: return macroRecipe(value).has_value();
    case Kind::TunnelRecipes: return tunnelRecipe(value).has_value();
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

QJsonObject snippetMetadataValue(const QJsonObject &metadata, const QString &name)
{
    const auto value = metadata.value(name);
    return value.isObject() ? value.toObject()
        : QJsonObject{{QStringLiteral("group"), QString{}}, {QStringLiteral("tags"), QJsonArray{}}};
}

bool validHostGroupPath(const QString &group, bool emptyAllowed)
{
    if (emptyAllowed && group.isEmpty()) return true;
    if (group.size() > 128 || group != group.trimmed() || group.startsWith(QLatin1Char('/'))
        || group.endsWith(QLatin1Char('/')) || group.contains(QLatin1Char('\\'))
        || group.contains(QLatin1Char('\n')) || group.contains(QLatin1Char('\t'))) return false;
    const auto parts = group.split(QLatin1Char('/'), Qt::KeepEmptyParts);
    if (parts.isEmpty() || parts.size() > 8) return false;
    return std::all_of(parts.cbegin(), parts.cend(), [](const QString &part) {
        return validSnippetLabel(part, 48, false) && part != QLatin1String(".") && part != QLatin1String("..");
    });
}

bool validSshFileReference(const QString &value)
{
    if (value.isEmpty()) return true;
    return value.size() <= 4096 && validText(value) && !value.contains(QLatin1Char('\n'))
        && !value.contains(QLatin1Char('\r')) && !value.contains(QLatin1Char('\t'))
        && (QDir::isAbsolutePath(value) || value.startsWith(QStringLiteral("~/")));
}

bool validSshAgentReference(const QString &value)
{
    return value.isEmpty() || value == QLatin1String("none") || value == QLatin1String("SSH_AUTH_SOCK")
        || validSshFileReference(value);
}

bool validHostMetadata(const QJsonObject &metadata, const QJsonObject &records)
{
    if (metadata.size() > MaxEntries) return false;
    for (auto it = metadata.constBegin(); it != metadata.constEnd(); ++it) {
        if (!records.contains(it.key()) || !validName(it.key()) || !it.value().isObject()) return false;
        const auto fields = it.value().toObject();
        const auto tags = fields.value(QStringLiteral("tags")).toArray();
        const auto group = fields.value(QStringLiteral("group"));
        if (fields.size() < 2 || fields.size() > 6 || !group.isString() || !fields.value(QStringLiteral("tags")).isArray()
            || !validHostGroupPath(group.toString(), true) || tags.size() > 8) return false;
        const QSet<QString> allowed{QStringLiteral("group"), QStringLiteral("tags"), QStringLiteral("identityFile"),
                                    QStringLiteral("certificateFile"), QStringLiteral("identityAgent"), QStringLiteral("port")};
        for (auto field = fields.constBegin(); field != fields.constEnd(); ++field) {
            if (!allowed.contains(field.key())) return false;
            if (field.key() == QLatin1String("identityFile") || field.key() == QLatin1String("certificateFile")) {
                if (!field.value().isString() || !validSshFileReference(field.value().toString())) return false;
            } else if (field.key() == QLatin1String("identityAgent")) {
                if (!field.value().isString() || !validSshAgentReference(field.value().toString())) return false;
            } else if (field.key() == QLatin1String("port")) {
                const int port = field.value().toInt(-1);
                if (!field.value().isDouble() || port < 1 || port > 65535 || field.value().toDouble() != port) return false;
            }
        }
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

QJsonObject hostMetadataValue(const QJsonObject &metadata, const QString &name)
{
    const auto value = metadata.value(name);
    const auto fields = value.toObject();
    QJsonObject result{{QStringLiteral("group"), fields.value(QStringLiteral("group")).toString()},
                       {QStringLiteral("tags"), fields.value(QStringLiteral("tags")).toArray()},
                       {QStringLiteral("port"), fields.value(QStringLiteral("port")).toInt()}};
    for (const auto &key : {QStringLiteral("identityFile"), QStringLiteral("certificateFile"), QStringLiteral("identityAgent")}) {
        const auto setting = fields.value(key).toString();
        if (!setting.isEmpty()) result.insert(key, setting);
    }
    return result;
}

QJsonObject portableHostMetadata(const QJsonObject &metadata, bool *localAuthenticationOmitted,
                                 const QStringList &names = {})
{
    QJsonObject result;
    bool omitted = false;
    for (auto it = metadata.constBegin(); it != metadata.constEnd(); ++it) {
        if (!names.isEmpty() && !names.contains(it.key())) continue;
        auto fields = it.value().toObject();
        for (const auto &key : {QStringLiteral("identityFile"), QStringLiteral("certificateFile"), QStringLiteral("identityAgent")}) {
            omitted |= !fields.value(key).toString().isEmpty();
            fields.remove(key);
        }
        result.insert(it.key(), fields);
    }
    if (localAuthenticationOmitted) *localAuthenticationOmitted = omitted;
    return result;
}

QJsonObject hostGroupSubset(const QJsonObject &metadata, const QJsonObject &groups, const QStringList &names)
{
    QJsonObject result;
    for (const auto &name : names) {
        QString prefix;
        const auto group = hostMetadataValue(metadata, name).value(QStringLiteral("group")).toString();
        for (const auto &part : group.split(QLatin1Char('/'), Qt::SkipEmptyParts)) {
            prefix = prefix.isEmpty() ? part : prefix + QLatin1Char('/') + part;
            if (groups.contains(prefix)) result.insert(prefix, groups.value(prefix));
        }
    }
    return result;
}

bool validHostGroups(const QJsonObject &groups)
{
    if (groups.size() > MaxEntries) return false;
    for (auto it = groups.constBegin(); it != groups.constEnd(); ++it) {
        if (!validHostGroupPath(it.key(), false) || !it.value().isObject()) return false;
        const auto fields = it.value().toObject();
        if (fields.size() > 3) return false;
        for (auto field = fields.constBegin(); field != fields.constEnd(); ++field) {
            if (field.key() == QLatin1String("user")) {
                const auto user = field.value().toString();
                if (!field.value().isString() || (!user.isEmpty()
                    && (!validDestination(user) || user.contains(QLatin1Char('@'))))) return false;
            } else if (field.key() == QLatin1String("port")) {
                const int port = field.value().toInt(-1);
                if (!field.value().isDouble() || port < 1 || port > 65535) return false;
            } else if (field.key() == QLatin1String("jumpHost")) {
                const auto jump = field.value().toString();
                if (!field.value().isString() || (!jump.isEmpty() && (!validDestination(jump) || jump.contains(QLatin1Char(':'))))) return false;
            } else return false;
        }
    }
    return true;
}

QJsonObject storeObject(Kind kind, const QString &property)
{
    const QString name = path(kind);
    if (name.isEmpty() || QFileInfo(name).isSymLink() || !QFileInfo(name).isFile()) return {};
    QFile file(name);
    if (!file.open(QIODevice::ReadOnly) || file.size() > MaxBytes) return {};
    const auto doc = QJsonDocument::fromJson(file.read(MaxBytes + 1));
    const auto value = doc.object().value(property);
    return doc.isObject() && doc.object().value(QStringLiteral("version")).toInt() == 1 && value.isObject()
        ? value.toObject() : QJsonObject{};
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

QJsonObject readHostMetadata() { return storeObject(Kind::Hosts, QStringLiteral("hostMetadata")); }
QJsonObject readHostGroups() { return storeObject(Kind::Hosts, QStringLiteral("hostGroups")); }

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
    if (kind == Kind::Hosts) {
        if (doc.object().contains(QStringLiteral("hostMetadata"))) {
            const auto metadata = doc.object().value(QStringLiteral("hostMetadata"));
            if (!metadata.isObject() || !validHostMetadata(metadata.toObject(), records)) return std::nullopt;
        }
        if (doc.object().contains(QStringLiteral("hostGroups"))) {
            const auto groups = doc.object().value(QStringLiteral("hostGroups"));
            if (!groups.isObject() || !validHostGroups(groups.toObject())) return std::nullopt;
        }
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
    case Kind::TunnelRecipes: return QStringLiteral("tunnel-recipes");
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
    for (const auto stored : {Kind::Snippets, Kind::Hosts, Kind::SerialProfiles, Kind::OutputWatchRecipes, Kind::MacroRecipes, Kind::TunnelRecipes}) {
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
    QJsonObject hostGroups;
    bool localAuthenticationOmitted = false;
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
    QJsonObject hostGroups;
    bool localAuthenticationOmitted = false;
    if (doc.object().contains(QStringLiteral("localAuthenticationOmitted"))) {
        const auto omitted = doc.object().value(QStringLiteral("localAuthenticationOmitted"));
        if (kind != Kind::Hosts || !omitted.isBool()) return std::nullopt;
        localAuthenticationOmitted = omitted.toBool();
    }
    if (doc.object().contains(QStringLiteral("hostMetadata"))) {
        const auto value = doc.object().value(QStringLiteral("hostMetadata"));
        if (kind != Kind::Hosts || !value.isObject() || !validHostMetadata(value.toObject(), records)) return std::nullopt;
        hostMetadata = value.toObject();
        for (auto it = hostMetadata.constBegin(); it != hostMetadata.constEnd(); ++it) {
            const auto fields = it.value().toObject();
            if (fields.contains(QStringLiteral("identityFile")) || fields.contains(QStringLiteral("certificateFile"))
                || fields.contains(QStringLiteral("identityAgent"))) return std::nullopt;
        }
    }
    if (doc.object().contains(QStringLiteral("hostGroups"))) {
        const auto value = doc.object().value(QStringLiteral("hostGroups"));
        if (kind != Kind::Hosts || !value.isObject() || !validHostGroups(value.toObject())) return std::nullopt;
        hostGroups = value.toObject();
    }
    return ImportDocument{records, metadata, hostMetadata, hostGroups, localAuthenticationOmitted, bytes};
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

QString importRevision(const ImportDocument &document, Kind kind, const QJsonObject &local,
                       const QJsonObject &metadata, const QJsonObject &groups)
{
    QCryptographicHash hash(QCryptographicHash::Sha256);
    hash.addData(document.bytes);
    hash.addData(QByteArrayView("\0", 1));
    QJsonObject snapshot{{QStringLiteral("entries"), local}};
    if (kind == Kind::Snippets) snapshot.insert(QStringLiteral("snippetMetadata"), metadata);
    if (kind == Kind::Hosts) {
        snapshot.insert(QStringLiteral("hostMetadata"), metadata);
        snapshot.insert(QStringLiteral("hostGroups"), groups);
    }
    hash.addData(QJsonDocument(snapshot).toJson(QJsonDocument::Compact));
    return QString::fromLatin1(hash.result().toHex());
}

bool write(Kind kind, const QJsonObject &records, std::optional<QJsonObject> snippetMetadata = std::nullopt,
           std::optional<QJsonObject> hostMetadata = std::nullopt, std::optional<QJsonObject> hostGroups = std::nullopt)
{
    const auto name = path(kind);
    if (name.isEmpty() || records.size() > MaxEntries || QFileInfo(name).isSymLink()
        || !QDir().mkpath(QFileInfo(name).absolutePath())) {
        return false;
    }
    QJsonObject document{{QStringLiteral("version"), 1}, {QStringLiteral("entries"), records}};
    if (kind == Kind::Snippets) {
        QJsonObject metadata = snippetMetadata.value_or(readSnippetMetadata());
        for (auto it = metadata.begin(); it != metadata.end();) {
            if (!records.contains(it.key())) it = metadata.erase(it);
            else ++it;
        }
        if (!validSnippetMetadata(metadata, records)) return false;
        if (!metadata.isEmpty()) document.insert(QStringLiteral("snippetMetadata"), metadata);
    }
    if (kind == Kind::Hosts) {
        QJsonObject metadata = hostMetadata.value_or(readHostMetadata());
        for (auto it = metadata.begin(); it != metadata.end();) {
            if (!records.contains(it.key())) it = metadata.erase(it);
            else ++it;
        }
        const QJsonObject groups = hostGroups.value_or(readHostGroups());
        if (!validHostMetadata(metadata, records) || !validHostGroups(groups)) return false;
        if (!metadata.isEmpty()) document.insert(QStringLiteral("hostMetadata"), metadata);
        if (!groups.isEmpty()) document.insert(QStringLiteral("hostGroups"), groups);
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

bool validWatchJobFilter(const QString &filter)
{
    return filter.isEmpty()||(validWatchPhrase(filter)&&filter==filter.trimmed());
}

bool validWatchNotificationTemplate(const QString &text)
{
    return text.isEmpty()||(text.size()<=256&&validText(text)
        &&std::none_of(text.cbegin(),text.cend(),[](QChar c){return c.category()==QChar::Other_Control;}));
}

bool validWatchSendTextTemplate(const QString &text)
{
    return text.isEmpty()||(text.size()<=256&&validText(text)
        &&std::none_of(text.cbegin(),text.cend(),[](QChar c){return c.category()==QChar::Other_Control;}));
}

bool validWatchTitleTemplate(const QString &text)
{
    return !text.isEmpty()&&text.size()<=128&&validText(text)
        &&std::none_of(text.cbegin(),text.cend(),[](QChar c){return c.category()==QChar::Other_Control;});
}

bool validWatchStatusColor(const QString &color)
{
    return color.isEmpty()||QRegularExpression(QStringLiteral("^#[0-9A-Fa-f]{6}$")).match(color).hasMatch();
}

bool validWatchUserVariableName(const QString &name)
{
    return !name.isEmpty()&&name.size()<=128
        &&std::all_of(name.cbegin(),name.cend(),[](QChar c){
            return (c.isLetterOrNumber()&&c.unicode()<128)||c==u'.'||c==u'_'||c==u'-';
        });
}

bool validWatchHighlightMode(const QString &mode)
{
    return mode.isEmpty()||mode==QStringLiteral("text")||mode==QStringLiteral("line");
}

bool validWatchHighlightColor(const QString &color)
{
    return color.isEmpty()||QRegularExpression(QStringLiteral("^#[0-9A-Fa-f]{6}$")).match(color).hasMatch();
}

bool validWatchVariableName(const QString &name)
{
    if(name.isEmpty()||name.toUtf8().size()>128)return false;
    return std::all_of(name.cbegin(),name.cend(),[](QChar character){
        const ushort c=character.unicode();
        return (c>='A'&&c<='Z')||(c>='a'&&c<='z')||(c>='0'&&c<='9')
            ||c=='.'||c=='_'||c=='-';
    });
}

bool validWatchPattern(const QString &pattern)
{
    if(pattern.isEmpty()||pattern.toUtf8().size()>256||!validText(pattern)
       ||pattern.contains(QLatin1Char('\n'))||pattern.contains(QLatin1Char('\r'))||pattern.contains(QLatin1Char('\t'))
       ||pattern.contains(QStringLiteral("(*")))return false;
    const QRegularExpression expression(QStringLiteral("(*LIMIT_MATCH=25000)(*LIMIT_DEPTH=64)(?:")+pattern+QLatin1Char(')'));
    return expression.isValid();
}

bool validEventWatch(const QString &eventType,const QString &filter)
{
    if(eventType==QStringLiteral("bell"))return filter.isEmpty();
    if(eventType==QStringLiteral("prompt-detected"))return filter.isEmpty();
    if(eventType==QStringLiteral("command-started"))return filter.isEmpty();
    if(eventType==QStringLiteral("session-ended"))return filter.isEmpty();
    if(eventType==QStringLiteral("long-running-command")){
        bool ok=false;
        const int threshold=filter.toInt(&ok);
        return ok&&threshold>=1&&threshold<=86400&&QString::number(threshold)==filter;
    }
    if(eventType==QStringLiteral("idle")||eventType==QStringLiteral("activity-after-idle")){
        bool ok=false;
        const int threshold=filter.toInt(&ok);
        return ok&&threshold>=1&&threshold<=86400&&QString::number(threshold)==filter;
    }
    if(eventType==QStringLiteral("progress-changed"))
        return filter==QStringLiteral("appeared")||filter==QStringLiteral("disappeared")||filter==QStringLiteral("either");
    if(eventType==QStringLiteral("job-started")||eventType==QStringLiteral("job-ended"))return validWatchPhrase(filter);
    if(eventType==QStringLiteral("variable-changed"))return validWatchVariableName(filter);
    if(eventType==QStringLiteral("host-changed")||eventType==QStringLiteral("user-changed"))return filter.isEmpty()||validWatchPattern(filter);
    if(eventType==QStringLiteral("notification-posted"))return filter.isEmpty()||validWatchPattern(filter);
    if(eventType==QStringLiteral("custom-osc-sequence"))return filter.isEmpty()||validWatchPattern(filter);
    if(eventType==QStringLiteral("custom-escape-sequence"))return filter.isEmpty()||validWatchPattern(filter);
    if(eventType==QStringLiteral("directory-changed"))return filter.isEmpty()||validWatchPattern(filter);
    if(eventType!=QStringLiteral("command-finished"))return false;
    if(filter==QStringLiteral("any")||filter==QStringLiteral("success")||filter==QStringLiteral("failure"))return true;
    bool ok=false;
    const int status=filter.toInt(&ok);
    return ok&&status>=0&&status<=255&&QString::number(status)==filter;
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

QVariantList entries(Kind kind)
{
    const auto records = load(kind);
    const auto metadata = kind == Kind::Snippets ? readSnippetMetadata()
        : kind == Kind::Hosts ? readHostMetadata() : QJsonObject{};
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
            entry.insert(QStringLiteral("group"), fields.value(QStringLiteral("group")).toString());
            entry.insert(QStringLiteral("tags"), fields.value(QStringLiteral("tags")).toArray().toVariantList());
            entry.insert(QStringLiteral("identityFile"), fields.value(QStringLiteral("identityFile")).toString());
            entry.insert(QStringLiteral("certificateFile"), fields.value(QStringLiteral("certificateFile")).toString());
            entry.insert(QStringLiteral("identityAgent"), fields.value(QStringLiteral("identityAgent")).toString());
            entry.insert(QStringLiteral("port"), fields.value(QStringLiteral("port")).toInt());
        }
        result.append(entry);
    }
    return result;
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

bool saveHost(const QString &name, const QString &destination, const QString &group, const QStringList &tags,
              const QString &identityFile, const QString &certificateFile, const QString &identityAgent, int port,
              bool replaceExisting)
{
    if (!validName(name) || !validDestination(destination) || !validHostGroupPath(group, true) || tags.size() > 8
        || !validSshFileReference(identityFile) || !validSshFileReference(certificateFile)
        || !validSshAgentReference(identityAgent) || port < 0 || port > 65535) return false;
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
    if (!records || (!replaceExisting && records->contains(name))) return false;
    records->insert(name, destination);
    auto metadata = readHostMetadata();
    QJsonObject fields{{QStringLiteral("group"), group}, {QStringLiteral("tags"), tagArray}};
    if (!identityFile.isEmpty()) fields.insert(QStringLiteral("identityFile"), identityFile);
    if (!certificateFile.isEmpty()) fields.insert(QStringLiteral("certificateFile"), certificateFile);
    if (!identityAgent.isEmpty()) fields.insert(QStringLiteral("identityAgent"), identityAgent);
    if (port > 0) fields.insert(QStringLiteral("port"), port);
    if (group.isEmpty() && tags.isEmpty() && identityFile.isEmpty() && certificateFile.isEmpty()
        && identityAgent.isEmpty() && port == 0) metadata.remove(name);
    else metadata.insert(name, fields);
    return write(Kind::Hosts, *records, std::nullopt, metadata, readHostGroups());
}

QVariantList hostGroups()
{
    QVariantList result;
    const auto groups = readHostGroups();
    for (auto it = groups.constBegin(); it != groups.constEnd(); ++it)
        result.append(QVariantMap{{QStringLiteral("group"), it.key()}, {QStringLiteral("user"), it.value().toObject().value(QStringLiteral("user")).toString()},
            {QStringLiteral("port"), it.value().toObject().value(QStringLiteral("port")).toInt()},
            {QStringLiteral("jumpHost"), it.value().toObject().value(QStringLiteral("jumpHost")).toString()}});
    return result;
}

QVariantMap hostGroupSettings(const QString &group)
{
    if (!validHostGroupPath(group, true)) return {{QStringLiteral("valid"), false}};
    QVariantMap result{{QStringLiteral("valid"), true}, {QStringLiteral("group"), group},
        {QStringLiteral("user"), QString{}}, {QStringLiteral("port"), 0}, {QStringLiteral("jumpHost"), QString{}},
        {QStringLiteral("userSource"), QString{}}, {QStringLiteral("portSource"), QString{}}, {QStringLiteral("jumpSource"), QString{}}};
    if (group.isEmpty()) return result;
    const auto groups = readHostGroups();
    QStringList prefixes;
    QString prefix;
    for (const auto &part : group.split(QLatin1Char('/'))) {
        prefix = prefix.isEmpty() ? part : prefix + QLatin1Char('/') + part;
        prefixes.append(prefix);
    }
    for (const auto &path : prefixes) {
        const auto fields = groups.value(path).toObject();
        if (fields.contains(QStringLiteral("user"))) {
            result.insert(QStringLiteral("user"), fields.value(QStringLiteral("user")).toString());
            result.insert(QStringLiteral("userSource"), path);
        }
        if (fields.contains(QStringLiteral("port"))) {
            result.insert(QStringLiteral("port"), fields.value(QStringLiteral("port")).toInt());
            result.insert(QStringLiteral("portSource"), path);
        }
        if (fields.contains(QStringLiteral("jumpHost"))) {
            result.insert(QStringLiteral("jumpHost"), fields.value(QStringLiteral("jumpHost")).toString());
            result.insert(QStringLiteral("jumpSource"), path);
        }
    }
    return result;
}

bool saveHostGroup(const QString &group, const QString &user, int port, const QString &jumpHost)
{
    if (!validHostGroupPath(group, false) || port < 0 || port > 65535
        || (!user.isEmpty() && (!validDestination(user) || user.contains(QLatin1Char('@'))))
        || (!jumpHost.isEmpty() && (!validDestination(jumpHost) || jumpHost.contains(QLatin1Char(':'))))) return false;
    const auto lock = lockStore(Kind::Hosts);
    if (!lock) return false;
    const auto records = load(Kind::Hosts);
    if (!records) return false;
    auto groups = readHostGroups();
    QJsonObject fields;
    if (!user.isEmpty()) fields.insert(QStringLiteral("user"), user);
    if (port > 0) fields.insert(QStringLiteral("port"), port);
    if (!jumpHost.isEmpty()) fields.insert(QStringLiteral("jumpHost"), jumpHost);
    if (fields.isEmpty()) groups.remove(group);
    else groups.insert(group, fields);
    return write(Kind::Hosts, *records, std::nullopt, readHostMetadata(), groups);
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
        {QStringLiteral("version"), 1}, {QStringLiteral("kind"), kindName(kind)},
        {QStringLiteral("entries"), portableEntries(kind, *records)}};
    if (kind == Kind::Snippets) {
        const auto metadata = readSnippetMetadata();
        if (!metadata.isEmpty()) document.insert(QStringLiteral("snippetMetadata"), metadata);
    } else if (kind == Kind::Hosts) {
        const auto metadata = readHostMetadata();
        const auto groups = readHostGroups();
        bool localAuthenticationOmitted = false;
        const auto portableMetadata = portableHostMetadata(metadata, &localAuthenticationOmitted);
        if (!portableMetadata.isEmpty()) document.insert(QStringLiteral("hostMetadata"), portableMetadata);
        if (!groups.isEmpty()) document.insert(QStringLiteral("hostGroups"), groups);
        if (localAuthenticationOmitted) document.insert(QStringLiteral("localAuthenticationOmitted"), true);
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
    const auto portable = portableEntries(kind, QJsonObject{{name, entries->value(name)}});
    QJsonObject document{{QStringLiteral("format"),QStringLiteral("kwing-workflow")},
        {QStringLiteral("version"),1},{QStringLiteral("kind"),kindName(kind)},
        {QStringLiteral("entries"),portable}};
    if (kind == Kind::Snippets) {
        const auto metadata = readSnippetMetadata();
        if (metadata.contains(name)) document.insert(QStringLiteral("snippetMetadata"), QJsonObject{{name, metadata.value(name)}});
    } else if (kind == Kind::Hosts) {
        const auto metadata = readHostMetadata();
        const auto groups = hostGroupSubset(metadata, readHostGroups(), {name});
        bool localAuthenticationOmitted = false;
        const auto portableMetadata = portableHostMetadata(metadata, &localAuthenticationOmitted, {name});
        if (portableMetadata.contains(name)) document.insert(QStringLiteral("hostMetadata"), QJsonObject{{name, portableMetadata.value(name)}});
        if (!groups.isEmpty()) document.insert(QStringLiteral("hostGroups"), groups);
        if (localAuthenticationOmitted) document.insert(QStringLiteral("localAuthenticationOmitted"), true);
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
    const auto localGroups = kind == Kind::Hosts ? readHostGroups() : QJsonObject{};
    QVariantList review;
    for (auto it = document->entries.constBegin(); it != document->entries.constEnd(); ++it) {
        const bool exists = local->contains(it.key());
        const auto &incomingMetadataObject = kind == Kind::Snippets ? document->snippetMetadata : document->hostMetadata;
        const bool incomingHasMetadata = incomingMetadataObject.contains(it.key());
        const auto existingMetadata = kind == Kind::Snippets ? snippetMetadataValue(localMetadata, it.key())
            : kind == Kind::Hosts ? hostMetadataValue(localMetadata, it.key()) : QJsonObject{};
        const auto incomingMetadata = kind == Kind::Snippets ? snippetMetadataValue(document->snippetMetadata, it.key())
            : kind == Kind::Hosts ? hostMetadataValue(document->hostMetadata, it.key()) : QJsonObject{};
        bool sameMetadata = true;
        if (incomingHasMetadata && kind == Kind::Snippets) sameMetadata = existingMetadata == incomingMetadata;
        else if (incomingHasMetadata && kind == Kind::Hosts) {
            sameMetadata = existingMetadata.value(QStringLiteral("group")) == incomingMetadata.value(QStringLiteral("group"))
                && existingMetadata.value(QStringLiteral("tags")) == incomingMetadata.value(QStringLiteral("tags"))
                && existingMetadata.value(QStringLiteral("port")) == incomingMetadata.value(QStringLiteral("port"));
        }
        bool groupConflict = false;
        if (kind == Kind::Hosts) {
            const auto incomingGroups = hostGroupSubset(document->hostMetadata, document->hostGroups, {it.key()});
            for (auto group = incomingGroups.constBegin(); group != incomingGroups.constEnd(); ++group)
                groupConflict |= localGroups.contains(group.key()) && localGroups.value(group.key()) != group.value();
        }
        const bool same = exists && local->value(it.key()) == it.value() && sameMetadata && !groupConflict;
        QVariantMap entry{{QStringLiteral("name"), it.key()}, {QStringLiteral("incoming"), it.value().toString()},
            {QStringLiteral("existing"), local->value(it.key()).toString()},
            {QStringLiteral("status"), same ? QStringLiteral("same") : (exists || groupConflict) ? QStringLiteral("conflict") : QStringLiteral("new")}};
        if (kind == Kind::Snippets) {
            entry.insert(QStringLiteral("incomingGroup"), incomingMetadata.value(QStringLiteral("group")).toString());
            entry.insert(QStringLiteral("incomingTags"), incomingMetadata.value(QStringLiteral("tags")).toArray().toVariantList());
            entry.insert(QStringLiteral("existingGroup"), existingMetadata.value(QStringLiteral("group")).toString());
            entry.insert(QStringLiteral("existingTags"), existingMetadata.value(QStringLiteral("tags")).toArray().toVariantList());
            entry.insert(QStringLiteral("incomingPort"), incomingMetadata.value(QStringLiteral("port")).toInt());
            entry.insert(QStringLiteral("existingPort"), existingMetadata.value(QStringLiteral("port")).toInt());
        } else if (kind == Kind::Hosts) {
            entry.insert(QStringLiteral("incomingGroup"), incomingMetadata.value(QStringLiteral("group")).toString());
            entry.insert(QStringLiteral("incomingTags"), incomingMetadata.value(QStringLiteral("tags")).toArray().toVariantList());
            entry.insert(QStringLiteral("existingGroup"), existingMetadata.value(QStringLiteral("group")).toString());
            entry.insert(QStringLiteral("existingTags"), existingMetadata.value(QStringLiteral("tags")).toArray().toVariantList());
            entry.insert(QStringLiteral("groupSettingsConflict"), groupConflict);
            entry.insert(QStringLiteral("localAuthenticationOmitted"), document->localAuthenticationOmitted);
        }
        review.append(entry);
    }
    return {{QStringLiteral("valid"), true}, {QStringLiteral("entries"), review},
            {QStringLiteral("revision"), importRevision(*document, kind, *local, localMetadata, localGroups)}};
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
    auto groups = kind == Kind::Hosts ? readHostGroups() : QJsonObject{};
    if (!document || !local || importRevision(*document, kind, *local, metadata, groups) != revision) return false;
    QSet<QString> seen;
    for (const auto &name : selected) {
        if (seen.contains(name) || !document->entries.contains(name)) return false;
        seen.insert(name);
        const auto incoming = document->entries.value(name);
        const auto &incomingMetadata = kind == Kind::Snippets ? document->snippetMetadata : document->hostMetadata;
        bool metadataConflict = false;
        if (kind == Kind::Snippets && incomingMetadata.contains(name))
            metadataConflict = snippetMetadataValue(metadata, name) != snippetMetadataValue(incomingMetadata, name);
        else if (kind == Kind::Hosts && incomingMetadata.contains(name)) {
            const auto existing = hostMetadataValue(metadata, name);
            const auto incomingFields = hostMetadataValue(incomingMetadata, name);
            metadataConflict = existing.value(QStringLiteral("group")) != incomingFields.value(QStringLiteral("group"))
                || existing.value(QStringLiteral("tags")) != incomingFields.value(QStringLiteral("tags"))
                || existing.value(QStringLiteral("port")) != incomingFields.value(QStringLiteral("port"));
        }
        const auto incomingGroups = kind == Kind::Hosts ? hostGroupSubset(document->hostMetadata, document->hostGroups, {name}) : QJsonObject{};
        bool groupConflict = false;
        for (auto group = incomingGroups.constBegin(); group != incomingGroups.constEnd(); ++group)
            groupConflict |= groups.contains(group.key()) && groups.value(group.key()) != group.value();
        if (((local->contains(name) && (local->value(name) != incoming || metadataConflict)) || groupConflict) && !replace) return false;
        local->insert(name, incoming);
        if (kind == Kind::Snippets && document->snippetMetadata.contains(name))
            metadata.insert(name, document->snippetMetadata.value(name));
        if (kind == Kind::Hosts) {
            QJsonObject merged = document->hostMetadata.value(name).toObject();
            if (merged.isEmpty()) merged = {{QStringLiteral("group"), QString{}}, {QStringLiteral("tags"), QJsonArray{}}};
            const auto existing = metadata.value(name).toObject();
            for (const auto &key : {QStringLiteral("identityFile"), QStringLiteral("certificateFile"), QStringLiteral("identityAgent")})
                if (!merged.contains(key) && existing.contains(key)) merged.insert(key, existing.value(key));
            const bool hasLocalAuthentication = !merged.value(QStringLiteral("identityFile")).toString().isEmpty()
                || !merged.value(QStringLiteral("certificateFile")).toString().isEmpty()
                || !merged.value(QStringLiteral("identityAgent")).toString().isEmpty();
            if (merged.value(QStringLiteral("group")).toString().isEmpty()
                && merged.value(QStringLiteral("tags")).toArray().isEmpty() && !hasLocalAuthentication
                && merged.value(QStringLiteral("port")).toInt() == 0) metadata.remove(name);
            else metadata.insert(name, merged);
            for (auto group = incomingGroups.constBegin(); group != incomingGroups.constEnd(); ++group)
                groups.insert(group.key(), group.value());
        }
    }
    return write(kind, *local,
                 kind == Kind::Snippets ? std::optional<QJsonObject>{metadata} : std::nullopt,
                 kind == Kind::Hosts ? std::optional<QJsonObject>{metadata} : std::nullopt,
                 kind == Kind::Hosts ? std::optional<QJsonObject>{groups} : std::nullopt);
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

QStringList reconnectingSshCommand(const QString &destination)
{
    if(!validDestination(destination))return {};
    // A fresh interactive shell only. Never replay remote commands, inherited
    // forwarding, authentication prompts, agent forwarding or local shell hooks.
    return {QStringLiteral("ssh"),QStringLiteral("-tt"),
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
        QStringLiteral("-o"),QStringLiteral("ConnectTimeout=15"),
        destination};
}

QStringList savedSshCommand(const QString &name, bool reconnect)
{
    if (!validName(name)) return {};
    const auto records = load(Kind::Hosts);
    if (!records || !records->contains(name)) return {};
    const auto destination = records->value(name).toString();
    if (!validDestination(destination)) return {};

    QStringList command = reconnect ? reconnectingSshCommand(destination)
                                    : QStringList{QStringLiteral("ssh"), destination};
    if (command.size() < 2) return {};
    command.removeLast(); // insert reviewed group options before the one SSH operand

    const auto metadata = readHostMetadata();
    const auto profile = hostMetadataValue(metadata, name);
    const auto group = profile.value(QStringLiteral("group")).toString();
    const auto settings = hostGroupSettings(group);
    if (!settings.value(QStringLiteral("valid")).toBool()) return {};
    const auto identityFile = profile.value(QStringLiteral("identityFile")).toString();
    if (!identityFile.isEmpty()) {
        command << QStringLiteral("-i") << identityFile
                << QStringLiteral("-o") << QStringLiteral("IdentitiesOnly=yes");
    }
    const auto certificateFile = profile.value(QStringLiteral("certificateFile")).toString();
    if (!certificateFile.isEmpty()) command << QStringLiteral("-o") << QStringLiteral("CertificateFile=") + certificateFile;
    const auto identityAgent = profile.value(QStringLiteral("identityAgent")).toString();
    if (!identityAgent.isEmpty()) command << QStringLiteral("-o") << QStringLiteral("IdentityAgent=") + identityAgent;
    if (!destination.contains(QLatin1Char('@'))) {
        const auto user = settings.value(QStringLiteral("user")).toString();
        if (!user.isEmpty()) command << QStringLiteral("-l") << user;
    }
    const int hostPort = profile.value(QStringLiteral("port")).toInt();
    const int port = hostPort > 0 ? hostPort : settings.value(QStringLiteral("port")).toInt();
    if (port > 0) command << QStringLiteral("-p") << QString::number(port);
    const auto jumpHost = settings.value(QStringLiteral("jumpHost")).toString();
    if (!jumpHost.isEmpty()) command << QStringLiteral("-J") << jumpHost;
    command.append(destination);
    return command;
}

QStringList savedRemoteCommand(const QString &name, const QString &mode, int localPort,
                               const QString &targetHost, int targetPort)
{
    if (mode != QLatin1String("sftp") && mode != QLatin1String("mosh")
        && mode != QLatin1String("forward") && mode != QLatin1String("socks")) return {};

    auto sshRoute = savedSshCommand(name, false);
    if (sshRoute.size() < 2 || sshRoute.constFirst() != QLatin1String("ssh")) return {};
    const QString destination = sshRoute.takeLast();
    const QStringList sshOptions = sshRoute.mid(1);

    if (mode == QLatin1String("mosh")) {
        auto quoteForShell = [](QString value) {
            value.replace(QStringLiteral("'"), QStringLiteral("'\\''"));
            return QStringLiteral("'") + value + QLatin1Char('\'');
        };
        QStringList sshCommand{QStringLiteral("ssh")};
        sshCommand.append(sshOptions);
        QStringList quoted;
        quoted.reserve(sshCommand.size());
        for (const auto &argument : sshCommand) quoted.append(quoteForShell(argument));
        return {QStringLiteral("mosh"), QStringLiteral("--ssh=") + quoted.join(QLatin1Char(' ')), destination};
    }

    QStringList options = sshOptions;
    if (mode == QLatin1String("sftp")) {
        QString sftpDestination = destination;
        for (qsizetype i = 0; i < options.size();) {
            if (options.at(i) == QLatin1String("-l")) {
                if (i + 1 >= options.size()) return {};
                const auto user = options.takeAt(i + 1);
                options.removeAt(i);
                if (!sftpDestination.contains(QLatin1Char('@'))) {
                    sftpDestination.prepend(user + QLatin1Char('@'));
                }
                continue;
            }
            if (options.at(i) == QLatin1String("-p")) options[i] = QStringLiteral("-P");
            ++i;
        }
        auto command = remoteCommand(mode, sftpDestination, 0, {}, 0);
        if (command.size() < 2) return {};
        const auto operand = command.takeLast();
        command.append(options);
        command.append(operand);
        return command;
    }

    auto command = remoteCommand(mode, destination, localPort, targetHost, targetPort);
    if (command.size() < 2) return {};
    const auto operand = command.takeLast();
    command.append(options);
    command.append(operand);
    return command;
}

QVariantList defaultKnownHostFiles()
{
    const auto ssh = QStandardPaths::findExecutable(QStringLiteral("ssh"));
    if (ssh.isEmpty()) return {};

    // An empty -F file prevents user and system configuration from running or
    // changing this inventory. ssh -G only prints the installed client's
    // compiled-in UserKnownHostsFile and GlobalKnownHostsFile defaults.
    QTemporaryFile emptyConfig;
    if (!emptyConfig.open()) return {};
    const auto configPath = emptyConfig.fileName();
    emptyConfig.close();

    QProcess process;
    process.setProgram(ssh);
    process.setArguments({QStringLiteral("-G"), QStringLiteral("-F"), configPath, QStringLiteral("127.0.0.1")});
    process.setStandardInputFile(QProcess::nullDevice());
    process.setProcessChannelMode(QProcess::SeparateChannels);
    process.start();
    if (!process.waitForStarted(1000) || !process.waitForFinished(5000)) {
        if (process.state() != QProcess::NotRunning) {
            process.kill();
            process.waitForFinished(1000);
        }
        return {};
    }
    const auto output = process.readAllStandardOutput();
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0 || output.size() > 64 * 1024) return {};

    QVariantList stores;
    QSet<QString> seen;
    const auto home = QDir::homePath();
    for (const auto &line : QString::fromLocal8Bit(output).split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
        const auto separator = line.indexOf(QLatin1Char(' '));
        if (separator <= 0) continue;
        const auto setting = line.left(separator).toLower();
        const auto scope = setting == QLatin1String("userknownhostsfile") ? QStringLiteral("user")
            : setting == QLatin1String("globalknownhostsfile") ? QStringLiteral("global") : QString{};
        if (scope.isEmpty()) continue;

        QString current;
        const auto values = line.mid(separator + 1).split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
        for (const auto &token : values) {
            if (token == QLatin1String("none")) continue;
            current = current.isEmpty() ? token : current + QLatin1Char(' ') + token;
            if (!token.endsWith(QStringLiteral("known_hosts")) && !token.endsWith(QStringLiteral("known_hosts2"))) continue;
            QString value = current;
            current.clear();
            if (value.startsWith(QStringLiteral("~/"))) value = QDir(home).filePath(value.mid(2));
            if (!QDir::isAbsolutePath(value) || value.contains(QLatin1Char('$')) || value.contains(QLatin1Char('%'))) continue;
            value = QDir::cleanPath(value);
            const auto identity = scope + QLatin1Char('\n') + value;
            if (seen.contains(identity)) continue;
            seen.insert(identity);
            stores.append(QVariantMap{{QStringLiteral("scope"), scope}, {QStringLiteral("path"), value}});
        }
    }
    return stores;
}

QVariantMap knownHostKeyReview(const QString &destination, int port, const QString &knownHostsFile,
                               const QString &hostKeyAlias)
{
    const auto invalid = [](const QString &error) {
        return QVariantMap{{QStringLiteral("valid"), false}, {QStringLiteral("error"), error},
                           {QStringLiteral("keys"), QVariantList{}}};
    };
    if (!validDestination(destination) || port < 1 || port > 65535)
        return invalid(i18n("Enter a valid SSH destination and port."));
    const QString alias = hostKeyAlias.trimmed();
    if (!alias.isEmpty() && (!validDestination(alias) || alias.contains(QLatin1Char('@'))))
        return invalid(i18n("Enter a valid host-key alias without a user name."));

    QString hostname = destination;
    const auto at = hostname.lastIndexOf(QLatin1Char('@'));
    if (at >= 0) hostname = hostname.mid(at + 1);
    if (!alias.isEmpty()) hostname = alias;
    const QString target = port == 22 ? hostname : QStringLiteral("[%1]:%2").arg(hostname).arg(port);
    const QString path = knownHostsFile.isEmpty()
        ? QDir(QDir::homePath()).filePath(QStringLiteral(".ssh/known_hosts"))
        : QFileInfo(knownHostsFile).absoluteFilePath();
    const QFileInfo info(path);
    if (info.isSymLink() || (info.exists() && (!info.isFile() || info.size() > 16 * 1024 * 1024)))
        return invalid(i18n("The selected known-hosts path is not a regular file or exceeds the review limit."));

    QByteArray contents;
    if (info.exists()) {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) return invalid(i18n("The known-hosts file could not be read."));
        contents = file.read(16 * 1024 * 1024 + 1);
        if (contents.size() > 16 * 1024 * 1024 || file.error() != QFileDevice::NoError)
            return invalid(i18n("The known-hosts file changed or exceeds the review limit."));
    }
    QCryptographicHash revisionHash(QCryptographicHash::Sha256);
    revisionHash.addData(path.toUtf8());
    revisionHash.addData(QByteArrayView("\0", 1));
    revisionHash.addData(target.toUtf8());
    revisionHash.addData(QByteArrayView("\0", 1));
    revisionHash.addData(info.exists() ? QByteArrayView("present", 7) : QByteArrayView("missing", 7));
    revisionHash.addData(contents);
    const auto revision = QString::fromLatin1(revisionHash.result().toHex());
    if (!info.exists()) {
        return {{QStringLiteral("valid"), true}, {QStringLiteral("status"), QStringLiteral("unknown")},
                {QStringLiteral("hasEntries"), false}, {QStringLiteral("destination"), destination},
                {QStringLiteral("port"), port},
                {QStringLiteral("target"), target}, {QStringLiteral("knownHostsFile"), path},
                {QStringLiteral("hostKeyAlias"), alias},
                {QStringLiteral("keys"), QVariantList{}}, {QStringLiteral("revision"), revision}};
    }

    const auto executable = QStandardPaths::findExecutable(QStringLiteral("ssh-keygen"));
    if (executable.isEmpty()) return invalid(i18n("OpenSSH ssh-keygen is unavailable on this machine."));
    QProcess process;
    process.setProgram(executable);
    process.setArguments({QStringLiteral("-F"), target, QStringLiteral("-f"), path});
    process.setStandardInputFile(QProcess::nullDevice());
    process.setProcessChannelMode(QProcess::SeparateChannels);
    process.start();
    if (!process.waitForStarted(1000)) return invalid(i18n("OpenSSH ssh-keygen could not be started."));
    if (!process.waitForFinished(5000)) {
        process.kill();
        process.waitForFinished(1000);
        return invalid(i18n("Known-host lookup timed out."));
    }
    const auto output = process.readAllStandardOutput();
    if (output.size() > 1024 * 1024) return invalid(i18n("Known-host lookup returned too much data."));
    if (process.exitStatus() != QProcess::NormalExit || (process.exitCode() != 0 && process.exitCode() != 1))
        return invalid(i18n("OpenSSH could not inspect this known-host entry."));

    QVariantList keys;
    QSet<QString> seen;
    bool revoked = false;
    for (const auto &line : QString::fromUtf8(output).split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
        if (line.startsWith(QLatin1Char('#'))) continue;
        const auto parts = line.simplified().split(QLatin1Char(' '), Qt::SkipEmptyParts);
        const int keyTypeIndex = !parts.isEmpty() && parts.first().startsWith(QLatin1Char('@')) ? 2 : 1;
        if (parts.size() <= keyTypeIndex + 1) continue;
        const auto keyType = parts.at(keyTypeIndex);
        const auto keyBytes = QByteArray::fromBase64(parts.at(keyTypeIndex + 1).toLatin1());
        if (keyBytes.isEmpty()) continue;
        QByteArray fingerprintBytes = QCryptographicHash::hash(keyBytes, QCryptographicHash::Sha256).toBase64();
        while (fingerprintBytes.endsWith('=')) fingerprintBytes.chop(1);
        const QString fingerprint = QString(QStringLiteral("SHA256:") + QString::fromLatin1(fingerprintBytes));
        const auto marker = keyTypeIndex > 0 && parts.first().startsWith(QLatin1Char('@')) ? parts.first() : QString{};
        const QString unique = QString(marker + QLatin1Char('|') + keyType + QLatin1Char('|') + fingerprint);
        if (seen.contains(unique)) continue;
        seen.insert(unique);
        revoked |= marker == QLatin1String("@revoked");
        const QString comment = QString(parts.mid(keyTypeIndex + 2).join(QLatin1Char(' ')));
        QVariantMap key;
        key.insert(QStringLiteral("type"), keyType);
        key.insert(QStringLiteral("fingerprint"), fingerprint);
        key.insert(QStringLiteral("marker"), marker);
        key.insert(QStringLiteral("comment"), QVariant(comment));
        keys.append(key);
    }
    return {{QStringLiteral("valid"), true},
            {QStringLiteral("status"), keys.isEmpty() ? QStringLiteral("unknown") : revoked ? QStringLiteral("revoked") : QStringLiteral("trusted")},
            {QStringLiteral("hasEntries"), !keys.isEmpty()}, {QStringLiteral("destination"), destination},
            {QStringLiteral("port"), port},
            {QStringLiteral("target"), target}, {QStringLiteral("knownHostsFile"), path},
            {QStringLiteral("hostKeyAlias"), alias},
            {QStringLiteral("keys"), keys}, {QStringLiteral("revision"), revision}};
}

bool removeKnownHostKeys(const QString &destination, int port, const QString &revision, bool confirmed,
                         const QString &knownHostsFile, const QString &hostKeyAlias)
{
    if (!confirmed || revision.isEmpty()) return false;
    const auto review = knownHostKeyReview(destination, port, knownHostsFile, hostKeyAlias);
    if (!review.value(QStringLiteral("valid")).toBool() || !review.value(QStringLiteral("hasEntries")).toBool()
        || review.value(QStringLiteral("revision")).toString() != revision) return false;
    const auto executable = QStandardPaths::findExecutable(QStringLiteral("ssh-keygen"));
    if (executable.isEmpty()) return false;
    QProcess process;
    process.setProgram(executable);
    process.setArguments({QStringLiteral("-R"), review.value(QStringLiteral("target")).toString(),
                          QStringLiteral("-f"), review.value(QStringLiteral("knownHostsFile")).toString()});
    process.setStandardInputFile(QProcess::nullDevice());
    process.setStandardOutputFile(QProcess::nullDevice());
    process.setStandardErrorFile(QProcess::nullDevice());
    process.start();
    if (!process.waitForStarted(1000) || !process.waitForFinished(5000)) {
        if (process.state() != QProcess::NotRunning) {
            process.kill();
            process.waitForFinished(1000);
        }
        return false;
    }
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0) return false;
    const auto after = knownHostKeyReview(destination, port, knownHostsFile, hostKeyAlias);
    return after.value(QStringLiteral("valid")).toBool() && !after.value(QStringLiteral("hasEntries")).toBool();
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
QStringList remoteCommand(const QString &mode, const QString &destination, int localPort, const QString &targetHost, int targetPort)
{
    const auto program = remoteProgram(mode);
    if (program.isEmpty() || !validDestination(destination)) {
        return {};
    }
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
    const auto binary = QStandardPaths::findExecutable(QStringLiteral("tmux"));
    if (binary.isEmpty()) return false;
    QProcess process;
    process.setStandardInputFile(QProcess::nullDevice());
    process.setStandardErrorFile(QProcess::nullDevice());
    process.start(binary, {QStringLiteral("list-sessions"), QStringLiteral("-F"),
                           QStringLiteral("#{session_name}|#{session_windows}|#{session_attached}")}, QIODevice::ReadOnly);
    if (!process.waitForStarted(250)) {
        if (process.state() != QProcess::NotRunning) {
            process.kill();
            process.waitForFinished(250);
        }
        return false;
    }
    if (!process.waitForFinished(500)) {
        process.kill();
        process.waitForFinished(250);
        return false;
    }
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0) return false;
    const auto sessions = parseMuxSessions(process.readAllStandardOutput());
    QSet<QString> found;
    for (const auto &session : sessions) found.insert(session.toMap().value(QStringLiteral("name")).toString());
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

bool zellijSessionsExist(const QStringList &names)
{
    if (names.isEmpty()) return true;
    QSet<QString> required;
    for (const auto &name : names) {
        if (zellijCommand(name).isEmpty()) return false;
        required.insert(name);
    }
    const auto binary = QStandardPaths::findExecutable(QStringLiteral("zellij"));
    if (binary.isEmpty()) return false;
    QProcess process;
    process.setStandardInputFile(QProcess::nullDevice());
    process.setStandardErrorFile(QProcess::nullDevice());
    process.start(binary, {QStringLiteral("list-sessions"), QStringLiteral("--no-formatting")}, QIODevice::ReadOnly);
    if (!process.waitForStarted(250) || !process.waitForFinished(500)) {
        if (process.state() != QProcess::NotRunning) {
            process.kill();
            process.waitForFinished(250);
        }
        return false;
    }
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0) return false;
    const auto bytes = process.readAllStandardOutput();
    if (bytes.size() > 65536) return false;
    const auto sessions = parseZellijSessions(bytes);
    QSet<QString> found;
    for (const auto &session : sessions) found.insert(session.toMap().value(QStringLiteral("name")).toString());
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
            : kind == Kind::TunnelRecipes ? tunnelRecipe(value)
                                          : watchRecipe(value);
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
QVariantList tunnelRecipes() { return namedRecipes(Kind::TunnelRecipes); }
bool saveMacroRecipe(const QString &name,const QVariantList &steps,const QString &revision)
{
    return saveRecipe(Kind::MacroRecipes,name,{{QStringLiteral("steps"),QJsonArray::fromVariantList(steps)}},revision);
}
bool removeMacroRecipe(const QString &name,const QString &revision)
{
    return removeRecipe(Kind::MacroRecipes,name,revision);
}

bool saveTunnelRecipe(const QString &name, const QString &type, const QString &destination, int listenPort,
                      const QString &target, int targetPort, bool reconnect, const QString &revision,
                      const QString &sourcePath, const QString &sourceRevision)
{
    QJsonObject recipe{{QStringLiteral("type"), type}, {QStringLiteral("destination"), destination},
        {QStringLiteral("listenPort"), listenPort}, {QStringLiteral("target"), target},
        {QStringLiteral("targetPort"), targetPort}, {QStringLiteral("reconnect"), reconnect}};
    if (!sourcePath.isEmpty() || !sourceRevision.isEmpty()) {
        recipe.insert(QStringLiteral("sourcePath"), sourcePath);
        recipe.insert(QStringLiteral("sourceRevision"), sourceRevision);
    }
    return saveRecipe(Kind::TunnelRecipes, name, recipe, revision);
}

bool removeTunnelRecipe(const QString &name, const QString &revision)
{
    return removeRecipe(Kind::TunnelRecipes, name, revision);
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
bool saveComposedWatchRecipe(const QString &name,const QStringList &phrases,const QString &mode,bool repeat,
    const QString &revision,const QString &jobFilter)
{
    if(!validWatchConditions(phrases,mode)||!validWatchJobFilter(jobFilter))return false;
    if(phrases.size()==1)return saveOutputWatchRecipe(name,phrases.first(),repeat,revision,jobFilter);
    QJsonObject recipe{{QStringLiteral("phrase"),phrases.first()},
        {QStringLiteral("terms"),QJsonArray::fromStringList(phrases)},
        {QStringLiteral("mode"),mode},{QStringLiteral("repeat"),repeat}};
    if(!jobFilter.isEmpty())recipe.insert(QStringLiteral("jobFilter"),jobFilter);
    return saveRecipe(Kind::OutputWatchRecipes,name,recipe,revision);
}

bool saveOutputWatchRecipe(const QString &name,const QString &phrase,bool repeat,const QString &revision,
    const QString &jobFilter)
{
    if(!validWatchJobFilter(jobFilter))return false;
    QJsonObject recipe{{QStringLiteral("phrase"),phrase},{QStringLiteral("repeat"),repeat}};
    if(!jobFilter.isEmpty())recipe.insert(QStringLiteral("jobFilter"),jobFilter);
    return saveRecipe(Kind::OutputWatchRecipes,name,recipe,revision);
}

bool saveRegexWatchRecipe(const QString &name,const QString &pattern,bool repeat,bool instant,const QString &revision,
    const QString &jobFilter,bool captureOutput,bool markOnMatch,const QString &sendTextTemplate,const QString &highlightMode,
    const QString &highlightForegroundColor,const QString &highlightBackgroundColor,const QString &titleTemplate,
    const QString &statusTemplate,const QString &statusIndicatorColor,const QString &statusTextColor,bool stopProcessing,
    const QString &userVariableName,const QString &userVariableTemplate)
{
    if(!validWatchPattern(pattern)||!validWatchJobFilter(jobFilter)||!validWatchSendTextTemplate(sendTextTemplate)
       ||!validWatchHighlightMode(highlightMode)||!validWatchHighlightColor(highlightForegroundColor)
       ||!validWatchHighlightColor(highlightBackgroundColor)
       ||(!titleTemplate.isEmpty()&&!validWatchTitleTemplate(titleTemplate))
       ||(!statusTemplate.isEmpty()&&!validWatchTitleTemplate(statusTemplate))
       ||!validWatchStatusColor(statusIndicatorColor)||!validWatchStatusColor(statusTextColor)
       ||(!userVariableName.isEmpty()&&!validWatchUserVariableName(userVariableName))
       ||(userVariableName.isEmpty()&&!userVariableTemplate.isEmpty())||!validWatchSendTextTemplate(userVariableTemplate)
       ||((!statusIndicatorColor.isEmpty()||!statusTextColor.isEmpty())&&statusTemplate.isEmpty())
       ||((!highlightForegroundColor.isEmpty()||!highlightBackgroundColor.isEmpty())&&highlightMode.isEmpty()))return false;
    QJsonObject recipe{{QStringLiteral("matchType"),QStringLiteral("regex")},
        {QStringLiteral("phrase"),pattern},{QStringLiteral("repeat"),repeat},{QStringLiteral("instant"),instant}};
    if(!jobFilter.isEmpty())recipe.insert(QStringLiteral("jobFilter"),jobFilter);
    if(captureOutput)recipe.insert(QStringLiteral("captureOutput"),true);
    if(markOnMatch)recipe.insert(QStringLiteral("markOnMatch"),true);
    if(!sendTextTemplate.isEmpty())recipe.insert(QStringLiteral("sendTextTemplate"),sendTextTemplate);
    if(!highlightMode.isEmpty())recipe.insert(QStringLiteral("highlightMode"),highlightMode);
    if(!highlightForegroundColor.isEmpty())recipe.insert(QStringLiteral("highlightForegroundColor"),highlightForegroundColor.toLower());
    if(!highlightBackgroundColor.isEmpty())recipe.insert(QStringLiteral("highlightBackgroundColor"),highlightBackgroundColor.toLower());
    if(!titleTemplate.isEmpty())recipe.insert(QStringLiteral("titleTemplate"),titleTemplate);
    if(!statusTemplate.isEmpty())recipe.insert(QStringLiteral("statusTemplate"),statusTemplate);
    if(!statusIndicatorColor.isEmpty())recipe.insert(QStringLiteral("statusIndicatorColor"),statusIndicatorColor.toLower());
    if(!statusTextColor.isEmpty())recipe.insert(QStringLiteral("statusTextColor"),statusTextColor.toLower());
    if(stopProcessing)recipe.insert(QStringLiteral("stopProcessing"),true);
    if(!userVariableName.isEmpty()){
        recipe.insert(QStringLiteral("userVariableName"),userVariableName);
        recipe.insert(QStringLiteral("userVariableTemplate"),userVariableTemplate);
    }
    return saveRecipe(Kind::OutputWatchRecipes,name,recipe,revision);
}

bool saveEventWatchRecipe(const QString &name,const QString &eventType,const QString &filter,bool repeat,
    const QString &revision,const QString &jobFilter,const QString &notificationTemplate,bool markOnMatch,
    const QString &sendTextTemplate,const QString &titleTemplate,const QString &statusTemplate,
    const QString &statusIndicatorColor,const QString &statusTextColor,bool stopProcessing,
    const QString &userVariableName,const QString &userVariableTemplate)
{
    if(!validEventWatch(eventType,filter)||!validWatchJobFilter(jobFilter)
       ||!validWatchNotificationTemplate(notificationTemplate)||!validWatchSendTextTemplate(sendTextTemplate)
       ||(!titleTemplate.isEmpty()&&!validWatchTitleTemplate(titleTemplate))
       ||(!statusTemplate.isEmpty()&&!validWatchTitleTemplate(statusTemplate))
       ||!validWatchStatusColor(statusIndicatorColor)||!validWatchStatusColor(statusTextColor)
       ||(!userVariableName.isEmpty()&&!validWatchUserVariableName(userVariableName))
       ||(userVariableName.isEmpty()&&!userVariableTemplate.isEmpty())||!validWatchSendTextTemplate(userVariableTemplate)
       ||((!statusIndicatorColor.isEmpty()||!statusTextColor.isEmpty())&&statusTemplate.isEmpty()))return false;
    QJsonObject recipe{{QStringLiteral("matchType"),QStringLiteral("event")},
        {QStringLiteral("eventType"),eventType},{QStringLiteral("filter"),filter},{QStringLiteral("repeat"),repeat}};
    if(!jobFilter.isEmpty())recipe.insert(QStringLiteral("jobFilter"),jobFilter);
    if(!notificationTemplate.isEmpty())recipe.insert(QStringLiteral("notificationTemplate"),notificationTemplate);
    if(markOnMatch)recipe.insert(QStringLiteral("markOnMatch"),true);
    if(!sendTextTemplate.isEmpty())recipe.insert(QStringLiteral("sendTextTemplate"),sendTextTemplate);
    if(!titleTemplate.isEmpty())recipe.insert(QStringLiteral("titleTemplate"),titleTemplate);
    if(!statusTemplate.isEmpty())recipe.insert(QStringLiteral("statusTemplate"),statusTemplate);
    if(!statusIndicatorColor.isEmpty())recipe.insert(QStringLiteral("statusIndicatorColor"),statusIndicatorColor.toLower());
    if(!statusTextColor.isEmpty())recipe.insert(QStringLiteral("statusTextColor"),statusTextColor.toLower());
    if(stopProcessing)recipe.insert(QStringLiteral("stopProcessing"),true);
    if(!userVariableName.isEmpty()){
        recipe.insert(QStringLiteral("userVariableName"),userVariableName);
        recipe.insert(QStringLiteral("userVariableTemplate"),userVariableTemplate);
    }
    return saveRecipe(Kind::OutputWatchRecipes,name,recipe,revision);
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
