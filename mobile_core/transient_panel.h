// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QApplication>
#include <QAction>
#include <QFrame>
#include <QElapsedTimer>
#include <QKeyEvent>
#include <QPointer>
#include <QTabletEvent>
#include <QTimer>
#include <QToolButton>
#include <QTouchEvent>
#include <QWindow>
#include <functional>
#include "menu_style.h"
#include "menu_content.h"

// Survive the dismissed panel until its complete pointer transaction ends.
// A closing tap must never become the start of a native canvas stroke.
class MobileCanvasDismissInput final : public QObject {
public:
    static MobileCanvasDismissInput *instance() {
        static QPointer<MobileCanvasDismissInput> guard;
        if(!guard)guard=new MobileCanvasDismissInput;
        return guard;
    }
    static bool canvasTarget(QWidget *widget) {
        for(;widget;widget=widget->parentWidget())
            if(widget->property("_mobileCanvasInputSurface").toBool())return true;
        return false;
    }
    void begin(QWidget *window,QEvent::Type type) {
        m_window=window;m_touch=type==QEvent::TouchBegin;m_pen=type==QEvent::TabletPress;
        m_mouse=!m_touch && !m_pen;
        if(m_touch || m_pen)m_native.restart();else m_native.invalidate();
    }
private:
    MobileCanvasDismissInput():QObject(qApp){qApp->installEventFilter(this);}
    bool eventFilter(QObject *watched,QEvent *event) override {
        const auto type=event->type();
        if(type==QEvent::ApplicationDeactivate) {m_touch=m_pen=m_mouse=false;m_native.invalidate();return false;}
        if(!m_window)return false;
        auto *widget=qobject_cast<QWidget*>(watched);
        if(widget?widget->window()!=m_window:watched!=m_window->windowHandle())return false;
        // A fresh native press is a new transaction, even if Android
        // never delivered the previous release (for example during a fold).
        if(type==QEvent::TouchBegin || type==QEvent::TabletPress ||
           ((type==QEvent::MouseButtonPress || type==QEvent::MouseButtonDblClick) &&
            static_cast<QMouseEvent*>(event)->source()==Qt::MouseEventNotSynthesized)) {
            m_touch=m_pen=m_mouse=false;
            m_native.invalidate();
            return false;
        }
        bool consume=false;
        if(m_touch && (type==QEvent::TouchUpdate || type==QEvent::TouchEnd || type==QEvent::TouchCancel)) {
            consume=true;if(type!=QEvent::TouchUpdate)m_touch=false;
        } else if(m_pen && (type==QEvent::TabletMove || type==QEvent::TabletRelease)) {
            consume=true;if(type==QEvent::TabletRelease)m_pen=false;
        } else if(type==QEvent::MouseButtonPress || type==QEvent::MouseButtonDblClick ||
                  type==QEvent::MouseMove || type==QEvent::MouseButtonRelease) {
            auto *mouse=static_cast<QMouseEvent*>(event);
            const bool nativeDuplicate=m_native.isValid() && m_native.elapsed()<400 &&
                mouse->source()!=Qt::MouseEventNotSynthesized && canvasTarget(widget);
            consume=m_mouse || m_touch || m_pen || nativeDuplicate;
            if(type==QEvent::MouseButtonRelease)m_mouse=false;
        }
        if(consume)event->accept();return consume;
    }
    QPointer<QWidget> m_window;
    QElapsedTimer m_native;
    bool m_touch=false,m_pen=false,m_mouse=false;
};

class MobileTransientPanel final : public QFrame
{
public:
    explicit MobileTransientPanel(QWidget *host) : QFrame(host)
    {
        setAttribute(Qt::WA_DeleteOnClose);
        setAttribute(Qt::WA_NoMousePropagation);
        setProperty("_mobileMenuPanel",true);
        setStyleSheet(MobileMenuStyle::panel());
        MobileCanvasDismissInput::instance();
        qApp->installEventFilter(this);
    }

    std::function<void()> onRefresh;
    std::function<QRect(const QRect &)> fitGeometry;

    void requestRefresh()
    {
        if(!onRefresh || m_refreshPending)return;
        m_refreshPending=true;
        QTimer::singleShot(0,this,[this]() {
            m_refreshPending=false;
            const auto refresh=onRefresh;
            if(isVisible() && refresh)refresh();
        });
    }

    void anchorTo(QWidget *anchor,const QSize &preferred,bool allowSide=false)
    {
        m_anchor=anchor;
        m_preferred=preferred;
        m_allowSide=allowSide;
    }

    void setOpener(QWidget *widget,QAction *action=nullptr)
    {
        m_opener=widget;
        m_action=action;
    }

    static bool closeForAnchor(QWidget *host,QWidget *anchor)
    {
        if(!host || !anchor)return false;
        for(auto *child:host->children()) {
            auto *panel=dynamic_cast<MobileTransientPanel*>(child);
            if(panel && panel->isVisible() && panel->m_anchor==anchor) {
                panel->close();
                return true;
            }
        }
        return false;
    }

    void reposition() {position();}

    void present()
    {
        MobileMenuContent::fit(this);
        const QPointer<MobileTransientPanel> panel(this);
        position();
        if(!panel)return;
        show();
        if(panel)raise();
    }

protected:
    bool event(QEvent *event) override {
        if(event->type()==QEvent::LayoutRequest && isVisible() && !m_positionPending){
            m_positionPending=true;QTimer::singleShot(0,this,[this](){m_positionPending=false;if(isVisible())position();});
        }
        return QFrame::event(event);
    }
    bool eventFilter(QObject *watched,QEvent *event) override
    {
        if(event->type()==QEvent::Hide && watched==parentWidget() && !isHidden()) {
            close();
            return false;
        }
        if(!isVisible())return false;
        auto *target=qobject_cast<QWidget*>(watched);
        if(target==parentWidget() && event->type()==QEvent::Resize) {
            const QPointer<MobileTransientPanel> panel(this);
            position();
            if(!panel)return false;
            requestRefresh();
        }

        const auto type=event->type();
        const bool sameWindow=target?target->window()==window():watched==window()->windowHandle();
        if(sameWindow && (type==QEvent::KeyPress || type==QEvent::ShortcutOverride)) {
            const int key=static_cast<QKeyEvent*>(event)->key();
            if(key==Qt::Key_Escape || key==Qt::Key_Back) {
                if(type==QEvent::KeyPress)close();
                event->accept();
                return true;
            }
        }
        // Android delivers native input to QWindow before QWidget routing.
        // Resolve that hit now, before the engine can see an outside press.
        if(!target && watched==window()->windowHandle()) {
            QPoint global;bool pointer=false;
            if(type==QEvent::MouseButtonPress || type==QEvent::MouseButtonDblClick) {
                global=static_cast<QMouseEvent*>(event)->globalPos();pointer=true;
            } else if(type==QEvent::TabletPress) {
                global=static_cast<QTabletEvent*>(event)->globalPos();pointer=true;
            } else if(type==QEvent::TouchBegin) {
                const auto points=static_cast<QTouchEvent*>(event)->touchPoints();
                if(!points.isEmpty()) {global=points.first().screenPos().toPoint();pointer=true;}
            }
            if(pointer)target=QApplication::widgetAt(global);
        }
        if(!target || target==this || isAncestorOf(target))return false;
        // Lazy resource loading can show a progress window or tooltip.
        // Dismiss on outside input, independently of background Show events.
        if(sameWindow && (type==QEvent::MouseButtonPress || type==QEvent::MouseButtonDblClick ||
                               type==QEvent::TabletPress || type==QEvent::TouchBegin)) {
            // Native touch or pen may reach a parent before Qt synthesizes
            // the button's click. Keep the opener exempt on that delivery too.
            if(type==QEvent::TouchBegin) {
                const auto *touch=static_cast<QTouchEvent*>(event);
#if QT_VERSION >= QT_VERSION_CHECK(6,0,0)
                const auto &points=touch->points();
                if(!points.isEmpty())
                    if(auto *hit=QApplication::widgetAt(points.first().globalPosition().toPoint()))target=hit;
#else
                const auto &points=touch->touchPoints();
                if(!points.isEmpty())
                    if(auto *hit=QApplication::widgetAt(points.first().screenPos().toPoint()))target=hit;
#endif
            } else if(type==QEvent::TabletPress) {
                const auto *tablet=static_cast<QTabletEvent*>(event);
#if QT_VERSION >= QT_VERSION_CHECK(6,0,0)
                const auto global=tablet->globalPosition().toPoint();
#else
                const auto global=tablet->globalPos();
#endif
                if(auto *hit=QApplication::widgetAt(global))target=hit;
            }
            if(target==this || isAncestorOf(target))return false;
            for(auto *widget=target;widget;widget=widget->parentWidget()) {
                if(widget==m_anchor || widget==m_opener)return false;
                const auto *button=qobject_cast<QToolButton*>(widget);
                if(m_action && button && button->defaultAction()==m_action)return false;
            }
            const bool canvas=MobileCanvasDismissInput::canvasTarget(target);
            if(canvas)MobileCanvasDismissInput::instance()->begin(window(),type);
            close();
            if(canvas) {event->accept();return true;}
        }
        return false;
    }

private:
    bool m_positionPending=false;
    bool m_refreshPending=false;
    bool m_allowSide=false;
    QPointer<QWidget> m_anchor,m_opener;
    QPointer<QAction> m_action;
    QSize m_preferred;

    void position()
    {
        const QSize bounds=parentWidget()->size();
        const QSize preferred=m_preferred.isValid()?m_preferred:
            QSize(450,qMin(440,qMax(1,bounds.height()*3/5)));
        const QSize size(qMin(preferred.width(),qMax(1,bounds.width()-16)),
                         qMin(MobileMenuContent::desiredHeight(this,qMin(preferred.width(),qMax(1,bounds.width()-16)),preferred.height()),qMax(1,bounds.height()-16)));
        QPoint origin((bounds.width()-size.width())/2,(bounds.height()-size.height())/2);
        if(m_anchor) {
            const QPoint anchor=parentWidget()->mapFromGlobal(m_anchor->mapToGlobal(QPoint()));
            bool allowSide=m_allowSide;
            int below=anchor.y()+m_anchor->height()+4;
            for(auto *owner=m_anchor->parentWidget();owner && owner!=parentWidget();owner=owner->parentWidget())
                if(owner->property("mobileCommandToolbar").toBool()) {
                    if(owner->width()>owner->height()) {
                        allowSide=false;
                        const QRect room=parentWidget()->property("_mobileToolbarOverlayBounds").toRect();
                        if(room.isValid())below=qMax(below,room.top()+2);
                    }
                    break;
                }
            const int above=anchor.y()-size.height()-4;
            const bool useAbove=below+size.height()>bounds.height()-8 &&
                                anchor.y()>bounds.height()-below;
            origin=QPoint(anchor.x()+(m_anchor->width()-size.width())/2,useAbove?above:below);
            if(allowSide) {
                const int right=anchor.x()+m_anchor->width()+4;
                const int left=anchor.x()-size.width()-4;
                if(anchor.x()<56 && right+size.width()<=bounds.width())
                    origin=QPoint(right,anchor.y()+(m_anchor->height()-size.height())/2);
                else if(anchor.x()+m_anchor->width()>bounds.width()-56 && left>=0)
                    origin=QPoint(left,anchor.y()+(m_anchor->height()-size.height())/2);
            }
            origin.setX(qBound(0,origin.x(),qMax(0,bounds.width()-size.width())));
            origin.setY(qBound(0,origin.y(),qMax(0,bounds.height()-size.height())));
        }
        const QRect preferredGeometry(origin,size);
        const QPointer<MobileTransientPanel> panel(this);
        const auto fit=fitGeometry;
        const QRect fitted=fit?fit(preferredGeometry):QRect();
        if(panel)setGeometry(fitted.isValid()?fitted:preferredGeometry);
    }
};
