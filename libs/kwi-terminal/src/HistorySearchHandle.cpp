// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: LGPL-2.1-only OR LGPL-3.0-only OR LicenseRef-KDE-Accepted-LGPL
#include "HistorySearchHandle.h"
#include "Session.h"
#include <Search.h>
#include <Terminal.h>
#include <QPointer>

namespace Kwi {
namespace {
HistorySearchHandle::Status convert(GhosttyQt::Search::Status status)
{
    using S = GhosttyQt::Search::Status;
    using D = HistorySearchHandle::Status;
    switch (status) {
    case S::Running: return D::Running;
    case S::FeedRequired: return D::FeedRequired;
    case S::Complete: return D::Complete;
    case S::Error: return D::Error;
    }
    return D::Error;
}
}
class HistorySearchHandle::Private {
public:
    QPointer<Session> session;
    QPointer<GhosttyQt::Terminal> terminal;
    std::unique_ptr<GhosttyQt::Search> search;
};

HistorySearchHandle::HistorySearchHandle(Session *session, const QString &query) : d(std::make_unique<Private>())
{
    d->session = session;
    d->terminal = session ? session->terminal() : nullptr;
    if (d->terminal && !query.isEmpty()) {
        d->search = d->terminal->createSearch();
        if (!d->search || !d->search->isValid() || !d->search->setNeedle(query)) d->search.reset();
    }
}
HistorySearchHandle::~HistorySearchHandle() = default;
bool HistorySearchHandle::isValid() const { return d->search && d->session && d->terminal && d->session->terminal() == d->terminal; }
HistorySearchHandle::Status HistorySearchHandle::status() const { return isValid() ? convert(d->search->results().status) : Status::Error; }
qsizetype HistorySearchHandle::count() const { return isValid() ? d->search->results().totalMatches : 0; }
HistorySearchHandle::Status HistorySearchHandle::feed() { return isValid() ? convert(d->search->feed()) : Status::Error; }
HistorySearchHandle::Status HistorySearchHandle::tick() { return isValid() ? convert(d->search->tick()) : Status::Error; }
bool HistorySearchHandle::select(bool newest) { return isValid() && d->search->select(newest); }
bool HistorySearchHandle::applySelection() { return isValid() && d->search->applySelection(); }
}
