// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "TmuxPaneView.h"
#include <QPainter>
#include <QMutexLocker>
#include <QEvent>
#include <QKeyEvent>
#include <QInputMethodEvent>
#include <QMouseEvent>
#include <QHoverEvent>
#include <QWheelEvent>
namespace Kwi {
TmuxPaneView::TmuxPaneView(QQuickItem *parent):QQuickPaintedItem(parent)
{
    setAcceptedMouseButtons(Qt::LeftButton|Qt::MiddleButton|Qt::RightButton);
    setAcceptHoverEvents(true);
    setFlag(ItemAcceptsInputMethod,true);
    setActiveFocusOnTab(true);
}
bool TmuxPaneView::inputFocused() const
{
    return m_control && m_control->directInput() && m_control->selectedPane()==m_id && hasActiveFocus();
}
QPointF TmuxPaneView::normalized(QPointF position) const
{
    return {position.x()/qMax(qreal(1),width()),position.y()/qMax(qreal(1),height())};
}
bool TmuxPaneView::event(QEvent *event)
{
    // Prevent application shortcuts from routing a direct terminal keystroke
    // to a different UI action while the reviewed pane has focus.
    if(event->type()==QEvent::ShortcutOverride && inputFocused()&&!static_cast<QKeyEvent *>(event)->modifiers().testFlag(Qt::MetaModifier)){event->accept();return true;}
    return QQuickPaintedItem::event(event);
}
void TmuxPaneView::keyPressEvent(QKeyEvent *event)
{
    if(!inputFocused()||event->modifiers().testFlag(Qt::MetaModifier)){QQuickPaintedItem::keyPressEvent(event);return;}
    const auto modifiers = event->modifiers();
    const bool release = (event->key() == Qt::Key_Escape && modifiers == (Qt::ControlModifier | Qt::ShiftModifier))
        || (event->key() == (m_releaseWithF12 ? Qt::Key_F12 : Qt::Key_Space)
            && modifiers == (Qt::ControlModifier | Qt::ShiftModifier | Qt::AltModifier));
    if (release) {
        m_control->disarmDirect();
        Q_EMIT inputReleased();
    } else if (!m_control->directKey(m_id, *event)) {
        const int key = event->key();
        if (key != Qt::Key_Control && key != Qt::Key_Alt && key != Qt::Key_Shift && key != Qt::Key_Meta
            && key != Qt::Key_AltGr && !(key >= Qt::Key_Dead_Grave && key <= Qt::Key_Dead_Horn)) {
            Q_EMIT inputRejected();
        }
    }
    event->accept();
}
void TmuxPaneView::inputMethodEvent(QInputMethodEvent *event)
{
    if (inputFocused() && !event->commitString().isEmpty() && !m_control->directText(m_id, event->commitString())) {
        Q_EMIT inputRejected();
    }
    event->accept();
}
void TmuxPaneView::focusOutEvent(QFocusEvent *event)
{
    m_wheelRemainder={};
    if(m_control&&m_control->selectedPane()==m_id)m_control->disarmDirect();
    QQuickPaintedItem::focusOutEvent(event);
}
void TmuxPaneView::mousePressEvent(QMouseEvent *event)
{
    const bool wasFocused=inputFocused();
    if(m_control)m_control->selectPane(m_id);
    forceActiveFocus(Qt::MouseFocusReason);
    m_mouseSent=wasFocused&&inputFocused();
    if(m_mouseSent)
        m_mouseSent=m_control->directMouse(m_id,normalized(event->position()),event->button(),event->buttons(),event->modifiers(),0);
    event->accept();
}
void TmuxPaneView::mouseReleaseEvent(QMouseEvent *event)
{
    if(m_mouseSent&&inputFocused())m_control->directMouse(m_id,normalized(event->position()),event->button(),event->buttons(),event->modifiers(),1);
    m_mouseSent=false;
    event->accept();
}
void TmuxPaneView::mouseMoveEvent(QMouseEvent *event)
{
    if(inputFocused()&&m_mouseSent)m_control->directMouse(m_id,normalized(event->position()),event->button(),event->buttons(),event->modifiers(),2);
    event->accept();
}
void TmuxPaneView::hoverMoveEvent(QHoverEvent *event)
{
    if(inputFocused())m_control->directMouse(m_id,normalized(event->position()),Qt::NoButton,Qt::NoButton,event->modifiers(),2);
    event->accept();
}
void TmuxPaneView::wheelEvent(QWheelEvent *event)
{
    if(inputFocused()){
        // Qt reports eighths of a degree; accumulate high-resolution
        // wheels and preserve both axes. Bound one event's queue contribution.
        const auto delta=event->angleDelta();
        m_wheelRemainder+=QPoint(qBound(-480,delta.x(),480),qBound(-480,delta.y(),480));
        for(bool horizontal:{false,true}){
            int &remainder=horizontal?m_wheelRemainder.rx():m_wheelRemainder.ry();
            int count=0;
            while(qAbs(remainder)>=120&&count++<4){
                const int direction=remainder>0?1:-1;
                remainder-=direction*120;
                if(!m_control->directMouse(m_id,normalized(event->position()),Qt::NoButton,Qt::NoButton,event->modifiers(),0,direction,horizontal)){
                    m_wheelRemainder={};break;
                }
            }
        }
    }else m_wheelRemainder={};
    event->accept();
}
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
    m_wheelRemainder={};m_id=id;refresh();Q_EMIT paneIdChanged();
}
void TmuxPaneView::refresh()
{
    if(!inputFocused())m_wheelRemainder={};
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
