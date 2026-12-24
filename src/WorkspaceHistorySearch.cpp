// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "WorkspaceHistorySearch.h"
#include "WindowManager.h"
#include "TabModel.h"
#include "TerminalSession.h"
#include "SessionEvents_p.h"

#include <HistorySearchHandle.h>
#include <QElapsedTimer>
#include <algorithm>

namespace Kwi {
namespace {
bool eligible(const TerminalSession *session)
{
    return session && !session->privatePane() && !session->alternateScreen() && session->terminal();
}
}
struct WorkspaceHistorySearch::Entry {
    QPointer<TerminalSession> session;
    QString id;
    QString window;
    std::unique_ptr<HistorySearchHandle> search;
    enum State { Pending, Complete, Excluded, Failed } state{Pending};
    qsizetype count{};
    bool dirty{true};
};

WorkspaceHistorySearch::WorkspaceHistorySearch(QObject *parent) : QObject(parent)
{
    m_timer.setSingleShot(true);
    m_timer.setInterval(10);
    connect(&m_timer, &QTimer::timeout, this, &WorkspaceHistorySearch::advance);
}
WorkspaceHistorySearch::~WorkspaceHistorySearch() = default;

bool WorkspaceHistorySearch::busy() const
{
    return std::any_of(m_entries.begin(), m_entries.end(), [](const auto &e) { return e->state == Entry::Pending; });
}
int WorkspaceHistorySearch::total() const { return int(m_entries.size()) + m_initialExcluded; }
int WorkspaceHistorySearch::completed() const
{
    return int(std::count_if(m_entries.begin(), m_entries.end(), [](const auto &e) { return e->state == Entry::Complete; }));
}
int WorkspaceHistorySearch::excluded() const
{
    return m_initialExcluded + int(std::count_if(m_entries.begin(), m_entries.end(), [](const auto &e) { return e->state == Entry::Excluded; }));
}
int WorkspaceHistorySearch::failed() const
{
    return int(std::count_if(m_entries.begin(), m_entries.end(), [](const auto &e) { return e->state == Entry::Failed; }));
}
int WorkspaceHistorySearch::limited() const
{
    return int(std::count_if(m_entries.begin(),m_entries.end(),[](const auto &entry){
        return entry->state==Entry::Complete && entry->search && entry->search->limited();
    }));
}
QVariantList WorkspaceHistorySearch::hits() const
{
    QVariantList result;
    for (const auto &e : m_entries) {
        if (e->state != Entry::Complete || e->count == 0 || !eligible(e->session)) continue;
        result.append(QVariantMap{{QStringLiteral("id"), e->id}, {QStringLiteral("window"), e->window},
            {QStringLiteral("label"), e->session->title()}, {QStringLiteral("count"), qint64(e->count)}, {QStringLiteral("limited"), e->search && e->search->limited()}});
    }
    return result;
}

void WorkspaceHistorySearch::cancel()
{
    m_timer.stop();
    for (const auto &connection : m_connections) disconnect(connection);
    m_connections.clear();
    m_entries.clear();
    m_manager.clear();
    m_query.clear();
    m_error.clear();
    m_mapped = m_regex = m_case = m_word = false;
    m_commandOrdinal = 0;
    m_initialExcluded = 0;
    m_cursor = 0;
    m_started = false;
    Q_EMIT changed();
}
void WorkspaceHistorySearch::discard(Entry &e)
{
    e.search.reset();
    e.count = 0;
    e.state = Entry::Excluded;
    e.session.clear();
    Q_EMIT changed();
}
void WorkspaceHistorySearch::schedule()
{
    if (busy() && !m_timer.isActive()) m_timer.start();
}

bool WorkspaceHistorySearch::start(WindowManager *manager, TabModel *scope, bool allWindows, const QString &query)
{
    cancel();
    return begin(manager, scope, allWindows, query);
}
bool WorkspaceHistorySearch::startFiltered(WindowManager *manager, TabModel *scope, bool allWindows, const QString &query, bool regex, bool caseSensitive, bool wholeWord)
{
    cancel();
    m_error = HistorySearchHandle::patternError(query, regex, caseSensitive, wholeWord);
    if (!m_error.isEmpty()) { Q_EMIT changed(); return false; }
    m_mapped = true; m_regex = regex; m_case = caseSensitive; m_word = wholeWord;
    return begin(manager, scope, allWindows, query);
}
bool WorkspaceHistorySearch::startCommandFiltered(WindowManager *manager,TabModel *scope,bool allWindows,const QString &query,bool regex,bool caseSensitive,bool wholeWord)
{
    return startCommandRangeFiltered(manager,scope,allWindows,query,regex,caseSensitive,wholeWord,1);
}
bool WorkspaceHistorySearch::startCommandRangeFiltered(WindowManager *manager, TabModel *scope, bool allWindows, const QString &query, bool regex, bool caseSensitive, bool wholeWord, int commandOrdinal)
{
    cancel();
    m_error = HistorySearchHandle::patternError(query, regex, caseSensitive, wholeWord);
    if (!m_error.isEmpty() || commandOrdinal < 1 || commandOrdinal > 100) { Q_EMIT changed(); return false; }
    m_mapped = true; m_regex = regex; m_case = caseSensitive; m_word = wholeWord;
    m_commandOrdinal = commandOrdinal;
    return begin(manager, scope, allWindows, query);
}
bool WorkspaceHistorySearch::begin(WindowManager *manager, TabModel *scope, bool allWindows, const QString &query)
{
    if (!manager || (!allWindows && !scope) || query.isEmpty() || query.size() > 256 ||
        std::any_of(query.cbegin(), query.cend(), [](QChar c) { return c.category() == QChar::Other_Control; })) return false;
    m_manager = manager;
    m_query = query;
    m_started = true;
    for (const auto &target : manager->historySearchTargets(allWindows ? nullptr : scope)) {
        auto *session = target.first.data();
        if (!eligible(session)) { ++m_initialExcluded; continue; }
        auto item = std::make_unique<Entry>();
        item->session = session;
        item->id = session->id().toString(QUuid::WithoutBraces);
        item->window = target.second;
        auto *entry = item.get();
        m_entries.push_back(std::move(item));
        // Removal of sensitive results is synchronous, even when the other
        // pane is in another window or becomes private while a scan is idle.
        const auto privacy = [this, entry] {
            if (entry->state != Entry::Excluded && !eligible(entry->session)) discard(*entry);
        };
        m_connections.push_back(connect(session, &TerminalSession::privatePaneChanged, this, privacy));
        m_connections.push_back(connect(session, &Session::alternateScreenChanged, this, privacy));
        m_connections.push_back(connect(session, &QObject::destroyed, this, [this, entry] {
            if (entry->state != Entry::Excluded) discard(*entry);
        }));
        m_connections.push_back(connect(session->events(), &SessionEvents::historyChanged, this, [this, entry] {
            if (entry->state == Entry::Excluded || entry->state == Entry::Failed) return;
            const bool wasComplete = entry->state == Entry::Complete;
            entry->state = Entry::Pending;
            entry->dirty = true;
            if (m_mapped) entry->search.reset();
            entry->count = 0;
            if (wasComplete) Q_EMIT changed();
            schedule();
        }));
    }
    Q_EMIT changed();
    schedule();
    return true;
}

void WorkspaceHistorySearch::advance()
{
    if (!m_manager) { cancel(); return; }
    using Status = HistorySearchHandle::Status;
    QElapsedTimer budget;
    budget.start();
    // Round-robin one native feed/tick per pane per pass. Never wait for a
    // busy pane before beginning work on the other windows.
    for (size_t visited = 0; visited < m_entries.size() && (visited == 0 || budget.elapsed() < 6); ++visited) {
        auto &entry = *m_entries[m_cursor++ % m_entries.size()];
        if (entry.state != Entry::Pending) continue;
        if (!eligible(entry.session)) { discard(entry); continue; }
        if (!entry.search) {
            entry.search = m_mapped
                ? std::make_unique<HistorySearchHandle>(entry.session, m_query, m_regex, m_case, m_word, m_commandOrdinal)
                : std::make_unique<HistorySearchHandle>(entry.session, m_query);
            if (!entry.search || !entry.search->isValid()) {
                entry.search.reset();
                entry.state = Entry::Failed;
                continue;
            }
            entry.dirty = true;
        }
        auto status = entry.search->status();
        if (entry.dirty || status == Status::FeedRequired) {
            entry.dirty = false;
            status = entry.search->feed();
        } else if (status == Status::Running) {
            status = entry.search->tick();
        }
        if (status == Status::Error) {
            entry.search.reset();
            entry.state = Entry::Failed;
        } else if (status == Status::Complete) {
            if (entry.search->status() == Status::Complete) {
                entry.count = entry.search->count();
                entry.state = Entry::Complete;
            }
        }
    }
    Q_EMIT changed();
    schedule();
}

QString WorkspaceHistorySearch::preview(const QString &id, int index) const
{
    for (const auto &entry : m_entries) {
        if (entry->id == id && entry->state == Entry::Complete && !entry->dirty && entry->search
            && eligible(entry->session) && m_manager && m_manager->historySearchContains(entry->session))
            return entry->search->preview(index);
    }
    return {};
}
bool WorkspaceHistorySearch::selectIndex(const QString &id, int index)
{
    for (const auto &entry : m_entries) {
        if (entry->id == id && entry->state == Entry::Complete && !entry->dirty && entry->search
            && eligible(entry->session) && m_manager && m_manager->historySearchContains(entry->session))
            return entry->search->selectIndex(index) && entry->search->applySelection();
    }
    return false;
}

bool WorkspaceHistorySearch::selectMatch(const QString &id, bool newest)
{
    if (!m_manager) return false;
    for (auto &entry : m_entries) {
        if (entry->id != id || entry->state != Entry::Complete || !entry->search || entry->count == 0 ||
            !eligible(entry->session) || !m_manager->historySearchContains(entry->session)) continue;
        // A native search may require a feed after a viewport change. Do not
        // claim the old count/anchor if its live state has become invalid.
        if (entry->dirty || entry->search->status() != HistorySearchHandle::Status::Complete) return false;
        if (!entry->search->select(newest)) return false;
        return eligible(entry->session) && entry->search->applySelection();
    }
    return false;
}
}
