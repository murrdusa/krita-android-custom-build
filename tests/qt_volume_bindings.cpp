/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <QCoreApplication>
#include <QTemporaryDir>
#include "mobile_core/volume_bindings.h"
int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);QTemporaryDir files;
    if(!files.isValid())qFatal("temporary test directory");
    QSettings settings(files.filePath("bindings.ini"),QSettings::IniFormat);
    using namespace MobileVolumeBindings;
    if(action(settings,false,false)!=1 || action(settings,true,false)!=2 || action(settings,true,true)!=9 || action(settings,false,true)!=10)qFatal("volume defaults mismatch");
    settings.setValue("TabletUi/volumeUpLong",4);
    if(action(settings,true,true)!=4)qFatal("custom volume binding discarded");
    settings.setValue("TabletUi/volumeDownShort",0);
    if(action(settings,false,false)!=0)qFatal("disabled volume binding discarded");
    if(holdTime(settings)!=175)qFatal("hold default is not 175 ms");
    settings.clear();settings.setValue("TabletUi/volumeUpLong",7);settings.setValue("TabletUi/volumeLongMs",200);
    installDefaults(settings);
    if(action(settings,true,true)!=9 || settings.value("TabletUi/volumeLongMs").toInt()!=175)qFatal("previous defaults not upgraded");
    settings.setValue("TabletUi/volumeUpLong",7);installDefaults(settings);
    if(action(settings,true,true)!=7)qFatal("migration repeated over a custom blur binding");
    settings.clear();settings.setValue("TabletUi/volumeUpLong",4);settings.setValue("TabletUi/volumeLongMs",350);installDefaults(settings);
    if(action(settings,true,true)!=4 || settings.value("TabletUi/volumeLongMs").toInt()!=350)qFatal("custom binding/delay discarded");
    settings.setValue("TabletUi/volumeDownLong",8);installDefaults(settings);
    if(action(settings,false,true)!=8)qFatal("explicit current brush eraser discarded");
    qInfo("PASS: volume defaults and custom overrides");
}