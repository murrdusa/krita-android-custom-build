/* SPDX-License-Identifier: GPL-2.0-or-later */
#pragma once
#include <QCoreApplication>
#include <QPointer>
#include <QSettings>
#include <QTimer>
#include <QVariantMap>
namespace MobileBrushCapabilityCache {
// Derived flags are reusable only for the exact resource contents. Dirty
// in-memory presets bypass this store in the native brush workspace.
class Store final : public QObject {
public:
    explicit Store(QObject *parent):QObject(parent),values(QSettings().value(key()).toMap()) {
        save.setSingleShot(true);save.setInterval(1000);
        connect(&save,&QTimer::timeout,this,[this]() {flush();});
    }
    static QString key(){return QStringLiteral("MobileStudio/brushCapabilityCacheV1");}
    bool lookup(const QString &digest,int &flags) const {
        if(digest.isEmpty() || !values.contains(digest))return false;
        flags=values.value(digest).toInt();return true;
    }
    void insert(const QString &digest,int flags) {
        if(digest.isEmpty() || values.value(digest,-1).toInt()==flags)return;
        values.insert(digest,flags);dirty=true;if(!save.isActive())save.start();
    }
    void flush(){if(dirty){QSettings().setValue(key(),values);dirty=false;}}
    QVariantMap values;
    QTimer save;
    bool dirty=false;
};
inline Store &store() {
    static QPointer<Store> value;
    if(!value)value=new Store(QCoreApplication::instance());
    return *value;
}
}
