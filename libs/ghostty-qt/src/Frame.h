// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: LGPL-2.1-only OR LGPL-3.0-only OR LicenseRef-KDE-Accepted-LGPL

#pragma once

#include <QColor>
#include <QImage>
#include <QPoint>
#include <QRect>
#include <QRegion>
#include <QSize>
#include <QString>
#include <QVector>
#include <array>
#include <optional>

namespace GhosttyQt
{
enum CellFlag : quint16 {
    BoldFont = 1,
    Italic = 2,
    Underline = 4,
    Strike = 8,
    Faint = 16,
    Invisible = 32,
    Selected = 64,
    Blink = 128,
    Overline = 256,
    Inverse = 512,
    ImagePlaceholder = 1024,
};

struct Cell {
    QString text;
    QRgb foreground{qRgb(255, 255, 255)};
    QRgb background{qRgb(0, 0, 0)};
    QRgb underlineColor{qRgb(255, 255, 255)};
    quint16 flags{0};
    quint8 width{1}; // 0: wide spacer; 1: normal; 2: wide leader.
    quint8 underline{0}; // None, single, double, curly, dotted, dashed.
    bool defaultBackground{true};
    bool prompt{false};

    bool operator==(const Cell &) const = default;
};

enum class CursorStyle {
    Beam,
    Block,
    Underline,
    HollowBlock
};

enum class ImageLayer {
    BelowBackground,
    BelowText,
    AboveText
};

struct ImagePlacement {
    quint32 imageId{0};
    quint32 placementId{0};
    quint64 imageGeneration{0}; // Native image revision before any frame-local remapping.
    quint64 generation{0}; // Opaque pixel revision, unique across screen switches and resets.
    ImageLayer layer{ImageLayer::AboveText};
    qint32 z{0};
    QPoint cell;
    QPoint pixelOffset;
    QSize pixelSize;
    QSize gridSize;
    QRect source;
    QImage image;
};

struct Frame {
    quint64 terminalId{0}; // Producer identity. Generations are local to this terminal.
    QVector<QVector<Cell>> rows;
    QVector<bool> rowWrapped;
    bool firstRowContinuation{false};
    QVector<quint64> rowVersions;
    QVector<std::array<quint64, 2>> rowIdentities;
    // Present on projected frames. Maps each visible row to its retained
    // physical scrollback row. Synthetic summaries point to the first hidden row.
    QVector<qint64> physicalRows;
    // Nonzero on synthetic summary rows, identifying the fold to expand.
    QVector<quint64> foldIds;
    // Native scrollback row shown at viewport row zero for projected frames.
    quint64 physicalScrollOffset{0};
    QVector<ImagePlacement> images; // Paint order: layer, z, imageId, placementId.
    quint64 generation{0};
    quint64 imagesGeneration{0};

    int columns{0};
    QSize cellPixels{1, 1};
    std::optional<QPoint> selectionEnd;
    QPoint cursor{-1, -1};
    bool cursorVisible{false};
    bool cursorBlinking{false};
    bool hasBlinkingText{false}; // Maintained incrementally by the renderer state producer.
    bool cursorWideTail{false};
    CursorStyle cursorStyle{CursorStyle::Block};

    QColor foreground;
    QColor background;
    QColor cursorColor; // Invalid uses the cell foreground.
    QColor cursorTextColor; // Invalid uses the cell background.
    QColor selectionForeground;
    QColor selectionBackground;

    quint64 scrollTotal{0};
    quint64 scrollOffset{0};

    [[nodiscard]] QPoint glyphStart(QPoint cell) const
    {
        if (cell.y() >= 0 && cell.y() < rows.size() && cell.x() < rows[cell.y()].size()) {
            const auto &row = rows[cell.y()];

            while (cell.x() > 0 && row[cell.x()].width == 0)
                --cell.rx();
        }

        return cell;
    }
};

struct CellHighlight {
    QRegion cells; // Viewport cell coordinates.
    QColor foreground;
    QColor background;
    quint16 styleMask{0};
    quint16 styleFlags{0};
    bool overrideForeground{true};
    bool overrideBackground{true};

    bool operator==(const CellHighlight &) const = default;
};
}
