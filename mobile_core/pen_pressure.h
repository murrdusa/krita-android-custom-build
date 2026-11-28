/* SPDX-License-Identifier: GPL-2.0-or-later */
#pragma once
#include <QCoreApplication>
#include <QSettings>
#include <QVariant>
#include <cmath>
namespace MobilePenPressure {
inline const char *key() {return "MobileStudio/penPressureMaximum";}
inline int maximum() {
    auto *app=QCoreApplication::instance();
    const auto cached=app?app->property("_mobilePenPressureMaximum"):QVariant();
    if(cached.isValid())return cached.toInt();
    const int value=qBound(10,QSettings().value(QString::fromLatin1(key()),70).toInt(),100);
    if(app)app->setProperty("_mobilePenPressureMaximum",value);
    return value;
}
inline void setMaximum(int value) {
    value=qBound(10,value,100);
    QSettings().setValue(QString::fromLatin1(key()),value);
    if(auto *app=QCoreApplication::instance())app->setProperty("_mobilePenPressureMaximum",value);
}
inline qreal map(qreal raw,int maximumPercent) {
    if(!std::isfinite(raw) || raw<=0)return 0;
    return qBound(qreal(0),raw/(qBound(10,maximumPercent,100)/100.0),qreal(1));
}
inline qreal pressure(qreal raw) {return map(raw,maximum());}
}
