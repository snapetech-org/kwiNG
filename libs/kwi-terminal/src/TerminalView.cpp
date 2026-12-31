// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: LGPL-2.1-only OR LGPL-3.0-only OR LicenseRef-KDE-Accepted-LGPL

#include "TerminalView.h"
#include "SessionEvents_p.h"
#include "TerminalColors.h"
#include "TerminalSearch.h"
#include <FontMetrics.h>
#include <PreeditLayout.h>
#include <TerminalNode.h>

#include <KColorUtils>
#include <KDirWatch>
#include <KLocalizedString>
#include <KModifierKeyInfo>
#include <KShell>
#include <KUrlMimeData>
#include <QClipboard>
#include <QBuffer>
#include <QCursor>
#include <QDir>
#include <QDrag>
#include <QDragEnterEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QFile>
#include <QFileInfo>
#include <QFontDatabase>
#include <QFontInfo>
#include <QGuiApplication>
#include <QHoverEvent>
#include <QImage>
#include <QInputMethod>
#include <QInputMethodEvent>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QKeyEvent>
#include <QMimeData>
#include <QMouseEvent>
#include <QMap>
#include <QPalette>
#include <QQmlInfo>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QScopedValueRollback>
#include <QStyleHints>
#include <QStringDecoder>
#include <QTextDocument>
#include <QUrl>
#include <QVector>
#include <QWheelEvent>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <optional>
#include <utility>

namespace Kwi
{
namespace
{
int accumulateWheelSteps(qreal delta, qreal stepSize, qreal &remainder)
{
    // Like QAbstractSlider, discard the old fraction when direction reverses.
    if (delta * remainder < 0) {
        remainder = 0;
    }

    remainder += delta;
    const int steps{int(remainder / stepSize)};
    remainder -= steps * stepSize;

    return steps;
}

quint64 keyIdentity(const QKeyEvent *event)
{
    return event->nativeScanCode() ? (quint64(1) << 32) | event->nativeScanCode() : quint64(event->key());
}

void copyDrag(QQuickItem *source, QMimeData *mime)
{
    auto *drag = new QDrag(source->window() ? static_cast<QObject *>(source->window()) : source);
    drag->setMimeData(mime);
    const QPointer<QDrag> guard{drag};
    drag->exec(Qt::CopyAction, Qt::CopyAction);

    if (guard) {
        guard->deleteLater();
    }
}

struct TextLink {
    qsizetype start;
    qsizetype length;
    QUrl url;
    QString label;
};

QString trimLinkPunctuation(QString text)
{
    while (!text.isEmpty()) {
        const QChar last{text.back()};

        if (QStringLiteral(".,;:!?").contains(last) || (last == QLatin1Char(')') && text.count(last) > text.count(QLatin1Char('(')))
            || (last == QLatin1Char(']') && text.count(last) > text.count(QLatin1Char('[')))
            || (last == QLatin1Char('}') && text.count(last) > text.count(QLatin1Char('{')))) {
            text.chop(1);
        } else {
            break;
        }
    }

    return text;
}

QVector<TextLink> textLinks(const QString &line, const QString &directory, bool clippedStart, bool clippedEnd, std::optional<qsizetype> position = std::nullopt)
{
    // A clipped quoted path can look like several complete paths.
    if ((clippedStart || clippedEnd) && (line.count(QLatin1Char('"')) % 2 || line.count(QLatin1Char('\'')) % 2))
        return {};

    QVector<TextLink> result;
    static const QRegularExpression urls(
        QStringLiteral(
            R"(\b(?:[a-z][a-z0-9+.-]*://|www\.)[^\s<>"']+|mailto:[^\s<>"']+|[a-z0-9.!#$%&*+/=?^_{}|~-]+@[a-z0-9](?:[a-z0-9.-]*[a-z0-9])?\.[a-z]{2,63})"),
        QRegularExpression::CaseInsensitiveOption);
    auto matches = urls.globalMatch(line);

    while (matches.hasNext()) {
        const auto match = matches.next();

        if ((clippedStart && match.capturedStart() == 0) || (clippedEnd && match.capturedEnd() == line.size())) {
            continue;
        }

        const QString label{trimLinkPunctuation(match.captured())};

        if (position && (*position < match.capturedStart() || *position >= match.capturedStart() + label.size())) {
            continue;
        }

        const QUrl url{label.startsWith(QLatin1String("www."), Qt::CaseInsensitive) ? QStringLiteral("https://") + label
                           : label.contains(QLatin1Char(':'))                       ? label
                                                                                    : QStringLiteral("mailto:") + label,
                       QUrl::StrictMode};

        if (url.isValid() && !url.scheme().isEmpty()) {
            result.append({match.capturedStart(), label.size(), url, label});
        }
    }

    static const QRegularExpression paths(QStringLiteral(R"re("([^"]+)"|'([^']+)'|([^\s<>"']+))re"));
    static const QRegularExpression location(QStringLiteral(R"(:[0-9]+(?::[0-9]+)?$)"));
    matches = paths.globalMatch(line);

    while (matches.hasNext()) {
        const auto match = matches.next();
        const int capture{match.capturedStart(1) >= 0 ? 1 : match.capturedStart(2) >= 0 ? 2 : 3};
        const qsizetype start{match.capturedStart(capture)};
        const QString label{capture == 3 ? trimLinkPunctuation(match.captured(capture)) : match.captured(capture)};

        if (label.isEmpty() || (position && (*position < start || *position >= start + label.size()))) {
            continue;
        }

        if (capture == 3 && ((clippedStart && start == 0) || (clippedEnd && match.capturedEnd() == line.size()))) {
            continue;
        }

        if (std::ranges::any_of(std::as_const(result), [start, &label](const auto &link) {
                return start < link.start + link.length && start + label.size() > link.start;
            })) {
            continue;
        }

        QString path{label};
        path.remove(location);

        if (path.startsWith(QLatin1String("~/"))) {
            path.replace(0, 1, QDir::homePath());
        }

        // Qt also treats ':' as absolute, but terminal paths refer to the filesystem.
        if (!path.startsWith(QLatin1Char('/'))) {
            if (directory.isEmpty()) {
                continue;
            }

            path.prepend(directory.endsWith(QLatin1Char('/')) ? directory : directory + QLatin1Char('/'));
            const QFileInfo info{path};

            if (!info.isFile() && !info.isDir()) {
                continue;
            }
        }

        result.append({start, label.size(), QUrl::fromLocalFile(path), label});
    }

    std::sort(result.begin(), result.end(), [](const TextLink &a, const TextLink &b) {
        return a.start < b.start;
    });

    return result;
}
KModifierKeyInfo *modifierKeyInfo()
{
    // One native keyboard-state observer per desktop process rather than a
    // platform backend per terminal pane. No observer is needed before input.
    static QPointer<KModifierKeyInfo> observer;
    if (!observer) observer = new KModifierKeyInfo(QCoreApplication::instance());
    return observer;
}
}

TerminalSearch *TerminalView::ensureSearch()
{
    if (!m_search) {
        m_search = new TerminalSearch(this);
        connect(m_search, &TerminalSearch::statusChanged, this, &TerminalView::searchStatusChanged);
        connect(m_search, &TerminalSearch::matchesChanged, this, &TerminalView::refresh);
        connect(m_search, &TerminalSearch::matchApplied, this, [this] { setKeyboardSelectionMode(false); });
        m_search->setSession(m_session);
    }
    return m_search;
}

TerminalView::TerminalView(QQuickItem *parent)
    : QQuickItem{parent}
{
    m_paletteReloadTimer.setSingleShot(true);
    m_paletteReloadTimer.setInterval(0);

    connect(&m_paletteReloadTimer, &QTimer::timeout, this, &TerminalView::reloadColors);
    installAccessibility();
    setFlag(ItemHasContents);
    setFlag(ItemAcceptsInputMethod);
    setFlag(ItemAcceptsDrops);
    setAcceptedMouseButtons(Qt::LeftButton | Qt::MiddleButton | Qt::RightButton);
    setAcceptHoverEvents(true);
    setActiveFocusOnTab(true);

    connect(&m_cursorBlinkTimer, &QTimer::timeout, this, [this] {
        m_cursorBlinkVisible = !m_cursorBlinkVisible;
        update();
    });

    m_textBlinkTimer.setInterval(std::chrono::milliseconds{500});

    connect(&m_textBlinkTimer, &QTimer::timeout, this, [this] {
        m_textBlinkVisible = !m_textBlinkVisible;
        update();
    });

    connect(QGuiApplication::styleHints(), &QStyleHints::cursorFlashTimeChanged, this, &TerminalView::resetCursorBlink);
    m_selectionScrollTimer.setSingleShot(true);
    connect(&m_selectionScrollTimer, &QTimer::timeout, this, &TerminalView::scrollSelection);
    connect(this, &QQuickItem::visibleChanged, this, &TerminalView::visibilityChanged);
    qGuiApp->installEventFilter(this);

    connect(this, &TerminalView::keyboardSelectionChanged, this, &TerminalView::updateAccessibility);
    connect(this, &QQuickItem::activeFocusChanged, this, &TerminalView::updateAccessibility);
    updateMetrics();
}

TerminalView::~TerminalView()
{
    // QQuickItem can emit these signals after our members are destroyed.
    disconnect(this, &QQuickItem::visibleChanged, this, &TerminalView::visibilityChanged);
    disconnect(this, &QQuickItem::activeFocusChanged, this, &TerminalView::updateAccessibility);

    if (m_session) {
        if (m_session->terminal())
            m_session->terminal()->cancelSelectionGesture();

        m_session->m_view.clear();
    }
}

Session *TerminalView::session() const
{
    return m_session;
}

void TerminalView::itemChange(ItemChange change, const ItemChangeData &data)
{
    QQuickItem::itemChange(change, data);

    if (change == ItemSceneChange || change == ItemDevicePixelRatioHasChanged) {
        updateMetrics();
    }
}

bool TerminalView::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == qGuiApp && event->type() == QEvent::ApplicationPaletteChange) {
        reloadColors();
    } else if (watched == qGuiApp && (event->type() == QEvent::ApplicationFontChange || event->type() == QEvent::ThemeChange)
               && (m_fontFamily.isEmpty() || m_pointSize == 0)) {
        updateMetrics(true);

        Q_EMIT fontChanged();
    }

    return QQuickItem::eventFilter(watched, event);
}

void TerminalView::setSession(Session *newSession)
{
    if (m_session == newSession) {
        return;
    }

    if (newSession && newSession->m_view && newSession->m_view != this) {
        qmlWarning(this) << "A session can be attached to only one TerminalView. Detach its current view first.";

        return;
    }

    changeSession(newSession);
}

void TerminalView::changeSession(Session *newSession)
{
    const bool hadColors{m_frame.foreground.isValid() || m_frame.background.isValid()};
    const bool hadInlineGraphics{!m_frame.images.isEmpty()};
    resetPreedit();
    if (m_search) m_search->setSession(newSession);

    if (m_session) {
        if (m_session->terminal())
            m_session->terminal()->cancelSelectionGesture();

        m_session->m_view.clear();
        disconnect(m_session, nullptr, this, nullptr);
        disconnect(m_session->events(), nullptr, this, nullptr);
    }

    m_session = newSession;
    m_hadSelection = hasSelection();
    m_selectionTextDirty = false;
    m_zoom = m_session ? m_session->zoomOffset() : 0;
    m_frame = {};
    if (hadInlineGraphics) {
        Q_EMIT inlineGraphicsDescriptionChanged();
    }
    m_searchMatches = {};
    m_outputWatchHighlightMatches = {};
    m_hasBlinkingText = false;
    updateBlinkTimers();
    ++m_frameRevision;
    m_pressedKeys.clear();
    m_selecting = false;
    m_selectionRectangle = false;
    m_keyboardSelectionMode = false;
    m_selectionScrollTimer.stop();
    updateHoveredLink({}, Qt::NoModifier);
    m_dragPending = false;
    m_wheelAngleRemainder = {};
    m_wheelPixelRemainder = {};
    m_zoomWheelRemainder = 0;

    if (m_session) {
        m_session->m_view = this;

        connect(m_session, &QObject::destroyed, this, [this] {
            changeSession(nullptr);
        });
        connect(m_session->events(), &SessionEvents::frameChanged, this, [this] {
            // Update action availability now; invalidate selection text during polish.
            const bool selected{hasSelection()};

            if (selected != m_hadSelection) {
                m_hadSelection = selected;
                m_selectionTextDirty = false;

                Q_EMIT selectionChanged();
            } else if (selected) {
                m_selectionTextDirty = true;
            }

            // The PTY, history, rules and session continue independently of rendering.
            // A hidden tab needs only one fresh frame when shown again.
            if (isVisible()) refresh();
        });
        connect(m_session, &Session::stateChanged, this, [this] {
            resetPreedit();
            updateInputMethod(Qt::ImEnabled | Qt::ImCursorRectangle);
            resetCursorBlink();
        });
        connect(m_session, &Session::readOnlyChanged, this, [this] {
            resetPreedit();
            m_pressedKeys.clear();
            updateInputMethod(Qt::ImEnabled);
            updateAccessibility();
            resetCursorBlink();
        });

        connect(m_session, &Session::applicationTitleChanged, this, &TerminalView::updateAccessibility);
        connect(m_session->events(), &SessionEvents::zoomChanged, this, [this] {
            m_zoom = m_session->zoomOffset();
            updateMetrics();
        });

        reloadColors();
        updateMetrics();
    } else {
        update();
    }

    Q_EMIT sessionChanged();

    if (hadColors) {
        Q_EMIT colorsChanged();
    }

    m_selectionTextDirty = false;

    Q_EMIT selectionChanged();
    Q_EMIT keyboardSelectionChanged();

    {
        QScopedValueRollback publishingScroll(m_publishingScroll, true);

        Q_EMIT scrollChanged();
    }

    updateInputMethod(Qt::ImQueryAll);
    updateAccessibility();
}

QString TerminalView::fontFamily() const
{
    return m_font.family();
}

void TerminalView::setFontFamily(const QString &family)
{
    if (family == m_fontFamily) {
        return;
    }

    m_fontFamily = family;
    updateMetrics();

    Q_EMIT fontChanged();
}

qreal TerminalView::fontPointSize() const
{
    if (m_pointSize > 0) {
        return m_pointSize;
    }

    const QFont systemFont{QFontDatabase::systemFont(QFontDatabase::FixedFont)};

    return systemFont.pointSizeF() > 0 ? systemFont.pointSizeF() : QFontInfo(systemFont).pointSizeF();
}

void TerminalView::setFontPointSize(qreal size)
{
    if (!std::isfinite(size)) {
        return;
    }

    size = size == 0 ? 0 : qBound(6.0, size, 48.0);

    if (m_pointSize == size) {
        return;
    }

    m_pointSize = size;
    updateMetrics();

    Q_EMIT fontChanged();
}

QVariantMap TerminalView::fontFeatures() const
{
    return m_fontFeatures;
}

void TerminalView::setFontFeatures(const QVariantMap &features)
{
    if (features == m_fontFeatures) {
        return;
    }

    m_fontFeatures = features;
    updateMetrics();

    Q_EMIT fontChanged();
}

int TerminalView::fontWeight() const
{
    return m_fontWeight;
}

void TerminalView::setFontWeight(int weight)
{
    if (weight != 0 && (weight < 1 || weight > 1000))
        return;
    if (weight == m_fontWeight)
        return;
    m_fontWeight = weight;
    updateMetrics();
    Q_EMIT fontChanged();
}

QVariantMap TerminalView::fontAxes() const
{
    return m_fontAxes;
}

void TerminalView::setFontAxes(const QVariantMap &axes)
{
    if (axes == m_fontAxes)
        return;
    m_fontAxes = axes;
    updateMetrics();
    Q_EMIT fontChanged();
}

QString TerminalView::colorScheme() const
{
    return m_colorScheme;
}

void TerminalView::setColorScheme(const QString &scheme)
{
    if (m_colorScheme == scheme) {
        return;
    }

    m_colorScheme = scheme;

    if (m_paletteWatch && !m_palettePath.isEmpty()) {
        m_paletteWatch->removeFile(m_palettePath);
    }

    const QPalette applicationPalette{QGuiApplication::palette()};
    const auto palette = loadTerminalPalette(scheme, applicationPalette);
    m_palettePath = palette ? palette->path : ownedTerminalPalettePath(scheme);

    if (!m_palettePath.isEmpty()) {
        if(!m_paletteWatch){
            m_paletteWatch=new KDirWatch(this);
            const auto reloadPalette=[this]{m_paletteReloadTimer.start();};
            connect(m_paletteWatch,&KDirWatch::dirty,this,reloadPalette);
            connect(m_paletteWatch,&KDirWatch::created,this,reloadPalette);
            connect(m_paletteWatch,&KDirWatch::deleted,this,reloadPalette);
        }
        m_paletteWatch->addFile(m_palettePath);
    }else if(m_paletteWatch){
        delete m_paletteWatch;m_paletteWatch=nullptr;
    }

    applyColors(palette ? palette->colors : terminalColors(u"system", applicationPalette));

    Q_EMIT appearanceChanged();
}

bool TerminalView::boldFontEnabled() const
{
    return m_boldFontEnabled;
}

void TerminalView::setBoldFontEnabled(bool enabled)
{
    if (m_boldFontEnabled == enabled) {
        return;
    }

    m_boldFontEnabled = enabled;
    updateBoldRendering();

    Q_EMIT appearanceChanged();
}

bool TerminalView::boldIsBright() const
{
    return m_boldIsBright;
}

void TerminalView::setBoldIsBright(bool bright)
{
    if (m_boldIsBright == bright) {
        return;
    }

    m_boldIsBright = bright;
    updateBoldRendering();

    Q_EMIT appearanceChanged();
}

void TerminalView::updateBoldRendering()
{
    if (m_session && m_session->terminal()) {
        m_session->terminal()->setBoldRendering(m_boldFontEnabled, m_boldIsBright);
    }
}

QColor TerminalView::foregroundColor() const
{
    return m_frame.foreground;
}

QColor TerminalView::backgroundColor() const
{
    return m_frame.background;
}

qreal TerminalView::backgroundOpacity() const
{
    return m_backgroundOpacity;
}

void TerminalView::setBackgroundOpacity(qreal opacity)
{
    if (!std::isfinite(opacity)) {
        return;
    }

    opacity = qBound(0.0, opacity, 1.0);

    if (m_backgroundOpacity == opacity) {
        return;
    }

    m_backgroundOpacity = opacity;
    update();

    Q_EMIT backgroundOpacityChanged();
}

bool TerminalView::backgroundImageVisible() const
{
    return m_backgroundImageVisible;
}

void TerminalView::setBackgroundImageVisible(bool visible)
{
    if (m_backgroundImageVisible == visible)
        return;
    m_backgroundImageVisible = visible;
    update();
    Q_EMIT backgroundImageVisibleChanged();
}

qreal TerminalView::padding() const
{
    return m_padding;
}

void TerminalView::setPadding(qreal padding)
{
    if (!std::isfinite(padding)) {
        return;
    }

    padding = qBound(0.0, padding, MaximumPadding);

    if (m_padding == padding) {
        return;
    }

    m_padding = padding;
    refresh();
    updateInputMethod(Qt::ImCursorRectangle);
    update();

    if (m_keyboardSelectionMode) {
        Q_EMIT keyboardSelectionChanged();
    }

    Q_EMIT paddingChanged();
}

QVariantList TerminalView::paddingMargins() const
{
    return m_hasCustomPadding ? QVariantList{m_customPadding.left(), m_customPadding.top(), m_customPadding.right(), m_customPadding.bottom()} : QVariantList{};
}

void TerminalView::setPaddingMargins(const QVariantList &padding)
{
    if (padding.isEmpty()) {
        if (!m_hasCustomPadding)
            return;
        m_hasCustomPadding = false;
        m_customPadding = {};
    } else {
        if (padding.size() != 4)
            return;
        qreal values[4]{};
        for (qsizetype index = 0; index < 4; ++index) {
            bool ok{false};
            const qreal value = padding.at(index).toDouble(&ok);
            if (!ok || !std::isfinite(value) || value < 0 || value > MaximumPadding)
                return;
            values[index] = value;
        }
        const QMarginsF margins{values[0], values[1], values[2], values[3]};
        if (m_hasCustomPadding && m_customPadding == margins)
            return;
        m_hasCustomPadding = true;
        m_customPadding = margins;
    }
    refresh();
    updateInputMethod(Qt::ImCursorRectangle);
    update();
    if (m_keyboardSelectionMode)
        Q_EMIT keyboardSelectionChanged();
    Q_EMIT paddingChanged();
}

qreal TerminalView::leftPadding() const { return m_hasCustomPadding ? m_customPadding.left() : m_padding; }
qreal TerminalView::topPadding() const { return m_hasCustomPadding ? m_customPadding.top() : m_padding; }
qreal TerminalView::rightPadding() const { return m_hasCustomPadding ? m_customPadding.right() : m_padding; }
qreal TerminalView::bottomPadding() const { return m_hasCustomPadding ? m_customPadding.bottom() : m_padding; }

QString TerminalView::cursorStyle() const
{
    return m_cursorStyle;
}

void TerminalView::setCursorStyle(const QString &style)
{
    if (style != QLatin1String("block") && style != QLatin1String("beam") && style != QLatin1String("underline")
        && style != QLatin1String("bar") && style != QLatin1String("vintage") && style != QLatin1String("underscore")
        && style != QLatin1String("filledBox") && style != QLatin1String("emptyBox") && style != QLatin1String("doubleUnderscore")) {
        qmlWarning(this) << "cursorStyle must be a supported Windows Terminal or kwiNG cursor shape.";

        return;
    }

    if (m_cursorStyle == style) {
        return;
    }

    m_cursorStyle = style;
    updateCursorDefaults();
    update();

    Q_EMIT appearanceChanged();
}

int TerminalView::cursorHeight() const
{
    return m_cursorHeight;
}

void TerminalView::setCursorHeight(int height)
{
    if (height < 1 || height > 100 || m_cursorHeight == height)
        return;
    m_cursorHeight = height;
    refresh();
    update();
    Q_EMIT appearanceChanged();
}

bool TerminalView::cursorShapeOverrideWhenUnfocused() const
{
    return m_cursorShapeOverrideWhenUnfocused;
}

void TerminalView::setCursorShapeOverrideWhenUnfocused(bool enabled)
{
    if (m_cursorShapeOverrideWhenUnfocused == enabled)
        return;
    m_cursorShapeOverrideWhenUnfocused = enabled;
    update();
    Q_EMIT appearanceChanged();
}

bool TerminalView::cursorBlinking() const
{
    return m_cursorBlinking;
}

void TerminalView::setCursorBlinking(bool blinking)
{
    if (m_cursorBlinking == blinking) {
        return;
    }

    m_cursorBlinking = blinking;
    updateCursorDefaults();
    resetCursorBlink();

    Q_EMIT appearanceChanged();
}

QString TerminalView::selectedText() const
{
    return m_session ? m_session->selectionText() : QString();
}

bool TerminalView::hasSelection() const
{
    return m_session && m_session->terminal() && m_session->terminal()->hasSelection();
}

QString TerminalView::searchStatus() const
{
    return m_search ? m_search->status() : QString();
}

bool TerminalView::isSearchBusy() const
{
    return m_search && m_search->isBusy();
}

qsizetype TerminalView::searchMatchCount() const
{
    return m_search ? m_search->matchCount() : -1;
}

QVariantList TerminalView::outputWatchHighlightRules() const
{
    return m_outputWatchHighlightRuleValues;
}

void TerminalView::setOutputWatchHighlightRules(const QVariantList &rules)
{
    QList<OutputWatchHighlightRule> compiled;
    QVariantList accepted;
    for(const auto &item:rules){
        if(compiled.size()>=8)break;
        const auto entry=item.toMap();
        const auto pattern=entry.value(QStringLiteral("pattern")).toString();
        const auto mode=entry.value(QStringLiteral("mode")).toString();
        const auto foregroundColorText=entry.value(QStringLiteral("foregroundColor")).toString();
        const auto backgroundColorText=entry.value(QStringLiteral("backgroundColor")).toString();
        if(pattern.isEmpty()||pattern.toUtf8().size()>256||(mode!=QStringLiteral("text")&&mode!=QStringLiteral("line")))continue;
        QColor foregroundColor;
        QColor backgroundColor;
        if(!foregroundColorText.isEmpty()){
            foregroundColor=QColor(foregroundColorText);
            if(!foregroundColor.isValid()||foregroundColor.name(QColor::HexRgb).compare(foregroundColorText,Qt::CaseInsensitive)!=0)continue;
        }
        if(!backgroundColorText.isEmpty()){
            backgroundColor=QColor(backgroundColorText);
            if(!backgroundColor.isValid()||backgroundColor.name(QColor::HexRgb).compare(backgroundColorText,Qt::CaseInsensitive)!=0)continue;
        }
        QRegularExpression expression(QStringLiteral("(*LIMIT_MATCH=25000)(*LIMIT_DEPTH=64)(?:")+pattern+QLatin1Char(')'));
        if(!expression.isValid())continue;
        compiled.append({std::move(expression),mode==QStringLiteral("line"),foregroundColor,backgroundColor});
        accepted.append(QVariantMap{{QStringLiteral("pattern"),pattern},{QStringLiteral("mode"),mode},
            {QStringLiteral("foregroundColor"),foregroundColor.isValid()?foregroundColor.name(QColor::HexRgb):QString{}},
            {QStringLiteral("backgroundColor"),backgroundColor.isValid()?backgroundColor.name(QColor::HexRgb):QString{}}});
    }
    if(m_outputWatchHighlightRuleValues==accepted)return;
    m_outputWatchHighlightRuleValues=std::move(accepted);
    m_outputWatchHighlightRules=std::move(compiled);
    updateOutputWatchHighlights();
    Q_EMIT outputWatchHighlightRulesChanged();
    polish();
}

QRegion TerminalView::outputWatchHighlightMatches() const
{
    return m_outputWatchHighlightMatches;
}

void TerminalView::updateOutputWatchHighlights()
{
    QRegion matches;
    if(m_outputWatchHighlightRules.isEmpty()||m_frame.rows.isEmpty()){
        if(m_outputWatchHighlightMatches!=matches||!m_outputWatchHighlightRegions.isEmpty()){
            m_outputWatchHighlightMatches=matches;
            m_outputWatchHighlightRegions.clear();
            update();
        }
        return;
    }
    QVector<QRegion> matchesByRule(m_outputWatchHighlightRules.size());

    struct CellPosition {int x;int y;int width;};
    QString logicalLine;
    QVector<CellPosition> positions;
    int firstRow=0;
    int lastRow=-1;
    bool lineStarted=false;
    bool lineOverflow=false;
    constexpr qsizetype MaxLogicalLineChars{16384};
    constexpr int MaxScannedCharactersPerFrame{262144};
    constexpr int MaxMatchesPerRule{512};
    int rowsSinceStart=0;
    int scannedCharacters=0;
    bool scanLimitReached=false;
    QVector<int> matchCounts(m_outputWatchHighlightRules.size(),0);

    const auto appendCurrentLine=[&]{
        if(lineStarted&&!lineOverflow&&!logicalLine.isEmpty()){
            for(qsizetype ruleIndex=0;ruleIndex<m_outputWatchHighlightRules.size();++ruleIndex){
                if(matchCounts.at(ruleIndex)>=MaxMatchesPerRule)continue;
                if(scannedCharacters+logicalLine.size()>MaxScannedCharactersPerFrame){
                    scanLimitReached=true;
                    break;
                }
                scannedCharacters+=logicalLine.size();
                const auto &rule=m_outputWatchHighlightRules.at(ruleIndex);
                auto iterator=rule.expression.globalMatch(logicalLine);
                while(iterator.hasNext()&&matchCounts.at(ruleIndex)<MaxMatchesPerRule){
                    const auto match=iterator.next();
                    const int start=match.capturedStart();
                    const int length=match.capturedLength();
                    if(start<0||length<=0||start+length>positions.size())continue;
                    ++matchCounts[ruleIndex];
                    if(rule.wholeLine){
                        for(int row=firstRow;row<=lastRow;++row){
                            if(row>=0&&row<m_frame.rows.size()&&!m_frame.rows.at(row).isEmpty())
                                matchesByRule[ruleIndex]+=QRect(0,row,m_frame.rows.at(row).size(),1);
                        }
                        continue;
                    }
                    QMap<int,QPair<int,int>> rowRanges;
                    for(int offset=start;offset<start+length;++offset){
                        const auto &position=positions.at(offset);
                        auto it=rowRanges.find(position.y);
                        if(it==rowRanges.end())rowRanges.insert(position.y,{position.x,position.x+position.width-1});
                        else {
                            it->first=qMin(it->first,position.x);
                            it->second=qMax(it->second,position.x+position.width-1);
                        }
                    }
                    for(auto it=rowRanges.cbegin();it!=rowRanges.cend();++it)
                        matchesByRule[ruleIndex]+=QRect(it.value().first,it.key(),it.value().second-it.value().first+1,1);
                }
            }
        }
        logicalLine.clear();
        positions.clear();
        lineStarted=false;
        lineOverflow=false;
        rowsSinceStart=0;
    };

    for(int y=0;y<m_frame.rows.size();++y){
        const auto &row=m_frame.rows.at(y);
        const bool wrapped=m_frame.rowWrapped.value(y);
        qsizetype length=row.size();
        if(!wrapped)while(length>0&&row.at(length-1).text.isEmpty())--length;
        if(!lineStarted){firstRow=y;lineStarted=true;}
        lastRow=y;
        if(++rowsSinceStart>1024)lineOverflow=true;
        if(!lineOverflow){
            for(qsizetype x=0;x<length;++x){
                const auto &cell=row.at(x);
                if(cell.width==0)continue;
                const QString cellText=(cell.flags&GhosttyQt::ImagePlaceholder)?QStringLiteral(" ")
                    :cell.text.isEmpty()?QStringLiteral(" "):cell.text;
                if(logicalLine.size()+cellText.size()>MaxLogicalLineChars){lineOverflow=true;break;}
                logicalLine+=cellText;
                for(qsizetype offset=0;offset<cellText.size();++offset)
                    positions.append({int(x),y,qMax(1,int(cell.width))});
            }
        }
        if(!wrapped||y+1==m_frame.rows.size())appendCurrentLine();
        if(scanLimitReached)break;
    }
    QList<OutputWatchHighlightRegion> highlightRegions;
    for(qsizetype i=0;i<matchesByRule.size();++i){
        if(matchesByRule.at(i).isEmpty())continue;
        const auto &rule=m_outputWatchHighlightRules.at(i);
        highlightRegions.append({matchesByRule.at(i),rule.foregroundColor,rule.backgroundColor});
        matches+=matchesByRule.at(i);
    }
    if(m_outputWatchHighlightMatches!=matches||m_outputWatchHighlightRegions!=highlightRegions){
        m_outputWatchHighlightMatches=std::move(matches);
        m_outputWatchHighlightRegions=std::move(highlightRegions);
        update();
    }
}

QString TerminalView::inlineGraphicsDescription() const
{
    const auto count = m_frame.images.size();
    if (count <= 0) {
        return {};
    }

    QStringList locations;
    constexpr qsizetype MaxDescribedGraphics{3};
    for (qsizetype index{0}; index < qMin(qsizetype(count), MaxDescribedGraphics); ++index) {
        const auto &image = m_frame.images[index];
        const QSize pixels{!image.image.isNull() ? image.image.size() : image.pixelSize};
        auto location=i18n("a %1 by %2 pixel graphic at column %3, row %4",
                           pixels.width(),
                           pixels.height(),
                           image.cell.x() + 1,
                           image.cell.y() + 1);
        if(!image.accessibleFileName.isEmpty())
            location+=i18n("; supplied file name: %1",image.accessibleFileName);
        locations.append(std::move(location));
    }
    if (count > locations.size()) {
        locations.append(i18n("%1 more", count - locations.size()));
    }

    const auto countDescription = i18np("%1 inline graphic is visible", "%1 inline graphics are visible", count);
    return i18n("%1: %2. No text alternative is available for the visual content.", countDescription, locations.join(QStringLiteral("; ")));
}

qreal TerminalView::scrollPosition() const
{
    return m_frame.scrollTotal ? qreal(m_frame.scrollOffset) / m_frame.scrollTotal : 0;
}

qreal TerminalView::scrollSize() const
{
    return m_frame.scrollTotal ? qMin(1.0, qreal(m_frame.rows.size()) / m_frame.scrollTotal) : 1;
}

qreal TerminalView::scrollStepSize() const
{
    return m_frame.scrollTotal ? 1.0 / m_frame.scrollTotal : 1;
}

void TerminalView::refresh()
{
    polish();
}

void TerminalView::updatePolish()
{
    const auto previousOffset = m_frame.scrollOffset;
    const auto previousScrollTotal = m_frame.scrollTotal;
    const auto previousVisibleRows = m_frame.rows.size();
    const auto previousInlineGraphicsDescription = inlineGraphicsDescription();
    const QRectF previousInputMethodCursor{inputMethodQuery(Qt::ImCursorRectangle).toRectF()};
    const auto previousCursor = m_frame.cursor;
    const QColor previousForeground{m_frame.foreground};
    const QColor previousBackground{m_frame.background};
    const bool cursorWasVisible{m_frame.cursorVisible};
    const bool atLineEnd{m_keyboardSelectionMode && m_keyboardCursor.x() == m_frame.columns};
    const QRectF previousSelectionCursor{m_keyboardSelectionMode ? selectionCursorRectangle() : QRectF()};

    // Change width and height together, even if Qt updates them one by one.
    resizeTerminal();
    if (!isVisible()) return;

    if (m_session && m_session->snapshot(m_frame)) {
        if (m_frame.cursorStyle == GhosttyQt::CursorStyle::Block) {
            if (m_cursorStyle == QLatin1String("vintage"))
                m_frame.cursorStyle = GhosttyQt::CursorStyle::Vintage;
            else if (m_cursorStyle == QLatin1String("doubleUnderscore"))
                m_frame.cursorStyle = GhosttyQt::CursorStyle::DoubleUnderline;
        }
        m_frame.cursorHeight = m_cursorHeight;
        if (inlineGraphicsDescription() != previousInlineGraphicsDescription) {
            Q_EMIT inlineGraphicsDescriptionChanged();
        }
        m_searchMatches = m_search ? m_search->viewportMatches(previousOffset != m_frame.scrollOffset) : QRegion();
        updateOutputWatchHighlights();
        ++m_frameRevision;

        if (m_frame.foreground != previousForeground || m_frame.background != previousBackground) {
            Q_EMIT colorsChanged();
        }

        if (m_keyboardSelectionMode && !m_frame.selectionEnd) {
            setKeyboardSelectionMode(false);
        } else if (m_keyboardSelectionMode) {
            const QPoint end{m_frame.glyphStart(*m_frame.selectionEnd)};

            // QAccessibleTextInterface allows the cursor to be one past the last character.
            if (atLineEnd && end == m_frame.glyphStart({m_frame.columns - 1, end.y()}))
                m_keyboardCursor = {m_frame.columns, end.y()};
            else
                m_keyboardCursor = end;

            if (selectionCursorRectangle() != previousSelectionCursor)
                Q_EMIT keyboardSelectionChanged();
        }

        m_hasBlinkingText = m_frame.hasBlinkingText;

        updateBlinkTimers();

        if (m_frame.cursor != previousCursor || (m_frame.cursorVisible && !cursorWasVisible)) {
            resetCursorBlink();
        }

        if (m_selectionTextDirty) {
            m_selectionTextDirty = false;

            Q_EMIT selectionChanged();
        }

        if (m_frame.scrollOffset != previousOffset || m_frame.scrollTotal != previousScrollTotal || m_frame.rows.size() != previousVisibleRows) {
            // A size update can clamp the scrollbar position without a user scroll request.
            QScopedValueRollback publishingScroll(m_publishingScroll, true);

            Q_EMIT scrollChanged();
        }

        if (inputMethodQuery(Qt::ImCursorRectangle).toRectF() != previousInputMethodCursor) {
            updateInputMethod(Qt::ImCursorRectangle);
        }
        updateAccessibility();
        update();
    }

    updateHoveredLink(m_hoverPosition, QGuiApplication::keyboardModifiers());
}

void TerminalView::updateMetrics(bool force)
{
    QFont font=m_fontFamily.isEmpty()?QFontDatabase::systemFont(QFontDatabase::FixedFont):QFont(m_fontFamily);
    font.setStyleHint(QFont::Monospace,font.styleStrategy());
    font.setPointSizeF(qBound(6.0,fontPointSize()+m_zoom,72.0));
    if (m_fontWeight > 0) {
        const int standardWeight = qBound(100, ((m_fontWeight + 50) / 100) * 100, 900);
        font.setWeight(static_cast<QFont::Weight>(standardWeight));
        if (const auto tag = QFont::Tag::fromString(QStringLiteral("wght")))
            font.setVariableAxis(*tag, static_cast<float>(m_fontWeight));
    }

    for (const auto &[name, value] : std::as_const(m_fontFeatures).asKeyValueRange()) {
        const auto tag = QFont::Tag::fromString(name);
        bool ok{false};
        const auto number = value.toUInt(&ok);

        if (tag && ok) {
            font.setFeature(*tag, number);
        }
    }

    for (const auto &[name, value] : std::as_const(m_fontAxes).asKeyValueRange()) {
        const auto tag = QFont::Tag::fromString(name);
        bool ok{false};
        const float coordinate = value.toFloat(&ok);
        if (tag && ok && std::isfinite(coordinate))
            font.setVariableAxis(*tag, coordinate);
    }

    const qreal dpr{window() ? window()->effectiveDevicePixelRatio() : 1};
    if(force||m_metricsDpr!=dpr||m_font!=font){
        m_font=std::move(font);m_metricsDpr=dpr;
        const auto metrics=GhosttyQt::Quick::fontMetrics(m_font,dpr);
        m_cellWidth=metrics.cellSize.width();
        m_cellHeight=metrics.cellSize.height();
        updateInputMethod(Qt::ImCursorRectangle);
    }

    refresh();
    update();
}

QSizeF TerminalView::sizeForGrid(int columns, int rows) const
{
    if (columns < 2 || rows < 1) {
        return {};
    }

    return {columns * m_cellWidth + leftPadding() + rightPadding(), rows * m_cellHeight + topPadding() + bottomPadding()};
}

void TerminalView::resizeTerminal()
{
    // Wait for layout instead of reflowing a live session through a 2×1 grid.
    if (m_session && width() >= leftPadding() + rightPadding() + 2 * m_cellWidth
        && height() >= topPadding() + bottomPadding() + m_cellHeight) {
        const qreal dpr{window() ? window()->effectiveDevicePixelRatio() : 1};
        m_session->setCellScale(dpr);
        m_session->resize(int((width() - leftPadding() - rightPadding()) / m_cellWidth),
                          int((height() - topPadding() - bottomPadding()) / m_cellHeight),
                          QSize(qRound(m_cellWidth * dpr), qRound(m_cellHeight * dpr)));
    }
}

void TerminalView::geometryChange(const QRectF &next, const QRectF &previous)
{
    QQuickItem::geometryChange(next, previous);

    if (next.size() != previous.size()) {
        refresh();
    }
}

void TerminalView::reloadColors()
{
    if (!m_session || !m_session->terminal()) {
        return;
    }

    applyColors(terminalColors(m_colorScheme, QGuiApplication::palette()));
}

void TerminalView::applyColors(const TerminalColors &colors)
{
    if (!m_session || !m_session->terminal()) {
        return;
    }

    auto *terminal = m_session->terminal();
    terminal->setColors(colors.foreground, colors.background, colors.ansi, colors.boldForeground, colors.faint);
    updateBoldRendering();
    terminal->setDecorations(colors.cursor, colors.cursorText, colors.selectionForeground, colors.selectionBackground);
    updateCursorDefaults();
    refresh();
}

void TerminalView::updateBlinkTimers()
{
    const int flashTime{QGuiApplication::styleHints()->cursorFlashTime()};
    const bool cursor{hasActiveFocus() && m_frame.cursorVisible && m_frame.cursorBlinking && m_preedit.isEmpty() && flashTime > 0};

    if (isVisible() && cursor) {
        const int interval{qMax(1, flashTime / 2)};

        if (m_cursorBlinkTimer.interval() != interval) {
            m_cursorBlinkTimer.setInterval(interval);
        }

        if (!m_cursorBlinkTimer.isActive()) {
            m_cursorBlinkTimer.start();
        }
    } else {
        m_cursorBlinkTimer.stop();
        m_cursorBlinkVisible = true;
    }

    if (isVisible() && m_hasBlinkingText) {
        if (!m_textBlinkTimer.isActive()) {
            m_textBlinkTimer.start();
        }
    } else {
        m_textBlinkTimer.stop();
        m_textBlinkVisible = true;
    }
}

void TerminalView::visibilityChanged()
{
    if (isVisible()) {
        refresh(); // reconstruct the live viewport, including current history/selection
    } else {
        // Release the view's retained row/image snapshots. The parser owns its
        // history separately; dropping this reference cannot truncate output.
        const bool hadInlineGraphics{!m_frame.images.isEmpty()};
        m_frame = {};
        if (hadInlineGraphics) {
            Q_EMIT inlineGraphicsDescriptionChanged();
        }
        m_searchMatches = {};
        m_hasBlinkingText = false;
        ++m_frameRevision;
        updateAccessibility();
    }
    resetCursorBlink();
}

void TerminalView::resetCursorBlink()
{
    // Restart only the cursor blink so typing does not interrupt blinking text.
    m_cursorBlinkTimer.stop();
    m_cursorBlinkVisible = true;
    updateBlinkTimers();
    update();
}

void TerminalView::updateCursorDefaults()
{
    if (m_session && m_session->terminal()) {
        const auto style = m_cursorStyle == QLatin1String("beam") ? GhosttyQt::CursorStyle::Beam
            : m_cursorStyle == QLatin1String("underline")         ? GhosttyQt::CursorStyle::Underline
                                                                  : GhosttyQt::CursorStyle::Block;
        m_session->terminal()->setDefaultCursor(style, m_cursorBlinking);
        refresh();
    }
}

QSGNode *TerminalView::updatePaintNode(QSGNode *oldNode, UpdatePaintNodeData *)
{
    if (m_frame.rows.isEmpty()) {
        delete oldNode;

        return nullptr;
    }

    auto *node = static_cast<GhosttyQt::Quick::TerminalNode *>(oldNode);

    if (!node) {
        node = new GhosttyQt::Quick::TerminalNode(window());
    }

    GhosttyQt::Quick::TerminalNode::Options options;
    options.rect = boundingRect();
    options.backgroundOpacity = m_backgroundOpacity;
    options.backgroundImageVisible = m_backgroundImageVisible;
    options.font = m_font;
    options.devicePixelRatio = window()->effectiveDevicePixelRatio();
    // Align the painted origin without changing the grid's logical size.
    const qreal left{qRound(leftPadding() * options.devicePixelRatio) / options.devicePixelRatio};
    const qreal top{qRound(topPadding() * options.devicePixelRatio) / options.devicePixelRatio};
    options.contentRect = QRectF(QPointF(left, top), QSizeF(qMax(0.0, width() - leftPadding() - rightPadding()),
                                                           qMax(0.0, height() - topPadding() - bottomPadding())));
    options.focused = hasActiveFocus();
    options.cursorShapeOverrideWhenUnfocused = m_cursorShapeOverrideWhenUnfocused;
    options.cursorBlinkVisible = m_cursorBlinkVisible || !hasActiveFocus();
    options.textBlinkVisible = m_textBlinkVisible;
    options.preedit = m_preedit;
    options.preeditAttributes = m_preeditAttributes;
    options.searchMatches = m_searchMatches;
    for(const auto &highlight:m_outputWatchHighlightRegions)
        options.outputWatchHighlights.append({highlight.cells,highlight.foregroundColor,highlight.backgroundColor});
    options.hoveredLink = m_highlightedLink;
    const QPalette palette{QGuiApplication::palette()};
    options.searchForeground = palette.color(QPalette::Active, QPalette::Text);
    options.searchBackground = KColorUtils::mix(palette.color(QPalette::Active, QPalette::Base), palette.color(QPalette::Active, QPalette::Highlight), 0.35);
    options.outputWatchHighlightForeground = palette.color(QPalette::Active, QPalette::Text);
    options.outputWatchHighlightBackground = KColorUtils::mix(palette.color(QPalette::Active, QPalette::Base),
        palette.color(QPalette::Active, QPalette::Link),0.3);
    options.outputWatchHighlightAccent = palette.color(QPalette::Active, QPalette::Link);
    node->synchronize(m_frame, options);

    return node;
}

void TerminalView::copy()
{
    const QString text{selectedText()};

    if (!text.isEmpty()) {
        QGuiApplication::clipboard()->setText(text);
        Q_EMIT clipboardTextCopied(text);
    }
}

bool TerminalView::copyWithStyles()
{
    const QString text{selectedText()};
    if (text.isEmpty() || text.size() > 1024 * 1024 || text.toUtf8().size() > 1024 * 1024 || !m_session) {
        return false;
    }

    const QByteArray html{m_session->selectionHtml()};
    auto *clipboard = QGuiApplication::clipboard();
    if (html.isEmpty() || html.size() > 4 * 1024 * 1024 || !clipboard) {
        return false;
    }

    auto *mime = new QMimeData;
    mime->setText(text);
    mime->setHtml(QString::fromUtf8(html));
    clipboard->setMimeData(mime);
    Q_EMIT clipboardTextCopied(text);
    return true;
}

bool TerminalView::copyWithControlSequences()
{
    const QString text{selectedText()};
    if (text.isEmpty() || text.size() > 1024 * 1024 || !m_session) {
        return false;
    }

    const QByteArray formatted{m_session->selectionControlSequences()};
    auto *clipboard = QGuiApplication::clipboard();
    if (formatted.isEmpty() || formatted.size() > 4 * 1024 * 1024 || !clipboard) {
        return false;
    }

    const QString clipboardText{QString::fromUtf8(formatted)};
    if (clipboardText.isEmpty()) {
        return false;
    }

    clipboard->setText(clipboardText);
    Q_EMIT clipboardTextCopied(clipboardText);
    return true;
}

bool TerminalView::copyText(const QString &text)
{
    if (text.isEmpty() || text.size() > 1024 * 1024 || text.toUtf8().size() > 1024 * 1024) {
        return false;
    }

    QGuiApplication::clipboard()->setText(text);
    Q_EMIT clipboardTextCopied(text);
    return true;
}

void TerminalView::openLink()
{
    if (m_hoveredLink.isValid() && !m_hoveredLink.scheme().isEmpty()) {
        Q_EMIT linkActivated(m_hoveredLink);
    }
}

void TerminalView::copyLink(const QUrl &url)
{
    if (url.isValid() && !url.scheme().isEmpty()) {
        const QString text{url.toString(QUrl::FullyEncoded)};
        QGuiApplication::clipboard()->setText(text);
        Q_EMIT clipboardTextCopied(text);
    }
}

QUrl TerminalView::hoveredLink() const
{
    return m_hoveredLink;
}

QUrl TerminalView::linkAtPosition(QPointF position, QRegion *cells) const
{
    if (!m_session || !m_session->terminal() || position.x() < leftPadding() || position.y() < topPadding()
        || position.x() >= leftPadding() + m_frame.columns * m_cellWidth || position.y() >= topPadding() + m_frame.rows.size() * m_cellHeight) {
        return {};
    }

    return linkAtCell(m_frame, cellAt(position), cells, LinkPurpose::Activation);
}

QUrl TerminalView::linkAtCell(const GhosttyQt::Frame &frame, QPoint cell, QRegion *cells, LinkPurpose purpose) const
{
    if (cell.y() >= frame.rows.size() || cell.x() >= frame.columns)
        return {};

    cell = frame.glyphStart(cell);
    const int columns{frame.columns};
    const int index{cell.y() * columns + cell.x()};
    const auto entryAt = [&frame, columns](int i) -> const GhosttyQt::Cell & {
        return frame.rows[i / columns][i % columns];
    };
    const QString uri{m_session->terminal()->linkAt(cell)};
    const auto continues = [&](int i) {
        return i % columns != 0 || frame.rowWrapped.at(i / columns - 1);
    };
    const auto sameSpan = [&](int i) {
        if (uri.isEmpty())
            return entryAt(i).prompt == entryAt(index).prompt;

        return m_session->terminal()->linkAt(frame.glyphStart({i % columns, i / columns})) == uri;
    };
    int first{index};
    int last{index};

    while (first > 0 && continues(first) && sameSpan(first - 1))
        --first;

    while (last + 1 < frame.rows.size() * columns && continues(last + 1) && sameSpan(last + 1))
        ++last;

    if (!uri.isEmpty()) {
        const QUrl link{uri, QUrl::StrictMode};

        if (!link.isValid() || link.scheme().isEmpty())
            return {};

        if (cells) {
            for (int row{first / columns}; row <= last / columns; ++row) {
                const int left{row == first / columns ? first % columns : 0};
                const int right{row == last / columns ? last % columns : columns - 1};
                *cells += QRect(left, row, right - left + 1, 1);
            }
        }

        return link;
    }

    QString line;
    qsizetype offset{0};

    for (int i{first}; i <= last; ++i) {
        const auto &entry = entryAt(i);

        if (i == index) {
            offset = line.size();
        }

        if (entry.width != 0) {
            line += entry.text.isEmpty() ? QStringLiteral(" ") : entry.text;
        }
    }

    // Don't open a link if its start is offscreen. We can still select the text.
    const bool clippedStart{purpose == LinkPurpose::Activation && first == 0 && frame.firstRowContinuation};
    const bool clippedEnd{last + 1 == frame.rows.size() * columns && frame.rowWrapped.last()};
    const auto matches = textLinks(line, m_session->workingDirectory(), clippedStart, clippedEnd, offset);

    if (matches.isEmpty())
        return {};

    const auto &match = matches.first();

    if (cells) {
        qsizetype start{0};

        for (int i{first}; i <= last && start < match.start + match.length; ++i) {
            const auto &entry = entryAt(i);
            const qsizetype length{entry.width ? qMax(qsizetype(1), entry.text.size()) : 0};

            if (start + length > match.start)
                *cells += QRect(i % columns, i / columns, entry.width, 1);

            start += length;
        }
    }

    return match.url;
}

QVariantList TerminalView::links() const
{
    QVariantList links;

    if (!m_session || !m_session->terminal()) {
        return links;
    }

    GhosttyQt::Frame frame;

    if (!m_session->snapshot(frame)) {
        return links;
    }

    QSet<QString> seen;
    const auto append = [&](const QUrl &url, const QString &label) {
        const QString key{url.toString(QUrl::FullyEncoded)};

        if (!url.isValid() || url.scheme().isEmpty() || seen.contains(key)) {
            return;
        }

        seen.insert(key);
        const QString displayLabel{label.trimmed()};
        links.append(QVariantMap{{QStringLiteral("url"), url}, {QStringLiteral("label"), displayLabel.isEmpty() ? key : displayLabel}});
    };

    QString logicalLine;
    const QString directory{m_session->workingDirectory()};
    bool clippedStart{frame.firstRowContinuation};
    bool prompt{false};
    const auto finishLine = [&](bool clippedEnd) {
        const auto matches = textLinks(logicalLine, directory, clippedStart, clippedEnd);

        for (const auto &link : matches)
            append(link.url, link.label);

        logicalLine.clear();
        clippedStart = false;
    };

    for (int y{0}; y < frame.rows.size(); ++y) {
        const auto &row = frame.rows.at(y);
        QUrl previousExplicit;
        QString explicitLabel;

        for (int x{0}; x < row.size(); ++x) {
            const auto &cell = row[x];

            if (cell.width == 0) {
                continue;
            }

            if (!logicalLine.isEmpty() && cell.prompt != prompt)
                finishLine(false);

            prompt = cell.prompt;
            const QString cellText{cell.text.isEmpty() ? QStringLiteral(" ") : cell.text};
            const QUrl explicitUrl{m_session->terminal()->linkAt({x, y}), QUrl::StrictMode};
            logicalLine += explicitUrl.isEmpty() ? cellText : QString(cellText.size(), QLatin1Char(' '));

            if (explicitUrl != previousExplicit) {
                append(previousExplicit, explicitLabel);
                previousExplicit = explicitUrl;
                explicitLabel.clear();
            }

            if (!explicitUrl.isEmpty()) {
                explicitLabel += cellText;
            }
        }

        append(previousExplicit, explicitLabel);

        if (!frame.rowWrapped.value(y) || y + 1 == frame.rows.size())
            finishLine(frame.rowWrapped.value(y));
    }

    return links;
}

QVariantList TerminalView::quickSelectHints(bool includeWords, const QString &customPatterns) const
{
    QVariantList hints;

    if (!m_session || !m_session->terminal() || m_frame.rows.isEmpty()) {
        return hints;
    }

    struct Match {
        qsizetype start{0};
        qsizetype length{0};
        QString kind;
        QString text;
        int patternIndex{0};
    };

    static const QRegularExpression urlPattern{
        QStringLiteral(R"(\b(?:https?|ftp|file)://[^\s<>"']+|\bwww\.[^\s<>"']+)"), QRegularExpression::CaseInsensitiveOption};
    static const QRegularExpression pythonPathLinePattern{
        QStringLiteral(R"((?:File\s+)?(?:"[^"\r\n]+"|'[^'\r\n]+'),\s*line\s+[1-9]\d{0,8})")};
    static const QRegularExpression quotedPathLinePattern{
        QStringLiteral(R"((?:"[^"\r\n]+"|'[^'\r\n]+'):\d+(?::\d+)?)")};
    static const QRegularExpression spacedPathLinePattern{
        QStringLiteral(R"((?:[A-Za-z]:[\\/]|~?/|\.{1,2}/|[\p{L}\p{N}_.@+-]+/)[^\r\n<>"'`]*?[\p{L}\p{N}_+-][\p{L}\p{N}_.+-]*\.[\p{L}\p{N}_+-]{1,16}:\d+(?::\d+)?)")};
    static const QRegularExpression pathLinePattern{
        QStringLiteral(R"((?:(?:[A-Za-z]:[\\/]|~?/|\.{1,2}/)[^\s<>"'`]+|[\p{L}\p{N}_.@+-]+(?:/[\p{L}\p{N}_.@+-]+)+|[\p{L}\p{N}_@+-][\p{L}\p{N}_.@+-]*\.[\p{L}\p{N}_+-]{1,16}):\d+(?::\d+)?)")};
    static const QRegularExpression pathPattern{
        QStringLiteral(R"((?:[A-Za-z]:[\\/]|~?/|\.{1,2}/)[^\s<>"'`]+|[\p{L}\p{N}_.@+-]+(?:/[\p{L}\p{N}_.@+-]+)+|[\p{L}\p{N}_@+-][\p{L}\p{N}_.@+-]*\.[\p{L}\p{N}_+-]{1,16})")};
    static const QRegularExpression ipPattern{
        QStringLiteral(R"((?<![\p{L}\p{N}_])(?:\d{1,3}\.){3}\d{1,3}(?![\p{L}\p{N}_]))")};
    static const QRegularExpression hashPattern{
        QStringLiteral(R"((?<![0-9A-Fa-f])[0-9A-Fa-f]{7,40}(?![0-9A-Fa-f]))")};
    static const QRegularExpression wordPattern{
        QStringLiteral(R"((?<![\p{L}\p{N}_])[\p{L}\p{N}_]+(?:[-'][\p{L}\p{N}_]+)*(?![\p{L}\p{N}_]))")};
    const std::array<std::pair<QString, const QRegularExpression *>, 9> patterns{{
        {QStringLiteral("url"), &urlPattern},
        {QStringLiteral("path-line"), &pythonPathLinePattern},
        {QStringLiteral("path-line"), &quotedPathLinePattern},
        {QStringLiteral("path-line"), &spacedPathLinePattern},
        {QStringLiteral("path-line"), &pathLinePattern},
        {QStringLiteral("path"), &pathPattern},
        {QStringLiteral("ip"), &ipPattern},
        {QStringLiteral("hash"), &hashPattern},
        {QStringLiteral("word"), &wordPattern},
    }};

    QVector<QPair<int, QRegularExpression>> customMatchers;
    constexpr qsizetype maxCustomPatternTextLength{4096};
    if (customPatterns.size() <= maxCustomPatternTextLength) {
        const auto customPatternLines = customPatterns.split(QLatin1Char('\n'));
        customMatchers.reserve(qMin(customPatternLines.size(), qsizetype{16}));
        for (qsizetype index{0}; index < customPatternLines.size() && customMatchers.size() < 16; ++index) {
            QString pattern{customPatternLines.at(index)};
            if (pattern.endsWith(QLatin1Char('\r'))) {
                pattern.chop(1);
            }
            if (pattern.trimmed().isEmpty() || pattern.size() > 128) {
                continue;
            }

            QRegularExpression expression{QStringLiteral("(*LIMIT_MATCH=25000)(*LIMIT_DEPTH=64)(?:") + pattern + QLatin1Char(')')};
            if (expression.isValid()) {
                customMatchers.append({static_cast<int>(index + 1), std::move(expression)});
            }
        }
    }

    QString line;
    QVector<QPoint> characterCells;
    bool skipFirstLine{m_frame.firstRowContinuation};
    constexpr qsizetype maxHints{512};
    constexpr qsizetype maxCustomMatchesPerLine{64};
    constexpr qsizetype maxCustomLineLength{16384};
    qsizetype customScanBudget{1000000};
    const auto finishLine = [&] {
        if (line.isEmpty()) {
            return;
        }

        if (skipFirstLine) {
            skipFirstLine = false;
            line.clear();
            characterCells.clear();
            return;
        }

        QVector<Match> matches;

        for (const auto &[kind, pattern] : patterns) {
            if (kind == QLatin1String("word") && !includeWords) {
                continue;
            }

            auto iterator = pattern->globalMatch(line);

            while (iterator.hasNext()) {
                const auto match = iterator.next();
                const QString text{trimLinkPunctuation(match.captured())};
                const qsizetype start{match.capturedStart()};
                const qsizetype length{text.size()};

                if (length < (kind == QLatin1String("word") ? 2 : 3) || start < 0 || start + length > characterCells.size()) {
                    continue;
                }

                const bool overlaps = std::any_of(matches.cbegin(), matches.cend(), [start, length](const Match &other) {
                    return start < other.start + other.length && other.start < start + length;
                });

                if (!overlaps) {
                    matches.append({start, length, kind, text});
                }
            }
        }

        if (line.size() <= maxCustomLineLength) {
            for (const auto &[patternIndex, pattern] : std::as_const(customMatchers)) {
                if (customScanBudget < line.size() || matches.size() >= maxHints) {
                    break;
                }
                customScanBudget -= line.size();

                qsizetype searchOffset{0};
                qsizetype matchCount{0};
                while (searchOffset <= line.size() && matchCount < maxCustomMatchesPerLine && matches.size() < maxHints) {
                    const auto match = pattern.match(line, searchOffset);
                    if (!match.hasMatch()) {
                        break;
                    }

                    const qsizetype start{match.capturedStart()};
                    const qsizetype length{match.capturedLength()};
                    if (length <= 0) {
                        break;
                    }
                    searchOffset = start + length;
                    ++matchCount;
                    if (length < 2 || start < 0 || start + length > characterCells.size()) {
                        continue;
                    }

                    const bool overlaps = std::any_of(matches.cbegin(), matches.cend(), [start, length](const Match &other) {
                        return start < other.start + other.length && other.start < start + length;
                    });
                    if (!overlaps) {
                        matches.append({start, length, QStringLiteral("custom"), match.captured(), patternIndex});
                    }
                }
            }
        }

        std::stable_sort(matches.begin(), matches.end(), [](const Match &left, const Match &right) {
            return left.start < right.start;
        });

        for (const auto &match : std::as_const(matches)) {
            if (hints.size() >= maxHints) {
                break;
            }

            const QPoint first{characterCells.at(match.start)};
            const QPoint last{characterCells.at(match.start + match.length - 1)};
            QVariantMap hint{
                {QStringLiteral("text"), match.text},
                {QStringLiteral("kind"), match.kind},
                {QStringLiteral("startColumn"), first.x()},
                {QStringLiteral("startRow"), first.y()},
                {QStringLiteral("endColumn"), last.x()},
                {QStringLiteral("endRow"), last.y()},
                {QStringLiteral("revision"), QString::number(m_frameRevision)},
            };
            if (match.patternIndex > 0) {
                hint.insert(QStringLiteral("patternIndex"), match.patternIndex);
            }

            if (match.kind == QLatin1String("url")) {
                const QString urlText{match.text.startsWith(QLatin1String("www."), Qt::CaseInsensitive) ? QStringLiteral("https://") + match.text : match.text};
                const QUrl url{urlText, QUrl::StrictMode};

                if (url.isValid() && (url.scheme() == QLatin1String("http") || url.scheme() == QLatin1String("https")
                                      || url.scheme() == QLatin1String("ftp") || url.scheme() == QLatin1String("file"))) {
                    hint.insert(QStringLiteral("url"), url);
                }
            }

            hints.append(hint);
        }

        line.clear();
        characterCells.clear();
    };

    for (qsizetype y{0}; y < m_frame.rows.size() && hints.size() < maxHints; ++y) {
        const auto &row = m_frame.rows.at(y);

        for (qsizetype x{0}; x < row.size(); ++x) {
            const auto &cell = row.at(x);

            if (cell.width == 0) {
                continue;
            }

            const QString text{cell.text.isEmpty() ? QStringLiteral(" ") : cell.text};
            line += text;

            for (qsizetype i{0}; i < text.size(); ++i) {
                characterCells.append(QPoint(x, y));
            }
        }

        if (y >= m_frame.rowWrapped.size() || !m_frame.rowWrapped.at(y)) {
            finishLine();
        }
    }

    if (!line.isEmpty() && hints.size() < maxHints) {
        finishLine();
    }

    return hints;
}

bool TerminalView::selectTextHint(const QVariantMap &hint)
{
    if (!m_session || !m_session->terminal()) {
        return false;
    }

    bool revisionValid{false};
    const quint64 revision{hint.value(QStringLiteral("revision")).toULongLong(&revisionValid)};
    const QPoint first{hint.value(QStringLiteral("startColumn")).toInt(), hint.value(QStringLiteral("startRow")).toInt()};
    const QPoint last{hint.value(QStringLiteral("endColumn")).toInt(), hint.value(QStringLiteral("endRow")).toInt()};

    if (!revisionValid || revision != m_frameRevision || first.x() < 0 || first.y() < 0 || last.y() < first.y()
        || first.x() >= m_frame.columns || last.x() < 0 || last.x() >= m_frame.columns || last.y() >= m_frame.rows.size()) {
        return false;
    }

    setKeyboardSelectionMode(false);
    const bool selected{m_session->terminal()->select(first, last)};

    if (selected) {
        refresh();
    }

    return selected;
}

void TerminalView::updateHoveredLink(std::optional<QPointF> position, Qt::KeyboardModifiers modifiers)
{
    m_hoverPosition = position;
    QRegion cells;
    const QUrl link{position ? linkAtPosition(*position, &cells) : QUrl()};

    if (m_highlightedLink != cells) {
        m_highlightedLink = cells;
        update();
    }

    if (m_hoveredLink != link) {
        m_hoveredLink = link;

        Q_EMIT hoveredLinkChanged();
    }

    const bool showHand{modifiers.testFlag(Qt::ControlModifier) && linkActivationAllowed(modifiers)};
    const auto shape = !link.isEmpty() && showHand ? Qt::PointingHandCursor
        : m_session && m_session->terminal()       ? m_session->terminal()->mouseCursorShape()
                                                   : Qt::IBeamCursor;

    if (cursor().shape() != shape) {
        setCursor(shape);
    }
}

bool TerminalView::requireCtrlForLinks() const
{
    return m_requireCtrlForLinks;
}

void TerminalView::setRequireCtrlForLinks(bool required)
{
    if (m_requireCtrlForLinks == required) {
        return;
    }

    m_requireCtrlForLinks = required;

    Q_EMIT requireCtrlForLinksChanged();
}

bool TerminalView::linkActivationAllowed(Qt::KeyboardModifiers modifiers) const
{
    if (modifiers.testFlag(Qt::AltModifier)) {
        return false;
    }

    if (modifiers.testFlag(Qt::ControlModifier)) {
        return true;
    }

    return !m_requireCtrlForLinks && !modifiers.testFlag(Qt::ShiftModifier)
        && (!m_session || m_session->isReadOnly() || !m_session->terminal() || !m_session->terminal()->mouseTracking());
}

void TerminalView::requestPaste(const QString &text)
{
    if (m_promptConvertTabsToSpaces && text.contains(QLatin1Char('\t'))) {
        if (m_session && !m_session->isReadOnly() && !m_session->pasteInProgress()) {
            Q_EMIT tabsToSpacesPasteRequested(m_session, text, false);
        }
        return;
    }

    requestPasteAfterTabConversionReview(text);
}

bool TerminalView::promptConvertTabsToSpaces() const
{
    return m_promptConvertTabsToSpaces;
}

void TerminalView::setPromptConvertTabsToSpaces(bool enabled)
{
    if (m_promptConvertTabsToSpaces == enabled) {
        return;
    }

    m_promptConvertTabsToSpaces = enabled;
    Q_EMIT promptConvertTabsToSpacesChanged();
}

void TerminalView::requestPasteAfterTabConversionReview(const QString &text)
{
    if (!m_session || m_session->isReadOnly() || m_session->pasteInProgress()) {
        return;
    }

    if (m_confirmMultilinePaste && (text.contains(QLatin1Char('\n')) || text.contains(QLatin1Char('\r')))) {
        Q_EMIT multilinePasteRequested(m_session, text);
    } else {
        if (m_session->pasteApprovedText(text)) {
            Q_EMIT pasteAccepted(text);
        }
        refresh();
        forceActiveFocus();

        if (!text.isEmpty()) {
            resetCursorBlink();
        }
    }
}

void TerminalView::paste()
{
    requestPaste(QGuiApplication::clipboard()->text());
}

QString TerminalView::clipboardText() const
{
    return QGuiApplication::clipboard()->text();
}

QVariantList TerminalView::clipboardTextRepresentations() const
{
    return textRepresentationsForMimeData(QGuiApplication::clipboard()->mimeData());
}

QVariantList TerminalView::textRepresentationsForMimeData(const QMimeData *mime)
{
    constexpr qsizetype maximumBytes{4 * 1024 * 1024};
    constexpr qsizetype maximumPngBytes{3 * 1024 * 1024};
    constexpr qsizetype maximumImageMemoryBytes{16 * 1024 * 1024};
    constexpr qsizetype maximumImagePixels{2 * 1024 * 1024};
    constexpr int maximumImageDimension{2048};
    if (!mime) {
        return {};
    }

    QVariantList representations;
    const auto append = [&representations](QString label, QString mimeType, QString text) {
        if (text.isEmpty() || text.toUtf8().size() > 4 * 1024 * 1024) {
            return;
        }
        QVariantMap representation;
        representation.insert(QStringLiteral("label"), std::move(label));
        representation.insert(QStringLiteral("mimeType"), std::move(mimeType));
        representation.insert(QStringLiteral("text"), std::move(text));
        representations.append(QVariant::fromValue(representation));
    };

    if (mime->hasText()) {
        append(i18nd("kwi-terminal", "Plain text"), QStringLiteral("text/plain"), mime->text());
    }
    if (mime->hasHtml()) {
        const QString html{mime->html()};
        if (html.toUtf8().size() <= maximumBytes) {
            QTextDocument document;
            document.setHtml(html);
            append(i18nd("kwi-terminal", "Formatted text as plain text"), QStringLiteral("text/html"), document.toPlainText());
        }
    }
    if (mime->hasUrls()) {
        QStringList lines;
        const QList<QUrl> urls{mime->urls()};
        if (urls.size() > 4096) {
            return representations;
        }
        lines.reserve(urls.size());
        qsizetype totalBytes{0};
        for (const QUrl &url : urls) {
            QString line;
            if (url.isLocalFile()) {
                line = url.toLocalFile();
            } else if (url.isValid() && !url.isEmpty()) {
                line = url.toString(QUrl::FullyEncoded);
            }
            if (line.isEmpty()) {
                continue;
            }
            const qsizetype lineBytes{line.toUtf8().size()};
            const qsizetype separatorBytes{lines.isEmpty() ? 0 : 1};
            if (lineBytes + separatorBytes > maximumBytes - totalBytes) {
                lines.clear();
                break;
            }
            totalBytes += lineBytes + separatorBytes;
            lines.append(std::move(line));
        }
        append(i18nd("kwi-terminal", "File and link list"), QStringLiteral("text/uri-list"), lines.join(QLatin1Char('\n')));
    }
    if (mime->hasImage()) {
        const QImage image{qvariant_cast<QImage>(mime->imageData())};
        if (!image.isNull() && image.width() > 0 && image.height() > 0 && image.width() <= maximumImageDimension
            && image.height() <= maximumImageDimension
            && qsizetype(image.width()) * qsizetype(image.height()) <= maximumImagePixels
            && image.sizeInBytes() <= maximumImageMemoryBytes) {
            QByteArray png;
            QBuffer buffer{&png};
            if (buffer.open(QIODevice::WriteOnly) && image.save(&buffer, "PNG") && png.size() <= maximumPngBytes) {
                append(i18nd("kwi-terminal", "Image as PNG Base64"),
                       QStringLiteral("image/png"), QString::fromLatin1(png.toBase64()));
            }
        }
    }
    return representations;
}

QVariantMap TerminalView::transformPasteText(const QString &text, const QString &operation, const QString &pattern, const QString &replacement) const
{
    constexpr qsizetype maximumBytes{4 * 1024 * 1024};
    const auto inputBytes{text.toUtf8()};
    if (inputBytes.size() > maximumBytes) {
        return {{QStringLiteral("ok"), false}, {QStringLiteral("error"), i18nd("kwi-terminal", "The paste text is larger than 4 MiB.")}};
    }

    QString transformed;
    if (operation == QLatin1String("escape_special")) {
        transformed.reserve(text.size() * 2);
        for (const QChar character : text) {
            if (character == QLatin1Char(' ') || character == QLatin1Char('\\')) {
                transformed.append(QLatin1Char('\\'));
            }
            transformed.append(character);
        }
    } else if (operation == QLatin1String("base64_encode")) {
        transformed = QString::fromLatin1(inputBytes.toBase64());
    } else if (operation == QLatin1String("base64_decode")) {
        const QByteArray encoded{text.trimmed().toLatin1()};
        const auto decoded{QByteArray::fromBase64Encoding(encoded, QByteArray::AbortOnBase64DecodingErrors)};
        if (!decoded || decoded.decoded.toBase64() != encoded) {
            return {{QStringLiteral("ok"), false}, {QStringLiteral("error"), i18nd("kwi-terminal", "The text is not canonical Base64.")}};
        }
        QStringDecoder decoder{QStringDecoder::Utf8};
        transformed = decoder(decoded.decoded);
        if (decoder.hasError() || transformed.toUtf8() != decoded.decoded) {
            return {{QStringLiteral("ok"), false}, {QStringLiteral("error"), i18nd("kwi-terminal", "The decoded bytes are not valid UTF-8 text.")}};
        }
    } else if (operation == QLatin1String("url_component_encode")) {
        transformed = QString::fromLatin1(QUrl::toPercentEncoding(text));
    } else if (operation == QLatin1String("url_component_decode")) {
        QByteArray decoded;
        decoded.reserve(inputBytes.size());
        const auto hexValue = [](char value) -> int {
            if (value >= '0' && value <= '9') return value - '0';
            if (value >= 'a' && value <= 'f') return value - 'a' + 10;
            if (value >= 'A' && value <= 'F') return value - 'A' + 10;
            return -1;
        };
        for (qsizetype i = 0; i < inputBytes.size(); ++i) {
            if (inputBytes.at(i) != '%') {
                decoded.append(inputBytes.at(i));
                continue;
            }
            if (i + 2 >= inputBytes.size()) {
                return {{QStringLiteral("ok"), false}, {QStringLiteral("error"), i18nd("kwi-terminal", "The URL component has an incomplete percent escape.")}};
            }
            const int high{hexValue(inputBytes.at(i + 1))};
            const int low{hexValue(inputBytes.at(i + 2))};
            if (high < 0 || low < 0) {
                return {{QStringLiteral("ok"), false}, {QStringLiteral("error"), i18nd("kwi-terminal", "The URL component contains an invalid percent escape.")}};
            }
            decoded.append(char(high * 16 + low));
            i += 2;
        }
        QStringDecoder decoder{QStringDecoder::Utf8};
        transformed = decoder(decoded);
        if (decoder.hasError() || transformed.toUtf8() != decoded) {
            return {{QStringLiteral("ok"), false}, {QStringLiteral("error"), i18nd("kwi-terminal", "The decoded URL component is not valid UTF-8 text.")}};
        }
    } else if (operation == QLatin1String("pretty_json")) {
        QJsonParseError parseError;
        const QJsonDocument document{QJsonDocument::fromJson(inputBytes, &parseError)};
        if (parseError.error != QJsonParseError::NoError || document.isNull()) {
            return {{QStringLiteral("ok"), false}, {QStringLiteral("error"), i18nd("kwi-terminal", "Enter a valid JSON object or array to format.")}};
        }
        transformed = QString::fromUtf8(document.toJson(QJsonDocument::Indented));
    } else if (operation == QLatin1String("tabs_to_spaces")) {
        bool widthIsValid{false};
        const int spacesPerTab{pattern.toInt(&widthIsValid)};
        if (!widthIsValid || spacesPerTab < 1 || spacesPerTab > 16) {
            return {{QStringLiteral("ok"), false}, {QStringLiteral("error"), i18nd("kwi-terminal", "Choose between 1 and 16 spaces for each tab.")}};
        }
        transformed.reserve(text.size());
        for (const QChar character : text) {
            if (character == QLatin1Char('\t')) {
                transformed.append(QString(spacesPerTab, QLatin1Char(' ')));
            } else {
                transformed.append(character);
            }
        }
    } else if (operation == QLatin1String("regex_replace")) {
        if (pattern.isEmpty() || pattern.size() > 256 || replacement.size() > 4096) {
            return {{QStringLiteral("ok"), false}, {QStringLiteral("error"), i18nd("kwi-terminal", "Enter a pattern up to 256 characters and replacement text up to 4,096 characters.")}};
        }
        const QRegularExpression expression{QStringLiteral("(*LIMIT_MATCH=25000)(*LIMIT_DEPTH=64)(?:") + pattern + QLatin1Char(')')};
        if (!expression.isValid()) {
            return {{QStringLiteral("ok"), false}, {QStringLiteral("error"), expression.errorString()}};
        }
        if (!expression.match(text).isValid()) {
            return {{QStringLiteral("ok"), false}, {QStringLiteral("error"), i18nd("kwi-terminal", "The pattern exceeded its safe matching limits.")}};
        }
        transformed = text;
        transformed.replace(expression, replacement);
    } else {
        return {{QStringLiteral("ok"), false}, {QStringLiteral("error"), i18nd("kwi-terminal", "Choose a supported paste transformation.")}};
    }

    if (transformed.toUtf8().size() > maximumBytes) {
        return {{QStringLiteral("ok"), false}, {QStringLiteral("error"), i18nd("kwi-terminal", "The transformed paste is larger than 4 MiB.")}};
    }
    return {{QStringLiteral("ok"), true}, {QStringLiteral("text"), transformed}, {QStringLiteral("changed"), transformed != text}};
}

bool TerminalView::pasteFileBase64()
{
    constexpr qint64 maximumFileBytes{16 * 1024 * 1024};
    if (!m_session || !m_session->isActive() || m_session->isReadOnly() || m_session->pasteInProgress()) {
        return false;
    }

    const QMimeData *mime{QGuiApplication::clipboard()->mimeData()};
    const QList<QUrl> urls{mime ? mime->urls() : QList<QUrl>{}};
    if (urls.size() != 1 || !urls.constFirst().isLocalFile()) {
        return false;
    }

    QFileInfo info{urls.constFirst().toLocalFile()};
    if (!info.isFile() || info.size() < 1 || info.size() > maximumFileBytes) {
        return false;
    }
    QFile file{info.filePath()};
    if (!file.open(QIODevice::ReadOnly)) {
        return false;
    }
    const QByteArray contents{file.read(maximumFileBytes + 1)};
    if (file.error() != QFileDevice::NoError || contents.isEmpty() || contents.size() > maximumFileBytes) {
        return false;
    }

    requestPaste(QString::fromLatin1(contents.toBase64()));
    return true;
}

bool TerminalView::pasteSlow()
{
    return requestSlowPaste(QGuiApplication::clipboard()->text());
}

bool TerminalView::requestSlowPaste(const QString &text)
{
    if (m_promptConvertTabsToSpaces && text.contains(QLatin1Char('\t'))) {
        if (m_session && !m_session->isReadOnly() && !m_session->pasteInProgress() && !text.isEmpty()) {
            Q_EMIT tabsToSpacesPasteRequested(m_session, text, true);
            return true;
        }
        return false;
    }

    return requestSlowPasteAfterTabConversionReview(text);
}

bool TerminalView::requestSlowPasteAfterTabConversionReview(const QString &text)
{
    if (!m_session || m_session->isReadOnly() || m_session->pasteInProgress() || text.isEmpty()) {
        return false;
    }

    if (m_confirmMultilinePaste && (text.contains(QLatin1Char('\n')) || text.contains(QLatin1Char('\r')))) {
        Q_EMIT slowMultilinePasteRequested(m_session, text);
        return true;
    }

    if (!m_session->pasteApprovedTextSlow(text)) {
        return false;
    }
    Q_EMIT pasteAccepted(text);
    refresh();
    forceActiveFocus();
    resetCursorBlink();
    return true;
}

void TerminalView::pasteSelection()
{
    requestPaste(QGuiApplication::clipboard()->text(QClipboard::Selection));
}

bool TerminalView::copyCommandOutput()
{
    if (!m_session) {
        return false;
    }

    const QString output{m_session->commandOutput()};

    if (output.isEmpty()) {
        return false;
    }

    QGuiApplication::clipboard()->setText(output);
    Q_EMIT clipboardTextCopied(output);

    return true;
}

void TerminalView::reportPasteAccepted(const QString &text, Kwi::Session *origin)
{
    if (origin && origin == m_session && !origin->isReadOnly()) {
        Q_EMIT pasteAccepted(text);
    }
}

void TerminalView::selectAll()
{
    setKeyboardSelectionMode(false);

    if (m_session && m_session->terminal()) {
        m_session->terminal()->selectAll();
    }
}

void TerminalView::find(const QString &text, bool forward)
{
    if (!m_session) {
        return;
    }

    if (text.isEmpty()) {
        clearSearch();

        return;
    }

    setKeyboardSelectionMode(false);
    if (!text.isEmpty() || m_search) ensureSearch()->find(text, forward);
}

void TerminalView::clearSearch()
{
    setKeyboardSelectionMode(false);
    if (m_search) m_search->clear();

    if (m_session && m_session->terminal()) {
        m_session->terminal()->clearSelection();
    }
}

void TerminalView::zoomIn()
{
    if (m_session) {
        m_session->setZoomOffset(qMin(72.0 - fontPointSize(), m_zoom + 1.0));
    }
}

void TerminalView::zoomOut()
{
    if (m_session) {
        m_session->setZoomOffset(qMax(6.0 - fontPointSize(), m_zoom - 1.0));
    }
}

void TerminalView::resetZoom()
{
    if (m_session) {
        m_session->setZoomOffset(0);
    }
}

void TerminalView::scrollTo(qreal position)
{
    if (!m_session || !m_session->terminal() || m_publishingScroll || !std::isfinite(position)) {
        return;
    }

    // Round to avoid scrolling backward when the scrollbar echoes its current position.
    const auto offset = quint64(std::round(qBound(0.0, position, 1.0) * m_frame.scrollTotal));

    m_session->terminal()->scrollTo(offset);
    refresh();
}

void TerminalView::scrollLines(qint64 lines)
{
    if (!m_session || !m_session->terminal()) {
        return;
    }

    m_session->terminal()->scroll(lines);
    refresh();
}

void TerminalView::scrollPages(int pages)
{
    scrollLines(qint64{pages} * qMax(qsizetype{1}, m_frame.rows.size() - 1));
}

void TerminalView::scrollHistory(QPoint pixelDelta, QPoint angleDelta, Qt::KeyboardModifiers modifiers)
{
    if (!m_session || !m_session->terminal()) {
        return;
    }

    int rows{0};

    if (modifiers.testFlag(Qt::ShiftModifier)) {
        // Match QScrollBar: cap at one page per event and discard fractional rows.
        m_wheelAngleRemainder = {};
        m_wheelPixelRemainder = {};
        m_zoomWheelRemainder = 0;
        const qreal pages{qBound(-1.0, angleDelta.y() / 120.0, 1.0)};
        rows = int(pages * m_frame.rows.size());
    } else {
        rows = wheelSteps(pixelDelta, angleDelta, false).y();
    }

    if (rows != 0) {
        m_session->terminal()->scroll(-rows);
        refresh();
    }
}

void TerminalView::encodeKey(QKeyEvent *event)
{
    if (!m_session || !m_session->terminal()) {
        return;
    }

    if (m_session->isReadOnly()) {
        event->accept();

        return;
    }

    const auto output = m_session->terminal()->encodeKey(
        *event,
        {.capsLock = modifierKeyInfo()->isKeyLocked(Qt::Key_CapsLock), .numLock = modifierKeyInfo()->isKeyLocked(Qt::Key_NumLock)});

    if (!output.isEmpty()) {
        m_session->send(output);

        if (event->type() != QEvent::KeyRelease) {
            m_session->terminal()->scrollBottom();
            m_session->terminal()->clearSelection();
            refresh();
        }
    }

    if (event->type() == QEvent::KeyPress) {
        resetCursorBlink();
    }

    event->accept();
}

bool TerminalView::keyboardSelectionMode() const
{
    return m_keyboardSelectionMode;
}

QRectF TerminalView::selectionCursorRectangle() const
{
    if (!m_keyboardSelectionMode || m_keyboardCursor.y() < 0 || m_keyboardCursor.y() >= m_frame.rows.size())
        return {};

    const QPoint cell{qMin(m_keyboardCursor.x(), m_frame.columns - 1), m_keyboardCursor.y()};
    int width{1};

    if (cell.x() >= 0 && cell.x() < m_frame.rows[cell.y()].size()) {
        width = qMax(1, int(m_frame.rows[cell.y()][cell.x()].width));
    }

    return QRectF(leftPadding() + cell.x() * m_cellWidth, topPadding() + cell.y() * m_cellHeight, width * m_cellWidth, m_cellHeight);
}

void TerminalView::toggleSelectionMode()
{
    setKeyboardSelectionMode(!m_keyboardSelectionMode);
}

void TerminalView::setKeyboardSelectionMode(bool enabled)
{
    if (m_keyboardSelectionMode == enabled || (enabled && (!m_session || !m_session->terminal() || m_frame.rows.isEmpty()))) {
        return;
    }

    m_keyboardSelectionMode = enabled;
    m_pressedKeys.clear();
    resetPreedit();
    updateInputMethod(Qt::ImEnabled);

    if (enabled) {
        const QPoint cell{qBound(0, m_frame.cursor.x(), m_frame.columns - 1), qBound(0, m_frame.cursor.y(), int(m_frame.rows.size()) - 1)};
        m_session->terminal()->select(cell, cell, false);
        m_keyboardCursor = m_frame.glyphStart(cell);

        forceActiveFocus();
    }

    Q_EMIT keyboardSelectionChanged();
}

bool TerminalView::handleSelectionKey(QKeyEvent *event)
{
    if (!m_keyboardSelectionMode || !m_session || !m_session->terminal()) {
        return false;
    }

    // Output can invalidate the native selection before the next frame is polished.
    if (!m_session->terminal()->hasSelection()) {
        setKeyboardSelectionMode(false);

        return false;
    }

    const int key{event->key()};

    if (key == Qt::Key_Escape) {
        setKeyboardSelectionMode(false);
        event->accept();

        return true;
    }

    if (key == Qt::Key_Return || key == Qt::Key_Enter || (key == Qt::Key_C && event->modifiers().testFlag(Qt::ControlModifier))) {
        copy();
        setKeyboardSelectionMode(false);
        event->accept();

        return true;
    }

    if (key == Qt::Key_Tab || key == Qt::Key_Backtab) {
        setKeyboardSelectionMode(false);
        event->ignore();

        return true;
    }

    using Adjustment = GhosttyQt::SelectionAdjustment;
    Adjustment adjustment;
    const bool control{event->modifiers().testFlag(Qt::ControlModifier)};

    switch (key) {
    case Qt::Key_Left:
        adjustment = Adjustment::Left;
        break;
    case Qt::Key_Right:
        adjustment = Adjustment::Right;
        break;
    case Qt::Key_Up:
        adjustment = Adjustment::Up;
        break;
    case Qt::Key_Down:
        adjustment = Adjustment::Down;
        break;
    case Qt::Key_Home:
        adjustment = control ? Adjustment::Start : Adjustment::StartOfLine;
        break;
    case Qt::Key_End:
        adjustment = control ? Adjustment::End : Adjustment::EndOfLine;
        break;
    case Qt::Key_PageUp:
        adjustment = Adjustment::PageUp;
        break;
    case Qt::Key_PageDown:
        adjustment = Adjustment::PageDown;
        break;
    default:
        event->accept();

        return true;
    }

    // Keep the logical end-of-text position when Right cannot advance.
    if (key == Qt::Key_Right && m_keyboardCursor == QPoint{m_frame.columns, int(m_frame.rows.size()) - 1}
        && m_frame.scrollOffset + m_frame.rows.size() == m_frame.scrollTotal) {
        event->accept();

        return true;
    }

    // A logical line-end caret is one position beyond the native selection.
    const auto next = key == Qt::Key_Left && m_keyboardCursor.x() == m_frame.columns
        ? std::optional<QPoint>{m_frame.glyphStart({m_frame.columns - 1, m_keyboardCursor.y()})}
        : m_session->terminal()->adjustSelection(adjustment, event->modifiers().testFlag(Qt::ShiftModifier));

    if (!next) {
        event->accept();

        return true;
    }

    if (m_keyboardCursor != *next) {
        m_keyboardCursor = *next;

        Q_EMIT keyboardSelectionChanged();
    }

    event->accept();

    return true;
}

void TerminalView::showContextMenu()
{
    const QRectF cursor{m_keyboardSelectionMode ? selectionCursorRectangle() : inputMethodQuery(Qt::ImCursorRectangle).toRectF()};
    const QPointF position{cursor.center()};
    updateHoveredLink(position, QGuiApplication::keyboardModifiers());

    Q_EMIT contextMenuRequested(position);
}

void TerminalView::sendKey(int key, Qt::KeyboardModifiers modifiers, const QString &text)
{
    forceActiveFocus();
    QKeyEvent press(QEvent::KeyPress, key, modifiers, text);
    keyPressEvent(&press);
    QKeyEvent release(QEvent::KeyRelease, key, modifiers);
    keyReleaseEvent(&release);
}

void TerminalView::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Menu || (event->key() == Qt::Key_F10 && event->modifiers() == Qt::ShiftModifier)) {
        showContextMenu();
        event->accept();

        return;
    }

    if (handleSelectionKey(event)) {
        return;
    }

    if (event->key() == Qt::Key_Control || event->key() == Qt::Key_Shift || event->key() == Qt::Key_Alt) {
        updateHoveredLink(m_hoverPosition, event->modifiers());
    }

    if (m_session) {
        m_pressedKeys.insert(keyIdentity(event));
    }

    encodeKey(event);
}

void TerminalView::keyReleaseEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Control || event->key() == Qt::Key_Shift || event->key() == Qt::Key_Alt) {
        updateHoveredLink(m_hoverPosition, event->modifiers());
    }

    // Application shortcuts can consume a press before it reaches this item.
    // Do not leak an unmatched release into Kitty's keyboard protocol.
    if (!event->isAutoRepeat() && m_pressedKeys.remove(keyIdentity(event))) {
        encodeKey(event);
    }

    event->accept();
}

void TerminalView::resetPreedit()
{
    // Reset the input context too, or it may commit composition after the overlay is cleared.
    if (hasActiveFocus() && !m_preedit.isEmpty()) {
        QGuiApplication::inputMethod()->reset();
    }

    m_preedit.clear();
    m_preeditAttributes.clear();
}

void TerminalView::inputMethodEvent(QInputMethodEvent *event)
{
    if (!m_session || m_session->state() != Session::State::Running || !m_session->terminal() || m_session->isReadOnly() || m_keyboardSelectionMode) {
        event->accept();

        return;
    }

    if (!event->commitString().isEmpty()) {
        m_session->send(event->commitString().toUtf8());
    }

    if (!event->commitString().isEmpty() || !event->preeditString().isEmpty()) {
        m_session->terminal()->scrollBottom();
        m_session->terminal()->clearSelection();
        refresh();
    }

    m_preedit = event->preeditString();
    m_preeditAttributes = event->attributes();
    resetCursorBlink();
    updateInputMethod(Qt::ImCursorRectangle);
    update();
    event->accept();
}

void TerminalView::dragEnterEvent(QDragEnterEvent *event)
{
    if (m_session && m_session->isActive() && !m_session->isReadOnly() && event->possibleActions().testFlag(Qt::CopyAction)
        && (event->mimeData()->hasText() || event->mimeData()->hasFormat(QStringLiteral("application/vnd.portal.filetransfer"))
            || std::ranges::any_of(KUrlMimeData::mimeDataTypes(), [event](const QString &type) {
                   return event->mimeData()->hasFormat(type);
               }))) {
        event->setDropAction(Qt::CopyAction);
        event->accept();
    } else {
        event->ignore();
    }
}

void TerminalView::dragMoveEvent(QDragMoveEvent *event)
{
    if (m_session && m_session->isActive() && !m_session->isReadOnly() && event->possibleActions().testFlag(Qt::CopyAction)) {
        event->setDropAction(Qt::CopyAction);
        event->accept();
    } else {
        event->ignore();
    }
}

void TerminalView::dropEvent(QDropEvent *event)
{
    if (!m_session || !m_session->isActive() || m_session->isReadOnly() || !event->possibleActions().testFlag(Qt::CopyAction)) {
        event->ignore();

        return;
    }

    const auto *mime = event->mimeData();
    const auto urls = KUrlMimeData::urlsFromMimeData(mime, KUrlMimeData::PreferLocalUrls);
    QString text;

    if (!urls.isEmpty()) {
        for (const QUrl &url : urls) {
            if (!url.isValid()) {
                continue;
            }

            text += KShell::quoteArg(url.isLocalFile() ? url.toLocalFile() : url.toString(QUrl::FullyEncoded));
            text += QLatin1Char(' ');
        }
    } else if (mime->hasText()) {
        text = mime->text();
    } else {
        event->ignore();

        return;
    }

    requestPaste(text);
    event->setDropAction(Qt::CopyAction);
    event->accept();
}

QVariant TerminalView::inputMethodQuery(Qt::InputMethodQuery query) const
{
    switch (query) {
    case Qt::ImEnabled:
        return m_session && m_session->state() == Session::State::Running && m_session->terminal() && !m_session->isReadOnly() && !m_keyboardSelectionMode;
    case Qt::ImCursorRectangle: {
        const QPoint caret{GhosttyQt::Quick::layoutPreedit(m_frame, m_preedit, m_preeditAttributes).caret};

        return QRectF(leftPadding() + caret.x() * m_cellWidth, topPadding() + caret.y() * m_cellHeight, m_cellWidth, m_cellHeight);
    }
    case Qt::ImFont:
        return m_font;
    case Qt::ImHints:
        return int(Qt::ImhNoPredictiveText | Qt::ImhNoAutoUppercase);
    case Qt::ImSurroundingText:
        return QString();
    case Qt::ImCursorPosition:
    case Qt::ImAnchorPosition:
        return 0;
    default:
        return QQuickItem::inputMethodQuery(query);
    }
}

QPoint TerminalView::cellAt(QPointF position) const
{
    return {qBound(0, int((position.x() - leftPadding()) / m_cellWidth), qMax(0, m_frame.columns - 1)),
            qBound(0, int((position.y() - topPadding()) / m_cellHeight), qMax(0, int(m_frame.rows.size()) - 1))};
}

QPointF TerminalView::terminalPosition(QPointF position) const
{
    return {(position.x() - leftPadding()) * m_frame.cellPixels.width() / m_cellWidth,
            (position.y() - topPadding()) * m_frame.cellPixels.height() / m_cellHeight};
}

bool TerminalView::updateSelection(GhosttyQt::SelectionEvent::Type type, QPointF position, quint64 timestamp)
{
    if (!m_session || !m_session->terminal()) {
        return false;
    }

    m_selectionPointer = position;
    const qreal dpr{window() ? window()->effectiveDevicePixelRatio() : 1};
    const bool handled = m_session->terminal()->selectionGesture({
        .type = type,
        .cell = cellAt(position),
        .position = terminalPosition(position),
        .timestamp = timestamp,
        .repeatInterval = qGuiApp->styleHints()->mouseDoubleClickInterval(),
        .repeatDistance = qRound(qGuiApp->styleHints()->mouseDoubleClickDistance() * dpr),
        .rectangle = m_selectionRectangle,
        .linkAt =
            [this](const GhosttyQt::Frame &frame, QPoint cell) {
                QRegion cells;
                linkAtCell(frame, cell, &cells, LinkPurpose::Selection);
                return cells;
            },
    });

    if (m_session->terminal()->selectionAutoscroll()) {
        const qreal bottom{topPadding() + m_frame.rows.size() * m_cellHeight};
        const qreal distance{qMax(topPadding() - position.y(), position.y() - bottom)};
        const int acceleration{qBound(1, int(distance / m_cellHeight) + 1, 10)};
        // Ghostty scrolls one row per tick, so vary the tick rate to accelerate selection scrolling.
        if (!m_selectionScrollTimer.isActive())
            m_selectionScrollTimer.start(std::chrono::milliseconds{30 / acceleration});
    } else {
        m_selectionScrollTimer.stop();
    }

    return handled;
}

void TerminalView::scrollSelection()
{
    updateSelection(GhosttyQt::SelectionEvent::Type::Autoscroll, m_selectionPointer);
}

void TerminalView::sendMouse(GhosttyQt::MouseEvent event)
{
    if (!m_session || !m_session->terminal())
        return;

    event.position = terminalPosition(event.position);
    event.cellSize = m_frame.cellPixels;
    event.size = QSizeF(m_frame.columns * m_frame.cellPixels.width(), m_frame.rows.size() * m_frame.cellPixels.height());
    const auto bytes = m_session->terminal()->encodeMouse(event);

    if (!bytes.isEmpty())
        m_session->send(bytes);
}

bool TerminalView::shouldReportMouse(Qt::KeyboardModifiers modifiers) const
{
    if (!m_session || !m_session->terminal() || m_session->isReadOnly()) {
        return false;
    }

    const auto *terminal = m_session->terminal();

    return terminal->mouseTracking() && (!modifiers.testFlag(Qt::ShiftModifier) || terminal->mouseShiftCapture().value_or(false));
}

bool TerminalView::reportMouse(QMouseEvent *event, bool release, bool motion)
{
    if (!shouldReportMouse(event->modifiers())) {
        return false;
    }

    Qt::MouseButton button{event->button()};

    if (motion) {
        if (event->buttons().testFlag(Qt::LeftButton)) {
            button = Qt::LeftButton;
        } else if (event->buttons().testFlag(Qt::MiddleButton)) {
            button = Qt::MiddleButton;
        } else if (event->buttons().testFlag(Qt::RightButton)) {
            button = Qt::RightButton;
        }
    }

    sendMouse({
        .action = motion ? GhosttyQt::MouseEvent::Action::Move
            : release    ? GhosttyQt::MouseEvent::Action::Release
                         : GhosttyQt::MouseEvent::Action::Press,
        .button = button,
        .buttons = event->buttons(),
        .modifiers = event->modifiers(),
        .position = event->position(),
    });

    return true;
}

void TerminalView::mousePressEvent(QMouseEvent *event)
{
    setKeyboardSelectionMode(false);
    forceActiveFocus();
    m_selecting = false;
    m_selectionRectangle = event->modifiers().testFlag(Qt::ControlModifier) && event->modifiers().testFlag(Qt::AltModifier);
    m_selectionScrollTimer.stop();

    if (event->button() == Qt::LeftButton) {
        m_mousePressConsumed = false;
    }

    m_dragPending = false;
    updateHoveredLink(event->position(), event->modifiers());
    const QPoint pressedCell{cellAt(event->position())};

    if (event->button() == Qt::LeftButton && event->modifiers().testFlag(Qt::AltModifier) && !m_selectionRectangle && !m_hoveredLink.isEmpty()) {
        m_session->terminal()->cancelSelectionGesture();
        m_mousePressConsumed = true;
        auto *mime = new QMimeData;
        mime->setUrls({m_hoveredLink});

        if (!m_hoveredLink.isLocalFile()) {
            mime->setText(m_hoveredLink.toString());
        }

        event->accept();
        copyDrag(this, mime);

        return;
    }

    if (event->button() == Qt::LeftButton && event->modifiers().testFlag(Qt::ControlModifier) && !m_selectionRectangle && hasSelection()
        && pressedCell.y() < m_frame.rows.size() && pressedCell.x() < m_frame.rows.at(pressedCell.y()).size()
        && (m_frame.rows.at(pressedCell.y()).at(pressedCell.x()).flags & GhosttyQt::Selected)) {
        m_session->terminal()->cancelSelectionGesture();
        m_dragPending = true;
        m_mousePressConsumed = true;
        m_dragStart = event->position();
        event->accept();

        return;
    }

    if (event->button() == Qt::LeftButton && event->modifiers().testFlag(Qt::ControlModifier) && !m_selectionRectangle && !m_hoveredLink.isEmpty()) {
        if (m_session && m_session->terminal())
            m_session->terminal()->cancelSelectionGesture();

        m_mousePressConsumed = true;
        openLink();
        event->accept();

        return;
    }

    if (reportMouse(event, false, false)) {
        m_session->terminal()->cancelSelectionGesture();
        event->accept();

        return;
    }

    if (event->button() == Qt::LeftButton) {
        m_selecting = true;
        const bool extend{event->modifiers().testFlag(Qt::ShiftModifier) && m_session && m_session->terminal()
                          && m_session->terminal()->canExtendSelectionGesture()};
        updateSelection(extend ? GhosttyQt::SelectionEvent::Type::Drag : GhosttyQt::SelectionEvent::Type::Press, event->position(), event->timestamp());
    } else {
        if (m_session && m_session->terminal())
            m_session->terminal()->cancelSelectionGesture();

        if (event->button() == Qt::MiddleButton) {
            requestPaste(QGuiApplication::clipboard()->text(QClipboard::Selection));
        } else if (event->button() == Qt::RightButton) {
            Q_EMIT contextMenuRequested(event->position());
        }
    }

    event->accept();
}

void TerminalView::mouseMoveEvent(QMouseEvent *event)
{
    if (m_dragPending) {
        event->accept();

        if ((event->position() - m_dragStart).manhattanLength() < qGuiApp->styleHints()->startDragDistance()) {
            return;
        }

        m_dragPending = false;
        const QString selected{selectedText()};

        if (!selected.isEmpty()) {
            auto *mime = new QMimeData;
            mime->setText(selected);
            copyDrag(this, mime);
        }

        return;
    }

    if (m_mousePressConsumed && event->buttons().testFlag(Qt::LeftButton)) {
        event->accept();

        return;
    }

    if (m_selecting) {
        updateSelection(GhosttyQt::SelectionEvent::Type::Drag, event->position());
        event->accept();

        return;
    }

    if (reportMouse(event, false, true)) {
        event->accept();

        return;
    }

    event->accept();
}

void TerminalView::mouseReleaseEvent(QMouseEvent *event)
{
    m_selectionScrollTimer.stop();

    if (m_dragPending && event->button() == Qt::LeftButton) {
        m_dragPending = false;
        m_mousePressConsumed = false;

        if (event->modifiers().testFlag(Qt::ControlModifier) && !m_hoveredLink.isEmpty()) {
            openLink();
        }

        event->accept();

        return;
    }

    if (m_mousePressConsumed && event->button() == Qt::LeftButton) {
        m_mousePressConsumed = false;
        event->accept();

        return;
    }

    if (m_selecting && m_session) {
        const bool released = updateSelection(GhosttyQt::SelectionEvent::Type::Release, event->position());
        m_selecting = false;

        if (released && event->button() == Qt::LeftButton && !m_requireCtrlForLinks && !m_hoveredLink.isEmpty() && !hasSelection()
            && m_session->terminal()->isSelectionClick() && linkActivationAllowed(event->modifiers()) && m_hoveredLink == linkAtPosition(event->position())) {
            openLink();
        }

        auto *clipboard = QGuiApplication::clipboard();
        const bool primarySelection{clipboard->supportsSelection()};

        if (primarySelection || m_copyOnSelect) {
            const QString text{selectedText()};

            if (!text.isEmpty()) {
                if (primarySelection) {
                    clipboard->setText(text, QClipboard::Selection);
                }

                if (m_copyOnSelect) {
                    clipboard->setText(text);
                    Q_EMIT clipboardTextCopied(text);
                }
            }
        }
    } else if (reportMouse(event, true, false)) {
        event->accept();

        return;
    }

    event->accept();
}

void TerminalView::mouseDoubleClickEvent(QMouseEvent *event)
{
    // Qt Quick already delivered this click as a press. Ghostty counts presses.
    event->accept();
}

void TerminalView::mouseUngrabEvent()
{
    if (m_selecting && m_session && m_session->terminal())
        m_session->terminal()->cancelSelectionGesture();

    m_selecting = false;
    m_selectionScrollTimer.stop();
    m_dragPending = false;
    QQuickItem::mouseUngrabEvent();
}

void TerminalView::hoverMoveEvent(QHoverEvent *event)
{
    updateHoveredLink(event->position(), event->modifiers());

    if (shouldReportMouse(event->modifiers())) {
        // Don't send mouse motion updates on frame changes when the pointer pos didn't
        // change. Sending updates would not be wrong per-se, but other terminals tend
        // to not do this, and it confuses some clients who can't handle complex mixed
        // keyboard and motion input.
        const auto &point = event->point(0);

        if (point.globalPosition() != point.globalLastPosition()) {
            sendMouse({.action = GhosttyQt::MouseEvent::Action::Move, .modifiers = event->modifiers(), .position = event->position()});
        }

        event->accept();
    } else {
        event->ignore();
    }
}

void TerminalView::hoverLeaveEvent(QHoverEvent *event)
{
    updateHoveredLink({}, Qt::NoModifier);
    event->accept();
}

QPoint TerminalView::wheelSteps(QPoint pixelDelta, QPoint angleDelta, bool mouseReporting)
{
    m_zoomWheelRemainder = 0;
    const int stepsPerNotch{mouseReporting ? 1 : QGuiApplication::styleHints()->wheelScrollLines()};

    if (m_wheelReportsMouse != mouseReporting || m_wheelStepsPerNotch != stepsPerNotch) {
        m_wheelAngleRemainder = {};
        m_wheelPixelRemainder = {};
        m_wheelReportsMouse = mouseReporting;
        m_wheelStepsPerNotch = stepsPerNotch;
    }

    if (!angleDelta.isNull()) {
        m_wheelPixelRemainder = {};

        return {accumulateWheelSteps(qreal(angleDelta.x()) * stepsPerNotch, 120, m_wheelAngleRemainder.rx()),
                accumulateWheelSteps(qreal(angleDelta.y()) * stepsPerNotch, 120, m_wheelAngleRemainder.ry())};
    }

    if (!pixelDelta.isNull()) {
        m_wheelAngleRemainder = {};

        return {accumulateWheelSteps(pixelDelta.x(), m_cellWidth, m_wheelPixelRemainder.rx()),
                accumulateWheelSteps(pixelDelta.y(), m_cellHeight, m_wheelPixelRemainder.ry())};
    }

    return {};
}

void TerminalView::wheelEvent(QWheelEvent *event)
{
    if (!m_session || !m_session->terminal()) {
        return;
    }

    if (event->modifiers().testFlag(Qt::ControlModifier)) {
        m_wheelAngleRemainder = {};
        m_wheelPixelRemainder = {};
        const int steps{accumulateWheelSteps(event->angleDelta().y(), 120, m_zoomWheelRemainder)};

        if (steps != 0) {
            m_session->setZoomOffset(qBound(6.0 - fontPointSize(), m_zoom + steps, 72.0 - fontPointSize()));
        }

        event->accept();

        return;
    }

    if (shouldReportMouse(event->modifiers())) {
        using WheelDirection = GhosttyQt::MouseEvent::WheelDirection;
        const QPoint steps{wheelSteps(event->pixelDelta(), event->angleDelta(), true)};

        const auto report = [this, event](int count, WheelDirection direction) {
            for (int i{0}; i < count; ++i) {
                sendMouse({.wheel = direction, .modifiers = event->modifiers(), .position = event->position()});
            }
        };

        report(qAbs(steps.y()), steps.y() > 0 ? WheelDirection::Up : WheelDirection::Down);
        report(qAbs(steps.x()), steps.x() > 0 ? WheelDirection::Left : WheelDirection::Right);
    } else if (!m_session->isReadOnly() && m_session->terminal()->isModeEnabled(GhosttyQt::Mode::AlternateScreen)
               && m_session->terminal()->isModeEnabled(GhosttyQt::Mode::AlternateScroll)) {
        const int steps{wheelSteps(event->pixelDelta(), event->angleDelta(), false).y()};

        for (int i{0}; i < qAbs(steps); ++i) {
            QKeyEvent key(QEvent::KeyPress, steps > 0 ? Qt::Key_Up : Qt::Key_Down, Qt::NoModifier);
            encodeKey(&key);
        }
    } else {
        scrollHistory(event->pixelDelta(), event->angleDelta(), event->modifiers());
    }

    event->accept();
}

void TerminalView::focusInEvent(QFocusEvent *event)
{
    QQuickItem::focusInEvent(event);

    if (m_session && m_session->terminal() && m_session->terminal()->isModeEnabled(GhosttyQt::Mode::FocusEvents)) {
        m_session->send(m_session->terminal()->encodeFocus(true));
    }

    resetCursorBlink();
}

void TerminalView::focusOutEvent(QFocusEvent *event)
{
    QQuickItem::focusOutEvent(event);
    m_pressedKeys.clear();
    resetPreedit();

    if (m_session && m_session->terminal())
        m_session->terminal()->cancelSelectionGesture();

    m_selecting = false;
    m_selectionRectangle = false;
    m_selectionScrollTimer.stop();
    m_dragPending = false;

    if (m_session && m_session->terminal() && m_session->terminal()->isModeEnabled(GhosttyQt::Mode::FocusEvents)) {
        m_session->send(m_session->terminal()->encodeFocus(false));
    }

    resetCursorBlink();
}
}
