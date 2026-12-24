// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "SharedScreenView.h"
#include <QPainter>
#include <QMutexLocker>
namespace Kwi {
void SharedScreenView::setSharing(SessionShare *sharing){
    if(m_sharing==sharing)return;
    if(m_sharing)m_sharing->disconnect(this);
    m_sharing=sharing;
    if(m_sharing){connect(m_sharing,&SessionShare::changed,this,&SharedScreenView::refresh);connect(m_sharing,&QObject::destroyed,this,[this]{m_sharing.clear();refresh();});}
    Q_EMIT sharingChanged();refresh();
}
void SharedScreenView::refresh(){
    {QMutexLocker guard(&m_lock);m_image=m_sharing?m_sharing->screen():QImage{};}
    update();
}
void SharedScreenView::paint(QPainter *p){
    p->fillRect(boundingRect(),Qt::black);
    QImage image;{QMutexLocker guard(&m_lock);image=m_image;}
    if(image.isNull())return;
    const auto size=QSizeF(image.size()).scaled(boundingRect().size(),Qt::KeepAspectRatio);
    const QRectF dest((width()-size.width())/2,(height()-size.height())/2,size.width(),size.height());
    p->setRenderHint(QPainter::SmoothPixmapTransform);p->drawImage(dest,image);
}
}
