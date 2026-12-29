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
    QRect visible;
    panel->fitGeometry=[&](const QRect &requested){return MobileMenuContent::fitInVisibleArea(requested,host.rect(),visible);};
    panel->anchorTo(nullptr,{525,600});panel->present();QTest::qWait(30);
    const QRect original=panel->geometry();
    const QRect scaled=MobileMenuContent::logicalWindowRect({0,0,1856,1210},qreal(8)/3);
    check(scaled.height()==454 && scaled.width()==696,"Fold density conversion left content frame in physical pixels");
    const QRect offset=MobileMenuContent::logicalWindowRect({0,600,720,1000},2,{0,50});
    check(offset.top()==250 && offset.width()==360,"nested form host offset was ignored");
    const QRect freeform=MobileMenuContent::logicalWindowRect({0,0,900,926},qreal(8)/3);
    check(freeform.left()==0 && freeform.height()==348,"Android content frame was not window-relative");
    check(MobileMenuContent::fitInVisibleArea({8,8,322,590},{0,0,338,606},freeform).bottom()<348,"freeform IME covered actions");
    visible=scaled;panel->reposition();QTest::qWait(30);
    check(panel->geometry().bottom()<scaled.height() && panel->rect().contains(actions->geometry()),"real Fold keyboard scale covered actions");
    for(const QSize size:{QSize(696,810),QSize(360,800),QSize(280,640),QSize(928,600),QSize(696,810)}){
        host.resize(size);visible=QRect(0,0,size.width(),size.height()*55/100);
        panel->reposition();QTest::qWait(40);
        check(panel && host.rect().contains(panel->geometry()),"form escaped resized host");
        check(visible.contains(panel->geometry()),"form overlaps docked keyboard");
        check(panel->rect().contains(actions->geometry()) && actions->geometry().height()>=30,"actions clipped or collapsed");
        check(panel->rect().contains(name->geometry()),"name field is inaccessible");
        check(scroll->height()<body->height(),"form stopped scrolling instead of preserving fixed actions");
    }
    visible={};panel->reposition();QTest::qWait(30);
    check(panel->geometry()==original,"keyboard dismissal did not restore form geometry");
    const QRect requested(20,60,300,400),bounds(0,0,360,800);
    for(const auto &unobscured:{bounds,QRect(0,0,928,1080),QRect()})
        check(MobileMenuContent::fitInVisibleArea(requested,bounds,unobscured)==requested,"unobscured form moved unnecessarily");
    delete panel.data();
    qInfo("PASS: keyboard-visible canvas forms keep name/actions accessible across phone, fold and narrow split-window sizes; dismissal restores geometry");
}
