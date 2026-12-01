/* SPDX-License-Identifier: GPL-2.0-or-later */
#pragma once
#include <QWidget>
#include <QFormLayout>
#include <QLabel>
#include <QScrollArea>
namespace MobileMenuContent {
inline void fit(QWidget *root) {
    if(!root)return;
    for(auto *form:root->findChildren<QFormLayout*>()) {
        form->setRowWrapPolicy(QFormLayout::WrapAllRows);
        form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        form->setFormAlignment(Qt::AlignLeft|Qt::AlignTop);
        form->setLabelAlignment(Qt::AlignLeft|Qt::AlignVCenter);
        form->setVerticalSpacing(6);
        for(int row=0;row<form->rowCount();++row) {
            auto *item=form->itemAt(row,QFormLayout::LabelRole);
            auto *label=item?qobject_cast<QLabel*>(item->widget()):nullptr;
            if(label){label->setWordWrap(true);label->setMinimumWidth(0);label->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Preferred);}
        }
    }
    for(auto *area:root->findChildren<QScrollArea*>())if(area->widgetResizable() && area->widget()) {
        area->widget()->setMinimumWidth(0);
        area->widget()->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    }
}
}
