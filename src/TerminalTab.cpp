// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "TerminalTab.h"
#include <KLocalizedString>
#include "PaneNode.h"
#include "TerminalSession.h"

#include <QRegularExpression>
#include <QPointF>

#include <algorithm>
#include <cmath>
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

    if (!node->session()) return anySession(node->first(), predicate) || anySession(node->second(), predicate);
    return std::ranges::any_of(node->allSessions(), [predicate](const TerminalSession *session) {
        return (session->*predicate)();
    });
}

void clearOutputWatchColorState(PaneNode *node)
{
    if (!node) return;
    if (node->session()) {
        for (auto *session : node->allSessions()) session->clearOutputWatchTabColor();
        return;
    }
    clearOutputWatchColorState(node->first());
    clearOutputWatchColorState(node->second());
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
        connectPane(m_root);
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

    if (session) {
        auto *pane = paneForSession(session);
        if (pane && pane->session() != session) {
            pane->setActivePeer(session);
            if (m_currentSession != session) {
                m_currentSession = session;
                setMaximized(false);
                Q_EMIT currentSessionChanged();
                Q_EMIT titleChanged();
            }
            return;
        }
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

static QString cleanTitle(const QString &newTitle)
{
    QString cleaned{newTitle.simplified().left(128)};

    for (QChar &character : cleaned) {
        if (character.category() == QChar::Other_Control || character.isNonCharacter()) {
            character = QLatin1Char(' ');
        }
    }

    if (!cleaned.isEmpty() && cleaned.back().isHighSurrogate()) cleaned.chop(1);
    return cleaned.simplified();
}

void TerminalTab::setLaunchTitle(const QString &title)
{
    const auto cleaned = cleanTitle(title);
    if (m_launchTitle == cleaned) return;
    m_launchTitle = cleaned;
    Q_EMIT titleChanged();
}

bool TerminalTab::validTabColor(const QString &color)
{
    static const QRegularExpression rgb(QStringLiteral("\\A#[a-fA-F0-9]{6}\\z"));
    return color.isEmpty() || rgb.match(color).hasMatch();
}

bool TerminalTab::validTabIcon(const QString &icon)
{
    // Only theme names. Imported layouts must never supply a filename or a URL.
    static const QRegularExpression themeName(QStringLiteral("\\A[a-zA-Z0-9][a-zA-Z0-9_-]{0,63}\\z"));
    return icon.isEmpty() || themeName.match(icon).hasMatch();
}

void TerminalTab::setTabColor(const QString &color)
{
    if (!validTabColor(color)) return;
    m_outputWatchTabColors.clear();
    m_outputWatchTabColorOrder.clear();
    m_outputWatchBaseColor.clear();
    m_outputWatchBaseColorCaptured = false;
    clearOutputWatchColorState(m_root);
    if (m_tabColor == color) return;
    m_tabColor = color;
    Q_EMIT appearanceChanged();
}

void TerminalTab::applyOutputWatchTabColor(TerminalSession *session, const QString &color)
{
    if (!session || !validTabColor(color)) return;
    if (color.isEmpty()) {
        clearOutputWatchTabColor(session);
        return;
    }
    if (!m_outputWatchBaseColorCaptured) {
        m_outputWatchBaseColor = m_tabColor;
        m_outputWatchBaseColorCaptured = true;
    }
    m_outputWatchTabColors.insert(session, color);
    m_outputWatchTabColorOrder.removeAll(session);
    m_outputWatchTabColorOrder.append(session);
    if (m_tabColor != color) {
        m_tabColor = color;
        Q_EMIT appearanceChanged();
    }
}

void TerminalTab::clearOutputWatchTabColor(TerminalSession *session)
{
    if (!session || !m_outputWatchTabColors.contains(session)) return;
    const auto applied = m_outputWatchTabColors.take(session);
    m_outputWatchTabColorOrder.removeAll(session);
    if (m_tabColor == applied) {
        const auto restored = m_outputWatchTabColorOrder.isEmpty()
            ? m_outputWatchBaseColor : m_outputWatchTabColors.value(m_outputWatchTabColorOrder.last());
        if (m_tabColor != restored) {
            m_tabColor = restored;
            Q_EMIT appearanceChanged();
        }
    }
    if (m_outputWatchTabColorOrder.isEmpty()) {
        m_outputWatchBaseColor.clear();
        m_outputWatchBaseColorCaptured = false;
    }
}

void TerminalTab::setCustomIcon(const QString &icon)
{
    if (!validTabIcon(icon) || m_customIcon == icon) return;
    m_customIcon = icon;
    Q_EMIT appearanceChanged();
}

void TerminalTab::setCustomTitle(const QString &newTitle)
{
    const auto cleaned = cleanTitle(newTitle);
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

bool TerminalTab::bellPending() const
{
    return anySession(m_root, &TerminalSession::bellPending);
}

bool TerminalTab::privilegeBoundary() const
{
    for (const auto *session : allSessions()) if (session && session->privilegeBoundary()) return true;
    return false;
}

QString TerminalTab::paneStatus() const
{
    QStringList states;
    int index = 0;
    for (const auto *session : sessions()) {
        ++index;
        if (session->privatePane()) states << i18nc("@info:accessibility", "Pane %1 private", index);
        if (session->isReadOnly()) states << i18nc("@info:accessibility", "Pane %1 read-only", index);
        if (session->bellPending()) states << i18nc("@info:accessibility", "Bell in pane %1", index);
    }
    return states.join(QStringLiteral(", "));
}

bool TerminalTab::hasUnreadOutput() const
{
    return anySession(m_root, &TerminalSession::hasUnreadOutput);
}

QList<TerminalSession *> TerminalTab::sessions() const
{
    return m_root ? m_root->sessions() : QList<TerminalSession *>{};
}

QList<TerminalSession *> TerminalTab::allSessions() const
{
    return m_root ? m_root->allSessions() : QList<TerminalSession *>{};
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

bool TerminalTab::containsNode(PaneNode *node) const
{
    if (!node) return false;
    while (node->parentNode()) node = node->parentNode();
    return node == m_root;
}

bool TerminalTab::restoreSplit(PaneNode *sibling, TerminalSession *session, Qt::Edge edge, qreal ratio)
{
    if (!containsNode(sibling) || !session || session->parent() || !validEdge(edge)) return false;
    auto *leaf = new PaneNode(session);
    insertSubtree(leaf, sibling, edge);
    leaf->parentNode()->setRatio(ratio);
    return true;
}

PaneNode *TerminalTab::takePane(TerminalSession *session)
{
    if (auto *requestedPane = paneForSession(session); requestedPane && requestedPane->session() != session)
        requestedPane->setActivePeer(session);
    if (auto *requestedPane = paneForSession(session); requestedPane && requestedPane->peerCount() > 1) {
        if (!requestedPane->removePeer(session)) return nullptr;
        disconnect(session, nullptr, this, nullptr);
        clearOutputWatchTabColor(session);
        auto *detached = new PaneNode(session);
        if (m_currentSession == session) setCurrentSession(requestedPane->session());
        Q_EMIT rootChanged();
        Q_EMIT attentionChanged();
        Q_EMIT unreadOutputChanged();
        Q_EMIT paneStatusChanged();
        return detached;
    }
    const int row{indexOf(session)};
    auto *pane = leafAt(m_root, row);

    if (!pane) {
        return nullptr;
    }

    beginRemoveRows({}, row, row);
    detachNode(pane);
    endRemoveRows();
    for (auto *entry : pane->allSessions()) disconnect(entry, nullptr, this, nullptr);
    disconnectPane(pane);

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

    const auto entries = allSessions();
    beginRemoveRows({}, 0, paneCount() - 1);
    auto *subtree = std::exchange(m_root, nullptr);
    subtree->setParent(nullptr);
    endRemoveRows();

    for (const auto *session : entries) {
        disconnect(session, nullptr, this, nullptr);
    }
    disconnectPane(subtree);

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
    const auto allEntries = subtree->allSessions();
    // The surviving sibling of a restored pane can itself be a split.
    const auto adjacent = target ? target->sessions() : QList<TerminalSession *>{};
    const int row = target ? indexOf(adjacent.first()) + (before(edge) ? 0 : int(adjacent.size())) : 0;
    beginInsertRows({}, row, row + entries.size() - 1);

    if (target) {
        splitNode(target, subtree, edge);
    } else {
        m_root = subtree;
        subtree->setParent(this);
    }

    endInsertRows();

    for (auto *session : allEntries) {
        connectSession(session);
    }
    connectPane(subtree);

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

bool TerminalTab::addPeer(TerminalSession *target, TerminalSession *peer)
{
    auto *pane = paneForSession(target);
    if (!pane || !pane->addPeer(peer)) return false;
    connectSession(peer);
    Q_EMIT rootChanged();
    Q_EMIT attentionChanged();
    Q_EMIT unreadOutputChanged();
    Q_EMIT paneStatusChanged();
    return true;
}

bool TerminalTab::removePeer(TerminalSession *peer)
{
    auto *pane = paneForSession(peer);
    if (!pane || !pane->removePeer(peer)) return false;
    disconnect(peer, nullptr, this, nullptr);
    clearOutputWatchTabColor(peer);
    if (m_currentSession == peer) setCurrentSession(pane->session());
    Q_EMIT rootChanged();
    Q_EMIT attentionChanged();
    Q_EMIT unreadOutputChanged();
    Q_EMIT paneStatusChanged();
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

bool TerminalTab::activatePeer(int index)
{
    auto *pane = paneForSession(m_currentSession);
    if (!pane || index < 0 || index >= pane->peerCount()) return false;

    setCurrentSession(pane->allSessions().at(index));
    return true;
}

bool TerminalTab::cyclePeer(bool backwards)
{
    auto *pane = paneForSession(m_currentSession);
    if (!pane || pane->peerCount() < 2) return false;

    const int count = pane->peerCount();
    const int current = pane->peerIndex(m_currentSession);
    const int next = (current + (backwards ? count - 1 : 1)) % count;
    return activatePeer(next);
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

void TerminalTab::connectSession(TerminalSession *session)
{
    connect(session, &TerminalSession::outputWatchTabColorRequested, this, [this, session](const QString &color) {
        applyOutputWatchTabColor(session, color);
    });
    connect(session, &TerminalSession::outputWatchTabColorResetRequested, this, [this, session] {
        clearOutputWatchTabColor(session);
    });
    connect(session, &QObject::destroyed, this, [this, session] {
        clearOutputWatchTabColor(session);
    });
    connect(session, &TerminalSession::titleChanged, this, [this, session] {
        if (session == m_currentSession && m_customTitle.isEmpty()) {
            Q_EMIT titleChanged();
        }
    });
    connect(session, &TerminalSession::attentionChanged, this, &TerminalTab::attentionChanged);
    connect(session, &TerminalSession::attentionChanged, this, &TerminalTab::paneStatusChanged);
    connect(session, &TerminalSession::privilegeChanged, this, &TerminalTab::paneStatusChanged);
    connect(session, &TerminalSession::privatePaneChanged, this, &TerminalTab::paneStatusChanged);
    connect(session, &TerminalSession::readOnlyChanged, this, &TerminalTab::paneStatusChanged);
    connect(session, &TerminalSession::unreadOutputChanged, this, &TerminalTab::unreadOutputChanged);
}

void TerminalTab::connectPane(PaneNode *pane)
{
    if (!pane) return;
    if (pane->session()) {
        if (m_connectedPanes.contains(pane)) return;
        m_connectedPanes.insert(pane);
        connect(pane, &QObject::destroyed, this, [this, pane] { m_connectedPanes.remove(pane); });
        connect(pane, &PaneNode::sessionChanged, this, [this, pane] {
            if (m_currentSession && paneForSession(m_currentSession) == pane && m_currentSession != pane->session()) {
                m_currentSession = pane->session();
                setMaximized(false);
                Q_EMIT currentSessionChanged();
                Q_EMIT titleChanged();
            }
            const int row = indexOf(pane->session());
            if (row >= 0) Q_EMIT dataChanged(index(row, 0), index(row, 0), {SessionRole});
        });
        return;
    }
    connectPane(pane->first());
    connectPane(pane->second());
}

void TerminalTab::disconnectPane(PaneNode *pane)
{
    if (!pane) return;
    if (pane->session()) {
        disconnect(pane, nullptr, this, nullptr);
        m_connectedPanes.remove(pane);
        return;
    }
    disconnectPane(pane->first());
    disconnectPane(pane->second());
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
    Q_EMIT paneStatusChanged();
    Q_EMIT attentionChanged();
    Q_EMIT unreadOutputChanged();
}
}
