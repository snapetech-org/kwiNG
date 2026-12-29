// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: LGPL-2.0-or-later

#include "TabIcons.h"

#include <KColorScheme>
#include <KColorUtils>
#include <KLocalizedString>
#include <QFile>
#include <QIconEngine>
#include <QPainter>

namespace Kwi
{
namespace
{
// Let Qt request the actual device size in both Qt Quick and the embedded tab bar.
class TerminalIconEngine final : public QIconEngine
{
public:
    TerminalIconEngine(const QString &status, const QString &customIcon)
        : m_status(status)
        , m_customIcon(customIcon)
    {
    }

    QIconEngine *clone() const override
    {
        return new TerminalIconEngine(m_status, m_customIcon);
    }

    QPixmap pixmap(const QSize &size, QIcon::Mode mode, QIcon::State state) override
    {
        return scaledPixmap(size, mode, state, 1);
    }

    QPixmap scaledPixmap(const QSize &size, QIcon::Mode mode, QIcon::State state, qreal scale) override
    {
        QPixmap result(size * scale);
        result.setDevicePixelRatio(scale);
        result.fill(Qt::transparent);
        QPainter painter(&result);
        paint(&painter, QRect(QPoint(), size), mode, state);
        return result;
    }

    void paint(QPainter *painter, const QRect &rect, QIcon::Mode mode, QIcon::State state) override
    {
        const auto scale = painter->device()->devicePixelRatioF();
        const auto terminal = m_customIcon.isEmpty() ? QStringLiteral("utilities-terminal") : m_customIcon;
        // Leave a little room at the trailing edge so a badge never hides the prompt.
        const QRect body = rect.adjusted(0, rect.height() / 16, -rect.width() / 8, -rect.height() / 16);
        auto base = QIcon::hasThemeIcon(terminal) ? QIcon::fromTheme(terminal).pixmap(body.size(), scale, mode, state) : QPixmap{};
        if (base.isNull() && terminal != QLatin1String("utilities-terminal")) {
            // The model accepts only bounded theme names. Never use an imported
            // icon as a filesystem path, even when the native theme lacks it.
            const auto bundled = QStringLiteral(":/icons/tabs/%1.svg").arg(terminal);
            if (QFile::exists(bundled)) base = QIcon(bundled).pixmap(body.size(), scale, mode, state);
        }
        if (base.isNull()) {
            // Embedded hosts need not include our hicolor theme in their search paths.
            base.load(QStringLiteral(":/icons/hicolor/48x48/apps/io.github.snapetech_org.kwing.png"));
            base = base.scaled(body.size() * scale, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        }
        painter->drawPixmap(body, base);
        if (m_status.isEmpty()) {
            return;
        }

        painter->save();
        painter->translate(rect.topLeft());
        painter->scale(rect.width() / 16.0, rect.height() / 16.0);
        painter->setRenderHint(QPainter::Antialiasing);
        paintBadge(painter, scale);
        painter->restore();
    }

private:
    void paintBadge(QPainter *painter, qreal scale) const
    {
        const KColorScheme scheme(QPalette::Active, KColorScheme::Window);
        const auto background = scheme.background().color();

        // OSC 7501 states have their own small marks. A themed task-process-2
        // is a half-filled pie even when the application reported no percentage.
        const bool working = m_status == QLatin1String("task-process-2");
        const bool done = m_status == QLatin1String("task-complete") || m_status == QLatin1String("dialog-ok-apply");
        const bool blocked = m_status == QLatin1String("dialog-question");
        const bool error = m_status == QLatin1String("dialog-error");
        if (working || done || blocked || error) {
            const auto role = done ? KColorScheme::PositiveText
                : blocked ? KColorScheme::NeutralText
                : error ? KColorScheme::NegativeText
                        : KColorScheme::ActiveText;
            const auto color = scheme.foreground(role).color();
            painter->setPen(QPen(background, 1));
            painter->setBrush(color);
            const qreal radius = working ? 2.75 : 3.5;
            painter->drawEllipse(QPointF(15.5 - radius, 15.5 - radius), radius, radius);
            const auto ink = KColorUtils::contrastRatio(color, Qt::black) >= 4.5 ? Qt::black : Qt::white;
            painter->setPen(QPen(ink, 1.3, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            if (done) {
                painter->drawPolyline(QPolygonF{{10, 12}, {11.5, 13.5}, {14, 10.5}});
            } else if (blocked) {
                painter->drawLine(QLineF(10.9, 10.6, 10.9, 13.4));
                painter->drawLine(QLineF(13.1, 10.6, 13.1, 13.4));
            } else if (error) {
                painter->drawLine(QLineF(10.7, 10.7, 13.3, 13.3));
                painter->drawLine(QLineF(10.7, 13.3, 13.3, 10.7));
            }
        } else {
            // Keep lock, recording and monitor emblems when the theme has them.
            const auto emblem = QIcon::hasThemeIcon(m_status) ? QIcon::fromTheme(m_status).pixmap(QSize(8, 8), scale) : QPixmap{};
            painter->setPen(Qt::NoPen);
            painter->setBrush(background);
            painter->drawRoundedRect(QRectF(7, 7, 9, 9), 3, 3);
            if (emblem.isNull()) {
                painter->setBrush(scheme.foreground());
                painter->drawEllipse(QPointF(11.5, 11.5), 2.5, 2.5);
            } else {
                painter->drawPixmap(QRect(8, 8, 8, 8), emblem);
            }
        }
    }

    const QString m_status;
    const QString m_customIcon;
};
}

QVariantList TabIcons::choices()
{
    // Keep the Qt Quick and embedded KDE menus in the same order.
    const auto choice = [](const QString &name, const QString &label) {
        const auto fallback = name == QLatin1String("utilities-terminal")
            ? QStringLiteral("qrc:/icons/hicolor/48x48/apps/io.github.snapetech_org.kwing.png")
            : QStringLiteral("qrc:/icons/tabs/%1.svg").arg(name);
        return QVariantMap{{QStringLiteral("name"), name}, {QStringLiteral("label"), label}, {QStringLiteral("fallback"), fallback}};
    };
    return {
        choice(QStringLiteral("utilities-terminal"), i18ndc("kwi", "@item:inmenu", "Terminal")),
        choice(QStringLiteral("folder"), i18ndc("kwi", "@item:inmenu", "Folder")),
        choice(QStringLiteral("network-server"), i18ndc("kwi", "@item:inmenu", "Server")),
        choice(QStringLiteral("applications-development"), i18ndc("kwi", "@item:inmenu", "Development")),
        choice(QStringLiteral("tools-media-optical-burn"), i18ndc("kwi", "@item:inmenu", "Build")),
        choice(QStringLiteral("document-open-recent"), i18ndc("kwi", "@item:inmenu", "Logs")),
        choice(QStringLiteral("security-high"), i18ndc("kwi", "@item:inmenu", "Security")),
        choice(QStringLiteral("emblem-favorite"), i18ndc("kwi", "@item:inmenu", "Favourite")),
    };
}

QIcon TabIcons::bell()
{
    return QIcon::fromTheme(QStringLiteral("notification-active"),
                            QIcon::fromTheme(QStringLiteral("notifications"), QIcon(QStringLiteral(":/icons/tab-bell.svg"))));
}

QIcon TabIcons::pin()
{
    return QIcon::fromTheme(QStringLiteral("pin"), QIcon(QStringLiteral(":/icons/tab-pin.svg")));
}

QIcon TabIcons::terminal(const QString &status, const QString &customIcon)
{
    return QIcon(new TerminalIconEngine(status, customIcon));
}
}
