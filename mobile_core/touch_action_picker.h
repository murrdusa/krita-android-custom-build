// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QDialog>
#include <QListWidget>
#include <QMenu>
#include <QPointer>
#include <QScopeGuard>
#include <QPushButton>
#include <QVBoxLayout>
#include <QTabBar>
#include <QSettings>

#include "touch_scroll.h"
#include "menu_page.h"

inline QAction *mobilePickAction(QWidget *parent,const QMenu &menu,QWidget *anchor=nullptr)
{
    if(!parent)return nullptr;
    const QPointer<QWidget> host(parent);
    // The parent may be destroyed during exec(); a stack child
    // must not be deleted by Qt's parent ownership machinery.
    QPointer<QDialog> dialog(new QDialog(parent));
    const auto cleanup=qScopeGuard([&dialog]() {delete dialog.data();});
    dialog->setWindowTitle(menu.title());
    MobileTouchScroll::styleMenuDialog(*dialog,QSize(320,440));
    auto *layout=new QVBoxLayout(dialog.data());
    auto *list=new QListWidget(dialog.data());
    MobileTouchScroll::configureList(list);
    QVector<QPointer<QAction>> actions;
    for(auto *action:menu.actions()) {
        if(!action || !action->isVisible() || action->isSeparator())continue;
        QString text=action->text();
        text.remove(QLatin1Char('&'));
        if(action->menu())text+=QStringLiteral("  ›");
        if(action->isCheckable())
            text=(action->isChecked()?QStringLiteral("✓  "):QStringLiteral("    "))+text;
        auto *item=new QListWidgetItem(action->icon(),text,list);
        item->setData(Qt::UserRole,actions.size());
        if(!action->isEnabled())item->setFlags(Qt::NoItemFlags);
        actions.append(action);
    }
    if(actions.isEmpty())return nullptr;
    layout->addWidget(list,1);
    new MobileMenuContent::ActionRows(list);
    auto *close=new QPushButton(QObject::tr("Cancel"),dialog.data());
    QObject::connect(close,&QPushButton::clicked,dialog.data(),&QDialog::reject);
    layout->addWidget(close);
    QPointer<QAction> selected;
    QObject::connect(list,&QListWidget::itemClicked,dialog.data(),[&](QListWidgetItem *item) {
        if(!item || !(item->flags()&Qt::ItemIsEnabled))return;
        selected=actions.value(item->data(Qt::UserRole).toInt());
        if(selected && selected->isEnabled())dialog->accept();
    });
    const QSize area=parent->window()->size();
    dialog->resize(qMin(320,qMax(1,area.width()-24)),
                  qMin(84+44*qMin(8,actions.size()),qMax(1,area.height()-24)));
    dialog->setMaximumSize((area-QSize(24,24)).expandedTo(QSize(1,1)));
    // styleMenuDialog sizes the content asynchronously. Recenter after
    // that resize so a long list cannot grow past the host's bottom edge.
    if(!anchor)QTimer::singleShot(0,dialog.data(),[dialog,host]() {
        if(!dialog || !host)return;
        auto *window=host->window();
        const QRect bounds(window->mapToGlobal(QPoint(0,0)),window->size());
        dialog->move(bounds.center()-QPoint(dialog->width()/2,dialog->height()/2));
    });
    const QPointer<QWidget> opener(anchor);
    const int result=anchor?MobileMenuPage::exec(*dialog,{host,opener,{},{}},QSize(320,440)):dialog->exec();
    if(!dialog || !host || result!=QDialog::Accepted ||
       !selected || !selected->isEnabled())return nullptr;
    if(auto *submenu=selected->menu())return mobilePickAction(host.data(),*submenu,opener);
    return selected.data();
}


// Contextual options use a compact list over the canvas. The QMenu
// supplies action metadata and can be destroyed as soon as this returns.
#include "transient_panel.h"
#include "menu_page.h"

inline MobileTransientPanel *mobileShowActionList(QWidget *host,QWidget *anchor,const QMenu &menu,
                                 QObject *receiver,std::function<void(const QVariant &)> picked,
                                 std::function<bool(const QVariant &)> keepOpen={})
{
    if(!host || !receiver || !picked ||
       MobileTransientPanel::closeForAnchor(host,anchor))return nullptr;
    auto *panel=new MobileTransientPanel(host);
    panel->setObjectName(QStringLiteral("mobileContextOptionList"));
    panel->setAccessibleName(menu.title());
    auto *layout=new QVBoxLayout(panel);
    layout->setContentsMargins(4,4,4,4);
    auto *list=new QListWidget(panel);
    const int rowHeight=qMax(40,list->fontMetrics().height()+12);
    list->setWordWrap(true);list->setTextElideMode(Qt::ElideNone);
    const int textWidth=qMax(60,qMin(300,host->width()-16)-48);int totalHeight=12;
    const auto rowSize=[list,textWidth,rowHeight](const QString &text){return QSize(0,qMax(rowHeight,list->fontMetrics().boundingRect(QRect(0,0,textWidth,10000),Qt::TextWordWrap,text).height()+12));};
    for(auto *action:menu.actions()) {
        if(!action->isVisible() || action->isSeparator())continue;
        if(action->property("mobileSectionHeading").toBool()) {
            auto *heading=new QListWidgetItem(action->text(),list);
            QFont font=heading->font();
            font.setBold(true);
            heading->setFont(font);
            heading->setForeground(QColor("#bfc9dc"));
            heading->setFlags(Qt::NoItemFlags);
            heading->setSizeHint(rowSize(heading->text()));totalHeight+=heading->sizeHint().height();
            continue;
        }
        auto *item=new QListWidgetItem(action->icon(),
            (action->isCheckable() && action->isChecked()?QStringLiteral("✓  "):QString())+
            QString(action->text()).remove(QLatin1Char('&'))+
            (action->menu()?QStringLiteral("  ›"):QString()),list);
        item->setData(Qt::UserRole,action->data());
        item->setSizeHint(rowSize(item->text()));totalHeight+=item->sizeHint().height();
        if(!action->isEnabled())item->setFlags(Qt::NoItemFlags);
    }
    if(!list->count()) {panel->deleteLater();return nullptr;}
    list->setProperty("mobileContentSizedList",true);
    list->setMaximumHeight(totalHeight);
    MobileTouchScroll::configureList(list);
    new MobileMenuContent::ActionRows(list);
    layout->addWidget(list);
    const QPointer<QObject> alive=receiver;
    QObject::connect(list,&QListWidget::itemClicked,panel,[panel,alive,picked,keepOpen](QListWidgetItem *item) {
        if(!alive || !item || !(item->flags()&Qt::ItemIsEnabled))return;
        const QVariant value=item->data(Qt::UserRole);
        if(!keepOpen || !keepOpen(value))panel->close();
        if(alive)QTimer::singleShot(0,alive.data(),[picked,value]() {picked(value);});
    });
    panel->anchorTo(anchor,QSize(300,totalHeight),true);
    panel->present();
    return panel;
}

// Expose native QAction trees through the same touch list as contextual menus.
inline void mobileShowMenu(QWidget *host,QWidget *anchor,QMenu *source,QVector<QPointer<QMenu>> history={})
{
    if(!host || !source || MobileTransientPanel::closeForAnchor(host,anchor))return;
    const QPointer<QWidget> root(host),opener(anchor);
    const QPointer<QMenu> menu(source);
    // Dynamic native menus populate their actions before presentation.
    Q_EMIT menu->aboutToShow();
    if(!root || !menu)return;
    QMenu rows(menu->title());
    if(!menu->title().isEmpty() && !menu->property("mobileMenuTabs").toBool()) {
        auto *heading=rows.addAction(menu->title());
        heading->setProperty("mobileSectionHeading",true);
    }
    if(!history.isEmpty())rows.addAction(QObject::tr("‹ Back"))->setData(-1);
    QVector<QPointer<QAction>> actions;
    for(auto *action:menu->actions()) {
        if(!action || !action->isVisible() || action->isSeparator())continue;
        auto *row=rows.addAction(action->icon(),action->text());
        row->setProperty("mobileSectionHeading",action->property("mobileSectionHeading"));
        row->setData(actions.size());
        row->setEnabled(action->isEnabled());
        row->setCheckable(action->isCheckable());
        row->setChecked(action->isChecked());
        if(action->menu())row->setText(row->text()+QStringLiteral("  ›"));
        actions.append(action);
    }
    if(actions.isEmpty() && history.isEmpty())return;
    auto *panel=mobileShowActionList(root,opener,rows,menu,[root,opener,menu,history,actions](const QVariant &value) mutable {
        if(!root || !root->isVisible())return;
        if(value.toInt()==-1) {
            if(!history.isEmpty()) {
                const auto previous=history.takeLast();
                if(previous)mobileShowMenu(root,opener,previous,history);
                else if(auto *main=root->findChild<QMenu*>(QStringLiteral("_mobileNativeSettingsMenu")))
                    mobileShowMenu(root,root->findChild<QWidget*>(QStringLiteral("_mobileNativeMoreButton")),main);
            }
            return;
        }
        const auto chosen=actions.value(value.toInt());
        if(!chosen || !chosen->isEnabled() || !chosen->isVisible())return;
        if(auto *submenu=chosen->menu()) {
            history.append(menu);
            mobileShowMenu(root,opener,submenu,history);
        } else {
            if(chosen->property("mobileSettingsPage").toBool())
                MobileMenuPage::pending()={root,opener,[root,opener,menu,history]() {
                    if(root && menu) {
                        auto *anchor=opener?opener.data():root->findChild<QWidget*>(QStringLiteral("_mobileNativeMoreButton"));
                        mobileShowMenu(root,anchor,menu,history);
                    }
                },{}};
            chosen->trigger();
        }
    },[actions](const QVariant &value) {
        const auto action=actions.value(value.toInt());
        return action && action->property("mobileKeepMenuOpen").toBool();
    });
    if(panel) {
        if(menu->property("mobileMenuTabs").toBool()) {
            const QPointer<QMenu> main=menu->objectName()==QStringLiteral("_mobileNativeToolsMenu")?
                qobject_cast<QMenu*>(menu->parent()):menu.data();
            const QPointer<QMenu> tools=main?main->findChild<QMenu*>(QStringLiteral("_mobileNativeToolsMenu")):nullptr;
            if(main && tools) {
                auto *tabs=new QTabBar(panel);tabs->setExpanding(true);tabs->setUsesScrollButtons(false);
                tabs->addTab(QObject::tr("Main"));tabs->addTab(QObject::tr("Tools"));
                tabs->setCurrentIndex(menu==tools?1:0);
                auto *list=panel->findChild<QListWidget*>();
                panel->anchorTo(opener,QSize(300,56+qMax(40,list->fontMetrics().height()+12)*list->count()),true);
                panel->reposition();
                if(auto *layout=qobject_cast<QVBoxLayout*>(panel->layout()))layout->insertWidget(0,tabs);
                QObject::connect(tabs,&QTabBar::currentChanged,panel,[root,opener,main,tools,panel](int index) {
                    if(!root || !main || !tools)return;
                    main->setProperty("mobileActiveTab",index);QSettings().setValue(QStringLiteral("MobileStudio/settingsMenuTab"),index);panel->close();
                    if(root)QTimer::singleShot(0,root,[root,opener,main,tools,index]() {
                        if(root && main && tools)mobileShowMenu(root,opener,index?tools.data():main.data());
                    });
                });
            }
        }
        panel->onRefresh=[panel,actions]() {
            auto *list=panel->findChild<QListWidget*>();if(!list)return;
            panel->raise(); // A newly shown floating widget must stay behind its settings menu.
            for(int i=0;i<list->count();++i) {
                auto *row=list->item(i);const int index=row->data(Qt::UserRole).toInt();
                if(!row->data(Qt::UserRole).isValid() || index<0)continue;
                const auto action=actions.value(index);
                row->setHidden(!action || !action->isVisible());
                if(!action)continue;
                row->setFlags(action->isEnabled()?Qt::ItemIsEnabled|Qt::ItemIsSelectable:Qt::NoItemFlags);
                row->setIcon(action->icon());
                row->setText((action->isCheckable() && action->isChecked()?QStringLiteral("✓  "):QString())+
                    QString(action->text()).remove(QLatin1Char('&'))+(action->menu()?QStringLiteral("  ›"):QString()));
            }
        };
        for(const auto &action:actions)if(action) {
            QObject::connect(action,&QAction::changed,panel,&MobileTransientPanel::requestRefresh);
            QObject::connect(action,&QObject::destroyed,panel,&MobileTransientPanel::requestRefresh);
        }
    }
}
