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
    if(event->type()==QEvent::ShortcutOverride && inputFocused()){event->accept();return true;}
    return QQuickPaintedItem::event(event);
}
void TmuxPaneView::keyPressEvent(QKeyEvent *event)
{
    if(!inputFocused()){QQuickPaintedItem::keyPressEvent(event);return;}
    if(event->key()==Qt::Key_Escape && event->modifiers()==(Qt::ControlModifier|Qt::ShiftModifier))
        m_control->disarmDirect();
    else m_control->directKey(m_id,*event);
    event->accept();
}
void TmuxPaneView::inputMethodEvent(QInputMethodEvent *event)
{
    if(inputFocused()&&!event->commitString().isEmpty())m_control->directText(m_id,event->commitString());
    event->accept();
}
void TmuxPaneView::focusOutEvent(QFocusEvent *event)
{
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
    if(inputFocused() && event->angleDelta().y()!=0)
        m_control->directMouse(m_id,normalized(event->position()),Qt::NoButton,Qt::NoButton,event->modifiers(),0,event->angleDelta().y());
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
