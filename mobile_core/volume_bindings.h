/* SPDX-License-Identifier: GPL-2.0-or-later */
#pragma once
#include <QSettings>
namespace MobileVolumeBindings {
constexpr int BlurWhileHeld=7,EraserWhileHeld=8,ColorPickerWhileHeld=9,Release=-1;
inline void installDefaults(QSettings &settings) {
    if(settings.value(QStringLiteral("MobileStudio/volumePickerDefaultsV1"),false).toBool())return;
    if(settings.value(QStringLiteral("TabletUi/volumeUpLong"),7).toInt()==7)
        settings.setValue(QStringLiteral("TabletUi/volumeUpLong"),9);
    if(settings.value(QStringLiteral("TabletUi/volumeLongMs"),200).toInt()==200)
        settings.setValue(QStringLiteral("TabletUi/volumeLongMs"),100);
    settings.setValue(QStringLiteral("MobileStudio/volumePickerDefaultsV1"),true);
}
inline int action(const QSettings &settings,bool up,bool hold) {
    const QString key=up?(hold?QStringLiteral("TabletUi/volumeUpLong"):QStringLiteral("TabletUi/volumeUpShort")):
                         (hold?QStringLiteral("TabletUi/volumeDownLong"):QStringLiteral("TabletUi/volumeDownShort"));
    return qBound(0,settings.value(key,hold?(up?ColorPickerWhileHeld:EraserWhileHeld):(up?2:1)).toInt(),9);
}
}
