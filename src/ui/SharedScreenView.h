// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#pragma once
#include "SessionShare.h"
#include "RecordingStore.h"
#include <QPointer>
#include <QMutex>
#include <QQuickPaintedItem>
#include <QtQmlIntegration/qqmlintegration.h>
namespace Kwi {
class SharedScreenView : public QQuickPaintedItem {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(SessionShare* sharing READ sharing WRITE setSharing NOTIFY sharingChanged)
    Q_PROPERTY(RecordingPlayback* playback READ playback WRITE setPlayback NOTIFY playbackChanged)
public:
    explicit SharedScreenView(QQuickItem *parent=nullptr):QQuickPaintedItem(parent){}
    SessionShare *sharing() const{return m_sharing;}
    void setSharing(SessionShare *sharing);
    RecordingPlayback *playback() const{return m_playback;}
    void setPlayback(RecordingPlayback *playback);
    void paint(QPainter *painter) override;
Q_SIGNALS: void sharingChanged();
    void playbackChanged();
private:
    void refresh();
    QPointer<SessionShare> m_sharing;
    QPointer<RecordingPlayback> m_playback;
    QMutex m_lock;
    QImage m_image;
};
}
