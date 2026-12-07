/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <QApplication>
#include <QTest>
#include "mobile_core/tool_parameter.h"
#include "mobile_core/inline_brush_slider.h"
static void check(bool ok,const char *reason){if(!ok)qFatal("%s",reason);}
int main(int argc,char **argv) {
    QApplication app(argc,argv);
    QDoubleSpinBox size,strength,brush;size.setRange(1,2000);size.setValue(60);
    strength.setRange(0,1);strength.setDecimals(3);strength.setValue(.05);brush.setValue(25);
    MobileToolParameter tool;check(tool.read(&size)&&tool.low==1&&tool.high==2000&&tool.value==60,"native Liquify range not read");
    int edits=0;QObject::connect(&size,&QDoubleSpinBox::editingFinished,[&]() {++edits;});
    tool.write(140,true);check(size.value()==140&&edits==1&&brush.value()==25,"tool slider altered brush state or failed to commit");
    check(tool.read(&strength),"strength option not readable");tool.write(.42,false);check(strength.value()==.42,"strength did not update native control");
    strength.setEnabled(false);tool.write(.8,true);check(strength.value()==.42,"disabled native option was modified");
    auto *temporary=new QSpinBox;tool.read(temporary);delete temporary;tool.write(9,true);check(!tool.source,"deleted option retained");
    QWidget host;host.resize(240,80);host.show();MobileInlineBrushSlider slider("opacity",Qt::Horizontal,&host);
    slider.setGeometry(0,0,220,40);slider.setPresentation("Strength","percent",false);slider.setRange(0,5);slider.setValue(1.5);slider.show();
    check(slider.accessibleName()=="Strength"&&slider.value()==1.5,"tool role or range lost");
    qreal changed=-1;slider.onValueChanged=[&](qreal value,bool){changed=value;};QTest::mouseClick(&slider,Qt::LeftButton,{},QPoint(110,20));
    check(qAbs(changed-2.5)<.05,"strength slider retained brush-size response curve");
    slider.setPresentation("Size","px",true);slider.setRange(.01,1000);slider.setValue(25);
    QTest::mouseClick(&slider,Qt::LeftButton,{},QPoint(110,20));check(qAbs(changed-125)<1,"return to brush lost size response");
    int updates=0;
    slider.onValueChanged=[&](qreal,bool){++updates;};
    slider.configureParameter("Strength","percent",0,1,.2,false,true);
    QTest::mousePress(&slider,Qt::LeftButton,{},QPoint(80,20));
    check(slider.adjusting(),"slider did not begin adjustment");
    slider.configureParameter("Strength","percent",0,1,.4,false,true);
    check(slider.adjusting(),"same parameter refresh interrupted adjustment");
    slider.configureParameter("Rotation",QString(QChar(0x00b0)),-180,180,25,false,true);
    check(!slider.adjusting() && slider.value()==25,"changed parameter retained stale gesture or value");
    const int beforeRelease=updates;
    QTest::mouseRelease(&slider,Qt::LeftButton,{},QPoint(180,20));
    check(updates==beforeRelease && slider.value()==25,"stale release modified new parameter");
    QTest::mousePress(&slider,Qt::LeftButton,{},QPoint(80,20));
    slider.configureParameter("Rotation",QString(QChar(0x00b0)),-180,180,30,false,false);
    check(!slider.adjusting() && !slider.isEnabled(),"disabled parameter retained active gesture");
    QTest::mouseRelease(&slider,Qt::LeftButton,{},QPoint(180,20));
    check(slider.value()==30,"disabled parameter changed after interruption");
    QObject firstTarget,secondTarget;
    slider.configureParameter("Tolerance","",1,100,20,false,true,&firstTarget);
    QTest::mousePress(&slider,Qt::LeftButton,{},QPoint(80,20));
    check(slider.adjusting(),"first tolerance gesture did not begin");
    slider.configureParameter("Tolerance","",1,100,60,false,true,&secondTarget);
    check(!slider.adjusting() && slider.value()==60,"identical parameter metadata concealed a changed target");
    const int beforeTargetRelease=updates;
    QTest::mouseRelease(&slider,Qt::LeftButton,{},QPoint(180,20));
    check(updates==beforeTargetRelease && slider.value()==60,"stale release modified replacement target");
    QObject *currentTarget=&firstTarget;
    slider.configureParameter("Tolerance","",1,100,20,false,true,currentTarget);
    slider.beforeAdjustment=[&]() {
        slider.configureParameter("Tolerance","",1,100,currentTarget==&firstTarget?20:60,false,true,currentTarget);
    };
    const int beforeNormalGesture=updates;
    QTest::mousePress(&slider,Qt::LeftButton,{},QPoint(80,20));
    QTest::mouseRelease(&slider,Qt::LeftButton,{},QPoint(180,20));
    check(updates==beforeNormalGesture+2 && !slider.adjusting(),"identity refresh interrupted an ordinary gesture");
    QTest::mousePress(&slider,Qt::LeftButton,{},QPoint(80,20));
    check(slider.adjusting(),"second tolerance gesture did not begin");
    currentTarget=&secondTarget;
    const int beforeDelayedRefresh=updates;
    QTest::mouseRelease(&slider,Qt::LeftButton,{},QPoint(180,20));
    check(updates==beforeDelayedRefresh && !slider.adjusting() && slider.value()==60,"release before periodic refresh modified the replacement target");
    qInfo("PASS: native parameter ranges, commits, disabled/deleted controls, brush preservation, slider curves, target identity and pre-dispatch gesture interruption");
}
