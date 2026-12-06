/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <QApplication>
#include <QListWidget>
#include <QScrollArea>
#include <QStringListModel>
#include <QtTest/QTest>
#include <QtTest/qtesttouch.h>
#include "mobile_core/touch_scroll.h"

static void verify(bool pass,const char *message)
{
    if(!pass)qFatal("Mobile touch scroll: %s",message);
}

static void pointer(QWidget *target,QEvent::Type type,const QPoint &pos,
                    Qt::MouseEventSource source=Qt::MouseEventNotSynthesized)
{
    const auto button=type==QEvent::MouseMove?Qt::NoButton:Qt::LeftButton;
    const auto held=type==QEvent::MouseButtonRelease?Qt::NoButton:Qt::LeftButton;
    QMouseEvent event(type,pos,target->mapTo(target->window(),pos),
                      target->mapToGlobal(pos),button,held,Qt::NoModifier,source);
    QApplication::sendEvent(target,&event);
}

static void mouseTap(QWidget *target,const QPoint &pos,Qt::MouseEventSource source)
{
    pointer(target,QEvent::MouseButtonPress,pos,source);
    pointer(target,QEvent::MouseButtonRelease,pos,source);
}

static void pen(QWidget *target,QEvent::Type type,const QPoint &pos)
{
    const bool release=type==QEvent::TabletRelease;
    QTabletEvent event(type,pos,target->mapToGlobal(pos),
        QTabletEvent::Stylus,QTabletEvent::Pen,release?0:0.5,0,0,0,0,0,
        Qt::NoModifier,1,type==QEvent::TabletMove?Qt::NoButton:Qt::LeftButton,
        release?Qt::NoButton:Qt::LeftButton);
    QApplication::sendEvent(target,&event);
}

static void mouseSwipe(QWidget *target,const QPoint &start,Qt::MouseEventSource source)
{
    pointer(target,QEvent::MouseButtonPress,start,source);
    for(int y=15;y<=100;y+=15) {
        QTest::qWait(12);
        pointer(target,QEvent::MouseMove,start-QPoint(0,y),source);
    }
    pointer(target,QEvent::MouseButtonRelease,start-QPoint(0,100),source);
}

static void checkView(QListView &view,int &clicks)
{
    view.setViewMode(QListView::IconMode);
    view.setGridSize(QSize(68,62));
    view.setWrapping(true);
    view.setMovement(QListView::Static);
    view.resize(240,225);
    MobileTouchScroll::configureList(&view);
    view.show();
    QTest::qWait(35);
    auto *viewport=view.viewport();
    const auto tile=view.visualRect(view.model()->index(0,0)).center();
    QPoint swipeStart;
    for(int row=0;row<view.model()->rowCount();++row) {
        const auto center=view.visualRect(view.model()->index(row,0)).center();
        if(center.y()>130 && viewport->rect().contains(center)) {
            swipeStart=center;
            break;
        }
    }
    verify(view.indexAt(tile).isValid() && view.indexAt(swipeStart).isValid(),
           "fixture points must hit real items");

    const auto reset=[&]() {
        auto *scroller=QScroller::scroller(viewport);
        QTest::qWait(50);
        scroller->stop();
        verify(view.verticalScrollBar()->value()>0,"swipe did not scroll the item view");
        view.verticalScrollBar()->setValue(0);
    };
    for(auto source:{Qt::MouseEventNotSynthesized,Qt::MouseEventSynthesizedByQt,
                     Qt::MouseEventSynthesizedBySystem}) {
        const int before=clicks;
        pointer(viewport,QEvent::MouseButtonPress,tile,source);
        verify(clicks==before,"press activated an item before release");
        pointer(viewport,QEvent::MouseButtonRelease,tile,source);
        verify(clicks==before+1,"mouse or synthesized mouse tap did not click exactly once");
        mouseSwipe(viewport,swipeStart,source);
        verify(clicks==before+1,"mouse or synthesized mouse swipe activated an item");
        reset();
    }

    auto *device=QTest::createTouchDevice();
    const int before=clicks;
    QTest::touchEvent(view.windowHandle(),device).press(0,viewport->mapTo(&view,tile),view.windowHandle());
    pointer(viewport,QEvent::MouseButtonPress,tile,Qt::MouseEventSynthesizedBySystem);
    QTest::touchEvent(view.windowHandle(),device).release(0,viewport->mapTo(&view,tile),view.windowHandle());
    pointer(viewport,QEvent::MouseButtonRelease,tile,Qt::MouseEventSynthesizedBySystem);
    verify(clicks==before+1,"raw touch tap did not click exactly once");
    mouseTap(viewport,tile,Qt::MouseEventSynthesizedBySystem);
    verify(clicks==before+1,"Android-style duplicate mouse tap activated the item");

    QTest::touchEvent(view.windowHandle(),device).press(0,viewport->mapTo(&view,swipeStart),view.windowHandle());
    for(int y=15;y<=100;y+=15) {
        QTest::qWait(12);
        QTest::touchEvent(view.windowHandle(),device).move(0,viewport->mapTo(&view,swipeStart-QPoint(0,y)),view.windowHandle());
    }
    QTest::touchEvent(view.windowHandle(),device).release(0,viewport->mapTo(&view,swipeStart-QPoint(0,100)),view.windowHandle());
    verify(clicks==before+1,"raw touch swipe activated an item");
    reset();

    mouseTap(viewport,tile,Qt::MouseEventNotSynthesized);
    verify(clicks==before+2,"mouse tap after a raw swipe did not activate");
    pen(viewport,QEvent::TabletPress,tile);
    pen(viewport,QEvent::TabletRelease,tile);
    verify(clicks==before+3,"pen tap did not activate exactly once");
    mouseTap(viewport,tile,Qt::MouseEventSynthesizedBySystem);
    verify(clicks==before+3,"pen tap activated twice through synthesized mouse");
    pen(viewport,QEvent::TabletPress,swipeStart);
    for(int y=15;y<=100;y+=15) {
        QTest::qWait(12);
        pen(viewport,QEvent::TabletMove,swipeStart-QPoint(0,y));
    }
    pen(viewport,QEvent::TabletRelease,swipeStart-QPoint(0,100));
    verify(clicks==before+3,"pen swipe activated a brush");
    const int released=view.verticalScrollBar()->value();QTest::qWait(80);
    verify(view.verticalScrollBar()->value()>released,"pen momentum stopped on release");
    reset();
    int holds=0;
    MobileTouchScroll::configureList(&view,[&](const QModelIndex &index) {
        verify(index==view.indexAt(tile),"held a different item");
        ++holds;
    });
    QTest::qWait(210);
    pointer(viewport,QEvent::MouseButtonPress,tile);
    QTest::qWait(550);
    pointer(viewport,QEvent::MouseButtonRelease,tile);
    verify(holds==1 && clicks==before+3,"mouse hold did not suppress click");

    const auto mapped=viewport->mapTo(&view,tile);
    QTest::touchEvent(view.windowHandle(),device).press(0,mapped,view.windowHandle());
    QTest::qWait(550);
    QTest::touchEvent(view.windowHandle(),device).release(0,mapped,view.windowHandle());
    mouseTap(viewport,tile,Qt::MouseEventSynthesizedBySystem);
    verify(holds==2 && clicks==before+3,"touch hold or synthesized release activated item");
}

int main(int argc,char **argv)
{
    QApplication app(argc,argv);

    QScrollArea sheet;
    sheet.resize(240,200);
    auto *body=new QWidget;
    auto *layout=new QVBoxLayout(body);
    auto *action=new QPushButton(QStringLiteral("Layer options"),body);
    layout->addWidget(action);
    layout->addSpacing(500);
    sheet.setWidgetResizable(true);
    sheet.setWidget(body);
    MobileTouchScroll::configure(&sheet);
    sheet.show();
    QApplication::processEvents();
    int actions=0;
    QObject::connect(action,&QPushButton::clicked,&sheet,[&]() {++actions;});
    const auto start=action->rect().center();
    mouseTap(action,start,Qt::MouseEventNotSynthesized);
    verify(actions==1,"stationary tap did not activate the sheet action once");
    mouseSwipe(action,start,Qt::MouseEventNotSynthesized);
    verify(actions==1 && sheet.verticalScrollBar()->value()>0,"sheet swipe regressed");
    sheet.verticalScrollBar()->setValue(0);
    sheet.setProperty("_mobileScrollGaps",true);
    const auto gap=sheet.viewport()->rect().center();
    mouseSwipe(sheet.viewport(),gap,Qt::MouseEventSynthesizedBySystem);
    verify(actions==1 && sheet.verticalScrollBar()->value()>0,
           "pen-generated drag on a menu gap did not scroll");
    sheet.verticalScrollBar()->setValue(0);
    pointer(action,QEvent::MouseButtonPress,start);
    QEvent deactivate(QEvent::ApplicationDeactivate);
    QApplication::sendEvent(&app,&deactivate);
    pointer(action,QEvent::MouseButtonRelease,start);
    verify(actions==1,"interrupted menu press activated on release");
    mouseTap(action,start,Qt::MouseEventNotSynthesized);
    verify(actions==2,"tap after interrupted menu press was lost");
    sheet.hide();

    QScrollArea horizontal;
    horizontal.resize(240,180);
    auto *wide=new QWidget;
    wide->resize(800,100);
    horizontal.setWidget(wide);
    MobileTouchScroll::configure(&horizontal);
    MobileTouchScroll::restrictAxis(&horizontal,Qt::Horizontal);
    horizontal.setProperty("_mobileScrollGaps",true);
    horizontal.show();
    QTest::qWait(30);
    verify(horizontal.horizontalScrollBar()->maximum()>0,"horizontal fixture must overflow");
    const QPoint penStart(180,50);
    pen(horizontal.viewport(),QEvent::TabletPress,penStart);
    pen(horizontal.viewport(),QEvent::TabletMove,penStart-QPoint(100,0));
    pen(horizontal.viewport(),QEvent::TabletRelease,penStart-QPoint(100,0));
    verify(horizontal.horizontalScrollBar()->value()>0 && horizontal.verticalScrollBar()->value()==0,
           "horizontal pen gap drag used the wrong axis");
    horizontal.hide();

    QStringList names;
    for(int i=0;i<40;++i)names.append(QString::number(i));
    QListWidget projects;
    projects.addItems(names);
    int projectClicks=0;
    QObject::connect(&projects,&QListWidget::itemClicked,&projects,[&]() {++projectClicks;});
    checkView(projects,projectClicks);
    projects.hide();

    QStringListModel presets(names);
    QListView brushes;
    brushes.setModel(&presets);
    int presetClicks=0;
    QObject::connect(&brushes,&QListView::clicked,&brushes,[&]() {++presetClicks;});
    checkView(brushes,presetClicks);

    // Interrupting a fling can synchronously tear down the pointer filter
    // through a QScroller state listener, before the press handler returns.
    auto *viewport=brushes.viewport();
    QPointer<QObject> filter=viewport->findChild<QObject*>(
        QStringLiteral("_mobileItemViewPointer"),Qt::FindDirectChildrenOnly);
    auto *scroller=QScroller::scroller(viewport);
    brushes.verticalScrollBar()->setValue(0);
    scroller->scrollTo(QPointF(0,100),1000);
    verify(filter && scroller->state()==QScroller::Scrolling,"fixture must start a fling");
    const auto teardown=QObject::connect(scroller,&QScroller::stateChanged,&brushes,
        [&filter](QScroller::State state) {
            if(state==QScroller::Inactive)delete filter.data();
        });
    const auto tile=brushes.visualRect(presets.index(0,0)).center();
    const int before=presetClicks;
    pointer(viewport,QEvent::MouseButtonPress,tile);
    QObject::disconnect(teardown);
    verify(!filter,"press interrupting a fling must survive filter teardown");
    verify(presetClicks==before,"interrupting a fling must not activate a brush on press");

    // The touch combo popup defers scrolling to the initial selection.
    // Resetting its model during that event-loop turn must invalidate
    // the captured row instead of letting the popup scroll a stale index.
    QStringListModel changing(names);
    const QPersistentModelIndex initial(changing.index(12,0));
    verify(initial.isValid(),"combo index fixture starts valid");
    changing.setStringList({QStringLiteral("replacement")});
    verify(!initial.isValid(),"combo initial index invalidates on model reset");

    // A scrollbar listener can synchronously destroy the application
    // pointer filter while it is handling a drag. The subsequent access
    // to the second scrollbar or replay state must not touch that filter.
    QScrollArea teardownSheet;
    teardownSheet.resize(240,180);
    auto *teardownBody=new QWidget;
    auto *teardownLayout=new QVBoxLayout(teardownBody);
    auto *teardownAction=new QPushButton(QStringLiteral("Scroll control"),teardownBody);
    teardownLayout->addWidget(teardownAction);
    teardownLayout->addSpacing(500);
    teardownSheet.setWidgetResizable(true);
    teardownSheet.setWidget(teardownBody);
    MobileTouchScroll::configure(&teardownSheet);
    teardownSheet.show();
    QApplication::processEvents();
    QPointer<MobileTouchScroll::MenuPointerFilter> menuFilter;
    for(QObject *child:app.children()) {
        if(auto *candidate=dynamic_cast<MobileTouchScroll::MenuPointerFilter*>(child)) {
            menuFilter=candidate;
            break;
        }
    }
    verify(menuFilter && teardownSheet.verticalScrollBar()->maximum()>0,
           "teardown fixture needs a live filter and vertical scroll range");
    QObject::connect(teardownSheet.verticalScrollBar(),&QScrollBar::valueChanged,
        &teardownSheet,[&](int value) {
            if(value>0)delete menuFilter.data();
        });
    const QPoint startPoint=teardownAction->rect().center();
    pointer(teardownAction,QEvent::MouseButtonPress,startPoint);
    pointer(teardownAction,QEvent::MouseMove,startPoint-QPoint(0,75));
    verify(!menuFilter,"scrollbar callback must be allowed to destroy the active touch filter");
}
