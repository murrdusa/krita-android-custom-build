/* SPDX-License-Identifier: GPL-2.0-or-later */
#pragma once
#include <QWidget>
#include <QPainter>
#include <QMouseEvent>
#include <QTouchEvent>
#include <QTabletEvent>
#include <QElapsedTimer>
#include <QPointer>
#include <functional>
#include <cmath>
class MobileInlineBrushSlider final : public QWidget {
public:
    MobileInlineBrushSlider(const QString &role,Qt::Orientation orientation,QWidget *parent):QWidget(parent),m_role(role),m_orientation(orientation) {
        m_label=role==QStringLiteral("size")?tr("Size"):tr("Opacity");
        m_unit=role==QStringLiteral("size")?QStringLiteral("px"):QStringLiteral("%");m_cubic=role==QStringLiteral("size");
        setObjectName(role==QStringLiteral("size")?QStringLiteral("_mobileInlineSize"):QStringLiteral("_mobileInlineOpacity"));
        setAccessibleName(role==QStringLiteral("size")?tr("Brush size"):tr("Brush opacity"));
        setToolTip(accessibleName());setFocusPolicy(Qt::NoFocus);
        setAttribute(Qt::WA_AcceptTouchEvents);setAttribute(Qt::WA_NoMousePropagation);
    }
    std::function<void(qreal,bool)> onValueChanged;
    std::function<void()> beforeAdjustment;
    void setRange(qreal low,qreal high) {m_min=low;m_max=qMax(low+0.001,high);setValue(m_value);}
    void setValue(qreal value) {if(m_active)return;m_value=qBound(m_min,value,m_max);update();}
    void setPresentation(const QString &label,const QString &unit,bool cubic) {
        m_label=label;m_unit=unit;m_cubic=cubic;setAccessibleName(label);setToolTip(label);update();
    }
    void configureParameter(const QString &label,const QString &unit,qreal low,qreal high,qreal value,bool cubic,bool enabled,QObject *target=nullptr) {
        // A changed target must not receive movement or release events
        // from a gesture that began with the previous parameter.
        if(m_active) {
            if(enabled && m_target==target && label==m_label && unit==m_unit && cubic==m_cubic &&
               qFuzzyCompare(low+1,m_min+1) && qFuzzyCompare(qMax(low+0.001,high)+1,m_max+1))return;
            m_active=false;
        }
        m_target=target;
        setPresentation(label,unit,cubic);
        setEnabled(enabled);
        setRange(low,high);
        setValue(value);
    }
    qreal value() const{return m_value;}
    qreal displayFraction() const {
        if(adaptive())return m_active?m_dragFraction:.5;
        return std::pow(qBound(qreal(0),(m_value-m_min)/(m_max-m_min),qreal(1)),m_cubic?1.0/3.0:1.0);
    }
    bool adjusting() const{return m_active;}
    void setOrientation(Qt::Orientation orientation) {m_orientation=orientation;update();}
protected:
    void paintEvent(QPaintEvent *) override {
        QPainter painter(this);painter.setRenderHint(QPainter::Antialiasing);
        if(m_orientation==Qt::Vertical){painter.translate(0,height());painter.rotate(-90);}
        const QRectF box(0,0,m_orientation==Qt::Vertical?height():width(),m_orientation==Qt::Vertical?width():height());
        painter.setPen(QPen(m_active?QColor("#a8e1fa"):QColor("#9299a5"),1));
        painter.setBrush(QColor(35,44,54,200));painter.drawRoundedRect(box.adjusted(.5,.5,-.5,-.5),3,3);
        const qreal fraction=displayFraction();
        painter.setPen(Qt::NoPen);painter.setBrush(QColor(92,158,192,110));
        painter.drawRoundedRect(QRectF(2,2,qMax(qreal(0),(box.width()-4)*fraction),box.height()-4),2,2);
        QFont font=painter.font();font.setPixelSize(11);painter.setFont(font);painter.setPen(Qt::white);
        const bool percent=m_unit==QStringLiteral("percent") || (m_unit==QStringLiteral("%") && m_max<=1.0);
        const qreal displayed=percent?m_value*100:m_value;
        const QString number=isEnabled()?QStringLiteral("%1%2").arg(displayed,0,'f',m_unit==QStringLiteral("px") && displayed<10?1:0).arg(m_unit==QStringLiteral("percent")?QStringLiteral("%"):m_unit):QString(QChar(0x2014));
        const QString text=box.width()<100?number:QStringLiteral("%1 %2").arg(m_label,number);
        painter.drawText(box.adjusted(3,0,-3,0),Qt::AlignCenter,painter.fontMetrics().elidedText(text,Qt::ElideRight,qMax(0,int(box.width())-6)));
    }
    bool event(QEvent *event) override {
        const auto type=event->type();
        if(type==QEvent::TouchBegin || type==QEvent::TouchUpdate || type==QEvent::TouchEnd || type==QEvent::TouchCancel) {
            m_native.restart();auto *touch=static_cast<QTouchEvent*>(event);const auto points=touch->touchPoints();
            if(type==QEvent::TouchCancel || points.size()>1) {cancel();event->accept();return true;}
            if(!points.isEmpty()) {
                if(type==QEvent::TouchBegin)begin(points.first().pos());
                adjust(points.first().pos(),type==QEvent::TouchEnd);
            } else if(type==QEvent::TouchEnd)m_active=false;
            event->accept();return true;
        }
        if(type==QEvent::TabletPress || type==QEvent::TabletMove || type==QEvent::TabletRelease) {
            m_native.restart();auto *tablet=static_cast<QTabletEvent*>(event);
            if(type==QEvent::TabletPress)begin(tablet->posF());
            if(m_active)adjust(tablet->posF(),type==QEvent::TabletRelease);
            event->accept();return true;
        }
        if(type==QEvent::Hide)m_active=false;
        return QWidget::event(event);
    }
    void mousePressEvent(QMouseEvent *event) override {if(duplicate(event))return;if(event->button()==Qt::LeftButton){begin(event->localPos());adjust(event->localPos(),false);event->accept();}}
    void mouseMoveEvent(QMouseEvent *event) override {if(duplicate(event))return;if(m_active && event->buttons()&Qt::LeftButton){adjust(event->localPos(),false);event->accept();}}
    void mouseReleaseEvent(QMouseEvent *event) override {if(duplicate(event))return;if(m_active && event->button()==Qt::LeftButton){adjust(event->localPos(),true);event->accept();}}
private:
    bool duplicate(QMouseEvent *event) {if(m_native.isValid() && m_native.elapsed()<400 && event->source()!=Qt::MouseEventNotSynthesized){event->accept();return true;}return false;}
    bool adaptive() const{return m_role==QStringLiteral("size") && m_cubic && m_unit==QStringLiteral("px");}
    qreal fractionAt(const QPointF &point) const {
        const qreal length=qMax(1,(m_orientation==Qt::Vertical?height():width())-12);
        const qreal position=m_orientation==Qt::Vertical?height()-point.y()-6:point.x()-6;
        return qBound(qreal(0),position/length,qreal(1));
    }
    void begin(const QPointF &point){if(!isEnabled())return;m_initial=m_value;m_startFraction=fractionAt(point);m_dragFraction=.5;m_active=true;}
    bool refreshAdjustment(){
        if(!m_active)return false;
        const QPointer<MobileInlineBrushSlider> self(this);
        const auto refresh=beforeAdjustment;
        if(refresh)refresh();
        return self && self->m_active && self->isEnabled();
    }
    void cancel(){if(!refreshAdjustment())return;m_value=m_initial;m_active=false;update();const auto changed=onValueChanged;if(changed)changed(m_value,true);}
    void adjust(const QPointF &point,bool final) {
        if(!refreshAdjustment())return;
        const qreal fraction=fractionAt(point);
        if(adaptive()) {
            const qreal movement=fraction-m_startFraction;
            const qreal side=movement>=0?1-m_startFraction:m_startFraction;
            const qreal delta=qBound(qreal(-1),side>0?movement/side:0,qreal(1));
            m_dragFraction=.5+.5*delta;
            // The middle stays proportional to the size at gesture start.
            // Accelerate near either end so the entire native range remains
            // reachable in one stroke, including from very small brushes.
            const qreal near=qBound(m_min,m_initial*std::exp2(delta),m_max);
            const qreal edge=std::pow(qAbs(delta),8);
            m_value=qBound(m_min,near*(1-edge)+(delta<0?m_min:m_max)*edge,m_max);
        } else m_value=m_min+(m_max-m_min)*std::pow(fraction,m_cubic?3.0:1.0);
        if(final)m_active=false;update();const auto changed=onValueChanged;if(changed)changed(m_value,final);
    }
    QPointer<QObject> m_target;
    QString m_role,m_label,m_unit;
    bool m_cubic=false;
    Qt::Orientation m_orientation;
    qreal m_min=0,m_max=1,m_value=0,m_initial=0;
    qreal m_startFraction=.5,m_dragFraction=.5;
    bool m_active=false;
    QElapsedTimer m_native;
};
