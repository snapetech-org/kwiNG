// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "TerminalTab.h"
#include "PaneNode.h"
#include "TerminalSession.h"

#include <QPointF>

#include <cmath>
#include <functional>
#include <limits>
#include <utility>

namespace
{
using Kwi::PaneNode;
using Kwi::TerminalSession;

int leafCount(const PaneNode *node)
{
    if (!node) {
        return 0;
    }

    return node->session() ? 1 : leafCount(node->first()) + leafCount(node->second());
}

PaneNode *leafAt(PaneNode *node, int index)
{
    if (!node || index < 0) {
        return nullptr;
    }

    if (node->session()) {
        return index == 0 ? node : nullptr;
    }

    const int firstCount{leafCount(node->first())};

    return index < firstCount ? leafAt(node->first(), index) : leafAt(node->second(), index - firstCount);
}

bool anySession(const PaneNode *node, bool (TerminalSession::*predicate)() const)
{
    if (!node) {
        return false;
    }

    return node->session() ? (node->session()->*predicate)() : anySession(node->first(), predicate) || anySession(node->second(), predicate);
}

bool validEdge(Qt::Edge edge)
{
    return edge == Qt::LeftEdge || edge == Qt::RightEdge || edge == Qt::TopEdge || edge == Qt::BottomEdge;
}

bool before(Qt::Edge edge)
{
    return edge == Qt::LeftEdge || edge == Qt::TopEdge;
}

Qt::Orientation orientation(Qt::Edge edge)
{
    return edge == Qt::LeftEdge || edge == Qt::RightEdge ? Qt::Horizontal : Qt::Vertical;
}

int weight(const PaneNode *node, Qt::Orientation axis)
{
    if (node->session() || node->orientation() != axis) {
        return 1;
    }

    return weight(node->first(), axis) + weight(node->second(), axis);
}

void equalizeNode(PaneNode *node)
{
    if (!node || node->session()) {
        return;
    }

    const int firstWeight{weight(node->first(), node->orientation())};
    const int secondWeight{weight(node->second(), node->orientation())};
    node->setRatio(qreal(firstWeight) / (firstWeight + secondWeight));
    equalizeNode(node->first());
    equalizeNode(node->second());
}
}

namespace Kwi
{
TerminalTab::TerminalTab(TerminalSession *session, QObject *parent)
    : QAbstractListModel{parent}
{
    if (session) {
        m_root = new PaneNode(session);
        m_root->setParent(this);
        m_currentSession = session;
        connectSession(session);
    }
}

int TerminalTab::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : paneCount();
}

QVariant TerminalTab::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.column() != 0) {
        return {};
    }

    auto *pane = leafAt(m_root, index.row());

    if (!pane) {
        return {};
    }

    switch (role) {
    case PaneRole:
        return QVariant::fromValue(pane);
    case SessionRole:
        return QVariant::fromValue(pane->session());
    default:
        return {};
    }
}

QHash<int, QByteArray> TerminalTab::roleNames() const
{
    return {{PaneRole, "pane"}, {SessionRole, "session"}};
}

PaneNode *TerminalTab::root() const
{
    return m_root;
}

TerminalSession *TerminalTab::currentSession() const
{
    return m_currentSession;
}

void TerminalTab::setCurrentSession(TerminalSession *session)
{
    if (session == m_currentSession || (session && !paneForSession(session)) || (!session && m_root)) {
        return;
    }

    m_currentSession = session;
    setMaximized(false);

    Q_EMIT currentSessionChanged();
    Q_EMIT titleChanged();
}

int TerminalTab::paneCount() const
{
    return leafCount(m_root);
}

bool TerminalTab::maximized() const
{
    return m_maximized;
}

void TerminalTab::setMaximized(bool enabled)
{
    enabled = enabled && paneCount() > 1;

    if (m_maximized == enabled) {
        return;
    }

    m_maximized = enabled;

    Q_EMIT maximizedChanged();
}

QString TerminalTab::title() const
{
    return m_customTitle.isEmpty() && m_currentSession ? m_currentSession->title() : m_customTitle;
}

QString TerminalTab::customTitle() const
{
    return m_customTitle;
}

void TerminalTab::setCustomTitle(const QString &newTitle)
{
    QString cleaned{newTitle.simplified().left(128)};

    for (QChar &character : cleaned) {
        if (character.category() == QChar::Other_Control || character.isNonCharacter()) {
            character = QLatin1Char(' ');
        }
    }

    if (m_customTitle == cleaned) {
        return;
    }

    m_customTitle = cleaned;

    Q_EMIT titleChanged();
}

bool TerminalTab::attention() const
{
    return anySession(m_root, &TerminalSession::attention);
}

bool TerminalTab::hasUnreadOutput() const
{
    return anySession(m_root, &TerminalSession::hasUnreadOutput);
}

QList<TerminalSession *> TerminalTab::sessions() const
{
    return m_root ? m_root->sessions() : QList<TerminalSession *>{};
}

TerminalSession *TerminalTab::sessionAt(int index) const
{
    const auto *pane = leafAt(m_root, index);

    return pane ? pane->session() : nullptr;
}

PaneNode *TerminalTab::paneForSession(TerminalSession *session) const
{
    auto *pane = session ? qobject_cast<PaneNode *>(session->parent()) : nullptr;
    auto *ancestor = pane;

    while (ancestor && ancestor->parentNode()) {
        ancestor = ancestor->parentNode();
    }

    return ancestor == m_root ? pane : nullptr;
}

int TerminalTab::indexOf(TerminalSession *session) const
{
    const auto *pane = paneForSession(session);

    if (!pane) {
        return -1;
    }

    int index{0};

    while (const auto *parent = pane->parentNode()) {
        if (pane == parent->second()) {
            index += leafCount(parent->first());
        }

        pane = parent;
    }

    return index;
}

QRectF TerminalTab::normalizedGeometry(const PaneNode *pane) const
{
    if (!pane) {
        return {};
    }

    QRectF result{0, 0, 1, 1};
    const auto *node = pane;

    while (const auto *parent = node->parentNode()) {
        const qreal fraction{node == parent->first() ? parent->ratio() : 1 - parent->ratio()};

        if (parent->orientation() == Qt::Horizontal) {
            result.setRect(result.x() * fraction + (node == parent->first() ? 0 : parent->ratio()), result.y(), result.width() * fraction, result.height());
        } else {
            result.setRect(result.x(), result.y() * fraction + (node == parent->first() ? 0 : parent->ratio()), result.width(), result.height() * fraction);
        }

        node = parent;
    }

    return node == m_root ? result : QRectF{};
}

bool TerminalTab::splitPane(TerminalSession *target, TerminalSession *session, Qt::Edge edge)
{
    auto *targetPane = paneForSession(target);

    if (!session || qobject_cast<PaneNode *>(session->parent()) || !validEdge(edge) || ((m_root || target) && !targetPane)) {
        return false;
    }

    if (target) {
        session->setInitialTitle(target->title());
    }

    insertSubtree(new PaneNode(session), targetPane, edge);

    return true;
}

PaneNode *TerminalTab::takePane(TerminalSession *session)
{
    const int row{indexOf(session)};
    auto *pane = leafAt(m_root, row);

    if (!pane) {
        return nullptr;
    }

    beginRemoveRows({}, row, row);
    detachNode(pane);
    endRemoveRows();
    disconnect(session, nullptr, this, nullptr);

    if (m_currentSession == session) {
        setCurrentSession(sessionAt(qMin(row, paneCount() - 1)));
    }

    notifyContentsChanged();

    return pane;
}

PaneNode *TerminalTab::takeRoot()
{
    if (!m_root) {
        return nullptr;
    }

    const auto entries = sessions();
    beginRemoveRows({}, 0, paneCount() - 1);
    auto *subtree = std::exchange(m_root, nullptr);
    subtree->setParent(nullptr);
    endRemoveRows();

    for (const auto *session : entries) {
        disconnect(session, nullptr, this, nullptr);
    }

    setCurrentSession(nullptr);
    notifyContentsChanged();

    return subtree;
}

bool TerminalTab::insertPane(PaneNode *subtree, TerminalSession *target, Qt::Edge edge)
{
    auto *targetPane = paneForSession(target);

    if (!subtree || subtree->parent() || !validEdge(edge) || ((m_root || target) && !targetPane)) {
        return false;
    }

    insertSubtree(subtree, targetPane, edge);

    return true;
}

void TerminalTab::insertSubtree(PaneNode *subtree, PaneNode *target, Qt::Edge edge)
{
    const auto entries = subtree->sessions();
    const int row{target ? indexOf(target->session()) + (before(edge) ? 0 : 1) : 0};
    beginInsertRows({}, row, row + entries.size() - 1);

    if (target) {
        splitNode(target, subtree, edge);
    } else {
        m_root = subtree;
        subtree->setParent(this);
    }

    endInsertRows();

    for (auto *session : entries) {
        connectSession(session);
    }

    setCurrentSession(entries.first());
    notifyContentsChanged();
}

bool TerminalTab::movePane(TerminalSession *session, TerminalSession *target, Qt::Edge edge)
{
    auto *sourcePane = paneForSession(session);
    auto *targetPane = paneForSession(target);

    if (!sourcePane || !targetPane || sourcePane == targetPane || !validEdge(edge)) {
        return false;
    }

    const int sourceRow{indexOf(session)};
    const int insertionRow{indexOf(target) + (before(edge) ? 0 : 1)};
    const int destinationRow{insertionRow - (sourceRow < insertionRow ? 1 : 0)};
    const bool rowMoved{sourceRow != destinationRow};

    if (rowMoved) {
        beginMoveRows({}, sourceRow, sourceRow, {}, insertionRow);
    }

    detachNode(sourcePane);
    splitNode(targetPane, sourcePane, edge);

    if (rowMoved) {
        endMoveRows();
    }

    setMaximized(false);

    Q_EMIT rootChanged();

    return true;
}

void TerminalTab::focusPane(Qt::Edge edge)
{
    if (!validEdge(edge) || !m_currentSession) {
        return;
    }

    const QRectF current{normalizedGeometry(paneForSession(m_currentSession))};
    const bool horizontal{orientation(edge) == Qt::Horizontal};
    const qreal currentCenter{horizontal ? current.center().x() : current.center().y()};
    TerminalSession *nearest{nullptr};
    qreal nearestDistance{std::numeric_limits<qreal>::max()};
    const auto entries = sessions();

    for (auto *session : entries) {
        if (session == m_currentSession) {
            continue;
        }

        const QRectF candidate{normalizedGeometry(paneForSession(session))};
        const qreal candidateCenter{horizontal ? candidate.center().x() : candidate.center().y()};
        const bool overlaps{horizontal ? candidate.bottom() > current.top() && candidate.top() < current.bottom()
                                       : candidate.right() > current.left() && candidate.left() < current.right()};

        if (!overlaps || (before(edge) ? candidateCenter >= currentCenter : candidateCenter <= currentCenter)) {
            continue;
        }

        const QPointF delta{candidate.center() - current.center()};
        const qreal distance{delta.x() * delta.x() + delta.y() * delta.y()};

        if (distance < nearestDistance) {
            nearest = session;
            nearestDistance = distance;
        }
    }

    if (nearest) {
        setCurrentSession(nearest);
    }
}

void TerminalTab::cyclePane(bool backwards)
{
    const int count{paneCount()};

    if (count > 1) {
        setCurrentSession(sessionAt((indexOf(m_currentSession) + (backwards ? count - 1 : 1)) % count));
    }
}

void TerminalTab::resizePane(Qt::Edge edge, qreal amount)
{
    if (!validEdge(edge) || !std::isfinite(amount) || amount <= 0) {
        return;
    }

    auto *node = paneForSession(m_currentSession);

    while (node && node->parentNode()) {
        auto *parent = node->parentNode();

        if (parent->orientation() == orientation(edge)) {
            parent->setRatio(parent->ratio() + (before(edge) ? -amount : amount));
            setMaximized(false);

            return;
        }

        node = parent;
    }
}

void TerminalTab::equalize()
{
    equalizeNode(m_root);
}

bool TerminalTab::arrangePanes(const QString &layout)
{
    if (paneCount() < 2 || (layout != QLatin1String("columns") && layout != QLatin1String("rows")
                            && layout != QLatin1String("grid") && layout != QLatin1String("main-left")
                            && layout != QLatin1String("main-top"))) {
        return false;
    }

    QList<PaneNode *> panes;
    const auto currentSessions = sessions();
    panes.reserve(currentSessions.size());
    for (auto *session : currentSessions) {
        if (auto *pane = paneForSession(session)) {
            panes.append(pane);
        }
    }

    beginResetModel();
    PaneNode *newRoot = nullptr;
    if (layout == QLatin1String("columns")) {
        newRoot = makePaneChain(panes, Qt::Horizontal);
    } else if (layout == QLatin1String("rows")) {
        newRoot = makePaneChain(panes, Qt::Vertical);
    } else if (layout == QLatin1String("grid")) {
        newRoot = makePaneGrid(panes);
    } else {
        auto *mainPane = paneForSession(m_currentSession);
        panes.removeOne(mainPane);
        panes.prepend(mainPane);
        const Qt::Orientation mainAxis{layout == QLatin1String("main-left") ? Qt::Horizontal : Qt::Vertical};
        auto *supportingPanes = makePaneChain(panes, mainAxis == Qt::Horizontal ? Qt::Vertical : Qt::Horizontal, 1);
        newRoot = new PaneNode(mainAxis, panes.first(), supportingPanes);
        newRoot->setRatio(0.6);
    }

    if (!newRoot) {
        endResetModel();
        return false;
    }

    delete m_root;
    m_root = newRoot;
    m_root->setParent(this);
    setMaximized(false);
    endResetModel();
    Q_EMIT rootChanged();
    return true;
}

PaneNode *TerminalTab::makePaneChain(const QList<PaneNode *> &panes, Qt::Orientation axis, qsizetype first) const
{
    if (first >= panes.size()) {
        return nullptr;
    }
    const qsizetype count{panes.size() - first};
    if (count == 1) {
        return panes.at(first);
    }

    auto *second = makePaneChain(panes, axis, first + 1);
    auto *split = new PaneNode(axis, panes.at(first), second);
    split->setRatio(qreal(1.0) / qreal(count));
    return split;
}

PaneNode *TerminalTab::makePaneGrid(QList<PaneNode *> panes) const
{
    if (panes.size() < 2) {
        return panes.isEmpty() ? nullptr : panes.first();
    }

    const int columnCount{int(std::ceil(std::sqrt(double(panes.size()))))};
    QList<PaneNode *> rows;
    QList<int> rowWeights;
    while (!panes.isEmpty()) {
        QList<PaneNode *> row;
        for (int column = 0; column < columnCount && !panes.isEmpty(); ++column) {
            row.append(panes.takeFirst());
        }
        rowWeights.append(row.size());
        rows.append(makePaneChain(row, Qt::Horizontal));
    }

    std::function<PaneNode *(int, int)> buildRows = [&](int first, int end) -> PaneNode * {
        if (end - first == 1) {
            return rows.at(first);
        }
        int remainingWeight = 0;
        for (int index = first + 1; index < end; ++index) {
            remainingWeight += rowWeights.at(index);
        }
        auto *split = new PaneNode(Qt::Vertical, rows.at(first), buildRows(first + 1, end));
        split->setRatio(qreal(rowWeights.at(first)) / (rowWeights.at(first) + remainingWeight));
        return split;
    };

    return buildRows(0, rows.size());
}

void TerminalTab::connectSession(TerminalSession *session)
{
    connect(session, &TerminalSession::titleChanged, this, [this, session] {
        if (session == m_currentSession && m_customTitle.isEmpty()) {
            Q_EMIT titleChanged();
        }
    });
    connect(session, &TerminalSession::attentionChanged, this, &TerminalTab::attentionChanged);
    connect(session, &TerminalSession::unreadOutputChanged, this, &TerminalTab::unreadOutputChanged);
}

void TerminalTab::replaceNode(const PaneNode *node, PaneNode *replacement, PaneNode *parent)
{
    if (parent) {
        if (parent->m_first == node) {
            parent->m_first = replacement;
        } else {
            parent->m_second = replacement;
        }
    } else {
        m_root = replacement;
    }

    if (replacement) {
        replacement->setParent(parent ? static_cast<QObject *>(parent) : this);
    }

    if (parent) {
        Q_EMIT parent->childrenChanged();
    }
}

void TerminalTab::detachNode(PaneNode *node)
{
    auto *parent = node->parentNode();
    node->setParent(nullptr);

    if (parent) {
        auto *sibling = parent->first() == node ? parent->second() : parent->first();
        replaceNode(parent, sibling, parent->parentNode());
        delete parent;
    } else {
        m_root = nullptr;
    }
}

void TerminalTab::splitNode(PaneNode *target, PaneNode *subtree, Qt::Edge edge)
{
    auto *parent = target->parentNode();
    auto *branch = new PaneNode(orientation(edge), before(edge) ? subtree : target, before(edge) ? target : subtree);
    replaceNode(target, branch, parent);
}

void TerminalTab::notifyContentsChanged()
{
    setMaximized(false);

    Q_EMIT rootChanged();
    Q_EMIT paneCountChanged();
    Q_EMIT attentionChanged();
    Q_EMIT unreadOutputChanged();
}
}
