// SPDX-FileCopyrightText: 2026 Jason A. Donenfeld <Jason@zx2c4.com>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "DesktopWallpaper.h"

#include <KDirWatch>
#ifdef Q_OS_LINUX
#include <KWaylandExtras>
#endif
#include <KWindowSystem>
#include <QCoreApplication>
#include <QDBusArgument>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQuickWindow>
#include <QScreen>
#include <QStandardPaths>
#include <QUuid>
#include <algorithm>

namespace Kwi
{
namespace
{
const QString plasma = QStringLiteral("org.kde.plasmashell");
const QString shellPath = QStringLiteral("/PlasmaShell");
const QString shellInterface = QStringLiteral("org.kde.PlasmaShell");
const QString kwin = QStringLiteral("org.kde.KWin");

void loadPositionScript(const QString &owner)
{
    static QString loadedOwner;
    if (owner.isEmpty() || owner == loadedOwner) {
        return;
    }
    const auto path = QStandardPaths::locate(QStandardPaths::GenericDataLocation, QStringLiteral("kwi/wallpaper-position.js"));
    if (path.isEmpty()) {
        return;
    }
    loadedOwner = owner;
    const auto bus = QDBusConnection::sessionBus();
    auto call = QDBusMessage::createMethodCall(owner, QStringLiteral("/Scripting"), QStringLiteral("org.kde.kwin.Scripting"), QStringLiteral("loadScript"));
    call << path << QStringLiteral("kwi-wallpaper-position");
    auto *watcher = new QDBusPendingCallWatcher(bus.asyncCall(call), QCoreApplication::instance());
    QObject::connect(watcher, &QDBusPendingCallWatcher::finished, watcher, [watcher, bus, owner] {
        const QDBusPendingReply<int> id = *watcher;
        watcher->deleteLater();
        if (id.isError()) {
            if (loadedOwner == owner) {
                loadedOwner.clear();
            }
        } else if (id.value() >= 0) {
            // KWin may reuse an occupied script ID after another script is unloaded.
            bus.asyncCall(
                QDBusMessage::createMethodCall(owner, QStringLiteral("/Scripting"), QStringLiteral("org.kde.kwin.Scripting"), QStringLiteral("start")));
        }
    });
}

QString outputName(const QVariant &screen)
{
    return screen.toMap().value(QStringLiteral("name")).toString();
}

QVariantMap wallpaperData(const QVariantMap &settings)
{
    const auto plugin = settings.value(QStringLiteral("wallpaperPlugin")).toString();
    const bool slide = plugin == QLatin1String("org.kde.slideshow");
    const bool image = slide || plugin == QLatin1String("org.kde.image");
    if (!image && plugin != QLatin1String("org.kde.color")) {
        return {};
    }

    const auto value = settings.value(QStringLiteral("Color"));
    QColor color = value.value<QColor>();
    if (value.metaType() == QMetaType::fromType<QDBusArgument>()) {
        const auto argument = value.value<QDBusArgument>();
        if (argument.currentSignature() == QLatin1String("(u)")) {
            QRgb rgba;
            argument.beginStructure();
            argument >> rgba;
            argument.endStructure();
            color = QColor::fromRgb(rgba);
        }
    }
    return {{QStringLiteral("color"), color.isValid() ? color : QColor(Qt::black)},
            {QStringLiteral("image"), image},
            {QStringLiteral("slide"), slide},
            {QStringLiteral("source"), settings.value(QStringLiteral("Image")).toString()},
            {QStringLiteral("scheduleState"), settings.value(QStringLiteral("DarkLightScheduleState")).toString()},
            {QStringLiteral("fillMode"), settings.value(QStringLiteral("FillMode"), 2)},
            {QStringLiteral("blur"), settings.value(QStringLiteral("Blur"), false)}};
}
}

WallpaperCatalog *WallpaperCatalog::acquire()
{
    static auto *catalog = new WallpaperCatalog;
    return catalog;
}

WallpaperCatalog *WallpaperCatalog::create(QQmlEngine *, QJSEngine *)
{
    auto *catalog = acquire();
    QQmlEngine::setObjectOwnership(catalog, QQmlEngine::CppOwnership);
    return catalog;
}

WallpaperCatalog::WallpaperCatalog()
{
    auto bus = QDBusConnection::sessionBus();
    if (!bus.isConnected() || !bus.interface()) {
        return;
    }
    m_kwinOwner = bus.interface()->serviceOwner(kwin).value();
    m_hasPlasma = bus.interface()->isServiceRegistered(plasma).value();
    if (m_hasPlasma) {
        loadPositionScript(m_kwinOwner);
    }
    auto *services = new QDBusServiceWatcher(kwin, bus, QDBusServiceWatcher::WatchForOwnerChange, this);
    services->addWatchedService(plasma);
    connect(services, &QDBusServiceWatcher::serviceOwnerChanged, this, [this](const QString &service, const QString &, const QString &owner) {
        if (service == kwin) {
            m_kwinOwner = owner;
            setScreens({}, {});
            Q_EMIT compositorChanged();
        } else {
            const bool wasAvailable = available();
            m_hasPlasma = !owner.isEmpty();
            if (wasAvailable != available()) {
                Q_EMIT availableChanged();
            }
            clearWallpapers();
            refresh();
        }
        if (m_hasPlasma) {
            loadPositionScript(m_kwinOwner);
        }
    });
    bus.connect(plasma, shellPath, shellInterface, QStringLiteral("wallpaperChanged"), this, SLOT(refreshScreen(uint)));

    auto *config = new KDirWatch(this);
    config->addFile(QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/plasma-org.kde.plasma.desktop-appletsrc"));
    connect(config, &KDirWatch::dirty, this, &WallpaperCatalog::refresh);
    connect(config, &KDirWatch::created, this, &WallpaperCatalog::refresh);

    m_slideshowTimer.setInterval(1000);
    connect(&m_slideshowTimer, &QTimer::timeout, this, [this] {
        for (qsizetype i = 0; i < m_screens.size(); ++i) {
            const auto name = outputName(m_screens.at(i));
            if (m_wallpapers.value(name).toMap().value(QStringLiteral("slide")).toBool() && !m_requests.contains(i)) {
                refreshScreen(i);
            }
        }
    });

    // Start loading before the first window is mapped. KWin confirms the output order in SetViewport.
    if (m_hasPlasma && !m_kwinOwner.isEmpty()) {
        const auto screens = QGuiApplication::screens();
        for (const auto *screen : screens) {
            const auto geometry = screen->geometry();
            m_screens.append(QVariantMap{{QStringLiteral("name"), screen->name()},
                                         {QStringLiteral("devicePixelRatio"), screen->devicePixelRatio()},
                                         {QStringLiteral("x"), geometry.x()},
                                         {QStringLiteral("y"), geometry.y()},
                                         {QStringLiteral("width"), geometry.width()},
                                         {QStringLiteral("height"), geometry.height()}});
        }
        refresh();
    }
}

void WallpaperCatalog::setScreens(const QVariantList &screens, const QString &activity)
{
    if (m_screens == screens && m_activity == activity) {
        return;
    }
    const bool wasAvailable = available();
    const bool reload = (!m_activity.isNull() && m_activity != activity) || !std::ranges::equal(m_screens, screens, {}, outputName, outputName);
    m_screens = screens;
    m_activity = activity;
    if (reload) {
        clearWallpapers();
    }
    Q_EMIT screensChanged();
    if (wasAvailable != available()) {
        Q_EMIT availableChanged();
    }
    if (reload) {
        refresh();
    }
}

void WallpaperCatalog::clearWallpapers()
{
    m_requests.clear();
    m_slideshowTimer.stop();
    if (!m_wallpapers.isEmpty()) {
        m_wallpapers.clear();
        Q_EMIT wallpapersChanged();
    }
}

void WallpaperCatalog::refresh()
{
    for (qsizetype i = 0; i < m_screens.size(); ++i) {
        refreshScreen(i);
    }
}

void WallpaperCatalog::refreshScreen(uint index)
{
    if (!available() || index >= m_screens.size()) {
        return;
    }
    const auto name = outputName(m_screens.at(index));
    auto call = QDBusMessage::createMethodCall(plasma, shellPath, shellInterface, QStringLiteral("wallpaper"));
    call << index;
    const auto serial = ++m_serial;
    m_requests.insert(index, serial);
    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(call), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, index, name, serial] {
        watcher->deleteLater();
        if (m_requests.value(index) != serial) {
            return;
        }
        m_requests.remove(index);
        const QDBusPendingReply<QVariantMap> reply = *watcher;
        const auto data = reply.isError() ? QVariantMap{} : wallpaperData(reply.value());
        if (m_wallpapers.value(name) == data) {
            return;
        }
        m_wallpapers.insert(name, data);
        const bool hasSlideshow = std::ranges::any_of(m_wallpapers, [](const QVariant &entry) {
            return entry.toMap().value(QStringLiteral("slide")).toBool();
        });
        if (hasSlideshow && !m_slideshowTimer.isActive()) {
            m_slideshowTimer.start();
        } else if (!hasSlideshow) {
            m_slideshowTimer.stop();
        }
        Q_EMIT wallpapersChanged();
    });
}

DesktopWallpaper::DesktopWallpaper(QQuickItem *parent)
    : QQuickItem(parent)
{
    auto bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        return;
    }

    m_catalog = WallpaperCatalog::acquire();
    if (!KWindowSystem::isPlatformWayland()) {
        return;
    }

    m_path = QStringLiteral("/io/github/snapetech_org/kwing/wallpaper/w") + QUuid::createUuid().toString(QUuid::Id128);
    if (!bus.registerObject(m_path, this, QDBusConnection::ExportScriptableSlots)) {
        m_path.clear();
        return;
    }

    connect(m_catalog, &WallpaperCatalog::compositorChanged, this, [this] {
        m_positionKnown = false;
        Q_EMIT positionedChanged();
        tagWindow();
    });
    trackWindow(window());
}

DesktopWallpaper::~DesktopWallpaper()
{
    trackWindow(nullptr);
    if (!m_path.isEmpty()) {
        QDBusConnection::sessionBus().unregisterObject(m_path);
    }
}

void DesktopWallpaper::itemChange(ItemChange change, const ItemChangeData &data)
{
    QQuickItem::itemChange(change, data);
    if (change == ItemSceneChange && !m_path.isEmpty()) {
        trackWindow(data.window);
    }
}

void DesktopWallpaper::trackWindow(QQuickWindow *window)
{
    if (m_window == window) {
        return;
    }
    if (m_window) {
        disconnect(m_window, &QWindow::visibleChanged, this, &DesktopWallpaper::tagWindow);
#ifdef Q_OS_LINUX
        if (m_window->handle()) {
            KWaylandExtras::setXdgToplevelTag(m_window, {});
        }
#endif
    }
    m_window = window;
    if (window) {
        connect(window, &QWindow::visibleChanged, this, &DesktopWallpaper::tagWindow);
        tagWindow();
    }
}

void DesktopWallpaper::tagWindow()
{
#ifdef Q_OS_LINUX
    if (m_window && m_window->isVisible()) {
        KWaylandExtras::setXdgToplevelTag(m_window, m_path);
    }
#endif
}

void DesktopWallpaper::SetViewport(const QString &layout)
{
    if (!calledFromDBus() || !m_catalog || message().service() != m_catalog->kwinOwner()) {
        return;
    }
    const auto viewport = QJsonDocument::fromJson(layout.toUtf8()).object();
    const QPointF origin(viewport.value(QLatin1String("x")).toDouble(), viewport.value(QLatin1String("y")).toDouble());
    if (m_origin != origin) {
        m_origin = origin;
        Q_EMIT originChanged();
    }
    if (!m_positionKnown) {
        m_positionKnown = true;
        Q_EMIT positionedChanged();
    }
    if (viewport.contains(QLatin1String("screens"))) {
        m_catalog->setScreens(viewport.value(QLatin1String("screens")).toVariant().toList(), viewport.value(QLatin1String("activity")).toString());
    }
}
}
