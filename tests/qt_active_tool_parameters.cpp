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
    qInfo("PASS: native parameter ranges, commits, disabled/deleted controls, brush preservation and tool slider curves");
}
