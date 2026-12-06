/* SPDX-License-Identifier: GPL-2.0-or-later */
#pragma once
#include <QRect>
#include <QVector>
#include <climits>
#include <algorithm>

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

// Repack only genuinely touching/snap-connected controls. Reference rectangles
// remain unchanged while controls hide/show; current sizes never get scaled.
namespace MobileLayoutReflow {
struct Item {QRect reference,current;bool visible=true;bool participates=true;};
inline QVector<QRect> compact(const QVector<Item> &items,const QRect &bounds,const QList<QRect> &fixed={})
{
    QVector<QRect> result;for(const auto &item:items)result.append(item.current);
    if(!bounds.isValid())return result;
    const auto overlaps=[](int a,int b,int c,int d){return qMin(b,d)>=qMax(a,c);};
    for(bool vertical:{false,true}) {
        QVector<int> group(items.size());for(int i=0;i<group.size();++i)group[i]=i;
        const auto root=[&group](int i){while(group[i]!=i)i=group[i];return i;};
        for(int i=0;i<items.size();++i)for(int j=i+1;j<items.size();++j) {
            if(!items[i].participates || !items[j].participates)continue;
            const QRect a=items[i].reference,b=items[j].reference;
            if(!a.isValid() || !b.isValid())continue;
            const bool cross=vertical?overlaps(a.left(),a.right(),b.left(),b.right()):overlaps(a.top(),a.bottom(),b.top(),b.bottom());
            const int forward=vertical?b.top()-a.bottom()-1:b.left()-a.right()-1;
            const int backward=vertical?a.top()-b.bottom()-1:a.left()-b.right()-1;
            if(cross && (qAbs(forward-MobileLayoutSnap::gap)<=3 || qAbs(backward-MobileLayoutSnap::gap)<=3))
                group[root(j)]=root(i);
        }
        for(int g=0;g<items.size();++g)if(root(g)==g && items[g].participates) {
            QRect extent;QVector<int> active;bool affected=false;
            for(int i=0;i<items.size();++i)if(root(i)==g) {
                affected|=!items[i].visible || (vertical?items[i].current.height()!=items[i].reference.height():items[i].current.width()!=items[i].reference.width());
                extent=extent.united(items[i].reference);
                if(items[i].visible && result[i].isValid())active.append(i);
            }
            if(active.isEmpty() || !affected)continue;
            const int start=vertical?extent.top():extent.left(),end=vertical?extent.bottom():extent.right();
            const int boundStart=vertical?bounds.top():bounds.left(),boundEnd=vertical?bounds.bottom():bounds.right();
            const bool forward=boundEnd-end<=start-boundStart;
            std::stable_sort(active.begin(),active.end(),[&](int a,int b){
                const auto ar=items[a].reference,br=items[b].reference;
                return forward?(vertical?ar.bottom()>br.bottom():ar.right()>br.right()):
                               (vertical?ar.top()<br.top():ar.left()<br.left());
            });
            QVector<int> placed;
            for(int index:active) {
                const QRect current=result[index];
                int edge=forward?qMin(end,boundEnd):qMax(start,boundStart);
                QList<QRect> blockers=fixed;
                for(int j=0;j<items.size();++j)if(j!=index && items[j].visible && result[j].isValid() &&
                    (root(j)!=g || placed.contains(j)))blockers.append(result[j]);
                const int center=vertical?current.center().y():current.center().x();
                for(const auto &block:blockers) {
                    const bool cross=vertical?overlaps(current.left(),current.right(),block.left(),block.right()):
                                              overlaps(current.top(),current.bottom(),block.top(),block.bottom());
                    if(!cross)continue;
                    const int middle=vertical?block.center().y():block.center().x();
                    if(forward && middle>=center)edge=qMin(edge,(vertical?block.top():block.left())-MobileLayoutSnap::gap-1);
                    else if(!forward && middle<=center)edge=qMax(edge,(vertical?block.bottom():block.right())+MobileLayoutSnap::gap+1);
                }
                QRect candidate=current;
                if(vertical) {if(forward)candidate.moveBottom(edge);else candidate.moveTop(edge);}
                else {if(forward)candidate.moveRight(edge);else candidate.moveLeft(edge);}
                bool clear=bounds.contains(candidate);
                for(const auto &block:blockers)if(candidate.intersects(block)) {clear=false;break;}
                if(clear)result[index]=candidate;
                placed.append(index);
            }
        }
    }
    return result;
}
}
