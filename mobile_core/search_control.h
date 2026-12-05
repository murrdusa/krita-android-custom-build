/* SPDX-License-Identifier: GPL-2.0-or-later */
#pragma once
#include <QLineEdit>
#include <QToolButton>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPixmap>
#include <QIcon>
#include <QInputMethod>
#include <QGuiApplication>
namespace MobileSearchControl {
inline QIcon icon(const QString &name) {
    QPixmap pixmap(32,32);pixmap.fill(Qt::transparent);
    QPainter p(&pixmap);p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(QColor("#c6cedd"),2.2,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
    if(name==QStringLiteral("search")){p.drawEllipse(QRectF(5,5,15,15));p.drawLine(QPointF(18,18),QPointF(27,27));}
    else if(name==QStringLiteral("grid")){for(int y:{5,18})for(int x:{5,18})p.drawRoundedRect(QRectF(x,y,9,9),1.5,1.5);}
    else if(name==QStringLiteral("list")){for(int y:{7,16,25})p.drawLine(5,y,27,y);}
    else if(name==QStringLiteral("pen")){p.drawLine(7,25,24,8);p.drawLine(10,28,27,11);p.drawLine(7,25,6,29);p.drawLine(6,29,10,28);p.drawLine(22,10,25,13);}
    else if(name==QStringLiteral("buttons")){p.drawRoundedRect(QRectF(9,3,14,26),3,3);p.drawLine(13,10,19,10);p.drawLine(16,7,16,13);p.drawLine(13,22,19,22);}
    else if(name==QStringLiteral("sliders")){for(int x:{7,16,25})p.drawLine(x,4,x,28);for(auto point:{QPoint(7,11),QPoint(16,21),QPoint(25,12)}){p.setBrush(QColor("#30323b"));p.drawEllipse(point,3,3);}}
    else if(name==QStringLiteral("keyboard")){p.drawRoundedRect(QRectF(3,7,26,19),2,2);for(int y:{12,17})for(int x:{8,13,18,23})p.drawPoint(x,y);p.drawLine(10,22,22,22);}
    else if(name==QStringLiteral("color")){p.drawEllipse(QRectF(4,4,24,24));p.drawEllipse(QRectF(10,10,12,12));p.drawLine(16,4,16,10);p.drawLine(22,16,28,16);}
    else {p.setPen(Qt::NoPen);p.setBrush(QColor("#c6cedd"));for(int y:{7,16,25})p.drawEllipse(QPointF(16,y),2,2);}
    return QIcon(pixmap);
}
inline QToolButton *button(QWidget *parent,const QString &glyph,const QString &label) {
    auto *button=new QToolButton(parent);button->setIcon(icon(glyph));button->setIconSize(QSize(23,23));
    button->setAccessibleName(label);button->setToolTip(label);button->setFixedSize(40,40);return button;
}
inline QToolButton *toggle(QWidget *parent,QLineEdit *field) {
    auto *control=button(parent,QStringLiteral("search"),QObject::tr("Search"));
    control->setObjectName(QStringLiteral("mobileSearchToggle"));control->setCheckable(true);field->hide();
    QObject::connect(control,&QToolButton::toggled,field,[field](bool shown) {
        field->setVisible(shown);
        if(shown)field->setFocus(Qt::OtherFocusReason);
        else {field->clear();field->clearFocus();QGuiApplication::inputMethod()->hide();}
    });return control;
}
inline QWidget *header(QWidget *parent,QLineEdit *field,const QString &title) {
    auto *header=new QWidget(parent);auto *row=new QHBoxLayout(header);row->setContentsMargins(0,0,0,0);row->setSpacing(4);
    auto *label=new QLabel(title,header);label->setWordWrap(true);row->addWidget(label,1);row->addWidget(toggle(header,field));return header;
}
}
