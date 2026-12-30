// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "TerminalTab.h"
#include "PaneNode.h"
#include "TerminalSession.h"

#include <QPointF>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QSet>
#include <QUuid>

#include <cmath>
#include <functional>
#include <limits>
#include <utility>

namespace
{
using Kwi::PaneNode;
using Kwi::TerminalSession;
constexpr qsizetype MaxPaneLayoutUndoSteps{64};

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

QJsonObject paneLayoutNodeDocument(const PaneNode *node)
{
    if (auto *session = node->session()) {
        return {{QStringLiteral("session"), session->id().toString(QUuid::WithoutBraces)}};
    }

    return {{QStringLiteral("orientation"), static_cast<int>(node->orientation())},
            {QStringLiteral("ratio"), node->ratio()},
            {QStringLiteral("first"), paneLayoutNodeDocument(node->first())},
            {QStringLiteral("second"), paneLayoutNodeDocument(node->second())}};
}

QJsonObject paneLayoutTemplateNodeDocument(const PaneNode *node, const QHash<const PaneNode *, int> &indices)
{
    if (node->session()) {
        return {{QStringLiteral("pane"), indices.value(node, -1)}};
    }

    return {{QStringLiteral("orientation"), static_cast<int>(node->orientation())},
            {QStringLiteral("ratio"), node->ratio()},
            {QStringLiteral("first"), paneLayoutTemplateNodeDocument(node->first(), indices)},
            {QStringLiteral("second"), paneLayoutTemplateNodeDocument(node->second(), indices)}};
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

    if (session && m_floatingPaneGeometry.contains(session) && !m_floatingPanesVisible
        && !m_pinnedFloatingPanes.contains(session)) {
        setFloatingPanesVisible(true);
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

void TerminalTab::setStacked(bool enabled)
{
    enabled = enabled && paneCount() > 1;
    if (m_stacked == enabled) {
        return;
    }

    const auto beforeLayout = paneLayoutSnapshot();
    m_stacked = enabled;
    Q_EMIT stackedChanged();
    recordPaneLayoutChange(beforeLayout);
}

bool TerminalTab::isPaneFloating(TerminalSession *session) const
{
    return session && paneForSession(session) && m_floatingPaneGeometry.contains(session);
}

QRectF TerminalTab::floatingPaneGeometry(TerminalSession *session) const
{
    return m_floatingPaneGeometry.value(session, QRectF{0.12, 0.12, 0.72, 0.68});
}

QString TerminalTab::floatingPaneStackId(TerminalSession *session) const
{
    const auto stack = m_floatingPaneStacks.value(session);
    return stack.isNull() ? QString{} : stack.toString(QUuid::WithoutBraces);
}

bool TerminalTab::isPaneInFloatingStack(TerminalSession *session) const
{
    return isPaneFloating(session) && !m_floatingPaneStacks.value(session).isNull();
}

void TerminalTab::removePaneFromFloatingStack(TerminalSession *session)
{
    const auto stack = m_floatingPaneStacks.take(session);
    if (stack.isNull()) return;
    TerminalSession *remainingMember = nullptr;
    int remainingCount = 0;
    for (auto *member : sessions()) {
        if (m_floatingPaneStacks.value(member) == stack) {
            remainingMember = member;
            ++remainingCount;
        }
    }
    if (remainingCount == 1) m_floatingPaneStacks.remove(remainingMember);
}

bool TerminalTab::setPaneFloating(TerminalSession *session, bool floating)
{
    if (!session || !paneForSession(session)) {
        return false;
    }
    if (isPaneFloating(session) == floating) {
        setCurrentSession(session);
        return true;
    }
    if (floating && (paneCount() < 2 || floatingPaneCount() >= paneCount() - 1)) {
        return false;
    }

    const auto beforeLayout = paneLayoutSnapshot();
    if (floating) {
        const int ordinal = m_floatingPaneGeometry.size();
        const qreal offset = 0.035 * (ordinal % 5);
        m_floatingPaneGeometry.insert(session, QRectF{0.12 + offset, 0.12 + offset, 0.72, 0.68});
        m_floatingPanesVisible = true;
        setCurrentSession(session);
        setMaximized(false);
    } else {
        removePaneFromFloatingStack(session);
        m_floatingPaneGeometry.remove(session);
        m_pinnedFloatingPanes.remove(session);
    }
    Q_EMIT floatingPanesChanged();
    recordPaneLayoutChange(beforeLayout);
    return true;
}

bool TerminalTab::stackFloatingPane(TerminalSession *session, TerminalSession *target)
{
    if (!isPaneFloating(session) || !isPaneFloating(target) || session == target) return false;
    const auto sessionStack = m_floatingPaneStacks.value(session);
    const auto targetStack = m_floatingPaneStacks.value(target);
    if (!sessionStack.isNull() && sessionStack == targetStack) return true;

    const auto beforeLayout = paneLayoutSnapshot();
    const auto stack = !sessionStack.isNull() ? sessionStack : !targetStack.isNull() ? targetStack : QUuid::createUuid();
    const auto geometry = floatingPaneGeometry(session);
    for (auto *member : sessions()) {
        const auto memberStack = m_floatingPaneStacks.value(member);
        if (member == session || member == target || (!sessionStack.isNull() && memberStack == sessionStack)
            || (!targetStack.isNull() && memberStack == targetStack)) {
            m_floatingPaneStacks.insert(member, stack);
            m_floatingPaneGeometry.insert(member, geometry);
        }
    }
    Q_EMIT floatingPanesChanged();
    recordPaneLayoutChange(beforeLayout);
    return true;
}

bool TerminalTab::unstackFloatingPane(TerminalSession *session)
{
    if (!isPaneInFloatingStack(session)) return false;
    const auto beforeLayout = paneLayoutSnapshot();
    removePaneFromFloatingStack(session);
    Q_EMIT floatingPanesChanged();
    recordPaneLayoutChange(beforeLayout);
    return true;
}

bool TerminalTab::setFloatingPaneGeometry(TerminalSession *session, const QRectF &geometry)
{
    if (!isPaneFloating(session) || !std::isfinite(geometry.x()) || !std::isfinite(geometry.y())
        || !std::isfinite(geometry.width()) || !std::isfinite(geometry.height())
        || geometry.width() < 0.2 || geometry.height() < 0.2 || geometry.width() > 0.95 || geometry.height() > 0.95) {
        return false;
    }
    QRectF bounded = geometry;
    bounded.setLeft(qBound(qreal{0}, bounded.left(), 1.0 - bounded.width()));
    bounded.setTop(qBound(qreal{0}, bounded.top(), 1.0 - bounded.height()));
    if (m_floatingPaneGeometry.value(session) == bounded) {
        return true;
    }
    const auto beforeLayout = m_pendingPaneLayoutEdit.isEmpty() ? paneLayoutSnapshot() : QByteArray{};
    const auto stack = m_floatingPaneStacks.value(session);
    if (stack.isNull()) {
        m_floatingPaneGeometry.insert(session, bounded);
    } else {
        for (auto *member : sessions()) {
            if (m_floatingPaneStacks.value(member) == stack) m_floatingPaneGeometry.insert(member, bounded);
        }
    }
    Q_EMIT floatingPanesChanged();
    if (!beforeLayout.isEmpty()) {
        recordPaneLayoutChange(beforeLayout);
    }
    return true;
}

bool TerminalTab::moveFloatingPane(TerminalSession *session, Qt::Edge edge, qreal amount)
{
    if (!isPaneFloating(session) || !validEdge(edge) || !std::isfinite(amount) || amount <= 0 || amount > 0.5) return false;
    const auto before = floatingPaneGeometry(session);
    auto geometry = before;
    if (edge == Qt::LeftEdge || edge == Qt::RightEdge) {
        geometry.moveLeft(qBound(qreal{0}, before.x() + (edge == Qt::LeftEdge ? -amount : amount), 1.0 - before.width()));
    } else {
        geometry.moveTop(qBound(qreal{0}, before.y() + (edge == Qt::TopEdge ? -amount : amount), 1.0 - before.height()));
    }
    if (geometry == before) return false;
    beginPaneLayoutEdit();
    const bool changed = setFloatingPaneGeometry(session, geometry);
    endPaneLayoutEdit();
    return changed && floatingPaneGeometry(session) != before;
}

bool TerminalTab::resizeFloatingPane(TerminalSession *session, Qt::Edge edge, qreal amount)
{
    if (!isPaneFloating(session) || !validEdge(edge) || !std::isfinite(amount) || amount <= 0 || amount > 0.5) return false;
    const auto before = floatingPaneGeometry(session);
    auto geometry = before;
    if (edge == Qt::LeftEdge) {
        if (before.width() - amount < 0.2) return false;
        geometry.setLeft(before.left() + amount);
    } else if (edge == Qt::RightEdge) {
        geometry.setWidth(qMin(1.0 - before.x(), before.width() + amount));
    } else if (edge == Qt::TopEdge) {
        if (before.height() - amount < 0.2) return false;
        geometry.setTop(before.top() + amount);
    } else {
        geometry.setHeight(qMin(1.0 - before.y(), before.height() + amount));
    }
    if (geometry == before) return false;
    beginPaneLayoutEdit();
    const bool changed = setFloatingPaneGeometry(session, geometry);
    endPaneLayoutEdit();
    return changed && floatingPaneGeometry(session) != before;
}

bool TerminalTab::floatingPanePinned(TerminalSession *session) const
{
    return isPaneFloating(session) && m_pinnedFloatingPanes.contains(session);
}

bool TerminalTab::setFloatingPanePinned(TerminalSession *session, bool pinned)
{
    if (!isPaneFloating(session) || m_pinnedFloatingPanes.contains(session) == pinned) {
        return false;
    }
    const auto beforeLayout = paneLayoutSnapshot();
    if (pinned) {
        m_pinnedFloatingPanes.insert(session);
    } else {
        m_pinnedFloatingPanes.remove(session);
    }
    Q_EMIT floatingPanesChanged();
    recordPaneLayoutChange(beforeLayout);
    return true;
}

void TerminalTab::setFloatingPanesVisible(bool visible)
{
    if (m_floatingPanesVisible == visible) {
        return;
    }
    m_floatingPanesVisible = visible;
    Q_EMIT floatingPanesChanged();
    if (!visible && isPaneFloating(m_currentSession) && !m_pinnedFloatingPanes.contains(m_currentSession)) {
        const auto currentSessions = sessions();
        const auto tiled = std::ranges::find_if(currentSessions, [this](TerminalSession *session) { return !isPaneFloating(session); });
        if (tiled != currentSessions.cend()) setCurrentSession(*tiled);
    }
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

    clearPaneLayoutHistory();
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

    clearPaneLayoutHistory();
    removePaneFromFloatingStack(session);
    m_floatingPaneGeometry.remove(session);
    m_pinnedFloatingPanes.remove(session);
    beginRemoveRows({}, row, row);
    detachNode(pane);
    endRemoveRows();
    disconnect(session, nullptr, this, nullptr);

    if (paneCount() > 0 && floatingPaneCount() >= paneCount()) {
        const auto unfloat = m_floatingPaneGeometry.begin();
        m_pinnedFloatingPanes.remove(unfloat.key());
        m_floatingPaneGeometry.erase(unfloat);
        Q_EMIT floatingPanesChanged();
    }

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

    clearPaneLayoutHistory();
    const auto entries = sessions();
    beginRemoveRows({}, 0, paneCount() - 1);
    auto *subtree = std::exchange(m_root, nullptr);
    subtree->setParent(nullptr);
    endRemoveRows();
    m_floatingPaneGeometry.clear();
    m_floatingPaneStacks.clear();
    m_pinnedFloatingPanes.clear();
    m_floatingPanesVisible = true;
    Q_EMIT floatingPanesChanged();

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

    clearPaneLayoutHistory();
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

    const auto beforeLayout = paneLayoutSnapshot();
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
    recordPaneLayoutChange(beforeLayout);

    return true;
}

void TerminalTab::focusPane(Qt::Edge edge)
{
    if (!validEdge(edge) || !m_currentSession) {
        return;
    }

    if (m_stacked) {
        cyclePane(before(edge));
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
            const auto beforeLayout = paneLayoutSnapshot();
            const qreal beforeRatio{parent->ratio()};
            parent->setRatio(parent->ratio() + (before(edge) ? -amount : amount));
            setMaximized(false);
            if (!qFuzzyCompare(beforeRatio, parent->ratio())) {
                recordPaneLayoutChange(beforeLayout);
            }

            return;
        }

        node = parent;
    }
}

void TerminalTab::equalize()
{
    const auto beforeLayout = paneLayoutSnapshot();
    equalizeNode(m_root);
    recordPaneLayoutChange(beforeLayout);
}

bool TerminalTab::arrangePanes(const QString &layout)
{
    if (paneCount() < 2 || (layout != QLatin1String("columns") && layout != QLatin1String("rows")
                            && layout != QLatin1String("grid") && layout != QLatin1String("main-left")
                            && layout != QLatin1String("main-top"))) {
        return false;
    }

    const auto beforeLayout = paneLayoutSnapshot();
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
    if (m_stacked) {
        m_stacked = false;
        Q_EMIT stackedChanged();
    }
    endResetModel();
    Q_EMIT rootChanged();
    recordPaneLayoutChange(beforeLayout);
    return true;
}

QString TerminalTab::paneLayoutTemplate() const
{
    if (paneCount() < 2 || paneCount() > 256) {
        return {};
    }

    QHash<const PaneNode *, int> indices;
    const auto currentSessions = sessions();
    for (qsizetype index = 0; index < currentSessions.size(); ++index) {
        if (auto *pane = paneForSession(currentSessions.at(index))) {
            indices.insert(pane, static_cast<int>(index));
        }
    }
    if (indices.size() != paneCount()) {
        return {};
    }

    QJsonArray floatingPanes;
    for (auto *session : currentSessions) {
        if (!m_floatingPaneGeometry.contains(session)) {
            continue;
        }
        const auto geometry = m_floatingPaneGeometry.value(session);
        floatingPanes.append(QJsonObject{{QStringLiteral("pane"), indices.value(paneForSession(session), -1)},
            {QStringLiteral("x"), geometry.x()}, {QStringLiteral("y"), geometry.y()},
            {QStringLiteral("width"), geometry.width()}, {QStringLiteral("height"), geometry.height()},
            {QStringLiteral("pinned"), m_pinnedFloatingPanes.contains(session)},
            {QStringLiteral("stack"), floatingPaneStackId(session)}});
    }

    return QString::fromUtf8(QJsonDocument(QJsonObject{
        {QStringLiteral("version"), 4},
        {QStringLiteral("paneCount"), paneCount()},
        {QStringLiteral("stacked"), m_stacked},
        {QStringLiteral("floatingPanesVisible"), m_floatingPanesVisible},
        {QStringLiteral("floatingPanes"), floatingPanes},
        {QStringLiteral("root"), paneLayoutTemplateNodeDocument(m_root, indices)},
    }).toJson(QJsonDocument::Compact));
}

bool TerminalTab::applyPaneLayoutTemplate(const QString &layout)
{
    if (paneCount() < 2 || paneCount() > 256 || layout.isEmpty() || layout.size() > 64 * 1024) {
        return false;
    }

    QJsonParseError error;
    const auto document = QJsonDocument::fromJson(layout.toUtf8(), &error);
    if (error.error != QJsonParseError::NoError || !document.isObject()) {
        return false;
    }
    const auto templateObject = document.object();
    const int version = templateObject.value(QStringLiteral("version")).toInt(-1);
    if ((version < 1 || version > 4) || (version >= 2 && !templateObject.value(QStringLiteral("stacked")).isBool())
        || (version >= 3 && (!templateObject.value(QStringLiteral("floatingPanesVisible")).isBool()
            || !templateObject.value(QStringLiteral("floatingPanes")).isArray()))
        || templateObject.value(QStringLiteral("paneCount")).toInt(-1) != paneCount()) {
        return false;
    }
    const auto rootValue = templateObject.value(QStringLiteral("root"));
    if (!rootValue.isObject()) {
        return false;
    }

    QList<PaneNode *> leaves;
    leaves.reserve(paneCount());
    for (auto *session : sessions()) {
        auto *pane = paneForSession(session);
        if (!pane) {
            return false;
        }
        leaves.append(pane);
    }

    QSet<int> visited;
    qsizetype visitedNodes = 0;
    const qsizetype maxNodes{paneCount() * 2 - 1};
    std::function<bool(const QJsonValue &, qsizetype)> validNode = [&](const QJsonValue &value, qsizetype depth) {
        if (!value.isObject() || depth > paneCount() || ++visitedNodes > maxNodes) {
            return false;
        }
        const auto object = value.toObject();
        if (object.contains(QStringLiteral("pane"))) {
            const auto paneValue = object.value(QStringLiteral("pane"));
            if (!paneValue.isDouble()) {
                return false;
            }
            const double paneIndex = paneValue.toDouble();
            if (!std::isfinite(paneIndex) || std::floor(paneIndex) != paneIndex || paneIndex < 0 || paneIndex >= paneCount()) {
                return false;
            }
            const int index = static_cast<int>(paneIndex);
            if (visited.contains(index)) {
                return false;
            }
            visited.insert(index);
            return true;
        }

        const int axis{object.value(QStringLiteral("orientation")).toInt(-1)};
        const double ratio{object.value(QStringLiteral("ratio")).toDouble(std::numeric_limits<double>::quiet_NaN())};
        const auto first = object.value(QStringLiteral("first"));
        const auto second = object.value(QStringLiteral("second"));
        return (axis == static_cast<int>(Qt::Horizontal) || axis == static_cast<int>(Qt::Vertical)) && std::isfinite(ratio) && ratio > 0 && ratio < 1
            && first.isObject() && second.isObject() && validNode(first, depth + 1) && validNode(second, depth + 1);
    };

    if (!validNode(rootValue, 0) || visited.size() != paneCount()) {
        return false;
    }

    QHash<TerminalSession *, QRectF> floatingGeometry;
    QHash<TerminalSession *, QUuid> floatingStacks;
    QHash<QString, int> stackMemberCounts;
    QHash<QString, QRectF> stackGeometry;
    QSet<TerminalSession *> pinnedFloatingPanes;
    if (version >= 3) {
        QSet<int> floatingIndices;
        const auto floatingEntries = templateObject.value(QStringLiteral("floatingPanes")).toArray();
        for (const auto &value : floatingEntries) {
            const auto entry = value.toObject();
            const auto paneValue = entry.value(QStringLiteral("pane"));
            const double paneIndexValue = paneValue.toDouble(std::numeric_limits<double>::quiet_NaN());
            const double x = entry.value(QStringLiteral("x")).toDouble(std::numeric_limits<double>::quiet_NaN());
            const double y = entry.value(QStringLiteral("y")).toDouble(std::numeric_limits<double>::quiet_NaN());
            const double width = entry.value(QStringLiteral("width")).toDouble(std::numeric_limits<double>::quiet_NaN());
            const double height = entry.value(QStringLiteral("height")).toDouble(std::numeric_limits<double>::quiet_NaN());
            const auto stackString = entry.value(QStringLiteral("stack")).toString();
            const QUuid stackId{stackString};
            if (!paneValue.isDouble() || !std::isfinite(paneIndexValue) || std::floor(paneIndexValue) != paneIndexValue
                || paneIndexValue < 0 || paneIndexValue >= paneCount() || floatingIndices.contains(static_cast<int>(paneIndexValue))
                || !entry.value(QStringLiteral("pinned")).isBool() || !std::isfinite(x) || !std::isfinite(y)
                || !std::isfinite(width) || !std::isfinite(height) || width < 0.2 || height < 0.2
                || x < 0 || y < 0 || x + width > 1 || y + height > 1
                || (version >= 4 && !entry.value(QStringLiteral("stack")).isString())
                || (!stackString.isEmpty() && stackId.isNull())
                || (!stackString.isEmpty() && stackGeometry.contains(stackString)
                    && stackGeometry.value(stackString) != QRectF{x, y, width, height})) {
                return false;
            }
            const int index = static_cast<int>(paneIndexValue);
            auto *session = leaves.at(index)->session();
            floatingIndices.insert(index);
            floatingGeometry.insert(session, QRectF{x, y, width, height});
            if (!stackId.isNull()) {
                floatingStacks.insert(session, stackId);
                ++stackMemberCounts[stackString];
                stackGeometry.insert(stackString, QRectF{x, y, width, height});
            }
            if (entry.value(QStringLiteral("pinned")).toBool()) pinnedFloatingPanes.insert(session);
        }
        if (floatingIndices.size() >= paneCount()
            || std::ranges::any_of(stackMemberCounts, [](int count) { return count < 2; })) return false;
    }

    std::function<PaneNode *(const QJsonObject &)> restoreNode = [&](const QJsonObject &object) -> PaneNode * {
        if (object.contains(QStringLiteral("pane"))) {
            return leaves.at(object.value(QStringLiteral("pane")).toInt());
        }
        auto *first = restoreNode(object.value(QStringLiteral("first")).toObject());
        auto *second = restoreNode(object.value(QStringLiteral("second")).toObject());
        auto *node = new PaneNode(static_cast<Qt::Orientation>(object.value(QStringLiteral("orientation")).toInt()), first, second);
        node->setRatio(object.value(QStringLiteral("ratio")).toDouble());
        return node;
    };

    const auto beforeLayout = paneLayoutSnapshot();
    beginResetModel();
    auto *newRoot = restoreNode(rootValue.toObject());
    delete std::exchange(m_root, nullptr);
    m_root = newRoot;
    m_root->setParent(this);
    setMaximized(false);
    const bool stacked = version >= 2 && templateObject.value(QStringLiteral("stacked")).toBool();
    if (m_stacked != stacked) {
        m_stacked = stacked;
        Q_EMIT stackedChanged();
    }
    m_floatingPaneGeometry = std::move(floatingGeometry);
    m_floatingPaneStacks = std::move(floatingStacks);
    m_pinnedFloatingPanes = std::move(pinnedFloatingPanes);
    m_floatingPanesVisible = version >= 3 ? templateObject.value(QStringLiteral("floatingPanesVisible")).toBool() : true;
    Q_EMIT floatingPanesChanged();
    endResetModel();
    Q_EMIT rootChanged();
    recordPaneLayoutChange(beforeLayout);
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

QByteArray TerminalTab::paneLayoutSnapshot() const
{
    if (!m_root) {
        return {};
    }

    QJsonArray floatingPanes;
    for (auto *session : sessions()) {
        if (!m_floatingPaneGeometry.contains(session)) {
            continue;
        }
        const auto geometry = m_floatingPaneGeometry.value(session);
        floatingPanes.append(QJsonObject{{QStringLiteral("session"), session->id().toString(QUuid::WithoutBraces)},
            {QStringLiteral("x"), geometry.x()}, {QStringLiteral("y"), geometry.y()},
            {QStringLiteral("width"), geometry.width()}, {QStringLiteral("height"), geometry.height()},
            {QStringLiteral("pinned"), m_pinnedFloatingPanes.contains(session)},
            {QStringLiteral("stack"), floatingPaneStackId(session)}});
    }
    return QJsonDocument(QJsonObject{{QStringLiteral("root"), paneLayoutNodeDocument(m_root)},
                                     {QStringLiteral("current"), m_currentSession ? m_currentSession->id().toString(QUuid::WithoutBraces) : QString{}},
                                     {QStringLiteral("maximized"), m_maximized},
                                     {QStringLiteral("stacked"), m_stacked},
                                     {QStringLiteral("floatingPanesVisible"), m_floatingPanesVisible},
                                     {QStringLiteral("floatingPanes"), floatingPanes}})
        .toJson(QJsonDocument::Compact);
}

bool TerminalTab::restorePaneLayoutSnapshot(const QByteArray &snapshot)
{
    if (snapshot.isEmpty() || snapshot.size() > 2 * 1024 * 1024 || paneCount() < 2) {
        return false;
    }

    QJsonParseError error;
    const auto document = QJsonDocument::fromJson(snapshot, &error);
    if (error.error != QJsonParseError::NoError || !document.isObject()) {
        return false;
    }
    const auto rootObject = document.object();
    const auto rootValue = rootObject.value(QStringLiteral("root"));
    const auto currentId = rootObject.value(QStringLiteral("current")).toString();
    if (!rootValue.isObject() || currentId.isEmpty()) {
        return false;
    }

    QHash<QString, PaneNode *> leaves;
    QHash<QString, TerminalSession *> currentSessionsById;
    for (auto *session : sessions()) {
        const QString id{session->id().toString(QUuid::WithoutBraces)};
        auto *pane = paneForSession(session);
        if (id.isEmpty() || !pane || leaves.contains(id)) {
            return false;
        }
        leaves.insert(id, pane);
        currentSessionsById.insert(id, session);
    }

    QSet<QString> visited;
    QHash<TerminalSession *, QRectF> floatingGeometry;
    QHash<TerminalSession *, QUuid> floatingStacks;
    QHash<QString, int> stackMemberCounts;
    QHash<QString, QRectF> stackGeometry;
    QSet<TerminalSession *> pinnedFloatingPanes;
    const auto floatingValues = rootObject.value(QStringLiteral("floatingPanes"));
    if (!floatingValues.isUndefined() && !floatingValues.isArray()) {
        return false;
    }
    QSet<QString> floatingIds;
    for (const auto &value : floatingValues.toArray()) {
        const auto entry = value.toObject();
        const auto id = entry.value(QStringLiteral("session")).toString();
        const double x = entry.value(QStringLiteral("x")).toDouble(std::numeric_limits<double>::quiet_NaN());
        const double y = entry.value(QStringLiteral("y")).toDouble(std::numeric_limits<double>::quiet_NaN());
        const double width = entry.value(QStringLiteral("width")).toDouble(std::numeric_limits<double>::quiet_NaN());
        const double height = entry.value(QStringLiteral("height")).toDouble(std::numeric_limits<double>::quiet_NaN());
        const auto stackString = entry.value(QStringLiteral("stack")).toString();
        const QUuid stackId{stackString};
        if (id.isEmpty() || !currentSessionsById.contains(id) || floatingIds.contains(id) || !entry.value(QStringLiteral("pinned")).isBool()
            || !std::isfinite(x) || !std::isfinite(y) || !std::isfinite(width) || !std::isfinite(height)
            || width < 0.2 || height < 0.2 || x < 0 || y < 0 || x + width > 1 || y + height > 1
            || (!stackString.isEmpty() && stackId.isNull())
            || (!stackString.isEmpty() && stackGeometry.contains(stackString)
                && stackGeometry.value(stackString) != QRectF{x, y, width, height})) {
            return false;
        }
        auto *session = currentSessionsById.value(id);
        floatingIds.insert(id);
        floatingGeometry.insert(session, QRectF{x, y, width, height});
        if (!stackId.isNull()) {
            floatingStacks.insert(session, stackId);
            ++stackMemberCounts[stackString];
            stackGeometry.insert(stackString, QRectF{x, y, width, height});
        }
        if (entry.value(QStringLiteral("pinned")).toBool()) pinnedFloatingPanes.insert(session);
    }
    if (floatingGeometry.size() >= currentSessionsById.size()
        || std::ranges::any_of(stackMemberCounts, [](int count) { return count < 2; })) return false;
    qsizetype visitedNodes = 0;
    const qsizetype maxNodes{paneCount() * 2 - 1};
    std::function<bool(const QJsonValue &, qsizetype)> validNode = [&](const QJsonValue &value, qsizetype depth) {
        if (!value.isObject() || depth > paneCount() || ++visitedNodes > maxNodes) {
            return false;
        }
        const auto object = value.toObject();
        if (object.contains(QStringLiteral("session"))) {
            const auto id = object.value(QStringLiteral("session")).toString();
            if (id.isEmpty() || !leaves.contains(id) || visited.contains(id)) {
                return false;
            }
            visited.insert(id);
            return true;
        }

        const int axis{object.value(QStringLiteral("orientation")).toInt(-1)};
        const double ratio{object.value(QStringLiteral("ratio")).toDouble(std::numeric_limits<double>::quiet_NaN())};
        const auto first = object.value(QStringLiteral("first"));
        const auto second = object.value(QStringLiteral("second"));
        return (axis == static_cast<int>(Qt::Horizontal) || axis == static_cast<int>(Qt::Vertical)) && std::isfinite(ratio) && ratio > 0 && ratio < 1
            && first.isObject() && second.isObject() && validNode(first, depth + 1) && validNode(second, depth + 1);
    };

    if (!validNode(rootValue, 0) || visited.size() != leaves.size() || !currentSessionsById.contains(currentId)) {
        return false;
    }

    const bool maximized = rootObject.value(QStringLiteral("maximized")).toBool();
    const bool stacked = rootObject.value(QStringLiteral("stacked")).toBool();
    const bool floatingVisible = rootObject.value(QStringLiteral("floatingPanesVisible")).toBool(true);
    std::function<PaneNode *(const QJsonObject &)> restoreNode = [&](const QJsonObject &object) -> PaneNode * {
        if (object.contains(QStringLiteral("session"))) {
            return leaves.value(object.value(QStringLiteral("session")).toString());
        }
        auto *first = restoreNode(object.value(QStringLiteral("first")).toObject());
        auto *second = restoreNode(object.value(QStringLiteral("second")).toObject());
        auto *node = new PaneNode(static_cast<Qt::Orientation>(object.value(QStringLiteral("orientation")).toInt()), first, second);
        node->setRatio(object.value(QStringLiteral("ratio")).toDouble());
        return node;
    };

    beginResetModel();
    for (auto *pane : leaves) {
        pane->setParent(nullptr);
    }
    delete std::exchange(m_root, nullptr);
    m_root = restoreNode(rootValue.toObject());
    m_root->setParent(this);
    setCurrentSession(currentSessionsById.value(currentId));
    setMaximized(maximized);
    if (m_stacked != stacked) {
        m_stacked = stacked;
        Q_EMIT stackedChanged();
    }
    m_floatingPaneGeometry = std::move(floatingGeometry);
    m_floatingPaneStacks = std::move(floatingStacks);
    m_pinnedFloatingPanes = std::move(pinnedFloatingPanes);
    m_floatingPanesVisible = floatingVisible;
    Q_EMIT floatingPanesChanged();
    endResetModel();
    Q_EMIT rootChanged();
    return true;
}

void TerminalTab::recordPaneLayoutChange(const QByteArray &before)
{
    const auto after = paneLayoutSnapshot();
    if (before.isEmpty() || before == after) {
        return;
    }

    if (m_undoPaneLayouts.size() >= MaxPaneLayoutUndoSteps) {
        m_undoPaneLayouts.removeFirst();
    }
    m_undoPaneLayouts.append(before);
    m_redoPaneLayouts.clear();
    Q_EMIT paneLayoutHistoryChanged();
}

void TerminalTab::clearPaneLayoutHistory()
{
    if (m_undoPaneLayouts.isEmpty() && m_redoPaneLayouts.isEmpty() && m_pendingPaneLayoutEdit.isEmpty()) {
        return;
    }

    m_undoPaneLayouts.clear();
    m_redoPaneLayouts.clear();
    m_pendingPaneLayoutEdit.clear();
    Q_EMIT paneLayoutHistoryChanged();
}

bool TerminalTab::undoPaneLayout()
{
    if (m_undoPaneLayouts.isEmpty()) {
        return false;
    }

    const auto previous = m_undoPaneLayouts.takeLast();
    const auto current = paneLayoutSnapshot();
    if (!restorePaneLayoutSnapshot(previous)) {
        m_undoPaneLayouts.append(previous);
        Q_EMIT paneLayoutHistoryChanged();
        return false;
    }
    if (m_redoPaneLayouts.size() >= MaxPaneLayoutUndoSteps) {
        m_redoPaneLayouts.removeFirst();
    }
    m_redoPaneLayouts.append(current);
    Q_EMIT paneLayoutHistoryChanged();
    return true;
}

bool TerminalTab::redoPaneLayout()
{
    if (m_redoPaneLayouts.isEmpty()) {
        return false;
    }

    const auto next = m_redoPaneLayouts.takeLast();
    const auto current = paneLayoutSnapshot();
    if (!restorePaneLayoutSnapshot(next)) {
        m_redoPaneLayouts.append(next);
        Q_EMIT paneLayoutHistoryChanged();
        return false;
    }
    if (m_undoPaneLayouts.size() >= MaxPaneLayoutUndoSteps) {
        m_undoPaneLayouts.removeFirst();
    }
    m_undoPaneLayouts.append(current);
    Q_EMIT paneLayoutHistoryChanged();
    return true;
}

void TerminalTab::beginPaneLayoutEdit()
{
    if (m_pendingPaneLayoutEdit.isEmpty()) {
        m_pendingPaneLayoutEdit = paneLayoutSnapshot();
    }
}

void TerminalTab::endPaneLayoutEdit()
{
    if (m_pendingPaneLayoutEdit.isEmpty()) {
        return;
    }

    const auto before = std::exchange(m_pendingPaneLayoutEdit, QByteArray{});
    recordPaneLayoutChange(before);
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
