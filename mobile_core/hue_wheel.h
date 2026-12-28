/* SPDX-License-Identifier: GPL-2.0-or-later */
#pragma once
#include <QWidget>
#include <QColor>
#include <QPainter>
#include <QMouseEvent>
#include <QTouchEvent>
#include <QTabletEvent>
#include <QElapsedTimer>
#include <QConicalGradient>
#include <QtMath>
#include <functional>
#include <cmath>
// This is only a visual selector. Krita's KoColor and canvas resource
// provider remain authoritative for the foreground paint color.
class MobileHueWheel final : public QWidget
{
public:
    explicit MobileHueWheel(QWidget *parent=nullptr,int rimInset=15)
        : QWidget(parent),m_rimInset(rimInset)
    {
        setMinimumSize(170,170);
        setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Expanding);
        setAttribute(Qt::WA_AcceptTouchEvents,true);
    }

    std::function<void(const QColor&,bool)> onChosen;

    void showColor(const QColor &color)
    {
        if(!color.isValid() || m_dragMode!=None)return;
        qreal hue=0,sat=0,value=0,alpha=0;
        color.getHsvF(&hue,&sat,&value,&alpha);
        if(hue>=0)hue*=360.0;
        if(m_sat==sat && m_val==value &&
           (hue<0 || m_hue==hue))return;
        if(hue>=0)m_hue=hue;
        m_sat=sat;
        m_val=value;
        update();
    }

protected:
    bool event(QEvent *event) override
    {
        if((event->type()==QEvent::Hide || event->type()==QEvent::UngrabMouse) &&
           m_dragMode!=None) {
            m_dragMode=None;
            unsetCursor();
            if(onChosen)onChosen(QColor::fromHsvF(m_hue/360.0,m_sat,m_val),true);
        }
        // Handle native positions directly. Android's synthesized mouse stream
        // may wait for the drag threshold and rounds away subpixel movement.
        if(event->type()==QEvent::TouchBegin || event->type()==QEvent::TouchUpdate ||
           event->type()==QEvent::TouchEnd || event->type()==QEvent::TouchCancel) {
            m_native.restart();auto *touch=static_cast<QTouchEvent*>(event);
            const auto points=touch->touchPoints();
            if(event->type()==QEvent::TouchCancel || points.size()!=1) {
                if(m_dragMode!=None){m_dragMode=None;if(onChosen)onChosen(QColor::fromHsvF(m_hue/360.0,m_sat,m_val),true);}
            } else {
                const QPointF point=points.first().pos();
                if(event->type()==QEvent::TouchBegin)beginPosition(point);
                if(m_dragMode!=None)applyPosition(point,event->type()==QEvent::TouchEnd);
            }
            event->accept();return true;
        }
        if(event->type()==QEvent::TabletPress || event->type()==QEvent::TabletMove || event->type()==QEvent::TabletRelease) {
            m_native.restart();const auto point=static_cast<QTabletEvent*>(event)->posF();
            if(event->type()==QEvent::TabletPress)beginPosition(point);
            if(m_dragMode!=None)applyPosition(point,event->type()==QEvent::TabletRelease);
            event->accept();return true;
        }
        return QWidget::event(event);
    }

    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing,true);
        const QPointF center=wheelCenter();
        const qreal radius=wheelRadius();
        if(radius<=0)return;
        // One antialiased stroke with a continuous HSV gradient avoids the
        // exposed arc joins and pixelated rim of overlapping hue segments.
        QConicalGradient hues(center,0);
        for(int hue=0;hue<360;hue+=60)
            hues.setColorAt(hue/360.0,QColor::fromHsv(hue,255,255));
        hues.setColorAt(1.0,Qt::red);
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(QColor(18,19,22,215),12*scale()));
        p.drawEllipse(center,radius,radius);
        p.setPen(QPen(QBrush(hues),10*scale()));
        p.drawEllipse(center,radius,radius);
        const qreal angle=qDegreesToRadians(qreal(m_hue));
        const QPointF ring(center.x()+radius*qCos(angle),
                           center.y()-radius*qSin(angle));
        p.setPen(QPen(Qt::white,2*scale()));
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(ring,4.5*scale(),4.5*scale());
        p.setPen(QPen(Qt::black,scale()));
        p.drawEllipse(ring,5.5*scale(),5.5*scale());

        const QRectF square=squareRect();
        if(square.isEmpty())return;
        QLinearGradient horizontal(square.topLeft(),square.topRight());
        horizontal.setColorAt(0,Qt::white);
        horizontal.setColorAt(1,QColor::fromHsvF(m_hue/360.0,1,1));
        QLinearGradient vertical(square.topLeft(),square.bottomLeft());
        vertical.setColorAt(0,Qt::transparent);
        vertical.setColorAt(1,Qt::black);
        p.setPen(Qt::NoPen);
        p.setBrush(horizontal);
        p.drawRoundedRect(square,3*scale(),3*scale());
        p.setBrush(vertical);
        p.drawRoundedRect(square,3*scale(),3*scale());
        p.setPen(QPen(QColor(24,25,29,190),scale()));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(square,3*scale(),3*scale());
        const QPointF mark(square.left()+m_sat*square.width(),
                           square.top()+(1.0-m_val)*square.height());
        p.setPen(QPen(Qt::black,3*scale()));
        p.drawEllipse(mark,5*scale(),5*scale());
        p.setPen(QPen(Qt::white,1.5*scale()));
        p.drawEllipse(mark,6*scale(),6*scale());
    }
    void mousePressEvent(QMouseEvent *event) override
    {
        if(event->button()!=Qt::LeftButton)return;
        if(duplicate(event))return;
        if(!beginPosition(event->localPos())){event->ignore();return;}
        setCursor(Qt::CrossCursor);
        applyPosition(event->localPos(),false);
        event->accept();
    }
    void mouseMoveEvent(QMouseEvent *event) override
    {
        if(duplicate(event) || m_dragMode==None || !(event->buttons()&Qt::LeftButton))return;
        applyPosition(event->localPos(),false);
        event->accept();
    }
    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if(duplicate(event) || m_dragMode==None)return;
        unsetCursor();
        applyPosition(event->localPos(),true);
        event->accept();
    }
private:
    enum DragMode {None,Hue,SV};
    bool duplicate(QMouseEvent *event) {
        if(m_native.isValid() && m_native.elapsed()<400 && event->source()!=Qt::MouseEventNotSynthesized){event->accept();return true;}
        return false;
    }
    bool beginPosition(const QPointF &point) {
        const QPointF delta=point-wheelCenter();const qreal dist=qSqrt(delta.x()*delta.x()+delta.y()*delta.y());
        const qreal radius=wheelRadius();
        if(squareRect().contains(point))m_dragMode=SV;
        else if(radius>0 && dist>=radius-qMax(8.0,10*scale()) && dist<=radius+qMax(6.0,12*scale()))m_dragMode=Hue;
        else m_dragMode=None;
        return m_dragMode!=None;
    }
    QPointF wheelCenter() const {return QRectF(rect()).center();}
    qreal scale() const {return qMin(width(),height())/170.0;}
    qreal wheelRadius() const {return qMin(width(),height())/2.0-(m_rimInset-4)*scale();}
    QRectF squareRect() const
    {
        const qreal size=qMax(0.0,(wheelRadius()-8.0*scale())*qSqrt(2.0));
        const QPointF center=wheelCenter();
        return QRectF(center.x()-size/2,center.y()-size/2,size,size);
    }
    void applyPosition(const QPointF &point,bool final)
    {
        if(m_dragMode==Hue) {
            const QPointF d=point-wheelCenter();
            const qreal angle=qRadiansToDegrees(qAtan2(-d.y(),d.x()));
            m_hue=std::fmod(angle+360.0,360.0);
        } else if(m_dragMode==SV) {
            const QRectF square=squareRect();
            if(square.isEmpty())return;
            const qreal x=qBound(0.0,(point.x()-square.left())/
                                      square.width(),1.0);
            const qreal y=qBound(0.0,(point.y()-square.top())/
                                      square.height(),1.0);
            m_sat=x;
            m_val=1-y;
        }
        if(final)m_dragMode=None;
        update();
        if(onChosen)onChosen(QColor::fromHsvF(m_hue/360.0,m_sat,m_val),final);
    }
    qreal m_hue=0,m_sat=1,m_val=1;
    QElapsedTimer m_native;
    DragMode m_dragMode=None;
    int m_rimInset;
};

