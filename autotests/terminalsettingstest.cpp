// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "settings/TerminalSettings.h"
#include "settings/TerminalPaletteModel.h"
#include "settings/ConfigSync_p.h"
#include "TerminalColors.h"

#include <KConfig>
#include <KConfigGroup>
#include <KSharedConfig>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QObject>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QString>
#include <QStringLiteral>
#include <QTemporaryDir>
#include <QTest>
#include <limits>

using namespace Kwi;

class TerminalSettingsTest : public QObject
{
    Q_OBJECT

public:
    using QObject::QObject;

private Q_SLOTS:
    void init();
    void defaultFontSize();
    void oldFontSettings();
    void fontSizeBounds();
    void windowGrid();
    void visualBellDefaultsOn();
    void visualBellPersists();
    void visualBellTracksBehaviorDefaults();
    void attentionNotificationFiltersPersist();
    void palettePinsPersistAndValidate();
    void quickSelectAlphabetPersistsAndValidates();
    void quickSelectHintOffsetPersistsAndResets();
    void quickSelectActionsPersistValidateAndMigrate();
    void quickSelectMatcherPersistsAndValidates();
    void persistentClipboardHistoryIsOptInBoundedAndErased();
    void persistentCommandHistoryIsOptInBoundedAndErased();
    void groupInputCommandHistoryPersistsOnlyWhenRequested();
    void savedRecipientSetsPersistBoundAndClear();
    void commandHistoryScopesAndLegacyMigration();
    void sixelScrollsRightPersistsAndTracksDefaults();
    void inactivePaneDimmingPersistsAndClamps();
    void remoteThemeCatalogParsingIsBoundedAndPathRestricted();
    void reviewedCrossTerminalThemeImport();
};

void TerminalSettingsTest::init()
{
    const auto config = KSharedConfig::openConfig(QStringLiteral("kwingterminalrc"), KConfig::NoGlobals);
    const auto groups = config->groupList();

    for (const QString &group : groups) {
        config->deleteGroup(group);
    }

    QVERIFY(Kwi::syncConfig(*config));
}

void TerminalSettingsTest::defaultFontSize()
{
    TerminalSettings settings;
    const auto family = settings.fontFamily();
    const auto systemSize = settings.fontPointSize();
    QVERIFY(settings.useSystemFont());
    QVERIFY(settings.followsSystemFontSize());
    QVERIFY(!settings.fontSizeLocked());
    QSignalSpy changed{&settings, &TerminalSettings::terminalFontChanged};
    QVERIFY(settings.saveFontSize(16.5));
    QVERIFY(!changed.isEmpty());
    QVERIFY(settings.canResetAppearance());
    QVERIFY(settings.useSystemFont());
    QCOMPARE(settings.fontFamily(), family);
    QCOMPARE(settings.terminalFont().pointSizeF(), 16.5);

    const KConfig file{QStringLiteral("kwingterminalrc"), KConfig::NoGlobals};
    QCOMPARE(file.group(QStringLiteral("Appearance")).readEntry("FontPointSize", 0.0), 16.5);
    TerminalSettings reopened;
    QVERIFY(!reopened.followsSystemFontSize());
    QCOMPARE(reopened.fontPointSize(), 16.5);
    reopened.setUseSystemFont(false);
    QCOMPARE(reopened.fontPointSize(), 16.5);
    reopened.setUseSystemFont(true);
    QCOMPARE(reopened.fontPointSize(), 16.5);
    reopened.setUseSystemFont(false);
    QVERIFY(reopened.saveFontSize(0));
    QVERIFY(!reopened.useSystemFont());
    QVERIFY(reopened.followsSystemFontSize());
    QCOMPARE(reopened.fontPointSize(), systemSize);
    TerminalSettings reset;
    QVERIFY(reset.followsSystemFontSize());
    QVERIFY(!reset.useSystemFont());
    reset.setFontPointSize(24);
    reset.resetAppearanceDefaults();
    QVERIFY(reset.useSystemFont());
    QVERIFY(reset.followsSystemFontSize());
    QVERIFY(!reset.canResetAppearance());
}

void TerminalSettingsTest::oldFontSettings()
{
    // Before independent sizes, the system family hid the saved custom size.
    const auto config = KSharedConfig::openConfig(QStringLiteral("kwingterminalrc"), KConfig::NoGlobals);
    auto group = config->group(QStringLiteral("Appearance"));
    group.writeEntry("UseSystemFont", true);
    group.writeEntry("FontPointSize", 19.5);
    QVERIFY(Kwi::syncConfig(*config));
    TerminalSettings legacy;
    QVERIFY(legacy.followsSystemFontSize());
    legacy.setUseSystemFont(false);
    QCOMPARE(legacy.fontPointSize(), 19.5);
    QVERIFY(legacy.save());
    TerminalSettings custom;
    QCOMPARE(custom.fontPointSize(), 19.5);
    custom.setUseSystemFont(true);
    QVERIFY(custom.save());
    TerminalSettings reopened;
    QVERIFY(reopened.useSystemFont());
    QCOMPARE(reopened.fontPointSize(), 19.5);
}

void TerminalSettingsTest::fontSizeBounds()
{
    TerminalSettings settings;
    QVERIFY(settings.saveFontSize(72));
    for (const auto value : {-1.0, 5.9, 72.1, std::numeric_limits<double>::infinity(), std::numeric_limits<double>::quiet_NaN()}) {
        QVERIFY(!settings.saveFontSize(value));
        QCOMPARE(settings.fontPointSize(), 72.0);
    }
    QVERIFY(settings.saveFontSize(6));
    QCOMPARE(settings.fontPointSize(), 6.0);
}

void TerminalSettingsTest::windowGrid()
{
    TerminalSettings settings;
    QVERIFY(!settings.saveWindowGrid(1, 36));
    QVERIFY(!settings.saveWindowGrid(120, 1000));
    QVERIFY(!settings.useCustomWindowSize());
    QVERIFY(settings.saveWindowGrid(120, 36));
    TerminalSettings reopened;
    QVERIFY(reopened.useCustomWindowSize());
    QCOMPARE(reopened.windowColumns(), 120);
    QCOMPARE(reopened.windowRows(), 36);
    reopened.resetBehaviorDefaults();
    QVERIFY(!reopened.useCustomWindowSize());
    QVERIFY(!reopened.canResetBehavior());
}

// The visual bell is on until the user turns it off, matching the behavior before the setting existed.
void TerminalSettingsTest::visualBellDefaultsOn()
{
    TerminalSettings settings;
    QVERIFY(settings.visualBell());
    QVERIFY(settings.defaultVisualBellValue());
    QVERIFY(!settings.canResetBehavior());
}

// A saved value is written under Behavior/VisualBell and read back by a new settings object.
void TerminalSettingsTest::visualBellPersists()
{
    {
        TerminalSettings settings;
        QSignalSpy changed{&settings, &TerminalPreferences::visualBellChanged};
        settings.setVisualBell(false);
        QCOMPARE(changed.count(), 1);
        QVERIFY(settings.save());
    }

    const KConfig file{QStringLiteral("kwingterminalrc"), KConfig::NoGlobals};
    QCOMPARE(file.group(QStringLiteral("Behavior")).readEntry("VisualBell", true), false);

    TerminalSettings reopened;
    QVERIFY(!reopened.visualBell());
}

// Changing the visual bell enables the Behavior page's Defaults button, and resetting restores it.
void TerminalSettingsTest::visualBellTracksBehaviorDefaults()
{
    TerminalSettings settings;
    QSignalSpy defaultsState{&settings, &TerminalSettings::defaultsStateChanged};

    settings.setVisualBell(false);
    QVERIFY(defaultsState.count() >= 1);
    QVERIFY(settings.canResetBehavior());

    settings.resetBehaviorDefaults();
    QVERIFY(settings.visualBell());
    QVERIFY(!settings.canResetBehavior());
}

void TerminalSettingsTest::attentionNotificationFiltersPersist()
{
    {
        TerminalSettings settings;
        QVERIFY(settings.notifyOnBell());
        QVERIFY(settings.notifyOnActivity());
        QVERIFY(settings.notifyOnSilence());
        QVERIFY(settings.notifyOnOutputWatch());
        QVERIFY(settings.notifyOnProcessExit());
        QVERIFY(settings.notifyOnCommandFailure());
        QVERIFY(settings.notifyOnCommandCompletion());
        QVERIFY(!settings.notifyWhileFocused());
        QVERIFY(settings.desktopNotificationEnabled(QStringLiteral("command-complete")));

        QSignalSpy changed{&settings, &TerminalPreferences::notifyOnActivityChanged};
        settings.setNotifyOnActivity(false);
        settings.setNotifyWhileFocused(true);
        QCOMPARE(changed.count(), 1);
        QVERIFY(settings.save());
    }

    TerminalSettings reopened;
    QVERIFY(!reopened.desktopNotificationEnabled(QStringLiteral("activity")));
    QVERIFY(reopened.desktopNotificationEnabled(QStringLiteral("bell")));
    QVERIFY(reopened.notifyWhileFocused());
    QVERIFY(reopened.canResetBehavior());
    reopened.resetBehaviorDefaults();
    QVERIFY(reopened.notifyOnActivity());
    QVERIFY(!reopened.notifyWhileFocused());
}

void TerminalSettingsTest::palettePinsPersistAndValidate()
{
    {
        TerminalSettings settings;
        QVERIFY(settings.palettePins().isEmpty());
        QSignalSpy changed{&settings, &TerminalSettings::palettePinsChanged};
        QVERIFY(settings.setPalettePinned(QStringLiteral("newTabAction"), true));
        QVERIFY(settings.setPalettePinned(QStringLiteral("preset:1234-5678"), true));
        QVERIFY(settings.setPalettePinned(QStringLiteral("newTabAction"), true)); // idempotent
        QVERIFY(!settings.setPalettePinned(QStringLiteral("untrusted\ntext"), true));
        QCOMPARE(settings.palettePins(), (QStringList{QStringLiteral("newTabAction"), QStringLiteral("preset:1234-5678")}));
        QVERIFY(changed.count() >= 2);
    }
    TerminalSettings reopened;
    QCOMPARE(reopened.palettePins().size(), 2);
    QVERIFY(reopened.setPalettePinned(QStringLiteral("newTabAction"), false));
    QCOMPARE(reopened.palettePins(), QStringList{QStringLiteral("preset:1234-5678")});
    for (int i=0;i<31;++i) QVERIFY(reopened.setPalettePinned(QStringLiteral("action%1").arg(i), true));
    QCOMPARE(reopened.palettePins().size(),32);
    QVERIFY(!reopened.setPalettePinned(QStringLiteral("oneMore"),true));
    QVERIFY(reopened.clearPalettePins());
    QCOMPARE(reopened.palettePins().size(),0);
    TerminalSettings after;
    QVERIFY(after.palettePins().isEmpty());
}

void TerminalSettingsTest::quickSelectAlphabetPersistsAndValidates()
{
    TerminalSettings settings;
    QCOMPARE(settings.quickSelectAlphabet(), QStringLiteral("ASDFGHJKLQWERTYUIOPZXCVBNM"));
    QVERIFY(settings.quickSelectAlphabetError(QStringLiteral("qwer1234")).isEmpty());
    QVERIFY(!settings.quickSelectAlphabetError(QStringLiteral("a")).isEmpty());
    QVERIFY(!settings.quickSelectAlphabetError(QStringLiteral("aabc")).isEmpty());
    QVERIFY(!settings.quickSelectAlphabetError(QStringLiteral("ab cd")).isEmpty());
    QVERIFY(!settings.quickSelectAlphabetError(QStringLiteral("ab\ncd")).isEmpty());
    QVERIFY(!settings.quickSelectAlphabetError(QString(65, QLatin1Char('x'))).isEmpty());

    QSignalSpy changed{&settings, &TerminalPreferences::quickSelectAlphabetChanged};
    settings.setQuickSelectAlphabet(QStringLiteral("qwer1234"));
    QCOMPARE(changed.count(), 1);
    QVERIFY(settings.saveChanges());

    const KConfig file{QStringLiteral("kwingterminalrc"), KConfig::NoGlobals};
    QCOMPARE(file.group(QStringLiteral("Appearance")).readEntry("QuickSelectAlphabet"), QStringLiteral("qwer1234"));
    TerminalSettings reopened;
    QCOMPARE(reopened.quickSelectAlphabet(), QStringLiteral("qwer1234"));
    QVERIFY(reopened.canResetAppearance());
    reopened.resetAppearanceDefaults();
    QCOMPARE(reopened.quickSelectAlphabet(), QStringLiteral("ASDFGHJKLQWERTYUIOPZXCVBNM"));
}

void TerminalSettingsTest::quickSelectHintOffsetPersistsAndResets()
{
    TerminalSettings settings;
    QCOMPARE(settings.quickSelectHintOffset(), 0);

    QSignalSpy changed{&settings, &TerminalPreferences::quickSelectHintOffsetChanged};
    settings.setQuickSelectHintOffset(17);
    QCOMPARE(changed.count(), 1);
    QVERIFY(settings.saveChanges());

    const KConfig file{QStringLiteral("kwingterminalrc"), KConfig::NoGlobals};
    QCOMPARE(file.group(QStringLiteral("Appearance")).readEntry("QuickSelectHintOffset", -1), 17);
    TerminalSettings reopened;
    QCOMPARE(reopened.quickSelectHintOffset(), 17);
    QVERIFY(reopened.canResetAppearance());
    reopened.resetAppearanceDefaults();
    QCOMPARE(reopened.quickSelectHintOffset(), 0);
}

void TerminalSettingsTest::quickSelectActionsPersistValidateAndMigrate()
{
    TerminalSettings settings;
    QCOMPARE(settings.quickSelectActions(), QString{});
    QVERIFY(settings.quickSelectActionsError(QStringLiteral("Search = https://search.example/?q={{target}}")).isEmpty());
    QVERIFY(settings.quickSelectActionsError(QStringLiteral("Issue = https://issues.example/{{target}}?owner={{group:owner}}")).isEmpty());
    QVERIFY(!settings.quickSelectActionsError(QStringLiteral("Issue = https://issues.example/{{target}}?owner={{group:bad-name}}")).isEmpty());
    QVERIFY(!settings.quickSelectActionsError(QStringLiteral("Search = https://user:pass@example.test/?q={{target}}")).isEmpty());
    QVERIFY(!settings.quickSelectActionsError(QString(32769, QLatin1Char('x'))).isEmpty());

    const QString actions{QStringLiteral(
        "Issue tracker = https://issues.example/browse/{{target}}\nSearch = https://search.example/?q={{target}}\nOpen in editor = command:code --goto {{target}}")};
    QSignalSpy changed{&settings, &TerminalPreferences::quickSelectActionsChanged};
    settings.setQuickSelectActions(actions);
    QCOMPARE(changed.count(), 1);
    QVERIFY(settings.saveChanges());

    const KConfig file{QStringLiteral("kwingterminalrc"), KConfig::NoGlobals};
    QCOMPARE(file.group(QStringLiteral("Appearance")).readEntry("QuickSelectActions"), actions);
    TerminalSettings reopened;
    QCOMPARE(reopened.quickSelectActions(), actions);
    const auto parsedActions = reopened.parseQuickSelectActions(actions);
    QCOMPARE(parsedActions.size(), 3);
    QCOMPARE(parsedActions.at(2).toMap().value(QStringLiteral("kind")).toString(), QStringLiteral("command"));
    QVERIFY(reopened.canResetAppearance());
    reopened.resetAppearanceDefaults();
    QCOMPARE(reopened.quickSelectActions(), QString{});
    QVERIFY(reopened.saveChanges());

    TerminalSettings legacy;
    legacy.setQuickSelectUrlTemplate(QStringLiteral("https://search.example/?q={{target}}"));
    QVERIFY(legacy.saveChanges());
    TerminalSettings migrated;
    QCOMPARE(migrated.quickSelectActions(), QStringLiteral("Browser action = https://search.example/?q={{target}}"));
}

void TerminalSettingsTest::quickSelectMatcherPersistsAndValidates()
{
    TerminalSettings settings;
    QCOMPARE(settings.quickSelectMatcher(), QString{});
    QVERIFY(settings.quickSelectMatcherError(QStringLiteral("python3 ~/.config/kwi/matcher.py --mode issue" )).isEmpty());
    QVERIFY(!settings.quickSelectMatcherError(QStringLiteral("\"\"" )).isEmpty());
    QVERIFY(!settings.quickSelectMatcherError(QString(32769, QLatin1Char('x'))).isEmpty());

    const QString command{QStringLiteral("python3 ~/.config/kwi/matcher.py --mode issue")};
    QSignalSpy changed{&settings, &TerminalPreferences::quickSelectMatcherChanged};
    settings.setQuickSelectMatcher(command);
    QCOMPARE(changed.count(), 1);
    QVERIFY(settings.saveChanges());

    const KConfig file{QStringLiteral("kwingterminalrc"), KConfig::NoGlobals};
    QCOMPARE(file.group(QStringLiteral("Appearance")).readEntry("QuickSelectMatcher"), command);
    TerminalSettings reopened;
    QCOMPARE(reopened.quickSelectMatcher(), command);
    QVERIFY(reopened.canResetAppearance());
    reopened.resetAppearanceDefaults();
    QCOMPARE(reopened.quickSelectMatcher(), QString{});
}

void TerminalSettingsTest::persistentClipboardHistoryIsOptInBoundedAndErased()
{
    TerminalSettings settings;
    QVERIFY(!settings.persistClipboardHistory());
    settings.rememberClipboardHistory(QStringLiteral("memory only"));
    QCOMPARE(settings.clipboardHistory(), QStringList{QStringLiteral("memory only")});
    TerminalSettings memoryOnly;
    QVERIFY(memoryOnly.clipboardHistory().isEmpty());

    settings.setPersistClipboardHistory(true);
    QVERIFY(settings.saveChanges());
    for (int index = 0; index < 21; ++index) {
        settings.rememberClipboardHistory(QStringLiteral("entry-%1").arg(index));
    }
    QCOMPARE(settings.clipboardHistory().size(), 20);
    settings.rememberClipboardHistory(QStringLiteral("entry-5"));
    QCOMPARE(settings.clipboardHistory().first(), QStringLiteral("entry-5"));
    QCOMPARE(settings.clipboardHistory().size(), 20);
    settings.rememberClipboardHistory(QString(32769, QLatin1Char('x')));
    QCOMPARE(settings.clipboardHistory().size(), 20);

    TerminalSettings restored;
    QCOMPARE(restored.clipboardHistory(), settings.clipboardHistory());
    restored.setPersistClipboardHistory(false);
    QVERIFY(restored.saveChanges());
    TerminalSettings erased;
    QVERIFY(erased.clipboardHistory().isEmpty());

    restored.clearClipboardHistory();
    QVERIFY(restored.clipboardHistory().isEmpty());
}

void TerminalSettingsTest::persistentCommandHistoryIsOptInBoundedAndErased()
{
    TerminalSettings settings;
    QVERIFY(!settings.persistCommandHistory());
    settings.rememberCommandHistory(QStringLiteral("memory only"));
    QCOMPARE(settings.commandHistory(), QStringList{QStringLiteral("memory only")});
    TerminalSettings memoryOnly;
    QVERIFY(memoryOnly.commandHistory().isEmpty());

    settings.setPersistCommandHistory(true);
    QVERIFY(settings.saveChanges());
    for (int index = 0; index < 201; ++index) {
        settings.rememberCommandHistory(QStringLiteral("command-%1").arg(index));
    }
    QCOMPARE(settings.commandHistory().size(), 200);
    QCOMPARE(settings.commandHistory().first(), QStringLiteral("command-200"));
    settings.rememberCommandHistory(QString(4097, QLatin1Char('x')));
    QCOMPARE(settings.commandHistory().size(), 200);

    TerminalSettings restored;
    QCOMPARE(restored.commandHistory(), settings.commandHistory());
    restored.setPersistCommandHistory(false);
    QVERIFY(restored.saveChanges());
    TerminalSettings erased;
    QVERIFY(erased.commandHistory().isEmpty());
}

void TerminalSettingsTest::groupInputCommandHistoryPersistsOnlyWhenRequested()
{
    TerminalSettings settings;
    QVERIFY(settings.groupInputCommandHistory().isEmpty());
    QVERIFY(!settings.rememberGroupInputCommandHistory(QString{}));
    QVERIFY(!settings.rememberGroupInputCommandHistory(QStringLiteral("bad\ncommand")));
    QVERIFY(!settings.rememberGroupInputCommandHistory(QStringLiteral("bad\tcommand")));
    QVERIFY(!settings.rememberGroupInputCommandHistory(QString(1025, QLatin1Char('x'))));

    for (int index = 0; index < 21; ++index)
        QVERIFY(settings.rememberGroupInputCommandHistory(QStringLiteral("group-command-%1").arg(index)));
    QCOMPARE(settings.groupInputCommandHistory().size(), 20);
    QCOMPARE(settings.groupInputCommandHistory().first(), QStringLiteral("group-command-20"));
    QCOMPARE(settings.groupInputCommandHistory().last(), QStringLiteral("group-command-1"));
    QVERIFY(settings.rememberGroupInputCommandHistory(QStringLiteral("group-command-5")));
    QCOMPARE(settings.groupInputCommandHistory().first(), QStringLiteral("group-command-5"));
    QCOMPARE(settings.groupInputCommandHistory().size(), 20);

    const KConfig file{QStringLiteral("kwingterminalrc"), KConfig::NoGlobals};
    QCOMPARE(file.group(QStringLiteral("GroupInputHistory")).readEntry("Entries", QStringList{}), settings.groupInputCommandHistory());
    QVERIFY(file.group(QStringLiteral("CommandHistory")).readEntry("Entries", QStringList{}).isEmpty());

    TerminalSettings restored;
    QCOMPARE(restored.groupInputCommandHistory(), settings.groupInputCommandHistory());
    QVERIFY(restored.clearGroupInputCommandHistory());
    QVERIFY(restored.groupInputCommandHistory().isEmpty());
    TerminalSettings cleared;
    QVERIFY(cleared.groupInputCommandHistory().isEmpty());
}

void TerminalSettingsTest::savedRecipientSetsPersistBoundAndClear()
{
    TerminalSettings settings;
    QVERIFY(settings.savedInputRecipientSets().isEmpty());
    QVERIFY(!settings.saveInputRecipientSet(QStringLiteral(""), {QStringLiteral("slot-0")}));
    QVERIFY(!settings.saveInputRecipientSet(QStringLiteral("Bad\nName"), {QStringLiteral("slot-0")}));
    QVERIFY(!settings.saveInputRecipientSet(QStringLiteral("Empty"), {}));
    QVERIFY(!settings.saveInputRecipientSet(QStringLiteral("Duplicate"), {QStringLiteral("slot-0"), QStringLiteral("slot-0")}));

    for (int index = 0; index < 20; ++index)
        QVERIFY(settings.saveInputRecipientSet(QStringLiteral("Set %1").arg(index), {QStringLiteral("slot-%1").arg(index)}));
    QCOMPARE(settings.savedInputRecipientSets().size(), 20);
    QVERIFY(!settings.saveInputRecipientSet(QStringLiteral("Overflow"), {QStringLiteral("slot-extra")}));
    QVERIFY(settings.saveInputRecipientSet(QStringLiteral("SET 0"), {QStringLiteral("slot-replaced")}));
    QCOMPARE(settings.savedInputRecipientSets().size(), 20);
    QCOMPARE(settings.savedInputRecipientSets().first().toMap().value(QStringLiteral("name")).toString(), QStringLiteral("SET 0"));
    QCOMPARE(settings.savedInputRecipientSets().first().toMap().value(QStringLiteral("targetKeys")).toStringList(),
        QStringList{QStringLiteral("slot-replaced")});
    QVERIFY(settings.savedInputRecipientSets().first().toMap().value(QStringLiteral("persistent")).toBool());

    TerminalSettings restored;
    QCOMPARE(restored.savedInputRecipientSets(), settings.savedInputRecipientSets());
    QVERIFY(restored.removeInputRecipientSet(QStringLiteral("set 0")));
    QCOMPARE(restored.savedInputRecipientSets().size(), 19);
    TerminalSettings cleared;
    QCOMPARE(cleared.savedInputRecipientSets().size(), 19);
}

void TerminalSettingsTest::commandHistoryScopesAndLegacyMigration()
{
    const auto config = KSharedConfig::openConfig(QStringLiteral("kwingterminalrc"), KConfig::NoGlobals);
    KConfigGroup historyGroup(config, QStringLiteral("CommandHistory"));
    historyGroup.writeEntry("Entries", QStringList{QStringLiteral("legacy command")});
    KConfigGroup behaviorGroup(config, QStringLiteral("Behavior"));
    behaviorGroup.writeEntry("PersistCommandHistory", true);
    QVERIFY(Kwi::syncConfig(*config));

    TerminalSettings settings;
    TerminalSettings secondWriter;
    QCOMPARE(settings.commandHistory(), QStringList{QStringLiteral("legacy command")});
    QCOMPARE(settings.commandHistoryEntries().first().toMap().value(QStringLiteral("command")).toString(),
        QStringLiteral("legacy command"));
    settings.rememberCommandHistory(QStringLiteral("git status"), QStringLiteral("/srv/project"), QString{}, QString{});
    const auto current = settings.commandHistoryEntries().first().toMap();
    QCOMPARE(current.value(QStringLiteral("directory")).toString(), QStringLiteral("/srv/project"));
    QVERIFY(current.value(QStringLiteral("sshUser")).toString().isEmpty());
    QVERIFY(current.value(QStringLiteral("sshHost")).toString().isEmpty());
    secondWriter.rememberCommandHistory(QStringLiteral("pwd"), {}, QStringLiteral("ops"),
        QStringLiteral("build.example"), QStringLiteral("file://build.example/srv/project"));
    const auto remote = secondWriter.commandHistoryEntries().first().toMap();
    QVERIFY(remote.value(QStringLiteral("directory")).toString().isEmpty());
    QCOMPARE(remote.value(QStringLiteral("remoteDirectory")).toString(), QStringLiteral("file://build.example/srv/project"));
    QCOMPARE(remote.value(QStringLiteral("sshUser")).toString(), QStringLiteral("ops"));
    QCOMPARE(remote.value(QStringLiteral("sshHost")).toString(), QStringLiteral("build.example"));
    const QStringList expectedCommands{QStringLiteral("pwd"), QStringLiteral("git status"),
        QStringLiteral("legacy command")};
    QCOMPARE(secondWriter.commandHistory(), expectedCommands);

    const auto stored = historyGroup.readEntry("Entries", QStringList{});
    QCOMPARE(stored.size(), 3);
    QVERIFY(stored.at(0).startsWith(QStringLiteral("kwing-history-v1:")));
    QVERIFY(stored.at(1).startsWith(QStringLiteral("kwing-history-v1:")));
    QVERIFY(stored.at(2).startsWith(QStringLiteral("kwing-history-v1:"))); // Legacy rows are migrated on next save.
    TerminalSettings restored;
    QCOMPARE(restored.commandHistory(), secondWriter.commandHistory());
    QCOMPARE(restored.commandHistoryEntries(), secondWriter.commandHistoryEntries());
    restored.setPersistCommandHistory(false);
    QVERIFY(restored.saveChanges());
    TerminalSettings erased;
    QVERIFY(erased.commandHistory().isEmpty());
}

void TerminalSettingsTest::sixelScrollsRightPersistsAndTracksDefaults()
{
    {
        TerminalSettings settings;
        QVERIFY(!settings.sixelScrollsRight());
        QSignalSpy changed{&settings, &TerminalPreferences::sixelScrollsRightChanged};
        settings.setSixelScrollsRight(true);
        QVERIFY(settings.sixelScrollsRight());
        QCOMPARE(changed.count(), 1);
        QVERIFY(settings.save());
    }

    const KConfig file{QStringLiteral("kwingterminalrc"), KConfig::NoGlobals};
    QCOMPARE(file.group(QStringLiteral("Terminal")).readEntry("SixelScrollsRight", false), true);
    TerminalSettings reopened;
    QVERIFY(reopened.sixelScrollsRight());
    QVERIFY(reopened.canResetTerminal());
    reopened.resetTerminalDefaults();
    QVERIFY(!reopened.sixelScrollsRight());
}

void TerminalSettingsTest::remoteThemeCatalogParsingIsBoundedAndPathRestricted()
{
    const QByteArray catalog = R"json([
        {"type":"file","path":"schemes/Zebra.itermcolors","download_url":"https://example.invalid/evil"},
        {"type":"file","path":"schemes/Amber.itermcolors"},
        {"type":"dir","path":"schemes/folder.itermcolors"},
        {"type":"file","path":"schemes/../outside.itermcolors"},
        {"type":"file","path":"schemes/not-a-theme.conf"},
        {"type":"file","path":"other/Nope.itermcolors"},
        {"type":"file","path":"schemes/sub/Deep Blue.itermcolors"},
        {"type":"file","path":"schemes/Amber.itermcolors"}
    ])json";

    const auto themes = TerminalPaletteModel::parseRemoteThemeCatalog(catalog);
    QCOMPARE(themes.size(), 3);
    QCOMPARE(themes.at(0).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("Amber"));
    QCOMPARE(themes.at(0).toMap().value(QStringLiteral("path")).toString(), QStringLiteral("schemes/Amber.itermcolors"));
    QCOMPARE(themes.at(1).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("Deep Blue"));
    QCOMPARE(themes.at(2).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("Zebra"));
    QVERIFY(TerminalPaletteModel::parseRemoteThemeCatalog(QByteArrayLiteral("not json")).isEmpty());
    QVERIFY(TerminalPaletteModel::parseRemoteThemeCatalog(QByteArray(4 * 1024 * 1024 + 1, ' ')).isEmpty());
}

void TerminalSettingsTest::inactivePaneDimmingPersistsAndClamps()
{
    QStandardPaths::setTestModeEnabled(true);
    struct RestoreTestMode {
        ~RestoreTestMode() { QStandardPaths::setTestModeEnabled(false); }
    } restoreTestMode;

    TerminalSettings settings;
    QCOMPARE(settings.inactivePaneDim(), 15);
    QSignalSpy changed{&settings, &TerminalPreferences::inactivePaneDimChanged};
    settings.setInactivePaneDim(30);
    QCOMPARE(settings.inactivePaneDim(), 30);
    QCOMPARE(changed.size(), 1);
    QVERIFY(settings.saveChanges());

    const KConfig file{QStringLiteral("kwingterminalrc"), KConfig::NoGlobals};
    QCOMPARE(file.group(QStringLiteral("Appearance")).readEntry("InactivePaneDim", 0), 30);

    settings.setInactivePaneDim(90);
    QCOMPARE(settings.inactivePaneDim(), 50);
    settings.setInactivePaneDim(-10);
    QCOMPARE(settings.inactivePaneDim(), 0);
    settings.setInactivePaneDim(30);
    QVERIFY(settings.saveChanges());

    TerminalSettings reopened;
    QCOMPARE(reopened.inactivePaneDim(), 30);
}

void TerminalSettingsTest::reviewedCrossTerminalThemeImport()
{
    QStandardPaths::setTestModeEnabled(true);
    struct RestoreTestMode {
        ~RestoreTestMode() { QStandardPaths::setTestModeEnabled(false); }
    } restoreTestMode;
    QTemporaryDir sourceDirectory;
    QVERIFY(sourceDirectory.isValid());
    const QString ghosttyPath = sourceDirectory.filePath(QStringLiteral("kwing-theme-import-ghostty.conf"));
    const QString kittyPath = sourceDirectory.filePath(QStringLiteral("kwing-theme-import-kitty.conf"));
    const QString konsolePath = sourceDirectory.filePath(QStringLiteral("sample.colorscheme"));
    const QString windowsPath = sourceDirectory.filePath(QStringLiteral("windows-themes.json"));
    const QString itermPath = sourceDirectory.filePath(QStringLiteral("iTerm-Preset.itermcolors"));
    const QString duplicateDirectory = sourceDirectory.filePath(QStringLiteral("second"));
    QVERIFY(QDir{}.mkpath(duplicateDirectory));
    const QString duplicateGhosttyPath = QDir(duplicateDirectory).filePath(QFileInfo(ghosttyPath).fileName());
    const auto writeFile = [](const QString &path, const QByteArray &contents) {
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly)) return false;
        return file.write(contents) == contents.size();
    };
    QVERIFY(writeFile(ghosttyPath,
                      "# Ghostty theme with unrelated executable settings\n"
                      "selection-foreground = cell-foreground\nforeground = #eeeeee\nbackground = #101820\ncursor-color = #ffcc00\n"
                      "selection-background = #355070\npalette = 0=#121212\npalette = 1=#ff0000\npalette = 16=#888888\n"
                      "font-family = Never Imported\ncommand = should never execute\ninclude = /tmp/other.conf\n"));
    QVERIFY(writeFile(duplicateGhosttyPath, "foreground=#f0f0f0\nbackground=#101010\n"));
    QVERIFY(writeFile(kittyPath,
                      "foreground #dddddd\nbackground #202020\ncursor #00ff00\n"
                      "selection_foreground #202020\nselection_background #aaaaaa\n"
                      "color0 #111111\ncolor1 #880000\ncolor16 #123456\nfont_family Unused\n"));
    QVERIFY(writeFile(konsolePath,
                      "[General]\nDescription=Imported Konsole\nCommand=should never execute\nBackgroundImage=/tmp/untrusted.png\n"
                      "[Foreground]\nColor=#abcdef\n"
                      "[Background]\nColor=#112233\n[Color0]\nColor=#010203\n"));
    QVERIFY(writeFile(windowsPath,
                      R"json({
// Windows Terminal settings support comments and trailing commas.
"profiles":{"defaults":{"commandline":"must-not-import"}},"schemes":[
{"name":"Windows Import","foreground":"#eeeeee","background":"#101820","cursorColor":"#ffcc00","selectionBackground":"#355070",
"black":"#121212","red":"#ff0000","green":"#00ff00","yellow":"#ffff00","blue":"#0000ff","purple":"#ff00ff","cyan":"#00ffff","white":"#ffffff",
"brightBlack":"#222222","brightRed":"#ee1111","brightGreen":"#11ee11","brightYellow":"#eeee11","brightBlue":"#1111ee","brightPurple":"#ee11ee","brightCyan":"#11eeee","brightWhite":"#eeeeee"},
{"name":"Windows Second","foreground":"#dddddd","background":"#202020"},]} )json"));
    QVERIFY(writeFile(itermPath,
                      R"xml(<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
<key>Ansi 0 Color</key><dict><key>Color Space</key><string>sRGB</string><key>Red Component</key><real>0</real><key>Green Component</key><real>0</real><key>Blue Component</key><real>0</real></dict>
<key>Ansi 1 Color (Dark)</key><dict><key>Red Component</key><real>1</real><key>Green Component</key><real>0</real><key>Blue Component</key><real>0</real></dict>
<key>Foreground Color (Light)</key><dict><key>Red Component</key><real>0.9</real><key>Green Component</key><real>0.9</real><key>Blue Component</key><real>0.9</real></dict>
<key>Foreground Color</key><dict><key>Red Component</key><real>0.9333333333</real><key>Green Component</key><real>0.9333333333</real><key>Blue Component</key><real>0.9333333333</real></dict>
<key>Background Color</key><dict><key>Red Component</key><real>0.062745098</real><key>Green Component</key><real>0.094117647</real><key>Blue Component</key><real>0.125490196</real></dict>
<key>Cursor Color</key><dict><key>Red Component</key><real>1</real><key>Green Component</key><real>0.8</real><key>Blue Component</key><real>0</real></dict>
<key>Command</key><string>must-not-import</string>
</dict></plist>)xml"));

    TerminalSettings settings;
    TerminalPaletteModel palettes(&settings);
    const QString initialScheme = settings.colorScheme();
    const QVariantList sources{QUrl::fromLocalFile(ghosttyPath),
                               QUrl::fromLocalFile(kittyPath),
                               QUrl::fromLocalFile(konsolePath),
                               QUrl::fromLocalFile(windowsPath),
                               QUrl::fromLocalFile(itermPath),
                               QUrl::fromLocalFile(duplicateGhosttyPath)};
    const auto review = palettes.reviewSchemeImports(sources);
    QVERIFY(review.value(QStringLiteral("valid")).toBool());
    QCOMPARE(review.value(QStringLiteral("entries")).toList().size(), 9);
    const auto items = review.value(QStringLiteral("entries")).toList();
    const auto ghostty = items.at(0).toMap();
    QCOMPARE(ghostty.value(QStringLiteral("name")).toString(), QStringLiteral("kwing-theme-import-ghostty"));
    QCOMPARE(ghostty.value(QStringLiteral("source")).toString(), QStringLiteral("kwing-theme-import-ghostty.conf"));
    QCOMPARE(ghostty.value(QStringLiteral("foreground")).value<QColor>(), QColor(QStringLiteral("#eeeeee")));
    QCOMPARE(ghostty.value(QStringLiteral("background")).value<QColor>(), QColor(QStringLiteral("#101820")));
    QCOMPARE(ghostty.value(QStringLiteral("explicitColors")).toInt(), 7);
    QCOMPARE(ghostty.value(QStringLiteral("ignoredPaletteEntries")).toInt(), 1);
    QCOMPARE(items.at(3).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("Windows Import"));
    QCOMPARE(items.at(4).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("Windows Second"));
    QCOMPARE(items.at(5).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("iTerm-Preset"));
    QCOMPARE(items.at(6).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("iTerm-Preset (Light)"));
    QCOMPARE(items.at(6).toMap().value(QStringLiteral("appearanceVariant")).toString(), QStringLiteral("light"));
    QCOMPARE(items.at(7).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("iTerm-Preset (Dark)"));
    QCOMPARE(items.at(7).toMap().value(QStringLiteral("appearanceVariant")).toString(), QStringLiteral("dark"));
    QCOMPARE(items.at(8).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("kwing-theme-import-ghostty (2)"));
    QVERIFY(!palettes.importReviewedSchemes(QStringLiteral("wrong-review"), false));
    QVERIFY(palettes.importReviewedSchemes(review.value(QStringLiteral("revision")).toString(), false));
    QCOMPARE(settings.colorScheme(), initialScheme);

    QString ghosttyId;
    QString kittyId;
    QString konsoleId;
    QString windowsId;
    QString itermId;
    QString itermLightId;
    QString itermDarkId;
    for (const auto &entry : palettes.entries()) {
        const auto values = entry.toMap();
        const auto name = values.value(QStringLiteral("name")).toString();
        if (name == QLatin1String("kwing-theme-import-ghostty")) ghosttyId = values.value(QStringLiteral("id")).toString();
        if (name == QLatin1String("kwing-theme-import-kitty")) kittyId = values.value(QStringLiteral("id")).toString();
        if (name == QLatin1String("Imported Konsole")) konsoleId = values.value(QStringLiteral("id")).toString();
        if (name == QLatin1String("Windows Import")) windowsId = values.value(QStringLiteral("id")).toString();
        if (name == QLatin1String("iTerm-Preset")) itermId = values.value(QStringLiteral("id")).toString();
        if (name == QLatin1String("iTerm-Preset (Light)")) itermLightId = values.value(QStringLiteral("id")).toString();
        if (name == QLatin1String("iTerm-Preset (Dark)")) itermDarkId = values.value(QStringLiteral("id")).toString();
    }
    QVERIFY(!ghosttyId.isEmpty());
    QVERIFY(!kittyId.isEmpty());
    QVERIFY(!konsoleId.isEmpty());
    QVERIFY(!windowsId.isEmpty());
    QVERIFY(!itermId.isEmpty());
    QVERIFY(!itermLightId.isEmpty());
    QVERIFY(!itermDarkId.isEmpty());
    QCOMPARE(palettes.schemeData(ghosttyId).value(QStringLiteral("ansi")).toList().at(1).value<QColor>(), QColor(QStringLiteral("#ff0000")));
    QCOMPARE(palettes.schemeData(ghosttyId).value(QStringLiteral("selectionForeground")).value<QColor>(), QColor(QStringLiteral("#eeeeee")));
    QCOMPARE(palettes.schemeData(kittyId).value(QStringLiteral("cursor")).value<QColor>(), QColor(QStringLiteral("#00ff00")));
    QCOMPARE(palettes.schemeData(konsoleId).value(QStringLiteral("foreground")).value<QColor>(), QColor(QStringLiteral("#abcdef")));
    QCOMPARE(palettes.schemeData(windowsId).value(QStringLiteral("ansi")).toList().at(1).value<QColor>(), QColor(QStringLiteral("#ff0000")));
    QCOMPARE(palettes.schemeData(windowsId).value(QStringLiteral("ansi")).toList().at(9).value<QColor>(), QColor(QStringLiteral("#ee1111")));
    QCOMPARE(palettes.schemeData(itermId).value(QStringLiteral("ansi")).toList().at(0).value<QColor>(), QColor(QStringLiteral("#000000")));
    QCOMPARE(palettes.schemeData(itermId).value(QStringLiteral("cursor")).value<QColor>(), QColor(QStringLiteral("#ffcc00")));
    QCOMPARE(palettes.schemeData(itermLightId).value(QStringLiteral("foreground")).value<QColor>(), QColor(QStringLiteral("#e6e6e6")));
    QCOMPARE(palettes.schemeData(itermDarkId).value(QStringLiteral("ansi")).toList().at(1).value<QColor>(), QColor(QStringLiteral("#ff0000")));
    QCOMPARE(items.at(2).toMap().value(QStringLiteral("explicitColors")).toInt(), 3);
    QCOMPARE(items.at(1).toMap().value(QStringLiteral("ignoredPaletteEntries")).toInt(), 1);

    const QString importedPath = ownedTerminalPalettePath(ghosttyId);
    QFile imported(importedPath);
    QVERIFY(imported.open(QIODevice::ReadOnly));
    const QByteArray safeContents = imported.readAll();
    QVERIFY(!safeContents.contains("command"));
    QVERIFY(!safeContents.contains("include"));
    QVERIFY(!safeContents.contains("font-family"));
    QVERIFY(!safeContents.contains("Color16"));
    QFile importedKonsole(ownedTerminalPalettePath(konsoleId));
    QVERIFY(importedKonsole.open(QIODevice::ReadOnly));
    const QByteArray safeKonsoleContents = importedKonsole.readAll();
    QVERIFY(!safeKonsoleContents.contains("Command"));
    QVERIFY(!safeKonsoleContents.contains("BackgroundImage"));
    QFile importedIterm(ownedTerminalPalettePath(itermId));
    QVERIFY(importedIterm.open(QIODevice::ReadOnly));
    QVERIFY(!importedIterm.readAll().contains("Command"));

    const QString changedSource = sourceDirectory.filePath(QStringLiteral("changed.conf"));
    QVERIFY(writeFile(changedSource, "foreground=#ffffff\nbackground=#000000\n"));
    const auto changedReview = palettes.reviewSchemeImports({QUrl::fromLocalFile(changedSource)});
    QVERIFY(changedReview.value(QStringLiteral("valid")).toBool());
    QVERIFY(writeFile(changedSource, "foreground=#ffffff\nbackground=#000000\ncolor0=#101010\n"));
    QVERIFY(!palettes.importReviewedSchemes(changedReview.value(QStringLiteral("revision")).toString(), false));
    QVERIFY(palettes.errorString().contains(QStringLiteral("changed"), Qt::CaseInsensitive));

    const QString invalidSource = sourceDirectory.filePath(QStringLiteral("invalid.conf"));
    QVERIFY(writeFile(invalidSource, "foreground=#not-a-color\nbackground=#000000\n"));
    const auto invalidReview = palettes.reviewSchemeImports({QUrl::fromLocalFile(invalidSource)});
    QVERIFY(!invalidReview.value(QStringLiteral("valid")).toBool());
    QVERIFY(invalidReview.value(QStringLiteral("entries")).toList().isEmpty());

#if defined(Q_OS_UNIX)
    const QString symlinkSource = sourceDirectory.filePath(QStringLiteral("linked-theme.conf"));
    QVERIFY(QFile::link(ghosttyPath, symlinkSource));
    const auto symlinkReview = palettes.reviewSchemeImports({QUrl::fromLocalFile(symlinkSource)});
    QVERIFY(!symlinkReview.value(QStringLiteral("valid")).toBool());
#endif

    const auto applyReview = palettes.reviewSchemeImports({QUrl::fromLocalFile(itermPath)});
    QVERIFY(applyReview.value(QStringLiteral("valid")).toBool());
    QVERIFY(palettes.importReviewedSchemes(applyReview.value(QStringLiteral("revision")).toString(), true));
    QString pairedFallback;
    QString pairedLight;
    QString pairedDark;
    for (const auto &entry : palettes.entries()) {
        const auto values = entry.toMap();
        const auto name = values.value(QStringLiteral("name")).toString();
        const auto id = values.value(QStringLiteral("id")).toString();
        if (name == QLatin1String("iTerm-Preset (2)")) pairedFallback = id;
        else if (name == QLatin1String("iTerm-Preset (Light) (2)")) pairedLight = id;
        else if (name == QLatin1String("iTerm-Preset (Dark) (2)")) pairedDark = id;
    }
    QVERIFY(!pairedFallback.isEmpty());
    QVERIFY(!pairedLight.isEmpty());
    QVERIFY(!pairedDark.isEmpty());
    QCOMPARE(settings.colorScheme(), pairedFallback);
    QCOMPARE(settings.lightColorScheme(), pairedLight);
    QCOMPARE(settings.darkColorScheme(), pairedDark);
}

int main(int argc, char **argv)
{
    QTemporaryDir directory;

    if (!directory.isValid()) {
        return 1;
    }

    qputenv("XDG_CONFIG_HOME", QFile::encodeName(directory.filePath(QStringLiteral("config"))));
    qputenv("XDG_CONFIG_DIRS", QFile::encodeName(directory.filePath(QStringLiteral("system-config"))));
    QGuiApplication app{argc, argv};
    TerminalSettingsTest test;

    return QTest::qExec(&test, argc, argv);
}

#include "terminalsettingstest.moc"
