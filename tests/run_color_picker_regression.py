#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Exercise the production picker with a Qt-only foreground provider."""
import pathlib
import os
import subprocess
import tempfile

repo = pathlib.Path(__file__).resolve().parents[1]
source = (repo / "mobile_core/color_workspace.h").read_text()
# Keep the actual picker, including its constructor callbacks. Only the native
# resource provider/color conversion is substituted; layouts and input are real.
picker = source[source.index("class MobileColorPicker final"):source.index("class MobileColorWorkspace final")]
with tempfile.TemporaryDirectory() as directory:
    out = pathlib.Path(directory)
    (out / "provider.h").write_text('''#pragma once
#include <QtWidgets>
class KoColor {
    QColor m_color;
public:
    KoColor(QColor color=Qt::black,const void * =nullptr):m_color(color){}
    QColor toQColor() const{return m_color;}
    const void *colorSpace() const{return this;}
};
class KisCanvasResourceProvider : public QObject {
    Q_OBJECT
    KoColor m_color;
public:
    KoColor fgColor() const{return m_color;}
    void setFGColor(const KoColor &color){m_color=color;emit sigFGColorChanged(color);}
signals:
    void sigFGColorChanged(const KoColor &color);
};
''')
    (out / "picker.cpp").write_text('''#include "provider.h"
#include <array>
#include "mobile_core/touch_scroll.h"
#include "mobile_core/recent_colors.h"
#include "mobile_core/lighting_sphere.h"
#include "mobile_core/hue_wheel.h"
#include "mobile_core/menu_content.h"
''' + picker + '''
static void require(bool ok,const char *message){if(!ok)qFatal("%s",message);}
int main(int argc,char **argv){
    QApplication app(argc,argv);
    QTemporaryDir settings;
    QCoreApplication::setOrganizationName("StudioTests");
    QCoreApplication::setApplicationName("ColorPicker");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,settings.path());
    KisCanvasResourceProvider provider;
    QSettings config;
    MobileColorPicker::Lighting lighting(config);
    MobileColorPicker picker(nullptr,&provider,lighting,nullptr);
    QObject::connect(&provider,&KisCanvasResourceProvider::sigFGColorChanged,&picker,[&](const KoColor &color){
        lighting.base=color.toQColor();picker.syncLightingBase();
    });
    picker.resize(320,600);picker.show();
    MobileMenuContent::fit(&picker);
    // This is the report's path: Wheel -> setFGColor -> workspace follow-color
    // -> syncLightingBase after the shared menu moved the form's labels.
    MobileHueWheel *wheel=nullptr;
    for(auto *widget:picker.findChildren<QWidget*>())
        if(auto *candidate=dynamic_cast<MobileHueWheel*>(widget))wheel=candidate;
    require(wheel,"wheel missing");
    wheel->onChosen(QColor("#2384c6"),false);
    wheel->onChosen(QColor("#b45623"),true);
    require(provider.fgColor().toQColor()==QColor("#b45623"),"foreground did not update");
    picker.showLighting();QCoreApplication::processEvents();
    QPushButton *object=nullptr,*highlight=nullptr,*shadow=nullptr;
    for(auto *button:picker.findChildren<QPushButton*>()){
        if(button->text()=="Object")object=button;
        if(button->text()=="Highlight")highlight=button;
        if(button->text()=="Shadow")shadow=button;
    }
    require(object && highlight && shadow,"lighting role buttons missing");
    MobileTouchSlider *value=nullptr;QLabel *label=nullptr;
    for(auto *widget:picker.findChildren<QWidget*>())
        if(auto *slider=dynamic_cast<MobileTouchSlider*>(widget);slider && slider->accessibleName()=="Value" && slider->parentWidget()->property("_mobileFormRow").toBool()){
            auto *candidate=slider->parentWidget()->findChild<QLabel*>();
            if(candidate && candidate->text()=="Value"){value=slider;label=candidate;}
        }
    require(value && label,"lighting value row missing after menu reflow");
    highlight->click();require(value->isHidden() && label->isHidden(),"highlight retained value control");
    shadow->click();require(value->isHidden() && label->isHidden(),"shadow retained value control");
    object->click();require(!value->isHidden() && !label->isHidden(),"object value row did not return");
    MobileMenuContent::fit(&picker);picker.syncLightingBase();
    provider.setFGColor(KoColor(Qt::green));
    require(lighting.base==QColor(Qt::green),"external foreground did not follow");
}
''')
    subprocess.run(["moc", str(out / "provider.h"), "-o", str(out / "provider_moc.cpp")], check=True)
    flags = subprocess.check_output(["pkg-config", "--cflags", "--libs", "Qt5Widgets"], text=True).split()
    subprocess.run(["c++", "-std=c++17", "-fPIC", "-O1", "-g", "-fsanitize=address",
                    "-fno-omit-frame-pointer", "-DKRITA_MOBILE_QT_TEST", "-I" + str(repo),
                    str(out / "picker.cpp"), str(out / "provider_moc.cpp"), "-o", str(out / "picker"), *flags], check=True)
    subprocess.run([str(out / "picker")], check=True, env={**os.environ,
        "QT_QPA_PLATFORM": "offscreen", "ASAN_OPTIONS": "detect_leaks=0"})
print("Color picker foreground/menu reflow regression: PASS")
