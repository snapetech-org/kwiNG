// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "PaneNode.h"
#include "TabModel.h"
#include "TerminalTab.h"
#include <KLocalizedString>
#include "TerminalSession.h"

#include <cmath>

namespace
{
void collectSessions(const Kwi::PaneNode *node, QList<Kwi::TerminalSession *> &sessions)
{
    if (auto *session = node->session()) {
        sessions.append(session);
    } else {
        collectSessions(node->first(), sessions);
        collectSessions(node->second(), sessions);
    }
}

void collectAllSessions(const Kwi::PaneNode *node, QList<Kwi::TerminalSession *> &sessions)
{
    if (node->session()) {
        sessions.append(node->allSessions());
    } else {
        collectAllSessions(node->first(), sessions);
        collectAllSessions(node->second(), sessions);
    }
}
}

namespace Kwi
{
PaneNode::PaneNode(TerminalSession *session)
    : m_peers{session}
{
    session->setParent(this);
}

PaneNode::PaneNode(Qt::Orientation orientation, PaneNode *first, PaneNode *second)
    : m_first{first}
    , m_second{second}
    , m_orientation{orientation}
{
    first->setParent(this);
    second->setParent(this);
}

QString PaneNode::bellLocation() const
{
    // Look up the live owner at delivery time. Inactive tabs have no workspace
    // item and a split may have moved to another tab or window.
    const PaneNode *node = this;
    while (node->parentNode()) node = node->parentNode();
    auto *tab = qobject_cast<TerminalTab *>(node->parent());
    auto *model = tab ? qobject_cast<TabModel *>(tab->parent()) : nullptr;
    const int index = model ? model->indexOfTab(tab) : -1;
    const int pane = tab ? tab->indexOf(session()) : -1;
    if (index < 0 || pane < 0) return {};
    return i18nc("@info:accessibility", "Terminal bell, tab %1, pane %2", index + 1, pane + 1);
}

PaneNode *PaneNode::parentNode() const
{
    return qobject_cast<PaneNode *>(parent());
}

PaneNode *PaneNode::first() const
{
    return m_first;
}

PaneNode *PaneNode::second() const
{
    return m_second;
}

Qt::Orientation PaneNode::orientation() const
{
    return m_orientation;
}

qreal PaneNode::ratio() const
{
    return m_ratio;
}

void PaneNode::setRatio(qreal newRatio)
{
    if (!std::isfinite(newRatio) || newRatio <= 0 || newRatio >= 1 || qFuzzyCompare(m_ratio, newRatio)) {
        return;
    }

    m_ratio = newRatio;

    Q_EMIT ratioChanged();
}

TerminalSession *PaneNode::session() const
{
    return m_peers.value(m_activePeer);
}

QList<TerminalSession *> PaneNode::sessions() const
{
    QList<TerminalSession *> result;
    collectSessions(this, result);

    return result;
}

QList<TerminalSession *> PaneNode::allSessions() const
{
    if (session()) return m_peers;
    QList<TerminalSession *> result;
    collectAllSessions(this, result);
    return result;
}

QVariantList PaneNode::peerSessions() const
{
    QVariantList result;
    result.reserve(m_peers.size());
    for (auto *peer : m_peers) result.append(QVariant::fromValue(peer));
    return result;
}

int PaneNode::activePeerIndex() const
{
    return m_activePeer;
}

int PaneNode::peerCount() const
{
    return m_peers.size();
}

int PaneNode::peerIndex(TerminalSession *peer) const
{
    return m_peers.indexOf(peer);
}

bool PaneNode::addPeer(TerminalSession *peer)
{
    if (!peer || !session() || peer->parent() || m_peers.contains(peer)) return false;
    peer->setParent(this);
    m_peers.append(peer);
    Q_EMIT peersChanged();
    return true;
}

bool PaneNode::removePeer(TerminalSession *peer)
{
    const int index = m_peers.indexOf(peer);
    if (index < 0 || m_peers.size() <= 1) return false;
    const bool active = index == m_activePeer;
    m_peers.removeAt(index);
    peer->setParent(nullptr);
    if (index < m_activePeer) --m_activePeer;
    else if (active) m_activePeer = qMin(m_activePeer, m_peers.size() - 1);
    if (active) Q_EMIT sessionChanged();
    Q_EMIT peersChanged();
    return true;
}

bool PaneNode::setActivePeer(TerminalSession *peer)
{
    const int index = m_peers.indexOf(peer);
    if (index < 0) return false;
    if (index == m_activePeer) return true;
    m_activePeer = index;
    Q_EMIT sessionChanged();
    Q_EMIT peersChanged();
    return true;
}
}
