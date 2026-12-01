/* SPDX-License-Identifier: GPL-2.0-or-later */
#pragma once
#include <QWidget>
#include <QColor>
#include <QPainter>
#include <QMouseEvent>
#include <QConicalGradient>
#include <QtMath>
#include <functional>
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
        setAttribute(Qt::WA_AcceptTouchEvents,false);
    }

    std::function<void(const QColor&,bool)> onChosen;

    void showColor(const QColor &color)
    {
        if(!color.isValid() || m_dragMode!=None)return;
        int hue=0,sat=0,value=0,alpha=0;
        color.getHsv(&hue,&sat,&value,&alpha);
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
            if(onChosen)onChosen(QColor::fromHsv(m_hue,m_sat,m_val),true);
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
        horizontal.setColorAt(1,QColor::fromHsv(m_hue,255,255));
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
        const QPointF mark(square.left()+m_sat/255.0*square.width(),
                           square.top()+(1.0-m_val/255.0)*square.height());
        p.setPen(QPen(Qt::black,3*scale()));
        p.drawEllipse(mark,5*scale(),5*scale());
        p.setPen(QPen(Qt::white,1.5*scale()));
        p.drawEllipse(mark,6*scale(),6*scale());
    }
    void mousePressEvent(QMouseEvent *event) override
    {
        if(event->button()!=Qt::LeftButton)return;
        const QPointF delta=event->pos()-wheelCenter();
        const qreal dist=qSqrt(delta.x()*delta.x()+delta.y()*delta.y());
        const qreal radius=wheelRadius();
        if(squareRect().contains(event->pos()))m_dragMode=SV;
        else if(radius>0 && dist>=radius-qMax(8.0,10*scale()) && dist<=radius+qMax(6.0,12*scale()))m_dragMode=Hue;
        else {event->ignore();return;}
        setCursor(Qt::CrossCursor);
        applyPosition(event->pos(),false);
        event->accept();
    }
    void mouseMoveEvent(QMouseEvent *event) override
    {
        if(m_dragMode==None || !(event->buttons()&Qt::LeftButton))return;
        applyPosition(event->pos(),false);
        event->accept();
    }
    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if(m_dragMode==None)return;
        applyPosition(event->pos(),true);
        m_dragMode=None;
        unsetCursor();
        event->accept();
    }
private:
    enum DragMode {None,Hue,SV};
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
            m_hue=(qRound(angle)+360)%360;
        } else if(m_dragMode==SV) {
            const QRectF square=squareRect();
            if(square.isEmpty())return;
            const qreal x=qBound(0.0,(point.x()-square.left())/
                                      square.width(),1.0);
            const qreal y=qBound(0.0,(point.y()-square.top())/
                                      square.height(),1.0);
            m_sat=qRound(255*x);
            m_val=qRound(255*(1-y));
        }
        update();
        if(onChosen)onChosen(QColor::fromHsv(m_hue,m_sat,m_val),final);
    }
    int m_hue=0,m_sat=255,m_val=255;
    DragMode m_dragMode=None;
    int m_rimInset;
};

