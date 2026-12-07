// SPDX-License-Identifier: GPL-2.0-or-later
#include "mobile_core/perspective_placement.h"

int main()
{
    if(!mobileCanPlaceVanishingPoint({},QPointF(0,0)))return 1;
    if(mobileCanPlaceVanishingPoint({QPointF(0,0)},QPointF(8,0)))return 2;
    if(!mobileCanPlaceVanishingPoint({QPointF(0,0)},QPointF(30,0)))return 3;
    const QVector<QPointF> horizon{QPointF(0,10),QPointF(100,10)};
    if(mobileCanPlaceVanishingPoint(horizon,QPointF(50,10)) ||
       mobileCanPlaceVanishingPoint(horizon,QPointF(50,17)))return 4;
    if(!mobileCanPlaceVanishingPoint(horizon,QPointF(50,-25)) ||
       !mobileCanPlaceVanishingPoint(horizon,QPointF(50,45)))return 5;
    if(!mobileCanPlaceVanishingPoint({QPointF(0,0)},QPointF(12,0)))return 6;
    if(mobileCanPlaceVanishingPoint({QPointF(0,0)},QPointF(11.99,0)))return 7;
    const QVector<QPointF> vertical{QPointF(10,0),QPointF(10,100)};
    if(mobileCanPlaceVanishingPoint(vertical,QPointF(15,50)))return 8;
    if(!mobileCanPlaceVanishingPoint(vertical,QPointF(22,50)))return 9;
    const QVector<QPointF> diagonal{QPointF(0,0),QPointF(100,100)};
    if(mobileCanPlaceVanishingPoint(diagonal,QPointF(55,45)))return 10;
    if(!mobileCanPlaceVanishingPoint(diagonal,QPointF(70,30)))return 11;
    if(mobileCanPlaceVanishingPoint({QPointF(0,0),QPointF(100,0),QPointF(50,50)},QPointF(200,200)))return 12;
}
