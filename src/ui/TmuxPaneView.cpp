// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "TmuxPaneView.h"
#include <QPainter>
#include <QMutexLocker>
namespace Kwi {
void TmuxPaneView::setControl(TmuxControl *control)
{
    if(m_control==control)return;
    if(m_control)disconnect(m_control,nullptr,this,nullptr);
    m_control=control;
    if(control){
        connect(control,&TmuxControl::changed,this,&TmuxPaneView::refresh);
        connect(control,&QObject::destroyed,this,[this]{m_control.clear();refresh();Q_EMIT controlChanged();});
    }
    refresh();Q_EMIT controlChanged();
}
void TmuxPaneView::setPaneId(const QString &id)
{
    if(m_id==id)return;
    m_id=id;refresh();Q_EMIT paneIdChanged();
}
void TmuxPaneView::refresh()
{
    const auto image=m_control?m_control->image(m_id):QImage{};
    {QMutexLocker locker(&m_lock);if(image.cacheKey()==m_image.cacheKey())return;m_image=image;}
    update(); Q_EMIT imageChanged();
}
bool TmuxPaneView::hasImage() const
{
    QMutexLocker locker(&m_lock);return !m_image.isNull();
}
void TmuxPaneView::paint(QPainter *painter)
{
    QImage image;
    {QMutexLocker locker(&m_lock);image=m_image;}
    painter->fillRect(boundingRect(),Qt::black);
    if(!image.isNull()){painter->setRenderHint(QPainter::SmoothPixmapTransform);painter->drawImage(boundingRect(),image);}
}
}
