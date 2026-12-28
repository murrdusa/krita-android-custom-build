/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <QApplication>
#include <QTest>
#include <QTouchDevice>
#include "mobile_core/hue_wheel.h"
#include "mobile_core/inline_brush_slider.h"
static void check(bool ok,const char *message){if(!ok)qFatal("%s",message);}
static void mouse(QWidget &widget,QEvent::Type type,QPointF position){
    QMouseEvent event(type,position,widget.mapToGlobal(position.toPoint()),Qt::LeftButton,
        type==QEvent::MouseButtonRelease?Qt::NoButton:Qt::LeftButton,Qt::NoModifier);
    QApplication::sendEvent(&widget,&event);
}
static void touch(QWidget &widget,QTouchDevice &device,QEvent::Type type,QPointF position){
    QTouchEvent::TouchPoint point(0);point.setPos(position);point.setScreenPos(widget.mapToGlobal(position.toPoint()));
    const auto state=type==QEvent::TouchBegin?Qt::TouchPointPressed:type==QEvent::TouchEnd?Qt::TouchPointReleased:Qt::TouchPointMoved;
    point.setState(state);QTouchEvent event(type,&device,Qt::NoModifier,state,{point});QApplication::sendEvent(&widget,&event);
}
int main(int argc,char **argv){
    QApplication app(argc,argv);MobileHueWheel wheel;wheel.resize(300,300);wheel.show();
    QColor chosen;int changes=0,commits=0;
    wheel.onChosen=[&](const QColor &color,bool final){chosen=color;++changes;if(final)++commits;};
    mouse(wheel,QEvent::MouseButtonPress,{150,150});const auto before=chosen;
    mouse(wheel,QEvent::MouseMove,{150.1,150});
    check(chosen.hsvSaturationF()>before.hsvSaturationF(),"fractional mouse motion did not change wheel saturation");
    mouse(wheel,QEvent::MouseButtonRelease,{150.1,150});check(commits==1,"wheel mouse finalization mismatch");
    QTouchDevice device;device.setType(QTouchDevice::TouchScreen);device.setCapabilities(QTouchDevice::Position);
    touch(wheel,device,QEvent::TouchBegin,{150,150});const auto touched=chosen;const int count=changes;
    touch(wheel,device,QEvent::TouchUpdate,{150.1,149.9});
    check(changes==count+1 && chosen.hsvSaturationF()>touched.hsvSaturationF() && chosen.valueF()>touched.valueF(),"micro touch motion was lost behind a drag threshold");
    touch(wheel,device,QEvent::TouchEnd,{150.1,149.9});check(commits==2,"wheel touch did not commit exactly once");
    mouse(wheel,QEvent::MouseButtonPress,{280,150});const qreal hue=chosen.hsvHueF();
    mouse(wheel,QEvent::MouseMove,{280,149.9});check(chosen.hsvHueF()!=hue,"fractional ring angle was rounded to whole degrees");
    mouse(wheel,QEvent::MouseButtonRelease,{280,149.9});
    for(auto orientation:{Qt::Horizontal,Qt::Vertical}){
        MobileInlineBrushSlider slider("size",orientation,nullptr);slider.resize(orientation==Qt::Horizontal?220:40,orientation==Qt::Horizontal?40:220);
        slider.setRange(.01,10000);slider.setValue(50);slider.show();
        const auto point=[&](qreal fraction){return orientation==Qt::Horizontal?QPointF(6+208*fraction,20):QPointF(20,214-208*fraction);};
        check(slider.displayFraction()==.5,"idle size track did not recenter");
        mouse(slider,QEvent::MouseButtonPress,point(.5));check(slider.value()==50,"center press jumped brush size");
        mouse(slider,QEvent::MouseMove,point(.505));check(slider.value()>50 && slider.value()<51,"micro size increase is too coarse");
        mouse(slider,QEvent::MouseMove,point(.495));check(slider.value()<50 && slider.value()>49,"micro size decrease is too coarse");
        mouse(slider,QEvent::MouseMove,point(1));check(slider.value()==10000,"adaptive size cannot reach maximum");
        mouse(slider,QEvent::MouseMove,point(0));check(slider.value()==.01,"adaptive size cannot reach minimum");
        mouse(slider,QEvent::MouseButtonRelease,point(.6));const qreal retained=slider.value();
        check(retained>50 && slider.displayFraction()==.5,"release lost brush value or did not recenter");
        mouse(slider,QEvent::MouseButtonPress,point(.7));check(slider.value()==retained,"off-center grab jumped size");
        mouse(slider,QEvent::MouseButtonRelease,point(.7));check(slider.value()==retained,"stationary grab changed size");
        slider.setValue(50);touch(slider,device,QEvent::TouchBegin,point(.5));touch(slider,device,QEvent::TouchUpdate,point(.6));
        QTouchEvent cancel(QEvent::TouchCancel,&device);QApplication::sendEvent(&slider,&cancel);
        check(slider.value()==50 && slider.displayFraction()==.5 && !slider.adjusting(),"touch cancellation did not restore size and center");
    }
    MobileInlineBrushSlider opacity("opacity",Qt::Horizontal,nullptr);opacity.resize(220,40);opacity.setValue(.5);
    mouse(opacity,QEvent::MouseButtonPress,{214,20});mouse(opacity,QEvent::MouseButtonRelease,{214,20});
    check(opacity.value()==1 && opacity.displayFraction()==1,"opacity was accidentally made relative");
    qInfo("PASS: subpixel mouse/touch HSV and hue selection, adaptive size precision/range/recentering/cancellation in both orientations and absolute opacity");
}
