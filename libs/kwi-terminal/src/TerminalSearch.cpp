// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: LGPL-2.1-only OR LGPL-3.0-only OR LicenseRef-KDE-Accepted-LGPL

#include "TerminalSearch.h"
#include "HistorySearchHandle.h"
#include "Session.h"
#include "SessionEvents_p.h"
#include <KLocalizedString>

namespace Kwi
{
struct TerminalSearch::FilteredSearch {
    QString query;
    bool regex, caseSensitive, wholeWord, latestCommand;
    std::unique_ptr<HistorySearchHandle> scan{};
    qsizetype index{-1};
};

TerminalSearch::TerminalSearch(QObject *parent)
    : QObject{parent}
{
    m_stepTimer.setSingleShot(true);
    connect(&m_stepTimer, &QTimer::timeout, this, &TerminalSearch::advance);
}

TerminalSearch::~TerminalSearch() = default;

void TerminalSearch::setSession(Session *session)
{
    reset();
    disconnect(m_changedConnection);
    m_session = session;

    if (session) {
        m_changedConnection = connect(session->events(), &SessionEvents::historyChanged, this, &TerminalSearch::requestFeed);
    }

    setStatus({}, false);
}

void TerminalSearch::find(const QString &query, bool forward)
{
    if (query.isEmpty()) {
        clear();

        return;
    }

    if (!m_session || !m_session->terminal()) {
        return;
    }

    if (m_filtered) clear();
    if (!m_search) {
        m_search = m_session->terminal()->createSearch();
    }

    if (!m_search || !m_search->setNeedle(query)) {
        fail();

        return;
    }

    m_navigation = forward;

    if (!m_stepTimer.isActive()) {
        m_stepTimer.start();
    }

    setStatus(m_status, true, m_matchCount);
}

void TerminalSearch::findFiltered(const QString &query, bool forward, bool regex, bool caseSensitive, bool wholeWord, bool latestCommand)
{
    if (query.isEmpty() || !(regex || caseSensitive || wholeWord || latestCommand)) {
        find(query, forward);
        return;
    }
    if (!m_session || !m_session->terminal()) return;
    if (!m_filtered || m_filtered->query != query || m_filtered->regex != regex || m_filtered->caseSensitive != caseSensitive
        || m_filtered->wholeWord != wholeWord || m_filtered->latestCommand != latestCommand) {
        reset();
        m_session->terminal()->clearSelection();
        const auto error = query.size() > 256 ? i18n("Use at most 256 characters")
                                              : HistorySearchHandle::patternError(query, regex, caseSensitive, wholeWord);
        if (!error.isEmpty()) {
            setStatus(query.size() > 256 ? error : i18n("Invalid pattern: %1", error), false);
            Q_EMIT matchesChanged();
            return;
        }
        m_filtered = std::make_unique<FilteredSearch>(FilteredSearch{query, regex, caseSensitive, wholeWord, latestCommand});
        setStatus(i18n("Searching…"), true);
    }
    m_navigation = forward;
    m_stepTimer.start(0);
}

void TerminalSearch::advanceFiltered()
{
    auto &filter = *m_filtered;
    if (!filter.scan) {
        filter.scan = std::make_unique<HistorySearchHandle>(m_session, filter.query, filter.regex,
                                                           filter.caseSensitive, filter.wholeWord, filter.latestCommand ? 1 : 0);
        if (!filter.scan->isValid() && filter.latestCommand) {
            m_navigation.reset();
            setStatus(i18n("No marked command output"), false);
            Q_EMIT matchesChanged();
            return;
        }
    }

    const auto status = filter.scan->tick();
    if (status == HistorySearchHandle::Status::Error) {
        fail();
        return;
    }
    if (status != HistorySearchHandle::Status::Complete) {
        m_stepTimer.start(0);
        return;
    }

    const auto count = filter.scan->count();
    const bool navigate = count && m_navigation.has_value();
    if (navigate) {
        // Forward starts at the newest match, consistent with plain Find.
        filter.index = *m_navigation ? (filter.index < 0 ? count - 1 : (filter.index + count - 1) % count)
                                     : (filter.index + 1) % count;
        if (!filter.scan->selectIndex(filter.index) || !filter.scan->applySelection()) {
            fail();
            return;
        }
    }
    m_navigation.reset();
    auto text = !count ? i18n("No matches") : filter.index < 0 ? i18np("%1 match", "%1 matches", count)
                                                                : i18n("%1 of %2", count - filter.index, count);
    if (filter.scan->limited()) text = i18n("%1 (partial results)", text);
    setStatus(text, false, count);
    if (navigate) Q_EMIT matchApplied();
    Q_EMIT matchesChanged();
}

void TerminalSearch::clear()
{
    reset();
    setStatus({}, false);
    Q_EMIT matchesChanged();
}

void TerminalSearch::reset()
{
    m_stepTimer.stop();
    m_stepTimer.setInterval(0);
    m_filtered.reset();
    m_search.reset();
    m_navigation.reset();
    m_feedPending = false;
}

QString TerminalSearch::status() const
{
    return m_status;
}

bool TerminalSearch::isBusy() const
{
    return m_busy;
}

qsizetype TerminalSearch::matchCount() const
{
    return m_matchCount;
}

QRegion TerminalSearch::viewportMatches(bool viewportChanged)
{
    if (!m_search)
        return {};

    // Refresh viewport matches on scroll as well as on output changes.
    if (m_feedPending || viewportChanged || m_search->results().status == GhosttyQt::Search::Status::FeedRequired) {
        m_feedPending = false;

        if (m_search->feed() == GhosttyQt::Search::Status::Error) {
            fail();

            return {};
        }
    }

    const auto matches = m_search->viewportMatches();

    if (!matches) {
        fail();

        return {};
    }

    return *matches;
}

void TerminalSearch::setStatus(const QString &statusText, bool busy, qsizetype matches)
{
    if (m_status == statusText && m_busy == busy && m_matchCount == matches) {
        return;
    }

    m_status = statusText;
    m_busy = busy;
    m_matchCount = matches;

    Q_EMIT statusChanged();
}

void TerminalSearch::requestFeed()
{
    if (m_filtered) {
        // History coordinates may shift on output, reflow or scrollback pruning.
        // Never navigate stale positions. Refresh counts after a brief quiet period
        // without jumping away from a manually scrolled viewport.
        m_filtered->scan.reset();
        m_filtered->index = -1;
        m_stepTimer.start(120);
        setStatus(i18n("Updating…"), true);
        return;
    }
    if (!m_search) {
        return;
    }

    m_feedPending = true;

    if (!m_stepTimer.isActive()) {
        m_stepTimer.start();
    }
}

void TerminalSearch::advance()
{
    if (!m_session || !m_session->terminal()) {
        clear();

        return;
    }

    if (m_filtered) {
        advanceFiltered();
        return;
    }
    if (!m_search) return;
    using Status = GhosttyQt::Search::Status;
    auto searchStatus = m_search->results().status;

    if (m_feedPending || searchStatus == Status::FeedRequired) {
        m_feedPending = false;
        searchStatus = m_search->feed();
    }

    if (searchStatus == Status::Running) {
        searchStatus = m_search->tick();
    }

    if (searchStatus == Status::Error) {
        fail();

        return;
    }

    auto results = m_search->results();
    bool applied{false};

    if (m_navigation && (results.totalMatches > 0 || searchStatus == Status::Complete)) {
        if (results.totalMatches > 0 && !m_search->select(*m_navigation)) {
            fail();

            return;
        }

        applied = m_search->applySelection();

        if (!applied) {
            fail();

            return;
        }

        m_navigation.reset();
        results = m_search->results();
        searchStatus = results.status;
    }

    if (searchStatus == Status::Error) {
        fail();

        return;
    }

    const bool busy{searchStatus != Status::Complete};
    const bool awaitingResults{busy && results.totalMatches == 0};
    QString text;

    if (awaitingResults) {
        text = m_status;
    } else if (results.totalMatches == 0) {
        text = i18n("No matches");
    } else if (results.selectedIndex) {
        text = i18n("%1 of %2", *results.selectedIndex + 1, results.totalMatches);
    } else {
        text = i18np("%1 match", "%1 matches", results.totalMatches);
    }

    if (busy && !m_stepTimer.isActive()) {
        m_stepTimer.start();
    }

    setStatus(text, busy, awaitingResults ? m_matchCount : results.totalMatches);

    if (applied) {
        Q_EMIT matchApplied();
    }

    Q_EMIT matchesChanged();
}

void TerminalSearch::fail()
{
    reset();
    setStatus(i18n("Could not search terminal history"), false);
    Q_EMIT matchesChanged();
}
}
