/* SPDX-License-Identifier: GPL-2.0-or-later */
#pragma once
#include <QWidget>
#include <QFormLayout>
#include <QLabel>
#include <QScrollArea>
#include <QEvent>
namespace MobileMenuContent {
inline void constrain(QFormLayout *form) {
    const auto *body=form->parentWidget();if(!body)return;
    const auto margins=form->contentsMargins();
    const int width=qMax(1,body->width()-margins.left()-margins.right());
    for(int row=0;row<form->rowCount();++row) {
        auto *item=form->itemAt(row,QFormLayout::LabelRole);
        auto *label=item?qobject_cast<QLabel*>(item->widget()):nullptr;
        if(label && label->maximumWidth()!=width)label->setMaximumWidth(width);
    }
}
class FormWidth final:public QObject {
    QFormLayout *m_form;
public:
    explicit FormWidth(QFormLayout *form):QObject(form),m_form(form) {
        setObjectName(QStringLiteral("_mobileFormWidth"));
        if(auto *body=form->parentWidget())body->installEventFilter(this);
    }
    bool eventFilter(QObject *,QEvent *event) override {
        if(event->type()==QEvent::Resize || event->type()==QEvent::Show || event->type()==QEvent::LayoutRequest)constrain(m_form);
        return false;
    }
};
inline void fit(QWidget *root) {
    if(!root)return;
    for(auto *form:root->findChildren<QFormLayout*>()) {
        form->setRowWrapPolicy(QFormLayout::WrapAllRows);
        form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        form->setFormAlignment(Qt::AlignLeft|Qt::AlignTop);
        form->setLabelAlignment(Qt::AlignLeft|Qt::AlignVCenter);
        form->setVerticalSpacing(6);
        if(!form->findChild<QObject*>(QStringLiteral("_mobileFormWidth"),Qt::FindDirectChildrenOnly))new FormWidth(form);
        for(int row=0;row<form->rowCount();++row) {
            auto *item=form->itemAt(row,QFormLayout::LabelRole);
            auto *label=item?qobject_cast<QLabel*>(item->widget()):nullptr;
            if(label){label->setWordWrap(true);label->setMinimumWidth(0);label->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Preferred);}
        }
        constrain(form);
    }
    for(auto *area:root->findChildren<QScrollArea*>())if(area->widgetResizable() && area->widget()) {
        area->widget()->setMinimumWidth(0);
        area->widget()->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    }
}
}
