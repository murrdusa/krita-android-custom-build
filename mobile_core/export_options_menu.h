/* SPDX-License-Identifier: GPL-2.0-or-later */
#pragma once
#include "menu_page.h"
#include <QApplication>
#include <QTabWidget>
#include <QGridLayout>
#include <QToolButton>
namespace MobileExportOptions {
inline void fitNativeRows(QWidget *page) {
    for(auto *grid:page->findChildren<QGridLayout*>()) {
        const int columns=grid->columnCount();
        const auto checks=grid->parentWidget()->findChildren<QCheckBox*>();
        for(auto *check:checks) {
            const int index=grid->indexOf(check);if(index<0)continue;
            int row,column,rowSpan,columnSpan;grid->getItemPosition(index,&row,&column,&rowSpan,&columnSpan);
            bool alone=true;
            for(int i=0;i<grid->count();++i)if(i!=index){int r,c,rs,cs;grid->getItemPosition(i,&r,&c,&rs,&cs);if(r<row+rowSpan && row<r+rs){alone=false;break;}}
            if(alone){grid->removeWidget(check);grid->addWidget(check,row,0,rowSpan,columns);}
        }
    }
    QPalette palette=page->palette();palette.setColor(QPalette::Window,QColor("#25262b"));page->setPalette(palette);page->setAutoFillBackground(true);
    for(auto *widget:page->findChildren<QWidget*>())if(widget->inherits("KisConfigWidget")){widget->setPalette(palette);widget->setAutoFillBackground(true);}
    for(auto *tabs:page->findChildren<QTabWidget*>()){tabs->setTabBarAutoHide(true);tabs->setStyleSheet(QStringLiteral("QTabWidget::pane{background:#25262b;border:0;}"));}
    for(auto *button:page->findChildren<QToolButton*>())if(button->inherits("KisPopupButton")) {
        button->setToolTip(button->text());button->setText(QObject::tr("Format compatibility details"));
    }
}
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
    fitNativeRows(page);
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
