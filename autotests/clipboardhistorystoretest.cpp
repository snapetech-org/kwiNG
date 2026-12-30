// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "settings/ClipboardHistoryStore.h"
#include "settings/ConfigSync_p.h"

#include <KConfigGroup>
#include <KSharedConfig>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

using namespace Kwi;

class ClipboardHistoryStoreTest final : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void persistenceIsOptInAndDisablingErasesSavedText();
    void historyIsBoundedAndDeduplicated();
    void existingHistoryIsBoundedOnLoad();
};

void ClipboardHistoryStoreTest::persistenceIsOptInAndDisablingErasesSavedText()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto file = QDir{directory.path()}.filePath(QStringLiteral("clipboardrc"));
    ClipboardHistoryStore store{file};
    QVERIFY(!store.persistentEnabled());
    store.addEntry(QStringLiteral("not saved while disabled"));
    QVERIFY(store.entries().isEmpty());

    store.setPersistentEnabled(true);
    QVERIFY(store.persistentEnabled());
    store.addEntry(QStringLiteral("private note"));
    store.addEntry(QStringLiteral("build output"));
    store.addEntry(QStringLiteral("private note"));
    QCOMPARE(store.entries(), QStringList({QStringLiteral("private note"), QStringLiteral("build output")}));

    ClipboardHistoryStore reopened{file};
    QVERIFY(reopened.persistentEnabled());
    QCOMPARE(reopened.entries(), store.entries());

    store.clear();
    QVERIFY(store.entries().isEmpty());
    QVERIFY(store.persistentEnabled());
    store.addEntry(QStringLiteral("erase on disable"));
    store.setPersistentEnabled(false);
    QVERIFY(!store.persistentEnabled());
    QVERIFY(store.entries().isEmpty());

    QFile persistedConfig{file};
    QVERIFY(persistedConfig.open(QIODevice::ReadOnly));
    const auto savedBytes = persistedConfig.readAll();
    QVERIFY(!savedBytes.contains("private note"));
    QVERIFY(!savedBytes.contains("build output"));
    QVERIFY(!savedBytes.contains("erase on disable"));
    ClipboardHistoryStore disabledOnRestart{file};
    QVERIFY(!disabledOnRestart.persistentEnabled());
    QVERIFY(disabledOnRestart.entries().isEmpty());
}

void ClipboardHistoryStoreTest::historyIsBoundedAndDeduplicated()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto file = QDir{directory.path()}.filePath(QStringLiteral("clipboardrc"));
    ClipboardHistoryStore store{file};
    store.setPersistentEnabled(true);
    store.addEntry({});
    store.addEntry(QString(32769, QLatin1Char('x')));
    for (int index = 0; index < 25; ++index) {
        store.addEntry(QStringLiteral("entry %1").arg(index));
    }
    QCOMPARE(store.entries().size(), 20);
    QCOMPARE(store.entries().first(), QStringLiteral("entry 24"));
    QCOMPARE(store.entries().last(), QStringLiteral("entry 5"));

    store.addEntry(QStringLiteral("entry 10"));
    QCOMPARE(store.entries().first(), QStringLiteral("entry 10"));
    QCOMPARE(store.entries().count(QStringLiteral("entry 10")), 1);
    QCOMPARE(store.entries().size(), 20);
}

void ClipboardHistoryStoreTest::existingHistoryIsBoundedOnLoad()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto file = QDir{directory.path()}.filePath(QStringLiteral("clipboardrc"));
    const auto config = KSharedConfig::openConfig(file, KConfig::NoGlobals);
    KConfigGroup group{config, QStringLiteral("ClipboardHistory")};
    group.writeEntry(QStringLiteral("SaveToDisk"), true);
    QStringList entries{QStringLiteral("first"), QStringLiteral("first"), QString(32769, QLatin1Char('x'))};
    for (int index = 0; index < 25; ++index) {
        entries.append(QStringLiteral("entry %1").arg(index));
    }
    group.writeEntry(QStringLiteral("Entries"), entries);
    QVERIFY(syncConfig(*config));

    ClipboardHistoryStore store{file};
    QCOMPARE(store.entries().size(), 20);
    QCOMPARE(store.entries().first(), QStringLiteral("first"));
    QCOMPARE(store.entries().last(), QStringLiteral("entry 18"));
    QCOMPARE(group.readEntry(QStringLiteral("Entries"), QStringList{}), store.entries());
}

QTEST_GUILESS_MAIN(ClipboardHistoryStoreTest)

#include "clipboardhistorystoretest.moc"
