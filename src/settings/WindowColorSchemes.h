// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#pragma once

#include <QAbstractItemModel>
#include <QColor>
#include <QObject>
#include <QtQmlIntegration/qqmlintegration.h>

#ifdef Q_OS_LINUX
QT_FORWARD_DECLARE_CLASS(QDBusVariant)
Q_MOC_INCLUDE(<QDBusVariant>)
#endif

namespace Kwi
{
class WindowColorSchemes final : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(QAbstractItemModel *model READ model CONSTANT)
    Q_PROPERTY(int currentIndex READ currentIndex WRITE setCurrentIndex NOTIFY currentIndexChanged)
    Q_PROPERTY(QColor desktopAccent READ desktopAccent NOTIFY desktopAccentChanged)

public:
    explicit WindowColorSchemes(QObject *parent = nullptr);

    [[nodiscard]] QAbstractItemModel *model() const;
    [[nodiscard]] int currentIndex() const;
    void setCurrentIndex(int index);
    [[nodiscard]] QColor desktopAccent() const;
    Q_INVOKABLE QColor withContrast(const QColor &color, const QColor &against, const QColor &fallback, qreal minimum) const;

Q_SIGNALS:
    void currentIndexChanged();
    void desktopAccentChanged();

protected:
    bool eventFilter(QObject *object, QEvent *event) override;

private:
    void refreshAccent();
    QColor m_desktopAccent;
#ifdef Q_OS_LINUX
    Q_SLOT void portalSettingChanged(const QString &group, const QString &key, const QDBusVariant &value);
    QColor m_portalAccent;
    bool m_portalUpdated = false;
#endif
};
}
