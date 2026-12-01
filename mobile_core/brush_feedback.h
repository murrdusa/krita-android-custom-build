/* SPDX-License-Identifier: GPL-2.0-or-later */
#pragma once
#include <QWidget>
#include <QPainter>
#include <QPolygonF>
#include <QPainterPath>
#include <QTimer>
#include <QTransform>
namespace MobileBrushFeedback {
inline void faintOutline(QPainter &painter,const QPolygonF &outline) {
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setCompositionMode(QPainter::CompositionMode_SourceOver);
    painter.setBrush(Qt::NoBrush);
    QPen pen(QColor(0,0,0,45),2);pen.setCosmetic(true);
    painter.setPen(pen);painter.drawPolyline(outline);
    pen.setColor(QColor(255,255,255,65));pen.setWidth(1);
    painter.setPen(pen);painter.drawPolyline(outline);
    painter.restore();
}
class SizePreview final : public QWidget {
public:
    explicit SizePreview(QWidget *canvas):QWidget(canvas) {
        setObjectName(QStringLiteral("_mobileBrushSizePreview"));
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setAttribute(Qt::WA_NoSystemBackground);
        setFocusPolicy(Qt::NoFocus);
        m_hide.setSingleShot(true);
        connect(&m_hide,&QTimer::timeout,this,&QWidget::hide);
        hide();
    }
    void preview(qreal pixels,const QTransform &imageToWidget) {
        m_opacityOnly=false;
        m_pixels=pixels;
        const QRectF imageCircle(-pixels/2,-pixels/2,pixels,pixels);
        QPainterPath circle;circle.addEllipse(imageCircle);
        m_outline=imageToWidget.map(circle);
        const QPointF center=m_outline.boundingRect().center();
        QTransform recenter;recenter.translate(-center.x(),-center.y());
        m_outline=recenter.map(m_outline);
        setGeometry(parentWidget()->rect());
        show();raise();update();m_hide.start(700);
    }
    void previewOpacity(qreal opacity) {
        m_opacityOnly=true;m_opacity=qBound(qreal(0),opacity,qreal(1));
        setGeometry(parentWidget()->rect());show();raise();update();m_hide.start(700);
    }
protected:
    void paintEvent(QPaintEvent *) override {
        QPainter painter(this);painter.setRenderHint(QPainter::Antialiasing);
        painter.translate(rect().center());
        if(m_opacityOnly) {
            painter.setBrush(QColor(30,30,33,225));painter.setPen(QPen(QColor("#9299a5"),1));
            painter.drawRoundedRect(QRectF(-78,-34,156,68),7,7);
            painter.setPen(Qt::white);painter.drawText(QRectF(-76,-30,152,32),Qt::AlignCenter,tr("Opacity %1%").arg(qRound(m_opacity*100)));
            painter.setPen(Qt::NoPen);painter.setBrush(QColor("#515966"));painter.drawRoundedRect(QRectF(-64,10,128,8),4,4);
            painter.setBrush(QColor("#a9d7ee"));painter.drawRoundedRect(QRectF(-64,10,128*m_opacity,8),4,4);return;
        }
        painter.setBrush(Qt::NoBrush);
        QPen pen(QColor(0,0,0,170),3);pen.setCosmetic(true);
        painter.setPen(pen);painter.drawPath(m_outline);
        pen.setColor(QColor(255,255,255,220));pen.setWidth(1);
        painter.setPen(pen);painter.drawPath(m_outline);
        // Remain legible even when a very large outline extends off screen.
        const QString label=tr("%1 px").arg(m_pixels,0,'f',m_pixels<10?1:0);
        const int width=painter.fontMetrics().horizontalAdvance(label)+16;
        const qreal below=qMin(m_outline.boundingRect().bottom()+12,qreal(height()/2-38));
        const QRectF caption(-width/2,below,width,26);
        painter.setPen(Qt::NoPen);painter.setBrush(QColor(30,30,33,210));
        painter.drawRoundedRect(caption,6,6);
        painter.setPen(Qt::white);painter.drawText(caption,Qt::AlignCenter,label);
    }
private:
    qreal m_pixels=1,m_opacity=1;
    bool m_opacityOnly=false;
    QPainterPath m_outline;
    QTimer m_hide;
};
}
