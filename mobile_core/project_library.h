/* SPDX-License-Identifier: GPL-2.0-or-later */
#pragma once
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QStandardPaths>
#include <QUuid>
#include <QDateTime>
#include <algorithm>

// Project Save has one app-owned destination. Export/Save As remain explicit
// file operations; private recovery files are never project originals.
class MobileProjectLibrary final {
public:
    static QString directory() {
        const QString data=QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
        return data.isEmpty()?QString():QDir(data).filePath(QStringLiteral("projects"));
    }
    static QString allocate(const QString &title) {
        const QString root=directory();if(root.isEmpty())return {};
        QString name=title.simplified().left(80);
        for(int i=0;i<name.size();++i)if(!name[i].isLetterOrNumber() && name[i]!=QLatin1Char(' ') &&
            name[i]!=QLatin1Char('-') && name[i]!=QLatin1Char('_'))name[i]=QLatin1Char('_');
        if(name.isEmpty())name=QStringLiteral("Untitled");
        const QString folder=QDir(root).filePath(QUuid::createUuid().toString(QUuid::WithoutBraces));
        return QDir().mkpath(folder)?QDir(folder).filePath(name+QStringLiteral(".kra")):QString();
    }
    static QFileInfoList projects() {
        const QString root=directory();if(root.isEmpty())return {};
        QFileInfoList result;
        QDirIterator folders(root,QDir::Dirs|QDir::NoDotAndDotDot|QDir::NoSymLinks);
        while(folders.hasNext() && result.size()<20000) {
            folders.next();
            if(QUuid(folders.fileName()).isNull())continue;
            const auto files=QDir(folders.filePath()).entryInfoList(
                {QStringLiteral("*.kra")},QDir::Files|QDir::Readable|QDir::NoSymLinks);
            for(const auto &file:files)if(file.size()>0)result.append(file);
        }
        std::sort(result.begin(),result.end(),[](const QFileInfo &a,const QFileInfo &b){return a.lastModified()>b.lastModified();});
        return result;
    }
};
