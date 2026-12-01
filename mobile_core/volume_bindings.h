/* SPDX-License-Identifier: GPL-2.0-or-later */
#pragma once
#include <QSettings>
namespace MobileVolumeBindings {
constexpr int BlurWhileHeld=7,EraserWhileHeld=8,ColorPickerWhileHeld=9,EraserPresetWhileHeld=10,Release=-1;
inline int holdTime(const QSettings &settings) {
    return qBound(80,settings.value(QStringLiteral("TabletUi/volumeLongMs"),175).toInt(),1000);
}
inline void installDefaults(QSettings &settings) {
    if(!settings.value(QStringLiteral("MobileStudio/volumePickerDefaultsV1"),false).toBool()) {
        if(settings.value(QStringLiteral("TabletUi/volumeUpLong"),7).toInt()==7)
            settings.setValue(QStringLiteral("TabletUi/volumeUpLong"),9);
        settings.setValue(QStringLiteral("MobileStudio/volumePickerDefaultsV1"),true);
    }
    if(!settings.value(QStringLiteral("MobileStudio/volumeHold175V1"),false).toBool()) {
        const int previous=settings.value(QStringLiteral("TabletUi/volumeLongMs"),100).toInt();
        if(previous==100 || previous==200)settings.setValue(QStringLiteral("TabletUi/volumeLongMs"),175);
        settings.setValue(QStringLiteral("MobileStudio/volumeHold175V1"),true);
    }
    if(!settings.value(QStringLiteral("MobileStudio/eraserPresetHoldV1"),false).toBool()) {
        if(settings.value(QStringLiteral("TabletUi/volumeDownLong"),8).toInt()==8)
            settings.setValue(QStringLiteral("TabletUi/volumeDownLong"),10);
        settings.setValue(QStringLiteral("MobileStudio/eraserPresetHoldV1"),true);
    }

}
inline int action(const QSettings &settings,bool up,bool hold) {
    const QString key=up?(hold?QStringLiteral("TabletUi/volumeUpLong"):QStringLiteral("TabletUi/volumeUpShort")):
                         (hold?QStringLiteral("TabletUi/volumeDownLong"):QStringLiteral("TabletUi/volumeDownShort"));
    return qBound(0,settings.value(key,hold?(up?ColorPickerWhileHeld:EraserPresetWhileHeld):(up?2:1)).toInt(),10);
}
}
