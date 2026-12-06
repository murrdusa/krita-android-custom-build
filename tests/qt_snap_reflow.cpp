/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <QCoreApplication>
#include "mobile_core/layout_snap.h"
static void check(bool ok,const char *why){if(!ok)qFatal("Snap reflow: %s",why);}
int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);using MobileLayoutReflow::Item;
    const QRect bounds(0,0,600,900);
    // Sphere above wheel/history, snapped at the bottom-left canvas edge.
    const QRect sphere(34,498,160,160),wheel(34,660,200,240);
    QVector<Item> stack{{sphere,sphere,true},{wheel,wheel,true}};
    auto layout=MobileLayoutReflow::compact(stack,bounds);
    check(layout[0]==sphere&&layout[1]==wheel,"visible stack drifted");
    stack[1].current.setHeight(200);
    layout=MobileLayoutReflow::compact(stack,bounds);
    check(layout[1]==QRect(34,700,200,200)&&layout[0]==QRect(34,538,160,160),"history removal did not drop wheel and sphere");
    check(layout[0].size()==sphere.size(),"compaction resized sphere");
    stack[1].visible=false;
    layout=MobileLayoutReflow::compact(stack,bounds);
    check(layout[0]==QRect(34,740,160,160),"hidden wheel left a dead gap below sphere");
    stack[1].current={};
    layout=MobileLayoutReflow::compact(stack,bounds);
    check(layout[0]==QRect(34,740,160,160),"saved hidden slot required a constructed widget");
    stack[1].visible=true;stack[1].current=wheel;
    layout=MobileLayoutReflow::compact(stack,bounds);
    check(layout[0]==sphere&&layout[1]==wheel,"restoring history did not restore stack");
    // A hidden middle panel must preserve the snap chain through its old slot.
    QVector<Item> chain{{{0,0,80,80},{0,0,80,80},true},{{82,0,80,80},{82,0,80,80},false},{{164,0,80,80},{164,0,80,80},true}};
    layout=MobileLayoutReflow::compact(chain,bounds);
    check(layout[0].x()==0&&layout[2].x()==82,"horizontal chain failed to close a hidden middle gap");
    // Removing a left toolbar pulls a connected floating panel toward the edge.
    QVector<Item> toolbar{{{0,0,32,900},{0,0,32,900},false},{wheel,wheel,true}};
    layout=MobileLayoutReflow::compact(toolbar,bounds);
    check(layout[1].left()==0&&layout[1].size()==wheel.size(),"toolbar hiding did not release its edge strip");
    // Separate floating panels keep intentional whitespace.
    QVector<Item> separate{{{120,180,80,80},{120,180,80,80},true},{{120,300,80,80},{120,300,80,80},false}};
    layout=MobileLayoutReflow::compact(separate,bounds);
    check(layout[0]==separate[0].current,"unconnected floating panel moved");
    // Obstacles in newly exposed space block motion without shrinking controls.
    const QRect cutout(34,850,200,50);
    stack[1].visible=false;
    layout=MobileLayoutReflow::compact(stack,bounds,{cutout});
    check(!layout[0].intersects(cutout)&&layout[0].size()==sphere.size(),"panel entered an obstacle or resized to fit");
    // Mirror behavior for top/right edges, including an expanded history strip.
    QVector<Item> top{{{400,0,200,200},{400,0,200,240},true},{{440,202,160,160},{440,202,160,160},true}};
    layout=MobileLayoutReflow::compact(top,bounds);
    check(layout[0].top()==0&&layout[1].top()==242&&layout[1].right()==599,"top stack did not expand downward");
    // Repeated solves start from the unchanged reference, never accumulate drift.
    for(int i=0;i<20;++i) {
        stack[1].visible=i%2;stack[1].current=wheel;
        layout=MobileLayoutReflow::compact(stack,bounds);
        check(layout[0]==(i%2?sphere:QRect(34,740,160,160)),"repeated toggles accumulated layout drift");
    }
    // A full-width temporary bottom strip used to bridge a side toolbar,
    // wheel and sphere, pulling them across the canvas when closed.
    const QRect rail(0,0,70,900),toolStrip(72,852,528,48);
    const QRect smallWheel(72,650,200,200),smallSphere(72,488,160,160);
    QVector<Item> dock{{rail,rail,true,false},{smallWheel,smallWheel,true},{smallSphere,smallSphere,true},{toolStrip,toolStrip,false,false}};
    for(int i=0;i<10;++i){
        dock[3].visible=i%2;
        const auto placed=MobileLayoutReflow::compact(dock,bounds);
        check(placed[0]==rail && placed[1]==smallWheel && placed[2]==smallSphere,"temporary dock bridged persistent controls or moved the extended toolbar");
    }
    qInfo("PASS: edgeward reflow, hide/show restoration, size-preserving history, chains, toolbars, obstacles and unrelated panels");
}
