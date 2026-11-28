/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <QApplication>
#include "mobile_core/layout_snap.h"
#include "mobile_core/canvas_layout_editor.h"
static void require(bool ok,const char *why){if(!ok)qFatal("Layout snap regression: %s",why);}
int main(int argc,char **argv)
{
    QApplication app(argc,argv);
    const QRect bounds(2,2,496,696),neighbor(200,100,100,80);
    MobileLayoutSnap::Lock x,y;
    const auto dock=MobileLayoutSnap::moved(QRect(146,108,50,50),bounds,{neighbor},x,y);
    require(dock.right()+1+2==neighbor.left() && dock.top()==neighbor.top(),"panels did not dock with a consistent 2 px gap");
    const auto held=MobileLayoutSnap::moved(QRect(154,112,50,50),bounds,{neighbor},x,y);
    require(held==dock,"small pointer jitter broke a snap");
    const auto released=MobileLayoutSnap::moved(QRect(171,126,50,50),bounds,{neighbor},x,y);
    require(released!=dock && !x.active,"snap did not release after deliberate movement");
    x={};y={};
    const auto edge=MobileLayoutSnap::moved(QRect(8,300,50,50),bounds,{},x,y);
    require(edge.left()==bounds.left(),"screen edge did not snap");
    MobileLayoutSnap::Lock point;
    require(MobileLayoutSnap::point(112,{100,200},point)==-12 && point.active,"resize edge did not capture");
    require(MobileLayoutSnap::point(120,{100,200},point)==-20 && point.active,"resize edge did not stay latched");
    require(MobileLayoutSnap::point(123,{100,200},point)==0 && !point.active,"resize snap failed to release");
    x={};y={};
    const auto oversized=MobileLayoutSnap::moved(QRect(-20,-10,2000,1600),bounds,{},x,y);
    require(bounds.contains(oversized),"oversized control escaped the canvas");
    QWidget canvas;canvas.resize(500,700);canvas.show();
    QWidget moving(&canvas),fixed(&canvas);moving.setGeometry(80,110,50,50);fixed.setGeometry(neighbor);moving.show();fixed.show();
    QRect saved;
    auto *editor=new MobileCanvasLayoutEditor(&canvas,{
        {&moving,QSize(20,20),false,[&](const QRect &rect,bool){saved=rect;moving.setGeometry(rect);}},
        {&fixed,QSize(20,20),false,{}}},[](){});
    const QPoint start=moving.geometry().center(),end=start+QPoint(66,0);
    for(auto type:{QEvent::MouseButtonPress,QEvent::MouseMove,QEvent::MouseButtonRelease}) {
        const auto pos=type==QEvent::MouseButtonPress?start:end;
        QMouseEvent event(type,pos,editor->mapToGlobal(pos),type==QEvent::MouseMove?Qt::NoButton:Qt::LeftButton,
                          type==QEvent::MouseButtonRelease?Qt::NoButton:Qt::LeftButton,Qt::NoModifier);
        QApplication::sendEvent(editor,&event);
    }
    editor->closeEditor(true);
    require(saved==dock,"saved geometry differed from the snapped preview");
    qInfo("PASS: docking gaps, sticky guides, resize release and saved snap geometry");
}
