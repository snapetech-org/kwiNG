// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "TerminalSettings.h"
#include "../QuickSelectUrlTemplate.h"
#include <QuickSelectMatcher_p.h>
#include "ConfigSync_p.h"
#include "SettingsConstraints_p.h"
#include "TerminalColors.h"
#include "TitleFormat_p.h"

#include <KLocalizedString>
#include <KSharedConfig>
#include <KConfigGroup>
#include <QByteArray>
#include <QEvent>
#include <QFont>
#include <QFontDatabase>
#include <QFontInfo>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>
#include <QStyleHints>
#include <QStringView>

#include <algorithm>
#include <cmath>
#include <utility>

namespace Kwi
{
namespace
{
bool parseFontOptions(QStringView options, QFont *font = nullptr)
{
    static const QRegularExpression feature{QStringLiteral(R"(^([a-zA-Z0-9]{4})(?:\s*=\s*([0-9]+))?$)")};
    bool valid{true};

    for (auto option : options.tokenize(u',')) {
        option = option.trimmed();

        if (option.isEmpty()) {
            continue;
        }

        const auto match = feature.matchView(option);
        bool ok{true};
        const auto value = match.hasCaptured(2) ? match.capturedView(2).toUInt(&ok) : 1;

        if (!match.hasMatch() || !ok) {
            valid = false;
        } else if (font) {
            font->setFeature(*QFont::Tag::fromString(match.capturedView(1)), value);
        }
    }

    return valid;
}

bool isFixedWidthFamily(const QString &family)
{
    return family == QFontDatabase::systemFont(QFontDatabase::FixedFont).family() || QFontDatabase::isFixedPitch(family);
}
}

TerminalSettings::TerminalSettings(QObject *parent)
    : TerminalPreferences{KSharedConfig::openConfig(QStringLiteral("kwingterminalrc"), KConfig::NoGlobals), parent}
{
    qGuiApp->installEventFilter(this);
    connect(qGuiApp, &QGuiApplication::fontDatabaseChanged, this, &TerminalSettings::invalidateFixedWidthFonts);

    const auto changeSignals = {&TerminalPreferences::useSystemFontChanged,
                                &TerminalPreferences::fontFamilyChanged,
                                &TerminalPreferences::fontOptionsChanged,
                                &TerminalPreferences::fontPointSizeChanged,
                                &TerminalPreferences::overrideSystemFontSizeChanged,
                                &TerminalPreferences::colorSchemeChanged,
                                &TerminalPreferences::lightColorSchemeChanged,
                                &TerminalPreferences::darkColorSchemeChanged,
                                &TerminalPreferences::boldTextStyleChanged,
                                &TerminalPreferences::backgroundOpacityChanged,
                                &TerminalPreferences::inactivePaneDimChanged,
                                &TerminalPreferences::backgroundBlurChanged,
                                &TerminalPreferences::useDesktopWallpaperChanged,
                                &TerminalPreferences::showMenuBarChanged,
                                &TerminalPreferences::startInFocusModeChanged,
                                &TerminalPreferences::quickSelectPatternsChanged,
                                &TerminalPreferences::quickSelectAlphabetChanged,
                                &TerminalPreferences::paddingChanged,
                                &TerminalPreferences::tabBarPositionChanged,
                                &TerminalPreferences::tabRailWidthChanged,
                                &TerminalPreferences::autoHideTabBarChanged,
                                &TerminalPreferences::showTabStatusIconsChanged,
                                &TerminalPreferences::showPaneHeadersChanged,
                                &TerminalPreferences::showKeyToolBarChanged,
                                &TerminalPreferences::showScrollBarChanged,
                                &TerminalPreferences::autoHideScrollBarChanged,
                                &TerminalPreferences::useCustomWindowSizeChanged,
                                &TerminalPreferences::windowColumnsChanged,
                                &TerminalPreferences::windowRowsChanged,
                                &TerminalPreferences::scrollbackLinesChanged,
                                &TerminalPreferences::sixelScrollsRightChanged,
                                &TerminalPreferences::silenceSecondsChanged,
                                &TerminalPreferences::titleFormatChanged,
                                &TerminalPreferences::remoteTitleFormatChanged,
                                &TerminalPreferences::screenTitleModeChanged,
                                &TerminalPreferences::windowTitleFromApplicationChanged,
                                &TerminalPreferences::cursorStyleChanged,
                                &TerminalPreferences::cursorBlinkingChanged,
                                &TerminalPreferences::shortcutModeChanged,
                                &TerminalPreferences::openNewInstancesInTabsChanged,
                                &TerminalPreferences::quickTerminalScreenChanged,
                                &TerminalPreferences::quickTerminalWidthPercentChanged,
                                &TerminalPreferences::quickTerminalHeightPercentChanged,
                                &TerminalPreferences::quickTerminalHideOnFocusLossChanged,
                                &TerminalPreferences::autoRecoverWorkspacesChanged,
                                &TerminalPreferences::restoreLastLayoutOnStartupChanged,
                                &TerminalPreferences::confirmCloseRunningChanged,
                                &TerminalPreferences::confirmMultilinePasteChanged,
                                &TerminalPreferences::copyOnSelectChanged,
                                &TerminalPreferences::persistClipboardHistoryChanged,
                                &TerminalPreferences::persistCommandHistoryChanged,
                                &TerminalPreferences::visualBellChanged,
                                &TerminalPreferences::notifyOnBellChanged,
                                &TerminalPreferences::notifyOnActivityChanged,
                                &TerminalPreferences::notifyOnSilenceChanged,
                                &TerminalPreferences::notifyOnOutputWatchChanged,
                                &TerminalPreferences::notifyOnProcessExitChanged,
                                &TerminalPreferences::notifyOnCommandFailureChanged,
                                &TerminalPreferences::notifyOnCommandCompletionChanged,
                                &TerminalPreferences::notifyWhileFocusedChanged,
                                &TerminalPreferences::requireCtrlForLinksChanged};

    for (const auto signal : changeSignals) {
        // Every entry is a typed signal; Clazy cannot resolve the loop variable.
        connect(this, signal, this, &TerminalSettings::defaultsStateChanged); // clazy:exclude=connect-non-signal
    }

    connect(this, &TerminalPreferences::useSystemFontChanged, this, &TerminalPreferences::fontFamilyChanged);
    connect(this, &TerminalPreferences::useSystemFontChanged, this, &TerminalPreferences::fontPointSizeChanged);
    connect(this, &TerminalPreferences::overrideSystemFontSizeChanged, this, &TerminalPreferences::fontPointSizeChanged);
    connect(this, &TerminalSettings::fixedWidthFontsChanged, this, &TerminalPreferences::fontFamilyChanged);
    connect(this, &TerminalPreferences::fontFamilyChanged, this, &TerminalSettings::terminalFontChanged);
    connect(this, &TerminalPreferences::fontPointSizeChanged, this, &TerminalSettings::terminalFontChanged);
    connect(this, &TerminalPreferences::fontOptionsChanged, this, &TerminalSettings::terminalFontChanged);
    connect(this, &TerminalPreferences::colorSchemeChanged, this, &TerminalSettings::activeColorSchemeChanged);
    connect(this, &TerminalPreferences::lightColorSchemeChanged, this, &TerminalSettings::activeColorSchemeChanged);
    connect(this, &TerminalPreferences::darkColorSchemeChanged, this, &TerminalSettings::activeColorSchemeChanged);
    connect(qGuiApp->styleHints(), &QStyleHints::colorSchemeChanged, this, &TerminalSettings::activeColorSchemeChanged);
    connect(this, &TerminalPreferences::persistClipboardHistoryChanged, this, [this] {
        if (persistClipboardHistory()) {
            readClipboardHistoryFromDisk();
            writeClipboardHistoryToDisk();
        } else {
            eraseClipboardHistoryFromDisk();
        }
    });
    connect(this, &TerminalPreferences::persistCommandHistoryChanged, this, [this] {
        if (persistCommandHistory()) {
            readCommandHistoryFromDisk(true);
            writeCommandHistoryToDisk();
        } else {
            clearCommandHistory();
        }
    });

    read();
    readPalettePins();
    readRecentColorSchemes();
    readGroupInputCommandHistoryFromDisk();
    readSavedInputRecipientSetsFromDisk();
    if (persistClipboardHistory()) {
        readClipboardHistoryFromDisk();
    } else {
        eraseClipboardHistoryFromDisk();
    }
    if (persistCommandHistory()) {
        readCommandHistoryFromDisk();
    } else {
        eraseCommandHistoryFromDisk();
    }
    m_watcher = KConfigWatcher::create(sharedConfig());
    connect(m_watcher.data(), &KConfigWatcher::configChanged, this, [this] {
        read();
        readPalettePins();
        readRecentColorSchemes();
        readGroupInputCommandHistoryFromDisk();
        readSavedInputRecipientSetsFromDisk();
        if (persistCommandHistory()) readCommandHistoryFromDisk();
        Q_EMIT defaultsStateChanged();
    });
}

namespace {
constexpr qsizetype MaxPalettePins = 32;
constexpr qsizetype MaxRecentColorSchemes = 8;
constexpr qsizetype MaxClipboardHistoryEntries = 20;
constexpr qsizetype MaxClipboardHistoryCharacters = 32768;
constexpr qsizetype MaxCommandHistoryEntries = 200;
constexpr qsizetype MaxCommandHistoryCharacters = 4096;
constexpr qsizetype MaxGroupInputCommandHistoryEntries = 20;
constexpr qsizetype MaxGroupInputCommandHistoryCharacters = 1024;
constexpr qsizetype MaxSavedInputRecipientSets = 20;
constexpr qsizetype MaxSavedInputRecipientTargets = 256;
constexpr qsizetype MaxSavedInputRecipientTargetKeyCharacters = 4096;
constexpr qsizetype MaxCommandHistoryDirectoryCharacters = 4096;
constexpr qsizetype MaxCommandHistoryRemoteDirectoryCharacters = 4096;
constexpr qsizetype MaxCommandHistoryUserCharacters = 256;
constexpr qsizetype MaxCommandHistoryHostCharacters = 512;
constexpr qsizetype MaxEncodedCommandHistoryCharacters = 131072;
const QString CommandHistoryRecordPrefix = QStringLiteral("kwing-history-v1:");
const QString SavedInputRecipientSetPrefix = QStringLiteral("kwing-input-set-v1:");

QString safeHistoryScope(QString value, qsizetype maximum)
{
    if (value.size() > maximum) return {};
    for (const QChar character : value) {
        const auto category = character.category();
        if (character.isNull() || category == QChar::Other_Control || category == QChar::Other_Format) return {};
    }
    return value;
}

bool validPaletteId(const QString &id)
{
    // Persist identities only: built-in action object names and stable
    // preset IDs and hashed macro names, never query text, labels, terminal input or output.
    static const QRegularExpression pattern(QStringLiteral("^(?:[A-Za-z][A-Za-z0-9_]{0,95}|preset:[A-Za-z0-9_-]{1,100}|macro:[a-f0-9]{64})$"));
    return pattern.match(id).hasMatch();
}
}

void TerminalSettings::readPalettePins()
{
    const KConfigGroup group(sharedConfig(), QStringLiteral("ActionPalette"));
    QStringList pins;
    for (const auto &id : group.readEntry("PinnedActions", QStringList{})) {
        if (pins.size() >= MaxPalettePins) break;
        if (validPaletteId(id) && !pins.contains(id)) pins.append(id);
    }
    if (pins == m_palettePins) return;
    m_palettePins = pins;
    Q_EMIT palettePinsChanged();
}

void TerminalSettings::readRecentColorSchemes()
{
    const KConfigGroup group(sharedConfig(), QStringLiteral("Appearance"));
    QStringList recent;
    for (const auto &id : group.readEntry("RecentColorSchemes", QStringList{})) {
        if (recent.size() >= MaxRecentColorSchemes) break;
        if (isValidTerminalPalette(id) && !recent.contains(id)) recent.append(id);
    }
    if (recent == m_recentColorSchemes) return;
    m_recentColorSchemes = recent;
    Q_EMIT recentColorSchemesChanged();
}

void TerminalSettings::readClipboardHistoryFromDisk()
{
    const KConfigGroup group(sharedConfig(), QStringLiteral("ClipboardHistory"));
    QStringList history;
    for (const auto &entry : m_clipboardHistory) {
        if (history.size() >= MaxClipboardHistoryEntries) break;
        if (!entry.isEmpty() && entry.size() <= MaxClipboardHistoryCharacters && !history.contains(entry)) {
            history.append(entry);
        }
    }
    for (const auto &entry : group.readEntry("Entries", QStringList{})) {
        if (history.size() >= MaxClipboardHistoryEntries) break;
        if (!entry.isEmpty() && entry.size() <= MaxClipboardHistoryCharacters && !history.contains(entry)) {
            history.append(entry);
        }
    }
    if (history == m_clipboardHistory) return;
    m_clipboardHistory = history;
    Q_EMIT clipboardHistoryChanged();
}

void TerminalSettings::writeClipboardHistoryToDisk()
{
    if (!persistClipboardHistory()) return;
    KConfigGroup group(sharedConfig(), QStringLiteral("ClipboardHistory"));
    if (group.isEntryImmutable(QStringLiteral("Entries"))) return;
    group.writeEntry("Entries", m_clipboardHistory, KConfig::Persistent | KConfig::Notify);
    syncConfig(*sharedConfig());
}

void TerminalSettings::eraseClipboardHistoryFromDisk()
{
    KConfigGroup group(sharedConfig(), QStringLiteral("ClipboardHistory"));
    if (!group.hasKey(QStringLiteral("Entries")) || group.isEntryImmutable(QStringLiteral("Entries"))) return;
    group.deleteEntry(QStringLiteral("Entries"));
    syncConfig(*sharedConfig());
}

void TerminalSettings::rememberClipboardHistory(const QString &text)
{
    if (text.isEmpty() || text.size() > MaxClipboardHistoryCharacters) return;
    auto history = m_clipboardHistory;
    history.removeAll(text);
    history.prepend(text);
    while (history.size() > MaxClipboardHistoryEntries) history.removeLast();
    if (history == m_clipboardHistory) return;
    m_clipboardHistory = history;
    Q_EMIT clipboardHistoryChanged();
    writeClipboardHistoryToDisk();
}

void TerminalSettings::clearClipboardHistory()
{
    if (!m_clipboardHistory.isEmpty()) {
        m_clipboardHistory.clear();
        Q_EMIT clipboardHistoryChanged();
    }
    eraseClipboardHistoryFromDisk();
}

void TerminalSettings::readCommandHistoryFromDisk(bool includeMemory)
{
    const KConfigGroup group(sharedConfig(), QStringLiteral("CommandHistory"));
    QList<CommandHistoryRecord> history = includeMemory ? m_commandHistoryEntries : QList<CommandHistoryRecord>{};
    if (history.size() > MaxCommandHistoryEntries) history = history.mid(0, MaxCommandHistoryEntries);
    for (const auto &encoded : group.readEntry("Entries", QStringList{})) {
        if (history.size() >= MaxCommandHistoryEntries) break;
        CommandHistoryRecord record;
        bool decoded = false;
        if (encoded.startsWith(CommandHistoryRecordPrefix) && encoded.size() <= MaxEncodedCommandHistoryCharacters) {
            const auto payload = QByteArray::fromBase64(encoded.mid(CommandHistoryRecordPrefix.size()).toLatin1(), QByteArray::Base64UrlEncoding);
            QJsonParseError error;
            const auto document = QJsonDocument::fromJson(payload, &error);
            if (error.error == QJsonParseError::NoError && document.isObject()) {
                const auto object = document.object();
                const auto command = object.value(QStringLiteral("command"));
                if (object.value(QStringLiteral("version")).toInt() == 1 && command.isString()) {
                    record.command = command.toString();
                    record.directory = safeHistoryScope(object.value(QStringLiteral("directory")).toString(), MaxCommandHistoryDirectoryCharacters);
                    record.remoteDirectory = safeHistoryScope(object.value(QStringLiteral("remoteDirectory")).toString(), MaxCommandHistoryRemoteDirectoryCharacters);
                    record.sshUser = safeHistoryScope(object.value(QStringLiteral("sshUser")).toString(), MaxCommandHistoryUserCharacters);
                    record.sshHost = safeHistoryScope(object.value(QStringLiteral("sshHost")).toString(), MaxCommandHistoryHostCharacters);
                    decoded = true;
                }
            }
        }
        if (!decoded) record.command = encoded; // Read the former string-only format.
        if (!record.command.isEmpty() && record.command.size() <= MaxCommandHistoryCharacters) history.append(std::move(record));
    }
    if (history.size() == m_commandHistoryEntries.size()
        && std::equal(history.cbegin(), history.cend(), m_commandHistoryEntries.cbegin(), [](const auto &left, const auto &right) {
            return left.command == right.command && left.directory == right.directory && left.remoteDirectory == right.remoteDirectory
                && left.sshUser == right.sshUser && left.sshHost == right.sshHost;
        })) return;
    m_commandHistoryEntries = std::move(history);
    Q_EMIT commandHistoryChanged();
}

void TerminalSettings::writeCommandHistoryToDisk()
{
    if (!persistCommandHistory()) return;
    KConfigGroup group(sharedConfig(), QStringLiteral("CommandHistory"));
    if (group.isEntryImmutable(QStringLiteral("Entries"))) return;
    QStringList encoded;
    encoded.reserve(m_commandHistoryEntries.size());
    for (const auto &entry : m_commandHistoryEntries) {
        const QJsonObject object{{QStringLiteral("version"), 1}, {QStringLiteral("command"), entry.command},
            {QStringLiteral("directory"), entry.directory}, {QStringLiteral("remoteDirectory"), entry.remoteDirectory},
            {QStringLiteral("sshUser"), entry.sshUser},
            {QStringLiteral("sshHost"), entry.sshHost}};
        encoded.append(CommandHistoryRecordPrefix + QString::fromLatin1(
            QJsonDocument(object).toJson(QJsonDocument::Compact).toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals)));
    }
    group.writeEntry("Entries", encoded, KConfig::Persistent | KConfig::Notify);
    syncConfig(*sharedConfig());
}

void TerminalSettings::eraseCommandHistoryFromDisk()
{
    KConfigGroup group(sharedConfig(), QStringLiteral("CommandHistory"));
    if (!group.hasKey(QStringLiteral("Entries")) || group.isEntryImmutable(QStringLiteral("Entries"))) return;
    group.deleteEntry(QStringLiteral("Entries"));
    syncConfig(*sharedConfig());
}

QStringList TerminalSettings::commandHistory() const
{
    QStringList result;
    result.reserve(m_commandHistoryEntries.size());
    for (const auto &entry : m_commandHistoryEntries) result.append(entry.command);
    return result;
}

QVariantList TerminalSettings::commandHistoryEntries() const
{
    QVariantList result;
    result.reserve(m_commandHistoryEntries.size());
    for (const auto &entry : m_commandHistoryEntries) {
        result.append(QVariantMap{{QStringLiteral("command"), entry.command}, {QStringLiteral("directory"), entry.directory},
            {QStringLiteral("remoteDirectory"), entry.remoteDirectory}, {QStringLiteral("sshUser"), entry.sshUser},
            {QStringLiteral("sshHost"), entry.sshHost}});
    }
    return result;
}

void TerminalSettings::rememberCommandHistory(const QString &text, const QString &directory,
    const QString &sshUser, const QString &sshHost, const QString &remoteDirectory)
{
    if (text.isEmpty() || text.size() > MaxCommandHistoryCharacters) return;
    if (persistCommandHistory()) readCommandHistoryFromDisk();
    m_commandHistoryEntries.prepend({text, safeHistoryScope(directory, MaxCommandHistoryDirectoryCharacters),
        safeHistoryScope(remoteDirectory, MaxCommandHistoryRemoteDirectoryCharacters),
        safeHistoryScope(sshUser, MaxCommandHistoryUserCharacters), safeHistoryScope(sshHost, MaxCommandHistoryHostCharacters)});
    while (m_commandHistoryEntries.size() > MaxCommandHistoryEntries) m_commandHistoryEntries.removeLast();
    Q_EMIT commandHistoryChanged();
    writeCommandHistoryToDisk();
}

void TerminalSettings::clearCommandHistory()
{
    if (!m_commandHistoryEntries.isEmpty()) {
        m_commandHistoryEntries.clear();
        Q_EMIT commandHistoryChanged();
    }
    eraseCommandHistoryFromDisk();
}

void TerminalSettings::readGroupInputCommandHistoryFromDisk()
{
    const KConfigGroup group(sharedConfig(), QStringLiteral("GroupInputHistory"));
    QStringList history;
    for (const auto &entry : group.readEntry("Entries", QStringList{})) {
        if (history.size() >= MaxGroupInputCommandHistoryEntries) break;
        if (entry.isEmpty() || entry.size() > MaxGroupInputCommandHistoryCharacters
            || entry.contains(QLatin1Char('\n')) || entry.contains(QLatin1Char('\r')) || entry.contains(QLatin1Char('\t'))
            || history.contains(entry)) {
            continue;
        }
        history.append(entry);
    }
    if (history == m_groupInputCommandHistory) return;
    m_groupInputCommandHistory = std::move(history);
    Q_EMIT groupInputCommandHistoryChanged();
}

bool TerminalSettings::rememberGroupInputCommandHistory(const QString &command)
{
    if (command.isEmpty() || command.size() > MaxGroupInputCommandHistoryCharacters || command.contains(QLatin1Char('\n'))
        || command.contains(QLatin1Char('\r')) || command.contains(QLatin1Char('\t'))) {
        return false;
    }

    readGroupInputCommandHistoryFromDisk();
    KConfigGroup group(sharedConfig(), QStringLiteral("GroupInputHistory"));
    if (group.isEntryImmutable(QStringLiteral("Entries"))) return false;

    QStringList history = m_groupInputCommandHistory;
    history.removeAll(command);
    history.prepend(command);
    while (history.size() > MaxGroupInputCommandHistoryEntries) history.removeLast();
    group.writeEntry("Entries", history, KConfig::Persistent | KConfig::Notify);
    if (!syncConfig(*sharedConfig())) return false;

    if (history != m_groupInputCommandHistory) {
        m_groupInputCommandHistory = std::move(history);
        Q_EMIT groupInputCommandHistoryChanged();
    }
    return true;
}

bool TerminalSettings::clearGroupInputCommandHistory()
{
    KConfigGroup group(sharedConfig(), QStringLiteral("GroupInputHistory"));
    if (group.isEntryImmutable(QStringLiteral("Entries"))) return false;
    if (group.hasKey(QStringLiteral("Entries"))) {
        group.deleteEntry(QStringLiteral("Entries"));
        if (!syncConfig(*sharedConfig())) return false;
    }
    if (!m_groupInputCommandHistory.isEmpty()) {
        m_groupInputCommandHistory.clear();
        Q_EMIT groupInputCommandHistoryChanged();
    }
    return true;
}

void TerminalSettings::readSavedInputRecipientSetsFromDisk()
{
    const KConfigGroup group(sharedConfig(), QStringLiteral("GroupInputRecipients"));
    QList<SavedInputRecipientSet> savedSets;
    for (const auto &encoded : group.readEntry("Entries", QStringList{})) {
        if (savedSets.size() >= MaxSavedInputRecipientSets) break;
        if (!encoded.startsWith(SavedInputRecipientSetPrefix)) continue;
        const auto payload = QByteArray::fromBase64(encoded.mid(SavedInputRecipientSetPrefix.size()).toLatin1(), QByteArray::Base64UrlEncoding);
        QJsonParseError error;
        const auto document = QJsonDocument::fromJson(payload, &error);
        if (error.error != QJsonParseError::NoError || !document.isObject()) continue;
        const auto object = document.object();
        const auto name = object.value(QStringLiteral("name"));
        const auto rawTargets = object.value(QStringLiteral("targetKeys"));
        if (object.value(QStringLiteral("version")).toInt() != 1 || !name.isString() || !rawTargets.isArray()) continue;

        SavedInputRecipientSet set;
        set.name = name.toString();
        const auto cleanName = set.name.simplified();
        if (cleanName.isEmpty() || cleanName.size() > 40 || cleanName != set.name || safeHistoryScope(cleanName, 40).isEmpty()) continue;
        bool validTargets = true;
        const auto targets = rawTargets.toArray();
        if (targets.isEmpty() || targets.size() > MaxSavedInputRecipientTargets) continue;
        for (const auto &rawTarget : targets) {
            if (!rawTarget.isString()) { validTargets = false; break; }
            const auto target = rawTarget.toString();
            if (target.isEmpty() || safeHistoryScope(target, MaxSavedInputRecipientTargetKeyCharacters).isEmpty()
                || set.targetKeys.contains(target)) {
                validTargets = false;
                break;
            }
            set.targetKeys.append(target);
        }
        if (!validTargets) continue;
        const auto foldedName = set.name.toCaseFolded();
        if (std::ranges::any_of(savedSets, [&foldedName](const auto &existing) { return existing.name.toCaseFolded() == foldedName; }))
            continue;
        savedSets.append(std::move(set));
    }
    if (savedSets.size() == m_savedInputRecipientSets.size()
        && std::equal(savedSets.cbegin(), savedSets.cend(), m_savedInputRecipientSets.cbegin(), [](const auto &left, const auto &right) {
            return left.name == right.name && left.targetKeys == right.targetKeys;
        })) {
        return;
    }
    m_savedInputRecipientSets = std::move(savedSets);
    Q_EMIT savedInputRecipientSetsChanged();
}

QVariantList TerminalSettings::savedInputRecipientSets() const
{
    QVariantList result;
    result.reserve(m_savedInputRecipientSets.size());
    for (const auto &set : m_savedInputRecipientSets) {
        result.append(QVariantMap{{QStringLiteral("name"), set.name}, {QStringLiteral("targetKeys"), set.targetKeys},
            {QStringLiteral("persistent"), true}});
    }
    return result;
}

bool TerminalSettings::saveInputRecipientSet(const QString &name, const QStringList &targetKeys)
{
    const auto cleanName = name.simplified();
    if (name.contains(QLatin1Char('\n')) || name.contains(QLatin1Char('\r')) || name.contains(QLatin1Char('\t'))
        || cleanName.isEmpty() || cleanName.size() > 40 || cleanName != name || safeHistoryScope(cleanName, 40).isEmpty()
        || targetKeys.isEmpty() || targetKeys.size() > MaxSavedInputRecipientTargets) {
        return false;
    }
    QSet<QString> uniqueTargets;
    for (const auto &target : targetKeys) {
        if (target.isEmpty() || safeHistoryScope(target, MaxSavedInputRecipientTargetKeyCharacters).isEmpty()
            || uniqueTargets.contains(target)) {
            return false;
        }
        uniqueTargets.insert(target);
    }

    const auto foldedName = cleanName.toCaseFolded();
    auto savedSets = m_savedInputRecipientSets;
    const auto existing = std::ranges::find_if(savedSets, [&foldedName](const auto &set) {
        return set.name.toCaseFolded() == foldedName;
    });
    if (existing == savedSets.end() && savedSets.size() >= MaxSavedInputRecipientSets) return false;
    if (existing != savedSets.end() && existing == savedSets.begin() && existing->name == cleanName && existing->targetKeys == targetKeys)
        return true;
    if (existing != savedSets.end()) savedSets.erase(existing);
    savedSets.prepend({cleanName, targetKeys});

    KConfigGroup group(sharedConfig(), QStringLiteral("GroupInputRecipients"));
    if (group.isEntryImmutable(QStringLiteral("Entries"))) return false;
    QStringList encoded;
    encoded.reserve(savedSets.size());
    for (const auto &set : savedSets) {
        const QJsonArray targets = QJsonArray::fromStringList(set.targetKeys);
        const QJsonObject object{{QStringLiteral("version"), 1}, {QStringLiteral("name"), set.name},
            {QStringLiteral("targetKeys"), targets}};
        encoded.append(SavedInputRecipientSetPrefix + QString::fromLatin1(
            QJsonDocument(object).toJson(QJsonDocument::Compact).toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals)));
    }
    group.writeEntry("Entries", encoded, KConfig::Persistent | KConfig::Notify);
    if (!syncConfig(*sharedConfig())) return false;
    m_savedInputRecipientSets = std::move(savedSets);
    Q_EMIT savedInputRecipientSetsChanged();
    return true;
}

bool TerminalSettings::removeInputRecipientSet(const QString &name)
{
    const auto foldedName = name.simplified().toCaseFolded();
    auto savedSets = m_savedInputRecipientSets;
    const auto existing = std::ranges::find_if(savedSets, [&foldedName](const auto &set) {
        return set.name.toCaseFolded() == foldedName;
    });
    if (existing == savedSets.end()) return false;
    savedSets.erase(existing);
    KConfigGroup group(sharedConfig(), QStringLiteral("GroupInputRecipients"));
    if (group.isEntryImmutable(QStringLiteral("Entries"))) return false;
    if (savedSets.isEmpty()) {
        group.deleteEntry(QStringLiteral("Entries"));
    } else {
        QStringList encoded;
        encoded.reserve(savedSets.size());
        for (const auto &set : savedSets) {
            const QJsonArray targets = QJsonArray::fromStringList(set.targetKeys);
            const QJsonObject object{{QStringLiteral("version"), 1}, {QStringLiteral("name"), set.name},
                {QStringLiteral("targetKeys"), targets}};
            encoded.append(SavedInputRecipientSetPrefix + QString::fromLatin1(
                QJsonDocument(object).toJson(QJsonDocument::Compact).toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals)));
        }
        group.writeEntry("Entries", encoded, KConfig::Persistent | KConfig::Notify);
    }
    if (!syncConfig(*sharedConfig())) return false;
    m_savedInputRecipientSets = std::move(savedSets);
    Q_EMIT savedInputRecipientSetsChanged();
    return true;
}

bool TerminalSettings::rememberColorScheme(const QString &id)
{
    if (!isValidTerminalPalette(id)) return false;

    auto recent = m_recentColorSchemes;
    recent.removeAll(id);
    recent.prepend(id);
    while (recent.size() > MaxRecentColorSchemes) recent.removeLast();
    if (recent == m_recentColorSchemes) return true;

    KConfigGroup group(sharedConfig(), QStringLiteral("Appearance"));
    if (group.isEntryImmutable(QStringLiteral("RecentColorSchemes"))) return false;
    const auto previous = m_recentColorSchemes;
    group.writeEntry("RecentColorSchemes", recent, KConfig::Persistent | KConfig::Notify);
    if (!syncConfig(*sharedConfig())) {
        group.writeEntry("RecentColorSchemes", previous, KConfig::Persistent);
        return false;
    }

    m_recentColorSchemes = recent;
    Q_EMIT recentColorSchemesChanged();
    return true;
}

bool TerminalSettings::applyColorSchemePreview()
{
    if (m_previewColorScheme.isEmpty() || !canApplyColorSchemePreview()) return false;

    const auto appearance = qGuiApp->styleHints()->colorScheme();
    if (appearance == Qt::ColorScheme::Light) {
        setLightColorScheme(m_previewColorScheme);
    } else if (appearance == Qt::ColorScheme::Dark) {
        setDarkColorScheme(m_previewColorScheme);
    } else {
        setColorScheme(m_previewColorScheme);
    }
    setPreviewColorScheme({});
    return true;
}

bool TerminalSettings::writePalettePins(const QStringList &pins)
{
    KConfigGroup group(sharedConfig(), QStringLiteral("ActionPalette"));
    if (group.isEntryImmutable("PinnedActions")) return false;
    group.writeEntry("PinnedActions", pins, KConfig::Persistent | KConfig::Notify);
    if (!syncConfig(*sharedConfig())) {
        group.writeEntry("PinnedActions", m_palettePins, KConfig::Persistent);
        return false;
    }
    if (m_palettePins != pins) {
        m_palettePins = pins;
        Q_EMIT palettePinsChanged();
    }
    return true;
}

bool TerminalSettings::setPalettePinned(const QString &actionId, bool pinned)
{
    if (!validPaletteId(actionId)) return false;
    auto pins = m_palettePins;
    if (pinned) {
        if (pins.contains(actionId)) return true;
        if (pins.size() >= MaxPalettePins) return false;
        pins.append(actionId);
    } else if (!pins.removeAll(actionId)) {
        return true;
    }
    return writePalettePins(pins);
}

bool TerminalSettings::clearPalettePins()
{
    return m_palettePins.isEmpty() || writePalettePins({});
}

void TerminalSettings::usrRead()
{
    if (!quickSelectAlphabetError(TerminalPreferences::quickSelectAlphabet()).isEmpty()) {
        TerminalPreferences::setQuickSelectAlphabet(defaultQuickSelectAlphabetValue());
    }
    if (TerminalPreferences::quickSelectHintOffset() < 0 || TerminalPreferences::quickSelectHintOffset() > 999999) {
        TerminalPreferences::setQuickSelectHintOffset(0);
    }
    if (!quickSelectUrlTemplateError(TerminalPreferences::quickSelectUrlTemplate()).isEmpty()) {
        TerminalPreferences::setQuickSelectUrlTemplate({});
    }
    if (TerminalPreferences::quickSelectActions().isEmpty() && !TerminalPreferences::quickSelectUrlTemplate().isEmpty()) {
        TerminalPreferences::setQuickSelectActions(
            QStringLiteral("Browser action = %1").arg(TerminalPreferences::quickSelectUrlTemplate()));
        TerminalPreferences::setQuickSelectUrlTemplate({});
    }
    if (!quickSelectActionsError(TerminalPreferences::quickSelectActions()).isEmpty()) {
        TerminalPreferences::setQuickSelectActions({});
    }
    if (!quickSelectMatcherError(TerminalPreferences::quickSelectMatcher()).isEmpty()) {
        TerminalPreferences::setQuickSelectMatcher({});
    }

    if (!std::isfinite(TerminalPreferences::fontPointSize()) || TerminalPreferences::fontPointSize() < 0) {
        TerminalPreferences::setFontPointSize(defaultFontPointSizeValue());
    }

    if (!std::isfinite(TerminalPreferences::backgroundOpacity())) {
        TerminalPreferences::setBackgroundOpacity(defaultBackgroundOpacityValue());
    }

    if (!titleFormatError(TerminalPreferences::titleFormat()).isEmpty()) {
        TerminalPreferences::setTitleFormat(defaultTitleFormatValue());
    }

    if (!titleFormatError(TerminalPreferences::remoteTitleFormat()).isEmpty()) {
        TerminalPreferences::setRemoteTitleFormat(defaultRemoteTitleFormatValue());
    }

    if (!SettingsConstraints::isValidCursorStyle(TerminalPreferences::cursorStyle())) {
        TerminalPreferences::setCursorStyle(defaultCursorStyleValue());
    }

    if (TerminalPreferences::quickTerminalScreen() != QLatin1String("active")
        && TerminalPreferences::quickTerminalScreen() != QLatin1String("pointer")
        && TerminalPreferences::quickTerminalScreen() != QLatin1String("primary")) {
        TerminalPreferences::setQuickTerminalScreen(QStringLiteral("active"));
    }

    if (TerminalPreferences::scrollbackLines() < -1) {
        TerminalPreferences::setScrollbackLines(0);
    }
}

QString TerminalSettings::fontFamily() const
{
    const QString family{TerminalPreferences::fontFamily()};

    return useSystemFont() || !isFixedWidthFamily(family) ? QFontDatabase::systemFont(QFontDatabase::FixedFont).family() : family;
}

bool TerminalSettings::followsSystemFontSize() const
{
    const qreal size = TerminalPreferences::fontPointSize();
    return !std::isfinite(size) || size <= 0 || (useSystemFont() && !overrideSystemFontSize());
}

bool TerminalSettings::fontSizeLocked() const
{
    return isFontPointSizeImmutable() || (useSystemFont() && isOverrideSystemFontSizeImmutable() && !overrideSystemFontSize());
}

qreal TerminalSettings::fontPointSize() const
{
    qreal size = TerminalPreferences::fontPointSize();
    if (followsSystemFontSize()) {
        const QFont systemFont{QFontDatabase::systemFont(QFontDatabase::FixedFont)};
        size = systemFont.pointSizeF() > 0 ? systemFont.pointSizeF() : QFontInfo(systemFont).pointSizeF();
    }
    return std::clamp(size, SettingsConstraints::MinimumFontPointSize, SettingsConstraints::MaximumFontPointSize);
}

QFont TerminalSettings::terminalFont() const
{
    QFont font = useSystemFont() ? QFontDatabase::systemFont(QFontDatabase::FixedFont) : QFont{fontFamily()};
    font.setPointSizeF(fontPointSize());
    parseFontOptions(fontOptions(), &font);

    return font;
}

bool TerminalSettings::validFontOptions(const QString &options) const
{
    return parseFontOptions(options);
}

QString TerminalSettings::quickSelectPatternsError(const QString &patterns) const
{
    if (patterns.size() > 4096) {
        return i18n("Quick Select patterns must fit within 4096 characters.");
    }

    const auto lines = patterns.split(QLatin1Char('\n'));
    int count{0};
    for (qsizetype index{0}; index < lines.size(); ++index) {
        QString pattern{lines.at(index)};
        if (pattern.endsWith(QLatin1Char('\r'))) {
            pattern.chop(1);
        }
        if (pattern.trimmed().isEmpty()) {
            continue;
        }
        if (++count > 16) {
            return i18n("Use at most 16 custom Quick Select patterns.");
        }
        if (pattern.size() > 128) {
            return i18n("Quick Select pattern on line %1 is longer than 128 characters.", index + 1);
        }

        const QRegularExpression expression{QStringLiteral("(*LIMIT_MATCH=25000)(*LIMIT_DEPTH=64)(?:") + pattern + QLatin1Char(')')};
        if (!expression.isValid()) {
            return i18n("Quick Select pattern on line %1 is invalid: %2", index + 1, expression.errorString());
        }
    }
    return {};
}

QString TerminalSettings::quickSelectMatcherError(const QString &commandLine) const
{
    if (commandLine.isEmpty()) {
        return {};
    }
    if (!parseQuickSelectMatcherCommand(commandLine).valid) {
        return i18n("Enter a program and at most 32 arguments within 32 KiB. The matcher runs directly without a shell.");
    }
    return {};
}

QString TerminalSettings::quickSelectAlphabetError(const QString &alphabet) const
{
    if (alphabet.size() < 2 || alphabet.size() > 64) {
        return i18n("The Quick Select hint alphabet must contain 2 to 64 characters.");
    }

    for (qsizetype index{0}; index < alphabet.size(); ++index) {
        const QChar character = alphabet.at(index);
        if (character.unicode() < 0x21 || character.unicode() > 0x7e) {
            return i18n("Use visible ASCII characters without spaces for Quick Select hints.");
        }
        if (alphabet.indexOf(character, index + 1) >= 0) {
            return i18n("Each character in the Quick Select hint alphabet must be unique.");
        }
    }
    return {};
}

QString TerminalSettings::quickSelectUrlTemplateError(const QString &urlTemplate) const
{
    switch (validateQuickSelectUrlTemplate(urlTemplate)) {
    case QuickSelectUrlTemplateError::None:
    case QuickSelectUrlTemplateError::Empty:
        return {};
    case QuickSelectUrlTemplateError::TooLong:
        return i18n("Quick Select URL templates must fit within 2048 characters.");
    case QuickSelectUrlTemplateError::MissingTarget:
        return i18n("Add exactly one {{target}} placeholder to the URL template.");
    case QuickSelectUrlTemplateError::MultipleTargets:
        return i18n("Use only one {{target}} placeholder in the URL template.");
    case QuickSelectUrlTemplateError::InvalidUrl:
        return i18n("Enter a complete HTTP or HTTPS URL with a host.");
    case QuickSelectUrlTemplateError::UnsupportedScheme:
        return i18n("Quick Select URL actions support only HTTP and HTTPS URLs.");
    case QuickSelectUrlTemplateError::Credentials:
        return i18n("Quick Select URL actions cannot include a username or password.");
    case QuickSelectUrlTemplateError::TargetInHost:
        return i18n("Keep {{target}} and {{group:name}} placeholders in the URL path, query or fragment, not in the host.");
    case QuickSelectUrlTemplateError::InvalidPlaceholder:
        return i18n("Use {{target}} and named capture placeholders such as {{group:issue}}.");
    }
    return i18n("The Quick Select URL template is invalid.");
}

QString TerminalSettings::quickSelectActionsError(const QString &actions) const
{
    const auto parsed{Kwi::parseQuickSelectActions(actions)};
    if (parsed.error == QuickSelectActionsError::None) {
        return {};
    }

    QString error;
    switch (parsed.error) {
    case QuickSelectActionsError::None:
        return {};
    case QuickSelectActionsError::TooLong:
        error = i18n("Quick Select actions must fit within 32,768 characters.");
        break;
    case QuickSelectActionsError::TooManyActions:
        error = i18n("Configure at most 16 Quick Select actions.");
        break;
    case QuickSelectActionsError::InvalidLine:
        error = i18n("Use one action per line, such as Name = https://example.test/?q={{target}}, Name = command:PROGRAM ARGUMENT {{target}}, Name = handler:PROGRAM ARGUMENT, Name = clipboard:primary, or Name = buffer:NAME. Custom patterns can also use {{group:name}} captures.");
        break;
    case QuickSelectActionsError::InvalidName:
        error = i18n("Action names must start with a letter or number and use only letters, numbers, spaces, hyphens or underscores (maximum 64 characters).");
        break;
    case QuickSelectActionsError::DuplicateName:
        error = i18n("Quick Select action names must be unique, ignoring letter case.");
        break;
    case QuickSelectActionsError::InvalidTemplate:
        error = quickSelectUrlTemplateError(parsed.invalidTemplate);
        if (error.isEmpty()) {
            error = i18n("The URL template must contain exactly one {{target}} placeholder.");
        }
        break;
    case QuickSelectActionsError::InvalidCommand:
        error = i18n("Command actions must name a program and include {{target}} in exactly one argument. Named captures use {{group:name}}. kwiNG passes arguments directly without invoking a shell.");
        break;
    case QuickSelectActionsError::InvalidHandler:
        error = i18n("Handler actions must name a program and use static arguments without shell expansion or template placeholders.");
        break;
    case QuickSelectActionsError::InvalidBufferName:
        error = i18n("Buffer names must use 1 to 64 ASCII letters, numbers, hyphens or underscores.");
        break;
    }
    return i18n("Line %1: %2", parsed.line, error);
}

QVariantList TerminalSettings::parseQuickSelectActions(const QString &actions) const
{
    const auto parsed{Kwi::parseQuickSelectActions(actions)};
    if (parsed.error != QuickSelectActionsError::None) {
        return {};
    }

    QVariantList result;
    result.reserve(parsed.actions.size());
    for (const auto &action : parsed.actions) {
        result.append(QVariantMap{{QStringLiteral("name"), action.name},
                                  {QStringLiteral("configuration"), action.configuration},
                                  {QStringLiteral("kind"), action.kind},
                                  {QStringLiteral("urlTemplate"), action.urlTemplate},
                                  {QStringLiteral("program"), action.program},
                                  {QStringLiteral("arguments"), action.arguments},
                                  {QStringLiteral("bufferName"), action.bufferName}});
    }
    return result;
}

qreal TerminalSettings::backgroundOpacity() const
{
    const qreal value{TerminalPreferences::backgroundOpacity()};

    return std::isfinite(value) ? value : defaultBackgroundOpacityValue();
}

int TerminalSettings::inactivePaneDim() const
{
    return std::clamp(TerminalPreferences::inactivePaneDim(), 0, 50);
}

int TerminalSettings::scrollbackLines() const
{
    const int value{TerminalPreferences::scrollbackLines()};

    return value < -1 ? 0 : value;
}

bool TerminalSettings::sixelScrollsRight() const
{
    return TerminalPreferences::sixelScrollsRight();
}

QString TerminalSettings::titleFormat() const
{
    const QString format{TerminalPreferences::titleFormat()};

    return titleFormatError(format).isEmpty() ? format : defaultTitleFormatValue();
}

QString TerminalSettings::remoteTitleFormat() const
{
    const QString format{TerminalPreferences::remoteTitleFormat()};

    return titleFormatError(format).isEmpty() ? format : defaultRemoteTitleFormatValue();
}

QString TerminalSettings::cursorStyle() const
{
    const QString style{TerminalPreferences::cursorStyle()};

    return SettingsConstraints::isValidCursorStyle(style) ? style : defaultCursorStyleValue();
}

QString TerminalSettings::titleFormatError(const QString &value) const
{
    return formatTitle(value).error;
}

QString TerminalSettings::previewTitleFormat(const QString &value, bool remote) const
{
    const auto result = formatTitle(value,
                                    {i18nc("@info title format preview", "Shell"),
                                     QStringLiteral("/home/user/project"),
                                     QStringLiteral("user"),
                                     remote ? QStringLiteral("server.example.org") : QStringLiteral("host"),
                                     remote ? QStringLiteral("top") : QStringLiteral("bash"),
                                     QStringLiteral("/home/user")});

    return result.error.isEmpty() ? result.text : QString{};
}

void TerminalSettings::setTitleFormat(const QString &value)
{
    if (titleFormatError(value).isEmpty()) {
        TerminalPreferences::setTitleFormat(value);
    }
}

void TerminalSettings::setRemoteTitleFormat(const QString &value)
{
    if (titleFormatError(value).isEmpty()) {
        TerminalPreferences::setRemoteTitleFormat(value);
    }
}

QStringList TerminalSettings::fixedWidthFonts() const
{
    if (!m_fixedWidthFonts.isEmpty()) {
        return m_fixedWidthFonts;
    }

    const auto families = QFontDatabase::families();

    for (const QString &family : families) {
        if (QFontDatabase::isFixedPitch(family)) {
            m_fixedWidthFonts.append(family);
        }
    }

    const QString systemFamily{QFontDatabase::systemFont(QFontDatabase::FixedFont).family()};

    if (!m_fixedWidthFonts.contains(systemFamily)) {
        m_fixedWidthFonts.prepend(systemFamily);
    }

    return m_fixedWidthFonts;
}

void TerminalSettings::setUseSystemFont(bool value)
{
    if (value == useSystemFont() || isUseSystemFontImmutable()) {
        return;
    }

    if (!value && !isFontFamilyImmutable() && !isFixedWidthFamily(TerminalPreferences::fontFamily())) {
        TerminalPreferences::setFontFamily(fontFamily());
    }
    // Preserve an existing custom size when switching back to the system family.
    if (value && !followsSystemFontSize() && !isOverrideSystemFontSizeImmutable()) {
        TerminalPreferences::setOverrideSystemFontSize(true);
    }

    TerminalPreferences::setUseSystemFont(value);
}

void TerminalSettings::setFontFamily(const QString &value)
{
    if (!isFixedWidthFamily(value) || isFontFamilyImmutable() || (useSystemFont() && isUseSystemFontImmutable())) {
        return;
    }

    TerminalPreferences::setFontFamily(value);
    setUseSystemFont(false);
}

void TerminalSettings::setFontPointSize(qreal value)
{
    if (!std::isfinite(value) || value < 0 || fontSizeLocked()) {
        return;
    }

    // Zero follows desktop size changes, independently of the selected family.
    TerminalPreferences::setFontPointSize(value == 0 ? 0 : std::clamp(value, SettingsConstraints::MinimumFontPointSize, SettingsConstraints::MaximumFontPointSize));
    if (!isOverrideSystemFontSizeImmutable()) {
        TerminalPreferences::setOverrideSystemFontSize(value > 0);
    }
}

bool TerminalSettings::saveChanges()
{
    // Include any deferred KConfig writes when reporting the result of Retry.
    const bool failed = !save() || !syncConfig(*sharedConfig());
    if (failed != m_saveFailed) {
        m_saveFailed = failed;
        Q_EMIT saveFailedChanged();
    }
    return !failed;
}

bool TerminalSettings::saveFontSize(qreal points)
{
    if (fontSizeLocked() || !std::isfinite(points)
        || (points != 0 && (points < SettingsConstraints::MinimumFontPointSize || points > SettingsConstraints::MaximumFontPointSize))) {
        return false;
    }
    setFontPointSize(points);
    return saveChanges();
}

bool TerminalSettings::saveWindowGrid(int columns, int rows)
{
    if (isWindowColumnsImmutable() || isWindowRowsImmutable() || (!useCustomWindowSize() && isUseCustomWindowSizeImmutable())
        || columns < 2 || columns > 999 || rows < 1 || rows > 999) {
        return false;
    }
    setWindowColumns(columns);
    setWindowRows(rows);
    if (!useCustomWindowSize()) {
        setUseCustomWindowSize(true);
    }
    return saveChanges();
}

void TerminalSettings::invalidateFixedWidthFonts()
{
    m_fixedWidthFonts.clear();
    Q_EMIT fixedWidthFontsChanged();
}

bool TerminalSettings::eventFilter(QObject *object, QEvent *event)
{
    if (object == qGuiApp && (event->type() == QEvent::ApplicationFontChange || event->type() == QEvent::ThemeChange)) {
        invalidateFixedWidthFonts();
        Q_EMIT fontPointSizeChanged();
    }

    return TerminalPreferences::eventFilter(object, event);
}

void TerminalSettings::setColorScheme(const QString &value)
{
    if (isValidTerminalPalette(value)) {
        TerminalPreferences::setColorScheme(value);
    }
}

QString TerminalSettings::activeColorScheme() const
{
    return resolveColorScheme(lightColorScheme(), darkColorScheme(), colorScheme());
}

bool TerminalSettings::canApplyColorSchemePreview() const
{
    if (isColorSchemeImmutable()) return false;

    const auto appearance = qGuiApp->styleHints()->colorScheme();
    if (appearance == Qt::ColorScheme::Light) return !isLightColorSchemeImmutable();
    if (appearance == Qt::ColorScheme::Dark) return !isDarkColorSchemeImmutable();
    return true;
}

QString TerminalSettings::resolveColorScheme(const QString &light, const QString &dark, const QString &fallback) const
{
    if (!m_previewColorScheme.isEmpty()) return m_previewColorScheme;
    const auto systemScheme = qGuiApp->styleHints()->colorScheme();
    if (systemScheme == Qt::ColorScheme::Light && !light.isEmpty()) return light;
    if (systemScheme == Qt::ColorScheme::Dark && !dark.isEmpty()) return dark;
    return fallback;
}

void TerminalSettings::setLightColorScheme(const QString &value)
{
    if ((value.isEmpty() || isValidTerminalPalette(value)) && !isColorSchemeImmutable() && !isLightColorSchemeImmutable()) {
        TerminalPreferences::setLightColorScheme(value);
    }
}

void TerminalSettings::setDarkColorScheme(const QString &value)
{
    if ((value.isEmpty() || isValidTerminalPalette(value)) && !isColorSchemeImmutable() && !isDarkColorSchemeImmutable()) {
        TerminalPreferences::setDarkColorScheme(value);
    }
}

void TerminalSettings::setPreviewColorScheme(const QString &value)
{
    if ((!value.isEmpty() && !isValidTerminalPalette(value)) || m_previewColorScheme == value) return;
    m_previewColorScheme = value;
    Q_EMIT activeColorSchemeChanged();
}

void TerminalSettings::setScrollbackLines(int value)
{
    TerminalPreferences::setScrollbackLines(value < -1 ? 0 : value);
}

void TerminalSettings::setSixelScrollsRight(bool enabled)
{
    TerminalPreferences::setSixelScrollsRight(enabled);
}

void TerminalSettings::setBackgroundOpacity(qreal value)
{
    if (std::isfinite(value)) {
        TerminalPreferences::setBackgroundOpacity(value);
    }
}

void TerminalSettings::setInactivePaneDim(int value)
{
    TerminalPreferences::setInactivePaneDim(std::clamp(value, 0, 50));
}

void TerminalSettings::setCursorStyle(const QString &value)
{
    if (SettingsConstraints::isValidCursorStyle(value)) {
        TerminalPreferences::setCursorStyle(value);
    }
}

void TerminalSettings::resetAppearanceDefaults()
{
    resetGroupDefaults(QStringLiteral("Appearance"));
}

void TerminalSettings::resetTerminalDefaults()
{
    resetGroupDefaults(QStringLiteral("Terminal"));
}

void TerminalSettings::resetBehaviorDefaults()
{
    resetGroupDefaults(QStringLiteral("Behavior"));
}

bool TerminalSettings::canResetAppearance() const
{
    return canResetGroup(QStringLiteral("Appearance"));
}

bool TerminalSettings::canResetTerminal() const
{
    return canResetGroup(QStringLiteral("Terminal"));
}

bool TerminalSettings::canResetBehavior() const
{
    return canResetGroup(QStringLiteral("Behavior"));
}

bool TerminalSettings::desktopNotificationEnabled(const QString &event) const
{
    if (event == QLatin1String("bell")) return notifyOnBell();
    if (event == QLatin1String("activity")) return notifyOnActivity();
    if (event == QLatin1String("silence")) return notifyOnSilence();
    if (event == QLatin1String("output-watch")) return notifyOnOutputWatch();
    if (event == QLatin1String("process-exit")) return notifyOnProcessExit();
    if (event == QLatin1String("command-failure")) return notifyOnCommandFailure();
    if (event == QLatin1String("command-complete")) return notifyOnCommandCompletion();
    return true;
}

bool TerminalSettings::canResetGroup(const QString &name) const
{
    const auto preferences = items();

    return std::any_of(preferences.cbegin(), preferences.cend(), [&name](const KConfigSkeletonItem *item) {
        return item->group() == name && !item->isImmutable() && !item->isDefault();
    });
}

void TerminalSettings::resetGroupDefaults(const QString &name)
{
    const auto preferences = items();

    for (KConfigSkeletonItem *item : preferences) {
        if (item->group() == name && !item->isImmutable()) {
            item->setDefault();
        }
    }
}

}
