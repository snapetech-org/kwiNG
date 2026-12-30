// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "OpenSshConfigImport_p.h"

#include "LaunchSettings.h"

#include <KLocalizedString>
#include <KUser>
#include <QByteArray>
#include <QByteArrayView>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMap>
#include <QProcess>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>
#include <limits>

#ifdef Q_OS_UNIX
#include <pwd.h>
#include <sys/types.h>
#include <unistd.h>
#endif

namespace Kwi
{
namespace
{
constexpr qsizetype MaxBytes = 1024 * 1024;
constexpr qsizetype MaxLines = 8192;
constexpr qsizetype MaxHosts = 512;
constexpr qsizetype MaxValuesPerField = 32;
constexpr qsizetype MaxIncludeFiles = 32;
constexpr qsizetype MaxIncludeMatches = 64;
constexpr int MaxIncludeDepth = 8;

struct SourceLocation {
    QString file;
    qsizetype line{};
};

struct LocalUserAccount {
    QString name;
    QString home;
};

LocalUserAccount localUserAccount()
{
    const KUser account;
    LocalUserAccount result{account.loginName(), account.homeDir()};
#ifdef Q_OS_UNIX
    struct passwd accountEntry {};
    struct passwd *resolvedAccount = nullptr;
    const long configuredBufferSize = ::sysconf(_SC_GETPW_R_SIZE_MAX);
    const long bufferSize = configuredBufferSize > 0 && configuredBufferSize <= 1024 * 1024 ? configuredBufferSize : 16384;
    QByteArray buffer{static_cast<qsizetype>(bufferSize), Qt::Uninitialized};
    if (::getpwuid_r(::getuid(), &accountEntry, buffer.data(), static_cast<size_t>(buffer.size()), &resolvedAccount) == 0
        && resolvedAccount) {
        if (resolvedAccount->pw_name) {
            result.name = QString::fromLocal8Bit(resolvedAccount->pw_name);
        }
        if (resolvedAccount->pw_dir) {
            result.home = QString::fromLocal8Bit(resolvedAccount->pw_dir);
        }
    }
#endif
    return result;
}

QString localUserHome()
{
    return localUserAccount().home;
}

struct Rule {
    QStringList patterns;
    QMap<QString, QStringList> values;
    QMap<QString, SourceLocation> singleSources;
    QMap<QString, QList<SourceLocation>> multipleSources;
    QStringList omitted;
    bool matchOnly{};
};

struct EffectiveHost {
    QMap<QString, QString> single;
    QMap<QString, QStringList> multiple;
    QMap<QString, SourceLocation> singleSources;
    QMap<QString, QList<SourceLocation>> multipleSources;
    QStringList omitted;
};

struct Config {
    QList<Rule> rules;
    QStringList aliases;
    QStringList omitted;
    QString sourceRevision;
};

std::optional<QStringList> configTokens(QStringView line)
{
    QStringList tokens;
    QString token;
    QChar quote;
    bool escaped = false;
    bool started = false;
    for (const QChar current : line) {
        if (escaped) {
            token.append(current);
            escaped = false;
            started = true;
        } else if (current == QLatin1Char('\\')) {
            escaped = true;
            started = true;
        } else if (!quote.isNull()) {
            if (current == quote)
                quote = {};
            else
                token.append(current);
            started = true;
        } else if (current == QLatin1Char('"') || current == QLatin1Char('\'')) {
            quote = current;
            started = true;
        } else if (current == QLatin1Char('#')) {
            if (started)
                tokens.append(token);
            break;
        } else if (current.isSpace()) {
            if (started) {
                tokens.append(token);
                token.clear();
                started = false;
                if (tokens.size() > 64)
                    return std::nullopt;
            }
        } else {
            token.append(current);
            started = true;
        }
    }
    if (quote.isNull() && escaped)
        return std::nullopt;
    if (!quote.isNull())
        return std::nullopt;
    if (started)
        tokens.append(token);
    return tokens;
}

bool safeText(const QString &value, qsizetype maximum = 4096)
{
    return !value.isEmpty() && value.size() <= maximum && !value.contains(QChar::Null) && std::none_of(value.cbegin(), value.cend(), [](QChar character) {
        return character.category() == QChar::Other_Control || character.isNonCharacter();
    });
}

bool safeHostToken(const QString &value, qsizetype maximum = 253)
{
    return safeText(value, maximum) && !value.startsWith(QLatin1Char('-')) && !value.contains(QLatin1Char('@')) && !value.contains(QLatin1Char('$'))
        && !value.contains(QLatin1Char('%')) && std::none_of(value.cbegin(), value.cend(), [](QChar character) {
               return character.isSpace();
           });
}

bool safeOptionValue(const QString &value, qsizetype maximum = 4096)
{
    return safeText(value, maximum) && !value.contains(QLatin1Char('\n')) && !value.contains(QLatin1Char('\r'));
}

bool globMatches(const QString &pattern, const QString &alias)
{
    QString expression{QStringLiteral("^")};
    for (const QChar character : pattern) {
        if (character == QLatin1Char('*'))
            expression += QStringLiteral(".*");
        else if (character == QLatin1Char('?'))
            expression += QLatin1Char('.');
        else
            expression += QRegularExpression::escape(QString(character));
    }
    expression += QLatin1Char('$');
    return QRegularExpression(expression, QRegularExpression::CaseInsensitiveOption).match(alias).hasMatch();
}

bool concreteAlias(const QString &pattern)
{
    return safeHostToken(pattern) && !pattern.startsWith(QLatin1Char('!')) && !pattern.contains(QLatin1Char('*')) && !pattern.contains(QLatin1Char('?'))
        && !pattern.contains(QLatin1Char('['));
}

bool ruleMatches(const Rule &rule, const QString &alias)
{
    if (rule.matchOnly || rule.patterns.isEmpty())
        return false;
    bool hasPositive = false;
    bool positiveMatches = false;
    for (const auto &sourcePattern : rule.patterns) {
        const bool negative = sourcePattern.startsWith(QLatin1Char('!'));
        const QString pattern = negative ? sourcePattern.mid(1) : sourcePattern;
        if (pattern.isEmpty())
            continue;
        const bool matches = globMatches(pattern, alias);
        if (negative && matches)
            return false;
        if (!negative) {
            hasPositive = true;
            positiveMatches |= matches;
        }
    }
    return hasPositive ? positiveMatches : true;
}

struct ParseState {
    Config config;
    qsizetype activeRule{};
    qsizetype totalBytes{};
    qsizetype totalLines{};
    qsizetype totalFiles{};
    bool inMatchBlock{};
    QStringList includeStack;
    QList<QPair<QString, QByteArray>> sourceFingerprints;
};

void appendOmission(ParseState &state, const QString &message)
{
    if (state.activeRule >= 0 && !state.inMatchBlock)
        state.config.rules[state.activeRule].omitted.append(message);
    else
        state.config.omitted.append(message);
}

std::optional<QStringList> expandIncludePath(const QString &sourcePath)
{
    if (!safeText(sourcePath) || sourcePath.contains(QLatin1Char('$')) || sourcePath.contains(QLatin1Char('%')))
        return std::nullopt;
    QString pattern = QDir::fromNativeSeparators(sourcePath);
    if (pattern == QLatin1String("~"))
        pattern = localUserHome();
    else if (pattern.startsWith(QStringLiteral("~/")))
        pattern = QDir(localUserHome()).filePath(pattern.mid(2));
    else if (pattern.startsWith(QLatin1Char('~')))
        return std::nullopt;

    QString base;
    QString remainder;
    if (!QDir::isAbsolutePath(pattern)) {
        base = QDir(localUserHome()).filePath(QStringLiteral(".ssh"));
        remainder = pattern;
    } else if (pattern.startsWith(QStringLiteral("//"))) {
        const auto components = pattern.sliced(2).split(QLatin1Char('/'), Qt::SkipEmptyParts);
        if (components.size() < 2)
            return std::nullopt;
        base = QStringLiteral("//%1/%2").arg(components.at(0), components.at(1));
        remainder = components.sliced(2).join(QLatin1Char('/'));
    } else if (pattern.size() >= 3 && pattern.at(1) == QLatin1Char(':') && pattern.at(2) == QLatin1Char('/')) {
        base = pattern.left(3);
        remainder = pattern.mid(3);
    } else {
        base = QDir::rootPath();
        remainder = pattern;
        while (remainder.startsWith(QLatin1Char('/')))
            remainder.remove(0, 1);
    }

    QStringList candidates{base};
    const auto components = remainder.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    for (const auto &component : components) {
        QStringList next;
        const bool hasWildcard = component.contains(QLatin1Char('*')) || component.contains(QLatin1Char('?')) || component.contains(QLatin1Char('['));
        for (const auto &candidate : candidates) {
            if (!hasWildcard) {
                next.append(QDir(candidate).filePath(component));
                continue;
            }
            const QDir directory{candidate};
            const auto entries = directory.entryList(QStringList{component}, QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden, QDir::Name);
            for (const auto &entry : entries)
                next.append(directory.filePath(entry));
            if (next.size() > MaxIncludeMatches)
                return std::nullopt;
        }
        candidates = next;
        if (candidates.isEmpty())
            break;
    }

    QStringList matches;
    for (const auto &candidate : candidates) {
        const QFileInfo info{candidate};
        if (info.isFile())
            matches.append(info.absoluteFilePath());
    }
    matches.removeDuplicates();
    std::sort(matches.begin(), matches.end());
    if (matches.size() > MaxIncludeMatches)
        return std::nullopt;
    return matches;
}

bool parseConfigFile(ParseState &state, const QByteArray &bytes, const QString &sourcePath, int depth)
{
    if (depth > MaxIncludeDepth) {
        appendOmission(state, QStringLiteral("Include nesting depth limit reached"));
        return false;
    }
    if (state.totalFiles >= MaxIncludeFiles || bytes.size() > MaxBytes - state.totalBytes) {
        appendOmission(state, QStringLiteral("OpenSSH config include size or file-count limit reached"));
        return false;
    }
    QString canonicalPath;
    if (!sourcePath.isEmpty()) {
        const QFileInfo info{sourcePath};
        canonicalPath = info.canonicalFilePath();
        if (canonicalPath.isEmpty())
            canonicalPath = info.absoluteFilePath();
        if (state.includeStack.contains(canonicalPath)) {
            appendOmission(state, QStringLiteral("OpenSSH config include cycle detected"));
            return false;
        }
        state.includeStack.append(canonicalPath);
    }
    ++state.totalFiles;
    state.totalBytes += bytes.size();
    state.sourceFingerprints.append({canonicalPath, QCryptographicHash::hash(bytes, QCryptographicHash::Sha256)});
    if (bytes.isEmpty()) {
        if (!sourcePath.isEmpty())
            state.includeStack.removeLast();
        return true;
    }
    QByteArray utf8 = bytes;
    if (utf8.startsWith("\xef\xbb\xbf"))
        utf8.remove(0, 3);
    const QString text = QString::fromUtf8(utf8);
    if (text.toUtf8() != utf8 || text.contains(QChar::Null)) {
        appendOmission(state, QStringLiteral("OpenSSH config file with invalid UTF-8 was skipped"));
        if (!sourcePath.isEmpty())
            state.includeStack.removeLast();
        return false;
    }

    const auto lines = text.split(QLatin1Char('\n'));
    if (lines.size() > MaxLines - state.totalLines) {
        appendOmission(state, QStringLiteral("OpenSSH config line-count limit reached"));
        if (!sourcePath.isEmpty())
            state.includeStack.removeLast();
        return false;
    }
    state.totalLines += lines.size();
    for (qsizetype lineIndex = 0; lineIndex < lines.size(); ++lineIndex) {
        QString line = lines.at(lineIndex);
        const SourceLocation location{canonicalPath, lineIndex + 1};
        if (line.endsWith(QLatin1Char('\r')))
            line.chop(1);
        const auto tokens = configTokens(QStringView(line));
        if (!tokens) {
            state.config.omitted.append(QStringLiteral("malformed OpenSSH config lines (not evaluated)"));
            continue;
        }
        if (tokens->isEmpty())
            continue;
        QString key = tokens->first();
        QStringList values = tokens->mid(1);
        const auto equals = key.indexOf(QLatin1Char('='));
        if (equals >= 0) {
            const QString inlineValue = key.mid(equals + 1);
            key = key.left(equals);
            if (!inlineValue.isEmpty())
                values.prepend(inlineValue);
        }
        if (!values.isEmpty() && values.first().startsWith(QLatin1Char('='))) {
            if (values.first().size() == 1)
                values.removeFirst();
            else
                values[0].remove(0, 1);
        }
        key = key.toCaseFolded();
        if (key == QLatin1String("host")) {
            if (values.isEmpty()) {
                state.activeRule = -1;
                state.inMatchBlock = false;
                state.config.omitted.append(QStringLiteral("Host blocks without patterns (not imported)"));
                continue;
            }
            Rule rule;
            rule.patterns = values;
            state.config.rules.append(rule);
            state.activeRule = state.config.rules.size() - 1;
            state.inMatchBlock = false;
            for (const auto &pattern : values) {
                if (concreteAlias(pattern) && !state.config.aliases.contains(pattern, Qt::CaseInsensitive)) {
                    state.config.aliases.append(pattern);
                    if (state.config.aliases.size() > MaxHosts) {
                        if (!sourcePath.isEmpty())
                            state.includeStack.removeLast();
                        return false;
                    }
                }
            }
            continue;
        }
        if (key == QLatin1String("match")) {
            state.activeRule = -1;
            state.inMatchBlock = true;
            state.config.omitted.append(QStringLiteral("Match conditions (including exec) are not evaluated"));
            continue;
        }
        if (key == QLatin1String("include")) {
            if (state.inMatchBlock) {
                state.config.omitted.append(QStringLiteral("Include directives inside Match blocks are not evaluated"));
                continue;
            }
            if (values.isEmpty()) {
                appendOmission(state, QStringLiteral("Include directives without a path are not expanded"));
                continue;
            }
            for (const auto &includePath : values) {
                const auto matches = expandIncludePath(includePath);
                if (!matches) {
                    appendOmission(state, QStringLiteral("Include paths with dynamic tokens or excessive globs are not expanded"));
                    continue;
                }
                if (matches->isEmpty()) {
                    appendOmission(state, QStringLiteral("OpenSSH config include file was not found"));
                    continue;
                }
                for (const auto &matchedPath : *matches) {
                    QFile includedFile{matchedPath};
                    if (!includedFile.open(QIODevice::ReadOnly) || includedFile.size() > MaxBytes - state.totalBytes) {
                        appendOmission(state, QStringLiteral("OpenSSH config include file could not be read within limits"));
                        continue;
                    }
                    const QByteArray includedBytes = includedFile.readAll();
                    if (includedFile.error() != QFileDevice::NoError) {
                        appendOmission(state, QStringLiteral("OpenSSH config include file could not be read within limits"));
                        continue;
                    }
                    parseConfigFile(state, includedBytes, matchedPath, depth + 1);
                }
            }
            continue;
        }
        if (state.activeRule < 0 || state.inMatchBlock)
            continue;
        if (values.isEmpty()) {
            state.config.rules[state.activeRule].omitted.append(QStringLiteral("options.%1 (missing value)").arg(key));
            continue;
        }
        const bool forwarding = key == QLatin1String("localforward") || key == QLatin1String("remoteforward");
        const bool dynamicForward = key == QLatin1String("dynamicforward");
        if ((forwarding && values.size() > 2) || (dynamicForward && values.size() != 1)) {
            state.config.rules[state.activeRule].omitted.append(QStringLiteral("options.%1 (unsupported forwarding form)").arg(key));
            continue;
        }
        auto &fieldValues = state.config.rules[state.activeRule].values[key];
        if (fieldValues.size() >= MaxValuesPerField) {
            state.config.rules[state.activeRule].omitted.append(QStringLiteral("options.%1 (too many values)").arg(key));
            continue;
        }
        static const QSet<QString> repeatable{QStringLiteral("identityfile"),
                                              QStringLiteral("certificatefile"),
                                              QStringLiteral("localforward"),
                                              QStringLiteral("remoteforward"),
                                              QStringLiteral("dynamicforward"),
                                              QStringLiteral("userknownhostsfile"),
                                              QStringLiteral("globalknownhostsfile")};
        if (repeatable.contains(key)) {
            const bool knownHostFileList = key == QLatin1String("userknownhostsfile")
                || key == QLatin1String("globalknownhostsfile");
            if (knownHostFileList && !fieldValues.isEmpty())
                continue;
            const QStringList fieldValuesToAppend = key == QLatin1String("userknownhostsfile")
                    || key == QLatin1String("globalknownhostsfile")
                ? values : QStringList{values.first()};
            for (const auto &fieldValue : fieldValuesToAppend) {
                if (!fieldValues.contains(fieldValue)) {
                    if (fieldValues.size() >= MaxValuesPerField) {
                        state.config.rules[state.activeRule].omitted.append(
                            QStringLiteral("options.%1 (too many values)").arg(key));
                        break;
                    }
                    fieldValues.append(fieldValue);
                    state.config.rules[state.activeRule].multipleSources[key].append(location);
                }
            }
        } else if (fieldValues.isEmpty()) {
            fieldValues.append(values.first());
            state.config.rules[state.activeRule].singleSources.insert(key, location);
        }
        if (forwarding && values.size() == 2)
            fieldValues.last() += QLatin1Char(' ') + values.at(1);
    }
    if (!sourcePath.isEmpty())
        state.includeStack.removeLast();
    return true;
}

Config parseConfig(const QByteArray &bytes, const QString &sourcePath)
{
    ParseState state;
    Rule defaults;
    defaults.patterns = {QStringLiteral("*")};
    state.config.rules.append(defaults);
    parseConfigFile(state, bytes, sourcePath, 0);
    QCryptographicHash sourceRevision{QCryptographicHash::Sha256};
    for (const auto &[path, digest] : state.sourceFingerprints) {
        sourceRevision.addData(path.toUtf8());
        static constexpr char separator = '\0';
        sourceRevision.addData(QByteArrayView{&separator, 1});
        sourceRevision.addData(digest);
    }
    state.config.sourceRevision = QString::fromLatin1(sourceRevision.result().toHex());
    return state.config;
}

EffectiveHost effectiveHost(const Config &config, const QString &alias)
{
    EffectiveHost result;
    static const QSet<QString> repeatable{QStringLiteral("identityfile"),
                                          QStringLiteral("certificatefile"),
                                          QStringLiteral("localforward"),
                                          QStringLiteral("remoteforward"),
                                          QStringLiteral("dynamicforward"),
                                          QStringLiteral("userknownhostsfile"),
                                          QStringLiteral("globalknownhostsfile")};
    static const QSet<QString> supported{
        QStringLiteral("hostname"),
        QStringLiteral("user"),
        QStringLiteral("port"),
        QStringLiteral("identityfile"),
        QStringLiteral("certificatefile"),
        QStringLiteral("proxyjump"),
        QStringLiteral("proxycommand"),
        QStringLiteral("forwardagent"),
        QStringLiteral("forwardx11"),
        QStringLiteral("forwardx11trusted"),
        QStringLiteral("localforward"),
        QStringLiteral("remoteforward"),
        QStringLiteral("dynamicforward"),
        QStringLiteral("serveraliveinterval"),
        QStringLiteral("serveralivecountmax"),
        QStringLiteral("connecttimeout"),
        QStringLiteral("preferredauthentications"),
        QStringLiteral("hostkeyalgorithms"),
        QStringLiteral("kexalgorithms"),
        QStringLiteral("ciphers"),
        QStringLiteral("macs"),
        QStringLiteral("identitiesonly"),
        QStringLiteral("compression"),
        QStringLiteral("tcpkeepalive"),
        QStringLiteral("exitonforwardfailure"),
        QStringLiteral("stricthostkeychecking"),
        QStringLiteral("localcommand"),
        QStringLiteral("remotecommand"),
        QStringLiteral("knownhostscommand"),
        QStringLiteral("userknownhostsfile"),
        QStringLiteral("globalknownhostsfile"),
        QStringLiteral("hostkeyalias"),
        QStringLiteral("identityagent"),
        QStringLiteral("requesttty"),
        QStringLiteral("controlmaster"),
        QStringLiteral("controlpath"),
        QStringLiteral("proxyusefdpass"),
    };
    for (const auto &rule : config.rules) {
        if (!ruleMatches(rule, alias))
            continue;
        result.omitted.append(rule.omitted);
        for (auto it = rule.values.cbegin(); it != rule.values.cend(); ++it) {
            const bool knownHostFileList = it.key() == QLatin1String("userknownhostsfile")
                || it.key() == QLatin1String("globalknownhostsfile");
            if (knownHostFileList) {
                if (!result.multiple.contains(it.key())) {
                    result.multiple.insert(it.key(), it.value());
                    result.multipleSources.insert(it.key(), rule.multipleSources.value(it.key()));
                }
                continue;
            }
            if (repeatable.contains(it.key())) {
                auto &destination = result.multiple[it.key()];
                const auto sources = rule.multipleSources.value(it.key());
                auto &destinationSources = result.multipleSources[it.key()];
                for (qsizetype index = 0; index < it.value().size(); ++index) {
                    const auto &value = it.value().at(index);
                    if (!destination.contains(value) && destination.size() < MaxValuesPerField) {
                        destination.append(value);
                        if (index < sources.size()) destinationSources.append(sources.at(index));
                    } else if (!destination.contains(value)) {
                        result.omitted.append(QStringLiteral("options.%1 (too many merged values)").arg(it.key()));
                    }
                }
            } else if (!result.single.contains(it.key()) && !it.value().isEmpty()) {
                result.single.insert(it.key(), it.value().first());
                if (rule.singleSources.contains(it.key()))
                    result.singleSources.insert(it.key(), rule.singleSources.value(it.key()));
            }
            if (!supported.contains(it.key()))
                result.omitted.append(QStringLiteral("options.%1 (not imported)").arg(it.key()));
        }
    }
    result.omitted.append(config.omitted);
    result.omitted.removeDuplicates();
    return result;
}

std::optional<qint64> integerOption(const QString &value, qint64 minimum, qint64 maximum)
{
    bool valid = false;
    const qint64 result = value.toLongLong(&valid);
    return valid && result >= minimum && result <= maximum ? std::optional<qint64>{result} : std::nullopt;
}

bool yes(const QString &value)
{
    return value.compare(QLatin1String("yes"), Qt::CaseInsensitive) == 0;
}

bool validBoolean(const QString &value)
{
    return yes(value) || value.compare(QLatin1String("no"), Qt::CaseInsensitive) == 0;
}

QStringList optionValues(const EffectiveHost &host, const QString &name)
{
    return host.multiple.value(name);
}

QString optionValue(const EffectiveHost &host, const QString &name)
{
    return host.single.value(name);
}

QString sshDestination(const EffectiveHost &host, const QString &alias, bool *omittedDetails = nullptr)
{
    const QString target = optionValue(host, QStringLiteral("hostname"));
    const QString hostname = target.isEmpty() ? alias : target;
    if (!safeHostToken(hostname))
        return {};
    const QString user = optionValue(host, QStringLiteral("user"));
    if (!user.isEmpty() && !safeHostToken(user, 128))
        return {};
    const QString portText = optionValue(host, QStringLiteral("port"));
    const auto port = portText.isEmpty() ? std::optional<qint64>{22} : integerOption(portText, 1, 65535);
    if (!port)
        return {};
    if (omittedDetails) {
        *omittedDetails = !optionValues(host, QStringLiteral("identityfile")).isEmpty() || !optionValue(host, QStringLiteral("proxycommand")).isEmpty();
    }
    QString destination = user.isEmpty() ? hostname : user + QLatin1Char('@') + hostname;
    if (*port != 22) {
        if (hostname.contains(QLatin1Char(':')) && !hostname.startsWith(QLatin1Char('[')))
            destination = user.isEmpty() ? QStringLiteral("[%1]").arg(hostname) : QStringLiteral("%1@[%2]").arg(user, hostname);
        destination += QLatin1Char(':') + QString::number(*port);
    }
    return destination;
}

std::optional<QStringList>
resolvedJumpChain(const QString &jumpSetting, const QMap<QString, EffectiveHost> &hosts, QSet<QString> &visited, int depth, QStringList &omitted)
{
    if (depth >= 8)
        return std::nullopt;
    QStringList result;
    const auto jumps = jumpSetting.split(QLatin1Char(','), Qt::SkipEmptyParts);
    if (jumps.isEmpty() || jumps.size() > 8)
        return std::nullopt;
    for (const auto &jump : jumps) {
        if (jump == QLatin1String("none"))
            continue;
        if (!safeText(jump, 512) || jump.contains(QLatin1Char(' ')) || jump.contains(QLatin1Char('$')) || jump.contains(QLatin1Char('%')))
            return std::nullopt;
        const auto host = hosts.constFind(jump.toCaseFolded());
        if (host == hosts.cend()) {
            result.append(jump);
            continue;
        }
        const QString key = jump.toCaseFolded();
        if (visited.contains(key))
            return std::nullopt;
        visited.insert(key);
        const auto next = optionValue(host.value(), QStringLiteral("proxyjump"));
        if (!next.isEmpty()) {
            const auto nested = resolvedJumpChain(next, hosts, visited, depth + 1, omitted);
            if (!nested)
                return std::nullopt;
            result.append(*nested);
        }
        bool hasHopSpecificDetails = false;
        const auto destination = sshDestination(host.value(), jump, &hasHopSpecificDetails);
        if (destination.isEmpty())
            return std::nullopt;
        if (hasHopSpecificDetails)
            omitted.append(QStringLiteral("ProxyJump hop-specific keys and proxy command settings (not portable to one SSH launch)"));
        result.append(destination);
        visited.remove(key);
    }
    return result;
}

void addOption(LaunchSettings &launch, const QString &name, const QString &value)
{
    launch.command << QStringLiteral("-o") << name + QLatin1Char('=') + value;
}

QStringList forwardingArguments(const EffectiveHost &host, const QString &field, const QString &switchName, bool twoValues, QStringList &omitted)
{
    QStringList result;
    for (const auto &setting : optionValues(host, field)) {
        const auto parts = setting.split(QLatin1Char(' '), Qt::SkipEmptyParts);
        if ((!twoValues && parts.size() != 1) || (twoValues && (parts.isEmpty() || parts.size() > 2))) {
            omitted.append(QStringLiteral("options.%1 (unsupported forwarding form)").arg(field));
            continue;
        }
        const QString specification = twoValues && parts.size() == 2 ? parts.at(0) + QLatin1Char(':') + parts.at(1) : parts.first();
        if (!safeOptionValue(specification) || specification.startsWith(QLatin1Char('-'))) {
            omitted.append(QStringLiteral("options.%1 (unsafe forwarding value)").arg(field));
            continue;
        }
        result << switchName << specification;
    }
    return result;
}

void appendRouteDetail(OpenSshConfigImport &result, const QString &name, const QString &value,
                       const SourceLocation *source, const QString &defaultSource = {})
{
    const QString sourceText = source && !source->file.isEmpty()
        ? QStringLiteral("%1:%2").arg(source->file).arg(source->line)
        : defaultSource;
    result.routeDetails.append(QVariantMap{{QStringLiteral("name"), name},
        {QStringLiteral("value"), value}, {QStringLiteral("source"), sourceText}});
}

const SourceLocation *singleSource(const EffectiveHost &host, const QString &key)
{
    const auto it = host.singleSources.constFind(key);
    return it == host.singleSources.cend() ? nullptr : &it.value();
}

std::optional<QString> resolveKnownHostPath(const QString &value, const QString &alias, const QString &hostname,
                                            const std::optional<qint64> &port, const QString &remoteUser)
{
    if (!safeOptionValue(value) || value == QLatin1String("none") || value.contains(QLatin1Char('$'))) return std::nullopt;
    const LocalUserAccount localAccount = localUserAccount();
    const QString &localUser = localAccount.name;
    const QString &localHome = localAccount.home;
    QString expanded;
    expanded.reserve(value.size() + localHome.size());
    for (qsizetype index = 0; index < value.size(); ++index) {
        const QChar current = value.at(index);
        if (current != QLatin1Char('%')) {
            expanded.append(current);
            continue;
        }
        if (++index >= value.size()) return std::nullopt;
        const QChar token = value.at(index);
        if (token == QLatin1Char('%')) expanded.append(QLatin1Char('%'));
        else if (token == QLatin1Char('d')) expanded.append(localHome);
        else if (token == QLatin1Char('h')) expanded.append(hostname);
        else if (token == QLatin1Char('n')) expanded.append(alias);
        else if (token == QLatin1Char('p') && port) expanded.append(QString::number(*port));
        else if (token == QLatin1Char('r') && !remoteUser.isEmpty()) expanded.append(remoteUser);
        else if (token == QLatin1Char('u') && !localUser.isEmpty()) expanded.append(localUser);
        else return std::nullopt;
    }
    if (expanded == QLatin1String("~")) expanded = localHome;
    else if (expanded.startsWith(QStringLiteral("~/"))) expanded = QDir(localHome).filePath(expanded.mid(2));
    if (!QDir::isAbsolutePath(expanded)) return std::nullopt;
    return QDir::cleanPath(expanded);
}

void appendRepeatedRouteDetails(OpenSshConfigImport &result, const EffectiveHost &host, const QString &key,
                                const QString &label)
{
    const auto values = optionValues(host, key);
    const auto sources = host.multipleSources.value(key);
    for (qsizetype index = 0; index < values.size(); ++index) {
        const auto value = values.at(index);
        const bool safe = safeOptionValue(value) && !value.contains(QLatin1Char('$')) && !value.contains(QLatin1Char('%'));
        appendRouteDetail(result, label, safe ? value : i18n("Configured value omitted from preview"),
                          index < sources.size() ? &sources.at(index) : nullptr);
    }
}

void appendKnownHostFileDetails(OpenSshConfigImport &result, const EffectiveHost &host, const QString &key,
                                const QString &label, const QString &alias, const QString &hostname,
                                const std::optional<qint64> &port, const QString &remoteUser)
{
    const auto values = optionValues(host, key);
    const auto sources = host.multipleSources.value(key);
    for (qsizetype index = 0; index < values.size(); ++index) {
        const QString value = values.at(index);
        const auto reviewPath = resolveKnownHostPath(value, alias, hostname, port, remoteUser);
        const bool disabled = safeOptionValue(value) && value == QLatin1String("none");
        const bool displayable = disabled || reviewPath.has_value();
        appendRouteDetail(result, label, displayable ? value : i18n("Configured value omitted from preview"),
                          index < sources.size() ? &sources.at(index) : nullptr);
        auto detail = result.routeDetails.takeLast().toMap();
        if (reviewPath) detail.insert(QStringLiteral("reviewPath"), *reviewPath);
        detail.insert(QStringLiteral("trustSetting"), key);
        result.routeDetails.append(detail);
    }
}

std::optional<OpenSshConfigImport> buildHost(const QString &alias, const QMap<QString, EffectiveHost> &hosts)
{
    const auto effective = hosts.value(alias.toCaseFolded());
    const QString target = optionValue(effective, QStringLiteral("hostname"));
    const QString hostname = target.isEmpty() ? alias : target;
    if (!safeHostToken(hostname))
        return std::nullopt;

    OpenSshConfigImport result;
    result.alias = alias;
    result.omittedFields.append(effective.omitted);
    appendRouteDetail(result, i18n("Destination"), hostname,
                      target.isEmpty() ? nullptr : singleSource(effective, QStringLiteral("hostname")),
                      target.isEmpty() ? i18n("Host alias") : QString{});
    const QString user = optionValue(effective, QStringLiteral("user"));
    const bool validUser = user.isEmpty() || safeHostToken(user, 128);
    appendRouteDetail(result, i18n("SSH user"), user.isEmpty() ? i18n("Current local user")
                      : validUser ? user : i18n("Configured value omitted from preview"),
                      singleSource(effective, QStringLiteral("user")),
                      user.isEmpty() ? i18n("OpenSSH default") : QString{});
    const QString portText = optionValue(effective, QStringLiteral("port"));
    const auto effectivePort = portText.isEmpty() ? std::optional<qint64>{22} : integerOption(portText, 1, 65535);
    result.portResolved = effectivePort.has_value();
    if (effectivePort) result.port = static_cast<int>(*effectivePort);
    appendRouteDetail(result, i18n("SSH port"), effectivePort ? QString::number(*effectivePort)
                      : i18n("Configured value omitted from preview"),
                      singleSource(effective, QStringLiteral("port")),
                      portText.isEmpty() ? i18n("OpenSSH default") : QString{});
    const QString jumpSetting = optionValue(effective, QStringLiteral("proxyjump"));
    QString jumpRoute = i18n("Direct");
    if (!jumpSetting.isEmpty() && jumpSetting != QLatin1String("none")) {
        QSet<QString> visited{alias.toCaseFolded()};
        QStringList ignored;
        const auto chain = resolvedJumpChain(jumpSetting, hosts, visited, 0, ignored);
        jumpRoute = chain && !chain->isEmpty() ? chain->join(QStringLiteral(" → "))
                                               : i18n("Configured jump route is not supported by this review");
    }
    appendRouteDetail(result, i18n("Jump route"), jumpRoute,
                      singleSource(effective, QStringLiteral("proxyjump")),
                      jumpSetting.isEmpty() || jumpSetting == QLatin1String("none") ? i18n("OpenSSH default") : QString{});

    const QList<QPair<QString, QString>> routeOptions{
        {QStringLiteral("serveraliveinterval"), i18n("Server alive interval")},
        {QStringLiteral("serveralivecountmax"), i18n("Server alive count")},
        {QStringLiteral("connecttimeout"), i18n("Connection timeout")},
        {QStringLiteral("preferredauthentications"), i18n("Authentication preference")},
        {QStringLiteral("hostkeyalgorithms"), i18n("Host key algorithms")},
        {QStringLiteral("kexalgorithms"), i18n("Key exchange algorithms")},
        {QStringLiteral("ciphers"), i18n("Ciphers")},
        {QStringLiteral("macs"), i18n("MACs")},
        {QStringLiteral("identitiesonly"), i18n("Identities only")},
        {QStringLiteral("compression"), i18n("Compression")},
        {QStringLiteral("tcpkeepalive"), i18n("TCP keepalive")},
        {QStringLiteral("exitonforwardfailure"), i18n("Exit on forward failure")},
        {QStringLiteral("stricthostkeychecking"), i18n("Host key policy")},
        {QStringLiteral("forwardagent"), i18n("Agent forwarding")},
        {QStringLiteral("forwardx11"), i18n("X11 forwarding")},
        {QStringLiteral("forwardx11trusted"), i18n("Trusted X11 forwarding")},
    };
    for (const auto &[key, label] : routeOptions) {
        const auto value = optionValue(effective, key);
        if (!value.isEmpty())
            appendRouteDetail(result, label, safeOptionValue(value, 1024) ? value : i18n("Configured value omitted from preview"),
                              singleSource(effective, key));
    }
    const QString hostKeyAlias = optionValue(effective, QStringLiteral("hostkeyalias"));
    result.hostKeyAlias = safeHostToken(hostKeyAlias) ? hostKeyAlias : QString{};
    result.userKnownHostsConfigured = !optionValues(effective, QStringLiteral("userknownhostsfile")).isEmpty();
    result.globalKnownHostsConfigured = !optionValues(effective, QStringLiteral("globalknownhostsfile")).isEmpty();
    if (!hostKeyAlias.isEmpty())
        appendRouteDetail(result, i18n("Host key alias"), safeHostToken(hostKeyAlias) ? hostKeyAlias
                          : i18n("Configured value omitted from preview"),
                          singleSource(effective, QStringLiteral("hostkeyalias")));
    const QString localUser = localUserAccount().name;
    const QString remoteUser = validUser ? (user.isEmpty() ? localUser : user) : QString{};
    appendKnownHostFileDetails(result, effective, QStringLiteral("userknownhostsfile"), i18n("User known-hosts file"),
                               alias, hostname, effectivePort, remoteUser);
    appendKnownHostFileDetails(result, effective, QStringLiteral("globalknownhostsfile"), i18n("Global known-hosts file"),
                               alias, hostname, effectivePort, remoteUser);
    appendRepeatedRouteDetails(result, effective, QStringLiteral("identityfile"), i18n("Identity file"));
    appendRepeatedRouteDetails(result, effective, QStringLiteral("certificatefile"), i18n("Certificate file"));
    appendRepeatedRouteDetails(result, effective, QStringLiteral("localforward"), i18n("Local forward"));
    appendRepeatedRouteDetails(result, effective, QStringLiteral("remoteforward"), i18n("Remote forward"));
    appendRepeatedRouteDetails(result, effective, QStringLiteral("dynamicforward"), i18n("Dynamic forward"));
    const QList<QPair<QString, QString>> nonExecutableOptions{
        {QStringLiteral("proxycommand"), i18n("ProxyCommand")},
        {QStringLiteral("localcommand"), i18n("LocalCommand")},
        {QStringLiteral("remotecommand"), i18n("RemoteCommand")},
        {QStringLiteral("knownhostscommand"), i18n("KnownHostsCommand")},
    };
    for (const auto &[key, label] : nonExecutableOptions) {
        if (!optionValue(effective, key).isEmpty())
            appendRouteDetail(result, label, i18n("Configured; not run or imported"), singleSource(effective, key));
    }
    result.routeLimitations = {
        i18n("This review resolves the selected user config and supported static Include files."),
        i18n("Only known-host path tokens resolved from the reviewed alias, host, port, username, and local home are expanded. Other tokens, environment variables, system-wide config, hostname canonicalization, and Match conditions are not evaluated."),
        i18n("Known-host paths and HostKeyAlias are shown for manual review but are not transferred into imported sessions.")
    };
    result.launch.command = {QStringLiteral("ssh"), QStringLiteral("-F"), QProcess::nullDevice()};
    if (!target.isEmpty())
        addOption(result.launch, QStringLiteral("HostName"), target);
    if (!user.isEmpty()) {
        if (!safeHostToken(user, 128))
            result.omittedFields.append(QStringLiteral("options.user (unsafe value)"));
        else
            result.launch.command << QStringLiteral("-l") << user;
    }
    if (!portText.isEmpty()) {
        const auto port = integerOption(portText, 1, 65535);
        if (!port)
            result.omittedFields.append(QStringLiteral("options.port (outside supported range)"));
        else if (*port != 22)
            result.launch.command << QStringLiteral("-p") << QString::number(*port);
    }
    for (const auto &path : optionValues(effective, QStringLiteral("identityfile"))) {
        if (path == QLatin1String("none"))
            continue;
        if (!safeOptionValue(path) || path.contains(QLatin1Char('$')) || path.contains(QLatin1Char('%')))
            result.omittedFields.append(QStringLiteral("options.identityfile (tokenized or unsafe path)"));
        else
            result.launch.command << QStringLiteral("-i") << path;
    }
    for (const auto &path : optionValues(effective, QStringLiteral("certificatefile"))) {
        if (path == QLatin1String("none"))
            continue;
        if (!safeOptionValue(path) || path.contains(QLatin1Char('$')) || path.contains(QLatin1Char('%')))
            result.omittedFields.append(QStringLiteral("options.certificatefile (tokenized or unsafe path)"));
        else
            addOption(result.launch, QStringLiteral("CertificateFile"), path);
    }
    if (!jumpSetting.isEmpty() && jumpSetting != QLatin1String("none")) {
        QSet<QString> visited{alias.toCaseFolded()};
        const auto chain = resolvedJumpChain(jumpSetting, hosts, visited, 0, result.omittedFields);
        if (chain && !chain->isEmpty())
            result.launch.command << QStringLiteral("-J") << chain->join(QLatin1Char(','));
        else
            result.omittedFields.append(QStringLiteral("options.proxyjump (invalid or cyclic jump chain)"));
    }
    const QString forwardAgent = optionValue(effective, QStringLiteral("forwardagent"));
    if (validBoolean(forwardAgent) && yes(forwardAgent))
        result.launch.command.append(QStringLiteral("-A"));
    else if (!forwardAgent.isEmpty() && !validBoolean(forwardAgent))
        result.omittedFields.append(QStringLiteral("options.forwardagent (expected yes or no)"));
    const QString forwardX11 = optionValue(effective, QStringLiteral("forwardx11"));
    const QString trustedX11 = optionValue(effective, QStringLiteral("forwardx11trusted"));
    if (!forwardX11.isEmpty() && !validBoolean(forwardX11))
        result.omittedFields.append(QStringLiteral("options.forwardx11 (expected yes or no)"));
    else if (yes(forwardX11))
        result.launch.command.append(yes(trustedX11) ? QStringLiteral("-Y") : QStringLiteral("-X"));
    if (!trustedX11.isEmpty() && !validBoolean(trustedX11))
        result.omittedFields.append(QStringLiteral("options.forwardx11trusted (expected yes or no)"));
    result.launch.command.append(forwardingArguments(effective, QStringLiteral("localforward"), QStringLiteral("-L"), true, result.omittedFields));
    result.launch.command.append(forwardingArguments(effective, QStringLiteral("remoteforward"), QStringLiteral("-R"), true, result.omittedFields));
    result.launch.command.append(forwardingArguments(effective, QStringLiteral("dynamicforward"), QStringLiteral("-D"), false, result.omittedFields));

    const QList<QPair<QString, QString>> positiveIntegers{
        {QStringLiteral("serveraliveinterval"), QStringLiteral("ServerAliveInterval")},
        {QStringLiteral("serveralivecountmax"), QStringLiteral("ServerAliveCountMax")},
        {QStringLiteral("connecttimeout"), QStringLiteral("ConnectTimeout")},
    };
    for (const auto &[source, targetOption] : positiveIntegers) {
        const QString value = optionValue(effective, source);
        if (value.isEmpty())
            continue;
        const auto number = integerOption(value, 0, source == QLatin1String("serveralivecountmax") ? 255 : 86400);
        if (!number)
            result.omittedFields.append(QStringLiteral("options.%1 (outside supported range)").arg(source));
        else
            addOption(result.launch, targetOption, QString::number(*number));
    }
    const QList<QPair<QString, QString>> stringOptions{
        {QStringLiteral("preferredauthentications"), QStringLiteral("PreferredAuthentications")},
        {QStringLiteral("hostkeyalgorithms"), QStringLiteral("HostKeyAlgorithms")},
        {QStringLiteral("kexalgorithms"), QStringLiteral("KexAlgorithms")},
        {QStringLiteral("ciphers"), QStringLiteral("Ciphers")},
        {QStringLiteral("macs"), QStringLiteral("MACs")},
    };
    for (const auto &[source, targetOption] : stringOptions) {
        const QString value = optionValue(effective, source);
        if (value.isEmpty())
            continue;
        if (!safeOptionValue(value, 1024) || value.startsWith(QLatin1Char('-')))
            result.omittedFields.append(QStringLiteral("options.%1 (unsafe value)").arg(source));
        else
            addOption(result.launch, targetOption, value);
    }
    const QList<QPair<QString, QString>> booleanOptions{
        {QStringLiteral("identitiesonly"), QStringLiteral("IdentitiesOnly")},
        {QStringLiteral("tcpkeepalive"), QStringLiteral("TCPKeepAlive")},
        {QStringLiteral("exitonforwardfailure"), QStringLiteral("ExitOnForwardFailure")},
        {QStringLiteral("stricthostkeychecking"), QStringLiteral("StrictHostKeyChecking")},
    };
    for (const auto &[source, targetOption] : booleanOptions) {
        const QString value = optionValue(effective, source);
        if (value.isEmpty())
            continue;
        if (source == QLatin1String("stricthostkeychecking")
            && (value.compare(QLatin1String("ask"), Qt::CaseInsensitive) == 0 || value.compare(QLatin1String("accept-new"), Qt::CaseInsensitive) == 0))
            addOption(result.launch, targetOption, value.toLower());
        else if (!validBoolean(value))
            result.omittedFields.append(QStringLiteral("options.%1 (expected yes or no)").arg(source));
        else
            addOption(result.launch, targetOption, yes(value) ? QStringLiteral("yes") : QStringLiteral("no"));
    }
    if (yes(optionValue(effective, QStringLiteral("compression"))))
        result.launch.command.append(QStringLiteral("-C"));
    else if (!optionValue(effective, QStringLiteral("compression")).isEmpty() && !validBoolean(optionValue(effective, QStringLiteral("compression"))))
        result.omittedFields.append(QStringLiteral("options.compression (expected yes or no)"));

    static const QSet<QString> safetySensitive{
        QStringLiteral("proxycommand"),
        QStringLiteral("localcommand"),
        QStringLiteral("remotecommand"),
        QStringLiteral("knownhostscommand"),
        QStringLiteral("userknownhostsfile"),
        QStringLiteral("globalknownhostsfile"),
        QStringLiteral("hostkeyalias"),
        QStringLiteral("identityagent"),
        QStringLiteral("requesttty"),
        QStringLiteral("controlmaster"),
        QStringLiteral("controlpath"),
        QStringLiteral("proxyusefdpass"),
    };
    for (const auto &key : safetySensitive) {
        if (!optionValue(effective, key).isEmpty() || !optionValues(effective, key).isEmpty())
            result.omittedFields.append(QStringLiteral("options.%1 (not imported or executed)").arg(key));
    }
    result.omittedFields.append(QStringLiteral("custom known-host trust files and keychain records (not transferred)"));
    result.omittedFields.removeDuplicates();
    result.launch.command.append(hostname);
    if (!validateLaunchSettings(result.launch))
        return std::nullopt;
    return result;
}
}

std::optional<QList<OpenSshConfigImport>> parseOpenSshConfigImport(const QByteArray &bytes, const QString &sourcePath)
{
    const Config config = parseConfig(bytes, sourcePath);
    if (config.aliases.isEmpty())
        return std::nullopt;
    QMap<QString, EffectiveHost> effective;
    QStringList concreteHosts;
    for (const auto &alias : config.aliases) {
        const bool explicitlyMatched = std::any_of(config.rules.cbegin(), config.rules.cend(), [&alias](const Rule &rule) {
            const bool exactPattern = std::any_of(rule.patterns.cbegin(), rule.patterns.cend(), [&alias](const QString &pattern) {
                return !pattern.startsWith(QLatin1Char('!')) && pattern.compare(alias, Qt::CaseInsensitive) == 0;
            });
            return exactPattern && ruleMatches(rule, alias);
        });
        if (!explicitlyMatched)
            continue;
        effective.insert(alias.toCaseFolded(), effectiveHost(config, alias));
        concreteHosts.append(alias);
    }
    if (concreteHosts.isEmpty())
        return std::nullopt;
    QList<OpenSshConfigImport> profiles;
    for (const auto &alias : concreteHosts) {
        auto profile = buildHost(alias, effective);
        if (profile) {
            profile->sourceRevision = config.sourceRevision;
            profiles.append(*profile);
        }
    }
    return profiles.isEmpty() ? std::nullopt : std::optional<QList<OpenSshConfigImport>>{profiles};
}
}
