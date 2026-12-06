/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <QApplication>
#include <QPushButton>
#include <QTest>
#include "mobile_core/transient_panel.h"
class Canvas final:public QWidget {
public:using QWidget::QWidget;int presses=0,moves=0,releases=0;
protected:
 void mousePressEvent(QMouseEvent *e)override{++presses;e->accept();}
 void mouseMoveEvent(QMouseEvent *e)override{++moves;e->accept();}
 void mouseReleaseEvent(QMouseEvent *e)override{++releases;e->accept();}
};
static void check(bool ok,const char *why){if(!ok)qFatal("Canvas dismissal: %s",why);}
int main(int argc,char **argv) {
 QApplication app(argc,argv);QWidget host;host.resize(640,640);
 Canvas canvas(&host);canvas.setGeometry(0,0,640,640);canvas.setProperty("_mobileCanvasInputSurface",true);canvas.show();
 QPushButton opener("Color",&host),tool("Paint",&host);opener.setGeometry(0,0,80,40);tool.setGeometry(90,0,80,40);opener.show();tool.show();
 host.show();QTest::qWait(30);
 const auto open=[&](){auto *p=new MobileTransientPanel(&host);p->setOpener(&opener);p->setGeometry(10,50,180,200);p->show();return QPointer<MobileTransientPanel>(p);};
 auto panel=open();QTest::mousePress(&canvas,Qt::LeftButton,{},QPoint(400,400));
 check(!panel || !panel->isVisible(),"outside tap did not close menu");
 QCoreApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);
 QTest::mouseMove(&canvas,QPoint(430,430));QTest::mouseRelease(&canvas,Qt::LeftButton,{},QPoint(430,430));
 check(canvas.presses==0&&canvas.moves==0&&canvas.releases==0,"dismiss gesture reached canvas after panel deletion");
 QTest::mouseClick(&canvas,Qt::LeftButton,{},QPoint(400,400));check(canvas.presses==1&&canvas.releases==1,"next real stroke was blocked");
 panel=open();int clicks=0;QObject::connect(&tool,&QPushButton::clicked,[&](){++clicks;});QTest::mouseClick(&tool,Qt::LeftButton);
 check(clicks==1&&(!panel || !panel->isVisible()),"switching tools needed a second tap");
 panel=open();const QPoint local(420,420),global=host.mapToGlobal(local);
 QMouseEvent press(QEvent::MouseButtonPress,local,global,Qt::LeftButton,Qt::LeftButton,Qt::NoModifier);
 QApplication::sendEvent(host.windowHandle(),&press);check(!panel || !panel->isVisible(),"native QWindow press did not dismiss before widget routing");
 QMouseEvent release(QEvent::MouseButtonRelease,local,global,Qt::LeftButton,Qt::NoButton,Qt::NoModifier);QApplication::sendEvent(host.windowHandle(),&release);
 check(canvas.presses==1,"native dismissal started a stroke");
 panel=open();QTouchDevice device;device.setType(QTouchDevice::TouchScreen);
 const auto touch=[&](QEvent::Type type){QTouchEvent::TouchPoint point(0);const auto state=type==QEvent::TouchBegin?Qt::TouchPointPressed:Qt::TouchPointReleased;point.setState(state);point.setPos(local);point.setScreenPos(global);QTouchEvent event(type,&device,Qt::NoModifier,state,{point});QApplication::sendEvent(&canvas,&event);};
 touch(QEvent::TouchBegin);QCoreApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);touch(QEvent::TouchEnd);
 QMouseEvent synthetic(QEvent::MouseButtonPress,local,local,global,Qt::LeftButton,Qt::LeftButton,Qt::NoModifier,Qt::MouseEventSynthesizedBySystem);QApplication::sendEvent(&canvas,&synthetic);
 check(canvas.presses==1,"touch dismissal leaked a synthesized brush press");
 panel=open();QTest::mousePress(&canvas,Qt::LeftButton,{},QPoint(400,400));
 check(!panel || !panel->isVisible(),"interrupted dismissal did not close menu");
 QCoreApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);
 // Deliberately omit the dismissal release and deliver a new press.
 QMouseEvent nextPress(QEvent::MouseButtonPress,local,global,Qt::LeftButton,Qt::LeftButton,Qt::NoModifier);
 QApplication::sendEvent(&canvas,&nextPress);
 QMouseEvent nextRelease(QEvent::MouseButtonRelease,local,global,Qt::LeftButton,Qt::NoButton,Qt::NoModifier);
 QApplication::sendEvent(&canvas,&nextRelease);
 check(canvas.presses==2 && canvas.releases==2,"lost dismissal release blocked the next stroke");
 qInfo("PASS: canvas dismissal consumes full mouse/touch/native transactions, survives panel deletion, permits tools and next strokes");
}
