# SPDX-License-Identifier: GPL-2.0-or-later
"""Compile the production layer pen/swipe methods against a small Qt rail."""
from pathlib import Path
import sys
source=Path('mobile_core/layer_workspace.h').read_text()
start=source.index('    void armMouseLayer(');end=source.index('    void showLayerDropPreview(',start)
motion=source[source.index('    void beginRailMotion('):source.index('    int verticalTileSize(',source.index('    void beginRailMotion('))]
out=Path(sys.argv[1]);out.write_text(r'''
#include <QApplication>
#include <QScrollArea>
#include <QScrollBar>
#include <QScroller>
#include <QToolButton>
#include <QSharedPointer>
#include <QElapsedTimer>
#include <QTimer>
#include <QTest>
#include "mobile_core/flick_motion.h"
using KisNodeSP=QSharedPointer<QObject>;
struct Rail:QWidget {
 QScrollArea area;QToolButton tile;QTimer timer;QTimer *m_edgeScrollTimer=&timer;
 bool m_clipBusy=false,m_reorderPending=false,m_mouseDown=false,m_mouseHeld=false,m_mouseMoved=false,m_mousePreviouslySelected=false,m_mouseScrolling=false,m_railStopTap=false,m_horizontalRail=false;
 KisNodeSP m_mouseNode,m_active;QPointer<QToolButton> m_mouseTile;QPoint m_mouseStart,m_mouseLast;
 quint64 m_mouseHoldGeneration=0;QList<int> m_touches;QElapsedTimer m_railClock;MobileFlickMotion::Tracker m_railMotion;
 int reorders=0,menus=0,suppressed=0;
 Rail(){area.resize(160,240);auto *body=new QWidget;body->resize(140,2000);area.setWidget(body);area.show();QTest::qWait(20);}
 QWidget *railViewport(){return area.viewport();}QScrollBar *railScrollBar(){return area.verticalScrollBar();}
 void suppressSyntheticClick(KisNodeSP){++suppressed;}void hideLayerDropPreview(){}
 void showLayerDropPreview(KisNodeSP,QPoint){}void moveCompactLayerAt(KisNodeSP,QPoint){++reorders;}void openHeldLayer(KisNodeSP){++menus;}
 /* PRODUCTION */
};
static void check(bool ok,const char *message){if(!ok)qFatal("%s",message);}
int main(int argc,char **argv){QApplication app(argc,argv);Rail rail;KisNodeSP node(new QObject);
 rail.armMouseLayer(node,&rail.tile,{50,210});QTest::qWait(20);rail.updateMouseLayer({50,150});QTest::qWait(20);rail.updateMouseLayer({50,90});
 check(rail.railScrollBar()->value()>0&&rail.m_mouseScrolling,"pen layer swipe did not scroll");
 const int before=rail.railScrollBar()->value();rail.finishMouseLayer();QTest::qWait(80);
 check(rail.railScrollBar()->value()>before,"layer flick lacks momentum");check(!rail.reorders&&!rail.menus,"layer swipe opened menu or reordered");
 QScroller::scroller(rail.railViewport())->stop();rail.armMouseLayer(node,&rail.tile,{50,100});QTest::qWait(470);check(rail.m_mouseHeld,"layer long hold no longer arms reorder");
 rail.updateMouseLayer({50,160});rail.finishMouseLayer();QTest::qWait(10);check(rail.reorders==1,"held layer drag did not reorder");
 check(rail.menus==0,"reorder opened menu");qInfo("PASS: production layer pen swipe, momentum, tap suppression and held reorder");}
'''.replace(' /* PRODUCTION */',motion+source[start:end]))
