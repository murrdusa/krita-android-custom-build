/* SPDX-License-Identifier: GPL-2.0-or-later */
// Included after the actual baseline/optimized native worker implementations.
static void check(bool ok,const char *why){if(!ok)qFatal("Liquify: %s",why);}
template<class A,class B> static void equalMesh(const A &a,const B &b){
    check(a.originalPoints()==b.originalPoints(),"source mesh differs");
    // The native getter is non-const, although this comparison does not write.
    check(const_cast<A&>(a).transformedPoints()==const_cast<B&>(b).transformedPoints(),"deformed mesh differs");
    check(a.gridSize()==b.gridSize() && a.accumulatedStrokesBounds()==b.accumulatedStrokesBounds(),"grid or stroke bounds differ");
    check(const_cast<A&>(a).approxChangeRect({-100,-100,1400,1200})==const_cast<B&>(b).approxChangeRect({-100,-100,1400,1200}),"dirty bounds differ");
}
template<class Worker> static void dab(Worker &w,int i){
    const QPointF p(50+(i*37)%850,60+(i*53)%600);
    const qreal sigma=8+(i%8)*12;
    switch(i%5){
    case 0:w.translatePoints(p,{3.25,-4.5},sigma,i%2,.3);break;
    case 1:w.scalePoints(p,.06,sigma,i%2,.4);break;
    case 2:w.rotatePoints(p,.08,sigma,i%2,.5);break;
    case 3:w.undoPoints(p,.25,sigma);break;
    case 4:w.translatePoints(p,{-2.5,1.75},sigma,i%2,.7);break;
    }
}
template<class Worker> static double copies(Worker &worker,int rounds,bool scale){
    QElapsedTimer timer;timer.start();volatile double sink=0;
    for(int i=0;i<rounds;++i){Worker copy(worker);if(scale)copy.transformSrcAndDst(QTransform::fromScale(.25,.25));sink+=copy.originalPoints().last().x();}
    Q_UNUSED(sink);return timer.nsecsElapsed()/1e6;
}
int main(int argc,char **argv){
    Q_UNUSED(argc);Q_UNUSED(argv);
    Baseline::KisLiquifyTransformWorker a({-31,23,1024,768},nullptr,8);
    Optimized::KisLiquifyTransformWorker b({-31,23,1024,768},nullptr,8);
    for(int i=0;i<60;++i){dab(a,i);dab(b,i);equalMesh(a,b);}
    const auto beforeA=a.transformedPoints(),beforeB=b.transformedPoints();
    {
        Baseline::KisLiquifyTransformWorker ca(a);
        spatialCopies=0;Optimized::KisLiquifyTransformWorker cb(b);
        check(spatialCopies==0,"snapshot deep-copied spatial indexes");
        equalMesh(ca,cb);
        for(int i=60;i<80;++i){dab(ca,i);dab(cb,i);equalMesh(ca,cb);}
        ca.translate({-20,50});cb.translate({-20,50});equalMesh(ca,cb);
        ca.translateDstSpace({30,-10});cb.translateDstSpace({30,-10});equalMesh(ca,cb);
        for(const auto &matrix:{QTransform::fromScale(.5,.5),QTransform::fromScale(2,2),QTransform(-1,0,0,1,1100,0)}){
            ca.transformSrcAndDst(matrix);cb.transformSrcAndDst(matrix);equalMesh(ca,cb);
            dab(ca,7);dab(cb,7);equalMesh(ca,cb);
        }
    }
    check(a.transformedPoints()==beforeA && b.transformedPoints()==beforeB,"editing a snapshot changed its source");
    for(int size:{1024,2048,4096}){
        Baseline::KisLiquifyTransformWorker slow({0,0,size,size},nullptr,8);
        Optimized::KisLiquifyTransformWorker fast({0,0,size,size},nullptr,8);
        constexpr int rounds=24;
        const double baseline=copies(slow,rounds,false),optimized=copies(fast,rounds,false);
        const double scaledBaseline=copies(slow,4,true),scaledOptimized=copies(fast,4,true);
        qInfo().noquote()<<QString("BENCH: %1x%1; %2 points; %3 snapshots baseline %4 ms -> %5 ms; 4 LoD clones %6 ms -> %7 ms")
            .arg(size).arg(slow.originalPoints().size()).arg(rounds).arg(baseline,0,'f',3).arg(optimized,0,'f',3).arg(scaledBaseline,0,'f',3).arg(scaledOptimized,0,'f',3);
    }
    qInfo("PASS: native Liquify baseline/optimized mesh equality, all brush modes, snapshot isolation, lazy-index rebuild, scale/mirror/translation and dirty bounds");
}
