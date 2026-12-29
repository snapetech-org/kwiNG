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
    void sixelScrollsRightPersistsAndTracksDefaults();
    void keyModeTimeoutPersistsAndClamps();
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
