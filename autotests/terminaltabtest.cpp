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
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QObject>
#include <QPersistentModelIndex>
#include <QPointer>
#include <QRectF>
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
    void equalizingRespectsOrientation();
    void arrangementLayoutsPreserveRunningSessions();
    void arrangementGridBalancesRaggedRows();
    void paneLayoutUndoRedoTracksReversibleEdits();
    void paneLayoutTemplatesRestoreLivePaneTree();
    void stackedPaneLayoutsKeepLiveSessionsAndRestoreThroughUndo();
    void floatingPaneStacksMoveAndRestoreIndependently();
    void floatingPanesKeepOneTiledSlotAfterPaneTransfer();
    void navigationAndResizing();
    void titlesStatusAndMaximization();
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

// Applying a live arrangement changes only the split tree around existing sessions.
void TerminalTabTest::arrangementLayoutsPreserveRunningSessions()
{
    Sessions sessions;
    auto *first = sessions.create();
    auto *second = sessions.create();
    auto *third = sessions.create();
    auto *fourth = sessions.create();
    TerminalTab tab{first};
    QAbstractItemModelTester tester{&tab, QAbstractItemModelTester::FailureReportingMode::QtTest};
    QVERIFY(tab.splitPane(first, second, Qt::RightEdge));
    QVERIFY(tab.splitPane(second, third, Qt::BottomEdge));
    QVERIFY(tab.splitPane(third, fourth, Qt::RightEdge));
    tab.setCurrentSession(fourth);
    const QList<TerminalSession *> originalSessions{first, second, third, fourth};
    const QList<PaneNode *> originalPanes{tab.paneForSession(first), tab.paneForSession(second), tab.paneForSession(third), tab.paneForSession(fourth)};

    QVERIFY(!tab.arrangePanes(QStringLiteral("unknown")));
    QCOMPARE(tab.currentSession(), fourth);
    QVERIFY(tab.arrangePanes(QStringLiteral("columns")));
    QCOMPARE(tab.root()->orientation(), Qt::Horizontal);
    QCOMPARE(tab.currentSession(), fourth);
    QCOMPARE(tab.sessions(), originalSessions);
    for (int index = 0; index < originalSessions.size(); ++index) {
        auto *session = originalSessions.at(index);
        QCOMPARE(tab.paneForSession(session), originalPanes.at(index));
        QCOMPARE(tab.normalizedGeometry(tab.paneForSession(session)).height(), 1.0);
        QCOMPARE(tab.normalizedGeometry(tab.paneForSession(session)).width(), 0.25);
    }

    QVERIFY(tab.arrangePanes(QStringLiteral("rows")));
    QCOMPARE(tab.root()->orientation(), Qt::Vertical);
    for (auto *session : originalSessions) {
        QCOMPARE(tab.normalizedGeometry(tab.paneForSession(session)).height(), 0.25);
        QCOMPARE(tab.normalizedGeometry(tab.paneForSession(session)).width(), 1.0);
    }

    tab.setMaximized(true);
    QVERIFY(tab.arrangePanes(QStringLiteral("grid")));
    QVERIFY(!tab.maximized());
    QCOMPARE(tab.root()->orientation(), Qt::Vertical);
    QCOMPARE(tab.root()->ratio(), 0.5);
    for (auto *session : originalSessions) {
        QCOMPARE(tab.normalizedGeometry(tab.paneForSession(session)).size(), QSizeF(0.5, 0.5));
    }

    QVERIFY(tab.arrangePanes(QStringLiteral("main-left")));
    QCOMPARE(tab.root()->orientation(), Qt::Horizontal);
    QCOMPARE(tab.root()->ratio(), 0.6);
    QCOMPARE(tab.normalizedGeometry(tab.paneForSession(fourth)), QRectF(0, 0, 0.6, 1));
    QCOMPARE(tab.currentSession(), fourth);
    QVERIFY(tab.arrangePanes(QStringLiteral("main-top")));
    QCOMPARE(tab.root()->orientation(), Qt::Vertical);
    QCOMPARE(tab.root()->ratio(), 0.6);
    QCOMPARE(tab.normalizedGeometry(tab.paneForSession(fourth)), QRectF(0, 0, 1, 0.6));
    QCOMPARE(tab.currentSession(), fourth);
    const auto arrangedSessions = tab.sessions();
    QCOMPARE(arrangedSessions.size(), originalSessions.size());
    for (auto *session : originalSessions) {
        QVERIFY(arrangedSessions.contains(session));
    }
}

// A ragged grid gives each live pane the same share of available area.
void TerminalTabTest::arrangementGridBalancesRaggedRows()
{
    Sessions factory;
    QList<TerminalSession *> panes;
    for (int index = 0; index < 5; ++index) {
        panes.append(factory.create());
    }

    TerminalTab tab{panes.first()};
    QAbstractItemModelTester tester{&tab, QAbstractItemModelTester::FailureReportingMode::QtTest};
    for (qsizetype index = 1; index < panes.size(); ++index) {
        QVERIFY(tab.splitPane(panes.at(index - 1), panes.at(index), Qt::RightEdge));
    }

    QList<PaneNode *> originalNodes;
    for (auto *session : panes) {
        originalNodes.append(tab.paneForSession(session));
    }
    QVERIFY(tab.arrangePanes(QStringLiteral("grid")));
    QCOMPARE(tab.root()->orientation(), Qt::Vertical);
    QCOMPARE(tab.root()->ratio(), 0.6);
    QCOMPARE(tab.sessions().size(), panes.size());
    for (qsizetype index = 0; index < panes.size(); ++index) {
        const auto geometry = tab.normalizedGeometry(tab.paneForSession(panes.at(index)));
        QCOMPARE(tab.paneForSession(panes.at(index)), originalNodes.at(index));
        QVERIFY(qAbs(geometry.width() * geometry.height() - 0.2) < 0.00001);
    }
}

// Undo and redo restore ratios and topology without replacing a running pane.
void TerminalTabTest::paneLayoutUndoRedoTracksReversibleEdits()
{
    Sessions factory;
    auto *first = factory.create();
    auto *second = factory.create();
    auto *third = factory.create();
    TerminalTab tab{first};
    QAbstractItemModelTester tester{&tab, QAbstractItemModelTester::FailureReportingMode::QtTest};
    QVERIFY(tab.splitPane(first, second, Qt::RightEdge));
    QVERIFY(tab.splitPane(second, third, Qt::BottomEdge));
    tab.root()->setRatio(0.7);
    tab.setCurrentSession(third);
    const QList<TerminalSession *> originalSessions{first, second, third};
    const QList<PaneNode *> originalPanes{tab.paneForSession(first), tab.paneForSession(second), tab.paneForSession(third)};

    QVERIFY(tab.arrangePanes(QStringLiteral("columns")));
    QVERIFY(tab.canUndoPaneLayout());
    QVERIFY(!tab.canRedoPaneLayout());
    QVERIFY(tab.undoPaneLayout());
    QCOMPARE(tab.root()->ratio(), 0.7);
    QCOMPARE(tab.root()->orientation(), Qt::Horizontal);
    QCOMPARE(tab.paneForSession(second)->parentNode()->orientation(), Qt::Vertical);
    QCOMPARE(tab.currentSession(), third);
    QVERIFY(tab.canRedoPaneLayout());
    for (int index = 0; index < originalSessions.size(); ++index) {
        QCOMPARE(tab.paneForSession(originalSessions.at(index)), originalPanes.at(index));
    }

    QVERIFY(tab.redoPaneLayout());
    QCOMPARE(tab.root()->ratio(), qreal(1.0 / 3));
    QCOMPARE(tab.currentSession(), third);
    QVERIFY(!tab.canRedoPaneLayout());

    tab.resizePane(Qt::RightEdge, 0.05);
    QCOMPARE(tab.paneForSession(third)->parentNode()->ratio(), 0.55);
    QVERIFY(tab.undoPaneLayout());
    QCOMPARE(tab.paneForSession(third)->parentNode()->ratio(), 0.5);
    QVERIFY(tab.redoPaneLayout());
    QCOMPARE(tab.paneForSession(third)->parentNode()->ratio(), 0.55);

    tab.equalize();
    QCOMPARE(tab.paneForSession(third)->parentNode()->ratio(), 0.5);
    QVERIFY(tab.undoPaneLayout());
    QCOMPARE(tab.paneForSession(third)->parentNode()->ratio(), 0.55);

    const qreal beforeDrag{tab.root()->ratio()};
    tab.beginPaneLayoutEdit();
    tab.root()->setRatio(0.55);
    tab.root()->setRatio(0.6);
    tab.endPaneLayoutEdit();
    QCOMPARE(tab.root()->ratio(), 0.6);
    QVERIFY(tab.undoPaneLayout());
    QCOMPARE(tab.root()->ratio(), beforeDrag);
    QVERIFY(tab.redoPaneLayout());
    QCOMPARE(tab.root()->ratio(), 0.6);

    QVERIFY(tab.movePane(first, third, Qt::BottomEdge));
    QVERIFY(tab.undoPaneLayout());
    QCOMPARE(tab.root()->ratio(), 0.6);
    QCOMPARE(tab.sessions().size(), originalSessions.size());
    for (auto *session : originalSessions) {
        QVERIFY(tab.sessions().contains(session));
    }

    auto *fourth = factory.create();
    QVERIFY(tab.splitPane(third, fourth, Qt::RightEdge));
    QVERIFY(!tab.canUndoPaneLayout());
    QVERIFY(!tab.canRedoPaneLayout());
    QVERIFY(!tab.undoPaneLayout());
}

// Saved layout templates restore the split tree onto the current live panes.
void TerminalTabTest::paneLayoutTemplatesRestoreLivePaneTree()
{
    Sessions factory;
    auto *first = factory.create();
    auto *second = factory.create();
    auto *third = factory.create();
    TerminalTab tab{first};
    QAbstractItemModelTester tester{&tab, QAbstractItemModelTester::FailureReportingMode::QtTest};
    QVERIFY(tab.splitPane(first, second, Qt::RightEdge));
    QVERIFY(tab.splitPane(second, third, Qt::BottomEdge));
    tab.root()->setRatio(0.7);
    tab.paneForSession(second)->parentNode()->setRatio(0.35);
    tab.setCurrentSession(third);
    tab.setStacked(true);
    QVERIFY(tab.setPaneFloating(first, true));
    QVERIFY(tab.setPaneFloating(second, true));
    QVERIFY(!tab.setPaneFloating(third, true));
    QVERIFY(tab.setFloatingPaneGeometry(second, QRectF{0.2, 0.15, 0.55, 0.6}));
    QVERIFY(tab.setFloatingPanePinned(second, true));
    QVERIFY(tab.moveFloatingPane(second, Qt::RightEdge));
    QVERIFY(tab.resizeFloatingPane(second, Qt::BottomEdge));
    QVERIFY(tab.canUndoPaneLayout());
    QVERIFY(tab.undoPaneLayout());
    QCOMPARE(tab.floatingPaneGeometry(second), QRectF(0.25, 0.15, 0.55, 0.6));
    QVERIFY(tab.redoPaneLayout());
    tab.setCurrentSession(third);
    tab.setFloatingPanesVisible(false);
    QVERIFY(!tab.floatingPanesVisible());
    tab.setCurrentSession(first);
    QVERIFY(tab.floatingPanesVisible());
    tab.setCurrentSession(third);
    tab.setFloatingPanesVisible(false);

    const auto saved = tab.paneLayoutTemplate();
    QVERIFY(!saved.isEmpty());
    QCOMPARE(QJsonDocument::fromJson(saved.toUtf8()).object().value(QStringLiteral("floatingPanes")).toArray().size(), 2);
    const QList<TerminalSession *> sessions{first, second, third};
    const QList<PaneNode *> panes{tab.paneForSession(first), tab.paneForSession(second), tab.paneForSession(third)};

    QVERIFY(tab.arrangePanes(QStringLiteral("grid")));
    QVERIFY(tab.root()->ratio() != 0.7);
    tab.setMaximized(true);
    QVERIFY(tab.applyPaneLayoutTemplate(saved));
    QVERIFY(!tab.maximized());
    QVERIFY(tab.stacked());
    QVERIFY(tab.isPaneFloating(second));
    QVERIFY(tab.floatingPanePinned(second));
    QVERIFY(!tab.floatingPanesVisible());
    QCOMPARE(tab.floatingPaneGeometry(second), QRectF(0.25, 0.15, 0.55, 0.65));
    QCOMPARE(tab.paneLayoutTemplate(), saved);
    QCOMPARE(tab.root()->ratio(), 0.7);
    QCOMPARE(tab.paneForSession(second)->parentNode()->ratio(), 0.35);
    QCOMPARE(tab.currentSession(), third);
    QVERIFY(tab.canUndoPaneLayout());
    auto malformedFloating = QJsonDocument::fromJson(saved.toUtf8()).object();
    auto floatingEntries = malformedFloating.value(QStringLiteral("floatingPanes")).toArray();
    auto floatingEntry = floatingEntries.first().toObject();
    floatingEntry.insert(QStringLiteral("x"), 0.8);
    floatingEntries[0] = floatingEntry;
    malformedFloating.insert(QStringLiteral("floatingPanes"), floatingEntries);
    QVERIFY(!tab.applyPaneLayoutTemplate(QString::fromUtf8(QJsonDocument(malformedFloating).toJson(QJsonDocument::Compact))));
    QVERIFY(tab.isPaneFloating(second));
    for (int index = 0; index < sessions.size(); ++index) {
        QCOMPARE(tab.sessionAt(index), sessions.at(index));
        QCOMPARE(tab.paneForSession(sessions.at(index)), panes.at(index));
    }

    QVERIFY(tab.undoPaneLayout());
    QVERIFY(!tab.stacked());
    QCOMPARE(tab.root()->ratio(), qreal(2.0 / 3.0));
    QVERIFY(tab.redoPaneLayout());
    QVERIFY(tab.stacked());
    QVERIFY(tab.isPaneFloating(second));
    QCOMPARE(tab.root()->ratio(), 0.7);
    QCOMPARE(tab.paneLayoutTemplate(), saved);

    auto *fourth = factory.create();
    QVERIFY(tab.splitPane(third, fourth, Qt::RightEdge));
    QVERIFY(!tab.applyPaneLayoutTemplate(saved));
    QVERIFY(!tab.applyPaneLayoutTemplate(QStringLiteral("not-json")));
}

void TerminalTabTest::stackedPaneLayoutsKeepLiveSessionsAndRestoreThroughUndo()
{
    Sessions factory;
    auto *first = factory.create();
    auto *second = factory.create();
    auto *third = factory.create();
    TerminalTab tab{first};
    QVERIFY(tab.splitPane(first, second, Qt::RightEdge));
    QVERIFY(tab.splitPane(second, third, Qt::BottomEdge));
    auto *tree = tab.root();
    const auto panes = tab.sessions();

    tab.setStacked(true);
    tab.setCurrentSession(first);
    QVERIFY(tab.stacked());
    QCOMPARE(tab.root(), tree);
    QCOMPARE(tab.sessions(), panes);
    QVERIFY(tab.canUndoPaneLayout());

    tab.focusPane(Qt::RightEdge);
    QCOMPARE(tab.currentSession(), second);
    tab.focusPane(Qt::LeftEdge);
    QCOMPARE(tab.currentSession(), first);

    QVERIFY(tab.undoPaneLayout());
    QVERIFY(!tab.stacked());
    QVERIFY(tab.redoPaneLayout());
    QVERIFY(tab.stacked());

    const auto saved = tab.paneLayoutTemplate();
    const auto savedDocument = QJsonDocument::fromJson(saved.toUtf8());
    QCOMPARE(savedDocument.object().value(QStringLiteral("version")).toInt(), 4);
    QVERIFY(savedDocument.object().value(QStringLiteral("stacked")).toBool());

    tab.setStacked(false);
    QVERIFY(tab.applyPaneLayoutTemplate(saved));
    QVERIFY(tab.stacked());
    QCOMPARE(tab.sessions(), panes);
}

void TerminalTabTest::floatingPaneStacksMoveAndRestoreIndependently()
{
    Sessions factory;
    auto *first = factory.create();
    auto *second = factory.create();
    auto *third = factory.create();
    auto *fourth = factory.create();
    auto *fifth = factory.create();
    TerminalTab tab{first};
    QVERIFY(tab.splitPane(first, second, Qt::RightEdge));
    QVERIFY(tab.splitPane(second, third, Qt::BottomEdge));
    QVERIFY(tab.splitPane(third, fourth, Qt::LeftEdge));
    QVERIFY(tab.splitPane(fourth, fifth, Qt::TopEdge));
    QVERIFY(tab.setPaneFloating(first, true));
    QVERIFY(tab.setPaneFloating(second, true));
    QVERIFY(tab.setPaneFloating(third, true));
    QVERIFY(tab.setPaneFloating(fourth, true));

    QVERIFY(tab.setFloatingPaneGeometry(first, QRectF{0.08, 0.12, 0.55, 0.6}));
    QVERIFY(tab.setFloatingPaneGeometry(third, QRectF{0.38, 0.2, 0.5, 0.55}));
    QVERIFY(tab.stackFloatingPane(first, second));
    QVERIFY(tab.stackFloatingPane(third, fourth));
    const auto firstStack = tab.floatingPaneStackId(first);
    const auto secondStack = tab.floatingPaneStackId(third);
    QVERIFY(!firstStack.isEmpty());
    QVERIFY(!secondStack.isEmpty());
    QVERIFY(firstStack != secondStack);
    QCOMPARE(tab.floatingPaneStackId(second), firstStack);
    QCOMPARE(tab.floatingPaneStackId(fourth), secondStack);
    QCOMPARE(tab.floatingPaneGeometry(first), tab.floatingPaneGeometry(second));
    QCOMPARE(tab.floatingPaneGeometry(third), tab.floatingPaneGeometry(fourth));

    QVERIFY(tab.moveFloatingPane(first, Qt::RightEdge, 0.1));
    QCOMPARE(tab.floatingPaneGeometry(first), tab.floatingPaneGeometry(second));
    QVERIFY(qAbs(tab.floatingPaneGeometry(first).x() - 0.18) < 1e-9);
    QCOMPARE(tab.floatingPaneGeometry(third), QRectF(0.38, 0.2, 0.5, 0.55));
    QVERIFY(tab.resizeFloatingPane(first, Qt::BottomEdge, 0.05));
    QCOMPARE(tab.floatingPaneGeometry(first), tab.floatingPaneGeometry(second));
    QVERIFY(qAbs(tab.floatingPaneGeometry(first).height() - 0.65) < 1e-9);

    const auto saved = tab.paneLayoutTemplate();
    QVERIFY(!saved.isEmpty());
    auto malformedStack = QJsonDocument::fromJson(saved.toUtf8()).object();
    auto malformedStackEntries = malformedStack.value(QStringLiteral("floatingPanes")).toArray();
    auto malformedStackMember = malformedStackEntries.last().toObject();
    malformedStackMember.insert(QStringLiteral("x"), 0.3);
    malformedStackEntries[malformedStackEntries.size() - 1] = malformedStackMember;
    malformedStack.insert(QStringLiteral("floatingPanes"), malformedStackEntries);
    QVERIFY(!tab.applyPaneLayoutTemplate(QString::fromUtf8(QJsonDocument(malformedStack).toJson(QJsonDocument::Compact))));
    QCOMPARE(tab.floatingPaneStackId(first), firstStack);
    QVERIFY(tab.unstackFloatingPane(first));
    QVERIFY(!tab.isPaneInFloatingStack(first));
    QVERIFY(!tab.isPaneInFloatingStack(second));
    QVERIFY(tab.undoPaneLayout());
    QVERIFY(tab.isPaneInFloatingStack(first));
    QCOMPARE(tab.floatingPaneStackId(first), tab.floatingPaneStackId(second));
    QVERIFY(tab.redoPaneLayout());
    QVERIFY(!tab.isPaneInFloatingStack(first));
    QVERIFY(tab.applyPaneLayoutTemplate(saved));
    QCOMPARE(tab.floatingPaneStackId(first), firstStack);
    QCOMPARE(tab.floatingPaneStackId(second), firstStack);
    QCOMPARE(tab.floatingPaneStackId(third), secondStack);
    QCOMPARE(tab.floatingPaneStackId(fourth), secondStack);

    QVERIFY(tab.stackFloatingPane(first, third));
    QCOMPARE(tab.floatingPaneStackId(first), tab.floatingPaneStackId(second));
    QCOMPARE(tab.floatingPaneStackId(first), tab.floatingPaneStackId(third));
    QCOMPARE(tab.floatingPaneStackId(first), tab.floatingPaneStackId(fourth));
    QVERIFY(tab.unstackFloatingPane(second));
    QVERIFY(tab.isPaneInFloatingStack(first));
    QVERIFY(!tab.isPaneInFloatingStack(second));
    QCOMPARE(tab.floatingPaneStackId(third), tab.floatingPaneStackId(fourth));
}

void TerminalTabTest::floatingPanesKeepOneTiledSlotAfterPaneTransfer()
{
    Sessions factory;
    auto *first = factory.create();
    auto *second = factory.create();
    auto *third = factory.create();
    TerminalTab tab{first};
    QVERIFY(tab.splitPane(first, second, Qt::RightEdge));
    QVERIFY(tab.splitPane(second, third, Qt::BottomEdge));
    QVERIFY(tab.setPaneFloating(first, true));
    QVERIFY(tab.setPaneFloating(second, true));
    QCOMPARE(tab.floatingPaneCount(), 2);
    QVERIFY(tab.setPaneFloating(second, true));

    std::unique_ptr<PaneNode> removed{tab.takePane(third)};
    QVERIFY(removed);
    QCOMPARE(tab.paneCount(), 2);
    QCOMPARE(tab.floatingPaneCount(), 1);
    QVERIFY(tab.isPaneFloating(first) != tab.isPaneFloating(second));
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
