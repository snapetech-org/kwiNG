// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#pragma once
#include "TmuxControl.h"
#include <QMutex>
#include <QPointer>
#include <QQuickPaintedItem>
#include <QtQmlIntegration/qqmlintegration.h>
namespace Kwi {
class TmuxPaneView : public QQuickPaintedItem {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(TmuxControl *control READ control WRITE setControl NOTIFY controlChanged)
    Q_PROPERTY(QString paneId READ paneId WRITE setPaneId NOTIFY paneIdChanged)
    Q_PROPERTY(bool hasImage READ hasImage NOTIFY imageChanged)
    Q_PROPERTY(bool releaseWithF12 MEMBER m_releaseWithF12 NOTIFY releaseShortcutChanged)
public:
    explicit TmuxPaneView(QQuickItem *parent=nullptr);
    TmuxControl *control() const{return m_control;}
    void setControl(TmuxControl *control);
    QString paneId() const{return m_id;}
    void setPaneId(const QString &id);
    void paint(QPainter *painter) override;
    bool hasImage() const;
Q_SIGNALS:
    void inputRejected();
    void controlChanged();
    void paneIdChanged();
    void imageChanged();
    void releaseShortcutChanged();
    void inputReleased();
protected:
    bool event(QEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void inputMethodEvent(QInputMethodEvent *event) override;
    void focusOutEvent(QFocusEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void hoverMoveEvent(QHoverEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
private:
    bool inputFocused() const;
    QPointF normalized(QPointF position) const;
    void refresh();
    QPointer<TmuxControl> m_control;
    QString m_id;
    mutable QMutex m_lock;
    QImage m_image;
    bool m_mouseSent{};
    bool m_releaseWithF12{};
    QPoint m_wheelRemainder;
};
}
