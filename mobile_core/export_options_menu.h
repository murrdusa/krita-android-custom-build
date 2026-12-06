/* SPDX-License-Identifier: GPL-2.0-or-later */
#pragma once
#include "menu_page.h"
#include <QApplication>
#include <QTabWidget>
namespace MobileExportOptions {
// The caller retains the dialog until it has read the native plugin controls.
inline int exec(QDialog &dialog,QWidget *page,const QString &title) {
    QPointer<QWidget> anchor;
    for(auto *widget:QApplication::allWidgets())
        if(widget->objectName()==QStringLiteral("_mobileNativeMoreButton") && widget->isVisible()){anchor=widget;break;}
    QWidget *bar=anchor;while(bar && !bar->property("mobileCommandToolbar").toBool())bar=bar->parentWidget();
    QPointer<QWidget> host=bar?bar->parentWidget():nullptr;
    if(host)QObject::connect(host,&QObject::destroyed,&dialog,&QDialog::reject);
    dialog.setWindowTitle(title);dialog.setProperty("mobileExportAccepted",false);
    MobileTouchScroll::styleMenuDialog(dialog,QSize(320,520));
    auto *layout=new QVBoxLayout(&dialog);layout->setContentsMargins(4,4,4,4);
    auto *heading=new QLabel(title,&dialog);heading->setWordWrap(true);layout->addWidget(heading);
    for(auto *tabs:page->findChildren<QTabWidget*>())tabs->setTabBarAutoHide(true);
    layout->addWidget(page,1);
    auto *buttons=new QHBoxLayout;
    auto *cancel=new QPushButton(QObject::tr("Cancel"),&dialog);
    auto *confirm=new QPushButton(QObject::tr("Save"),&dialog);
    buttons->addWidget(cancel);buttons->addWidget(confirm);layout->addLayout(buttons);
    QObject::connect(cancel,&QPushButton::clicked,&dialog,&QDialog::reject);
    QObject::connect(confirm,&QPushButton::clicked,&dialog,[&dialog](){dialog.setProperty("mobileExportAccepted",true);dialog.accept();});
    const int result=MobileMenuPage::exec(dialog,{host,anchor,{},{}},QSize(320,520));
    return result==QDialog::Accepted && dialog.property("mobileExportAccepted").toBool()?QDialog::Accepted:QDialog::Rejected;
}
}
