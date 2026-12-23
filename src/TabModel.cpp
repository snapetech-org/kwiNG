// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "TabModel.h"
#include "PaneNode.h"
#include "RunningCommandCheck.h"
#include "Session.h"
#include "TerminalSession.h"
#include "TerminalTab.h"
#include "settings/LaunchSettings.h"
#include "settings/TerminalPresets.h"
#include "settings/TerminalSettings.h"

#include <QDir>
#include <QGuiApplication>
#include <QTimer>
#include <QUuid>
#include <algorithm>
#include <iterator>
#include <memory>
#include <utility>

namespace Kwi
{
namespace
{
std::unique_ptr<TerminalSession>
makeSession(TerminalSettings *settings, TerminalPresets *presets, const LaunchRequest &request, const QString &presetName, bool hold = false)
{
    auto session = std::make_unique<TerminalSession>(settings, presets);

    if (!session->setCurrentPreset(presetName.isEmpty() ? presets->defaultPresetName() : presetName)) {
        return {};
    }

    // Capture the launch before observers can change presets or move the session.
    TerminalLaunch launch{resolveLaunch(session->launchSettings(), request)};
    launch.environmentChanges.insert(QStringLiteral("KWI_SESSION_ID"), session->id().toString(QUuid::WithoutBraces));

    // Keep the atlas size set in main() from terminal sessions, unless a preset sets its own.
    for (const auto &name : {QStringLiteral("QSG_ATLAS_WIDTH"), QStringLiteral("QSG_ATLAS_HEIGHT")}) {
        if (!launch.environmentChanges.contains(name)) {
            launch.environmentChanges.insert(name, std::nullopt);
        }
    }

    session->setHoldOpen(hold);
    QTimer::singleShot(0, session.get(), [target = session.get(), launch] {
        target->start(launch);
    });

    return session;
}
}

TabModel::TabModel(TerminalSettings *settings, TerminalPresets *presets, QObject *parent)
    : QAbstractListModel{parent}
    , m_settings{settings}
    , m_presets{presets}
{
    connect(this, &TabModel::currentSessionChanged, this, &TabModel::clearVisibleUnreadOutput);
}

int TabModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : count();
}

int TabModel::count() const
{
    return m_tabs.size();
}

QVariant TabModel::data(const QModelIndex &index, int role) const
{
    auto *tab = index.isValid() ? tabAt(index.row()) : nullptr;

    if (!tab || role != TabRole) {
        return {};
    }

    return QVariant::fromValue(tab);
}

QHash<int, QByteArray> TabModel::roleNames() const
{
    return {{TabRole, "tab"}};
}

int TabModel::currentIndex() const
{
    return m_currentIndex;
}

void TabModel::setCurrentIndex(int index)
{
    if (index < 0 || index >= count()) {
        return;
    }

    finishHistoryTraversal();

    if (m_currentIndex == index) {
        return;
    }

    m_currentIndex = index;
    auto *tab = currentTab();
    m_activationHistory.removeOne(tab);
    m_activationHistory.prepend(tab);

    Q_EMIT currentIndexChanged();
    Q_EMIT currentSessionChanged();
}

TerminalTab *TabModel::currentTab() const
{
    return tabAt(m_currentIndex);
}

TerminalSession *TabModel::currentSession() const
{
    const auto *tab = currentTab();

    return tab ? tab->currentSession() : nullptr;
}

TerminalTab *TabModel::tabAt(int index) const
{
    return m_tabs.value(index);
}

TerminalTab *TabModel::tabForSession(TerminalSession *session) const
{
    const auto found = std::ranges::find_if(m_tabs, [session](const auto *tab) {
        return tab->paneForSession(session);
    });

    return found == m_tabs.cend() ? nullptr : *found;
}

int TabModel::indexOfTab(TerminalTab *tab) const
{
    return m_tabs.indexOf(tab);
}

int TabModel::indexOf(TerminalSession *session) const
{
    return indexOfTab(tabForSession(session));
}

void TabModel::activateSession(TerminalSession *session)
{
    if (auto *tab = tabForSession(session)) {
        tab->setCurrentSession(session);
        setCurrentIndex(indexOfTab(tab));
    }
}

QVariantList TabModel::entries() const
{
    QVariantList result;
    result.reserve(m_tabs.size());

    for (auto *tab : m_tabs) {
        result.append(QVariantMap{{QStringLiteral("label"), tab->title()}, {QStringLiteral("tab"), QVariant::fromValue(tab)}});
    }

    return result;
}

void TabModel::newTab()
{
    const auto *current = currentSession();
    launchTab({.contextDirectory = current ? current->workingDirectory() : QDir::currentPath()},
              current ? current->currentPresetName() : m_presets->defaultPresetName());
}

bool TabModel::newTabWithPreset(const QString &name)
{
    return launchTab({.contextDirectory = currentSession() ? currentSession()->workingDirectory() : QDir::currentPath()}, name);
}

bool TabModel::launchTab(const LaunchRequest &request, const QString &presetName, bool hold, const QString &title)
{
    auto session = makeSession(m_settings, m_presets, request, presetName, hold);

    if (!session) {
        return false;
    }

    auto *tab = new TerminalTab{session.release()};
    tab->setCustomTitle(title);
    adoptTab(tab);

    return true;
}

void TabModel::adoptSession(TerminalSession *session, int index)
{
    if (session && !qobject_cast<PaneNode *>(session->parent())) {
        adoptTab(new TerminalTab{session}, index);
    }
}

void TabModel::adoptTab(TerminalTab *tab, int index)
{
    if (!tab || tab->paneCount() == 0 || tab->parent()) {
        return;
    }

    finishHistoryTraversal();
    tab->setParent(this);
    const auto *current = currentTab();
    const int row{index < 0 ? m_currentIndex + 1 : qMin(index, count())};
    beginInsertRows({}, row, row);
    m_tabs.insert(row, tab);
    m_currentIndex = m_tabs.indexOf(current);
    endInsertRows();

    connect(tab, &TerminalTab::currentSessionChanged, this, [this, tab] {
        if (tab == currentTab()) {
            Q_EMIT currentSessionChanged();
        }
    });

    connect(tab, &TerminalTab::maximizedChanged, this, [this, tab] {
        if (tab == currentTab()) {
            clearVisibleUnreadOutput();
        }
    });

    Q_EMIT countChanged();
    setCurrentIndex(row);

    const auto sessions = tab->sessions();

    for (auto *session : sessions) {
        watchSession(*session);
    }
}

void TabModel::watchSession(TerminalSession &session)
{
    connect(&session, &TerminalSession::exited, this, [this, &session] {
        if (!session.holdOpen() && session.state() != Session::State::Failed) {
            removeSession(&session);
        }
    });
    connect(&session, &Session::outputReceived, this, [this, &session] {
        const auto *tab = currentTab();
        session.setUnreadOutput(!tab || !tab->paneForSession(&session) || (tab->maximized() && &session != tab->currentSession()));
    });

    Q_EMIT sessionAdded(&session);
}

void TabModel::clearVisibleUnreadOutput()
{
    const auto *tab = currentTab();

    if (!tab) {
        return;
    }

    const auto sessions = tab->sessions();

    for (auto *session : sessions) {
        if (!tab->maximized() || session == tab->currentSession()) {
            session->setUnreadOutput(false);
        }
    }
}

void TabModel::unwatchSession(TerminalSession *session)
{
    disconnect(session, nullptr, this, nullptr);
    Q_EMIT sessionRemoved(session);
}

bool TabModel::splitPane(Qt::Edge edge)
{
    auto *target = currentSession();

    return target && splitPane(target, edge, {.contextDirectory = target->workingDirectory()});
}

bool TabModel::splitPane(TerminalSession *target, Qt::Edge edge, const LaunchRequest &request, const QString &presetName, bool hold)
{
    auto *tab = tabForSession(target);

    if (!tab || (edge != Qt::LeftEdge && edge != Qt::RightEdge && edge != Qt::TopEdge && edge != Qt::BottomEdge)) {
        return false;
    }

    auto session = makeSession(m_settings, m_presets, request, presetName.isEmpty() ? target->currentPresetName() : presetName, hold);

    if (!session || !tab->splitPane(target, session.get(), edge)) {
        return false;
    }

    watchSession(*session.release());
    setCurrentIndex(indexOfTab(tab));

    return true;
}

void TabModel::movePaneToTab(TerminalSession *session)
{
    auto *tab = tabForSession(session);

    if (!tab || tab->paneCount() < 2) {
        return;
    }

    const int index{indexOfTab(tab) + 1};
    auto *newTab = new TerminalTab{nullptr};
    newTab->insertPane(takePane(session), nullptr, Qt::RightEdge);
    adoptTab(newTab, index);
}

void TabModel::newWindow()
{
    const auto *current = currentSession();

    Q_EMIT newWindowRequested(current ? current->currentPresetName() : m_presets->defaultPresetName(),
                              current ? current->workingDirectory() : QDir::homePath());
}

void TabModel::closeApplication(bool force)
{
    Q_EMIT quitRequested(force);
}

void TabModel::detachTab(int index)
{
    if (auto *tab = tabAt(index)) {
        Q_EMIT detachRequested(tab);
    }
}

TerminalTab *TabModel::takeTab(int index)
{
    auto *tab = tabAt(index);

    if (!tab) {
        return nullptr;
    }

    eraseTab(tab);
    tab->setParent(nullptr);
    checkAllClosed();

    return tab;
}

PaneNode *TabModel::takePane(TerminalSession *session)
{
    auto *tab = tabForSession(session);

    if (!tab) {
        return nullptr;
    }

    if (m_pendingClose && (m_pendingClose->session == session || m_pendingClose->tab == tab)) {
        cancelClose();
    }

    if (tab->paneCount() == 1) {
        eraseTab(tab);
    } else {
        unwatchSession(session);
    }

    auto *pane = tab->takePane(session);

    if (tab->paneCount() == 0) {
        tab->deleteLater();
    }

    checkAllClosed();

    return pane;
}

bool TabModel::adoptPane(PaneNode *pane, TerminalSession *target, Qt::Edge edge)
{
    auto *tab = tabForSession(target);

    if (!tab || !tab->insertPane(pane, target, edge)) {
        return false;
    }

    const auto sessions = pane->sessions();

    for (auto *session : sessions) {
        watchSession(*session);
    }

    setCurrentIndex(indexOfTab(tab));

    return true;
}

void TabModel::moveTab(int from, int to)
{
    if (from < 0 || from >= count() || to < 0 || to >= count() || from == to) {
        return;
    }

    const auto *current = currentTab();
    beginMoveRows({}, from, from, {}, to > from ? to + 1 : to);
    m_tabs.move(from, to);
    endMoveRows();
    m_currentIndex = m_tabs.indexOf(current);

    Q_EMIT currentIndexChanged();
}

void TabModel::activateLastUsed(bool reverse)
{
    const int size{static_cast<int>(m_activationHistory.size())};

    if (size < 2) {
        return;
    }

    // Keep recent-use order until the navigation modifiers are released.
    m_historyIndex = (qMax(0, m_historyIndex) + (reverse ? size - 1 : 1)) % size;
    m_currentIndex = m_tabs.indexOf(m_activationHistory.at(m_historyIndex));

    if (QGuiApplication::keyboardModifiers() == Qt::NoModifier) {
        finishHistoryTraversal();
    }

    Q_EMIT currentIndexChanged();
    Q_EMIT currentSessionChanged();
}

void TabModel::finishHistoryTraversal()
{
    if (m_historyIndex < 0) {
        return;
    }

    auto *tab = m_activationHistory.takeAt(std::exchange(m_historyIndex, -1));
    m_activationHistory.prepend(tab);
}

void TabModel::confirmClose(quint64 requestId, bool doNotAskAgain)
{
    if (!m_pendingClose || m_pendingClose->id != requestId) {
        return;
    }

    const CloseRequest request{*m_pendingClose};
    cancelClose();

    if ((request.scope == CloseScope::Session && (!request.session || indexOf(request.session) < 0))
        || (request.scope == CloseScope::Tab && (!request.tab || indexOfTab(request.tab) < 0))) {
        return;
    }

    if (doNotAskAgain) {
        m_settings->setConfirmCloseRunning(false);
        m_settings->save();
    }

    switch (request.scope) {
    case CloseScope::Session:
        removeSession(request.session);
        break;
    case CloseScope::Tab:
        removeTab(request.tab);
        break;
    case CloseScope::Window:
        closeAll(true);
        break;
    case CloseScope::Application:
        closeApplication(true);
        break;
    }
}

void TabModel::cancelClose(quint64 requestId)
{
    if (requestId && (!m_pendingClose || m_pendingClose->id != requestId)) {
        return;
    }

    const auto pending = std::exchange(m_pendingClose, std::nullopt);
    ++m_closeRequestSerial;

    Q_EMIT closeRequestCancelled();

    if (pending) {
        Q_EMIT closeConfirmationCancelled(pending->id);
    }
}

void TabModel::requestCloseConfirmation(CloseScope scope, TerminalSession *session)
{
    auto *tab = tabForSession(session);
    m_pendingClose = CloseRequest{m_closeRequestSerial, scope, session, tab};

    if (tab && (scope == CloseScope::Tab || tab->paneCount() == 1)) {
        Q_EMIT closeConfirmationRequested(m_pendingClose->id, CloseScope::Tab, tab->title());
    } else {
        Q_EMIT closeConfirmationRequested(m_pendingClose->id, scope, session ? session->title() : QString());
    }
}

QList<QPointer<TerminalSession>> TabModel::sessionSnapshot() const
{
    QList<QPointer<TerminalSession>> result;

    for (const auto *tab : m_tabs) {
        std::ranges::copy(tab->sessions(), std::back_inserter(result));
    }

    return result;
}

void TabModel::closePane(TerminalSession *session)
{
    if (!tabForSession(session)) {
        return;
    }

    cancelClose();

    if (m_settings->confirmCloseRunning()) {
        const auto serial = m_closeRequestSerial;
        const QPointer<TerminalSession> target{session};
        checkRunningCommands({target}, this, [this, target, serial](bool running) {
            if (serial != m_closeRequestSerial || !target || indexOf(target) < 0) {
                return;
            }

            if (m_settings->confirmCloseRunning() && running) {
                requestCloseConfirmation(CloseScope::Session, target);
            } else {
                removeSession(target);
            }
        });

        return;
    }

    removeSession(session);
}

void TabModel::closeTab(int index)
{
    if (auto *tab = tabAt(index)) {
        closeTab(tab, false);
    }
}

void TabModel::closeTab(TerminalTab *tab, bool force)
{
    cancelClose();

    if (!force && m_settings->confirmCloseRunning()) {
        const auto serial = m_closeRequestSerial;
        const QPointer<TerminalTab> target{tab};
        const auto sessions = tab->sessions();
        const QList<QPointer<TerminalSession>> snapshot{sessions.cbegin(), sessions.cend()};
        checkRunningCommands(snapshot, this, [this, target, snapshot, serial](bool running) {
            if (serial != m_closeRequestSerial || !target || indexOfTab(target) < 0) {
                return;
            }

            const auto sessions = target->sessions();
            const QList<QPointer<TerminalSession>> current{sessions.cbegin(), sessions.cend()};

            if (snapshot != current) {
                closeTab(target, false);
            } else if (m_settings->confirmCloseRunning() && running) {
                requestCloseConfirmation(CloseScope::Tab, target->currentSession());
            } else {
                closeTab(target, true);
            }
        });

        return;
    }

    removeTab(tab);
}

void TabModel::closeAll(bool force)
{
    cancelClose();

    if (!force && m_settings->confirmCloseRunning()) {
        const auto serial = m_closeRequestSerial;
        const auto snapshot = sessionSnapshot();
        checkRunningCommands(snapshot, this, [this, snapshot, serial](bool running) {
            if (serial != m_closeRequestSerial) {
                return;
            }

            if (snapshot != sessionSnapshot()) {
                closeAll();
            } else if (m_settings->confirmCloseRunning() && running) {
                requestCloseConfirmation(CloseScope::Window);
            } else {
                closeAll(true);
            }
        });

        return;
    }

    if (m_tabs.isEmpty()) {
        checkAllClosed();

        return;
    }

    while (!m_tabs.isEmpty()) {
        removeTab(m_tabs.constLast());
    }
}

void TabModel::eraseTab(TerminalTab *tab)
{
    const int row{indexOfTab(tab)};
    finishHistoryTraversal();

    if (m_pendingClose && (m_pendingClose->tab == tab || tab->indexOf(m_pendingClose->session) >= 0)) {
        cancelClose();
    }

    const auto *current = currentTab();
    beginRemoveRows({}, row, row);
    m_tabs.removeAt(row);
    m_activationHistory.removeOne(tab);
    m_currentIndex = m_tabs.indexOf(current == tab ? m_activationHistory.value(0) : current);
    endRemoveRows();
    disconnect(tab, nullptr, this, nullptr);

    const auto sessions = tab->sessions();

    for (auto *session : sessions) {
        unwatchSession(session);
    }

    Q_EMIT countChanged();
    Q_EMIT currentIndexChanged();
    Q_EMIT currentSessionChanged();
}

void TabModel::removeTab(TerminalTab *tab)
{
    eraseTab(tab);
    const auto sessions = tab->sessions();

    for (auto *session : sessions) {
        session->setParent(this);
    }

    tab->deleteLater();

    closeProcesses(sessions);
}

void TabModel::removeSession(TerminalSession *session)
{
    auto *tab = tabForSession(session);

    if (!tab) {
        return;
    }

    if (tab->paneCount() == 1) {
        removeTab(tab);

        return;
    }

    if (m_pendingClose && m_pendingClose->session == session) {
        cancelClose();
    }

    unwatchSession(session);
    auto *pane = tab->takePane(session);
    pane->setParent(this);
    session->setParent(this);
    pane->deleteLater();
    closeProcesses({session});
}

void TabModel::closeProcesses(const QList<TerminalSession *> &sessions)
{
    // Keep the process owner alive through asynchronous termination and reaping.
    std::ranges::copy(sessions, std::back_inserter(m_closing));

    for (auto *session : sessions) {
        if (session->isActive()) {
            connect(session, &TerminalSession::exited, this, [this, session] {
                m_closing.removeAll(session);
                session->deleteLater();
                checkAllClosed();
            });
            session->close();
        } else {
            session->close(); // Also cancels a launch queued before the first event-loop turn.
            m_closing.removeAll(session);
            session->deleteLater();
            checkAllClosed();
        }
    }
}

void TabModel::checkAllClosed()
{
    if (m_tabs.isEmpty() && m_closing.isEmpty()) {
        Q_EMIT allClosed();
    }
}
}
