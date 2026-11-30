/* SPDX-License-Identifier: GPL-2.0-or-later */
#pragma once
#include <QSettings>
namespace MobileVolumeBindings {
constexpr int BlurWhileHeld=7,EraserWhileHeld=8,Release=-1;
inline int action(const QSettings &settings,bool up,bool hold) {
    const QString key=up?(hold?QStringLiteral("TabletUi/volumeUpLong"):QStringLiteral("TabletUi/volumeUpShort")):
                         (hold?QStringLiteral("TabletUi/volumeDownLong"):QStringLiteral("TabletUi/volumeDownShort"));
    return qBound(0,settings.value(key,hold?(up?BlurWhileHeld:EraserWhileHeld):(up?2:1)).toInt(),8);
}
}
