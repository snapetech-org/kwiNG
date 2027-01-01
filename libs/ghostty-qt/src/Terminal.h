// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: LGPL-2.1-only OR LGPL-3.0-only OR LicenseRef-KDE-Accepted-LGPL

#pragma once

#include "Frame.h"

#include <QByteArray>
#include <QByteArrayView>
#include <QClipboard>
#include <QColor>
#include <QHash>
#include <QObject>
#include <QPoint>
#include <QPointF>
#include <QRegion>
#include <QSize>
#include <QSizeF>
#include <QString>
#include <QStringList>
#include <QVector>
#include <Qt>
#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <utility>

class QKeyEvent;
class QMimeData;

namespace GhosttyQt
{
class Search;
class HistoryReader;

enum class Mode {
    BracketedPaste,
    FocusEvents,
    AlternateScreen,
    AlternateScroll,
    SynchronizedOutput,
    KittyPasteEvents,
};

struct KeyboardLocks {
    bool capsLock{false};
    bool numLock{false};
};

struct SelectionEvent {
    enum class Type {
        Press,
        Release,
        Drag,
        Autoscroll,
    };

    Type type{Type::Press};
    QPoint cell;
    QPointF position; // Physical pixels relative to the terminal grid.
    quint64 timestamp{0}; // Monotonic input timestamp in milliseconds.
    int repeatInterval{0};
    int repeatDistance{0};
    bool rectangle{false};
    std::function<QRegion(const Frame &, QPoint)> linkAt{};
};

enum class SelectionAdjustment {
    Left,
    Right,
    Up,
    Down,
    Start,
    End,
    PageUp,
    PageDown,
    StartOfLine,
    EndOfLine,
};

struct Progress {
    enum class State {
        None,
        Normal,
        Error,
        Indeterminate,
        Paused,
    };

    State state{State::None};
    int percent{-1}; // Unknown, or a value from 0 to 100.
};

struct ProgramStatus {
    enum class State {
        Idle,
        Done,
        Working,
        Error,
        Blocked,
        Clear
    };

    State state{State::Idle};
    QString id;
    QString message;
};

struct Notification {
    QString title;
    QString body;
};

struct ClipboardReadRequest {
    QClipboard::Mode location{QClipboard::Clipboard};
    QStringList mimeTypes;
    bool listAvailable{false};
    QString name;
    bool granted{false};
    bool canRemember{false};
};

struct ClipboardReadReply {
    enum class Result {
        Success,
        Denied,
        Unsupported,
        Busy,
        IoError,
    };

    Result result{Result::Denied};
    QHash<QString, QByteArray> contents;
    QStringList available;
    bool remember{false};
};

struct FaintColors {
    QColor foreground;
    QColor background;
    std::array<QColor, 8> ansi;

    bool operator==(const FaintColors &) const = default;
};

struct MouseEvent {
    enum class Action {
        Press,
        Release,
        Move
    };

    enum class WheelDirection {
        None,
        Up,
        Down,
        Left,
        Right
    };

    Action action{Action::Press};
    Qt::MouseButton button{Qt::NoButton};
    Qt::MouseButtons buttons{Qt::NoButton};
    WheelDirection wheel{WheelDirection::None};
    Qt::KeyboardModifiers modifiers{Qt::NoModifier};
    QPointF position{};
    QSizeF cellSize{};
    QSizeF size{};
};

// A physical row with UTF-16 offsets mapped back to actual terminal cells.
struct HistoryGridRow {
    QString text;
    QVector<int> firstColumns;
    QVector<int> lastColumns;
    bool wraps{};
};

class Terminal final : public QObject
{
    Q_OBJECT

public:
    enum class Error {
        None,
        AllocationFailed,
        RenderStateFailed,
    };
    Q_ENUM(Error)

    static constexpr qint64 UnlimitedScrollback{-1};

    explicit Terminal(int columns = 80, int rows = 24, qint64 scrollbackLines = UnlimitedScrollback, QObject *parent = nullptr);
    ~Terminal() override;

    [[nodiscard]] bool isValid() const;
    [[nodiscard]] Error error() const;

    bool feed(QByteArrayView bytes);
    // For reviewed tmux passthrough only: decoded legacy placements may not
    // independently move the authoritative server-side cursor.
    bool feedGraphicsPreservingCursor(QByteArrayView bytes);
    bool resize(int columns, int rows, QSize cellPixels = {});
    void setCellScale(qreal devicePixelRatio);
    void setSixelScrollsRight(bool enabled);
    bool snapshot(Frame &frame);

    void setScrollbackLines(qint64 lines);
    void setImageStorageLimit(size_t bytes);
    void setColors(QColor foreground,
                   QColor background,
                   const QVector<QRgb> &palette,
                   QColor boldForeground = {},
                   const std::optional<FaintColors> &faintColors = {});
    void setBoldRendering(bool useBoldFont, bool useBrightColors);
    // An invalid cursorText uses the cell background.
    void setDecorations(QColor cursor, QColor cursorText, QColor selectionForeground, QColor selectionBackground);
    void setDefaultCursor(CursorStyle style, bool blinking);
    void setTerminfoName(QByteArrayView name);
    void setApplicationIdentity(QByteArrayView identity);

    // Runs synchronously during feed(). Null contents clears the destination.
    // Return false when the destination is unsupported. The handler owns contents.
    using ClipboardWriteHandler = std::function<bool(std::unique_ptr<QMimeData>, QClipboard::Mode)>;
    void setClipboardWriteHandler(ClipboardWriteHandler handler);
    void setClipboardWritesEnabled(bool enabled);
    using ClipboardReadHandler = std::function<ClipboardReadReply(const ClipboardReadRequest &)>;
    void setClipboardReadHandler(ClipboardReadHandler handler);
    [[nodiscard]] QByteArray encodeClipboardPaste(QClipboard::Mode location);

    void scroll(qint64 rows);
    void scrollTo(quint64 offset);
    void scrollBottom();
    void scrollPrompt(int delta);
    [[nodiscard]] quint64 markSelectionOrViewport();
    [[nodiscard]] quint64 markActiveCursor();
    [[nodiscard]] std::optional<int> activeCursorHistoryRow() const;
    [[nodiscard]] quint64 markHistoryRow(int row);
    [[nodiscard]] std::optional<int> historyRowForMark(quint64 id) const;
    [[nodiscard]] bool markAvailable(quint64 id) const;
    bool scrollToMark(quint64 id);
    void removeMark(quint64 id);
    [[nodiscard]] quint64 foldHistoryFromMark(quint64 markId, int throughRow, QString label);
    bool expandHistoryFold(quint64 id);
    void expandAllHistoryFolds();
    [[nodiscard]] bool hasHistoryFolds() const;
    [[nodiscard]] bool snapshotWithHistoryFolds(Frame &frame);
    void scrollToProjected(quint64 offset);
    void scrollProjected(qint64 rows);

    bool select(QPoint first, QPoint last, bool rectangle = false);
    bool selectionGesture(const SelectionEvent &event);
    [[nodiscard]] bool canExtendSelectionGesture() const;
    [[nodiscard]] bool isSelectionClick() const;
    [[nodiscard]] bool selectionAutoscroll() const;
    void cancelSelectionGesture();
    [[nodiscard]] std::optional<QPoint> adjustSelection(SelectionAdjustment adjustment, bool extendSelection);
    [[nodiscard]] bool hasSelection() const;
    void clearSelection();
    bool selectAll();
    [[nodiscard]] std::unique_ptr<Search> createSearch();
    [[nodiscard]] int historyGridRows() const;
    [[nodiscard]] std::optional<std::pair<QPoint,QPoint>> latestCommandRange(int newestIndex = 1) const;
    bool selectCommandOutput(int newestIndex = 1);
    [[nodiscard]] std::optional<HistoryGridRow> historyGridRow(int row) const;
    bool selectHistoryGrid(QPoint first, QPoint last);
    [[nodiscard]] QString linkAtHistoryGrid(QPoint cell) const;
    [[nodiscard]] std::unique_ptr<HistoryReader> createHistoryReader();
    [[nodiscard]] std::unique_ptr<HistoryReader> createRecentHistoryReader(uint32_t maxRows);

    [[nodiscard]] QString selectionText() const;
    [[nodiscard]] QString historyText() const;
    [[nodiscard]] QString commandOutput() const;
    [[nodiscard]] QString linkAt(QPoint cell) const;
    [[nodiscard]] QString workingDirectoryUrl() const;

    void clearScrollback();
    void clearProcessMetadata(); // Retains screen, modes and history for a new process.
    void reset();

    [[nodiscard]] Progress progress() const;
    [[nodiscard]] std::optional<Notification> takeNotification();

    [[nodiscard]] QByteArray encodeKey(const QKeyEvent &event, KeyboardLocks locks = {});
    [[nodiscard]] QByteArray encodeMouse(const MouseEvent &event);
    [[nodiscard]] QByteArray encodeFocus(bool focused) const;
    [[nodiscard]] QByteArray encodePaste(QByteArray data) const;
    [[nodiscard]] QByteArray encodePaste(QByteArray data, bool bracketed) const;

    [[nodiscard]] bool isModeEnabled(Mode mode) const;
    [[nodiscard]] Qt::CursorShape mouseCursorShape() const;
    [[nodiscard]] bool mouseTracking() const;
    [[nodiscard]] std::optional<bool> mouseShiftCapture() const;

    [[nodiscard]] static QString version();

Q_SIGNALS:
    void writeRequested(const QByteArray &bytes);
    void titleChanged(const QString &title);
    void workingDirectoryChanged();
    void bell();
    void programMarkRequested();
    void programStatusReported(const GhosttyQt::ProgramStatus &status);
    void frameChanged();
    void geometryChanged();
    void errorOccurred(GhosttyQt::Terminal::Error error);

private:
    bool feedImpl(QByteArrayView bytes,bool preserveLegacyCursor);
    friend class Search;
    bool selectSearchMatch(const Search &search, bool forward);
    bool applySearchSelection(const Search &search);
    std::optional<QRegion> searchViewportMatches(const Search &search) const;
    void endSynchronizedOutput();

    class Private;
    std::unique_ptr<Private> d;
};
}
