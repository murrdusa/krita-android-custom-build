/* SPDX-License-Identifier: GPL-2.0-or-later */
#pragma once
#include <QFile>
#include <QFileInfo>
#include <QDir>
#include "native_document_path_policy.h"

class MobileProjectFileOperations final {
public:
    // Rename changes a filename, never a drawing's format or parent folder.
    static QString fileName(const QString &currentName,const QString &requested) {
        QString base=requested.trimmed();
        if(base.isEmpty() || base==QStringLiteral(".") || base==QStringLiteral("..") || base.size()>160)return {};
        for(const auto ch:base)if(ch.unicode()<32 || ch==QLatin1Char('/') || ch==QLatin1Char('\\'))return {};
        const QString suffix=QFileInfo(currentName).suffix();
        if(suffix.isEmpty())return {};
        const QString extension=QLatin1Char('.')+suffix;
        if(base.endsWith(extension,Qt::CaseInsensitive))base.chop(extension.size());
        if(base.trimmed().isEmpty() || base==QStringLiteral(".") || base==QStringLiteral(".."))return {};
        return base+extension;
    }
    static QString rename(const QString &path,const QString &currentName,const QString &requested) {
        const QString name=fileName(currentName,requested);if(name.isEmpty())return {};
#ifdef Q_OS_ANDROID
        if(MobileNativeDocumentPathPolicy::isProviderUri(path)) {
            const auto uri=QAndroidJniObject::fromString(path),title=QAndroidJniObject::fromString(name);
            return QAndroidJniObject::callStaticObjectMethod(
                "org/krita/android/MainActivity","tabletRenameProject",
                "(Ljava/lang/String;Ljava/lang/String;)Ljava/lang/String;",
                uri.object<jstring>(),title.object<jstring>()).toString();
        }
#endif
        const QString local=MobileNativeDocumentPathPolicy::localFilePath(path);
        const QFileInfo source(local);if(!source.isFile() || source.isSymLink())return {};
        const QString target=source.dir().filePath(name);
        if(target==source.absoluteFilePath())return target;
        // QFile::rename refuses an existing destination; artwork is never
        // replaced just because another project already has the new name.
        return QFile::rename(local,target)?target:QString();
    }
};
