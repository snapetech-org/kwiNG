// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: LGPL-2.1-only OR LGPL-3.0-only OR LicenseRef-KDE-Accepted-LGPL

#include "Terminal.h"
#include "HistoryReader.h"
#include "LegacyGraphics.h"
#include "HistoryReader_p.h"
#include "QtInput_p.h"
#include "Search.h"
#include "Search_p.h"

#include <ghostty/vt.h>

#include <QBuffer>
#include <QByteArray>
#include <QChar>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QHash>
#include <QImageReader>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QMimeData>
#include <QSet>
#include <QStringView>
#include <QThread>
#include <QTimer>
#include <QUtf8StringView>
#include <QVector>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <limits>
#include <mutex>
#include <optional>
#include <utility>

namespace GhosttyQt
{
namespace
{
template<typename T, auto Free>
class Handle
{
public:
    ~Handle()
    {
        if (value)
            Free(value);
    }

    Handle() = default;
    Handle(const Handle &) = delete;
    Handle &operator=(const Handle &) = delete;
    operator T() const
    {
        return value;
    }

    T *out()
    {
        return &value;
    }

    T value{nullptr};
};

constexpr size_t ImageLimit = 64 * 1024 * 1024;
constexpr size_t SharedSixelPalettePixelLimit = 64 * 1024 * 1024;
constexpr quint32 FirstSharedSixelImageId = 0x80000000u;
constexpr uint32_t WordSeparators[]{0, ' ', '\t', '!', '"', '$', '\'', '(', ')', '*', ',', ';', '<', '>', '[', '\\', ']', '^', '`', '{', '|', '}', U'\u2502'};

struct SharedSixelRaster {
    quint64 imageGeneration{};
    QSize size;
    QByteArray palettePixels;
    std::optional<LegacyGraphics::SixelPalette> appliedPalette;
    quint64 remappedImageRevision{};
};

struct CellBitField {
    int lsb{0};
    int width{0};
    quint64 mask{0};

    CellBitField() = default;
    CellBitField(int fieldLsb, int fieldWidth)
        : lsb{fieldLsb}
        , width{fieldWidth}
        , mask{fieldWidth <= 0        ? 0
                   : fieldWidth >= 64 ? std::numeric_limits<quint64>::max()
                                      : (quint64{1} << fieldWidth) - 1}
    {
    }

    quint64 value(GhosttyCell cell) const
    {
        return (cell >> lsb) & mask;
    }
};

struct CellLayout {
    CellBitField contentTag;
    CellBitField codepoint;
    CellBitField wide;
    CellBitField semanticContent;
    quint64 codepointTag{0};
    quint64 codepointGraphemeTag{0};
    quint64 backgroundPaletteTag{0};
    quint64 backgroundRgbTag{0};
    quint64 narrowWidth{0};
    quint64 wideWidth{0};
    quint64 promptContent{0};
    bool valid{false};
};

const CellLayout &cellLayout()
{
    static const CellLayout layout{[] {
        CellLayout result;
        const char *manifest{ghostty_type_json()};

        if (!manifest)
            return result;

        const QJsonDocument document{QJsonDocument::fromJson(QByteArray{manifest})};

        if (!document.isObject())
            return result;

        const auto types = document.object().value(QStringLiteral("types")).toObject();
        const auto cellBits = types.value(QStringLiteral("GhosttyCell")).toObject().value(QStringLiteral("bits")).toObject();
        const auto contentField = cellBits.value(QStringLiteral("content")).toObject();
        const auto contentArms = contentField.value(QStringLiteral("arms")).toObject();
        const auto codepointField =
            contentArms.value(QStringLiteral("CODEPOINT")).toObject().value(QStringLiteral("bits")).toObject().value(QStringLiteral("codepoint")).toObject();
        const auto codepointGraphemeField = contentArms.value(QStringLiteral("CODEPOINT_GRAPHEME"))
                                                .toObject()
                                                .value(QStringLiteral("bits"))
                                                .toObject()
                                                .value(QStringLiteral("codepoint"))
                                                .toObject();
        const auto tagValues = types.value(QStringLiteral("GhosttyCellContentTag")).toObject().value(QStringLiteral("values")).toObject();
        const auto widthValues = types.value(QStringLiteral("GhosttyCellWide")).toObject().value(QStringLiteral("values")).toObject();
        const auto semanticValues = types.value(QStringLiteral("GhosttyCellSemanticContent")).toObject().value(QStringLiteral("values")).toObject();
        const auto field = [](const QJsonObject &object) {
            return CellBitField{object.value(QStringLiteral("lsb")).toInt(-1), object.value(QStringLiteral("width")).toInt(-1)};
        };

        const int contentLsb{contentField.value(QStringLiteral("lsb")).toInt(-1)};
        const auto codepointBits = field(codepointField);
        const auto codepointGraphemeBits = field(codepointGraphemeField);

        if (contentLsb < 0 || contentLsb >= 64 || codepointBits.lsb < 0 || codepointBits.lsb >= 64 || codepointBits.width <= 0
            || codepointBits.width > 64 - codepointBits.lsb || codepointGraphemeBits.lsb != codepointBits.lsb
            || codepointGraphemeBits.width != codepointBits.width)
            return result;

        const int codepointLsb{contentLsb + codepointBits.lsb};
        if (codepointLsb >= 64 || codepointBits.width > 64 - codepointLsb)
            return result;

        result.contentTag = field(cellBits.value(QStringLiteral("content_tag")).toObject());
        result.codepoint = {codepointLsb, codepointBits.width};
        result.wide = field(cellBits.value(QStringLiteral("wide")).toObject());
        result.semanticContent = field(cellBits.value(QStringLiteral("semantic_content")).toObject());
        const int codepointTag{tagValues.value(QStringLiteral("CODEPOINT")).toInt(-1)};
        const int codepointGraphemeTag{tagValues.value(QStringLiteral("CODEPOINT_GRAPHEME")).toInt(-1)};
        const int backgroundPaletteTag{tagValues.value(QStringLiteral("BG_COLOR_PALETTE")).toInt(-1)};
        const int backgroundRgbTag{tagValues.value(QStringLiteral("BG_COLOR_RGB")).toInt(-1)};
        const int narrowWidth{widthValues.value(QStringLiteral("NARROW")).toInt(-1)};
        const int wideWidth{widthValues.value(QStringLiteral("WIDE")).toInt(-1)};
        const int promptContent{semanticValues.value(QStringLiteral("PROMPT")).toInt(-1)};

        if (codepointTag < 0 || codepointGraphemeTag < 0 || backgroundPaletteTag < 0 || backgroundRgbTag < 0 || narrowWidth < 0 || wideWidth < 0
            || promptContent < 0)
            return result;

        result.codepointTag = quint64(codepointTag);
        result.codepointGraphemeTag = quint64(codepointGraphemeTag);
        result.backgroundPaletteTag = quint64(backgroundPaletteTag);
        result.backgroundRgbTag = quint64(backgroundRgbTag);
        result.narrowWidth = quint64(narrowWidth);
        result.wideWidth = quint64(wideWidth);
        result.promptContent = quint64(promptContent);
        const auto validField = [](CellBitField bitField) {
            return bitField.lsb >= 0 && bitField.lsb < 64 && bitField.width > 0 && bitField.width <= 64 - bitField.lsb;
        };
        const auto fits = [](quint64 value, const CellBitField &bitField) {
            return value <= bitField.mask;
        };
        result.valid = validField(result.contentTag) && validField(result.codepoint) && validField(result.wide) && validField(result.semanticContent)
            && result.contentTag.width < 64 && result.codepoint.width <= 32 && fits(result.codepointTag, result.contentTag)
            && fits(result.codepointGraphemeTag, result.contentTag) && fits(result.backgroundPaletteTag, result.contentTag)
            && fits(result.backgroundRgbTag, result.contentTag) && fits(result.narrowWidth, result.wide) && fits(result.wideWidth, result.wide)
            && fits(result.promptContent, result.semanticContent);

        return result;
    }()};

    return layout;
}

QString string(GhosttyString value)
{
    return QString::fromUtf8(reinterpret_cast<const char *>(value.ptr), qsizetype(value.len));
}

QString cellText(GhosttyRenderStateRowCells rowCells, const QVector<Cell> &previousRow, qsizetype column)
{
    std::array<uint8_t, 64> text{};
    GhosttyBuffer buffer{text.data(), text.size(), 0};
    const auto result = ghostty_render_state_row_cells_get(rowCells, GHOSTTY_RENDER_STATE_ROW_CELLS_DATA_GRAPHEMES_UTF8, &buffer);

    if (result == GHOSTTY_OUT_OF_SPACE) {
        QByteArray expanded(qsizetype(buffer.len), Qt::Uninitialized);
        buffer.ptr = reinterpret_cast<uint8_t *>(expanded.data());
        buffer.cap = size_t(expanded.size());

        if (ghostty_render_state_row_cells_get(rowCells, GHOSTTY_RENDER_STATE_ROW_CELLS_DATA_GRAPHEMES_UTF8, &buffer) != GHOSTTY_SUCCESS)
            return {};

        return QString::fromUtf8(expanded);
    }

    if (result != GHOSTTY_SUCCESS)
        return {};

    if (buffer.len <= 1 && text[0] < 0x80) {
        static constexpr auto ascii = []() {
            std::array<std::array<char16_t, 2>, 128> strings{};

            for (size_t i{0}; i < strings.size(); ++i)
                strings[i][0] = char16_t(i);

            return strings;
        }();

        return QString::fromRawData(ascii[text[0]].data(), qsizetype(buffer.len));
    }

    const QUtf8StringView grapheme{reinterpret_cast<const char *>(text.data()), qsizetype(buffer.len)};

    return column < previousRow.size() && previousRow[column].text == grapheme ? previousRow[column].text : QString::fromUtf8(grapheme);
}

QString notificationText(GhosttyString value, qsizetype limit)
{
    QString result;
    result.reserve(std::min(qsizetype(value.len), limit));

    const auto text = string(value);

    for (const QChar c : text) {
        const ushort code{c.unicode()};

        if (code < 0x20 || (code >= 0x7f && code <= 0x9f) || (code >= 0x202a && code <= 0x202e) || (code >= 0x2066 && code <= 0x2069))
            continue;

        if (result.size() >= limit)
            break;

        result.append(c);
    }

    if (!result.isEmpty() && result.back().isHighSurrogate())
        result.chop(1);

    return result;
}

QRgb rgb(GhosttyColorRgb c)
{
    return qRgb(c.r, c.g, c.b);
}

GhosttyColorRgb rgb(QColor c)
{
    return {quint8(c.red()), quint8(c.green()), quint8(c.blue())};
}

GhosttyColorScheme colorScheme(GhosttyColorRgb background)
{
    return ghostty_color_perceived_luminance(&background) > 0.5 ? GHOSTTY_COLOR_SCHEME_LIGHT : GHOSTTY_COLOR_SCHEME_DARK;
}

constexpr CursorStyle cursorStyle(GhosttyCursorStyle value)
{
    switch (value) {
    case GHOSTTY_CURSOR_STYLE_BAR:
        return CursorStyle::Beam;
    case GHOSTTY_CURSOR_STYLE_UNDERLINE:
        return CursorStyle::Underline;
    case GHOSTTY_CURSOR_STYLE_BLOCK_HOLLOW:
        return CursorStyle::HollowBlock;
    default:
        return CursorStyle::Block;
    }
}

constexpr GhosttyCursorStyle cursorStyle(CursorStyle value)
{
    switch (value) {
    case CursorStyle::Beam:
        return GHOSTTY_CURSOR_STYLE_BAR;
    case CursorStyle::Underline:
        return GHOSTTY_CURSOR_STYLE_UNDERLINE;
    case CursorStyle::HollowBlock:
        return GHOSTTY_CURSOR_STYLE_BLOCK_HOLLOW;
    case CursorStyle::Block:
        return GHOSTTY_CURSOR_STYLE_BLOCK;
    }

    return GHOSTTY_CURSOR_STYLE_BLOCK;
}

bool readHyperlinkUri(GhosttyGridRef ref, QByteArray &uri)
{
    const auto size = size_t(uri.size());
    size_t written{0};

    return ghostty_grid_ref_hyperlink_uri(&ref, reinterpret_cast<uint8_t *>(uri.data()), size, &written) == GHOSTTY_SUCCESS && written == size;
}

QByteArray hyperlinkUri(GhosttyGridRef ref)
{
    size_t size{0};

    if (!ref.node || ghostty_grid_ref_hyperlink_uri(&ref, nullptr, 0, &size) != GHOSTTY_OUT_OF_SPACE)
        return {};

    QByteArray text(qsizetype(size), Qt::Uninitialized);

    if (!readHyperlinkUri(ref, text))
        return {};

    return text;
}

bool sameRow(GhosttyGridRef a, GhosttyGridRef b)
{
    return a.node == b.node && a.y == b.y;
}

bool sameCell(GhosttyGridRef a, GhosttyGridRef b)
{
    return sameRow(a, b) && a.x == b.x;
}

bool isWide(GhosttyGridRef ref)
{
    GhosttyCell cell{};
    GhosttyCellWide wide{};

    return ghostty_grid_ref_cell(&ref, &cell) == GHOSTTY_SUCCESS && ghostty_cell_get(cell, GHOSTTY_CELL_DATA_WIDE, &wide) == GHOSTTY_SUCCESS
        && wide == GHOSTTY_CELL_WIDE_WIDE;
}

uint32_t codepoint(GhosttyGridRef ref)
{
    GhosttyCell cell{};
    uint32_t value{0};

    if (ghostty_grid_ref_cell(&ref, &cell) == GHOSTTY_SUCCESS)
        ghostty_cell_get(cell, GHOSTTY_CELL_DATA_CODEPOINT, &value);

    return value;
}

GhosttyPoint point(QPoint p, GhosttyPointTag tag = GHOSTTY_POINT_TAG_VIEWPORT)
{
    GhosttyPoint result{};
    result.tag = tag;
    result.value.coordinate = {quint16(p.x()), quint32(p.y())};

    return result;
}

// This process-wide decoder may be called from different terminal threads.
bool decodePng(void *, const GhosttyAllocator *allocator, const uint8_t *data, size_t length, GhosttySysImage *out)
{
    static constexpr std::array<uint8_t, 8> signature{0x89, 'P', 'N', 'G', 0x0d, 0x0a, 0x1a, 0x0a};

    if (!out || length > ImageLimit || length < signature.size() || std::memcmp(data, signature.data(), signature.size()) != 0)
        return false;

    QByteArray bytes{QByteArray::fromRawData(reinterpret_cast<const char *>(data), qsizetype(length))};
    QBuffer input{&bytes};
    input.open(QIODevice::ReadOnly);
    QImageReader reader{&input, "png"};
    const QSize size{reader.size()};

    if (size.isEmpty() || quint64(size.width()) * quint64(size.height()) > ImageLimit / 4)
        return false;

    QImage image{reader.read().convertToFormat(QImage::Format_RGBA8888)};

    if (image.isNull() || image.size() != size)
        return false;

    const size_t amount{size_t(image.width()) * size_t(image.height()) * 4};
    auto *memory = ghostty_alloc(allocator, amount);

    if (!memory)
        return false;

    for (int y{0}; y < image.height(); ++y) {
        std::memcpy(memory + size_t(y) * size_t(image.width()) * 4, image.constScanLine(y), size_t(image.width()) * 4);
    }

    *out = {quint32(image.width()), quint32(image.height()), memory, amount};

    return true;
}

QString formattedText(GhosttyTerminal terminal, const GhosttySelection *selection = nullptr)
{
    Handle<GhosttyFormatter, ghostty_formatter_free> formatter;

    if (ghostty_formatter_terminal_new(nullptr, formatter.out(), terminal) != GHOSTTY_SUCCESS)
        return {};

    const bool unwrap{true};
    ghostty_formatter_set(formatter, GHOSTTY_FORMATTER_OPT_UNWRAP, &unwrap);
    ghostty_formatter_set(formatter, GHOSTTY_FORMATTER_OPT_SELECTION, selection);
    uint8_t *bytes{nullptr};
    size_t length{0};

    if (ghostty_formatter_format_alloc(formatter, nullptr, &bytes, &length) != GHOSTTY_SUCCESS)
        return {};

    const QString result{QString::fromUtf8(reinterpret_cast<const char *>(bytes), qsizetype(length))};
    ghostty_free(nullptr, bytes, length);

    return result;
}

QByteArray formattedPendingWrapRestore(GhosttyTerminal terminal, QPoint cursor)
{
    Handle<GhosttyFormatter, ghostty_formatter_free> formatter;
    if (ghostty_formatter_terminal_new(nullptr, formatter.out(), terminal) != GHOSTTY_SUCCESS)
        return {};

    GhosttySelection selection{};
    const auto cell = point(cursor, GHOSTTY_POINT_TAG_ACTIVE);
    if (ghostty_terminal_grid_ref(terminal, cell, &selection.start) != GHOSTTY_SUCCESS
        || ghostty_terminal_grid_ref(terminal, cell, &selection.end) != GHOSTTY_SUCCESS)
        return {};

    const auto format = GHOSTTY_FORMATTER_FORMAT_VT;
    const bool trim = false;
    // Reprinting the exact last-cell glyph re-arms delayed wrap. A trailing
    // formatter CUP would clear it, especially when origin margins are active.
    constexpr GhosttyFormatterExtras extras = GHOSTTY_FORMATTER_EXTRA_STYLE
        | GHOSTTY_FORMATTER_EXTRA_HYPERLINK | GHOSTTY_FORMATTER_EXTRA_PROTECTION | GHOSTTY_FORMATTER_EXTRA_CHARSETS;
    if (ghostty_formatter_set(formatter, GHOSTTY_FORMATTER_OPT_EMIT, &format) != GHOSTTY_SUCCESS
        || ghostty_formatter_set(formatter, GHOSTTY_FORMATTER_OPT_TRIM, &trim) != GHOSTTY_SUCCESS
        || ghostty_formatter_set(formatter, GHOSTTY_FORMATTER_OPT_SELECTION, &selection) != GHOSTTY_SUCCESS
        || ghostty_formatter_set(formatter, GHOSTTY_FORMATTER_OPT_EXTRAS, &extras) != GHOSTTY_SUCCESS)
        return {};

    uint8_t *bytes{};
    size_t length{};
    if (ghostty_formatter_format_alloc(formatter, nullptr, &bytes, &length) != GHOSTTY_SUCCESS)
        return {};
    const QByteArray result(reinterpret_cast<const char *>(bytes), qsizetype(length));
    ghostty_free(nullptr, bytes, length);
    return result;
}

bool tagKittyRaster(QByteArray &raster,quint32 imageId)
{
    if(!imageId||!raster.startsWith("\x1b_Ga=T,"))return false;
    const auto marker=raster.indexOf(",m=");
    const auto terminator=raster.indexOf("\x1b\\");
    if(marker<0||terminator<0||marker>terminator)return false;
    raster.insert(marker,",i="+QByteArray::number(imageId));
    return true;
}

}

class Terminal::Private
{
public:
    explicit Private(Terminal *owner)
        : q{owner}
    {
        holdTimer.setParent(q);
        holdTimer.setSingleShot(true);

        QObject::connect(&holdTimer, &QTimer::timeout, q, &Terminal::endSynchronizedOutput);
        animationTimer.setParent(q);
        animationTimer.setSingleShot(true);

        QObject::connect(&animationTimer, &QTimer::timeout, q, [this] {
            tickImages();

            invalidateFrame();
        });

        compressionTimer.setParent(q);
        compressionTimer.setSingleShot(true);

        QObject::connect(&compressionTimer, &QTimer::timeout, q, [this] {
            if (!q->isValid() || !compressionEnabled)
                return;
            compressionDebt=0;

            GhosttyTerminalCompressionResult result{};

            if (ghostty_terminal_compress(terminal, GHOSTTY_TERMINAL_COMPRESSION_MODE_INCREMENTAL, &result) == GHOSTTY_SUCCESS
                && result == GHOSTTY_TERMINAL_COMPRESSION_RESULT_PENDING)
                compressionTimer.start(std::chrono::milliseconds{4});
        });

        clock.start();
    }

    ~Private()
    {
        clearMarks();
        if (gesture)
            ghostty_selection_gesture_free(gesture, terminal);
    }

    void assertThread() const
    {
        Q_ASSERT(QThread::currentThread() == q->thread());
    }

    bool fail(Error value)
    {
        error = value;

        Q_EMIT q->errorOccurred(error);

        return false;
    }

    bool mode(GhosttyMode value) const
    {
        GhosttyTerminalModeConfig config{value, false};

        return ghostty_terminal_get(terminal, GHOSTTY_TERMINAL_DATA_MODE, &config) == GHOSTTY_SUCCESS && config.value;
    }

    GhosttyGridRef ref(QPoint p) const
    {
        GhosttyGridRef result{};

        if (p.x() < 0 || p.y() < 0 || p.x() >= columns || p.y() >= rows)
            return result;

        ghostty_terminal_grid_ref(terminal, point(p), &result);

        return result;
    }

    void clearMarks()
    {
        for (const auto ref : std::as_const(marks)) {
            ghostty_tracked_grid_ref_free(ref);
        }
        marks.clear();
        clearFolds();
    }

    void clearFolds()
    {
        for (const auto &fold : std::as_const(folds)) {
            if (fold.start) ghostty_tracked_grid_ref_free(fold.start);
            if (fold.end) ghostty_tracked_grid_ref_free(fold.end);
        }
        folds.clear();
    }

    void resetGesture()
    {
        wordAnchor.reset();
        ghostty_selection_gesture_reset(gesture, terminal);
    }

    GhosttySelectionGestureBehavior gestureBehavior() const
    {
        GhosttySelectionGestureBehavior behavior{GHOSTTY_SELECTION_GESTURE_BEHAVIOR_CELL};
        ghostty_selection_gesture_get(gesture, terminal, GHOSTTY_SELECTION_GESTURE_DATA_BEHAVIOR, &behavior);

        return behavior;
    }

    QPoint viewportCell(GhosttyGridRef cell) const
    {
        GhosttyPointCoordinate pos{};

        if (ghostty_terminal_point_from_grid_ref(terminal, &cell, GHOSTTY_POINT_TAG_VIEWPORT, &pos) != GHOSTTY_SUCCESS || pos.x >= columns
            || pos.y >= quint32(rows))
            return {-1, -1};

        return {pos.x, int(pos.y)};
    }

    GhosttyGridRef linkEndpoint(QPoint cell, GhosttySelectionAdjust direction, GhosttyGridRef fallback) const
    {
        const bool backwards = direction == GHOSTTY_SELECTION_ADJUST_LEFT;
        auto edge = ref(cell);

        if (cell != (backwards ? QPoint(0, 0) : QPoint(columns - 1, rows - 1)))
            return edge;

        const auto uri = hyperlinkUri(edge);

        if (uri.isEmpty())
            return viewportCell(fallback).y() < 0 ? fallback : edge;

        constexpr uint32_t emptyCell{0};
        const GhosttyTerminalSelectLineOptions options{sizeof(options), edge, &emptyCell, 1, false};
        GhosttySelection line{};

        if (ghostty_terminal_select_line(terminal, &options, &line) != GHOSTTY_SUCCESS)
            return edge;

        const auto &limit = backwards ? line.start : line.end;

        if (sameRow(edge, limit))
            return edge;

        GhosttySelection scan{edge, edge, false};
        QByteArray candidate(uri.size(), Qt::Uninitialized);

        while (ghostty_terminal_selection_adjust(terminal, &scan, direction) == GHOSTTY_SUCCESS && !sameCell(edge, scan.end)) {
            if (!readHyperlinkUri(scan.end, candidate) || candidate != uri)
                break;

            // Ghostty skips empty cells. Don't select across gaps between links to the same URL.
            const auto left = backwards ? scan.end : edge;
            const auto right = backwards ? edge : scan.end;
            const int distance{right.x - left.x + (sameRow(left, right) ? 0 : columns)};

            if (distance > 1) {
                const int width{isWide(left) ? 2 : 1};

                if (distance != width && !(right.x == 0 && distance == width + 1 && isWide(right)))
                    break;
            }

            edge = scan.end;

            if (sameCell(edge, limit))
                break;
        }

        return edge;
    }

    void adjustWordBounds(const SelectionEvent &input, GhosttySelection &selection) const
    {
        const QRegion link{input.linkAt ? input.linkAt(frame, input.cell) : QRegion{}};

        if (link.contains(input.cell)) {
            selection.start = linkEndpoint(link.begin()->topLeft(), GHOSTTY_SELECTION_ADJUST_LEFT, selection.start);
            selection.end = linkEndpoint(link.rbegin()->bottomRight(), GHOSTTY_SELECTION_ADJUST_RIGHT, selection.end);
            return;
        }

        const auto hit = ref(input.cell);
        const auto ch = codepoint(hit);

        if (ch && std::ranges::contains(WordSeparators, ch)) {
            const GhosttyTerminalSelectWordOptions options{sizeof(options), hit, &ch, 1};
            GhosttySelection run{};

            if (ghostty_terminal_select_word(terminal, &options, &run) == GHOSTTY_SUCCESS)
                selection = run;

            return;
        }

        const auto last = codepoint(selection.end);

        if ((last != ':' && last != '@') || sameCell(hit, selection.end))
            return;

        auto shorter = selection;

        if (ghostty_terminal_selection_adjust(terminal, &shorter, GHOSTTY_SELECTION_ADJUST_LEFT) == GHOSTTY_SUCCESS
            && (last != ':' || codepoint(shorter.end) != ':'))
            selection = shorter;
    }

    bool track(GhosttyGridRef cell, GhosttyTrackedGridRef *out) const
    {
        GhosttyPoint p{GHOSTTY_POINT_TAG_SCREEN, {}};

        return ghostty_terminal_point_from_grid_ref(terminal, &cell, p.tag, &p.value.coordinate) == GHOSTTY_SUCCESS
            && ghostty_terminal_grid_ref_track(terminal, p, out) == GHOSTTY_SUCCESS;
    }

    void adjustWordSelection(const SelectionEvent &input, GhosttySelection &selection)
    {
        GhosttySelection ordered{};

        if (ghostty_terminal_selection_ordered(terminal, &selection, GHOSTTY_SELECTION_ORDER_FORWARD, &ordered) != GHOSTTY_SUCCESS)
            return;

        selection = ordered;

        if (input.type == SelectionEvent::Type::Press) {
            adjustWordBounds(input, selection);

            if (sameCell(selection.start, ordered.start) && sameCell(selection.end, ordered.end))
                return;

            auto &anchor = wordAnchor.emplace();

            if (!track(selection.start, anchor.start.out()) || !track(selection.end, anchor.end.out()))
                wordAnchor.reset();

            return;
        }

        GhosttySelection anchor{ordered};

        if (wordAnchor) {
            if (ghostty_tracked_grid_ref_snapshot(wordAnchor->start, &anchor.start) != GHOSTTY_SUCCESS
                || ghostty_tracked_grid_ref_snapshot(wordAnchor->end, &anchor.end) != GHOSTTY_SUCCESS) {
                wordAnchor.reset();
                return;
            }

            bool inside{false};

            if (ghostty_terminal_selection_contains(terminal, &anchor, point(input.cell), &inside) == GHOSTTY_SUCCESS && inside) {
                selection = anchor;
                return;
            }
        }

        GhosttySelection range{{}, ref(input.cell), false};
        GhosttySelectionOrder order{};

        if (ghostty_selection_gesture_get(gesture, terminal, GHOSTTY_SELECTION_GESTURE_DATA_ANCHOR, &range.start) != GHOSTTY_SUCCESS
            || ghostty_terminal_selection_order(terminal, &range, &order) != GHOSTTY_SUCCESS)
            return;

        adjustWordBounds(input, selection);

        if (order == GHOSTTY_SELECTION_ORDER_REVERSE)
            selection.end = anchor.end;
        else
            selection.start = anchor.start;
    }

    bool selectionEquals(const GhosttySelection *selection) const
    {
        GhosttySelection current{};
        const auto result = ghostty_terminal_get(terminal, GHOSTTY_TERMINAL_DATA_SELECTION, &current);

        if (!selection)
            return result == GHOSTTY_NO_VALUE;

        bool equal{false};

        return result == GHOSTTY_SUCCESS && ghostty_terminal_selection_equal(terminal, &current, selection, &equal) == GHOSTTY_SUCCESS && equal;
    }

    void invalidateFrame()
    {
        contentInvalidated = true;
        snapshotPending = true;
        scheduleCompression();

        Q_EMIT q->frameChanged();
    }

    bool scheduleCompression()
    {
        if (!compressionEnabled || !q->isValid())
            return false;

        uint64_t activity{0};

        if (ghostty_terminal_compression_activity(terminal, &activity) != GHOSTTY_SUCCESS || compressionActivity == activity)
            return false;

        // Preserve the usual idle delay for interactive typing. A sustained
        // bulk stream can otherwise postpone compression indefinitely, keeping
        // all cold pages resident until the producer stops. Schedule one
        // incremental native step promptly when enough bytes have arrived;
        // never postpone an already imminent step.
        compressionActivity = activity;
        const auto delay=compressionDebt>=256*1024 ? 1 : 250;
        if (!compressionTimer.isActive() || compressionTimer.remainingTime()>4)
            compressionTimer.start(delay);

        return true;
    }

    bool setSelection(const GhosttySelection *selection, bool viewportChanged = false)
    {
        const bool changed{!selectionEquals(selection)};

        if (changed && ghostty_terminal_set(terminal, GHOSTTY_TERMINAL_OPT_SELECTION, selection) != GHOSTTY_SUCCESS)
            return false;

        if (viewportChanged)
            invalidateFrame();
        else if (changed) {
            snapshotPending = true;
            Q_EMIT q->frameChanged();
        }

        return true;
    }

    GhosttyKittyGraphics graphics() const
    {
        GhosttyKittyGraphics result{nullptr};
        ghostty_terminal_get(terminal, GHOSTTY_TERMINAL_DATA_KITTY_GRAPHICS, &result);

        return result;
    }

    void tickImages()
    {
        auto storage = graphics();
        uint64_t next{0};
        const quint64 now{quint64(clock.elapsed())};

        if (storage && ghostty_kitty_graphics_animation_tick(storage, now, &next) == GHOSTTY_SUCCESS) {
            animationTimer.start(int(std::clamp<quint64>(next > now ? next - now : 1, 1, std::numeric_limits<int>::max())));
        } else {
            animationTimer.stop();
        }
    }

    QImage image(quint32 id, quint64 generation)
    {
        auto it = imageCache.constFind(id);

        if (it != imageCache.cend() && it->first == generation)
            return it->second;

        const auto data = ghostty_kitty_graphics_image(graphics(), id);
        uint32_t width{0};
        uint32_t height{0};
        GhosttyKittyImageFormat format{GHOSTTY_KITTY_IMAGE_FORMAT_RGBA};
        GhosttyString pixels{};
        const GhosttyKittyGraphicsImageData keys[] = {
            GHOSTTY_KITTY_GRAPHICS_IMAGE_DATA_WIDTH,
            GHOSTTY_KITTY_GRAPHICS_IMAGE_DATA_HEIGHT,
            GHOSTTY_KITTY_GRAPHICS_IMAGE_DATA_FORMAT,
            GHOSTTY_KITTY_GRAPHICS_IMAGE_DATA_PIXELS,
        };

        void *values[] = {&width, &height, &format, &pixels};

        if (!data || ghostty_kitty_graphics_image_get_multi(data, std::size(keys), keys, values, nullptr) != GHOSTTY_SUCCESS || width == 0 || height == 0
            || quint64(width) * height > ImageLimit / 4)
            return {};

        const int channels = format == GHOSTTY_KITTY_IMAGE_FORMAT_RGB ? 3
            : format == GHOSTTY_KITTY_IMAGE_FORMAT_RGBA               ? 4
            : format == GHOSTTY_KITTY_IMAGE_FORMAT_GRAY_ALPHA         ? 2
            : format == GHOSTTY_KITTY_IMAGE_FORMAT_GRAY               ? 1
                                                                      : 0;

        if (!channels || quint64(width) * height * channels != pixels.len)
            return {};

        QImage result;

        if (channels == 4 || channels == 3) {
            result = QImage(pixels.ptr, int(width), int(height), int(width) * channels, channels == 4 ? QImage::Format_RGBA8888 : QImage::Format_RGB888).copy();
        } else {
            result = QImage(int(width), int(height), QImage::Format_RGBA8888);

            for (quint32 y = 0; y < height; ++y) {
                auto *target = result.scanLine(int(y));

                for (quint32 x = 0; x < width; ++x) {
                    const auto *source = pixels.ptr + (quint64(y) * width + x) * channels;
                    target[4 * x] = target[4 * x + 1] = target[4 * x + 2] = source[0];
                    target[4 * x + 3] = channels == 2 ? source[1] : 255;
                }
            }
        }

        // Keep RGB images at three bytes per pixel to respect the emulator's storage budget.
        if (result.hasAlphaChannel())
            result = result.convertToFormat(QImage::Format_RGBA8888_Premultiplied);

        imageCache.insert(id, {generation, result});

        return result;
    }

    quint32 allocateSharedSixelImageId()
    {
        const auto storage=graphics();
        // The high half keeps adapter IDs away from the conventional small
        // IDs used by applications. Still check native storage before use.
        for(quint64 attempt=0;attempt<quint64(std::numeric_limits<quint32>::max())-FirstSharedSixelImageId;++attempt){
            const quint32 id=nextSharedSixelImageId++;
            if(nextSharedSixelImageId<FirstSharedSixelImageId)nextSharedSixelImageId=FirstSharedSixelImageId;
            if(id>=FirstSharedSixelImageId&&(!storage||!ghostty_kitty_graphics_image(storage,id)))return id;
        }
        return 0;
    }

    std::optional<quint64> graphicsImageGeneration(quint32 id) const
    {
        const auto data=ghostty_kitty_graphics_image(graphics(),id);
        if(!data)return {};
        uint64_t generation{};
        const GhosttyKittyGraphicsImageData key=GHOSTTY_KITTY_GRAPHICS_IMAGE_DATA_GENERATION;
        void *value=&generation;
        if(ghostty_kitty_graphics_image_get_multi(data,1,&key,&value,nullptr)!=GHOSTTY_SUCCESS)
            return {};
        return quint64(generation);
    }

    bool capture()
    {
        if (!terminal || ghostty_render_state_update(render, terminal) != GHOSTTY_SUCCESS)
            return fail(Error::RenderStateFailed);

        GhosttyRenderStateDirty dirty{GHOSTTY_RENDER_STATE_DIRTY_FALSE};
        GhosttyRenderStateColors colors{GHOSTTY_INIT_SIZED(GhosttyRenderStateColors)};
        GhosttyRenderStateCursor cursor{GHOSTTY_INIT_SIZED(GhosttyRenderStateCursor)};
        uint16_t cols{0};
        uint16_t height{0};
        const GhosttyRenderStateData keys[] = {GHOSTTY_RENDER_STATE_DATA_COLS,
                                               GHOSTTY_RENDER_STATE_DATA_ROWS,
                                               GHOSTTY_RENDER_STATE_DATA_DIRTY,
                                               GHOSTTY_RENDER_STATE_DATA_COLORS,
                                               GHOSTTY_RENDER_STATE_DATA_CURSOR};
        void *values[] = {&cols, &height, &dirty, &colors, &cursor};

        if (ghostty_render_state_get_multi(render, std::size(keys), keys, values, nullptr) != GHOSTTY_SUCCESS)
            return false;

        const bool reuseCells{!contentInvalidated && !feeding && frame.columns == cols && frame.rows.size() == height};
        const bool full = dirty == GHOSTTY_RENDER_STATE_DIRTY_FULL || frame.columns != cols || frame.rows.size() != height
            || frame.selectionForeground != selectionForeground || frame.selectionBackground != selectionBackground;
        ++frame.generation;
        frame.columns = cols;
        frame.cellPixels = cellPixels;
        frame.rows.resize(height);
        frame.rowWrapped.resize(height);
        frame.rowVersions.resize(height);
        frame.rowIdentities.resize(height);
        blinkingRows.resize(height);
        frame.background = QColor::fromRgb(rgb(colors.background));
        frame.foreground = QColor::fromRgb(rgb(colors.foreground));
        frame.cursorColor = colors.cursor_has_value ? QColor::fromRgb(rgb(colors.cursor)) : QColor{};
        frame.cursorTextColor = cursorTextColor;
        frame.selectionForeground = selectionForeground;
        frame.selectionBackground = selectionBackground;
        frame.cursor = cursor.viewport_has_value ? QPoint(cursor.viewport_x, cursor.viewport_y) : QPoint(-1, -1);
        GhosttySelection selection{};

        if (ghostty_terminal_get(terminal, GHOSTTY_TERMINAL_DATA_SELECTION, &selection) == GHOSTTY_SUCCESS)
            frame.selectionEnd = viewportCell(selection.end);
        else
            frame.selectionEnd.reset();

        frame.cursorVisible = cursor.visible;
        frame.cursorBlinking = cursor.blinking;
        frame.cursorWideTail = cursor.wide_tail;
        frame.cursorStyle = cursorStyle(cursor.visual_style);
        GhosttyTerminalScrollbar scrollbar{};
        ghostty_terminal_get(terminal, GHOSTTY_TERMINAL_DATA_SCROLLBAR, &scrollbar);
        frame.scrollTotal = scrollbar.total;
        frame.scrollOffset = scrollbar.offset;
        frame.physicalScrollOffset = frame.scrollOffset;
        auto rowsHandle = rowIterator.value;
        ghostty_render_state_get(render, GHOSTTY_RENDER_STATE_DATA_ROW_ITERATOR, &rowsHandle);
        int rowIndex{0};

        while (ghostty_render_state_row_iterator_next(rowIterator)) {
            bool rowDirty{false};
            ghostty_render_state_row_get(rowIterator, GHOSTTY_RENDER_STATE_ROW_DATA_DIRTY, &rowDirty);
            const int y{rowIndex++};
            GhosttyRenderStateRowId rowIdentity{};
            ghostty_render_state_row_get(rowIterator, GHOSTTY_RENDER_STATE_ROW_DATA_ID, &rowIdentity);
            const std::array<quint64, 2> identity{rowIdentity.bits[0], rowIdentity.bits[1]};
            const bool rowIdentityChanged{frame.rowIdentities[y] != identity};
            frame.rowIdentities[y] = identity;

            // A line insertion/deletion can move a different row into this viewport
            // position without setting Ghostty's row-dirty bit. Do not retain
            // the cells that belonged to the old row identity here.
            if (!full && !rowDirty && !rowIdentityChanged)
                continue;

            GhosttyRenderStateRowSelection selected{GHOSTTY_INIT_SIZED(GhosttyRenderStateRowSelection)};
            const bool hasRowSelection{ghostty_render_state_row_get(rowIterator, GHOSTTY_RENDER_STATE_ROW_DATA_SELECTION, &selected) == GHOSTTY_SUCCESS};
            const auto &previous = frame.rows.at(y);

            if (reuseCells && !rowIdentityChanged) {
                // Avoid detaching shared rows whose selection bits have not changed.
                qsizetype first{0};

                while (first < previous.size()
                       && bool(previous[first].flags & Selected) == (hasRowSelection && first >= selected.start_x && first <= selected.end_x))
                    ++first;

                if (first < previous.size()) {
                    auto cells = previous;

                    for (qsizetype x{first}; x < cells.size(); ++x) {
                        auto &cell = cells[x];

                        if (bool(cell.flags & Selected) != (hasRowSelection && x >= selected.start_x && x <= selected.end_x))
                            cell.flags ^= Selected;
                    }

                    frame.rows[y] = std::move(cells);
                    frame.rowVersions[y] = frame.generation;
                }

                continue;
            }

            QVector<Cell> cells;
            cells.reserve(cols);
            bool rowBlinks=false;
            GhosttyRow rawRow{0};
            ghostty_render_state_row_get(rowIterator, GHOSTTY_RENDER_STATE_ROW_DATA_RAW, &rawRow);
            bool wrap{false};
            ghostty_row_get(rawRow, GHOSTTY_ROW_DATA_WRAP, &wrap);
            frame.rowWrapped[y] = wrap;
            GhosttyRowSemanticPrompt prompt{};
            ghostty_row_get(rawRow, GHOSTTY_ROW_DATA_SEMANTIC_PROMPT, &prompt);

            if (y == 0)
                ghostty_row_get(rawRow, GHOSTTY_ROW_DATA_WRAP_CONTINUATION, &frame.firstRowContinuation);

            auto cellsHandle = rowCells.value;
            ghostty_render_state_row_get(rowIterator, GHOSTTY_RENDER_STATE_ROW_DATA_CELLS, &cellsHandle);
            const auto &layout = cellLayout();

            while (ghostty_render_state_row_cells_next(rowCells)) {
                Cell cell;
                GhosttyCell raw{0};
                GhosttyStyle style{};
                const GhosttyRenderStateRowCellsData cellKeys[] = {GHOSTTY_RENDER_STATE_ROW_CELLS_DATA_RAW, GHOSTTY_RENDER_STATE_ROW_CELLS_DATA_HAS_STYLING};
                bool hasStyling{true};
                void *cellValues[] = {&raw, &hasStyling};
                if (ghostty_render_state_row_cells_get_multi(rowCells, std::size(cellKeys), cellKeys, cellValues, nullptr) != GHOSTTY_SUCCESS) {
                    GhosttyCellData stylingKey{GHOSTTY_CELL_DATA_HAS_STYLING};
                    void *stylingValue{&hasStyling};

                    if (ghostty_cell_get_multi(raw, 1, &stylingKey, &stylingValue, nullptr) != GHOSTTY_SUCCESS)
                        hasStyling = true;
                }

                if (hasStyling)
                    ghostty_render_state_row_cells_get(rowCells, GHOSTTY_RENDER_STATE_ROW_CELLS_DATA_STYLE, &style);

                bool hasText{false};
                bool hasBackgroundColorTag{false};
                if (layout.valid) {
                    const quint64 tag{layout.contentTag.value(raw)};
                    const quint64 codepoint{layout.codepoint.value(raw)};
                    const quint64 wide{layout.wide.value(raw)};
                    hasText = (tag == layout.codepointTag || tag == layout.codepointGraphemeTag) && codepoint != 0;
                    hasBackgroundColorTag = tag == layout.backgroundPaletteTag || tag == layout.backgroundRgbTag;
                    cell.width = wide == layout.wideWidth ? 2 : wide == layout.narrowWidth ? 1 : 0;

                    if (prompt != GHOSTTY_ROW_SEMANTIC_NONE)
                        cell.prompt = layout.semanticContent.value(raw) == layout.promptContent;
                } else {
                    GhosttyCellWide wide{GHOSTTY_CELL_WIDE_NARROW};
                    GhosttyCellSemanticContent content{};
                    const GhosttyCellData rawKeys[] = {GHOSTTY_CELL_DATA_WIDE, GHOSTTY_CELL_DATA_HAS_TEXT, GHOSTTY_CELL_DATA_SEMANTIC_CONTENT};
                    void *rawValues[] = {&wide, &hasText, &content};
                    const size_t rawCount{prompt != GHOSTTY_ROW_SEMANTIC_NONE ? std::size(rawKeys) : std::size(rawKeys) - 1};
                    ghostty_cell_get_multi(raw, rawCount, rawKeys, rawValues, nullptr);
                    GhosttyCellContentTag tag{GHOSTTY_CELL_CONTENT_CODEPOINT};
                    ghostty_cell_get(raw, GHOSTTY_CELL_DATA_CONTENT_TAG, &tag);
                    hasBackgroundColorTag = tag == GHOSTTY_CELL_CONTENT_BG_COLOR_PALETTE || tag == GHOSTTY_CELL_CONTENT_BG_COLOR_RGB;
                    cell.width = wide == GHOSTTY_CELL_WIDE_WIDE ? 2 : wide == GHOSTTY_CELL_WIDE_NARROW ? 1 : 0;

                    if (prompt != GHOSTTY_ROW_SEMANTIC_NONE)
                        cell.prompt = content == GHOSTTY_CELL_SEMANTIC_PROMPT;
                }

                if (hasText)
                    cell.text = cellText(rowCells, previous, cells.size());

                GhosttyColorRgb fg{colors.foreground};
                GhosttyColorRgb bg{colors.background};
                if (hasStyling && style.fg_color.tag != GHOSTTY_STYLE_COLOR_NONE)
                    ghostty_render_state_row_cells_get(rowCells, GHOSTTY_RENDER_STATE_ROW_CELLS_DATA_FG_COLOR, &fg);

                const bool boldAttribute{bool(style.flags & GHOSTTY_STYLE_FLAG_BOLD)};
                const bool faintAttribute{bool(style.flags & GHOSTTY_STYLE_FLAG_FAINT)};
                const bool useFaintColors{faintAttribute && faintColors.has_value()};

                if (boldAttribute && useBrightColors && !useFaintColors) {
                    if (style.fg_color.tag == GHOSTTY_STYLE_COLOR_NONE && boldForeground.isValid()) {
                        fg = rgb(boldForeground);
                    } else if (style.fg_color.tag == GHOSTTY_STYLE_COLOR_PALETTE && style.fg_color.value.palette < 8) {
                        fg = colors.palette[style.fg_color.value.palette + 8];
                    }
                }

                const bool hasExplicitBackground = hasBackgroundColorTag || (hasStyling && style.bg_color.tag != GHOSTTY_STYLE_COLOR_NONE);
                const bool explicitBackground =
                    hasExplicitBackground && ghostty_render_state_row_cells_get(rowCells, GHOSTTY_RENDER_STATE_ROW_CELLS_DATA_BG_COLOR, &bg) == GHOSTTY_SUCCESS;
                cell.flags = ((boldAttribute && useBoldFont) ? BoldFont : 0) | ((style.flags & GHOSTTY_STYLE_FLAG_ITALIC) ? Italic : 0)
                    | ((faintAttribute && !faintColors) ? Faint : 0) | ((style.flags & GHOSTTY_STYLE_FLAG_BLINK) ? Blink : 0)
                    | ((style.flags & GHOSTTY_STYLE_FLAG_INVERSE) ? Inverse : 0) | ((style.flags & GHOSTTY_STYLE_FLAG_INVISIBLE) ? Invisible : 0)
                    | ((style.flags & GHOSTTY_STYLE_FLAG_STRIKETHROUGH) ? Strike : 0) | ((style.flags & GHOSTTY_STYLE_FLAG_OVERLINE) ? Overline : 0)
                    | (GHOSTTY_STYLE_UNDERLINE(style) ? Underline : 0);

                if (hasText && cell.text.startsWith(QStringView(u"\U0010eeee")))
                    cell.flags |= ImagePlaceholder;

                const bool isSelected{hasRowSelection && cells.size() >= selected.start_x && cells.size() <= selected.end_x};

                if (isSelected)
                    cell.flags |= Selected;

                if (useFaintColors && !boldAttribute) {
                    const bool inverse = cell.flags & Inverse;
                    const auto &source = inverse ? style.bg_color : style.fg_color;
                    auto &visibleForeground = inverse ? bg : fg;

                    if (source.tag == GHOSTTY_STYLE_COLOR_PALETTE && source.value.palette < 16) {
                        const auto index = source.value.palette % 8;
                        const auto &color = faintColors->ansi[index];
                        visibleForeground = color.isValid() ? rgb(color) : colors.palette[index];
                    } else if (source.tag == GHOSTTY_STYLE_COLOR_NONE) {
                        const auto &color = inverse ? faintColors->background : faintColors->foreground;

                        if (color.isValid())
                            visibleForeground = rgb(color);
                    }
                }

                if (cell.flags & Inverse)
                    std::swap(fg, bg);

                cell.foreground = rgb(fg);
                cell.background = rgb(bg);
                cell.defaultBackground = !explicitBackground && !(cell.flags & Inverse);
                cell.underlineColor = style.underline_color.tag == GHOSTTY_STYLE_COLOR_RGB ? rgb(style.underline_color.value.rgb)
                    : style.underline_color.tag == GHOSTTY_STYLE_COLOR_PALETTE             ? rgb(colors.palette[style.underline_color.value.palette])
                                                                                           : cell.foreground;
                cell.underline = quint8(GHOSTTY_STYLE_UNDERLINE(style));
                rowBlinks|=bool(cell.flags&Blink)&&!(cell.flags&Invisible);
                cells.append(std::move(cell));
            }
            blinkingRows[y]=rowBlinks;

            frame.rows[y] = std::move(cells);
            frame.rowVersions[y] = frame.generation;
        }

        frame.hasBlinkingText=std::any_of(blinkingRows.cbegin(),blinkingRows.cend(),[](bool value){return value;});
        quint64 placementsGeneration{0};
        ghostty_render_state_get(render, GHOSTTY_RENDER_STATE_DATA_IMAGE_PLACEMENTS_GENERATION, &placementsGeneration);

        // The generation includes image pixels and animation frames as well as placements.
        if (frame.generation == 1 || frame.imagesGeneration != placementsGeneration) {
            frame.imagesGeneration = placementsGeneration;
            frame.images.clear();
            QSet<quint32> visibleImages;
            auto imagesHandle = imageIterator.value;
            ghostty_render_state_get(render, GHOSTTY_RENDER_STATE_DATA_IMAGE_ITERATOR, &imagesHandle);

            while (ghostty_render_state_image_iterator_next(imageIterator)) {
                ImagePlacement placement;
                int32_t x{0};
                int32_t y{0};
                uint32_t offsetX{0};
                uint32_t offsetY{0};
                uint32_t width{0};
                uint32_t imageHeight{0};
                uint32_t imageColumns{0};
                uint32_t imageRows{0};
                uint32_t sourceX{0};
                uint32_t sourceY{0};
                uint32_t sourceWidth{0};
                uint32_t sourceHeight{0};
                GhosttyImageLayer layer{GHOSTTY_IMAGE_LAYER_ABOVE_TEXT};
                const GhosttyRenderStateImageData imageKeys[] = {
                    GHOSTTY_RENDER_STATE_IMAGE_DATA_IMAGE_ID,
                    GHOSTTY_RENDER_STATE_IMAGE_DATA_IMAGE_GENERATION,
                    GHOSTTY_RENDER_STATE_IMAGE_DATA_KITTY_PLACEMENT_ID,
                    GHOSTTY_RENDER_STATE_IMAGE_DATA_LAYER,
                    GHOSTTY_RENDER_STATE_IMAGE_DATA_Z,
                    GHOSTTY_RENDER_STATE_IMAGE_DATA_VIEWPORT_COL,
                    GHOSTTY_RENDER_STATE_IMAGE_DATA_VIEWPORT_ROW,
                    GHOSTTY_RENDER_STATE_IMAGE_DATA_CELL_OFFSET_X,
                    GHOSTTY_RENDER_STATE_IMAGE_DATA_CELL_OFFSET_Y,
                    GHOSTTY_RENDER_STATE_IMAGE_DATA_PIXEL_WIDTH,
                    GHOSTTY_RENDER_STATE_IMAGE_DATA_PIXEL_HEIGHT,
                    GHOSTTY_RENDER_STATE_IMAGE_DATA_GRID_COLS,
                    GHOSTTY_RENDER_STATE_IMAGE_DATA_GRID_ROWS,
                    GHOSTTY_RENDER_STATE_IMAGE_DATA_SOURCE_X,
                    GHOSTTY_RENDER_STATE_IMAGE_DATA_SOURCE_Y,
                    GHOSTTY_RENDER_STATE_IMAGE_DATA_SOURCE_WIDTH,
                    GHOSTTY_RENDER_STATE_IMAGE_DATA_SOURCE_HEIGHT,
                };

                void *imageValues[] = {&placement.imageId,
                                       &placement.generation,
                                       &placement.placementId,
                                       &layer,
                                       &placement.z,
                                       &x,
                                       &y,
                                       &offsetX,
                                       &offsetY,
                                       &width,
                                       &imageHeight,
                                       &imageColumns,
                                       &imageRows,
                                       &sourceX,
                                       &sourceY,
                                       &sourceWidth,
                                       &sourceHeight};

                if (ghostty_render_state_image_get_multi(imageIterator, std::size(imageKeys), imageKeys, imageValues, nullptr) != GHOSTTY_SUCCESS)
                    continue;

                placement.imageGeneration=placement.generation;

                switch (layer) {
                case GHOSTTY_IMAGE_LAYER_BELOW_BACKGROUND:
                    placement.layer = ImageLayer::BelowBackground;
                    break;
                case GHOSTTY_IMAGE_LAYER_BELOW_TEXT:
                    placement.layer = ImageLayer::BelowText;
                    break;
                case GHOSTTY_IMAGE_LAYER_ABOVE_TEXT:
                    placement.layer = ImageLayer::AboveText;
                    break;
                default:
                    continue;
                }

                placement.cell = QPoint(x, y);
                placement.pixelOffset = QPoint(int(offsetX), int(offsetY));
                placement.pixelSize = QSize(int(width), int(imageHeight));
                placement.gridSize = QSize(int(imageColumns), int(imageRows));
                placement.source = QRect(int(sourceX), int(sourceY), int(sourceWidth), int(sourceHeight));
                placement.image = image(placement.imageId, placement.generation);

                if (placement.image.isNull())
                    continue;

                placement.generation = quint64(placement.image.cacheKey());
                visibleImages.insert(placement.imageId);
                frame.images.append(std::move(placement));
            }

            imageCache.removeIf([&visibleImages](auto it) {
                return !visibleImages.contains(it.key());
            });

            std::stable_sort(frame.images.begin(), frame.images.end(), [](const ImagePlacement &a, const ImagePlacement &b) {
                if (a.layer != b.layer)
                    return a.layer < b.layer;

                if (a.z != b.z)
                    return a.z < b.z;

                if (a.imageId != b.imageId)
                    return a.imageId < b.imageId;

                return a.placementId < b.placementId;
            });
        }

        ghostty_render_state_clean(render);

        // A synchronized-output callback may have captured a frame before the last bytes of this feed.
        contentInvalidated = feeding;
        snapshotPending = feeding;

        return true;
    }

    Terminal *q;

    Handle<GhosttyTerminal, ghostty_terminal_free> terminal;
    Handle<GhosttyRenderState, ghostty_render_state_free> render;
    Handle<GhosttyRenderStateRowIterator, ghostty_render_state_row_iterator_free> rowIterator;
    Handle<GhosttyRenderStateRowCells, ghostty_render_state_row_cells_free> rowCells;
    Handle<GhosttyRenderStateImageIterator, ghostty_render_state_image_iterator_free> imageIterator;
    Handle<GhosttyKeyEncoder, ghostty_key_encoder_free> keyEncoder;
    Handle<GhosttyKeyEvent, ghostty_key_event_free> keyEvent;
    Handle<GhosttyMouseEncoder, ghostty_mouse_encoder_free> mouseEncoder;
    Handle<GhosttyMouseEvent, ghostty_mouse_event_free> mouseEvent;
    GhosttySelectionGesture gesture{nullptr};
    struct WordAnchor {
        Handle<GhosttyTrackedGridRef, ghostty_tracked_grid_ref_free> start;
        Handle<GhosttyTrackedGridRef, ghostty_tracked_grid_ref_free> end;
    };
    std::optional<WordAnchor> wordAnchor;
    Error error{Error::None};
    QByteArray identity{"libghostty-qt"};
    int columns{80};
    int rows{24};
    QSize cellPixels{1, 1};
    qreal cellScale{1.0};
    LegacyGraphics legacyGraphics;
    Frame frame;
    QVector<bool> blinkingRows;
    QColor boldForeground;
    std::optional<FaintColors> faintColors;
    QColor cursorTextColor;
    QColor selectionForeground;
    QColor selectionBackground;
    bool useBoldFont{true};
    bool useBrightColors{false};
    bool held{false};
    bool feeding{false};
    bool contentInvalidated{true};
    bool snapshotPending{true};
    bool compressionEnabled{false};
    qsizetype compressionDebt{};
    std::optional<uint64_t> compressionActivity;
    Progress progress;
    std::optional<Notification> notification;
    ClipboardWriteHandler clipboardWriteHandler;
    bool clipboardWritesEnabled{true};
    ClipboardReadHandler clipboardReadHandler;
    bool capturingPtyOutput{false};
    QByteArray capturedPtyOutput;
    static void clipboardReadCallback(GhosttyTerminal terminal, void *data, const GhosttyClipboardRead *request);
    QTimer holdTimer;
    QTimer animationTimer;
    QTimer compressionTimer;
    QElapsedTimer clock;
    QHash<quint32, std::pair<quint64, QImage>> imageCache;
    QHash<quint32, SharedSixelRaster> sharedSixelRasters;
    size_t sharedSixelRasterBytes{};
    quint32 nextSharedSixelImageId{FirstSharedSixelImageId};
    QHash<quint64, GhosttyTrackedGridRef> marks;
    quint64 nextMark{1};
    struct HistoryFold {
        quint64 id{};
        GhosttyTrackedGridRef start{};
        GhosttyTrackedGridRef end{};
        QString label;
    };
    QVector<HistoryFold> folds;
    quint64 nextFold{1};
};

void Terminal::Private::clipboardReadCallback(GhosttyTerminal, void *data, const GhosttyClipboardRead *request)
{
    const auto *d = static_cast<Private *>(data);
    ClipboardReadReply contents;
    if (d->clipboardReadHandler) {
        ClipboardReadRequest converted;
        converted.location = request->location == GHOSTTY_CLIPBOARD_LOCATION_STANDARD ? QClipboard::Clipboard : QClipboard::Selection;
        converted.listAvailable = request->list;
        converted.name = string(request->name);
        converted.granted = request->granted;
        converted.canRemember = request->can_remember;
        converted.mimeTypes.reserve(qsizetype(request->mimes_len));
        for (size_t index{0}; index < request->mimes_len; ++index) {
            converted.mimeTypes.append(string(request->mimes[index]));
        }
        contents = d->clipboardReadHandler(converted);
    }

    GhosttyClipboardReadReply reply{GHOSTTY_INIT_SIZED(GhosttyClipboardReadReply)};
    switch (contents.result) {
    case ClipboardReadReply::Result::Success:
        reply.result = GHOSTTY_CLIPBOARD_READ_RESULT_SUCCESS;
        break;
    case ClipboardReadReply::Result::Unsupported:
        reply.result = GHOSTTY_CLIPBOARD_READ_RESULT_UNSUPPORTED;
        break;
    case ClipboardReadReply::Result::Busy:
        reply.result = GHOSTTY_CLIPBOARD_READ_RESULT_BUSY;
        break;
    case ClipboardReadReply::Result::IoError:
        reply.result = GHOSTTY_CLIPBOARD_READ_RESULT_IO_ERROR;
        break;
    case ClipboardReadReply::Result::Denied:
        reply.result = GHOSTTY_CLIPBOARD_READ_RESULT_DENIED;
        break;
    }

    QVector<QByteArray> mimeBytes;
    QVector<QByteArray> dataBytes;
    QVector<GhosttyClipboardContent> ghosttyContents;
    mimeBytes.reserve(contents.contents.size());
    dataBytes.reserve(contents.contents.size());
    ghosttyContents.reserve(contents.contents.size());
    for (auto it = contents.contents.cbegin(); it != contents.contents.cend(); ++it) {
        mimeBytes.append(it.key().toUtf8());
        dataBytes.append(it.value());
    }
    for (qsizetype index{0}; index < mimeBytes.size(); ++index) {
        const auto &mime = mimeBytes[index];
        const auto &bytes = dataBytes[index];
        ghosttyContents.append({
            {reinterpret_cast<const uint8_t *>(mime.constData()), size_t(mime.size())},
            {reinterpret_cast<const uint8_t *>(bytes.constData()), size_t(bytes.size())},
        });
    }
    reply.contents = ghosttyContents.isEmpty() ? nullptr : ghosttyContents.constData();
    reply.contents_len = size_t(ghosttyContents.size());

    QVector<QByteArray> availableBytes;
    QVector<GhosttyString> available;
    availableBytes.reserve(contents.available.size());
    available.reserve(contents.available.size());
    for (const QString &mime : contents.available) {
        availableBytes.append(mime.toUtf8());
    }
    for (const QByteArray &mime : availableBytes) {
        available.append({reinterpret_cast<const uint8_t *>(mime.constData()), size_t(mime.size())});
    }
    reply.available = available.isEmpty() ? nullptr : available.constData();
    reply.available_len = size_t(available.size());
    reply.remember = contents.remember;
    request->reply(request, &reply);
}

Terminal::Terminal(int columns, int rows, qint64 scrollbackLines, QObject *parent)
    : QObject{parent}
    , d{std::make_unique<Private>(this)}
{
    static std::atomic<quint64> nextTerminalId{1};
    d->frame.terminalId = nextTerminalId.fetch_add(1, std::memory_order_relaxed);
    static std::once_flag once;
    std::call_once(once, [] {
        ghostty_sys_set(GHOSTTY_SYS_OPT_DECODE_PNG, reinterpret_cast<const void *>(decodePng));
    });

    d->columns = std::clamp(columns, 1, 65535);
    d->rows = std::clamp(rows, 1, 65535);

    if (ghostty_terminal_new(nullptr, d->terminal.out(), quint16(d->columns), quint16(d->rows)) != GHOSTTY_SUCCESS
        || ghostty_render_state_new(nullptr, d->render.out()) != GHOSTTY_SUCCESS
        || ghostty_render_state_row_iterator_new(nullptr, d->rowIterator.out()) != GHOSTTY_SUCCESS
        || ghostty_render_state_row_cells_new(nullptr, d->rowCells.out()) != GHOSTTY_SUCCESS
        || ghostty_render_state_image_iterator_new(nullptr, d->imageIterator.out()) != GHOSTTY_SUCCESS
        || ghostty_key_encoder_new(nullptr, d->keyEncoder.out()) != GHOSTTY_SUCCESS || ghostty_key_event_new(nullptr, d->keyEvent.out()) != GHOSTTY_SUCCESS
        || ghostty_mouse_encoder_new(nullptr, d->mouseEncoder.out()) != GHOSTTY_SUCCESS
        || ghostty_mouse_event_new(nullptr, d->mouseEvent.out()) != GHOSTTY_SUCCESS || ghostty_selection_gesture_new(nullptr, &d->gesture) != GHOSTTY_SUCCESS) {
        d->error = Error::AllocationFailed;

        return;
    }

    ghostty_terminal_set(d->terminal, GHOSTTY_TERMINAL_OPT_USERDATA, d.get());
    auto setCallback = [this](GhosttyTerminalOption option, auto callback) {
        ghostty_terminal_set(d->terminal, option, reinterpret_cast<const void *>(+callback));
    };

    setCallback(GHOSTTY_TERMINAL_OPT_WRITE_PTY, [](GhosttyTerminal, void *data, const uint8_t *bytes, size_t length) {
        auto *d = static_cast<Private *>(data);
        const QByteArray output(reinterpret_cast<const char *>(bytes), qsizetype(length));
        if (d->capturingPtyOutput) d->capturedPtyOutput.append(output);
        else Q_EMIT d->q->writeRequested(output);
    });

    setCallback(GHOSTTY_TERMINAL_OPT_BELL, [](GhosttyTerminal, void *data) {
        Q_EMIT static_cast<Private *>(data)->q->bell();
    });

    setCallback(GHOSTTY_TERMINAL_OPT_TITLE_CHANGED, [](GhosttyTerminal terminal, void *data) {
        GhosttyString title{};
        ghostty_terminal_get(terminal, GHOSTTY_TERMINAL_DATA_TITLE, &title);

        Q_EMIT static_cast<Private *>(data)->q->titleChanged(string(title));
    });

    setCallback(GHOSTTY_TERMINAL_OPT_PWD_CHANGED, [](GhosttyTerminal, void *data) {
        Q_EMIT static_cast<Private *>(data)->q->workingDirectoryChanged();
    });

    setCallback(GHOSTTY_TERMINAL_OPT_SIZE, [](GhosttyTerminal, void *data, GhosttySizeReportSize *size) -> bool {
        const auto *d = static_cast<Private *>(data);
        *size = {quint16(d->rows), quint16(d->columns), quint32(d->cellPixels.width()), quint32(d->cellPixels.height())};

        return true;
    });

    setCallback(GHOSTTY_TERMINAL_OPT_XTVERSION, [](GhosttyTerminal, void *data) -> GhosttyString {
        const auto &identity = static_cast<Private *>(data)->identity;

        return {reinterpret_cast<const uint8_t *>(identity.constData()), size_t(identity.size())};
    });

    setCallback(GHOSTTY_TERMINAL_OPT_DESKTOP_NOTIFICATION, [](GhosttyTerminal, void *data, const GhosttyTerminalDesktopNotification *message) {
        auto *d = static_cast<Private *>(data);
        d->notification = Notification{notificationText(message->title, 256), notificationText(message->body, 1024)};
    });

#ifdef KWI_GHOSTTY_HAS_PROGRAM_STATUS
    setCallback(GHOSTTY_TERMINAL_OPT_PROGRAM_STATUS, [](GhosttyTerminal, void *data, const GhosttyTerminalProgramStatus *report) {
        using State = ProgramStatus::State;
        State state;
        switch (report->state) {
        case GHOSTTY_PROGRAM_STATUS_STATE_IDLE:
            state = State::Idle;
            break;
        case GHOSTTY_PROGRAM_STATUS_STATE_DONE:
            state = State::Done;
            break;
        case GHOSTTY_PROGRAM_STATUS_STATE_WORKING:
            state = State::Working;
            break;
        case GHOSTTY_PROGRAM_STATUS_STATE_ERROR:
            state = State::Error;
            break;
        case GHOSTTY_PROGRAM_STATUS_STATE_BLOCKED:
            state = State::Blocked;
            break;
        case GHOSTTY_PROGRAM_STATUS_STATE_CLEAR:
            state = State::Clear;
            break;
        default:
            return;
        }
        auto message = notificationText(report->message, 256);
        message.removeIf([](QChar c) {
            return c.category() == QChar::Other_Format;
        });
        Q_EMIT static_cast<Private *>(data)->q->programStatusReported({state, string(report->id), message});
    });
#endif

    setCallback(GHOSTTY_TERMINAL_OPT_PROGRESS_REPORT, [](GhosttyTerminal, void *data, const GhosttyTerminalProgressReport *progress) {
        auto *d = static_cast<Private *>(data);

        switch (progress->state) {
        case GHOSTTY_TERMINAL_PROGRESS_STATE_SET:
            d->progress.state = Progress::State::Normal;
            break;
        case GHOSTTY_TERMINAL_PROGRESS_STATE_ERROR:
            d->progress.state = Progress::State::Error;
            break;
        case GHOSTTY_TERMINAL_PROGRESS_STATE_INDETERMINATE:
            d->progress.state = Progress::State::Indeterminate;
            break;
        case GHOSTTY_TERMINAL_PROGRESS_STATE_PAUSE:
            d->progress.state = Progress::State::Paused;
            break;
        default:
            d->progress.state = Progress::State::None;
            break;
        }

        // If a pause omits the percentage, keep the previous value.
        if (d->progress.state != Progress::State::Paused || progress->progress >= 0) {
            d->progress.percent = std::clamp(int(progress->progress), -1, 100);
        }
    });

    setCallback(GHOSTTY_TERMINAL_OPT_COLOR_SCHEME, [](GhosttyTerminal terminal, void *, GhosttyColorScheme *scheme) -> bool {
        GhosttyColorRgb background{};
        // An application's OSC background override must not mask the user's theme preference.
        ghostty_terminal_get(terminal, GHOSTTY_TERMINAL_DATA_COLOR_BACKGROUND_DEFAULT, &background);
        *scheme = colorScheme(background);

        return true;
    });

    setCallback(GHOSTTY_TERMINAL_OPT_DEVICE_ATTRIBUTES, [](GhosttyTerminal, void *data, GhosttyDeviceAttributes *attributes) -> bool {
        const auto *d = static_cast<Private *>(data);
        *attributes = {};
        attributes->primary.conformance_level = GHOSTTY_DA_CONFORMANCE_VT220;
        attributes->primary.features[0] = GHOSTTY_DA_FEATURE_SIXEL;
        attributes->primary.features[1] = GHOSTTY_DA_FEATURE_ANSI_COLOR;
        attributes->primary.num_features = 2;

        if (d->clipboardReadHandler || (d->clipboardWriteHandler && d->clipboardWritesEnabled)) {
            attributes->primary.features[attributes->primary.num_features++] = GHOSTTY_DA_FEATURE_CLIPBOARD;
        }

        attributes->secondary.device_type = GHOSTTY_DA_DEVICE_TYPE_VT220;
        attributes->secondary.firmware_version = 10;

        return true;
    });

    setCallback(GHOSTTY_TERMINAL_OPT_RESET, [](GhosttyTerminal, void *data) {
        auto *d = static_cast<Private *>(data);
        d->resetGesture();
        d->notification.reset();
        d->progress = {};

        Q_EMIT d->q->titleChanged({});
        Q_EMIT d->q->workingDirectoryChanged();
    });

    setCallback(GHOSTTY_TERMINAL_OPT_RENDER_HOLD, [](GhosttyTerminal, void *data, bool held) {
        auto *d = static_cast<Private *>(data);

        if (held) {
            // Capture before later bytes in the same feed can change the frame.
            d->capture();
            d->holdTimer.start(std::chrono::milliseconds{150});
        } else {
            d->holdTimer.stop();
        }

        d->held = held;
    });

    setCallback(GHOSTTY_TERMINAL_OPT_CLIPBOARD_WRITE, [](GhosttyTerminal, void *data, const GhosttyClipboardWrite *request) {
        const auto *d = static_cast<Private *>(data);
        GhosttyClipboardWriteReply reply{GHOSTTY_INIT_SIZED(GhosttyClipboardWriteReply)};
        reply.result = GHOSTTY_CLIPBOARD_WRITE_RESULT_DENIED;

        if (d->clipboardWriteHandler && d->clipboardWritesEnabled) {
            const auto mode = request->location == GHOSTTY_CLIPBOARD_LOCATION_STANDARD ? QClipboard::Clipboard : QClipboard::Selection;
            std::unique_ptr<QMimeData> contents;

            if (request->contents_len) {
                contents = std::make_unique<QMimeData>();

                for (size_t i{0}; i < request->contents_len; ++i) {
                    const auto &content = request->contents[i];
                    contents->setData(string(content.mime), QByteArray(reinterpret_cast<const char *>(content.data.ptr), qsizetype(content.data.len)));
                }
            }

            reply.result =
                d->clipboardWriteHandler(std::move(contents), mode) ? GHOSTTY_CLIPBOARD_WRITE_RESULT_SUCCESS : GHOSTTY_CLIPBOARD_WRITE_RESULT_UNSUPPORTED;
        }

        if (request->reply) {
            request->reply(request, &reply);
        }
    });

    bool denied{false};

    // Disable glyph queries because the C API cannot consult the renderer's fonts
    // and would report every system glyph missing.
    ghostty_terminal_set(d->terminal, GHOSTTY_TERMINAL_OPT_GLYPH_PROTOCOL, &denied);
    ghostty_terminal_set(d->terminal, GHOSTTY_TERMINAL_OPT_KITTY_IMAGE_MEDIUM_FILE, &denied);
    ghostty_terminal_set(d->terminal, GHOSTTY_TERMINAL_OPT_KITTY_IMAGE_MEDIUM_TEMP_FILE, nullptr);
    ghostty_terminal_set(d->terminal, GHOSTTY_TERMINAL_OPT_KITTY_IMAGE_MEDIUM_SHARED_MEM, &denied);
    const size_t imageLimit{ImageLimit};
    ghostty_terminal_set(d->terminal, GHOSTTY_TERMINAL_OPT_KITTY_IMAGE_STORAGE_LIMIT, &imageLimit);
    const size_t continuationLimit{1024 * 1024};
    ghostty_terminal_set(d->terminal, GHOSTTY_TERMINAL_OPT_CONTINUATION_MAX_BYTES, &continuationLimit);

    // Enable Ghostty's Unicode width default, which the C library does not set.
    const GhosttyTerminalModeConfig graphemeDefault{GHOSTTY_MODE_GRAPHEME_CLUSTER, true};
    ghostty_terminal_set(d->terminal, GHOSTTY_TERMINAL_OPT_MODE_DEFAULT, &graphemeDefault);

    // Only report mouse motion when the pointer enters a different cell, so hover events don't flood mouse-tracking applications.
    const bool trackLastCell{true};
    ghostty_mouse_encoder_set(d->mouseEncoder, GHOSTTY_MOUSE_ENCODER_OPT_TRACK_LAST_CELL, &trackLastCell);
    setColors(Qt::white, Qt::black, {});
    setScrollbackLines(scrollbackLines);
    resize(d->columns, d->rows, {1, 1});
}

Terminal::~Terminal()
{
    d->assertThread();
}

void Terminal::setClipboardWriteHandler(ClipboardWriteHandler handler)
{
    d->assertThread();
    d->clipboardWriteHandler = std::move(handler);
}

void Terminal::setClipboardWritesEnabled(bool enabled)
{
    d->assertThread();
    d->clipboardWritesEnabled = enabled;
}

void Terminal::setClipboardReadHandler(ClipboardReadHandler handler)
{
    d->assertThread();
    d->clipboardReadHandler = std::move(handler);
    ghostty_terminal_set(d->terminal, GHOSTTY_TERMINAL_OPT_CLIPBOARD_READ,
                         d->clipboardReadHandler ? reinterpret_cast<const void *>(+Private::clipboardReadCallback) : nullptr);
}

QByteArray Terminal::encodeClipboardPaste(QClipboard::Mode location)
{
    d->assertThread();
    if (!d->terminal || !d->clipboardReadHandler || !isModeEnabled(Mode::KittyPasteEvents)) return {};

    auto *clipboard = QGuiApplication::clipboard();
    if (!clipboard || (location == QClipboard::Selection && !clipboard->supportsSelection())) return {};
    const QMimeData *mimeData = clipboard->mimeData(location);
    if (!mimeData) return {};

    QStringList formats = mimeData->formats();
    if (mimeData->hasText()) {
        formats.removeAll(QStringLiteral("text/plain"));
        formats.prepend(QStringLiteral("text/plain"));
    }
    if (formats.isEmpty() || formats.size() > 128) return {};

    QVector<QByteArray> mimeBytes;
    QVector<GhosttyString> mimes;
    mimeBytes.reserve(formats.size());
    mimes.reserve(formats.size());
    qsizetype totalMimeBytes{};
    for (const QString &format : formats) {
        QByteArray bytes = format.toUtf8();
        if (bytes.isEmpty() || bytes.size() > 1024 || bytes.size() > 32 * 1024 - totalMimeBytes) return {};
        totalMimeBytes += bytes.size();
        mimeBytes.append(std::move(bytes));
    }
    for (const QByteArray &bytes : mimeBytes) {
        mimes.append({reinterpret_cast<const uint8_t *>(bytes.constData()), size_t(bytes.size())});
    }

    struct ReaderContext {
        const QMimeData *mimeData;
    } context{mimeData};
    const auto readMime = [](void *userdata, GhosttyString mime, GhosttyWriter writer) {
        const auto *reader = static_cast<const ReaderContext *>(userdata);
        if (!reader || !reader->mimeData || !writer.write || mime.len > 1024) return false;
        const QString name = QString::fromUtf8(reinterpret_cast<const char *>(mime.ptr), qsizetype(mime.len));
        QByteArray bytes;
        if (name == QLatin1String("text/plain") && !reader->mimeData->hasFormat(name) && reader->mimeData->hasText()) {
            bytes = reader->mimeData->text().toUtf8();
        } else if (reader->mimeData->hasFormat(name)) {
            bytes = reader->mimeData->data(name);
        } else {
            return false;
        }
        if (bytes.size() > 64 * 1024 * 1024) return false;
        for (qsizetype offset{}; offset < bytes.size();) {
            const qsizetype count = std::min<qsizetype>(64 * 1024, bytes.size() - offset);
            if (!writer.write(writer.userdata, reinterpret_cast<const uint8_t *>(bytes.constData() + offset), size_t(count))) return false;
            offset += count;
        }
        return true;
    };

    GhosttyPaste paste{GHOSTTY_INIT_SIZED(GhosttyPaste)};
    paste.location = location == QClipboard::Selection ? GHOSTTY_CLIPBOARD_LOCATION_PRIMARY : GHOSTTY_CLIPBOARD_LOCATION_STANDARD;
    paste.source = GHOSTTY_PASTE_SOURCE_CLIPBOARD;
    paste.mimes = mimes.constData();
    paste.mimes_len = size_t(mimes.size());
    paste.reader = {readMime, &context};
    paste.allow_unsafe = false;

    Q_ASSERT(!d->capturingPtyOutput);
    d->capturedPtyOutput.clear();
    d->capturingPtyOutput = true;
    bool pasted{false};
    const GhosttyResult result = ghostty_terminal_paste(d->terminal, &paste, &pasted);
    d->capturingPtyOutput = false;
    if (result != GHOSTTY_SUCCESS || !pasted) {
        d->capturedPtyOutput.clear();
        return {};
    }
    QByteArray output = std::move(d->capturedPtyOutput);
    d->capturedPtyOutput.clear();
    return output;
}

bool Terminal::isValid() const
{
    return d->terminal && d->render && d->error == Error::None;
}

Terminal::Error Terminal::error() const
{
    return d->error;
}

bool Terminal::feed(QByteArrayView bytes)
{
    return feedImpl(bytes,false);
}

bool Terminal::feedGraphicsPreservingCursor(QByteArrayView bytes)
{
    return feedImpl(bytes,true);
}

bool Terminal::feedImpl(QByteArrayView bytes,bool preserveLegacyCursor)
{
    d->assertThread();

    if (!isValid() || d->feeding)
        return false;

    QList<LegacyGraphics::Reply> replies;
    const auto translated=d->legacyGraphics.translate(bytes,{d->columns,d->rows},d->cellPixels,d->frame.background,&replies,preserveLegacyCursor,d->cellScale);
    if(translated)bytes=QByteArrayView(*translated);
    if(bytes.isEmpty()&&replies.isEmpty())return true;
    if(d->compressionEnabled)d->compressionDebt=qMin(qsizetype(256*1024),d->compressionDebt+qMin(bytes.size(),qsizetype(256*1024)));
    d->feeding = true;
    bool processingError{false};
    const auto write=[&](QByteArrayView segment){
        if(segment.isEmpty())return;
        ghostty_terminal_vt_write(d->terminal,reinterpret_cast<const uint8_t *>(segment.data()),size_t(segment.size()));
        bool failed=false;
        ghostty_terminal_get(d->terminal,GHOSTTY_TERMINAL_DATA_VT_PROCESSING_ERROR,&failed);
        processingError|=failed;
    };
    // Interleave adapter responses at exact byte offsets, so a native DA or
    // DSR followed by an iTerm or Sixel query retains reply order.
    qsizetype offset=0;
    bool wroteTerminalInput=false;
    for(const auto &reply:replies){
        write(bytes.sliced(offset,reply.offset-offset));
        offset=reply.offset;
        if(reply.mark)Q_EMIT programMarkRequested();
        else if(reply.paletteChanged&&!reply.terminalInput){
            // A register-only DCS changes earlier shared-palette placements
            // without writing a Kitty image or moving the text cursor.
            wroteTerminalInput=true;
        }
        else if(reply.terminalInput){
            QByteArray rasterBytes=reply.bytes;
            quint32 sharedSixelImageId{};
            if(!reply.sharedSixelPalettePixels.isEmpty()&&!rasterBytes.isEmpty()){
                const auto imageId=d->allocateSharedSixelImageId();
                if(imageId&&tagKittyRaster(rasterBytes,imageId))sharedSixelImageId=imageId;
            }
            const auto writeRaster=[&]{
                write(rasterBytes);
                if(!sharedSixelImageId)return;
                const auto generation=d->graphicsImageGeneration(sharedSixelImageId);
                if(!generation)return;
                const auto retainedBytes=size_t(reply.sharedSixelPalettePixels.size());
                if(!retainedBytes||retainedBytes>SharedSixelPalettePixelLimit)return;
                for(auto it=d->sharedSixelRasters.begin();it!=d->sharedSixelRasters.end();){
                    const auto current=d->graphicsImageGeneration(it.key());
                    if(!current||*current!=it->imageGeneration){
                        d->sharedSixelRasterBytes-=size_t(it->palettePixels.size());
                        it=d->sharedSixelRasters.erase(it);
                    }else ++it;
                }
                if(const auto prior=d->sharedSixelRasters.find(sharedSixelImageId);prior!=d->sharedSixelRasters.end()){
                    d->sharedSixelRasterBytes-=size_t(prior->palettePixels.size());
                    d->sharedSixelRasters.erase(prior);
                }
                if(retainedBytes>SharedSixelPalettePixelLimit-d->sharedSixelRasterBytes)return;
                d->sharedSixelRasters.insert(sharedSixelImageId,{*generation,reply.sixelPixelSize,reply.sharedSixelPalettePixels});
                d->sharedSixelRasterBytes+=retainedBytes;
            };
            if(reply.fixedSixelPosition){
                uint16_t x{},y{};
                if(ghostty_terminal_get(d->terminal,GHOSTTY_TERMINAL_DATA_CURSOR_X,&x)==GHOSTTY_SUCCESS
                    &&ghostty_terminal_get(d->terminal,GHOSTTY_TERMINAL_DATA_CURSOR_Y,&y)==GHOSTTY_SUCCESS){
                    bool pendingWrap{};
                    const bool pendingWrapKnown=ghostty_terminal_get(d->terminal,GHOSTTY_TERMINAL_DATA_CURSOR_PENDING_WRAP,&pendingWrap)==GHOSTTY_SUCCESS;
                    const auto pendingRestore=pendingWrap?formattedPendingWrapRestore(d->terminal,{int(x),int(y)}):QByteArray{};
                    // DECSDM set paints from home. Capture state at the packet's
                    // stream offset, since earlier bytes in this feed may move it.
                    // If the native formatter cannot restore delayed wrap, keep
                    // the cursor untouched and place this image at the cursor.
                    if(!pendingWrapKnown||(pendingWrap&&pendingRestore.isEmpty())){
                        writeRaster();
                        wroteTerminalInput=true;
                        continue;
                    }
                    const bool originMode=d->mode(GHOSTTY_MODE_ORIGIN);
                    if(originMode)write("\x1b[?6l");
                    write("\x1b[1;1H");
                    writeRaster();
                    if(originMode){
                        write("\x1b[?6h");
                        // Re-entering DECOM homes to the active margins.
                        // Restore relative to those margins, including when
                        // horizontal margins are active.
                        uint16_t originX{},originY{};
                        if(ghostty_terminal_get(d->terminal,GHOSTTY_TERMINAL_DATA_CURSOR_X,&originX)==GHOSTTY_SUCCESS
                            &&ghostty_terminal_get(d->terminal,GHOSTTY_TERMINAL_DATA_CURSOR_Y,&originY)==GHOSTTY_SUCCESS){
                            if(pendingWrap&&x>=originX&&y>=originY){
                                const QByteArray restoreCursor=QByteArray("\x1b[")+QByteArray::number(y-originY+1)+';'+QByteArray::number(x-originX+1)+'H';
                                write(restoreCursor);
                                write(pendingRestore);
                            }else if(!pendingWrap){
                                if(y>=originY&&y>originY){
                                    const QByteArray restoreRow=QByteArray("\x1b[")+QByteArray::number(y-originY)+'B';
                                    write(restoreRow);
                                }
                                if(x>=originX&&x>originX){
                                    const QByteArray restoreColumn=QByteArray("\x1b[")+QByteArray::number(x-originX)+'C';
                                    write(restoreColumn);
                                }
                            }
                        }else if(pendingWrap){
                            // The origin margins are still active; the native
                            // formatter emits the best available cell replay.
                            write(pendingRestore);
                        }
                    }else{
                        const QByteArray restoreCursor=QByteArray("\x1b[")+QByteArray::number(y+1)+';'+QByteArray::number(x+1)+'H';
                        write(restoreCursor);
                        if(pendingWrap)write(pendingRestore);
                    }
                    wroteTerminalInput=true;
                }
            }else{
                writeRaster();
                if(reply.sixelAdvanceColumns){
                    // XTerm/RLogin mode 8452 ends at the image's last row.
                    // Move down first, then right; a clamped horizontal move
                    // means the image crossed the active right margin.
                    if(reply.sixelAdvanceLines)write(QByteArray("\x1b" "D").repeated(reply.sixelAdvanceLines));
                    uint16_t startX{};
                    if(ghostty_terminal_get(d->terminal,GHOSTTY_TERMINAL_DATA_CURSOR_X,&startX)==GHOSTTY_SUCCESS){
                        QByteArray advanceCursor{"\x1b["};
                        advanceCursor += QByteArray::number(reply.sixelAdvanceColumns);
                        advanceCursor.append('C');
                        write(advanceCursor);
                        uint16_t endX{};
                        if(ghostty_terminal_get(d->terminal,GHOSTTY_TERMINAL_DATA_CURSOR_X,&endX)!=GHOSTTY_SUCCESS
                            ||int(endX)-int(startX)!=reply.sixelAdvanceColumns)
                            write("\x1b" "D\r");
                    }else{
                        write("\x1b" "D\r");
                    }
                }else if(reply.sixelAdvanceLines){
                    write(QByteArray("\x1b" "D").repeated(reply.sixelAdvanceLines));
                }
                wroteTerminalInput=true;
            }
        }
        else Q_EMIT writeRequested(reply.bytes);
    }
    write(bytes.sliced(offset));
    d->feeding = false;
    if(!d->legacyGraphics.sharedSixelPalette()){
        d->sharedSixelRasters.clear();
        d->sharedSixelRasterBytes=0;
    }
    if(!bytes.isEmpty()||wroteTerminalInput){
        d->tickImages();
        d->invalidateFrame();
    }
    return !processingError;
}

void Terminal::setCellScale(qreal devicePixelRatio)
{
    d->assertThread();
    if(std::isfinite(devicePixelRatio)&&devicePixelRatio>=0.25&&devicePixelRatio<=16)
        d->cellScale=devicePixelRatio;
}

void Terminal::setSixelScrollsRight(bool enabled)
{
    d->assertThread();
    d->legacyGraphics.setSixelScrollsRight(enabled);
}

bool Terminal::resize(int columns, int rows, QSize cellPixels)
{
    d->assertThread();

    if (!isValid())
        return false;

    columns = std::clamp(columns, 1, 65535);
    rows = std::clamp(rows, 1, 65535);

    if (!cellPixels.isEmpty())
        d->cellPixels = cellPixels;

    if (ghostty_terminal_resize(d->terminal, quint16(columns), quint16(rows), quint32(d->cellPixels.width()), quint32(d->cellPixels.height()))
        != GHOSTTY_SUCCESS)
        return false;

    const bool sizeChanged{d->columns != columns || d->rows != rows};
    d->columns = columns;
    d->rows = rows;

    if (sizeChanged) {
        // Reflow can move or rewrite the marked logical row. Expire conservatively.
        d->clearMarks();
        Q_EMIT geometryChanged();
    }

    d->invalidateFrame();

    return true;
}

bool Terminal::snapshot(Frame &frame)
{
    d->assertThread();

    if (!isValid() || (!d->held && d->snapshotPending && !d->capture()))
        return false;

    if(const auto palette=d->legacyGraphics.sharedSixelPalette()){
        for(auto &placement:d->frame.images){
            auto it=d->sharedSixelRasters.find(placement.imageId);
            if(it==d->sharedSixelRasters.cend())continue;
            auto &retained=it.value();
            const qsizetype expected=qsizetype(retained.size.width())*retained.size.height()*3;
            if(placement.imageGeneration!=retained.imageGeneration||placement.image.size()!=retained.size
                ||expected<0||expected!=retained.palettePixels.size())continue;
            if(retained.appliedPalette&&*retained.appliedPalette==*palette
                &&retained.remappedImageRevision==placement.generation)continue;
            auto remapped=placement.image.convertToFormat(QImage::Format_ARGB32);
            if(remapped.isNull())continue;
            for(int y=0;y<retained.size.height();++y){
                auto *line=reinterpret_cast<QRgb *>(remapped.scanLine(y));
                const qsizetype rowOffset=qsizetype(y)*retained.size.width()*3;
                for(int x=0;x<retained.size.width();++x){
                    const qsizetype offset=rowOffset+qsizetype(x)*3;
                    if(retained.palettePixels.at(offset+2)!='\0'){
                        const auto index=quint16(quint8(retained.palettePixels.at(offset)))
                            |(quint16(quint8(retained.palettePixels.at(offset+1)))<<8);
                        if(index<palette->size())line[x]=(*palette)[index];
                    }
                }
            }
            placement.image=std::move(remapped);
            placement.generation=quint64(placement.image.cacheKey());
            retained.appliedPalette=*palette;
            retained.remappedImageRevision=placement.generation;
        }
    }
    frame = d->frame;

    return true;
}

bool Terminal::snapshotWithHistoryFolds(Frame &frame)
{
    d->assertThread();
    Frame physical;
    if (!snapshot(physical)) return false;

    // A selection is expressed in physical grid coordinates. Keep every row
    // involved in it visible so copy and keyboard selection retain their usual
    // terminal semantics.
    GhosttySelection selection{}, ordered{};
    if (ghostty_terminal_get(d->terminal, GHOSTTY_TERMINAL_DATA_SELECTION, &selection) == GHOSTTY_SUCCESS
        && ghostty_terminal_selection_ordered(d->terminal, &selection, GHOSTTY_SELECTION_ORDER_FORWARD, &ordered) == GHOSTTY_SUCCESS) {
        GhosttyPointCoordinate first{}, last{};
        if (ghostty_terminal_point_from_grid_ref(d->terminal, &ordered.start, GHOSTTY_POINT_TAG_SCREEN, &first) == GHOSTTY_SUCCESS
            && ghostty_terminal_point_from_grid_ref(d->terminal, &ordered.end, GHOSTTY_POINT_TAG_SCREEN, &last) == GHOSTTY_SUCCESS) {
            for (qsizetype i = d->folds.size(); i > 0; --i) {
                GhosttyPointCoordinate foldStart{}, foldEnd{};
                const auto &fold = d->folds.at(i - 1);
                if (ghostty_tracked_grid_ref_point(fold.start, GHOSTTY_POINT_TAG_SCREEN, &foldStart) != GHOSTTY_SUCCESS
                    || ghostty_tracked_grid_ref_point(fold.end, GHOSTTY_POINT_TAG_SCREEN, &foldEnd) != GHOSTTY_SUCCESS) continue;
                if (quint32(first.y) < foldEnd.y && quint32(last.y) >= foldStart.y) expandHistoryFold(fold.id);
            }
        }
    }

    struct PositionedFold {
        quint64 id{};
        qint64 first{};
        qint64 end{};
        QString label;
    };
    QVector<PositionedFold> folds;
    for (qsizetype i = d->folds.size(); i > 0; --i) {
        const auto &fold = d->folds.at(i - 1);
        GhosttyPointCoordinate first{}, end{};
        if (ghostty_tracked_grid_ref_point(fold.start, GHOSTTY_POINT_TAG_SCREEN, &first) != GHOSTTY_SUCCESS
            || ghostty_tracked_grid_ref_point(fold.end, GHOSTTY_POINT_TAG_SCREEN, &end) != GHOSTTY_SUCCESS
            || first.y >= end.y || end.y > physical.scrollTotal) {
            ghostty_tracked_grid_ref_free(fold.start);
            ghostty_tracked_grid_ref_free(fold.end);
            d->folds.removeAt(i - 1);
            continue;
        }
        folds.append({fold.id, qint64(first.y), qint64(end.y), fold.label});
    }
    if (folds.isEmpty() || d->held || isModeEnabled(Mode::AlternateScreen)) {
        frame = physical;
        frame.physicalRows.resize(frame.rows.size());
        frame.foldIds.fill(0, frame.rows.size());
        for (qsizetype y = 0; y < frame.rows.size(); ++y)
            frame.physicalRows[y] = qint64(physical.scrollOffset) + y;
        return true;
    }
    std::sort(folds.begin(), folds.end(), [](const PositionedFold &a, const PositionedFold &b) { return a.first < b.first; });

    const qint64 total = qint64(physical.scrollTotal);
    const qint64 visible = physical.rows.size();
    qint64 removedRows{};
    for (const auto &fold : std::as_const(folds))
        removedRows += fold.end - fold.first - 1;
    const quint64 projectedTotal = quint64(qMax<qint64>(0, total - removedRows));

    const auto physicalToProjected = [&folds](qint64 row) {
        qint64 removed{};
        for (const auto &fold : folds) {
            if (row < fold.first) break;
            if (row < fold.end) return fold.first - removed;
            removed += fold.end - fold.first - 1;
        }
        return row - removed;
    };
    const auto projectedToPhysical = [&folds](qint64 row, quint64 *foldId = nullptr) {
        qint64 removed{};
        for (const auto &fold : folds) {
            const qint64 projectedStart = fold.first - removed;
            if (row < projectedStart) break;
            if (row == projectedStart) {
                if (foldId) *foldId = fold.id;
                return fold.first;
            }
            removed += fold.end - fold.first - 1;
        }
        if (foldId) *foldId = 0;
        return row + removed;
    };

    const qint64 maximumProjectedOffset = qMax<qint64>(0, qint64(projectedTotal) - visible);
    const qint64 projectedOffset = std::clamp(physicalToProjected(qint64(physical.scrollOffset)), qint64(0), maximumProjectedOffset);
    Frame projected = physical;
    projected.rows.clear();
    projected.rows.resize(physical.rows.size());
    projected.rowWrapped.fill(false, physical.rows.size());
    projected.rowVersions.fill(physical.generation, physical.rows.size());
    projected.rowIdentities.resize(physical.rows.size());
    projected.physicalRows.fill(-1, physical.rows.size());
    projected.foldIds.fill(0, physical.rows.size());
    projected.images.clear();
    projected.scrollTotal = projectedTotal;
    projected.scrollOffset = quint64(projectedOffset);
    projected.firstRowContinuation = false;
    projected.cursor = {-1, -1};
    projected.selectionEnd.reset();

    const auto displayRowForPhysical = [&physicalToProjected, projectedOffset, visible](qint64 row) -> std::optional<int> {
        const qint64 display = physicalToProjected(row) - projectedOffset;
        if (display < 0 || display >= visible) return {};
        return int(display);
    };
    if (physical.cursor.y() >= 0) {
        const qint64 cursorRow = qint64(physical.scrollOffset) + physical.cursor.y();
        if (const auto display = displayRowForPhysical(cursorRow))
            projected.cursor = {physical.cursor.x(), *display};
    }
    if (physical.selectionEnd) {
        const qint64 selectionRow = qint64(physical.scrollOffset) + physical.selectionEnd->y();
        if (const auto display = displayRowForPhysical(selectionRow))
            projected.selectionEnd = QPoint(physical.selectionEnd->x(), *display);
    }

    QHash<quint64, Frame> sourceFrames;
    sourceFrames.insert(physical.scrollOffset, physical);
    quint64 currentNativeOffset = physical.scrollOffset;
    const qint64 maxNativeOffset = qMax<qint64>(0, total - visible);
    QSet<QPair<quint32, quint32>> emittedImages;
    const auto blankRow = [&physical] {
        QVector<Cell> cells(physical.columns);
        for (auto &cell : cells) {
            cell.foreground = physical.foreground.rgb();
            cell.background = physical.background.rgb();
            cell.underlineColor = physical.foreground.rgb();
        }
        return cells;
    };

    for (qsizetype y = 0; y < projected.rows.size(); ++y) {
        const qint64 displayRow = projectedOffset + y;
        if (displayRow >= qint64(projectedTotal)) {
            projected.rows[y] = blankRow();
            projected.rowIdentities[y] = {physical.terminalId, quint64(displayRow) ^ 0xffffffffffffffffULL};
            continue;
        }
        quint64 foldId{};
        const qint64 physicalRow = projectedToPhysical(displayRow, &foldId);
        if (foldId) {
            const auto fold = std::find_if(folds.cbegin(), folds.cend(), [foldId](const PositionedFold &candidate) {
                return candidate.id == foldId;
            });
            projected.rows[y] = blankRow();
            const QString summary = QStringLiteral("[ %1 lines folded to %2; click to expand ]")
                .arg(fold->end - fold->first).arg(fold->label);
            for (qsizetype x = 0; x < qMin<qsizetype>(summary.size(), projected.columns); ++x) {
                auto &cell = projected.rows[y][x];
                cell.text = summary.mid(x, 1);
                cell.flags = Faint;
            }
            projected.rowIdentities[y] = {physical.terminalId ^ 0xffffffffffffffffULL, foldId};
            projected.rowVersions[y] = physical.generation;
            projected.physicalRows[y] = fold->first;
            projected.foldIds[y] = foldId;
            continue;
        }

        if (physicalRow < 0 || physicalRow >= total) {
            projected.rows[y] = blankRow();
            projected.rowIdentities[y] = {physical.terminalId, quint64(displayRow) ^ 0x8000000000000000ULL};
            continue;
        }
        const quint64 sourceTop = quint64(std::min(physicalRow, maxNativeOffset));
        auto source = sourceFrames.end();
        for (auto candidate = sourceFrames.begin(); candidate != sourceFrames.end(); ++candidate) {
            const qint64 candidateTop = qint64(candidate.key());
            if (physicalRow >= candidateTop && physicalRow < candidateTop + candidate->rows.size()) {
                source = candidate;
                break;
            }
        }
        if (source == sourceFrames.end()) {
            scrollTo(sourceTop);
            Frame captured;
            if (!snapshot(captured)) {
                scrollTo(physical.scrollOffset);
                frame = physical;
                return false;
            }
            currentNativeOffset = captured.scrollOffset;
            const quint64 capturedOffset = captured.scrollOffset;
            source = sourceFrames.insert(capturedOffset, std::move(captured));
        }
        const qsizetype sourceRow = qsizetype(physicalRow - qint64(source.key()));
        if (sourceRow < 0 || sourceRow >= source->rows.size()) {
            projected.rows[y] = blankRow();
            projected.rowIdentities[y] = {physical.terminalId, quint64(displayRow)};
            continue;
        }
        projected.rows[y] = source->rows.at(sourceRow);
        projected.rowWrapped[y] = source->rowWrapped.value(sourceRow);
        projected.rowVersions[y] = source->rowVersions.value(sourceRow, source->generation);
        projected.rowIdentities[y] = source->rowIdentities.value(sourceRow, {physical.terminalId, quint64(physicalRow)});
        projected.physicalRows[y] = physicalRow;
        if (y == 0)
            projected.firstRowContinuation = sourceRow == 0 ? source->firstRowContinuation : source->rowWrapped.value(sourceRow - 1);
        for (const auto &image : source->images) {
            const qint64 imageFirst = qint64(source.key()) + image.cell.y();
            const qint64 imageEnd = imageFirst + qMax(1, image.gridSize.height());
            const bool hidden = std::any_of(folds.cbegin(), folds.cend(), [imageFirst, imageEnd](const PositionedFold &fold) {
                return imageFirst < fold.end && fold.first < imageEnd;
            });
            if (hidden || imageFirst > physicalRow || imageEnd <= physicalRow) continue;
            const auto key = qMakePair(image.imageId, image.placementId);
            if (emittedImages.contains(key)) continue;
            emittedImages.insert(key);
            auto placement = image;
            placement.cell.ry() += int(y) - int(sourceRow);
            projected.images.append(std::move(placement));
        }
    }
    projected.imagesGeneration = physical.imagesGeneration;

    const qint64 wantedNativeOffset = std::clamp(projectedToPhysical(projectedOffset), qint64(0), maxNativeOffset);
    if (qint64(currentNativeOffset) != wantedNativeOffset) scrollTo(quint64(wantedNativeOffset));
    projected.physicalScrollOffset = quint64(wantedNativeOffset);
    frame = std::move(projected);
    return true;
}

void Terminal::scrollToProjected(quint64 offset)
{
    d->assertThread();
    if (d->folds.isEmpty()) {
        scrollTo(offset);
        return;
    }
    Frame physical;
    if (!snapshot(physical)) return;
    QVector<std::pair<qint64, qint64>> folds;
    for (const auto &fold : std::as_const(d->folds)) {
        GhosttyPointCoordinate first{}, end{};
        if (ghostty_tracked_grid_ref_point(fold.start, GHOSTTY_POINT_TAG_SCREEN, &first) == GHOSTTY_SUCCESS
            && ghostty_tracked_grid_ref_point(fold.end, GHOSTTY_POINT_TAG_SCREEN, &end) == GHOSTTY_SUCCESS
            && first.y < end.y)
            folds.append({qint64(first.y), qint64(end.y)});
    }
    std::sort(folds.begin(), folds.end());
    quint64 total = physical.scrollTotal;
    qint64 removed{};
    for (const auto &[first, end] : std::as_const(folds)) removed += end - first - 1;
    total = quint64(qMax<qint64>(0, qint64(total) - removed));
    const quint64 maxOffset = total > quint64(physical.rows.size()) ? total - quint64(physical.rows.size()) : 0;
    qint64 physicalOffset = qMin(offset, maxOffset);
    removed = 0;
    bool mappedToFoldStart = false;
    for (const auto &[first, end] : std::as_const(folds)) {
        const qint64 projectedStart = first - removed;
        if (qint64(physicalOffset) < projectedStart) break;
        if (qint64(physicalOffset) == projectedStart) {
            physicalOffset = first;
            mappedToFoldStart = true;
            break;
        }
        removed += end - first - 1;
    }
    scrollTo(quint64(mappedToFoldStart ? physicalOffset : physicalOffset + removed));
}

void Terminal::scrollProjected(qint64 rows)
{
    d->assertThread();
    Frame projected;
    if (!snapshotWithHistoryFolds(projected)) return;
    const quint64 maximum = projected.scrollTotal > quint64(projected.rows.size())
        ? projected.scrollTotal - quint64(projected.rows.size()) : 0;
    const qint64 next = std::clamp(qint64(projected.scrollOffset) + rows, qint64(0), qint64(maximum));
    scrollToProjected(quint64(next));
}

void Terminal::setImageStorageLimit(size_t bytes)
{
    d->assertThread();
    const size_t limit=std::min(bytes,ImageLimit);
    ghostty_terminal_set(d->terminal,GHOSTTY_TERMINAL_OPT_KITTY_IMAGE_STORAGE_LIMIT,&limit);
    d->invalidateFrame();
}
void Terminal::setScrollbackLines(qint64 lines)
{
    d->assertThread();
    Q_ASSERT(lines >= UnlimitedScrollback);
    const size_t limit{size_t(std::min(quint64(lines), quint64(SIZE_MAX)))};

    // Unlimited removes the line limit. Ghostty still bounds uncompressed page storage.
    const size_t byteLimit{lines > 0 ? SIZE_MAX : lines == 0 ? 0 : size_t{150'000'000}};
    ghostty_terminal_set(d->terminal, GHOSTTY_TERMINAL_OPT_SCROLLBACK_MAX_BYTES, &byteLimit);
    ghostty_terminal_set(d->terminal, GHOSTTY_TERMINAL_OPT_SCROLLBACK_MAX_LINES, lines > 0 ? &limit : nullptr);

    d->compressionEnabled = lines == UnlimitedScrollback;

    if (!d->compressionEnabled) {
        d->compressionTimer.stop();
        d->compressionActivity.reset();
        d->compressionDebt=0;
    }

    d->invalidateFrame();
}

void Terminal::setColors(QColor foreground,
                         QColor background,
                         const QVector<QRgb> &palette,
                         QColor boldForeground,
                         const std::optional<FaintColors> &faintColors)
{
    d->assertThread();
    const auto fg = rgb(foreground), bg = rgb(background);
    GhosttyColorRgb previousForeground{}, previousBackground{}, colors[256]{};
    ghostty_terminal_get(d->terminal, GHOSTTY_TERMINAL_DATA_COLOR_FOREGROUND_DEFAULT, &previousForeground);
    ghostty_terminal_get(d->terminal, GHOSTTY_TERMINAL_DATA_COLOR_BACKGROUND_DEFAULT, &previousBackground);
    ghostty_terminal_get(d->terminal, GHOSTTY_TERMINAL_DATA_COLOR_PALETTE_DEFAULT, colors);
    bool changed{rgb(previousForeground) != rgb(fg) || rgb(previousBackground) != rgb(bg) || d->boldForeground != boldForeground
                 || d->faintColors != faintColors};

    for (qsizetype i{0}; i < std::min<qsizetype>(palette.size(), 256); ++i) {
        const auto color = rgb(QColor::fromRgb(palette[i]));
        changed = changed || rgb(colors[i]) != rgb(color);
        colors[i] = color;
    }

    if (!changed)
        return;

    ghostty_terminal_set(d->terminal, GHOSTTY_TERMINAL_OPT_COLOR_FOREGROUND, &fg);
    ghostty_terminal_set(d->terminal, GHOSTTY_TERMINAL_OPT_COLOR_BACKGROUND, &bg);
    ghostty_terminal_set(d->terminal, GHOSTTY_TERMINAL_OPT_COLOR_PALETTE, colors);
    d->boldForeground = boldForeground;
    d->faintColors = faintColors;

    // Ghostty does not track boldForeground. Mark the frame dirty when it changes.
    const GhosttyRenderStateDirty dirty{GHOSTTY_RENDER_STATE_DIRTY_FULL};
    ghostty_render_state_set(d->render, GHOSTTY_RENDER_STATE_OPT_DIRTY, &dirty);
    d->invalidateFrame();

    if (d->mode(GHOSTTY_MODE_REPORT_COLOR_SCHEME)) {
        char bytes[16];
        size_t length{0};

        if (ghostty_color_scheme_report_encode(colorScheme(bg), reinterpret_cast<uint8_t *>(bytes), sizeof(bytes), &length) == GHOSTTY_SUCCESS)
            Q_EMIT writeRequested(QByteArray(bytes, qsizetype(length)));
    }
}

void Terminal::setBoldRendering(bool useBoldFont, bool useBrightColors)
{
    d->assertThread();

    if (d->useBoldFont == useBoldFont && d->useBrightColors == useBrightColors) {
        return;
    }

    d->useBoldFont = useBoldFont;
    d->useBrightColors = useBrightColors;
    const GhosttyRenderStateDirty dirty{GHOSTTY_RENDER_STATE_DIRTY_FULL};
    ghostty_render_state_set(d->render, GHOSTTY_RENDER_STATE_OPT_DIRTY, &dirty);
    d->invalidateFrame();
}

void Terminal::setDecorations(QColor cursor, QColor cursorText, QColor selectionForeground, QColor selectionBackground)
{
    d->assertThread();
    auto color = rgb(cursor);
    ghostty_terminal_set(d->terminal, GHOSTTY_TERMINAL_OPT_COLOR_CURSOR, cursor.isValid() ? &color : nullptr);
    d->cursorTextColor = cursorText;
    d->selectionForeground = selectionForeground;
    d->selectionBackground = selectionBackground;

    d->invalidateFrame();
}

void Terminal::setDefaultCursor(CursorStyle style, bool blinking)
{
    d->assertThread();
    const auto value = cursorStyle(style);
    ghostty_terminal_set(d->terminal, GHOSTTY_TERMINAL_OPT_DEFAULT_CURSOR_STYLE, &value);
    ghostty_terminal_set(d->terminal, GHOSTTY_TERMINAL_OPT_DEFAULT_CURSOR_BLINK, &blinking);

    d->invalidateFrame();
}

void Terminal::setTerminfoName(QByteArrayView name)
{
    d->assertThread();
    const GhosttyString value{reinterpret_cast<const uint8_t *>(name.data()), size_t(name.size())};
    ghostty_terminal_set(d->terminal, GHOSTTY_TERMINAL_OPT_TERMINFO_NAME, &value);
}

void Terminal::setApplicationIdentity(QByteArrayView identity)
{
    d->assertThread();
    d->identity.clear();

    for (char c : identity) {
        if (c >= 0x20 && c < 0x7f)
            d->identity.append(c);

        if (d->identity.size() == 256)
            break;
    }
}

void Terminal::scroll(qint64 rows)
{
    d->assertThread();
    GhosttyTerminalScrollViewport scroll{GHOSTTY_TERMINAL_SCROLL_VIEWPORT_DELTA, {}};
    scroll.value.delta = intptr_t(std::clamp<qint64>(rows, INTPTR_MIN, INTPTR_MAX));
    ghostty_terminal_scroll_viewport(d->terminal, scroll);

    d->invalidateFrame();
}

void Terminal::scrollTo(quint64 offset)
{
    d->assertThread();
    GhosttyTerminalScrollViewport scrollRequest{GHOSTTY_TERMINAL_SCROLL_VIEWPORT_ROW, {}};
    scrollRequest.value.row = size_t(std::min(offset, quint64(SIZE_MAX)));
    ghostty_terminal_scroll_viewport(d->terminal, scrollRequest);

    d->invalidateFrame();
}

void Terminal::scrollBottom()
{
    d->assertThread();
    ghostty_terminal_scroll_viewport(d->terminal, {GHOSTTY_TERMINAL_SCROLL_VIEWPORT_BOTTOM, {}});

    d->invalidateFrame();
}

void Terminal::scrollPrompt(int delta)
{
    d->assertThread();
    GhosttyTerminalScrollViewport scrollRequest{GHOSTTY_TERMINAL_SCROLL_VIEWPORT_DELTA_PROMPT, {}};
    scrollRequest.value.delta_prompt = delta;
    ghostty_terminal_scroll_viewport(d->terminal, scrollRequest);

    d->invalidateFrame();
}

quint64 Terminal::markSelectionOrViewport()
{
    d->assertThread();
    if (!isValid() || isModeEnabled(Mode::AlternateScreen) || d->marks.size() >= 64) {
        return 0;
    }
    GhosttySelection selection{};
    GhosttySelection ordered{};
    auto cell = d->ref({0, 0});
    if (ghostty_terminal_get(d->terminal, GHOSTTY_TERMINAL_DATA_SELECTION, &selection) == GHOSTTY_SUCCESS
        && ghostty_terminal_selection_ordered(d->terminal, &selection, GHOSTTY_SELECTION_ORDER_FORWARD, &ordered) == GHOSTTY_SUCCESS) {
        cell = ordered.start;
    }
    GhosttyTrackedGridRef reference{};
    if (!d->track(cell, &reference)) {
        if (reference) {
            ghostty_tracked_grid_ref_free(reference);
        }
        return 0;
    }
    const auto id = d->nextMark++;
    d->marks.insert(id, reference);
    return id;
}

quint64 Terminal::markActiveCursor()
{
    d->assertThread();
    if(!isValid()||isModeEnabled(Mode::AlternateScreen)||d->marks.size()>=64)return 0;
    uint16_t y{};
    if(ghostty_terminal_get(d->terminal,GHOSTTY_TERMINAL_DATA_CURSOR_Y,&y)!=GHOSTTY_SUCCESS)return 0;
    // Active coordinates, not viewport coordinates: the user may be reading
    // older history while the foreground program sets a mark at the cursor.
    GhosttyGridRef cell{};
    if(ghostty_terminal_grid_ref(d->terminal,point({0,int(y)},GHOSTTY_POINT_TAG_ACTIVE),&cell)!=GHOSTTY_SUCCESS)return 0;
    GhosttyTrackedGridRef reference{};
    if(!d->track(cell,&reference)){
        if(reference)ghostty_tracked_grid_ref_free(reference);
        return 0;
    }
    const auto id=d->nextMark++;
    d->marks.insert(id,reference);
    return id;
}

std::optional<int> Terminal::activeCursorHistoryRow() const
{
    d->assertThread();
    uint16_t y{};
    GhosttyGridRef cell{};
    GhosttyPointCoordinate coordinate{};
    if (!isValid() || isModeEnabled(Mode::AlternateScreen)
        || ghostty_terminal_get(d->terminal, GHOSTTY_TERMINAL_DATA_CURSOR_Y, &y) != GHOSTTY_SUCCESS
        || ghostty_terminal_grid_ref(d->terminal, point({0, int(y)}, GHOSTTY_POINT_TAG_ACTIVE), &cell) != GHOSTTY_SUCCESS
        || ghostty_terminal_point_from_grid_ref(d->terminal, &cell, GHOSTTY_POINT_TAG_SCREEN, &coordinate) != GHOSTTY_SUCCESS
        || coordinate.y > quint32(INT_MAX)) return {};
    return int(coordinate.y);
}

quint64 Terminal::markHistoryRow(int row)
{
    d->assertThread();
    if (!isValid() || isModeEnabled(Mode::AlternateScreen) || row < 0 || row >= historyGridRows()
        || d->marks.size() >= 64) return 0;
    GhosttyGridRef cell{};
    if (ghostty_terminal_grid_ref(d->terminal, point({0, row}, GHOSTTY_POINT_TAG_SCREEN), &cell) != GHOSTTY_SUCCESS)
        return 0;
    GhosttyTrackedGridRef reference{};
    if (!d->track(cell, &reference)) {
        if (reference) ghostty_tracked_grid_ref_free(reference);
        return 0;
    }
    const auto id = d->nextMark++;
    d->marks.insert(id, reference);
    return id;
}

std::optional<int> Terminal::historyRowForMark(quint64 id) const
{
    d->assertThread();
    GhosttyPointCoordinate coordinate{};
    if (!isValid() || isModeEnabled(Mode::AlternateScreen) || !d->marks.contains(id)
        || ghostty_tracked_grid_ref_point(d->marks.value(id), GHOSTTY_POINT_TAG_SCREEN, &coordinate) != GHOSTTY_SUCCESS
        || coordinate.y >= quint32(historyGridRows()) || coordinate.y > quint32(INT_MAX)) return {};
    return int(coordinate.y);
}

quint64 Terminal::foldHistoryFromMark(quint64 markId, int throughRow, QString label)
{
    d->assertThread();
    if (!isValid() || isModeEnabled(Mode::AlternateScreen) || label.isEmpty() || label.size() > 100
        || !d->marks.contains(markId) || throughRow < 0 || throughRow >= historyGridRows()) return 0;
    const auto startRow = historyRowForMark(markId);
    if (!startRow || throughRow - *startRow < 2) return 0;

    for (qsizetype i = d->folds.size(); i > 0; --i) {
        auto &existing = d->folds[i - 1];
        GhosttyPointCoordinate first{}, last{};
        if (ghostty_tracked_grid_ref_point(existing.start, GHOSTTY_POINT_TAG_SCREEN, &first) != GHOSTTY_SUCCESS
            || ghostty_tracked_grid_ref_point(existing.end, GHOSTTY_POINT_TAG_SCREEN, &last) != GHOSTTY_SUCCESS) {
            ghostty_tracked_grid_ref_free(existing.start);
            ghostty_tracked_grid_ref_free(existing.end);
            d->folds.removeAt(i - 1);
            continue;
        }
        const bool overlaps = *startRow < int(last.y) && int(first.y) < throughRow;
        if (!overlaps) continue;
        if (int(first.y) != *startRow || existing.label != label) return 0;
        if (throughRow <= int(last.y)) return existing.id;

        GhosttyGridRef endCell{};
        GhosttyTrackedGridRef endReference{};
        if (ghostty_terminal_grid_ref(d->terminal, point({0, throughRow}, GHOSTTY_POINT_TAG_SCREEN), &endCell) != GHOSTTY_SUCCESS
            || !d->track(endCell, &endReference)) {
            if (endReference) ghostty_tracked_grid_ref_free(endReference);
            return 0;
        }
        ghostty_tracked_grid_ref_free(existing.end);
        existing.end = endReference;
        d->invalidateFrame();
        Q_EMIT frameChanged();
        return existing.id;
    }

    GhosttyGridRef startCell{}, endCell{};
    GhosttyTrackedGridRef startReference{}, endReference{};
    if (ghostty_terminal_grid_ref(d->terminal, point({0, *startRow}, GHOSTTY_POINT_TAG_SCREEN), &startCell) != GHOSTTY_SUCCESS
        || ghostty_terminal_grid_ref(d->terminal, point({0, throughRow}, GHOSTTY_POINT_TAG_SCREEN), &endCell) != GHOSTTY_SUCCESS
        || !d->track(startCell, &startReference) || !d->track(endCell, &endReference)) {
        if (startReference) ghostty_tracked_grid_ref_free(startReference);
        if (endReference) ghostty_tracked_grid_ref_free(endReference);
        return 0;
    }
    const quint64 id = d->nextFold++;
    d->folds.append({id, startReference, endReference, std::move(label)});
    d->invalidateFrame();
    Q_EMIT frameChanged();
    return id;
}

bool Terminal::expandHistoryFold(quint64 id)
{
    d->assertThread();
    for (qsizetype i = 0; i < d->folds.size(); ++i) {
        if (d->folds.at(i).id != id) continue;
        ghostty_tracked_grid_ref_free(d->folds.at(i).start);
        ghostty_tracked_grid_ref_free(d->folds.at(i).end);
        d->folds.removeAt(i);
        d->invalidateFrame();
        Q_EMIT frameChanged();
        return true;
    }
    return false;
}

void Terminal::expandAllHistoryFolds()
{
    d->assertThread();
    if (d->folds.isEmpty()) return;
    d->clearFolds();
    d->invalidateFrame();
    Q_EMIT frameChanged();
}

bool Terminal::hasHistoryFolds() const
{
    d->assertThread();
    return !d->folds.isEmpty();
}

bool Terminal::markAvailable(quint64 id) const
{
    d->assertThread();
    GhosttyPointCoordinate point{};
    return isValid() && !isModeEnabled(Mode::AlternateScreen) && d->marks.contains(id)
        && ghostty_tracked_grid_ref_point(d->marks.value(id), GHOSTTY_POINT_TAG_SCREEN, &point) == GHOSTTY_SUCCESS;
}

bool Terminal::scrollToMark(quint64 id)
{
    d->assertThread();
    GhosttyPointCoordinate point{};
    if (!markAvailable(id)
        || ghostty_tracked_grid_ref_point(d->marks.value(id), GHOSTTY_POINT_TAG_SCREEN, &point) != GHOSTTY_SUCCESS) {
        return false;
    }
    for (qsizetype i = d->folds.size(); i > 0; --i) {
        GhosttyPointCoordinate first{}, end{};
        const auto &fold = d->folds.at(i - 1);
        if (ghostty_tracked_grid_ref_point(fold.start, GHOSTTY_POINT_TAG_SCREEN, &first) == GHOSTTY_SUCCESS
            && ghostty_tracked_grid_ref_point(fold.end, GHOSTTY_POINT_TAG_SCREEN, &end) == GHOSTTY_SUCCESS
            && point.y >= first.y && point.y < end.y)
            expandHistoryFold(fold.id);
    }
    scrollTo(point.y);
    return true;
}

void Terminal::removeMark(quint64 id)
{
    d->assertThread();
    if (const auto reference = d->marks.take(id)) {
        ghostty_tracked_grid_ref_free(reference);
    }
}

bool Terminal::select(QPoint first, QPoint last, bool rectangle)
{
    d->assertThread();
    d->resetGesture();
    GhosttySelection selection{};
    selection.start = d->ref(first);
    selection.end = d->ref(last);
    selection.rectangle = rectangle;

    return selection.start.node && selection.end.node && d->setSelection(&selection);
}

bool Terminal::selectionGesture(const SelectionEvent &input)
{
    d->assertThread();
    GhosttySelectionGestureEventType type{GHOSTTY_SELECTION_GESTURE_EVENT_TYPE_PRESS};

    switch (input.type) {
    case SelectionEvent::Type::Press:
        type = GHOSTTY_SELECTION_GESTURE_EVENT_TYPE_PRESS;
        break;
    case SelectionEvent::Type::Release:
        type = GHOSTTY_SELECTION_GESTURE_EVENT_TYPE_RELEASE;
        break;
    case SelectionEvent::Type::Drag:
        type = GHOSTTY_SELECTION_GESTURE_EVENT_TYPE_DRAG;
        break;
    case SelectionEvent::Type::Autoscroll:
        type = GHOSTTY_SELECTION_GESTURE_EVENT_TYPE_AUTOSCROLL_TICK;
        break;
    }

    Handle<GhosttySelectionGestureEvent, ghostty_selection_gesture_event_free> event;

    if (ghostty_selection_gesture_event_new(nullptr, event.out(), type) != GHOSTTY_SUCCESS)
        return false;

    const GhosttySurfacePosition position{input.position.x(), input.position.y()};

    if (input.type != SelectionEvent::Type::Release) {
        constexpr GhosttyCodepoints boundaries{WordSeparators, std::size(WordSeparators)};

        if (ghostty_selection_gesture_event_set(event, GHOSTTY_SELECTION_GESTURE_EVENT_OPT_WORD_BOUNDARY_CODEPOINTS, &boundaries) != GHOSTTY_SUCCESS)
            return false;
    }

    if (input.type != SelectionEvent::Type::Autoscroll) {
        const auto ref = d->ref(input.cell);
        ghostty_selection_gesture_event_set(event, GHOSTTY_SELECTION_GESTURE_EVENT_OPT_REF, ref.node ? &ref : nullptr);
    }

    if (input.type == SelectionEvent::Type::Press) {
        d->wordAnchor.reset();
        const uint64_t time{input.timestamp * 1000000};
        const uint64_t interval{quint64(input.repeatInterval) * 1000000};
        const double distance{double(input.repeatDistance)};
        ghostty_selection_gesture_event_set(event, GHOSTTY_SELECTION_GESTURE_EVENT_OPT_TIME_NS, &time);
        ghostty_selection_gesture_event_set(event, GHOSTTY_SELECTION_GESTURE_EVENT_OPT_REPEAT_INTERVAL_NS, &interval);
        ghostty_selection_gesture_event_set(event, GHOSTTY_SELECTION_GESTURE_EVENT_OPT_REPEAT_DISTANCE, &distance);
        ghostty_selection_gesture_event_set(event, GHOSTTY_SELECTION_GESTURE_EVENT_OPT_POSITION, &position);

        if (input.rectangle || d->gestureBehavior() == GHOSTTY_SELECTION_GESTURE_BEHAVIOR_LINE) {
            const auto repeat = input.rectangle ? GHOSTTY_SELECTION_GESTURE_BEHAVIOR_CELL : GHOSTTY_SELECTION_GESTURE_BEHAVIOR_WORD;
            const GhosttySelectionGestureBehaviors behavior{GHOSTTY_SELECTION_GESTURE_BEHAVIOR_CELL, repeat, repeat};
            ghostty_selection_gesture_event_set(event, GHOSTTY_SELECTION_GESTURE_EVENT_OPT_BEHAVIORS, &behavior);
        }
    } else if (input.type != SelectionEvent::Type::Release) {
        const GhosttySelectionGestureGeometry geometry{quint32(d->columns), quint32(d->cellPixels.width()), 0, quint32(d->rows * d->cellPixels.height())};
        ghostty_selection_gesture_event_set(event, GHOSTTY_SELECTION_GESTURE_EVENT_OPT_POSITION, &position);
        ghostty_selection_gesture_event_set(event, GHOSTTY_SELECTION_GESTURE_EVENT_OPT_GEOMETRY, &geometry);
        ghostty_selection_gesture_event_set(event, GHOSTTY_SELECTION_GESTURE_EVENT_OPT_RECTANGLE, &input.rectangle);

        if (input.type == SelectionEvent::Type::Autoscroll) {
            const GhosttyPointCoordinate viewport{quint16(input.cell.x()), quint32(input.cell.y())};
            ghostty_selection_gesture_event_set(event, GHOSTTY_SELECTION_GESTURE_EVENT_OPT_VIEWPORT, &viewport);
        }
    }

    GhosttyTerminalScrollbar before{};

    if (input.type == SelectionEvent::Type::Autoscroll)
        ghostty_terminal_get(d->terminal, GHOSTTY_TERMINAL_DATA_SCROLLBAR, &before);

    GhosttySelection selection{};
    const auto result = ghostty_selection_gesture_event(d->gesture, d->terminal, event, &selection);

    if (result != GHOSTTY_SUCCESS && result != GHOSTTY_NO_VALUE)
        return false;

    if (input.type == SelectionEvent::Type::Release)
        return true;

    if (result == GHOSTTY_NO_VALUE && input.type == SelectionEvent::Type::Drag) {
        // A word or line drag without a new range should retain the selection.
        if (d->gestureBehavior() != GHOSTTY_SELECTION_GESTURE_BEHAVIOR_CELL)
            return true;
    }

    bool viewportChanged{false};

    if (input.type == SelectionEvent::Type::Autoscroll) {
        GhosttyTerminalScrollbar after{};
        ghostty_terminal_get(d->terminal, GHOSTTY_TERMINAL_DATA_SCROLLBAR, &after);
        viewportChanged = before.offset != after.offset;

        if (result == GHOSTTY_NO_VALUE) {
            if (viewportChanged)
                d->invalidateFrame();

            return true;
        }
    }

    if (result == GHOSTTY_SUCCESS && d->gestureBehavior() == GHOSTTY_SELECTION_GESTURE_BEHAVIOR_WORD) {
        // Update the frame after autoscrolling or we'll check the wrong row for links.
        if (viewportChanged) {
            d->contentInvalidated = true;
            d->snapshotPending = true;
        }

        if (!d->contentInvalidated || (!d->held && d->capture()))
            d->adjustWordSelection(input, selection);
    }

    return d->setSelection(result == GHOSTTY_SUCCESS ? &selection : nullptr, viewportChanged);
}

bool Terminal::canExtendSelectionGesture() const
{
    d->assertThread();
    GhosttyGridRef anchor{};

    return hasSelection() && ghostty_selection_gesture_get(d->gesture, d->terminal, GHOSTTY_SELECTION_GESTURE_DATA_ANCHOR, &anchor) == GHOSTTY_SUCCESS;
}

bool Terminal::isSelectionClick() const
{
    d->assertThread();
    bool dragged{false};

    return ghostty_selection_gesture_get(d->gesture, d->terminal, GHOSTTY_SELECTION_GESTURE_DATA_DRAGGED, &dragged) == GHOSTTY_SUCCESS && !dragged;
}

bool Terminal::selectionAutoscroll() const
{
    d->assertThread();
    GhosttySelectionGestureAutoscroll value{GHOSTTY_SELECTION_GESTURE_AUTOSCROLL_NONE};
    ghostty_selection_gesture_get(d->gesture, d->terminal, GHOSTTY_SELECTION_GESTURE_DATA_AUTOSCROLL, &value);

    return value != GHOSTTY_SELECTION_GESTURE_AUTOSCROLL_NONE;
}

void Terminal::cancelSelectionGesture()
{
    d->assertThread();
    d->resetGesture();
}

std::optional<QPoint> Terminal::adjustSelection(SelectionAdjustment adjustment, bool extendSelection)
{
    d->assertThread();
    GhosttySelectionAdjust nativeAdjustment;

    switch (adjustment) {
    case SelectionAdjustment::Left:
        nativeAdjustment = GHOSTTY_SELECTION_ADJUST_LEFT;
        break;
    case SelectionAdjustment::Right:
        nativeAdjustment = GHOSTTY_SELECTION_ADJUST_RIGHT;
        break;
    case SelectionAdjustment::Up:
        nativeAdjustment = GHOSTTY_SELECTION_ADJUST_UP;
        break;
    case SelectionAdjustment::Down:
        nativeAdjustment = GHOSTTY_SELECTION_ADJUST_DOWN;
        break;
    case SelectionAdjustment::Start:
        nativeAdjustment = GHOSTTY_SELECTION_ADJUST_HOME;
        break;
    case SelectionAdjustment::End:
        nativeAdjustment = GHOSTTY_SELECTION_ADJUST_END;
        break;
    case SelectionAdjustment::PageUp:
        nativeAdjustment = GHOSTTY_SELECTION_ADJUST_PAGE_UP;
        break;
    case SelectionAdjustment::PageDown:
        nativeAdjustment = GHOSTTY_SELECTION_ADJUST_PAGE_DOWN;
        break;
    case SelectionAdjustment::StartOfLine:
        nativeAdjustment = GHOSTTY_SELECTION_ADJUST_BEGINNING_OF_LINE;
        break;
    case SelectionAdjustment::EndOfLine:
        nativeAdjustment = GHOSTTY_SELECTION_ADJUST_END_OF_LINE;
        break;
    default:
        std::unreachable();
    }

    GhosttySelection selection{};

    if (ghostty_terminal_get(d->terminal, GHOSTTY_TERMINAL_DATA_SELECTION, &selection) != GHOSTTY_SUCCESS
        || ghostty_terminal_selection_adjust(d->terminal, &selection, nativeAdjustment) != GHOSTTY_SUCCESS)
        return std::nullopt;

    if (!extendSelection)
        selection.start = selection.end;

    GhosttyPointCoordinate end{};

    if (ghostty_terminal_point_from_grid_ref(d->terminal, &selection.end, GHOSTTY_POINT_TAG_SCREEN, &end) != GHOSTTY_SUCCESS)
        return std::nullopt;

    const bool selectionChanged{!d->selectionEquals(&selection)};

    if (selectionChanged && ghostty_terminal_set(d->terminal, GHOSTTY_TERMINAL_OPT_SELECTION, &selection) != GHOSTTY_SUCCESS)
        return std::nullopt;

    GhosttyTerminalScrollbar scrollbar{};
    ghostty_terminal_get(d->terminal, GHOSTTY_TERMINAL_DATA_SCROLLBAR, &scrollbar);
    const quint64 offset{std::clamp(quint64(scrollbar.offset), end.y >= quint32(d->rows) ? quint64(end.y - d->rows + 1) : 0, quint64(end.y))};
    const bool viewportChanged{offset != scrollbar.offset};

    if (viewportChanged) {
        GhosttyTerminalScrollViewport scrollRequest{};
        scrollRequest.tag = GHOSTTY_TERMINAL_SCROLL_VIEWPORT_ROW;
        scrollRequest.value.row = offset;
        ghostty_terminal_scroll_viewport(d->terminal, scrollRequest);
        ghostty_terminal_get(d->terminal, GHOSTTY_TERMINAL_DATA_SCROLLBAR, &scrollbar);
    }

    // Preserve the raw native endpoint for vertical movement. Its displayed
    // cursor skips wide-character and wrapping spacers in the new viewport.
    QPoint cursor{int(end.x), int(end.y - scrollbar.offset)};

    while (cursor.x() > 0) {
        const auto ref = d->ref(cursor);
        GhosttyCell cell{};
        GhosttyCellWide wide{GHOSTTY_CELL_WIDE_NARROW};

        if (ghostty_grid_ref_cell(&ref, &cell) != GHOSTTY_SUCCESS || ghostty_cell_get(cell, GHOSTTY_CELL_DATA_WIDE, &wide) != GHOSTTY_SUCCESS
            || (wide != GHOSTTY_CELL_WIDE_SPACER_TAIL && wide != GHOSTTY_CELL_WIDE_SPACER_HEAD))
            break;

        --cursor.rx();
    }

    if (viewportChanged)
        d->invalidateFrame();
    else if (selectionChanged) {
        d->snapshotPending = true;
        Q_EMIT frameChanged();
    }

    return cursor;
}

bool Terminal::hasSelection() const
{
    d->assertThread();
    GhosttySelection selection{};

    return ghostty_terminal_get(d->terminal, GHOSTTY_TERMINAL_DATA_SELECTION, &selection) == GHOSTTY_SUCCESS;
}

void Terminal::clearSelection()
{
    d->assertThread();
    d->resetGesture();
    d->setSelection(nullptr);
}

bool Terminal::selectAll()
{
    d->assertThread();
    d->resetGesture();
    GhosttySelection selection{};

    return ghostty_terminal_select_all(d->terminal, &selection) == GHOSTTY_SUCCESS && d->setSelection(&selection);
}

int Terminal::historyGridRows() const
{
    d->assertThread();
    GhosttyTerminalScrollbar scrollbar{};
    if (!isValid() || isModeEnabled(Mode::AlternateScreen)
        || ghostty_terminal_get(d->terminal, GHOSTTY_TERMINAL_DATA_SCROLLBAR, &scrollbar) != GHOSTTY_SUCCESS
        || scrollbar.total > INT_MAX) return 0;
    return int(scrollbar.total);
}

std::optional<HistoryGridRow> Terminal::historyGridRow(int y) const
{
    d->assertThread();
    if (y < 0 || y >= historyGridRows()) return std::nullopt;
    GhosttyGridRef reference{};
    GhosttyRow row{};
    bool graphemes{};
    HistoryGridRow result;
    if (ghostty_terminal_grid_ref(d->terminal, point({0, y}, GHOSTTY_POINT_TAG_SCREEN), &reference) != GHOSTTY_SUCCESS
        || ghostty_grid_ref_row(&reference, &row) != GHOSTTY_SUCCESS
        || ghostty_row_get(row, GHOSTTY_ROW_DATA_WRAP, &result.wraps) != GHOSTTY_SUCCESS
        || ghostty_row_get(row, GHOSTTY_ROW_DATA_GRAPHEME, &graphemes) != GHOSTTY_SUCCESS) return std::nullopt;
    result.text.reserve(d->columns);
    result.firstColumns.reserve(d->columns);
    result.lastColumns.reserve(d->columns);
    for (int x = 0; x < d->columns; ++x) {
        reference.x = uint16_t(x);
        GhosttyCell cell{};
        GhosttyCellWide wide{};
        uint32_t cp{};
        const GhosttyCellData keys[] = {GHOSTTY_CELL_DATA_WIDE, GHOSTTY_CELL_DATA_CODEPOINT};
        void *values[] = {&wide, &cp};
        if (ghostty_grid_ref_cell(&reference, &cell) != GHOSTTY_SUCCESS
            || ghostty_cell_get_multi(cell, std::size(keys), keys, values, nullptr) != GHOSTTY_SUCCESS) return std::nullopt;
        if (wide == GHOSTTY_CELL_WIDE_SPACER_HEAD || wide == GHOSTTY_CELL_WIDE_SPACER_TAIL) continue;
        const int end = wide == GHOSTTY_CELL_WIDE_WIDE ? qMin(x + 1, int(d->columns) - 1) : x;
        QString glyph;
        if (cp && graphemes) {
            // Use the native formatter for rows containing combining clusters.
            // The cell selection preserves the entire cluster, not just its base.
            GhosttySelection selection{reference, reference, false};
            glyph = formattedText(d->terminal, &selection);
        }
        if (glyph.isEmpty()) {
            const char32_t scalar = cp ? char32_t(cp) : U' ';
            glyph = QString::fromUcs4(&scalar, 1);
        }
        result.text += glyph;
        for (qsizetype i = 0; i < glyph.size(); ++i) {
            result.firstColumns.append(x);
            result.lastColumns.append(end);
        }
    }
    if (!result.wraps) {
        while (result.text.endsWith(u' ')) {
            result.text.chop(1);
            result.firstColumns.removeLast();
            result.lastColumns.removeLast();
        }
    }
    return result;
}

bool Terminal::selectHistoryGrid(QPoint first, QPoint last)
{
    d->assertThread();
    const int rows = historyGridRows();
    if (first.x() < 0 || first.x() >= d->columns || last.x() < 0 || last.x() >= d->columns
        || first.y() < 0 || last.y() < first.y() || last.y() >= rows
        || (first.y() == last.y() && first.x() > last.x())) return false;
    GhosttySelection selection{};
    if (ghostty_terminal_grid_ref(d->terminal, point(first, GHOSTTY_POINT_TAG_SCREEN), &selection.start) != GHOSTTY_SUCCESS
        || ghostty_terminal_grid_ref(d->terminal, point(last, GHOSTTY_POINT_TAG_SCREEN), &selection.end) != GHOSTTY_SUCCESS) return false;
    scrollTo(quint64(first.y()));
    d->resetGesture();
    return d->setSelection(&selection);
}

QString Terminal::linkAtHistoryGrid(QPoint cell) const
{
    d->assertThread();
    if (cell.x() < 0 || cell.x() >= d->columns || cell.y() < 0 || cell.y() >= historyGridRows()) return {};
    GhosttyGridRef reference{};
    if (ghostty_terminal_grid_ref(d->terminal, point(cell, GHOSTTY_POINT_TAG_SCREEN), &reference) != GHOSTTY_SUCCESS) return {};
    return QString::fromUtf8(hyperlinkUri(reference));
}

std::unique_ptr<Search> Terminal::createSearch()
{
    d->assertThread();
    auto search = std::unique_ptr<Search>{new Search};
    search->d->terminal = this;
    ghostty_search_new(nullptr, &search->d->handle, d->terminal);

    return search;
}

bool Terminal::selectSearchMatch(const Search &search, bool forward)
{
    d->assertThread();
    GhosttyTerminalScrollbar before{};
    ghostty_terminal_get(d->terminal, GHOSTTY_TERMINAL_DATA_SCROLLBAR, &before);

    if ((forward ? ghostty_search_select_next(search.d->handle) : ghostty_search_select_prev(search.d->handle)) != GHOSTTY_SUCCESS)
        return false;

    GhosttyTerminalScrollbar after{};
    ghostty_terminal_get(d->terminal, GHOSTTY_TERMINAL_DATA_SCROLLBAR, &after);

    if (before.offset != after.offset)
        d->invalidateFrame();

    return true;
}

bool Terminal::applySearchSelection(const Search &search)
{
    d->assertThread();
    GhosttySelection selection{};
    const auto result = ghostty_search_get(search.d->handle, GHOSTTY_SEARCH_DATA_SELECTED_MATCH, &selection);

    if (result != GHOSTTY_SUCCESS && result != GHOSTTY_NO_VALUE) {
        return false;
    }

    d->resetGesture();

    return d->setSelection(result == GHOSTTY_SUCCESS ? &selection : nullptr);
}

std::optional<QRegion> Terminal::searchViewportMatches(const Search &search) const
{
    d->assertThread();

    // A synchronized-output frame can precede the live search data. Never
    // paint current match positions over that frozen terminal content.
    if (d->held)
        return QRegion{};

    GhosttySelectionBuffer buffer{};
    const auto result = ghostty_search_get(search.d->handle, GHOSTTY_SEARCH_DATA_VIEWPORT_MATCHES, &buffer);

    if (result != GHOSTTY_SUCCESS && result != GHOSTTY_OUT_OF_SPACE)
        return std::nullopt;

    QVector<GhosttySelection> matches(qsizetype(buffer.len));
    buffer.ptr = matches.data();
    buffer.cap = size_t(matches.size());

    if (ghostty_search_get(search.d->handle, GHOSTTY_SEARCH_DATA_VIEWPORT_MATCHES, &buffer) != GHOSTTY_SUCCESS)
        return std::nullopt;

    GhosttyTerminalScrollbar viewport{};
    ghostty_terminal_get(d->terminal, GHOSTTY_TERMINAL_DATA_SCROLLBAR, &viewport);
    const auto position = [&](GhosttyGridRef ref) -> std::optional<QPoint> {
        GhosttyPointCoordinate point{};

        if (ghostty_terminal_point_from_grid_ref(d->terminal, &ref, GHOSTTY_POINT_TAG_VIEWPORT, &point) == GHOSTTY_SUCCESS)
            return QPoint(point.x, int(point.y));

        // A wrapped match can cross a viewport edge. Resolve only these
        // offscreen endpoints in screen coordinates, then clip its rows.
        if (ghostty_terminal_point_from_grid_ref(d->terminal, &ref, GHOSTTY_POINT_TAG_SCREEN, &point) != GHOSTTY_SUCCESS)
            return std::nullopt;

        return QPoint(point.x, int(std::clamp(qint64(point.y) - qint64(viewport.offset), qint64(-1), qint64(d->rows))));
    };
    QRegion region;

    for (const auto &match : std::as_const(matches)) {
        const auto start = position(match.start);
        auto end = position(match.end);

        if (!start || !end)
            continue;

        if (isWide(match.end))
            end->rx() += 1;

        for (int y{qMax(0, start->y())}; y <= qMin(d->rows - 1, end->y()); ++y) {
            const int first{y == start->y() ? start->x() : 0};
            const int last{y == end->y() ? qMin(d->columns - 1, end->x()) : d->columns - 1};
            region += QRect(first, y, last - first + 1, 1);
        }
    }

    return region;
}

QString Terminal::selectionText() const
{
    d->assertThread();
    GhosttySelection selection{};

    return ghostty_terminal_get(d->terminal, GHOSTTY_TERMINAL_DATA_SELECTION, &selection) == GHOSTTY_SUCCESS ? formattedText(d->terminal, &selection)
                                                                                                             : QString{};
}

QString Terminal::historyText() const
{
    d->assertThread();

    return formattedText(d->terminal);
}

std::unique_ptr<HistoryReader> Terminal::createHistoryReader()
{
    return createRecentHistoryReader(0);
}

std::unique_ptr<HistoryReader> Terminal::createRecentHistoryReader(uint32_t maxRows)
{
    d->assertThread();
    auto reader = std::unique_ptr<HistoryReader>{new HistoryReader};
    reader->d->owner = this;
    reader->d->terminal = d->terminal;

    if (!reader->d->initialize(maxRows)) {
        return {};
    }

    return reader;
}

QString Terminal::commandOutput() const
{
    d->assertThread();
    GhosttySelection search{};

    if (ghostty_terminal_grid_ref(d->terminal, point({d->columns - 1, d->rows - 1}, GHOSTTY_POINT_TAG_ACTIVE), &search.end) != GHOSTTY_SUCCESS)
        return {};

    search.start = search.end;

    // Find the latest output cell before calling select_output to avoid repeated
    // history scans when the shell provides no semantic prompt markers.
    for (;;) {
        GhosttyCell candidate{0};
        bool hasText{false};
        GhosttyCellSemanticContent semantic{GHOSTTY_CELL_SEMANTIC_OUTPUT};
        const GhosttyCellData keys[] = {GHOSTTY_CELL_DATA_HAS_TEXT, GHOSTTY_CELL_DATA_SEMANTIC_CONTENT};
        void *values[] = {&hasText, &semantic};

        if (ghostty_grid_ref_cell(&search.end, &candidate) != GHOSTTY_SUCCESS
            || ghostty_cell_get_multi(candidate, std::size(keys), keys, values, nullptr) != GHOSTTY_SUCCESS)
            return {};

        if (hasText && semantic == GHOSTTY_CELL_SEMANTIC_OUTPUT) {
            GhosttySelection selection{};

            return ghostty_terminal_select_output(d->terminal, &search.end, &selection) == GHOSTTY_SUCCESS ? formattedText(d->terminal, &selection) : QString();
        }

        const auto previous = search.end;

        if (ghostty_terminal_selection_adjust(d->terminal, &search, GHOSTTY_SELECTION_ADJUST_LEFT) != GHOSTTY_SUCCESS || sameCell(search.end, previous))
            return {};
    }
}

std::optional<std::pair<QPoint,QPoint>> Terminal::latestCommandRange(int newestIndex) const
{
    d->assertThread();
    if (newestIndex < 1 || newestIndex > 100 || isModeEnabled(Mode::AlternateScreen)) return {};
    GhosttySelection search{};
    if (ghostty_terminal_grid_ref(d->terminal, point({d->columns - 1, d->rows - 1}, GHOSTTY_POINT_TAG_ACTIVE), &search.end) != GHOSTTY_SUCCESS)
        return {};
    search.start = search.end;

    const auto before = [&] {
        const auto previous = search.end;
        return ghostty_terminal_selection_adjust(d->terminal, &search, GHOSTTY_SELECTION_ADJUST_LEFT) == GHOSTTY_SUCCESS
            && !sameCell(search.end, previous);
    };
    const auto earlier = [](QPoint left, QPoint right) {
        return left.y() < right.y() || (left.y() == right.y() && left.x() < right.x());
    };
    std::optional<QPoint> laterStart;
    // Bound the synchronous scan of gaps between semantic ranges. Native
    // output selection skips each entire range; never count an overlapping
    // range or approximate an unavailable historical result.
    for (int inspected = 0; inspected < 300000; ++inspected) {
        GhosttyCell candidate{};
        bool hasText{};
        GhosttyCellSemanticContent semantic{GHOSTTY_CELL_SEMANTIC_OUTPUT};
        const GhosttyCellData keys[] = {GHOSTTY_CELL_DATA_HAS_TEXT, GHOSTTY_CELL_DATA_SEMANTIC_CONTENT};
        void *values[] = {&hasText, &semantic};
        if (ghostty_grid_ref_cell(&search.end, &candidate) != GHOSTTY_SUCCESS
            || ghostty_cell_get_multi(candidate, std::size(keys), keys, values, nullptr) != GHOSTTY_SUCCESS)
            return {};

        if (hasText && semantic == GHOSTTY_CELL_SEMANTIC_OUTPUT) {
            GhosttySelection selection{};
            GhosttyPointCoordinate first{}, last{};
            if (ghostty_terminal_select_output(d->terminal, &search.end, &selection) != GHOSTTY_SUCCESS
                || ghostty_terminal_point_from_grid_ref(d->terminal, &selection.start, GHOSTTY_POINT_TAG_SCREEN, &first) != GHOSTTY_SUCCESS
                || ghostty_terminal_point_from_grid_ref(d->terminal, &selection.end, GHOSTTY_POINT_TAG_SCREEN, &last) != GHOSTTY_SUCCESS
                || first.y > INT_MAX || last.y > INT_MAX) return {};
            const auto firstPoint = QPoint(first.x, int(first.y));
            const auto lastPoint = QPoint(last.x, int(last.y));
            // Native Select Output intentionally falls back to all text before
            // the first retained prompt when no preceding mark exists. That
            // is useful for manual copying, but is not a marked command range.
            // Refuse this boundary rather than index possibly unmarked text.
            if (firstPoint == QPoint(0, 0) || earlier(lastPoint, firstPoint)
                || (laterStart && !earlier(lastPoint, *laterStart))) return {};
            if (--newestIndex == 0) return std::pair{firstPoint, lastPoint};
            laterStart = firstPoint;
            search.start = search.end = selection.start;
        }

        if (!before()) return {};
    }
    return {};
}

bool Terminal::selectCommandOutput(int newestIndex)
{
    d->assertThread();
    const auto range = latestCommandRange(newestIndex);
    return range && selectHistoryGrid(range->first, range->second);
}

QString Terminal::linkAt(QPoint cell) const
{
    d->assertThread();
    return QString::fromUtf8(hyperlinkUri(d->ref(cell)));
}

QString Terminal::workingDirectoryUrl() const
{
    d->assertThread();
    GhosttyString value{};
    ghostty_terminal_get(d->terminal, GHOSTTY_TERMINAL_DATA_PWD, &value);

    return string(value);
}

void Terminal::clearScrollback()
{
    d->assertThread();
    d->clearMarks();
    clearSelection();
    size_t previous{0};
    const auto result = ghostty_terminal_get(d->terminal, GHOSTTY_TERMINAL_DATA_SCROLLBACK_MAX_BYTES, &previous);
    const size_t limit{result == GHOSTTY_NO_VALUE ? SIZE_MAX : previous};
    const size_t zero{0};
    ghostty_terminal_set(d->terminal, GHOSTTY_TERMINAL_OPT_SCROLLBACK_MAX_BYTES, &zero);
    ghostty_terminal_set(d->terminal, GHOSTTY_TERMINAL_OPT_SCROLLBACK_MAX_BYTES, &limit);

    d->invalidateFrame();
}

void Terminal::clearProcessMetadata()
{
    d->assertThread();
    ghostty_terminal_set(d->terminal, GHOSTTY_TERMINAL_OPT_PWD, nullptr);
    ghostty_terminal_set(d->terminal, GHOSTTY_TERMINAL_OPT_TITLE, nullptr);
    d->progress = {};
    d->notification.reset();
}

void Terminal::reset()
{
    d->assertThread();
    d->clearMarks();
    clearSelection();
    d->legacyGraphics.reset();
    d->sharedSixelRasters.clear();
    d->sharedSixelRasterBytes=0;
    d->nextSharedSixelImageId=FirstSharedSixelImageId;
    ghostty_terminal_reset(d->terminal);
    d->progress = {};
    d->notification.reset();

    Q_EMIT titleChanged({});
    Q_EMIT workingDirectoryChanged();

    d->invalidateFrame();
}

Progress Terminal::progress() const
{
    d->assertThread();

    return d->progress;
}

std::optional<Notification> Terminal::takeNotification()
{
    d->assertThread();

    return std::exchange(d->notification, std::nullopt);
}

QByteArray Terminal::encodeKey(const QKeyEvent &event, KeyboardLocks locks)
{
    d->assertThread();

    if (event.type() != QEvent::KeyPress && event.type() != QEvent::KeyRelease)
        return {};

    const auto input = keyInput(event);
    ghostty_key_encoder_set_from_terminal(d->keyEncoder, d->terminal);
    ghostty_key_event_set_action(d->keyEvent, input.action);
    ghostty_key_event_set_key(d->keyEvent, input.key);
    ghostty_key_event_set_mods(d->keyEvent, input.modifiers | (locks.capsLock ? GHOSTTY_MODS_CAPS_LOCK : 0) | (locks.numLock ? GHOSTTY_MODS_NUM_LOCK : 0));
    ghostty_key_event_set_consumed_mods(d->keyEvent, input.consumedModifiers);
    ghostty_key_event_set_unshifted_codepoint(d->keyEvent, input.codepoint);
    ghostty_key_event_set_utf8(d->keyEvent, {reinterpret_cast<const uint8_t *>(input.text.constData()), size_t(input.text.size())});
    QByteArray result(128, Qt::Uninitialized);
    size_t length{0};
    auto status = ghostty_key_encoder_encode(d->keyEncoder, d->keyEvent, reinterpret_cast<uint8_t *>(result.data()), size_t(result.size()), &length);

    if (status == GHOSTTY_OUT_OF_SPACE) {
        result.resize(qsizetype(length));
        status = ghostty_key_encoder_encode(d->keyEncoder, d->keyEvent, reinterpret_cast<uint8_t *>(result.data()), length, &length);
    }

    if (status != GHOSTTY_SUCCESS)
        return {};

    result.resize(qsizetype(length));

    return result;
}

QByteArray Terminal::encodeMouse(const MouseEvent &event)
{
    d->assertThread();
    ghostty_mouse_encoder_set_from_terminal(d->mouseEncoder, d->terminal);
    GhosttyMouseEncoderSize size{GHOSTTY_INIT_SIZED(GhosttyMouseEncoderSize)};
    size.screen_width = quint32(std::max(1.0, event.size.width()));
    size.screen_height = quint32(std::max(1.0, event.size.height()));
    size.cell_width = quint32(std::max(1.0, event.cellSize.width()));
    size.cell_height = quint32(std::max(1.0, event.cellSize.height()));
    ghostty_mouse_encoder_set(d->mouseEncoder, GHOSTTY_MOUSE_ENCODER_OPT_SIZE, &size);
    const bool pressed{event.buttons != Qt::NoButton};
    ghostty_mouse_encoder_set(d->mouseEncoder, GHOSTTY_MOUSE_ENCODER_OPT_ANY_BUTTON_PRESSED, &pressed);
    ghostty_mouse_event_set_action(d->mouseEvent,
                                   event.action == MouseEvent::Action::Press         ? GHOSTTY_MOUSE_ACTION_PRESS
                                       : event.action == MouseEvent::Action::Release ? GHOSTTY_MOUSE_ACTION_RELEASE
                                                                                     : GHOSTTY_MOUSE_ACTION_MOTION);
    GhosttyMouseButton button{GHOSTTY_MOUSE_BUTTON_UNKNOWN};

    switch (event.wheel) {
    case MouseEvent::WheelDirection::Up:
        button = GHOSTTY_MOUSE_BUTTON_FOUR;
        break;
    case MouseEvent::WheelDirection::Down:
        button = GHOSTTY_MOUSE_BUTTON_FIVE;
        break;
    case MouseEvent::WheelDirection::Left:
        button = GHOSTTY_MOUSE_BUTTON_SIX;
        break;
    case MouseEvent::WheelDirection::Right:
        button = GHOSTTY_MOUSE_BUTTON_SEVEN;
        break;
    case MouseEvent::WheelDirection::None:
        switch (event.button) {
        case Qt::LeftButton:
            button = GHOSTTY_MOUSE_BUTTON_LEFT;
            break;
        case Qt::MiddleButton:
            button = GHOSTTY_MOUSE_BUTTON_MIDDLE;
            break;
        case Qt::RightButton:
            button = GHOSTTY_MOUSE_BUTTON_RIGHT;
            break;
        case Qt::BackButton:
            button = GHOSTTY_MOUSE_BUTTON_EIGHT;
            break;
        case Qt::ForwardButton:
            button = GHOSTTY_MOUSE_BUTTON_NINE;
            break;
        case Qt::ExtraButton3:
            button = GHOSTTY_MOUSE_BUTTON_TEN;
            break;
        case Qt::ExtraButton4:
            button = GHOSTTY_MOUSE_BUTTON_ELEVEN;
            break;
        default:
            break;
        }
    }

    if (button != GHOSTTY_MOUSE_BUTTON_UNKNOWN)
        ghostty_mouse_event_set_button(d->mouseEvent, button);
    else
        ghostty_mouse_event_clear_button(d->mouseEvent);
    ghostty_mouse_event_set_mods(d->mouseEvent, ghosttyModifiers(event.modifiers));
    ghostty_mouse_event_set_position(d->mouseEvent, {float(event.position.x()), float(event.position.y())});
    QByteArray result(128, Qt::Uninitialized);
    size_t length{0};

    if (ghostty_mouse_encoder_encode(d->mouseEncoder, d->mouseEvent, reinterpret_cast<uint8_t *>(result.data()), size_t(result.size()), &length)
        != GHOSTTY_SUCCESS)
        return {};

    result.resize(qsizetype(length));

    return result;
}

QByteArray Terminal::encodeFocus(bool focused) const
{
    d->assertThread();

    if (!isModeEnabled(Mode::FocusEvents))
        return {};

    char bytes[8];
    size_t length{0};

    if (ghostty_focus_encode(focused ? GHOSTTY_FOCUS_GAINED : GHOSTTY_FOCUS_LOST, reinterpret_cast<uint8_t *>(bytes), sizeof(bytes), &length)
        != GHOSTTY_SUCCESS)
        return {};

    return QByteArray(bytes, qsizetype(length));
}

QByteArray Terminal::encodePaste(QByteArray data) const
{
    return encodePaste(std::move(data), isModeEnabled(Mode::BracketedPaste));
}

QByteArray Terminal::encodePaste(QByteArray data, bool bracketed) const
{
    d->assertThread();
    QByteArray result(data.size() + 32, Qt::Uninitialized);
    size_t length{0};

    if (ghostty_paste_encode(data.data(),
                             size_t(data.size()),
                             bracketed,
                             reinterpret_cast<uint8_t *>(result.data()),
                             size_t(result.size()),
                             &length)
        != GHOSTTY_SUCCESS)
        return {};

    result.resize(qsizetype(length));

    return result;
}

bool Terminal::isModeEnabled(Mode mode) const
{
    d->assertThread();

    switch (mode) {
    case Mode::BracketedPaste:
        return d->mode(GHOSTTY_MODE_BRACKETED_PASTE);
    case Mode::FocusEvents:
        return d->mode(GHOSTTY_MODE_FOCUS_EVENT);
    case Mode::AlternateScroll:
        return d->mode(GHOSTTY_MODE_MOUSE_ALTERNATE_SCROLL);
    case Mode::SynchronizedOutput:
        return d->mode(GHOSTTY_MODE_SYNCHRONIZED_OUTPUT);
    case Mode::KittyPasteEvents:
        return d->mode(GHOSTTY_MODE_KITTY_PASTE_EVENTS);
    case Mode::AlternateScreen: {
        GhosttyTerminalScreen screen{GHOSTTY_TERMINAL_SCREEN_PRIMARY};
        ghostty_terminal_get(d->terminal, GHOSTTY_TERMINAL_DATA_ACTIVE_SCREEN, &screen);

        return screen == GHOSTTY_TERMINAL_SCREEN_ALTERNATE;
    }
    }

    return false;
}

Qt::CursorShape Terminal::mouseCursorShape() const
{
    d->assertThread();
    GhosttyMouseShape shape{GHOSTTY_MOUSE_SHAPE_TEXT};
    ghostty_terminal_get(d->terminal, GHOSTTY_TERMINAL_DATA_MOUSE_SHAPE, &shape);

    switch (shape) {
    case GHOSTTY_MOUSE_SHAPE_HELP:
        return Qt::WhatsThisCursor;
    case GHOSTTY_MOUSE_SHAPE_POINTER:
        return Qt::PointingHandCursor;
    case GHOSTTY_MOUSE_SHAPE_PROGRESS:
        return Qt::BusyCursor;
    case GHOSTTY_MOUSE_SHAPE_WAIT:
        return Qt::WaitCursor;
    case GHOSTTY_MOUSE_SHAPE_CELL:
    case GHOSTTY_MOUSE_SHAPE_CROSSHAIR:
        return Qt::CrossCursor;
    case GHOSTTY_MOUSE_SHAPE_TEXT:
    case GHOSTTY_MOUSE_SHAPE_VERTICAL_TEXT:
        return Qt::IBeamCursor;
    case GHOSTTY_MOUSE_SHAPE_ALIAS:
        return Qt::DragLinkCursor;
    case GHOSTTY_MOUSE_SHAPE_COPY:
        return Qt::DragCopyCursor;
    case GHOSTTY_MOUSE_SHAPE_MOVE:
    case GHOSTTY_MOUSE_SHAPE_ALL_SCROLL:
        return Qt::SizeAllCursor;
    case GHOSTTY_MOUSE_SHAPE_NO_DROP:
    case GHOSTTY_MOUSE_SHAPE_NOT_ALLOWED:
        return Qt::ForbiddenCursor;
    case GHOSTTY_MOUSE_SHAPE_GRAB:
        return Qt::OpenHandCursor;
    case GHOSTTY_MOUSE_SHAPE_GRABBING:
        return Qt::ClosedHandCursor;
    case GHOSTTY_MOUSE_SHAPE_COL_RESIZE:
        return Qt::SplitHCursor;
    case GHOSTTY_MOUSE_SHAPE_ROW_RESIZE:
        return Qt::SplitVCursor;
    case GHOSTTY_MOUSE_SHAPE_N_RESIZE:
    case GHOSTTY_MOUSE_SHAPE_S_RESIZE:
    case GHOSTTY_MOUSE_SHAPE_NS_RESIZE:
        return Qt::SizeVerCursor;
    case GHOSTTY_MOUSE_SHAPE_E_RESIZE:
    case GHOSTTY_MOUSE_SHAPE_W_RESIZE:
    case GHOSTTY_MOUSE_SHAPE_EW_RESIZE:
        return Qt::SizeHorCursor;
    case GHOSTTY_MOUSE_SHAPE_NE_RESIZE:
    case GHOSTTY_MOUSE_SHAPE_SW_RESIZE:
    case GHOSTTY_MOUSE_SHAPE_NESW_RESIZE:
        return Qt::SizeBDiagCursor;
    case GHOSTTY_MOUSE_SHAPE_NW_RESIZE:
    case GHOSTTY_MOUSE_SHAPE_SE_RESIZE:
    case GHOSTTY_MOUSE_SHAPE_NWSE_RESIZE:
        return Qt::SizeFDiagCursor;
    default:
        return Qt::ArrowCursor;
    }
}

bool Terminal::mouseTracking() const
{
    d->assertThread();
    bool enabled{false};
    ghostty_terminal_get(d->terminal, GHOSTTY_TERMINAL_DATA_MOUSE_TRACKING, &enabled);

    return enabled;
}

std::optional<bool> Terminal::mouseShiftCapture() const
{
    d->assertThread();
    bool capture{false};

    if (ghostty_terminal_get(d->terminal, GHOSTTY_TERMINAL_DATA_MOUSE_SHIFT_CAPTURE, &capture) != GHOSTTY_SUCCESS) {
        return std::nullopt;
    }

    return capture;
}

void Terminal::endSynchronizedOutput()
{
    d->assertThread();
    GhosttyTerminalModeConfig config{GHOSTTY_MODE_SYNCHRONIZED_OUTPUT, false};
    ghostty_terminal_set(d->terminal, GHOSTTY_TERMINAL_OPT_MODE, &config);
    d->held = false;
    d->holdTimer.stop();

    d->invalidateFrame();
}

QString Terminal::version()
{
    GhosttyString value{};
    ghostty_build_info(GHOSTTY_BUILD_INFO_VERSION_STRING, &value);

    return string(value);
}
}
