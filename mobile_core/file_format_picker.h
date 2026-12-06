/* SPDX-License-Identifier: GPL-2.0-or-later */
#pragma once
#include "menu_page.h"
#include "search_control.h"
#include <QListWidget>
namespace MobileFileFormatPicker {
using Formats=QList<QPair<QString,QString>>; // native MIME identifier and display label
inline QString choose(QWidget *host,QWidget *anchor,const Formats &formats,const QString &preferred,const QString &title) {
    if(!host || formats.isEmpty())return {};
    QPointer<QWidget> root=host;QDialog dialog;
    QObject::connect(host,&QObject::destroyed,&dialog,&QDialog::reject);
    dialog.setWindowTitle(title);MobileTouchScroll::styleMenuDialog(dialog,QSize(320,520));
    auto *layout=new QVBoxLayout(&dialog);layout->setContentsMargins(4,4,4,4);
    auto *search=new QLineEdit(&dialog);search->setPlaceholderText(QObject::tr("Search formats"));search->setClearButtonEnabled(true);
    layout->addWidget(MobileSearchControl::header(&dialog,search,title));layout->addWidget(search);
    auto *list=new QListWidget(&dialog);list->setObjectName(QStringLiteral("mobileFileFormats"));
    for(const auto &format:formats){auto *row=new QListWidgetItem(format.second,list);row->setData(Qt::UserRole,format.first);if(format.first==preferred)list->setCurrentItem(row);}
    MobileTouchScroll::configureList(list);new MobileMenuContent::ActionRows(list);layout->addWidget(list,1);
    QObject::connect(search,&QLineEdit::textChanged,list,[list](const QString &text){for(int i=0;i<list->count();++i){auto *row=list->item(i);row->setHidden(!row->text().contains(text,Qt::CaseInsensitive) && !row->data(Qt::UserRole).toString().contains(text,Qt::CaseInsensitive));}});
    auto *cancel=new QPushButton(QObject::tr("Cancel"),&dialog);layout->addWidget(cancel);
    QObject::connect(cancel,&QPushButton::clicked,&dialog,&QDialog::reject);
    QString selected;
    QObject::connect(list,&QListWidget::itemClicked,&dialog,[&](QListWidgetItem *row){selected=row->data(Qt::UserRole).toString();dialog.accept();});
    const int result=MobileMenuPage::exec(dialog,{root,anchor,{},{}},QSize(320,520));
    return root && result==QDialog::Accepted?selected:QString();
}
}
