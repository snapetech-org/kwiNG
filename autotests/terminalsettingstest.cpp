// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "settings/TerminalSettings.h"
#include "settings/ConfigSync_p.h"

#include <KConfig>
#include <KConfigGroup>
#include <KSharedConfig>
#include <QFile>
#include <QGuiApplication>
#include <QObject>
#include <QSignalSpy>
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
