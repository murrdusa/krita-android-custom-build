/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <QCoreApplication>
#include <QTemporaryDir>
#include "mobile_core/volume_bindings.h"
int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);QTemporaryDir files;
    if(!files.isValid())qFatal("temporary test directory");
    QSettings settings(files.filePath("bindings.ini"),QSettings::IniFormat);
    using namespace MobileVolumeBindings;
    if(action(settings,false,false)!=1 || action(settings,true,false)!=2 || action(settings,true,true)!=7 || action(settings,false,true)!=8)qFatal("volume defaults mismatch");
    settings.setValue("TabletUi/volumeUpLong",4);
    if(action(settings,true,true)!=4)qFatal("custom volume binding discarded");
    settings.setValue("TabletUi/volumeDownShort",0);
    if(action(settings,false,false)!=0)qFatal("disabled volume binding discarded");
    qInfo("PASS: volume defaults and custom overrides");
}