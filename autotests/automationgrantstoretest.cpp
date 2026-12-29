// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "settings/AutomationGrantStore.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

using namespace Kwi;

class AutomationGrantStoreTest final : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void createsPersistsAndRevokesScopedTokens();
    void rejectsInvalidGrantRequests();
};

void AutomationGrantStoreTest::createsPersistsAndRevokesScopedTokens()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto file = QDir{directory.path()}.filePath(QStringLiteral("automationrc"));
    AutomationGrantStore store{file};
    QCOMPARE(store.grants().size(), 0);

    const auto created = store.createGrant(QStringLiteral("Test editor"), {QStringLiteral("focusSession")});
    QVERIFY(created.value(QStringLiteral("ok")).toBool());
    const auto id = created.value(QStringLiteral("id")).toString();
    const auto token = created.value(QStringLiteral("token")).toString();
    QVERIFY(!id.isEmpty());
    QVERIFY(token.startsWith(QStringLiteral("kwng_")));
    QVERIFY(token.size() > 40);
    QFile persistedConfig{file};
    QVERIFY(persistedConfig.open(QIODevice::ReadOnly));
    QVERIFY(!persistedConfig.readAll().contains(token.toUtf8()));
    QCOMPARE(store.grants().size(), 1);
    QVERIFY(!store.grants().first().toMap().contains(QStringLiteral("token")));
    QVERIFY(store.allows(token, QStringLiteral("focusSession")));
    QVERIFY(!store.allows(token, QStringLiteral("readSessions")));
    QVERIFY(!store.allows(token + QLatin1Char('x'), QStringLiteral("focusSession")));

    AutomationGrantStore reloaded{file};
    QVERIFY(reloaded.allows(token, QStringLiteral("focusSession")));
    QVERIFY(reloaded.revokeGrant(id));
    QVERIFY(!reloaded.allows(token, QStringLiteral("focusSession")));
    QTRY_VERIFY_WITH_TIMEOUT(!store.allows(token, QStringLiteral("focusSession")), 5000);
    QVERIFY(!store.revokeGrant(id));
}

void AutomationGrantStoreTest::rejectsInvalidGrantRequests()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    AutomationGrantStore store{QDir{directory.path()}.filePath(QStringLiteral("automationrc"))};
    QVERIFY(!store.createGrant(QString{}, {QStringLiteral("focusSession")}).value(QStringLiteral("ok")).toBool());
    QVERIFY(!store.createGrant(QStringLiteral("No scope"), {}).value(QStringLiteral("ok")).toBool());
    QVERIFY(!store.createGrant(QStringLiteral("Unknown scope"), {QStringLiteral("spawnShell")}).value(QStringLiteral("ok")).toBool());
    QVERIFY(!store.allows(QStringLiteral("short"), QStringLiteral("focusSession")));
    QVERIFY(!store.revokeGrant(QStringLiteral("not-an-id")));
    QCOMPARE(store.grants().size(), 0);
}

QTEST_GUILESS_MAIN(AutomationGrantStoreTest)
#include "automationgrantstoretest.moc"
