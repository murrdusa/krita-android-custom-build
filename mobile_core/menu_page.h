/* SPDX-License-Identifier: GPL-2.0-or-later */
#pragma once
#include <QDialog>
#include <QEventLoop>
#include <QLabel>
#include <QScrollArea>
#include <QPushButton>
#include <QVBoxLayout>
#include <QScopeGuard>
#include "transient_panel.h"
namespace MobileMenuPage {
struct Context {
    QPointer<QWidget> host,anchor;
    std::function<void()> back;
    QPointer<MobileTransientPanel> parentPage;
};
inline Context &pending() {static Context value;return value;}
inline Context &active() {static Context value;return value;}
inline Context take() {auto value=pending();pending()={};return value;}
inline Context nested() {
    auto value=active();
    if(value.parentPage) {
        const auto parent=value.parentPage;
        value.back=[parent]() {if(parent)parent->present();};
    }
    return value;
}
inline void addBack(MobileTransientPanel *panel,QVBoxLayout *layout,const Context &context) {
    if(!context.back)return;
    auto *back=new QPushButton(QObject::tr("‹ Back"),panel);
    back->setMinimumHeight(40);layout->insertWidget(0,back);
    QObject::connect(back,&QPushButton::clicked,panel,[panel,context]() {
        panel->close();if(context.host)QTimer::singleShot(0,context.host,context.back);
    });
}
inline int exec(QDialog &dialog,Context context,QSize preferred=QSize(320,480)) {
    if(!context.host)return dialog.exec();
    const auto previous=active();
    const auto reset=qScopeGuard([previous]() {active()=previous;});
    const QPointer<MobileTransientPanel> parent=context.parentPage;
    if(parent)parent->hide();
    QPointer<MobileTransientPanel> panel=new MobileTransientPanel(context.host);
    panel->setObjectName(QStringLiteral("mobileSettingsPage"));
    panel->setAccessibleName(dialog.windowTitle());
    auto *outer=new QVBoxLayout(panel);outer->setContentsMargins(5,5,5,5);
    auto *back=new QPushButton(QObject::tr("‹ Back"),panel);back->setMinimumHeight(40);
    outer->addWidget(back);
    QPointer<QWidget> body=new QWidget(panel);
    body->setStyleSheet(dialog.styleSheet());
    // QWidget::setLayout transfers both the layout and its child widgets.
    body->setLayout(dialog.layout());outer->addWidget(body,1);
    outer->setSizeConstraint(QLayout::SetNoConstraint);
    for(auto *label:body->findChildren<QLabel*>()) {
        label->setWordWrap(true);label->setMinimumWidth(0);
        label->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    }
    for(auto *area:body->findChildren<QScrollArea*>())if(area->widgetResizable() && area->widget()) {
        area->widget()->setMinimumWidth(0);
        area->widget()->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    }
    active()={context.host,context.anchor,context.back,panel};
    panel->anchorTo(context.anchor,preferred,true);
    QEventLoop loop;
    int result=QDialog::Rejected;bool returnToParent=false;
    QObject::connect(&dialog,&QDialog::finished,&loop,[&](int code) {result=code;returnToParent=true;loop.quit();});
    QObject::connect(panel,&QObject::destroyed,&loop,&QEventLoop::quit);
    QObject::connect(back,&QPushButton::clicked,&dialog,&QDialog::accept);
    panel->present();loop.exec();
    // Keep controls alive until the existing builder has applied its values.
    if(body && body->layout())dialog.setLayout(body->layout());
    if(panel)delete panel.data();
    if(parent && !returnToParent)parent->close();
    if(returnToParent && context.host && context.back)
        QTimer::singleShot(0,context.host,context.back);
    return result;
}
}
