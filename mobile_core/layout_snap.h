/* SPDX-License-Identifier: GPL-2.0-or-later */
#pragma once
#include <QRect>
#include <QVector>
#include <climits>

namespace MobileLayoutSnap
{
constexpr int gap=2,capture=14,release=22;
struct Lock {bool active=false;int edge=0,coordinate=0;};
struct Candidate {int edge,coordinate,priority;};
inline int offset(int first,int last,const QVector<Candidate> &candidates,Lock &lock)
{
    const int edges[]={first,last};
    if(lock.active && qAbs(lock.coordinate-edges[lock.edge])<=release)
        return lock.coordinate-edges[lock.edge];
    lock.active=false;
    int best=capture+1,priority=INT_MAX;
    for(const auto &candidate:candidates) {
        const int distance=qAbs(candidate.coordinate-edges[candidate.edge]);
        if(distance>capture)continue;
        if(distance<best || (distance==best && (candidate.priority<priority ||
           (candidate.priority==priority && candidate.coordinate<lock.coordinate)))) {
            best=distance;priority=candidate.priority;
            lock={true,candidate.edge,candidate.coordinate};
        }
    }
    return lock.active?lock.coordinate-edges[lock.edge]:0;
}
inline int point(int value,const QVector<int> &lines,Lock &lock)
{
    QVector<Candidate> candidates;
    for(int line:lines)candidates.append({0,line,0});
    return offset(value,value,candidates,lock);
}
inline QRect moved(QRect raw,const QRect &bounds,const QVector<QRect> &others,Lock &x,Lock &y)
{
    if(raw.width()>bounds.width() || raw.height()>bounds.height())
        raw.setSize(raw.size().scaled(bounds.size(),Qt::KeepAspectRatio));
    raw.moveTo(qBound(bounds.left(),raw.left(),bounds.right()-raw.width()+1),
               qBound(bounds.top(),raw.top(),bounds.bottom()-raw.height()+1));
    QVector<Candidate> xs{{0,bounds.left(),0},{1,bounds.right()+1,0}},
                       ys{{0,bounds.top(),0},{1,bounds.bottom()+1,0}};
    for(const auto &other:others) {
        xs << Candidate{0,other.left(),2} << Candidate{1,other.right()+1,2};
        ys << Candidate{0,other.top(),2} << Candidate{1,other.bottom()+1,2};
        if(raw.bottom()+capture>=other.top() && raw.top()-capture<=other.bottom())
            xs << Candidate{0,other.right()+1+gap,1} << Candidate{1,other.left()-gap,1};
        if(raw.right()+capture>=other.left() && raw.left()-capture<=other.right())
            ys << Candidate{0,other.bottom()+1+gap,1} << Candidate{1,other.top()-gap,1};
    }
    const int dx=offset(raw.left(),raw.right()+1,xs,x);
    const int dy=offset(raw.top(),raw.bottom()+1,ys,y);
    raw.translate(dx,dy);
    const int boundedX=qBound(bounds.left(),raw.left(),bounds.right()-raw.width()+1);
    const int boundedY=qBound(bounds.top(),raw.top(),bounds.bottom()-raw.height()+1);
    if(boundedX!=raw.x())x.active=false;
    if(boundedY!=raw.y())y.active=false;
    raw.moveTo(boundedX,boundedY);
    return raw;
}
}
