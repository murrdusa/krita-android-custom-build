#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Run the production refresh decision with a small Qt layer model."""
from pathlib import Path
import os
import subprocess
import tempfile

repo=Path(__file__).resolve().parents[1]
source=(repo/'mobile_core/layer_workspace.h').read_text()
start=source.index('    void refreshFromEngine()')
method=source[start:source.index('    void refreshNow()',start)]
fixture=r'''
#include <QtWidgets>
using KisNodeSP=QSharedPointer<QObject>;
using KisNodeList=QList<KisNodeSP>;
struct Manager {
    KisNodeSP active;KisNodeList selected;
    KisNodeSP activeNode(){return active;}KisNodeList selectedNodes(){return selected;}
};
struct Rail:QWidget {
    Manager native;bool multiple=false;
    bool m_deleteImage=false,m_reorderPending=false,m_clipBusy=false,m_clipPropertyPending=false;
    KisNodeSP m_mouseNode,m_active;KisNodeList m_selected;QList<int> m_touches;
    QVector<KisNodeSP> m_nodes;QVector<bool> m_thumbnailReady;
    QElapsedTimer m_thumbnailClock;qint64 m_lastActiveThumbnailRefresh=0;
    QString m_signature="old-selection",m_structureSignature="tree",signature="new-selection",structure="tree";
    int reloads=0,rows=0,thumbnails=0;
    Manager *manager(){return &native;}bool allowsMultiple(){return multiple;}
    QString engineSignature(bool selection=true){return selection?signature:structure;}
    void reload(){++reloads;}void updateRows(){++rows;}void updateVisibleLayerThumbnails(){++thumbnails;}
    /* PRODUCTION */
};
static void check(bool ok,const char *message){if(!ok)qFatal("%s",message);}
int main(int argc,char **argv){QApplication app(argc,argv);Rail rail;rail.show();rail.m_thumbnailClock.start();
    KisNodeSP first(new QObject),second(new QObject);rail.m_nodes={first,second};rail.m_thumbnailReady={true,true};
    rail.m_active=first;rail.native.active=second;rail.native.selected={second};rail.refreshFromEngine();
    check(!rail.reloads && rail.rows==1 && rail.m_active==second && rail.m_selected==KisNodeList{second},"plain layer selection rebuilt rows or lost selection");
    check(!rail.m_thumbnailReady[0] && !rail.m_thumbnailReady[1] && rail.thumbnails==1,"selected layer previews were not invalidated locally");
    rail.signature="changed-tree";rail.structure="new-tree";rail.refreshFromEngine();
    check(rail.reloads==1,"changed hierarchy reused stale layer widgets");
    rail.structure="tree";rail.multiple=true;rail.refreshFromEngine();
    check(rail.reloads==2,"transform target changes bypassed native normalization");
    rail.multiple=false;rail.native.active=KisNodeSP(new QObject);rail.native.selected={rail.native.active};rail.refreshFromEngine();
    check(rail.reloads==3,"unknown active layer reused an old row");
    rail.m_reorderPending=true;rail.refreshFromEngine();check(rail.reloads==3,"pending reorder refreshed mid-transaction");
    qInfo("PASS: production layer selection reuses rows/previews, hierarchy/transform/unknown targets rebuild and pending reorder stays untouched");
}
'''.replace('    /* PRODUCTION */',method)
with tempfile.TemporaryDirectory() as directory:
    out=Path(directory);cpp=out/'layer_refresh.cpp';cpp.write_text(fixture)
    flags=subprocess.check_output(['pkg-config','--cflags','--libs','Qt5Widgets'],text=True).split()
    binary=out/'layer_refresh'
    subprocess.run(['c++','-std=c++17','-fPIC','-O1','-g','-I'+str(repo),str(cpp),'-o',str(binary),*flags],check=True)
    subprocess.run([str(binary)],env={**os.environ,'QT_QPA_PLATFORM':'offscreen'},check=True)
