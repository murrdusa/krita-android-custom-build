#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Compare patched/unpatched native Liquify meshes using host Qt, then time copies.

The actual pinned worker mesh methods and quadtree are compiled together;
unrelated paint-device/XML rendering code is omitted. No artwork is loaded.
"""
from pathlib import Path
import argparse
import importlib.util
import os
import re
import subprocess
import sys
import tempfile

repo=Path(__file__).resolve().parents[1]
candidates=[Path(os.environ.get('KRITA_NATIVE_SOURCE','/nonexistent')),
            Path('/home/pokem/krita-local-android/persistent/krita'),Path('/home/appimage/persistent/krita')]
parser=argparse.ArgumentParser()
parser.add_argument('source',nargs='?',type=Path)
parser.add_argument('--emit',type=Path)
args=parser.parse_args()
root=args.source or next((p for p in candidates if (p/'libs/image/KisSpatialContainer.cpp').exists()),None)
if root is None:
    print('Liquify native snapshot regression: NOT RUN (pinned native source unavailable)')
    sys.exit(77)
spec=importlib.util.spec_from_file_location('mobile_patch',repo/'apply_mobile_shell.py')
patch=importlib.util.module_from_spec(spec);spec.loader.exec_module(patch)
def original(path):
    return subprocess.check_output(['git','-c','safe.directory='+str(root),'-C',str(root),'show','HEAD:'+path],text=True)
def includes_removed(value):
    return re.sub(r'^\s*#include[^\n]*\n','',value,flags=re.M)
def function(value,marker):
    start=value.index(marker);brace=value.index('{',start);depth=1;end=brace+1
    while depth:
        depth+=(value[end]=='{')-(value[end]=='}');end+=1
    return value[start:end]
worker=original('libs/image/kis_liquify_transform_worker.cpp')
header=includes_removed(original('libs/image/kis_liquify_transform_worker.h'))
header=re.sub(r'^#(?:ifndef|define|endif)[^\n]*','',header,flags=re.M)
header=header.replace(' : boost::equality_comparable<KisLiquifyTransformWorker>','')
header=re.sub(r'^class Q\w+;\s*','',header,flags=re.M)
grid=original('libs/image/kis_grid_interpolation_tools.h')
grid_functions='\n'.join([function(grid,'inline int calcGridDimension'),function(grid,'inline QSize calcGridSize'),
                          function(grid,'template <class ProcessCell>'),function(grid,'inline int pointToIndex')])
spatial_header=includes_removed(original('libs/image/KisSpatialContainer.h'))
spatial=includes_removed(original('libs/image/KisSpatialContainer.cpp'))
spatial=spatial.replace('KisSpatialContainer::KisSpatialContainer(const KisSpatialContainer &rhs)\n{',
                       'KisSpatialContainer::KisSpatialContainer(const KisSpatialContainer &rhs)\n{\n++spatialCopies;')
def mesh(value):
    a=value.index('struct Q_DECL_HIDDEN KisLiquifyTransformWorker::Private')
    b=value.index('void KisLiquifyTransformWorker::run(')
    c=value.index('QRect KisLiquifyTransformWorker::approxChangeRect')
    d=value.index('#include <functional>')
    return value[a:b]+value[c:d]
prefix=r'''
#include <QtWidgets>
#include <QtMath>
#include <array>
#include <optional>
#include <algorithm>
#include <limits>
#include <cmath>
#define KRITAIMAGE_EXPORT
#define ppVar(x) x
#define KIS_ASSERT_RECOVER(x) if(!(x))
#define KIS_SAFE_ASSERT_RECOVER(x) if(!(x))
#define KIS_ASSERT_RECOVER_RETURN(x) do {if(!(x))qFatal("native invariant: %s",#x);}while(false)
#define KIS_SAFE_ASSERT_RECOVER_RETURN(x) KIS_ASSERT_RECOVER_RETURN(x)
using KoUpdater=void;class DummyDevice;class QDomElement;using KisPaintDeviceSP=QSharedPointer<DummyDevice>;
static int spatialCopies=0;
template<class T> auto pow2(T x){return x*x;}
static qreal kisDistance(QPointF a,QPointF b){const auto d=a-b;return std::sqrt(pow2(d.x())+pow2(d.y()));}
static QRectF kisGrowRect(QRectF r,qreal n){return r.adjusted(-n,-n,n,n);}
namespace KisAlgebra2D {
static qreal norm(QPointF a){return std::sqrt(pow2(a.x())+pow2(a.y()));}
static void accumulateBounds(QPointF p,QRectF *r){
    if(r->isEmpty())*r=QRectF(p,QSizeF(1e-10,1e-10));
    if(p.x()<r->left())r->setLeft(p.x());else if(p.x()>r->right())r->setRight(p.x());
    if(p.y()<r->top())r->setTop(p.y());else if(p.y()>r->bottom())r->setBottom(p.y());
}
static bool fuzzyPointCompare(QPointF a,QPointF b,qreal eps=1e-6){return norm(a-b)<=eps;}
static bool fuzzyPointCompare(const QVector<QPointF>&a,const QVector<QPointF>&b,qreal eps=1e-6){
    if(a.size()!=b.size())return false;for(int i=0;i<a.size();++i)if(!fuzzyPointCompare(a[i],b[i],eps))return false;return true;
}
static QRect blowRect(QRectF r,qreal n){return r.adjusted(-r.width()*n,-r.height()*n,r.width()*n,r.height()*n).toAlignedRect();}
}
'''
body=(repo/'tests/qt_liquify_snapshot_fixture.cpp').read_text()
source=(prefix+'\nnamespace GridIterationTools {\n'+grid_functions+'\n}\n'+spatial_header+'\n'+spatial+
        '\nnamespace Baseline {\n'+header+'\n'+mesh(worker)+'\n}\nnamespace Optimized {\n'+header+'\n'+mesh(patch.optimize_liquify_worker(worker))+'\n}\n'+body)
if args.emit:
    args.emit.write_text(source)
    print('Native Liquify fixture written:',args.emit)
    sys.exit(0)
with tempfile.TemporaryDirectory() as temp:
    directory=Path(temp);cpp=directory/'liquify.cpp';cpp.write_text(source)
    flags=subprocess.check_output(['pkg-config','--cflags','--libs','Qt5Widgets'],text=True).split()
    binary=directory/'liquify'
    subprocess.run(['c++','-std=c++17','-fPIC','-O2',str(cpp),'-o',str(binary),*flags],check=True)
    subprocess.run([str(binary)],env={**os.environ,'QT_QPA_PLATFORM':'offscreen'},check=True)
