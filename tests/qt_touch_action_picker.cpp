// SPDX-License-Identifier: GPL-2.0-or-later
#include "mobile_core/touch_action_picker.h"

int main(int argc,char **argv)
{
    QApplication app(argc,argv);
    QWidget window;
    window.resize(360,600);
    window.show();
    QMenu menu(QStringLiteral("Layers"));
    menu.addAction(QStringLiteral("Disabled"))->setEnabled(false);
    auto *submenu=menu.addMenu(QStringLiteral("Masks"));
    auto *mask=submenu->addAction(QStringLiteral("Filter mask"));
    QTimer click;
    int phase=0;
    QObject::connect(&click,&QTimer::timeout,&window,[&]() {
        auto *dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());
        auto *list=dialog?dialog->findChild<QListWidget*>():nullptr;
        if(!list)return;
        const int row=phase==1?1:0;
        ++phase;
        const QPoint pos=list->visualItemRect(list->item(row)).center();
        QMouseEvent press(QEvent::MouseButtonPress,pos,Qt::LeftButton,Qt::LeftButton,Qt::NoModifier);
        QMouseEvent release(QEvent::MouseButtonRelease,pos,Qt::LeftButton,Qt::NoButton,Qt::NoModifier);
        QApplication::sendEvent(list->viewport(),&press);
        QApplication::sendEvent(list->viewport(),&release);
    });
    QTimer::singleShot(2000,&window,[]() {
        if(auto *dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget()))dialog->reject();
    });
    click.start(80);
    if(mobilePickAction(&window,menu)!=mask || phase!=3)return 1;
    click.stop();

    // A long modal action list must stay inside the host after the
    // deferred content-sizing pass, with its last action reachable.
    window.resize(350,360);
    QMenu longMenu(QStringLiteral("More layer options"));
    QAction *last=nullptr;
    for(int i=0;i<24;++i)
        last=longMenu.addAction(QStringLiteral("Layer action %1").arg(i));
    bool bounded=false;
    bool scrollable=false;
    QTimer::singleShot(120,&window,[&]() {
        auto *dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());
        auto *list=dialog?dialog->findChild<QListWidget*>():nullptr;
        if(!list)return;
        const QRect bounds(window.mapToGlobal(QPoint(0,0)),window.size());
        bounded=bounds.contains(QRect(dialog->mapToGlobal(QPoint(0,0)),dialog->size()));
        scrollable=list->verticalScrollBar()->maximum()>0;
        auto *item=list->item(list->count()-1);
        list->scrollToItem(item,QAbstractItemView::PositionAtBottom);
        const QPoint pos=list->visualItemRect(item).center();
        QMouseEvent press(QEvent::MouseButtonPress,pos,Qt::LeftButton,Qt::LeftButton,Qt::NoModifier);
        QMouseEvent release(QEvent::MouseButtonRelease,pos,Qt::LeftButton,Qt::NoButton,Qt::NoModifier);
        QApplication::sendEvent(list->viewport(),&press);
        QApplication::sendEvent(list->viewport(),&release);
    });
    if(mobilePickAction(&window,longMenu)!=last || !bounded || !scrollable)return 8;
    window.resize(360,600);

    QWidget anchor(&window);
    anchor.setGeometry(100,50,80,40);
    anchor.show();
    QVariant picked;
    int calls=0;
    {
        QMenu options(QStringLiteral("Sample mode"));
        options.addAction(QStringLiteral("Disabled"))->setEnabled(false);
        options.addAction(QStringLiteral("Current layer"))->setData(42);
        mobileShowActionList(&window,&anchor,options,&window,[&](const QVariant &value) {
            ++calls;
            picked=value;
        });
    }
    auto *panel=window.findChild<QFrame*>(QStringLiteral("mobileContextOptionList"));
    auto *list=panel?panel->findChild<QListWidget*>():nullptr;
    if(!list || !panel->isVisible() || list->count()!=2)return 2;
    const auto tap=[list](int row) {
        const QPoint pos=list->visualItemRect(list->item(row)).center();
        QMouseEvent press(QEvent::MouseButtonPress,pos,Qt::LeftButton,Qt::LeftButton,Qt::NoModifier);
        QMouseEvent release(QEvent::MouseButtonRelease,pos,Qt::LeftButton,Qt::NoButton,Qt::NoModifier);
        QApplication::sendEvent(list->viewport(),&press);
        QApplication::sendEvent(list->viewport(),&release);
    };
    tap(0);
    if(!panel->isVisible() || calls)return 3;
    tap(1);
    if(panel->isVisible())return 4;
    QCoreApplication::processEvents();
    if(calls!=1 || picked.toInt()!=42)return 5;

    QMenu settings;
    for(int i=0;i<14;++i)
        settings.addAction(QStringLiteral("Setting %1").arg(i));
    window.resize(750,900);
    auto *tall=mobileShowActionList(&window,&anchor,settings,&window,[](const QVariant &) {});
    QCoreApplication::processEvents();
    auto *items=tall->findChild<QListWidget*>();
    if(tall->height()<=430 || items->sizeHintForRow(0)<40 ||
       items->verticalScrollBar()->maximum()!=0)return 6;

    window.resize(350,360);
    QCoreApplication::processEvents();
    return window.rect().contains(tall->geometry()) &&
           items->verticalScrollBar()->maximum()>0?0:7;
}
