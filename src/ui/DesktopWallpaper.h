// SPDX-FileCopyrightText: 2026 Jason A. Donenfeld <Jason@zx2c4.com>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#pragma once

#include <QDBusContext>
#include <QPointer>
#include <QQuickItem>
#include <QTimer>
#include <QVariantMap>
#include <QQmlEngine>
#include <QtQmlIntegration/qqmlintegration.h>
#include <memory>

namespace Kwi
{
class WallpaperCatalog : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(bool available READ available NOTIFY availableChanged)
    Q_PROPERTY(QVariantList screens READ screens NOTIFY screensChanged)
    Q_PROPERTY(QVariantMap wallpapers READ wallpapers NOTIFY wallpapersChanged)
public:
    static WallpaperCatalog *acquire();
    static WallpaperCatalog *create(QQmlEngine *engine, QJSEngine *scriptEngine);
    WallpaperCatalog();
    void setScreens(const QVariantList &screens, const QString &activity);
    bool available() const
    {
        return m_hasPlasma && !m_screens.isEmpty();
    }
    const QString &kwinOwner() const
    {
        return m_kwinOwner;
    }
    const QVariantList &screens() const
    {
        return m_screens;
    }
    const QVariantMap &wallpapers() const
    {
        return m_wallpapers;
    }

Q_SIGNALS:
    void compositorChanged();
    void availableChanged();
    void screensChanged();
    void wallpapersChanged();

private Q_SLOTS:
    void refresh();
    void refreshScreen(uint index);

private:
    void clearWallpapers();

    QString m_kwinOwner;
    QString m_activity;
    QVariantList m_screens;
    QVariantMap m_wallpapers;
    QHash<uint, quint64> m_requests;
    quint64 m_serial = 0;
    QTimer m_slideshowTimer;
    bool m_hasPlasma = false;
};

class DesktopWallpaper : public QQuickItem, protected QDBusContext
{
    Q_OBJECT
    QML_ELEMENT
    Q_CLASSINFO("D-Bus Interface", "io.github.snapetech_org.kwing.Wallpaper")
    Q_PROPERTY(Kwi::WallpaperCatalog *catalog READ catalog CONSTANT)
    Q_PROPERTY(bool positioned READ positioned NOTIFY positionedChanged)
    Q_PROPERTY(QPointF origin READ origin NOTIFY originChanged)

public:
    explicit DesktopWallpaper(QQuickItem *parent = nullptr);
    ~DesktopWallpaper() override;

    WallpaperCatalog *catalog() const
    {
        return m_catalog;
    }
    bool positioned() const
    {
        return m_positionKnown;
    }
    QPointF origin() const
    {
        return m_origin;
    }

public Q_SLOTS:
    Q_SCRIPTABLE void SetViewport(const QString &layout);

Q_SIGNALS:
    void positionedChanged();
    void originChanged();

protected:
    void itemChange(ItemChange change, const ItemChangeData &data) override;

private:
    void trackWindow(QQuickWindow *window);
    void tagWindow();

    WallpaperCatalog *m_catalog = nullptr;
    QPointer<QQuickWindow> m_window;
    QString m_path;
    QPointF m_origin;
    bool m_positionKnown = false;
};
}
