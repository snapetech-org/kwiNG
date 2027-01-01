// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: LGPL-2.1-only OR LGPL-3.0-only OR LicenseRef-KDE-Accepted-LGPL
#include "HistorySearchHandle.h"
#include "Session.h"
#include <Search.h>
#include <Terminal.h>
#include <QPointer>
#include <QElapsedTimer>
#include <QRegularExpression>
#include <QPoint>

namespace Kwi {
namespace {
QRegularExpression expression(const QString &query, bool regex, bool caseSensitive, bool wholeWord)
{
    QString pattern = regex ? query : QRegularExpression::escape(query);
    if (wholeWord) pattern = QStringLiteral("\\b(?:") + pattern + QStringLiteral(")\\b");
    // Hard per-match work limits; regexes are evaluated over logical lines.
    return QRegularExpression(QStringLiteral("(*LIMIT_MATCH=100000)(*LIMIT_DEPTH=1000)") + pattern,
        QRegularExpression::UseUnicodePropertiesOption
        | (caseSensitive ? QRegularExpression::NoPatternOption : QRegularExpression::CaseInsensitiveOption));
}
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
    struct Hit { QPoint first; QPoint last; QString preview; };
    QVector<Hit> hits;
    QRegularExpression pattern;
    QString line;
    QVector<QPoint> starts, ends;
    int row{}, rows{};
    std::optional<std::pair<QPoint,QPoint>> commandRange;
    bool mapped{}, truncated{}, skipping{};
    Status scan{Status::Error};
    qsizetype selected{-1};

    Status step()
    {
        if (scan != Status::Running) return scan;
        QElapsedTimer timer;
        timer.start();
        // Bound each UI-thread slice by elapsed time. A second, fixed row cap
        // made sparse long histories spend most of their time waiting for the
        // next timer even when row extraction was cheap.
        for (int n = 0; row < rows && (n == 0 || timer.elapsed() < 4); ++n, ++row) {
            const auto physical = terminal->historyGridRow(row);
            if (!physical) return scan = Status::Error;
            if (!skipping && line.size() + physical->text.size() <= 65536) {
                for (qsizetype i = 0; i < physical->text.size(); ++i) {
                    if (commandRange && ((row==commandRange->first.y() && physical->firstColumns[i]<commandRange->first.x())
                        || (row==commandRange->second.y() && physical->lastColumns[i]>commandRange->second.x())))continue;
                    line += physical->text[i];
                    starts.append({physical->firstColumns[i], row});
                    ends.append({physical->lastColumns[i], row});
                }
            } else {
                skipping = truncated = true;
                line.clear(); starts.clear(); ends.clear();
            }
            if (physical->wraps && row + 1 < rows) continue;
            if (!skipping) {
                auto matches = pattern.globalMatch(line);
                while (matches.hasNext()) {
                    const auto match = matches.next();
                    if (!match.isValid()) { truncated = true; break; }
                    if (!match.hasMatch() || match.capturedLength() == 0) continue;
                    if (hits.size() >= 50000) { truncated = true; return scan = Status::Complete; }
                    const auto start = match.capturedStart(), end = match.capturedEnd();
                    const auto left = qMax(qsizetype(0), start - 40);
                    const auto right = qMin(line.size(), end + 40);
                    // A bounded plain-text context; only exact cell positions
                    // are used for navigation.
                    const auto snippet = (left > 0 ? QStringLiteral("…") : QString())
                        + line.mid(left, qMin(qsizetype(120), right - left))
                        + (right < line.size() || right - left > 120 ? QStringLiteral("…") : QString());
                    hits.append({starts.at(start), ends.at(end - 1), snippet});
                }
                if (!matches.isValid()) truncated = true;
            }
            skipping = false;
            line.clear(); starts.clear(); ends.clear();
        }
        if (row >= rows) scan = Status::Complete;
        return scan;
    }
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
HistorySearchHandle::HistorySearchHandle(Session *session, const QString &query, bool regex, bool caseSensitive, bool wholeWord, int commandOrdinal)
    : d(std::make_unique<Private>())
{
    d->session = session;
    d->terminal = session ? session->terminal() : nullptr;
    d->mapped = true;
    d->pattern = expression(query, regex, caseSensitive, wholeWord);
    d->rows = d->terminal ? d->terminal->historyGridRows() : 0;
    if (commandOrdinal > 0 && d->terminal) {
        d->commandRange=d->terminal->latestCommandRange(commandOrdinal);
        if(!d->commandRange)return;
        d->row=d->commandRange->first.y();
        d->rows=qMin(d->rows,d->commandRange->second.y()+1);
    }
    if (d->rows > 0 && !query.isEmpty() && d->pattern.isValid()) d->scan = Status::Running;
}
QString HistorySearchHandle::patternError(const QString &query, bool regex, bool caseSensitive, bool wholeWord)
{
    const auto compiled = expression(query, regex, caseSensitive, wholeWord);
    return compiled.isValid() ? QString() : compiled.errorString();
}
bool HistorySearchHandle::limited() const { return d->mapped && d->truncated; }
QString HistorySearchHandle::preview(qsizetype index) const
{
    return isValid() && d->mapped && d->scan == Status::Complete && index >= 0 && index < d->hits.size()
        ? d->hits.at(index).preview : QString();
}
bool HistorySearchHandle::selectIndex(qsizetype index)
{
    if (!isValid() || !d->mapped || d->scan != Status::Complete || index < 0 || index >= d->hits.size()) return false;
    d->selected = index;
    return true;
}
HistorySearchHandle::~HistorySearchHandle() = default;
bool HistorySearchHandle::isValid() const { return (d->mapped ? d->scan != Status::Error : bool(d->search)) && d->session && d->terminal && d->session->terminal() == d->terminal; }
HistorySearchHandle::Status HistorySearchHandle::status() const { return isValid() ? (d->mapped ? d->scan : convert(d->search->results().status)) : Status::Error; }
qsizetype HistorySearchHandle::count() const { return isValid() ? (d->mapped ? d->hits.size() : d->search->results().totalMatches) : 0; }
HistorySearchHandle::Status HistorySearchHandle::feed() { return isValid() ? (d->mapped ? d->step() : convert(d->search->feed())) : Status::Error; }
HistorySearchHandle::Status HistorySearchHandle::tick() { return isValid() ? (d->mapped ? d->step() : convert(d->search->tick())) : Status::Error; }
bool HistorySearchHandle::select(bool newest) { return isValid() && (d->mapped ? selectIndex(newest ? d->hits.size() - 1 : 0) : d->search->select(newest)); }
bool HistorySearchHandle::applySelection() { return isValid() && (d->mapped ? d->selected >= 0 && d->selected < d->hits.size()
        && d->terminal->selectHistoryGrid(d->hits.at(d->selected).first, d->hits.at(d->selected).last)
        : d->search->applySelection()); }
}
