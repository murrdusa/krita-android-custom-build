/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <QApplication>
#include <QVBoxLayout>
#include <QLineEdit>
#include <QListWidget>
#include <QTest>
#include "mobile_core/touch_scroll.h"
static void check(bool ok,const char *why){if(!ok)qFatal("%s",why);}
int main(int argc,char **argv){
    QApplication app(argc,argv);QWidget window;QVBoxLayout layout(&window);QLineEdit search;QListWidget rows;
    layout.addWidget(&search);layout.addWidget(&rows);window.resize(280,420);
    for(int i=0;i<100;++i)rows.addItem(QString("Brush %1 ").arg(i)+QString(80,'x'));
    MobileTouchScroll::configureList(&rows);window.show();window.activateWindow();QTest::qWait(40);
    search.setText("search");search.setFocus();search.selectAll();check(search.hasFocus(),"search focus fixture");
    check(!rows.testAttribute(Qt::WA_InputMethodEnabled)&&!rows.viewport()->testAttribute(Qt::WA_InputMethodEnabled),"list is still exposed as Android text input");
    rows.setEditTriggers(QAbstractItemView::NoEditTriggers);
    rows.item(4)->setFlags(rows.item(4)->flags()|Qt::ItemIsEditable);
    rows.setCurrentRow(4);
    QInputMethodQueryEvent listQuery(Qt::ImEnabled|Qt::ImAnchorPosition|Qt::ImCursorPosition);
    QApplication::sendEvent(&rows,&listQuery);
    check(!listQuery.value(Qt::ImEnabled).toBool(),"non-text brush rows accepted Android editing handles");
    QInputMethodQueryEvent editQuery(Qt::ImEnabled);QApplication::sendEvent(&search,&editQuery);
    check(editQuery.value(Qt::ImEnabled).toBool(),"real brush search lost text editing support");
    auto *device=QTest::createTouchDevice();auto *viewport=rows.viewport();int clicks=0;QObject::connect(&rows,&QListWidget::itemClicked,&window,[&](){++clicks;});
    const QPoint start(80,240),end(150,100);
    auto stream=QTest::touchEvent(window.windowHandle(),device,false);
    stream.press(0,viewport->mapTo(&window,start),window.windowHandle()).commit();
    check(!search.hasFocus()&&!search.hasSelectedText(),"swiping the brush list kept the Android text handle focused");
    stream.move(0,viewport->mapTo(&window,end),window.windowHandle()).commit();QTest::qWait(20);
    stream.release(0,viewport->mapTo(&window,end),window.windowHandle()).commit();QTest::qWait(40);
    auto *scroller=QScroller::scroller(viewport);scroller->stop();
    check(rows.verticalScrollBar()->value()>0 && rows.horizontalScrollBar()->value()==0 && clicks==0,"diagonal swipe scrolled sideways or activated a row");
    rows.verticalScrollBar()->setValue(0);
    const QPoint crossStart(50,150),crossEnd(200,150);
    stream.press(0,viewport->mapTo(&window,crossStart),window.windowHandle()).commit();
    stream.move(0,viewport->mapTo(&window,crossEnd),window.windowHandle()).commit();
    stream.release(0,viewport->mapTo(&window,crossEnd),window.windowHandle()).commit();QTest::qWait(30);scroller->stop();
    check(rows.horizontalScrollBar()->value()==0 && clicks==0,"cross-axis swipe activated a list item");
    const auto properties=scroller->scrollerProperties();
    check(properties.scrollMetric(QScrollerProperties::DragStartDistance).toReal()==0,"list still has a second drag threshold");
    qInfo("PASS: vertical-only list swipes, no accidental cross-axis taps and cleared Android text-input focus");
}