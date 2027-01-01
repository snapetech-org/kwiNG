// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "TerminalTab.h"
#include "PaneNode.h"
#include "TerminalSession.h"
#include "settings/TerminalPresets.h"
#include "settings/TerminalSettings.h"

#include <KLocalizedString>
#include <QAbstractItemModelTester>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QList>
#include <QObject>
#include <QPersistentModelIndex>
#include <QPointer>
#include <QRectF>
#include <QSignalSpy>
#include <QString>
#include <QStringLiteral>
#include <QTemporaryDir>
#include <QTest>
#include <QVariant>
#include <memory>

using namespace Kwi;

namespace
{
struct Sessions {
    TerminalSettings settings;
    TerminalPresets presets{&settings};
    QObject owner;

    TerminalSession *create()
    {
        return new TerminalSession{&settings, &presets, &owner};
    }
};
}

class TerminalTabTest : public QObject
{
    Q_OBJECT

public:
    using QObject::QObject;

private Q_SLOTS:
    void splitDirections_data();
    void splitDirections();
    void removingPanesCollapsesBranches();
    void movingPanesPreservesIdentity();
    void transferringSubtreesPreservesIdentity();
    void peersSwitchInPlaceAcrossPanes();
    void takingPeerLeavesItsPaneAndSiblingsIntact();
    void equalizingRespectsOrientation();
    void navigationAndResizing();
    void titlesStatusAndMaximization();
    void pendingBellsFollowPanes();
};

void TerminalTabTest::splitDirections_data()
{
    QTest::addColumn<Qt::Edge>("edge");
    QTest::addColumn<Qt::Orientation>("orientation");
    QTest::addColumn<QRectF>("newGeometry");
    QTest::newRow("left") << Qt::LeftEdge << Qt::Horizontal << QRectF{0, 0, 0.5, 1};
    QTest::newRow("right") << Qt::RightEdge << Qt::Horizontal << QRectF{0.5, 0, 0.5, 1};
    QTest::newRow("above") << Qt::TopEdge << Qt::Vertical << QRectF{0, 0, 1, 0.5};
    QTest::newRow("below") << Qt::BottomEdge << Qt::Vertical << QRectF{0, 0.5, 1, 0.5};
}

// Splitting divides the selected pane and focuses the new terminal.
void TerminalTabTest::splitDirections()
{
    QFETCH(Qt::Edge, edge);
    QFETCH(Qt::Orientation, orientation);
    QFETCH(QRectF, newGeometry);
    Sessions sessions;
    auto *first = sessions.create();
    TerminalTab tab{first};
    QAbstractItemModelTester tester{&tab, QAbstractItemModelTester::FailureReportingMode::QtTest};
    QPointer<PaneNode> original{tab.root()};
    QPersistentModelIndex originalIndex{tab.index(0)};
    auto *second = sessions.create();
    QVERIFY(tab.splitPane(first, second, edge));
    QCOMPARE(tab.paneCount(), 2);
    QCOMPARE(tab.currentSession(), second);
    QCOMPARE(tab.root()->orientation(), orientation);
    QCOMPARE(tab.root()->ratio(), 0.5);
    QCOMPARE(tab.paneForSession(first), original.data());
    QCOMPARE(tab.normalizedGeometry(tab.paneForSession(second)), newGeometry);
    QCOMPARE(originalIndex.data(TerminalTab::SessionRole).value<TerminalSession *>(), first);
    QCOMPARE(original->parentNode(), tab.root());
}

// Removing a pane preserves its siblings and collapses the redundant split.
void TerminalTabTest::removingPanesCollapsesBranches()
{
    Sessions sessions;
    auto *first = sessions.create();
    auto *second = sessions.create();
    TerminalTab tab{first};
    QAbstractItemModelTester tester{&tab, QAbstractItemModelTester::FailureReportingMode::QtTest};
    QVERIFY(tab.splitPane(first, second, Qt::RightEdge));
    auto *third = sessions.create();
    QVERIFY(tab.splitPane(second, third, Qt::BottomEdge));
    QPointer<PaneNode> branch{tab.paneForSession(second)->parentNode()};
    auto *thirdPane = tab.paneForSession(third);
    const std::unique_ptr<PaneNode> removed{tab.takePane(second)};
    QVERIFY(removed);
    QVERIFY(!removed->parent());
    QVERIFY(branch.isNull());
    QCOMPARE(tab.paneCount(), 2);
    QCOMPARE(tab.currentSession(), third);
    QCOMPARE(tab.paneForSession(third), thirdPane);
    QCOMPARE(tab.normalizedGeometry(thirdPane), QRectF(0.5, 0, 0.5, 1));

    const std::unique_ptr<PaneNode> active{tab.takePane(third)};
    QCOMPARE(tab.root()->session(), first);
    QCOMPARE(tab.currentSession(), first);
    QCOMPARE(tab.normalizedGeometry(tab.root()), QRectF(0, 0, 1, 1));

    const std::unique_ptr<PaneNode> last{tab.takePane(first)};
    QVERIFY(!tab.root());
    QVERIFY(!tab.currentSession());
    QCOMPARE(tab.paneCount(), 0);
}

// Rearranging panes retains session objects and persistent model indexes.
void TerminalTabTest::movingPanesPreservesIdentity()
{
    Sessions sessions;
    auto *first = sessions.create();
    auto *second = sessions.create();
    TerminalTab tab{first};
    QAbstractItemModelTester tester{&tab, QAbstractItemModelTester::FailureReportingMode::QtTest};
    QVERIFY(tab.splitPane(first, second, Qt::RightEdge));
    auto *third = sessions.create();
    QVERIFY(tab.splitPane(second, third, Qt::RightEdge));
    QPersistentModelIndex firstIndex{tab.index(0)};
    QPersistentModelIndex secondIndex{tab.index(1)};
    QPersistentModelIndex thirdIndex{tab.index(2)};
    auto *firstPane = tab.paneForSession(first);
    QVERIFY(tab.movePane(first, third, Qt::BottomEdge));
    QCOMPARE(tab.sessions(), QList<TerminalSession *>({second, third, first}));
    QCOMPARE(firstIndex.row(), 2);
    QCOMPARE(secondIndex.row(), 0);
    QCOMPARE(thirdIndex.row(), 1);
    QCOMPARE(firstIndex.data(TerminalTab::PaneRole).value<PaneNode *>(), firstPane);
    QCOMPARE(tab.currentSession(), third);

    QVERIFY(tab.movePane(first, third, Qt::RightEdge));
    QCOMPARE(tab.paneForSession(first)->parentNode()->orientation(), Qt::Horizontal);
    QCOMPARE(firstIndex.row(), 2);
    QVERIFY(!tab.movePane(first, first, Qt::LeftEdge));
    QCOMPARE(tab.paneCount(), 3);
}

// Moving a subtree between tabs retains its layout and terminal ownership.
void TerminalTabTest::transferringSubtreesPreservesIdentity()
{
    Sessions sessions;
    auto *first = sessions.create();
    auto *second = sessions.create();
    auto *third = sessions.create();
    TerminalTab source{first};
    TerminalTab destination{third};
    QAbstractItemModelTester sourceTester{&source, QAbstractItemModelTester::FailureReportingMode::QtTest};
    QAbstractItemModelTester destinationTester{&destination, QAbstractItemModelTester::FailureReportingMode::QtTest};
    QVERIFY(source.splitPane(first, second, Qt::BottomEdge));
    source.root()->setRatio(0.3);
    auto *firstPane = source.paneForSession(first);
    auto *secondPane = source.paneForSession(second);
    std::unique_ptr<PaneNode> subtree{source.takeRoot()};
    QVERIFY(!source.root());
    QVERIFY(!source.currentSession());
    QVERIFY(!subtree->parent());
    QVERIFY(!destination.insertPane(subtree.get(), first, Qt::RightEdge));
    QVERIFY(!subtree->parent());
    QVERIFY(destination.insertPane(subtree.get(), third, Qt::RightEdge));
    QCOMPARE(firstPane->parentNode(), subtree.release());
    QCOMPARE(destination.paneCount(), 3);
    QCOMPARE(destination.paneForSession(first), firstPane);
    QCOMPARE(destination.paneForSession(second), secondPane);
    QCOMPARE(firstPane->parentNode()->ratio(), 0.3);
    QCOMPARE(first->parent(), firstPane);
    QCOMPARE(second->parent(), secondPane);
    QCOMPARE(destination.currentSession(), first);
    QCOMPARE(destination.normalizedGeometry(firstPane), QRectF(0.5, 0, 0.5, 0.3));

    std::unique_ptr<PaneNode> pane{destination.takePane(first)};
    QCOMPARE(destination.currentSession(), second);
    QVERIFY(!source.insertPane(pane.get(), third, Qt::LeftEdge));
    QVERIFY(source.insertPane(pane.get(), nullptr, Qt::LeftEdge));
    QCOMPARE(source.root(), pane.release());
    QCOMPARE(source.currentSession(), first);
    QCOMPARE(destination.sessions(), QList<TerminalSession *>({third, second}));
}

// Peer sessions share one layout row while retaining their own session identity.
void TerminalTabTest::peersSwitchInPlaceAcrossPanes()
{
    Sessions sessions;
    auto *main = sessions.create();
    auto *peer = sessions.create();
    peer->setParent(nullptr); // Production peers arrive unparented in their owning unique_ptr.
    auto *side = sessions.create();
    TerminalTab tab{main};
    QAbstractItemModelTester tester{&tab, QAbstractItemModelTester::FailureReportingMode::QtTest};
    QVERIFY(tab.addPeer(main, peer));
    QVERIFY(tab.splitPane(main, side, Qt::RightEdge));
    QCOMPARE(tab.sessions(), QList<TerminalSession *>({main, side}));
    QCOMPARE(tab.allSessions(), QList<TerminalSession *>({main, peer, side}));
    QCOMPARE(tab.paneForSession(main), tab.paneForSession(peer));

    tab.setCurrentSession(side);
    tab.setCurrentSession(peer);
    QCOMPARE(tab.currentSession(), peer);
    QCOMPARE(tab.sessionAt(0), peer);
    QCOMPARE(tab.paneForSession(peer)->activePeerIndex(), 1);
    QCOMPARE(tab.paneCount(), 2);
    QCOMPARE(tab.sessions(), QList<TerminalSession *>({peer, side}));

    tab.setCurrentSession(main);
    QCOMPARE(tab.currentSession(), main);
    QCOMPARE(tab.paneForSession(main)->activePeerIndex(), 0);
    QCOMPARE(tab.sessions(), QList<TerminalSession *>({main, side}));
}

// Detaching a peer makes a standalone pane and keeps the group's other peers.
void TerminalTabTest::takingPeerLeavesItsPaneAndSiblingsIntact()
{
    Sessions sessions;
    auto *main = sessions.create();
    auto *firstPeer = sessions.create();
    auto *secondPeer = sessions.create();
    firstPeer->setParent(nullptr);
    secondPeer->setParent(nullptr);
    TerminalTab tab{main};
    QVERIFY(tab.addPeer(main, firstPeer));
    QVERIFY(tab.addPeer(main, secondPeer));
    tab.setCurrentSession(firstPeer);

    std::unique_ptr<PaneNode> detached{tab.takePane(firstPeer)};
    QVERIFY(detached);
    QCOMPARE(detached->session(), firstPeer);
    QCOMPARE(detached->peerCount(), 1);
    QCOMPARE(tab.paneCount(), 1);
    QCOMPARE(tab.currentSession(), secondPeer);
    QCOMPARE(tab.sessions(), QList<TerminalSession *>({secondPeer}));
    QCOMPARE(tab.allSessions(), QList<TerminalSession *>({main, secondPeer}));
    QCOMPARE(tab.paneForSession(main), tab.paneForSession(secondPeer));
}

// Equalizing gives columns the same width and preserves their row divisions.
void TerminalTabTest::equalizingRespectsOrientation()
{
    Sessions sessions;
    auto *first = sessions.create();
    auto *second = sessions.create();
    TerminalTab tab{first};
    QVERIFY(tab.splitPane(first, second, Qt::RightEdge));
    auto *third = sessions.create();
    QVERIFY(tab.splitPane(second, third, Qt::RightEdge));
    auto *fourth = sessions.create();
    QVERIFY(tab.splitPane(second, fourth, Qt::BottomEdge));
    tab.equalize();

    const auto terminals = tab.sessions();

    for (auto *session : terminals) {
        QCOMPARE(tab.normalizedGeometry(tab.paneForSession(session)).width(), qreal(1) / 3);
    }

    QCOMPARE(tab.normalizedGeometry(tab.paneForSession(second)).height(), 0.5);
    QCOMPARE(tab.normalizedGeometry(tab.paneForSession(fourth)).height(), 0.5);
    QCOMPARE(tab.normalizedGeometry(tab.paneForSession(first)).height(), 1);
}

// Pane navigation and resizing follow the split layout.
void TerminalTabTest::navigationAndResizing()
{
    Sessions sessions;
    auto *left = sessions.create();
    auto *above = sessions.create();
    TerminalTab tab{left};
    QVERIFY(tab.splitPane(left, above, Qt::RightEdge));
    auto *below = sessions.create();
    QVERIFY(tab.splitPane(above, below, Qt::BottomEdge));
    tab.focusPane(Qt::TopEdge);
    QCOMPARE(tab.currentSession(), above);
    tab.focusPane(Qt::LeftEdge);
    QCOMPARE(tab.currentSession(), left);
    tab.focusPane(Qt::LeftEdge);
    QCOMPARE(tab.currentSession(), left);
    tab.cyclePane(true);
    QCOMPARE(tab.currentSession(), below);
    tab.cyclePane();
    QCOMPARE(tab.currentSession(), left);
    tab.setCurrentSession(below);
    tab.resizePane(Qt::TopEdge, 0.1);
    QCOMPARE(tab.paneForSession(below)->parentNode()->ratio(), 0.4);
    tab.resizePane(Qt::RightEdge, 0.1);
    QCOMPARE(tab.root()->ratio(), 0.6);
    tab.resizePane(Qt::RightEdge, -1);
    QCOMPARE(tab.root()->ratio(), 0.6);
}

// Tabs follow pane titles and status and retain their layout when maximized.
void TerminalTabTest::titlesStatusAndMaximization()
{
    Sessions sessions;
    auto *first = sessions.create();
    auto *second = sessions.create();
    first->setCustomTitle(QStringLiteral("First"));
    second->setCustomTitle(QStringLiteral("Second"));
    TerminalTab tab{first};
    QVERIFY(tab.splitPane(first, second, Qt::RightEdge));
    auto *root = tab.root();
    QCOMPARE(tab.title(), QStringLiteral("Second"));
    tab.setCustomTitle(QStringLiteral("Build"));
    tab.setCurrentSession(first);
    QCOMPARE(tab.title(), QStringLiteral("Build"));
    tab.setCustomTitle({});
    QCOMPARE(tab.title(), QStringLiteral("First"));
    second->setAttention(true);
    second->setUnreadOutput(true);
    QVERIFY(tab.attention());
    QVERIFY(tab.hasUnreadOutput());
    second->setAttention(false);
    second->setUnreadOutput(false);
    QVERIFY(!tab.attention());
    QVERIFY(!tab.hasUnreadOutput());
    tab.setMaximized(true);
    QVERIFY(tab.maximized());
    QCOMPARE(tab.root(), root);
    QCOMPARE(tab.paneCount(), 2);
    tab.setCurrentSession(second);
    QVERIFY(!tab.maximized());
    QCOMPARE(tab.root(), root);
}

void TerminalTabTest::pendingBellsFollowPanes()
{
    Sessions sessions;
    auto *first = sessions.create();
    auto *second = sessions.create();
    TerminalTab source{first};
    TerminalTab destination{sessions.create()};
    QVERIFY(source.splitPane(first, second, Qt::RightEdge));
    first->setAttention(true);
    QVERIFY(!source.bellPending());

    QSignalSpy changes(&source, &TerminalTab::attentionChanged);
    first->markBellPending();
    first->markBellPending();
    first->setAttention(true);
    QCOMPARE(changes.size(), 1);
    QVERIFY(source.bellPending());
    second->markBellPending();
    first->setAttention(false);
    QVERIFY(source.bellPending());

    auto *pane = source.takePane(second);
    QVERIFY(pane);
    QVERIFY(!source.bellPending());
    QVERIFY(destination.insertPane(pane, destination.currentSession(), Qt::RightEdge));
    QVERIFY(destination.bellPending());
    changes.clear();
    second->setAttention(false);
    QVERIFY(!destination.bellPending());
    QVERIFY(changes.isEmpty());
}

int main(int argc, char **argv)
{
    QTemporaryDir configuration{QDir{QDir::tempPath()}.canonicalPath() + QStringLiteral("/terminaltabtest-XXXXXX")};

    if (!configuration.isValid()) {
        return 1;
    }

    qputenv("XDG_CONFIG_HOME", QFile::encodeName(configuration.path()));
    qputenv("XDG_DATA_HOME", QFile::encodeName(configuration.filePath(QStringLiteral("data"))));
    QGuiApplication application{argc, argv};
    KLocalizedString::setApplicationDomain("kwi");
    TerminalTabTest test;

    return QTest::qExec(&test, argc, argv);
}

#include "terminaltabtest.moc"
