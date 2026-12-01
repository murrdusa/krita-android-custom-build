/* SPDX-License-Identifier: GPL-2.0-or-later */
#pragma once
#include <QtGlobal>
#include <cmath>
namespace MobileFlickMotion {
struct Tracker {
    qreal last=0,velocity=0;qint64 time=0,changed=0;
    void begin(qreal position,qint64 now){last=position;time=changed=now;velocity=0;}
    void move(qreal position,qint64 now){
        if(position==last)return;
        const qreal sample=(position-last)/qMax(qint64(1),now-time);
        velocity=changed==time && velocity==0?sample:velocity*.35+sample*.65;
        last=position;time=changed=now;
    }
    int target(int current,int minimum,int maximum,qint64 now) const {
        if(now-changed>140 || std::abs(velocity)<.12)return current;
        return qBound(minimum,qRound(current-qBound(qreal(-4),velocity,qreal(4))*180),maximum);
    }
};
}