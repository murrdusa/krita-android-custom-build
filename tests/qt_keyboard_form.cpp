/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <QApplication>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLineEdit>
#include <QScrollArea>
#include <QTest>
#include "mobile_core/transient_panel.h"
static void check(bool ok,const char *why){if(!ok)qFatal("Keyboard form: %s",why);}
int main(int argc,char **argv){
    QApplication app(argc,argv);QWidget host;host.resize(696,810);host.show();
    QPointer<MobileTransientPanel> panel=new MobileTransientPanel(&host);
    auto *layout=new QVBoxLayout(panel);
    layout->addWidget(new QLabel("Create canvas",panel));
    auto *name=new QLineEdit("Untitled",panel);layout->addWidget(name);
    auto *scroll=new QScrollArea(panel);scroll->setWidgetResizable(true);scroll->setMinimumSize(0,0);
    auto *body=new QWidget;auto *fields=new QFormLayout(body);
    for(int i=0;i<12;++i)fields->addRow("Canvas option",new QLineEdit("2048"));
    scroll->setWidget(body);layout->addWidget(scroll,1);
    auto *actions=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel,panel);
    layout->addWidget(actions);
    QRect keyboard;
    panel->fitGeometry=[&](const QRect &requested){return MobileMenuContent::fitAboveKeyboard(requested,host.rect(),keyboard);};
    panel->anchorTo(nullptr,{525,600});panel->present();QTest::qWait(30);
    const QRect original=panel->geometry();
    for(const QSize size:{QSize(696,810),QSize(360,800),QSize(280,640),QSize(928,600),QSize(696,810)}){
        host.resize(size);keyboard=QRect(0,size.height()*55/100,size.width(),size.height()*45/100);
        panel->reposition();QTest::qWait(40);
        check(panel && host.rect().contains(panel->geometry()),"form escaped resized host");
        check(panel->geometry().bottom()<keyboard.top(),"form overlaps docked keyboard");
        check(panel->rect().contains(actions->geometry()) && actions->geometry().height()>=30,"actions clipped or collapsed");
        check(panel->rect().contains(name->geometry()),"name field is inaccessible");
        check(scroll->height()<body->height(),"form stopped scrolling instead of preserving fixed actions");
    }
    keyboard={};panel->reposition();QTest::qWait(30);
    check(panel->geometry()==original,"keyboard dismissal did not restore form geometry");
    const QRect requested(20,60,300,400),bounds(0,0,360,800);
    for(const auto &floating:{QRect(50,180,240,180),QRect(400,600,360,200),QRect()})
        check(MobileMenuContent::fitAboveKeyboard(requested,bounds,floating)==requested,"floating/unrelated keyboard collapsed form");
    delete panel.data();
    qInfo("PASS: keyboard-visible canvas forms keep name/actions accessible across phone, fold and narrow split-window sizes; dismissal restores geometry");
}
