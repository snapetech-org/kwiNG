// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "WindowColorSchemes.h"

#include <KColorSchemeManager>
#include <KColorUtils>
#include <QEvent>
#include <QGuiApplication>
#include <QModelIndex>
#include <QPalette>
#include <private/qguiapplication_p.h>
#include <qpa/qplatformtheme.h>

#ifdef Q_OS_LINUX
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#endif

namespace Kwi
{
namespace
{
QColor platformAccent()
{
    // KColorSchemeManager replaces the application palette (including SystemPalette)
    // with the window scheme. Ask the platform for the desktop's own palette.
    const auto *theme = QGuiApplicationPrivate::platformTheme();
    const auto *system = theme ? theme->palette(QPlatformTheme::SystemPalette) : nullptr;
    const auto palette = system ? *system : QGuiApplication::palette();
    const auto accent = palette.color(QPalette::Active, QPalette::Accent);
    return accent.isValid() && accent.alpha() ? accent : palette.color(QPalette::Active, QPalette::Highlight);
}

#ifdef Q_OS_LINUX
QColor portalAccent(const QDBusVariant &value)
{
    if (value.variant().metaType() != QMetaType::fromType<QDBusArgument>()) {
        return {};
    }
    const auto rgb = value.variant().value<QDBusArgument>();
    if (rgb.currentSignature() != QLatin1String("(ddd)")) {
        return {};
    }
    double r = -1, g = -1, b = -1;
    rgb.beginStructure();
    rgb >> r >> g >> b;
    rgb.endStructure();
    // The appearance portal uses out-of-range channels to indicate no preference.
    if (r >= 0 && r <= 1 && g >= 0 && g <= 1 && b >= 0 && b <= 1) {
        return QColor::fromRgbF(r, g, b);
    }
    return {};
}
#endif
}

WindowColorSchemes::WindowColorSchemes(QObject *parent)
    : QObject(parent)
    , m_desktopAccent(platformAccent())
{
    qGuiApp->installEventFilter(this);
    connect(qGuiApp, &QGuiApplication::applicationStateChanged, this, &WindowColorSchemes::refreshAccent);
#ifdef Q_OS_LINUX
    // The desktop can change its accent without changing the application's
    // palette. Subscribe first and never block window creation on the portal.
    auto bus = QDBusConnection::sessionBus();
    const auto service = QStringLiteral("org.freedesktop.portal.Desktop");
    const auto path = QStringLiteral("/org/freedesktop/portal/desktop");
    const auto interfaceName = QStringLiteral("org.freedesktop.portal.Settings");
    bus.connect(service, path, interfaceName, QStringLiteral("SettingChanged"), this, SLOT(portalSettingChanged(QString, QString, QDBusVariant)));
    auto request = QDBusMessage::createMethodCall(service, path, interfaceName, QStringLiteral("ReadOne"));
    request << QStringLiteral("org.freedesktop.appearance") << QStringLiteral("accent-color");
    auto *watcher = new QDBusPendingCallWatcher(bus.asyncCall(request), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher] {
        const QDBusPendingReply<QDBusVariant> reply = *watcher;
        watcher->deleteLater();
        if (!m_portalUpdated && !reply.isError()) {
            m_portalAccent = portalAccent(reply.value());
            refreshAccent();
        }
    });
#endif
}

#ifdef Q_OS_LINUX
void WindowColorSchemes::portalSettingChanged(const QString &group, const QString &key, const QDBusVariant &value)
{
    if (group == QLatin1String("org.freedesktop.appearance") && key == QLatin1String("accent-color")) {
        m_portalUpdated = true;
        m_portalAccent = portalAccent(value);
        refreshAccent();
    }
}
#endif

bool WindowColorSchemes::eventFilter(QObject *object, QEvent *event)
{
    if (object == qGuiApp && (event->type() == QEvent::ApplicationPaletteChange || event->type() == QEvent::ThemeChange)) {
        QMetaObject::invokeMethod(this, &WindowColorSchemes::refreshAccent, Qt::QueuedConnection);
    }
    return QObject::eventFilter(object, event);
}

void WindowColorSchemes::refreshAccent()
{
    auto color = platformAccent();
#ifdef Q_OS_LINUX
    if (m_portalAccent.isValid()) {
        color = m_portalAccent;
    }
#endif
    if (color != m_desktopAccent) {
        m_desktopAccent = color;
        Q_EMIT desktopAccentChanged();
    }
}

QColor WindowColorSchemes::desktopAccent() const
{
    return m_desktopAccent;
}

QColor WindowColorSchemes::withContrast(const QColor &color, const QColor &against, const QColor &fallback, qreal minimum) const
{
    // Keep the original accent whenever possible. Move toward the theme's
    // contrasting foreground (or background for the fill) only as needed.
    for (int step = 0; step < 10; ++step) {
        const auto candidate = KColorUtils::mix(color, fallback, step / 10.0);
        if (KColorUtils::contrastRatio(candidate, against) >= minimum) {
            return candidate;
        }
    }
    return fallback;
}

QAbstractItemModel *WindowColorSchemes::model() const
{
    return KColorSchemeManager::instance()->model();
}

int WindowColorSchemes::currentIndex() const
{
    const auto *manager = KColorSchemeManager::instance();

    return manager->indexForSchemeId(manager->activeSchemeId()).row();
}

void WindowColorSchemes::setCurrentIndex(int index)
{
    if (index == currentIndex()) {
        return;
    }

    KColorSchemeManager::instance()->activateScheme(model()->index(index, 0));
    Q_EMIT currentIndexChanged();
}
}
