/* SPDX-License-Identifier: GPL-2.0-or-later */
#pragma once
#include <QPointer>
#include <QDoubleSpinBox>
#include <QSpinBox>
#include <QSlider>
#include <QString>
// A view of an existing native option, never a second tool configuration.
struct MobileToolParameter {
    QPointer<QWidget> source;
    QString label,unit;
    bool cubic=false;
    double low=0,high=1,value=0;
    bool read(QWidget *widget) {
        source=widget;
        if(auto *spin=qobject_cast<QDoubleSpinBox*>(widget)) {low=spin->minimum();high=spin->maximum();value=spin->value();}
        else if(auto *spin=qobject_cast<QSpinBox*>(widget)) {low=spin->minimum();high=spin->maximum();value=spin->value();}
        else if(auto *slider=qobject_cast<QSlider*>(widget)) {low=slider->minimum();high=slider->maximum();value=slider->value();}
        else {source=nullptr;return false;}
        return source->isEnabled();
    }
    void write(double next,bool final) const {
        if(!source || !source->isEnabled())return;
        if(auto *spin=qobject_cast<QDoubleSpinBox*>(source.data()))spin->setValue(next);
        else if(auto *spin=qobject_cast<QSpinBox*>(source.data()))spin->setValue(qRound(next));
        else if(auto *slider=qobject_cast<QSlider*>(source.data()))slider->setValue(qRound(next));
        if(final && source && qobject_cast<QAbstractSpinBox*>(source.data()))QMetaObject::invokeMethod(source.data(),"editingFinished",Qt::DirectConnection);
    }
};
