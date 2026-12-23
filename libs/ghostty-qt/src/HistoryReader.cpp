// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: LGPL-2.1-only OR LGPL-3.0-only OR LicenseRef-KDE-Accepted-LGPL

#include "HistoryReader.h"
#include "HistoryReader_p.h"

#include <QScopeGuard>
#include <QThread>
#include <algorithm>
#include <array>
#include <ghostty/vt.h>
#include <limits>
#include <utility>

namespace GhosttyQt
{
namespace
{
constexpr uint32_t rowsPerChunk{64};
constexpr qsizetype bytesPerChunk{64 * 1024};

GhosttyPoint point(uint16_t column, uint32_t row)
{
    return {GHOSTTY_POINT_TAG_SCREEN, {.coordinate = {column, row}}};
}

bool append(void *context, const uint8_t *bytes, size_t size)
{
    auto &output = *static_cast<QByteArray *>(context);

    if (size > size_t(std::numeric_limits<qsizetype>::max() - output.size())) {
        return false;
    }

    output.append(reinterpret_cast<const char *>(bytes), qsizetype(size));

    return true;
}
}

HistoryReader::HistoryReader()
    : d{std::make_unique<Private>()}
{
}

HistoryReader::~HistoryReader()
{
    ghostty_tracked_grid_ref_free(d->next);
    ghostty_tracked_grid_ref_free(d->end);
}

bool HistoryReader::Private::initialize(uint32_t maxRows)
{
    GhosttyTerminalScrollbar scrollbar{};
    const GhosttyTerminalData keys[] = {GHOSTTY_TERMINAL_DATA_COLS, GHOSTTY_TERMINAL_DATA_ACTIVE_SCREEN, GHOSTTY_TERMINAL_DATA_SCROLLBAR};
    void *values[] = {&columns, &screen, &scrollbar};
    QObject::connect(owner, &Terminal::geometryChanged, &context, [this] {
        resized = true;
    });

    if (ghostty_terminal_get_multi(terminal, std::size(keys), keys, values, nullptr) != GHOSTTY_SUCCESS || columns == 0
        || scrollbar.total == 0 || scrollbar.total > std::numeric_limits<uint32_t>::max()) {
        return false;
    }
    const auto total = uint32_t(scrollbar.total);
    const auto start = maxRows && total > maxRows ? total - maxRows : 0u;
    return ghostty_terminal_grid_ref_track(terminal, point(0, start), &next) == GHOSTTY_SUCCESS
        && ghostty_terminal_grid_ref_track(terminal, point(columns - 1, total - 1), &end) == GHOSTTY_SUCCESS;
}

void HistoryReader::Private::drain(QByteArray &output)
{
    const auto repeat = [&output](qsizetype &remaining, char value) {
        const auto count = std::min(remaining, bytesPerChunk - output.size());
        output.append(count, value);
        remaining -= count;
    };
    repeat(outputLines, '\n');
    repeat(outputSpaces, ' ');
    const auto count = std::min(outputText.size() - outputOffset, bytesPerChunk - output.size());
    output.append(outputText.constData() + outputOffset, count);
    outputOffset += count;

    if (outputOffset == outputText.size()) {
        outputText.clear();
        outputOffset = 0;
    }
}

bool HistoryReader::Private::drained() const
{
    return outputLines == 0 && outputSpaces == 0 && outputText.isEmpty();
}

bool HistoryReader::Private::formatRow(GhosttyFormatter formatter, GhosttyGridRef reference)
{
    GhosttySelection selection{reference, reference, false};
    GhosttyRow row{};
    bool wrapped{false};
    bool continuation{false};

    if (ghostty_terminal_selection_adjust(terminal, &selection, GHOSTTY_SELECTION_ADJUST_END_OF_LINE) != GHOSTTY_SUCCESS
        || ghostty_grid_ref_row(&reference, &row) != GHOSTTY_SUCCESS || ghostty_row_get(row, GHOSTTY_ROW_DATA_WRAP, &wrapped) != GHOSTTY_SUCCESS
        || ghostty_row_get(row, GHOSTTY_ROW_DATA_WRAP_CONTINUATION, &continuation) != GHOSTTY_SUCCESS) {
        return false;
    }

    const bool trim{false};

    if (ghostty_formatter_set(formatter, GHOSTTY_FORMATTER_OPT_TRIM, &trim) != GHOSTTY_SUCCESS
        || ghostty_formatter_set(formatter, GHOSTTY_FORMATTER_OPT_SELECTION, &selection) != GHOSTTY_SUCCESS
        || ghostty_formatter_format(formatter, {append, &outputText}) != GHOSTTY_SUCCESS) {
        return false;
    }

    if (outputText.isEmpty()) {
        ++pendingLines;

        return true;
    }

    // Ghostty trims the whole grapheme when a space carries combining marks.
    bool graphemes{false};
    ghostty_row_get(row, GHOSTTY_ROW_DATA_GRAPHEME, &graphemes);

    if (graphemes && outputText.contains(' ')) {
        outputText.clear();

        if (ghostty_formatter_set(formatter, GHOSTTY_FORMATTER_OPT_TRIM, nullptr) != GHOSTTY_SUCCESS
            || ghostty_formatter_format(formatter, {append, &outputText}) != GHOSTTY_SUCCESS) {
            return false;
        }
    } else {
        while (outputText.endsWith(' ')) {
            outputText.chop(1);
        }
    }

    outputLines = std::exchange(pendingLines, wrapped ? 0 : 1);

    if (!continuation) {
        pendingSpaces = 0;
    }

    // Count trailing spaces across soft wraps, excluding wide character spacers.
    int rowWidth{columns};
    int previous{columns};

    while (selection.end.x < previous) {
        previous = selection.end.x;
        GhosttyCell cell{};
        GhosttyCellWide wide{};
        uint32_t codepoint{0};
        const GhosttyCellData keys[] = {GHOSTTY_CELL_DATA_WIDE, GHOSTTY_CELL_DATA_CODEPOINT};
        void *values[] = {&wide, &codepoint};

        if (ghostty_grid_ref_cell(&selection.end, &cell) != GHOSTTY_SUCCESS
            || ghostty_cell_get_multi(cell, std::size(keys), keys, values, nullptr) != GHOSTTY_SUCCESS)
            return false;

        if (wide == GHOSTTY_CELL_WIDE_SPACER_HEAD)
            --rowWidth;

        if (outputText.isEmpty()) {
            pendingSpaces += rowWidth;
            return true;
        }

        if (codepoint && codepoint != ' ') {
            outputSpaces = pendingSpaces;
            pendingSpaces = rowWidth - selection.end.x - (wide == GHOSTTY_CELL_WIDE_WIDE ? 2 : 1);
            return true;
        }

        if (ghostty_terminal_selection_adjust(terminal, &selection, GHOSTTY_SELECTION_ADJUST_LEFT) != GHOSTTY_SUCCESS)
            return false;
    }

    return false;
}

std::expected<HistoryReader::Chunk, HistoryReader::Error> HistoryReader::read()
{
    if (!d->owner) {
        return std::unexpected(Error::TerminalUnavailable);
    }

    Q_ASSERT(QThread::currentThread() == d->owner->thread());

    Chunk chunk;
    d->drain(chunk.bytes);

    if (d->finished || chunk.bytes.size() == bytesPerChunk) {
        chunk.finished = d->finished && d->drained();

        return chunk;
    }

    const auto columns = d->columns;
    GhosttyTerminalScreen screen{};
    GhosttyPointCoordinate next{};
    GhosttyPointCoordinate end{};

    if (d->resized || ghostty_terminal_get(d->terminal, GHOSTTY_TERMINAL_DATA_ACTIVE_SCREEN, &screen) != GHOSTTY_SUCCESS || screen != d->screen
        || ghostty_tracked_grid_ref_point(d->next, GHOSTTY_POINT_TAG_SCREEN, &next) != GHOSTTY_SUCCESS
        || ghostty_tracked_grid_ref_point(d->end, GHOSTTY_POINT_TAG_SCREEN, &end) != GHOSTTY_SUCCESS || next.y > end.y) {
        return std::unexpected(Error::HistoryChanged);
    }

    const uint32_t count{std::min({rowsPerChunk, uint32_t(bytesPerChunk / columns), end.y - next.y + 1})};
    const uint32_t last{next.y + count - 1};
    std::array<GhosttyGridRef, rowsPerChunk> references{};
    GhosttySelection cursor{};

    if (ghostty_terminal_grid_ref(d->terminal, point(0, last), &cursor.end) != GHOSTTY_SUCCESS) {
        return std::unexpected(Error::HistoryChanged);
    }

    cursor.start = cursor.end;

    // Walk physical rows, including blanks, without a scrollback lookup for each row.
    for (uint32_t i{count}; i > 0; --i) {
        references[i - 1] = cursor.end;

        if (i > 1 && ghostty_terminal_selection_adjust(d->terminal, &cursor, GHOSTTY_SELECTION_ADJUST_UP) != GHOSTTY_SUCCESS) {
            return std::unexpected(Error::HistoryChanged);
        }
    }

    GhosttyFormatter formatter{nullptr};

    if (ghostty_formatter_terminal_new(nullptr, &formatter, d->terminal) != GHOSTTY_SUCCESS) {
        return std::unexpected(Error::FormattingFailed);
    }

    const auto cleanup = qScopeGuard([formatter] {
        ghostty_formatter_free(formatter);
    });

    uint32_t consumed{0};

    for (; consumed < count; ++consumed) {
        if (!d->formatRow(formatter, references[consumed])) {
            return std::unexpected(Error::FormattingFailed);
        }

        d->drain(chunk.bytes);

        if (chunk.bytes.size() == bytesPerChunk) {
            ++consumed;
            break;
        }
    }

    d->finished = next.y + consumed - 1 == end.y;

    if (!d->finished && ghostty_tracked_grid_ref_set(d->next, d->terminal, point(0, next.y + consumed)) != GHOSTTY_SUCCESS) {
        return std::unexpected(Error::HistoryChanged);
    }

    chunk.finished = d->finished && d->drained();

    return chunk;
}
}
