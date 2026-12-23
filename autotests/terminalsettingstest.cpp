// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "settings/TerminalSettings.h"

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
};

void TerminalSettingsTest::init()
{
    const auto config = KSharedConfig::openConfig(QStringLiteral("kwingterminalrc"), KConfig::NoGlobals);
    const auto groups = config->groupList();

    for (const QString &group : groups) {
        config->deleteGroup(group);
    }

    QVERIFY(config->sync());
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
