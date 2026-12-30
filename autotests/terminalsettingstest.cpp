// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "settings/TerminalSettings.h"
#include "settings/TerminalPresets.h"
#include "TerminalSession.h"
#include "settings/ConfigSync_p.h"

#include <KConfig>
#include <KConfigGroup>
#include <KSharedConfig>
#include <QFile>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QObject>
#include <QSignalSpy>
#include <QString>
#include <QStringLiteral>
#include <QTemporaryDir>
#include <QTest>

using namespace Kwi;

class TerminalSettingsTest : public QObject
{
    Q_OBJECT

public:
    using QObject::QObject;

private Q_SLOTS:
    void init();
    void visualBellDefaultsOn();
    void visualBellPersists();
    void visualBellTracksBehaviorDefaults();
    void attentionNotificationFiltersPersist();
    void palettePinsPersistAndValidate();
    void profileBackgroundImageAcrossWindowPersistsAndTracksDefaults();
    void tabWidthModePersistsAndTracksDefaults();
    void newTabPositionPersistsAndTracksDefaults();
    void showTabsFullscreenPersistsAndTracksDefaults();
    void showTerminalTitleInTitlebarPersistsAndTracksDefaults();
    void useAcrylicInTabRowPersistsAndTracksDefaults();
    void confirmCloseAllTabsPersistsAndTracksDefaults();
    void alwaysOnTopPersistsAndTracksDefaults();
    void promptConvertTabsToSpacesPersistsAndTracksDefaults();
    void sixelScrollsRightPersistsAndTracksDefaults();
    void keyModeTimeoutPersistsAndClamps();
    void pasteRatesPersistAndUpdateSessions();
    void pasteRatesClampInvalidConfig();
    void customKeyboardModesPersistAndValidate();
    void paneLayoutTemplatesPersistAndValidate();
    void profileKeyboardMappingsPersistAndValidate();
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

void TerminalSettingsTest::promptConvertTabsToSpacesPersistsAndTracksDefaults()
{
    {
        TerminalSettings settings;
        QVERIFY(!settings.promptConvertTabsToSpaces());
        QSignalSpy changed{&settings, &TerminalPreferences::promptConvertTabsToSpacesChanged};
        settings.setPromptConvertTabsToSpaces(true);
        QCOMPARE(changed.count(), 1);
        QVERIFY(settings.save());
    }

    TerminalSettings reopened;
    QVERIFY(reopened.promptConvertTabsToSpaces());
    QVERIFY(reopened.canResetBehavior());
    reopened.resetBehaviorDefaults();
    QVERIFY(!reopened.promptConvertTabsToSpaces());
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

void TerminalSettingsTest::profileBackgroundImageAcrossWindowPersistsAndTracksDefaults()
{
    {
        TerminalSettings settings;
        QVERIFY(!settings.profileBackgroundImageAcrossWindow());
        QSignalSpy changed{&settings, &TerminalPreferences::profileBackgroundImageAcrossWindowChanged};
        settings.setProfileBackgroundImageAcrossWindow(true);
        QCOMPARE(changed.count(), 1);
        QVERIFY(settings.save());
    }

    const KConfig file{QStringLiteral("kwingterminalrc"), KConfig::NoGlobals};
    QCOMPARE(file.group(QStringLiteral("Appearance")).readEntry("ProfileBackgroundImageAcrossWindow", false), true);

    TerminalSettings reopened;
    QVERIFY(reopened.profileBackgroundImageAcrossWindow());
    QVERIFY(reopened.canResetAppearance());
    reopened.resetAppearanceDefaults();
    QVERIFY(!reopened.profileBackgroundImageAcrossWindow());
    QVERIFY(!reopened.canResetAppearance());
}

void TerminalSettingsTest::tabWidthModePersistsAndTracksDefaults()
{
    {
        TerminalSettings settings;
        QCOMPARE(settings.tabWidthMode(), TerminalSettings::Equal);
        QSignalSpy changed{&settings, &TerminalPreferences::tabWidthModeChanged};
        settings.setTabWidthMode(TerminalSettings::Compact);
        QCOMPARE(changed.count(), 1);
        QVERIFY(settings.save());
    }

    const KConfig file{QStringLiteral("kwingterminalrc"), KConfig::NoGlobals};
    QCOMPARE(file.group(QStringLiteral("Appearance")).readEntry("TabWidthMode", QStringLiteral("Equal")), QStringLiteral("Compact"));

    TerminalSettings reopened;
    QCOMPARE(reopened.tabWidthMode(), TerminalSettings::Compact);
    QVERIFY(reopened.canResetAppearance());
    reopened.resetAppearanceDefaults();
    QCOMPARE(reopened.tabWidthMode(), TerminalSettings::Equal);
    QVERIFY(!reopened.canResetAppearance());
}

void TerminalSettingsTest::newTabPositionPersistsAndTracksDefaults()
{
    {
        TerminalSettings settings;
        QCOMPARE(settings.newTabPosition(), TerminalSettings::AfterCurrent);
        QSignalSpy changed{&settings, &TerminalPreferences::newTabPositionChanged};
        settings.setNewTabPosition(TerminalSettings::AtEnd);
        QCOMPARE(changed.count(), 1);
        QVERIFY(settings.save());
    }

    const KConfig file{QStringLiteral("kwingterminalrc"), KConfig::NoGlobals};
    QCOMPARE(file.group(QStringLiteral("Appearance")).readEntry("NewTabPosition", QStringLiteral("AfterCurrent")), QStringLiteral("AtEnd"));

    TerminalSettings reopened;
    QCOMPARE(reopened.newTabPosition(), TerminalSettings::AtEnd);
    QVERIFY(reopened.canResetAppearance());
    reopened.resetAppearanceDefaults();
    QCOMPARE(reopened.newTabPosition(), TerminalSettings::AfterCurrent);
    QVERIFY(!reopened.canResetAppearance());
}

void TerminalSettingsTest::showTabsFullscreenPersistsAndTracksDefaults()
{
    {
        TerminalSettings settings;
        QVERIFY(!settings.showTabsFullscreen());
        QSignalSpy changed{&settings, &TerminalPreferences::showTabsFullscreenChanged};
        settings.setShowTabsFullscreen(true);
        QCOMPARE(changed.count(), 1);
        QVERIFY(settings.save());
    }

    const KConfig file{QStringLiteral("kwingterminalrc"), KConfig::NoGlobals};
    QCOMPARE(file.group(QStringLiteral("Appearance")).readEntry("ShowTabsFullscreen", false), true);

    TerminalSettings reopened;
    QVERIFY(reopened.showTabsFullscreen());
    QVERIFY(reopened.canResetAppearance());
    reopened.resetAppearanceDefaults();
    QVERIFY(!reopened.showTabsFullscreen());
    QVERIFY(!reopened.canResetAppearance());
}

void TerminalSettingsTest::showTerminalTitleInTitlebarPersistsAndTracksDefaults()
{
    {
        TerminalSettings settings;
        QVERIFY(settings.showTerminalTitleInTitlebar());
        QSignalSpy changed{&settings, &TerminalPreferences::showTerminalTitleInTitlebarChanged};
        settings.setShowTerminalTitleInTitlebar(false);
        QCOMPARE(changed.count(), 1);
        QVERIFY(settings.save());
    }

    const KConfig file{QStringLiteral("kwingterminalrc"), KConfig::NoGlobals};
    QCOMPARE(file.group(QStringLiteral("Appearance")).readEntry("ShowTerminalTitleInTitlebar", true), false);

    TerminalSettings reopened;
    QVERIFY(!reopened.showTerminalTitleInTitlebar());
    QVERIFY(reopened.canResetAppearance());
    reopened.resetAppearanceDefaults();
    QVERIFY(reopened.showTerminalTitleInTitlebar());
    QVERIFY(!reopened.canResetAppearance());
}

void TerminalSettingsTest::useAcrylicInTabRowPersistsAndTracksDefaults()
{
    {
        TerminalSettings settings;
        QVERIFY(!settings.useAcrylicInTabRow());
        QSignalSpy changed{&settings, &TerminalPreferences::useAcrylicInTabRowChanged};
        settings.setUseAcrylicInTabRow(true);
        QCOMPARE(changed.count(), 1);
        QVERIFY(settings.save());
    }

    const KConfig file{QStringLiteral("kwingterminalrc"), KConfig::NoGlobals};
    QCOMPARE(file.group(QStringLiteral("Appearance")).readEntry("UseAcrylicInTabRow", false), true);

    TerminalSettings reopened;
    QVERIFY(reopened.useAcrylicInTabRow());
    QVERIFY(reopened.canResetAppearance());
    reopened.resetAppearanceDefaults();
    QVERIFY(!reopened.useAcrylicInTabRow());
    QVERIFY(!reopened.canResetAppearance());
}

void TerminalSettingsTest::confirmCloseAllTabsPersistsAndTracksDefaults()
{
    {
        TerminalSettings settings;
        QVERIFY(settings.confirmCloseAllTabs());
        QSignalSpy changed{&settings, &TerminalPreferences::confirmCloseAllTabsChanged};
        settings.setConfirmCloseAllTabs(false);
        QCOMPARE(changed.count(), 1);
        QVERIFY(settings.save());
    }

    const KConfig file{QStringLiteral("kwingterminalrc"), KConfig::NoGlobals};
    QCOMPARE(file.group(QStringLiteral("Behavior")).readEntry("ConfirmCloseAllTabs", true), false);

    TerminalSettings reopened;
    QVERIFY(!reopened.confirmCloseAllTabs());
    QVERIFY(reopened.canResetBehavior());
    reopened.resetBehaviorDefaults();
    QVERIFY(reopened.confirmCloseAllTabs());
    QVERIFY(!reopened.canResetBehavior());
}

void TerminalSettingsTest::alwaysOnTopPersistsAndTracksDefaults()
{
    {
        TerminalSettings settings;
        QVERIFY(!settings.alwaysOnTop());
        QSignalSpy changed{&settings, &TerminalPreferences::alwaysOnTopChanged};
        settings.setAlwaysOnTop(true);
        QCOMPARE(changed.count(), 1);
        QVERIFY(settings.save());
    }

    const KConfig file{QStringLiteral("kwingterminalrc"), KConfig::NoGlobals};
    QCOMPARE(file.group(QStringLiteral("Behavior")).readEntry("AlwaysOnTop", false), true);

    TerminalSettings reopened;
    QVERIFY(reopened.alwaysOnTop());
    QVERIFY(reopened.canResetBehavior());
    reopened.resetBehaviorDefaults();
    QVERIFY(!reopened.alwaysOnTop());
    QVERIFY(!reopened.canResetBehavior());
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

void TerminalSettingsTest::keyModeTimeoutPersistsAndClamps()
{
    {
        TerminalSettings settings;
        QCOMPARE(settings.keyModeTimeoutMs(), 2000);
        settings.setKeyModeTimeoutMs(3250);
        QVERIFY(settings.save());
    }

    const KConfig file{QStringLiteral("kwingterminalrc"), KConfig::NoGlobals};
    QCOMPARE(file.group(QStringLiteral("Behavior")).readEntry("KeyModeTimeoutMs", 0), 3250);
    {
        TerminalSettings settings;
        QCOMPARE(settings.keyModeTimeoutMs(), 3250);
    }

    const auto config = KSharedConfig::openConfig(QStringLiteral("kwingterminalrc"), KConfig::NoGlobals);
    config->group(QStringLiteral("Behavior")).writeEntry("KeyModeTimeoutMs", 0);
    QVERIFY(config->syncNow());
    TerminalSettings invalidLow;
    QCOMPARE(invalidLow.keyModeTimeoutMs(), 250);

    config->group(QStringLiteral("Behavior")).writeEntry("KeyModeTimeoutMs", 12000);
    QVERIFY(config->syncNow());
    TerminalSettings invalidHigh;
    QCOMPARE(invalidHigh.keyModeTimeoutMs(), 10000);
}

void TerminalSettingsTest::pasteRatesPersistAndUpdateSessions()
{
    TerminalSettings settings;
    TerminalPresets presets{&settings};
    TerminalSession session{&settings, &presets};
    QCOMPARE(settings.quickPasteChunkBytes(), 1024);
    QCOMPARE(settings.quickPasteDelayMs(), 10);
    QCOMPARE(settings.slowPasteChunkBytes(), 16);
    QCOMPARE(settings.slowPasteDelayMs(), 125);
    QCOMPARE(session.quickPasteChunkBytes(), 1024);
    QCOMPARE(session.quickPasteDelayMs(), 10);
    QCOMPARE(session.slowPasteChunkBytes(), 16);
    QCOMPARE(session.slowPasteDelayMs(), 125);

    settings.setQuickPasteChunkBytes(1536);
    settings.setQuickPasteDelayMs(7);
    settings.setSlowPasteChunkBytes(24);
    settings.setSlowPasteDelayMs(175);
    QCOMPARE(session.quickPasteChunkBytes(), 1536);
    QCOMPARE(session.quickPasteDelayMs(), 7);
    QCOMPARE(session.slowPasteChunkBytes(), 24);
    QCOMPARE(session.slowPasteDelayMs(), 175);
    QVERIFY(settings.canResetBehavior());
    QVERIFY(settings.save());

    const KConfig file{QStringLiteral("kwingterminalrc"), KConfig::NoGlobals};
    const auto behavior = file.group(QStringLiteral("Behavior"));
    QCOMPARE(behavior.readEntry("QuickPasteChunkBytes", 0), 1536);
    QCOMPARE(behavior.readEntry("QuickPasteDelayMs", 0), 7);
    QCOMPARE(behavior.readEntry("SlowPasteChunkBytes", 0), 24);
    QCOMPARE(behavior.readEntry("SlowPasteDelayMs", 0), 175);

    TerminalSettings reopened;
    QCOMPARE(reopened.quickPasteChunkBytes(), 1536);
    QCOMPARE(reopened.quickPasteDelayMs(), 7);
    QCOMPARE(reopened.slowPasteChunkBytes(), 24);
    QCOMPARE(reopened.slowPasteDelayMs(), 175);
    reopened.resetBehaviorDefaults();
    QCOMPARE(reopened.quickPasteChunkBytes(), 1024);
    QCOMPARE(reopened.quickPasteDelayMs(), 10);
    QCOMPARE(reopened.slowPasteChunkBytes(), 16);
    QCOMPARE(reopened.slowPasteDelayMs(), 125);
}

void TerminalSettingsTest::pasteRatesClampInvalidConfig()
{
    auto config = KSharedConfig::openConfig(QStringLiteral("kwingterminalrc"), KConfig::NoGlobals);
    auto behavior = config->group(QStringLiteral("Behavior"));
    behavior.writeEntry("QuickPasteChunkBytes", 40000);
    behavior.writeEntry("QuickPasteDelayMs", -5);
    behavior.writeEntry("SlowPasteChunkBytes", 0);
    behavior.writeEntry("SlowPasteDelayMs", 5000);
    QVERIFY(config->syncNow());

    TerminalSettings settings;
    QCOMPARE(settings.quickPasteChunkBytes(), 16384);
    QCOMPARE(settings.quickPasteDelayMs(), 1);
    QCOMPARE(settings.slowPasteChunkBytes(), 1);
    QCOMPARE(settings.slowPasteDelayMs(), 1000);
}

void TerminalSettingsTest::customKeyboardModesPersistAndValidate()
{
    TerminalSettings settings;
    const QVariantList bindings{QVariantMap{{QStringLiteral("shortcut"), QStringLiteral("H")},
                                             {QStringLiteral("actionId"), QStringLiteral("pane_focus_left")}},
                                QVariantMap{{QStringLiteral("shortcut"), QStringLiteral("L")},
                                             {QStringLiteral("actionId"), QStringLiteral("pane_focus_right")},
                                             {QStringLiteral("actions"), QVariantList{
                                                  QVariantMap{{QStringLiteral("actionId"), QStringLiteral("pane_focus_right")}},
                                                  QVariantMap{{QStringLiteral("actionId"), QStringLiteral("pane_focus_left")}}}},
                                             {QStringLiteral("shared"), true}},
                                QVariantMap{{QStringLiteral("shortcut"), QStringLiteral("J")},
                                             {QStringLiteral("actionId"), QStringLiteral("terminal_send_text")},
                                             {QStringLiteral("text"), QStringLiteral("literal text")}},
                                QVariantMap{{QStringLiteral("shortcut"), QStringLiteral("K")},
                                             {QStringLiteral("actionId"), QStringLiteral("terminal_send_key")},
                                             {QStringLiteral("forwardKey"), QStringLiteral("Ctrl+S, Ctrl+C")}},
                                QVariantMap{{QStringLiteral("shortcut"), QStringLiteral("Ctrl+Alt+A, B")},
                                             {QStringLiteral("matchMode"), QStringLiteral("physical")},
                                            {QStringLiteral("triggerOnRelease"), true},
                                             {QStringLiteral("physicalStrokes"), QVariantList{
                                                  QVariantMap{{QStringLiteral("nativeScanCode"), 30},
                                                              {QStringLiteral("modifiers"), static_cast<int>(Qt::ControlModifier | Qt::AltModifier)}},
                                                  QVariantMap{{QStringLiteral("nativeScanCode"), 48}, {QStringLiteral("modifiers"), 0}}}},
                                             {QStringLiteral("actionId"), QStringLiteral("pane_focus_right")}}};
    const QVariantList modes{QVariantMap{{QStringLiteral("id"), QStringLiteral("test-mode-1")},
                                         {QStringLiteral("name"), QStringLiteral("Test mode")},
                                         {QStringLiteral("entryShortcut"), QStringLiteral("Ctrl+Alt+M, C")},
                                         {QStringLiteral("entryMatchMode"), QStringLiteral("physical")},
                                         {QStringLiteral("entryPhysicalStrokes"), QVariantList{
                                              QVariantMap{{QStringLiteral("nativeScanCode"), 50},
                                                          {QStringLiteral("modifiers"), static_cast<int>(Qt::ControlModifier | Qt::AltModifier)}},
                                              QVariantMap{{QStringLiteral("nativeScanCode"), 54}, {QStringLiteral("modifiers"), 0}}}},
                                         {QStringLiteral("timeoutMs"), 3250},
                                         {QStringLiteral("exitAfterAction"), false},
                                         {QStringLiteral("activationPolicy"), QStringLiteral("stack")},
                                         {QStringLiteral("presetNames"), QVariantList{QStringLiteral("Work"), QStringLiteral("Incident")}},
                                         {QStringLiteral("bindings"), bindings}}};
    QSignalSpy changed{&settings, &TerminalPreferences::customKeyboardModesChanged};
    QVERIFY(settings.saveCustomKeyboardModes(modes).isEmpty());
    QCOMPARE(changed.count(), 1);

    const auto parsed = QJsonDocument::fromJson(settings.customKeyboardModes().toUtf8());
    QVERIFY(parsed.isArray());
    QCOMPARE(parsed.array().size(), 1);
    const auto savedMode = parsed.array().first().toObject();
    QCOMPARE(savedMode.value(QStringLiteral("name")).toString(), QStringLiteral("Test mode"));
    QCOMPARE(savedMode.value(QStringLiteral("entryShortcut")).toString(), QStringLiteral("Ctrl+Alt+M, C"));
    QCOMPARE(savedMode.value(QStringLiteral("entryMatchMode")).toString(), QStringLiteral("physical"));
    QCOMPARE(savedMode.value(QStringLiteral("entryPhysicalStrokes")).toArray().size(), 2);
    QCOMPARE(savedMode.value(QStringLiteral("timeoutMs")).toInt(), 3250);
    QCOMPARE(savedMode.value(QStringLiteral("activationPolicy")).toString(), QStringLiteral("stack"));
    QCOMPARE(savedMode.value(QStringLiteral("presetNames")).toArray().size(), 2);
    const auto savedBindings = savedMode.value(QStringLiteral("bindings")).toArray();
    QCOMPARE(savedBindings.size(), 5);
    QCOMPARE(savedBindings.at(1).toObject().value(QStringLiteral("actions")).toArray().size(), 2);
    QVERIFY(savedBindings.at(1).toObject().value(QStringLiteral("shared")).toBool());
    QCOMPARE(savedBindings.at(2).toObject().value(QStringLiteral("text")).toString(), QStringLiteral("literal text"));
    QCOMPARE(savedBindings.at(3).toObject().value(QStringLiteral("forwardKey")).toString(), QStringLiteral("Ctrl+S, Ctrl+C"));
    QCOMPARE(savedBindings.at(4).toObject().value(QStringLiteral("matchMode")).toString(), QStringLiteral("physical"));
    QVERIFY(savedBindings.at(4).toObject().value(QStringLiteral("triggerOnRelease")).toBool());
    QCOMPARE(savedBindings.at(4).toObject().value(QStringLiteral("physicalStrokes")).toArray().size(), 2);

    const QString validSavedValue = settings.customKeyboardModes();
    QVariantList invalidModes = modes;
    QVariantMap invalidMode = invalidModes.first().toMap();
    QVariantList invalidBindings = invalidMode.value(QStringLiteral("bindings")).toList();
    QVariantMap invalidBinding = invalidBindings.first().toMap();
    invalidBinding.insert(QStringLiteral("actionId"), QStringLiteral("run_arbitrary_command"));
    invalidBindings[0] = invalidBinding;
    invalidMode.insert(QStringLiteral("bindings"), invalidBindings);
    invalidModes[0] = invalidMode;
    QVERIFY(!settings.saveCustomKeyboardModes(invalidModes).isEmpty());
    QCOMPARE(settings.customKeyboardModes(), validSavedValue);

    invalidModes = modes;
    invalidMode = invalidModes.first().toMap();
    invalidMode.insert(QStringLiteral("entryPhysicalStrokes"), QVariantList{
        QVariantMap{{QStringLiteral("nativeScanCode"), 0}, {QStringLiteral("modifiers"), static_cast<int>(Qt::ControlModifier | Qt::AltModifier)}},
        QVariantMap{{QStringLiteral("nativeScanCode"), 54}, {QStringLiteral("modifiers"), 0}}});
    invalidModes[0] = invalidMode;
    QVERIFY(!settings.saveCustomKeyboardModes(invalidModes).isEmpty());
    QCOMPARE(settings.customKeyboardModes(), validSavedValue);

    invalidModes = modes;
    invalidMode = invalidModes.first().toMap();
    invalidBindings = invalidMode.value(QStringLiteral("bindings")).toList();
    invalidBinding = invalidBindings.last().toMap();
    invalidBinding.insert(QStringLiteral("physicalStrokes"), QVariantList{QVariantMap{
        {QStringLiteral("nativeScanCode"), 0}, {QStringLiteral("modifiers"), 0}}});
    invalidBindings.last() = invalidBinding;
    invalidMode.insert(QStringLiteral("bindings"), invalidBindings);
    invalidModes[0] = invalidMode;
    QVERIFY(!settings.saveCustomKeyboardModes(invalidModes).isEmpty());
    QCOMPARE(settings.customKeyboardModes(), validSavedValue);

    invalidModes = modes;
    invalidMode = invalidModes.first().toMap();
    invalidMode.insert(QStringLiteral("activationPolicy"), QStringLiteral("teleport"));
    invalidModes[0] = invalidMode;
    QVERIFY(!settings.saveCustomKeyboardModes(invalidModes).isEmpty());
    QCOMPARE(settings.customKeyboardModes(), validSavedValue);

    invalidModes = modes;
    invalidMode = invalidModes.first().toMap();
    invalidBindings = invalidMode.value(QStringLiteral("bindings")).toList();
    invalidBinding = invalidBindings.at(2).toMap();
    invalidBinding.insert(QStringLiteral("text"), QStringLiteral("danger\nline"));
    invalidBindings[2] = invalidBinding;
    invalidMode.insert(QStringLiteral("bindings"), invalidBindings);
    invalidModes[0] = invalidMode;
    QVERIFY(!settings.saveCustomKeyboardModes(invalidModes).isEmpty());
    QCOMPARE(settings.customKeyboardModes(), validSavedValue);

    invalidModes = modes;
    invalidMode = invalidModes.first().toMap();
    invalidBindings = invalidMode.value(QStringLiteral("bindings")).toList();
    invalidBinding = invalidBindings.at(3).toMap();
    invalidBinding.insert(QStringLiteral("forwardKey"), QStringLiteral("Ctrl+S, Ctrl+C, Ctrl+X, Ctrl+V, Ctrl+Z"));
    invalidBindings[3] = invalidBinding;
    invalidMode.insert(QStringLiteral("bindings"), invalidBindings);
    invalidModes[0] = invalidMode;
    QVERIFY(!settings.saveCustomKeyboardModes(invalidModes).isEmpty());
    QCOMPARE(settings.customKeyboardModes(), validSavedValue);

    TerminalSettings scopedSettings;
    const QVariantList scopedModes{
        QVariantMap{{QStringLiteral("id"), QStringLiteral("scope-one")},
                    {QStringLiteral("name"), QStringLiteral("Scope One")},
                    {QStringLiteral("entryShortcut"), QStringLiteral("Ctrl+Alt+1")},
                    {QStringLiteral("timeoutMs"), 2000},
                    {QStringLiteral("bindings"), QVariantList{QVariantMap{
                         {QStringLiteral("shortcut"), QStringLiteral("A")},
                         {QStringLiteral("actionId"), QStringLiteral("pane_focus_left")},
                         {QStringLiteral("sharingPolicy"), QStringLiteral("selected")},
                         {QStringLiteral("sharedModeIds"), QVariantList{QStringLiteral("scope-two")}}}}}},
        QVariantMap{{QStringLiteral("id"), QStringLiteral("scope-two")},
                    {QStringLiteral("name"), QStringLiteral("Scope Two")},
                    {QStringLiteral("entryShortcut"), QStringLiteral("Ctrl+Alt+2")},
                    {QStringLiteral("timeoutMs"), 2000},
                    {QStringLiteral("bindings"), QVariantList{QVariantMap{
                         {QStringLiteral("shortcut"), QStringLiteral("B")},
                         {QStringLiteral("actionId"), QStringLiteral("pane_focus_right")},
                         {QStringLiteral("sharingPolicy"), QStringLiteral("except")},
                         {QStringLiteral("sharedModeIds"), QVariantList{QStringLiteral("scope-one")}}}}}}};
    QVERIFY(scopedSettings.saveCustomKeyboardModes(scopedModes).isEmpty());
    const auto savedScopedModes = QJsonDocument::fromJson(scopedSettings.customKeyboardModes().toUtf8()).array();
    QCOMPARE(savedScopedModes.at(0).toObject().value(QStringLiteral("bindings")).toArray().first().toObject()
                 .value(QStringLiteral("sharingPolicy")).toString(),
             QStringLiteral("selected"));
    QCOMPARE(savedScopedModes.at(1).toObject().value(QStringLiteral("bindings")).toArray().first().toObject()
                 .value(QStringLiteral("sharingPolicy")).toString(),
             QStringLiteral("except"));
    QVariantList invalidScopeModes = scopedModes;
    QVariantMap invalidScopeMode = invalidScopeModes.first().toMap();
    QVariantList invalidScopeBindings = invalidScopeMode.value(QStringLiteral("bindings")).toList();
    QVariantMap invalidScopeBinding = invalidScopeBindings.first().toMap();
    invalidScopeBinding.insert(QStringLiteral("sharedModeIds"), QVariantList{QStringLiteral("missing-mode")});
    invalidScopeBindings[0] = invalidScopeBinding;
    invalidScopeMode.insert(QStringLiteral("bindings"), invalidScopeBindings);
    invalidScopeModes[0] = invalidScopeMode;
    QVERIFY(!scopedSettings.saveCustomKeyboardModes(invalidScopeModes).isEmpty());

    TerminalSettings reopened;
    QCOMPARE(reopened.customKeyboardModes(), scopedSettings.customKeyboardModes());
}

void TerminalSettingsTest::paneLayoutTemplatesPersistAndValidate()
{
    TerminalSettings settings;
    const QString validLayout = QStringLiteral(
        R"({"version":1,"paneCount":3,"root":{"orientation":1,"ratio":0.6,"first":{"pane":0},"second":{"orientation":2,"ratio":0.5,"first":{"pane":1},"second":{"pane":2}}}})");
    const QVariantList templates{QVariantMap{{QStringLiteral("name"), QStringLiteral("Incident")},
                                               {QStringLiteral("layout"), validLayout}}};
    QSignalSpy changed{&settings, &TerminalPreferences::paneLayoutTemplatesChanged};
    QVERIFY(settings.savePaneLayoutTemplates(templates).isEmpty());
    QCOMPARE(changed.count(), 1);

    auto savedTemplates = QJsonDocument::fromJson(settings.paneLayoutTemplates().toUtf8()).array();
    QCOMPARE(savedTemplates.size(), 1);
    QCOMPARE(savedTemplates.first().toObject().value(QStringLiteral("name")).toString(), QStringLiteral("Incident"));
    QCOMPARE(savedTemplates.first().toObject().value(QStringLiteral("layout")).toObject().value(QStringLiteral("paneCount")).toInt(), 3);

    QJsonObject stackedLayout = QJsonDocument::fromJson(validLayout.toUtf8()).object();
    stackedLayout.insert(QStringLiteral("version"), 2);
    stackedLayout.insert(QStringLiteral("stacked"), true);
    const QVariantList stackedTemplates{QVariantMap{{QStringLiteral("name"), QStringLiteral("Stacked")},
                                                     {QStringLiteral("layout"), QVariant::fromValue(stackedLayout.toVariantMap())}}};
    QVERIFY(settings.savePaneLayoutTemplates(stackedTemplates).isEmpty());
    savedTemplates = QJsonDocument::fromJson(settings.paneLayoutTemplates().toUtf8()).array();
    QCOMPARE(savedTemplates.first().toObject().value(QStringLiteral("layout")).toObject().value(QStringLiteral("stacked")).toBool(), true);

    QJsonObject floatingLayout = stackedLayout;
    floatingLayout.insert(QStringLiteral("version"), 4);
    floatingLayout.insert(QStringLiteral("floatingPanesVisible"), true);
    const auto floatingStackId = QStringLiteral("f182cc6a-0cf4-4ee9-ad73-20a7aa03e82b");
    floatingLayout.insert(QStringLiteral("floatingPanes"), QJsonArray{
        QJsonObject{{QStringLiteral("pane"), 1}, {QStringLiteral("x"), 0.2}, {QStringLiteral("y"), 0.15},
            {QStringLiteral("width"), 0.5}, {QStringLiteral("height"), 0.6}, {QStringLiteral("pinned"), true},
            {QStringLiteral("stack"), floatingStackId}},
        QJsonObject{{QStringLiteral("pane"), 2}, {QStringLiteral("x"), 0.2}, {QStringLiteral("y"), 0.15},
            {QStringLiteral("width"), 0.5}, {QStringLiteral("height"), 0.6}, {QStringLiteral("pinned"), false},
            {QStringLiteral("stack"), floatingStackId}}});
    const QVariantList floatingTemplates{QVariantMap{{QStringLiteral("name"), QStringLiteral("Floating")},
        {QStringLiteral("layout"), QVariant::fromValue(floatingLayout.toVariantMap())}}};
    QVERIFY(settings.savePaneLayoutTemplates(floatingTemplates).isEmpty());
    savedTemplates = QJsonDocument::fromJson(settings.paneLayoutTemplates().toUtf8()).array();
    QCOMPARE(savedTemplates.first().toObject().value(QStringLiteral("layout")).toObject().value(QStringLiteral("floatingPanes")).toArray().size(), 2);

    const QString savedValue = settings.paneLayoutTemplates();
    QVariantList invalidTemplates = templates;
    QVariantMap invalid = invalidTemplates.first().toMap();
    invalid.insert(QStringLiteral("name"), QStringLiteral(" incident "));
    invalidTemplates.append(invalid);
    QVERIFY(!settings.savePaneLayoutTemplates(invalidTemplates).isEmpty());
    QCOMPARE(settings.paneLayoutTemplates(), savedValue);

    invalidTemplates = floatingTemplates;
    invalid = invalidTemplates.first().toMap();
    auto invalidFloatingLayout = floatingLayout;
    invalidFloatingLayout.insert(QStringLiteral("floatingPanes"), QJsonArray{QJsonObject{{QStringLiteral("pane"), 1},
        {QStringLiteral("x"), 0.8}, {QStringLiteral("y"), 0.15}, {QStringLiteral("width"), 0.5},
        {QStringLiteral("height"), 0.6}, {QStringLiteral("pinned"), false}}});
    invalid.insert(QStringLiteral("layout"), QVariant::fromValue(invalidFloatingLayout.toVariantMap()));
    invalidTemplates[0] = invalid;
    QVERIFY(!settings.savePaneLayoutTemplates(invalidTemplates).isEmpty());
    QCOMPARE(settings.paneLayoutTemplates(), savedValue);

    invalidFloatingLayout = floatingLayout;
    auto singletonStackEntries = invalidFloatingLayout.value(QStringLiteral("floatingPanes")).toArray();
    auto singletonStackPane = singletonStackEntries.last().toObject();
    singletonStackPane.insert(QStringLiteral("stack"), QString{});
    singletonStackEntries[1] = singletonStackPane;
    invalidFloatingLayout.insert(QStringLiteral("floatingPanes"), singletonStackEntries);
    invalid.insert(QStringLiteral("layout"), QVariant::fromValue(invalidFloatingLayout.toVariantMap()));
    invalidTemplates[0] = invalid;
    QVERIFY(!settings.savePaneLayoutTemplates(invalidTemplates).isEmpty());
    QCOMPARE(settings.paneLayoutTemplates(), savedValue);

    invalidTemplates = templates;
    invalid = invalidTemplates.first().toMap();
    invalid.insert(QStringLiteral("layout"), QStringLiteral(
        R"({"version":1,"paneCount":3,"root":{"orientation":1,"ratio":0.6,"first":{"pane":0},"second":{"orientation":2,"ratio":0.5,"first":{"pane":1},"second":{"pane":1}}}})"));
    invalidTemplates[0] = invalid;
    QVERIFY(!settings.savePaneLayoutTemplates(invalidTemplates).isEmpty());
    QCOMPARE(settings.paneLayoutTemplates(), savedValue);

    invalidTemplates = templates;
    invalid = invalidTemplates.first().toMap();
    invalid.insert(QStringLiteral("layout"), QStringLiteral(
        R"({"version":2,"paneCount":3,"stacked":"yes","root":{"orientation":1,"ratio":0.6,"first":{"pane":0},"second":{"orientation":2,"ratio":0.5,"first":{"pane":1},"second":{"pane":2}}}})"));
    invalidTemplates[0] = invalid;
    QVERIFY(!settings.savePaneLayoutTemplates(invalidTemplates).isEmpty());
    QCOMPARE(settings.paneLayoutTemplates(), savedValue);

    invalidTemplates = templates;
    invalid = invalidTemplates.first().toMap();
    invalid.insert(QStringLiteral("layout"), QStringLiteral("{}"));
    invalidTemplates[0] = invalid;
    QVERIFY(!settings.savePaneLayoutTemplates(invalidTemplates).isEmpty());
    QCOMPARE(settings.paneLayoutTemplates(), savedValue);

    TerminalSettings reopened;
    QCOMPARE(reopened.paneLayoutTemplates(), savedValue);
}

void TerminalSettingsTest::profileKeyboardMappingsPersistAndValidate()
{
    TerminalSettings settings;
    const QVariantList mappings{
        QVariantMap{{QStringLiteral("presetName"), QStringLiteral("Work")},
                    {QStringLiteral("shortcut"), QStringLiteral("Ctrl+Alt+H")},
                    {QStringLiteral("actionId"), QStringLiteral("terminal_send_text")},
                    {QStringLiteral("text"), QStringLiteral("printf 'profile mapping'")}},
        QVariantMap{{QStringLiteral("presetName"), QStringLiteral("Work")},
                    {QStringLiteral("shortcut"), QStringLiteral("Ctrl+Alt+K")},
                    {QStringLiteral("actionId"), QStringLiteral("terminal_send_key")},
                    {QStringLiteral("forwardKey"), QStringLiteral("Ctrl+S, Ctrl+C")}},
        QVariantMap{{QStringLiteral("presetName"), QStringLiteral("Work")},
                    {QStringLiteral("shortcut"), QStringLiteral("Ctrl+Alt+A")},
                    {QStringLiteral("matchMode"), QStringLiteral("physical")},
                    {QStringLiteral("nativeScanCode"), 30},
                    {QStringLiteral("modifiers"), static_cast<int>(Qt::ControlModifier | Qt::AltModifier)},
                    {QStringLiteral("actionId"), QStringLiteral("terminal_ignore")}},
        QVariantMap{{QStringLiteral("presetName"), QStringLiteral("Incident")},
                    {QStringLiteral("shortcut"), QStringLiteral("Ctrl+Alt+H")},
                    {QStringLiteral("actionId"), QStringLiteral("terminal_ignore")}}};
    QSignalSpy changed{&settings, &TerminalPreferences::profileKeyboardMappingsChanged};
    QVERIFY(settings.saveProfileKeyboardMappings(mappings).isEmpty());
    QCOMPARE(changed.count(), 1);
    const QJsonDocument parsed = QJsonDocument::fromJson(settings.profileKeyboardMappings().toUtf8());
    QVERIFY(parsed.isArray());
    QCOMPARE(parsed.array().size(), 4);
    QCOMPARE(parsed.array().at(1).toObject().value(QStringLiteral("forwardKey")).toString(), QStringLiteral("Ctrl+S, Ctrl+C"));
    QCOMPARE(parsed.array().at(2).toObject().value(QStringLiteral("matchMode")).toString(), QStringLiteral("physical"));
    QCOMPARE(parsed.array().at(2).toObject().value(QStringLiteral("nativeScanCode")).toInt(), 30);

    const QString validSavedValue = settings.profileKeyboardMappings();
    QVariantList invalidMappings = mappings;
    invalidMappings[1] = QVariantMap{{QStringLiteral("presetName"), QStringLiteral("Work")},
                                     {QStringLiteral("shortcut"), QStringLiteral("Alt+Ctrl+H")},
                                     {QStringLiteral("actionId"), QStringLiteral("terminal_ignore")}};
    QVERIFY(!settings.saveProfileKeyboardMappings(invalidMappings).isEmpty());
    QCOMPARE(settings.profileKeyboardMappings(), validSavedValue);

    invalidMappings = mappings;
    QVariantMap invalidPhysicalMapping = invalidMappings.at(2).toMap();
    invalidPhysicalMapping.insert(QStringLiteral("shortcut"), QStringLiteral("Ctrl+Alt+A, B"));
    invalidMappings[2] = invalidPhysicalMapping;
    QVERIFY(!settings.saveProfileKeyboardMappings(invalidMappings).isEmpty());
    QCOMPARE(settings.profileKeyboardMappings(), validSavedValue);

    invalidMappings = mappings;
    invalidPhysicalMapping = invalidMappings.at(2).toMap();
    invalidPhysicalMapping.insert(QStringLiteral("nativeScanCode"), 0);
    invalidMappings[2] = invalidPhysicalMapping;
    QVERIFY(!settings.saveProfileKeyboardMappings(invalidMappings).isEmpty());
    QCOMPARE(settings.profileKeyboardMappings(), validSavedValue);

    invalidMappings = mappings;
    QVariantMap invalidMapping = invalidMappings.first().toMap();
    invalidMapping.insert(QStringLiteral("text"), QStringLiteral("line one\nline two"));
    invalidMappings[0] = invalidMapping;
    QVERIFY(!settings.saveProfileKeyboardMappings(invalidMappings).isEmpty());
    QCOMPARE(settings.profileKeyboardMappings(), validSavedValue);

    invalidMappings = mappings;
    invalidMapping = invalidMappings.first().toMap();
    invalidMapping.insert(QStringLiteral("actionId"), QStringLiteral("launch_arbitrary_command"));
    invalidMappings[0] = invalidMapping;
    QVERIFY(!settings.saveProfileKeyboardMappings(invalidMappings).isEmpty());
    QCOMPARE(settings.profileKeyboardMappings(), validSavedValue);

    TerminalSettings reopened;
    QCOMPARE(reopened.profileKeyboardMappings(), settings.profileKeyboardMappings());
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
