/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Completed native KRA saves in app-private storage, including Android
 * document providers. Unsaved edits are handled by private draft recovery.
 */
#pragma once
#include <QSettings>
#include <atomic>
#include <algorithm>
#include <QRegularExpression>
#ifdef Q_OS_ANDROID
#include <QAndroidJniObject>
#endif

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QMutex>
#include <QMutexLocker>
#include <QSaveFile>
#include <QHash>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QString>
#include <QStringList>
#include <QThreadPool>
#include <QUuid>
#include <QVector>
#include <QUrl>

class MobileSavedVersionArchive final
{
public:
    struct Version {
        QString path;
        QDateTime createdUtc;
        qint64 bytes=0;
    };
    static constexpr int maxVersions() {return 12;}
    static constexpr qint64 maxBytes() {return 512LL*1024*1024;}

    static bool isProviderUri(const QString &source)
    {
        return source.startsWith(QStringLiteral("content://"),Qt::CaseInsensitive);
    }

    // A local file URL and its filesystem path are the same saved
    // drawing. Unlike content://, file:// must be decoded before QFile
    // operations and version-history identity hashing.
    static QString localSourcePath(const QString &source)
    {
        if(!source.startsWith(QStringLiteral("file:"),Qt::CaseInsensitive))
            return source;
        const QUrl url(source);
        return url.isValid() && url.isLocalFile() &&
               (url.host().isEmpty() ||
                url.host().compare(QStringLiteral("localhost"),Qt::CaseInsensitive)==0)?
            url.toLocalFile():QString();
    }

    static bool isKritaProjectName(const QString &name)
    {
        static const QRegularExpression extension(
            QStringLiteral(R"(\.kr[az](?: \(\d+\))?$)"),
            QRegularExpression::CaseInsensitiveOption);
        return extension.match(name).hasMatch();
    }

    static QString projectName(const QString &path)
    {
#ifdef Q_OS_ANDROID
        if(isProviderUri(path)) {
            const auto uri=QAndroidJniObject::fromString(path);
            const auto name=QAndroidJniObject::callStaticObjectMethod(
                "org/krita/android/MainActivity","tabletProjectName",
                "(Ljava/lang/String;)Ljava/lang/String;",uri.object<jstring>()).toString();
            if(!name.isEmpty())return name;
        }
#endif
        return QFileInfo(localSourcePath(path)).fileName();
    }

    static qint64 projectModified(const QString &path)
    {
#ifdef Q_OS_ANDROID
        if(isProviderUri(path)) {
            const auto uri=QAndroidJniObject::fromString(path);
            return QAndroidJniObject::callStaticMethod<jlong>(
                "org/krita/android/MainActivity","tabletProjectModified","(Ljava/lang/String;)J",
                uri.object<jstring>());
        }
#endif
        return QFileInfo(localSourcePath(path)).lastModified().toMSecsSinceEpoch();
    }

    static QVariantMap previewRevisions()
    {
        return QSettings().value(QStringLiteral("MobileStudio/savedPreviewRevisions")).toMap();
    }

    static void recordPreviewRevision(const QString &path)
    {
        const QString identity=canonicalIdentity(path);
        if(identity.isEmpty())return;
        auto revisions=previewRevisions();
        revisions.insert(identity,QDateTime::currentMSecsSinceEpoch());
        // A restored settings map may greatly exceed the normal cap.
        // Repeated min_element/removal is quadratic for large backlogs
        // and can freeze the drawing UI during Save. Select the newest
        // 128 in one sort; preserve deterministic ordering on ties.
        if(revisions.size()>128) {
            QVector<QPair<QString,qint64>> ranked;
            ranked.reserve(revisions.size());
            for(auto it=revisions.cbegin();it!=revisions.cend();++it)
                ranked.append(qMakePair(it.key(),it.value().toLongLong()));
            std::sort(ranked.begin(),ranked.end(),
                [](const QPair<QString,qint64> &a,
                   const QPair<QString,qint64> &b) {
                    return a.second==b.second?a.first>b.first:
                        a.second>b.second;
                });
            QVariantMap trimmed;
            for(int i=0;i<128;++i)
                trimmed.insert(ranked.at(i).first,
                               revisions.value(ranked.at(i).first));
            revisions.swap(trimmed);
        }
        QSettings().setValue(QStringLiteral("MobileStudio/savedPreviewRevisions"),revisions);
    }

    static QString primaryStorageRoot() {
        static const QString root=[]() {
#ifdef Q_OS_ANDROID
            const auto folder=QAndroidJniObject::callStaticObjectMethod(
                "android/os/Environment","getExternalStorageDirectory","()Ljava/io/File;");
            if(folder.isValid())return folder.callObjectMethod("getAbsolutePath","()Ljava/lang/String;").toString();
#endif
            return QStringLiteral("/storage/emulated/0");
        }();
        return root;
    }

    // Normalizes file and provider identities so that different access methods
    // (such as Android SAF folder tree grants vs direct document URIs) map to
    // the same underlying document and project version history.
    static QString canonicalIdentity(const QString &source)
    {
        if(source.isEmpty())return {};
        if(!isProviderUri(source)) {
            const QString local=localSourcePath(source);
            if(local.isEmpty())return {};
            const QFileInfo file(local);
            if(!isKritaProjectName(file.fileName()))return {};
            const QString canonical=file.canonicalFilePath();
            if(!canonical.isEmpty())return QDir::cleanPath(canonical);
            // A not-yet-existing Save As target may reside below a
            // symlinked folder. Resolve its closest existing ancestor
            // before hashing the version-history identity, so the alias
            // and real path do not split the history into two folders.
            QFileInfo parent(file.absoluteFilePath());
            QStringList tail;
            while(!parent.exists()) {
                tail.prepend(parent.fileName());
                const QString next=parent.absolutePath();
                if(next==parent.absoluteFilePath())break;
                parent.setFile(next);
            }
            QString base=parent.canonicalFilePath();
            if(base.isEmpty())base=parent.absoluteFilePath();
            for(const QString &part:tail)
                base=QDir(base).filePath(part);
            return QDir::cleanPath(base);
        }
        // DocumentsContract identifies a document by its authority and
        // encoded document ID. Query parameters and URI fragments are
        // not part of that identity and can vary with a picker grant.
        QString documentUri=source;
        const int fragment=documentUri.indexOf(QLatin1Char('#'));
        if(fragment>=0)documentUri.truncate(fragment);
        const int query=documentUri.indexOf(QLatin1Char('?'));
        if(query>=0)documentUri.truncate(query);
        constexpr int schemeLength=10; // "content://"
        const int slash=documentUri.indexOf(QLatin1Char('/'),schemeLength);
        if(slash==-1)return documentUri.toLower();
        const QString authority=documentUri.mid(schemeLength,slash-schemeLength).toLower();
        const QString path=documentUri.mid(slash);
        // A shared-storage document can arrive from the system picker and
        // from our filesystem scan. They are one project, not two gallery
        // entries with separate recovery histories. Map only Android's known
        // primary-storage provider, never an arbitrary provider/cloud URI.
        if(authority==QStringLiteral("com.android.externalstorage.documents")) {
            const int marker=path.indexOf(QStringLiteral("/document/"));
            if(marker>=0) {
                const QString id=QUrl::fromPercentEncoding(path.mid(marker+10).toUtf8());
                if(id.startsWith(QStringLiteral("primary:"))) {
                    const QString relative=id.mid(8);
                    if(!relative.isEmpty() && !relative.startsWith(QLatin1Char('/')) &&
                       !relative.split(QLatin1Char('/')).contains(QStringLiteral(".."))) {
                        const QString root=primaryStorageRoot();
                        if(!root.isEmpty()) {
                            const QString identity=canonicalIdentity(QDir(root).filePath(relative));
                            if(!identity.isEmpty())return identity;
                        }
                    }
                }
            }
        }
        // Android DocumentsContract: tree document URIs have the form:
        // /tree/<treeDocumentId>/document/<documentId>
        // Direct document URIs have the form:
        // /document/<documentId>
        // Both refer to the exact same underlying document (authority + documentId).
        if(path.startsWith(QStringLiteral("/tree/"))) {
            const int docIndex=path.indexOf(QStringLiteral("/document/"),6);
            if(docIndex!=-1) {
                return QStringLiteral("content://")+authority+path.mid(docIndex);
            }
        }
        return QStringLiteral("content://")+authority+path;
    }

    // Never resolve an unavailable Android AppDataLocation through
    // QDir(""), which otherwise turns the private archive root into
    // a path relative to the process working directory.
    static QString privateVersionRoot(const QString &appData)
    {
        return appData.isEmpty()?QString():
            QDir(appData).filePath(QStringLiteral("saved-versions"));
    }

    static QString folderFor(const QString &source,
                             const QString &rootOverride=QString())
    {
        if(source.isEmpty())return {};
        const QString identity=canonicalIdentity(source);
        if(identity.isEmpty())return {};
        const QString base=rootOverride.isEmpty()?
            privateVersionRoot(QStandardPaths::writableLocation(
                QStandardPaths::AppDataLocation)):rootOverride;
        if(base.isEmpty())return {};
        const QString digest=QString::fromLatin1(QCryptographicHash::hash(
            identity.toUtf8(),QCryptographicHash::Sha256).toHex());
        const QString canonicalFolder=QDir(base).filePath(digest);
        QStringList previousIdentities{source};
        // Earlier versions keyed primary-storage history by its direct SAF
        // URI. Preserve that history even when the gallery opens a local path.
        const QString primaryPrefix=primaryStorageRoot()+QLatin1Char('/');
        if(identity.startsWith(primaryPrefix)) {
            const QString id=QStringLiteral("primary:")+identity.mid(primaryPrefix.size());
            previousIdentities.append(QStringLiteral("content://com.android.externalstorage.documents/document/")+
                QString::fromLatin1(QUrl::toPercentEncoding(id)));
        }
        for(const QString &previous:previousIdentities)if(previous!=identity) {
            const QString legacyDigest=QString::fromLatin1(QCryptographicHash::hash(
                previous.toUtf8(),QCryptographicHash::Sha256).toHex());
            const QString legacyFolder=QDir(base).filePath(legacyDigest);
            if(legacyFolder!=canonicalFolder && QDir(legacyFolder).exists()) {
                migrateFolder(legacyFolder,canonicalFolder);
            }
        }
        return canonicalFolder;
    }

    static QVector<Version> list(const QString &source,
                                const QString &rootOverride=QString())
    {
        // Keep the version browser's file list consistent with concurrent
        // background checkpoint commits and retention cleanup.
        QMutexLocker guard(&lock());
        return scan(folderFor(source,rootOverride));
    }

    // Version History is a UI browser, not the retention owner. A crash
    // before pruning can leave thousands of versions; do not allocate
    // a row or metadata entry for every old archive just to show the
    // most recent 256. No historical files are removed by this query.
    static QVector<Version> listForBrowser(
        const QString &source,const QString &rootOverride=QString(),
        const std::atomic_bool *cancelled=nullptr)
    {
        if(cancelled && cancelled->load(std::memory_order_relaxed))return {};
        QMutexLocker guard(&lock());
        const QString folder=folderFor(source,rootOverride);
        QVector<Version> recent;
        if(folder.isEmpty() ||
           (cancelled && cancelled->load(std::memory_order_relaxed)))return recent;
        constexpr int displayLimit=256;
        recent.reserve(displayLimit);
        const auto newer=[](const Version &a,const Version &b) {
            return a.path>b.path;
        };
        QDirIterator files(folder,{QStringLiteral("*.kra")},
                           QDir::Files|QDir::Readable|QDir::NoSymLinks);
        while(files.hasNext()) {
            // Closing the modal dialog must not keep scanning a huge
            // damaged history folder or holding the archive I/O lock.
            if(cancelled && cancelled->load(std::memory_order_relaxed))
                return {};
            files.next();
            const QFileInfo info=files.fileInfo();
            if(info.size()<=0)continue;
            Version version{info.absoluteFilePath(),
                            info.lastModified().toUTC(),info.size()};
            if(recent.size()<displayLimit) {
                recent.append(std::move(version));
                std::push_heap(recent.begin(),recent.end(),newer);
            } else if(newer(version,recent.front())) {
                std::pop_heap(recent.begin(),recent.end(),newer);
                recent.last()=std::move(version);
                std::push_heap(recent.begin(),recent.end(),newer);
            }
        }
        if(cancelled && cancelled->load(std::memory_order_relaxed))return {};
        std::sort(recent.begin(),recent.end(),newer);
        return recent;
    }

    // Also archive the completed private KRA autosave under the original
    // project's identity (or under the private draft path if unsaved).
    // This does not modify the original project or its autosave file.
    static bool snapshotFrom(const QString &source,const QString &identity,
                             const QString &rootOverride=QString(),
                             qint64 minGapMs=0)
    {
        QMutexLocker guard(&lock());
        const QString folder=folderFor(identity,rootOverride);
        if(folder.isEmpty())return false;
        // Check the source before acknowledging a rate-limited request.
        // A draft explicitly discarded or removed after its last archive
        // must never be reported as successfully checkpointed.
        constexpr qint64 copyLimit=8LL*1024*1024*1024;
        const bool provider=isProviderUri(source);
        const QString sourceFile=provider?source:localSourcePath(source);
        if(sourceFile.isEmpty())return false;
        QFileInfo original;
        if(!provider) {
            original.setFile(sourceFile);
            if(!original.isFile() || original.isSymLink())return false;
        }
        QFile input(sourceFile);
        if(!input.open(QIODevice::ReadOnly) ||
           input.peek(4)!=QByteArray::fromHex("504b0304"))return false;
        const qint64 expected=provider?input.size():original.size();
        if(expected<=0 || expected>copyLimit)return false;
        if(minGapMs>0) {
            const auto versions=scan(folder,1);
            if(!versions.isEmpty()) {
                const Version &recent=versions.first();
                const qint64 elapsed=recent.createdUtc.msecsTo(
                    QDateTime::currentDateTimeUtc());
                // Rate-limit only against a complete, parseable archive
                // pair. A missing/corrupt SHA sidecar or replaced KRA
                // must not suppress a fresh recoverable checkpoint.
                if(elapsed>=0 && elapsed<minGapMs &&
                   hasPublishedCheckpoint(recent))return true;
            }
        }
        if(!QDir().mkpath(folder))return false;
        const QStorageInfo disk(folder);
        if(disk.isValid() && disk.isReady() &&
           disk.bytesAvailable()>=0 &&
           disk.bytesAvailable()<qMax(qint64(0),expected)+16LL*1024*1024)
            return false;
        const QDateTime before=original.lastModified();
        const QString stem=QDateTime::currentDateTimeUtc().toString(
            QStringLiteral("yyyyMMddTHHmmsszzz"))+QStringLiteral("-")+
            QUuid::createUuid().toString(QUuid::WithoutBraces);
        const QString target=QDir(folder).filePath(stem+QStringLiteral(".kra"));
        QSaveFile output(target);
        if(!output.open(QIODevice::WriteOnly))return false;

        QCryptographicHash hash(QCryptographicHash::Sha256);
        qint64 copied=0;
        QByteArray block(256*1024,Qt::Uninitialized);
        qint64 length=0;
        while((length=input.read(block.data(),block.size()))>0) {
            // A file can grow after its initial size check. Do not fill
            // app storage copying newly appended bytes that would fail
            // the final exact-length validation anyway.
            if(length>expected-copied || length>copyLimit-copied)
                return false;
            copied+=length;
            if(output.write(block.constData(),length)!=length)return false;
            hash.addData(block.constData(),length);
        }
        if(length<0 || (expected>0 && copied!=expected))return false;
        if(!provider) {
            original.refresh();
            if(original.size()!=expected || original.lastModified()!=before)
                return false;
        }
        const QByteArray sha=hash.result().toHex();
        const auto previous=scan(folder,1);
        if(!previous.isEmpty() && previous.first().bytes==copied) {
            QFile sidecar(previous.first().path+QStringLiteral(".sha256"));
            QByteArray oldSha;
            // A missing, oversized or linked checksum is not trustworthy
            // metadata. Never load arbitrarily large sidecars while an
            // autosave worker holds the archive lock.
            if(!QFileInfo(sidecar.fileName()).isSymLink() &&
               sidecar.open(QIODevice::ReadOnly) &&
               sidecar.size()>=0 && sidecar.size()<=128)
                oldSha=sidecar.read(129).trimmed().toLower();
            // Always verify the archived *bytes*, even if its SHA-256
            // sidecar contains a different valid-looking digest. A bad
            // sidecar must not fork identical versions or permanently
            // render intact history unrecoverable.
            QFile last(previous.first().path);
            if(!QFileInfo(last.fileName()).isSymLink() &&
               last.open(QIODevice::ReadOnly)) {
                QCryptographicHash actual(QCryptographicHash::Sha256);
                QByteArray chunk(256*1024,Qt::Uninitialized);
                qint64 got=0;
                qint64 hashed=0;
                while((got=last.read(chunk.data(),chunk.size()))>0) {
                    // Files can grow or be replaced after scan(). Stop
                    // once the archived bytes exceed this exact save;
                    // deduplication must not hash unbounded stale input.
                    if(got>copied-hashed)break;
                    hashed+=got;
                    actual.addData(chunk.constData(),got);
                }
                if(got==0 && hashed==copied &&
                   actual.result().toHex()==sha) {
                    // A private draft can disappear while we inspect its
                    // prior archive. Never acknowledge a discarded or
                    // concurrently overwritten draft as successfully
                    // checkpointed.
                    if(!provider) {
                        original.refresh();
                        if(!original.isFile() || original.size()!=expected ||
                           original.lastModified()!=before)return false;
                    }
                    if(oldSha.toLower()!=sha) {
                        const QString digestPath=sidecar.fileName();
                        // QSaveFile follows an existing symlink. Unlink it
                        // first so a repair only writes inside the archive.
                        if(QFileInfo(digestPath).isSymLink() &&
                           !QFile::remove(digestPath))return false;
                        QSaveFile repair(digestPath);
                        if(!repair.open(QIODevice::WriteOnly))return false;
                        if(repair.write(sha)!=sha.size() ||
                           !repair.commit())return false;
                    }
                    output.cancelWriting(); // unchanged intact save
                    return true;
                }
            }
        }
        // The caller may have discarded/removed the private draft while
        // we were hashing the previous version. Do not publish the newly
        // copied edits after their source has disappeared or changed.
        if(!provider) {
            original.refresh();
            if(!original.isFile() || original.size()!=expected ||
               original.lastModified()!=before)return false;
        }
        if(!output.commit())return false;
        QSaveFile digestFile(target+QStringLiteral(".sha256"));
        // Do not delete a fully committed archive if publication of
        // its tiny checksum sidecar fails. The KRA may be the only
        // remaining copy of edits after a background draft is closed.
        // A later identical snapshot can verify the archive's bytes and
        // repair the missing checksum; legacy recovery can also use it.
        if(!digestFile.open(QIODevice::WriteOnly) ||
           digestFile.write(sha)!=sha.size() ||
           !digestFile.commit()) {
            digestFile.cancelWriting();
            return false;
        }
        prune(folder);
        return true;
    }

    // Original completed Save snapshots use the same safe copy path as
    // completed autosave drafts. Different source and identity let an
    // unsaved private draft share history with a later saved project.
    static bool snapshot(const QString &source,
                         const QString &rootOverride=QString())
    {
        return snapshotFrom(source,source,rootOverride);
    }

    static void enqueueDraftCheckpoint(const QString &draft,
                                       const QString &identity,
                                       bool backgroundCheckpoint=false)
    {
        const QString canonical=canonicalIdentity(identity);
        if(canonical.isEmpty() || draft.isEmpty())return;
        const QString requestKey=draft+QLatin1Char('\n')+canonical;
        {
            // Archive copying holds lock() across file I/O. Never acquire
            // that mutex on the UI thread just to submit another request.
            QMutexLocker guard(&requestLock());
            auto &pending=pendingDraftArchives();
            auto it=pending.find(requestKey);
            if(it!=pending.end()) {
                // The running job must recheck the latest published draft
                // after it finishes. A background request upgrades the
                // following pass so the two-minute historical spacing
                // cannot swallow a background checkpoint.
                ++it->generation;
                it->background |= backgroundCheckpoint;
                return;
            }
            PendingDraftRequest request;
            request.background=backgroundCheckpoint;
            pending.insert(requestKey,request);
        }
        archivePool().start([draft,identity,requestKey]() {
            for(;;) {
                quint64 generation=0;
                bool background=false;
                {
                    QMutexLocker guard(&requestLock());
                    auto it=pendingDraftArchives().find(requestKey);
                    if(it==pendingDraftArchives().end())return;
                    generation=it->generation;
                    background=it->background;
                    it->background=false;
                }
                // Serialize KRA copies through the archive's existing
                // lock. Keep the request mutex free during disk I/O.
                snapshotFrom(draft,identity,QString(),
                             background?0:2LL*60*1000);
                {
                    QMutexLocker guard(&requestLock());
                    auto &pending=pendingDraftArchives();
                    auto it=pending.find(requestKey);
                    if(it==pending.end())return;
                    if(it->generation==generation) {
                        pending.erase(it);
                        return;
                    }
                }
                // A newer completion or app background event occurred
                // during I/O: process that latest state in this worker.
            }
        });
    }

    // Move history created while an untitled drawing was still a draft
    // into the saved project's history, before taking a completed-save
    // checkpoint. Serialized with draft snapshots by the archive mutex.
    static void adoptHistory(const QString &previousDraft,
                             const QString &savedPath,
                             const QString &rootOverride=QString())
    {
        QMutexLocker guard(&lock());
        const QString from=folderFor(previousDraft,rootOverride);
        const QString to=folderFor(savedPath,rootOverride);
        if(from.isEmpty() || to.isEmpty() || from==to)return;
        migrateFolder(from,to);
    }

    static void enqueueAfterSave(const QString &source,
                                 const QString &previousDraft=QString())
    {
        const QString key=canonicalIdentity(source);
        if(key.isEmpty())return;
        {
            // A sequence of explicit Saves must not queue an unbounded
            // sequence of full-sized KRA copies. Preserve adoption from
            // every untitled draft and the newest completed Save request.
            QMutexLocker guard(&requestLock());
            auto &pending=pendingSaves();
            auto it=pending.find(key);
            if(it!=pending.end()) {
                ++it->generation;
                it->source=source;
                if(!previousDraft.isEmpty() &&
                   !it->drafts.contains(previousDraft))
                    it->drafts.append(previousDraft);
                return;
            }
            PendingSaveRequest request;
            request.source=source;
            if(!previousDraft.isEmpty())request.drafts.append(previousDraft);
            pending.insert(key,request);
        }
        archivePool().start([key]() {
            for(;;) {
                quint64 generation=0;
                QString source;
                QStringList drafts;
                {
                    QMutexLocker guard(&requestLock());
                    const auto it=pendingSaves().constFind(key);
                    if(it==pendingSaves().cend())return;
                    generation=it->generation;
                    source=it->source;
                    drafts=it->drafts;
                }
                for(const QString &draft:drafts)
                    adoptHistory(draft,source);
                snapshot(source);
                {
                    QMutexLocker guard(&requestLock());
                    auto &pending=pendingSaves();
                    auto it=pending.find(key);
                    if(it==pending.end())return;
                    if(it->generation==generation) {
                        pending.erase(it);
                        return;
                    }
                    // The completed migrations need not run again on
                    // the next pass; retain only newly received drafts.
                    for(const QString &draft:drafts)
                        it->drafts.removeAll(draft);
                }
            }
        });
    }

    // Open a separate private copy of a version, not the stored snapshot
    // or the user's original file. Saving a recovered document can
    // therefore never overwrite a historical checkpoint by accident.
    static QString materializeRecovery(const Version &version,
                                       const QString &rootOverride=QString(),
                                       const std::atomic_bool *cancelled=nullptr)
    {
        if(cancelled && cancelled->load(std::memory_order_relaxed))return {};
        // Snapshot publication, checksum sidecar changes, and retention
        // pruning all share this lock. Recovery must read a consistent
        // archived pair rather than racing deletion of an old version.
        QMutexLocker guard(&lock());
        const QString base=rootOverride.isEmpty()?recoveryDirectory():rootOverride;
        if(base.isEmpty() || !QDir().mkpath(base))return {};
        // The browser filters symlinks, but recovery may be requested
        // using a previously captured entry after files have changed.
        // Never follow a replaced archive or checksum symlink.
        if(QFileInfo(version.path).isSymLink())return {};
        QFile source(version.path);
        if(!source.open(QIODevice::ReadOnly))return {};
        // An archive chosen from the version browser has a known file
        // length. Reject stale/oversized entries and check destination
        // space before streaming a potentially large recovered KRA.
        constexpr qint64 copyLimit=8LL*1024*1024*1024;
        const qint64 size=source.size();
        if(size<=0 || size>copyLimit ||
           (version.bytes>0 && version.bytes!=size))return {};
        const QStorageInfo disk(base);
        if(disk.isValid() && disk.isReady() &&
           disk.bytesAvailable()>=0 &&
           disk.bytesAvailable()<size+16LL*1024*1024)return {};
        // Validate the small checksum sidecar before creating a
        // temporary output file. Malformed history metadata should not
        // churn recovery staging files or allocate a destination handle.
        // Reject damaged snapshots before publishing a recovery copy.
        // Older checkpoints may legitimately lack the optional sidecar.
        QByteArray expectedHash;
        QFile digest(version.path+QStringLiteral(".sha256"));
        if(QFileInfo(digest.fileName()).isSymLink())return {};
        if(digest.exists()) {
            if(!digest.open(QIODevice::ReadOnly))return {};
            // A checksum is 64 ASCII hex bytes, optionally followed by
            // whitespace. Never read an arbitrarily large sidecar into
            // memory; reject it before allocating or copying the KRA.
            if(digest.size()>128)return {};
            expectedHash=digest.read(129).trimmed().toLower();
            if(expectedHash.size()!=64 ||
               !QRegularExpression(QStringLiteral("^[0-9a-f]{64}$"))
                    .match(QString::fromLatin1(expectedHash)).hasMatch())
                return {};
        }
        const QString path=QDir(base).filePath(
            QStringLiteral("Recovered-")+
            QUuid::createUuid().toString(QUuid::WithoutBraces)+
            QStringLiteral(".kra"));
        QSaveFile destination(path);
        if(!destination.open(QIODevice::WriteOnly))return {};
        QCryptographicHash hash(QCryptographicHash::Sha256);
        QByteArray block(256*1024,Qt::Uninitialized);
        qint64 copied=0;
        qint64 count=0;
        while((count=source.read(block.data(),block.size()))>0) {
            if(cancelled && cancelled->load(std::memory_order_relaxed))return {};
            if(copied==0 &&
               (count<4 || QByteArray(block.constData(),4)!=
                   QByteArray::fromHex("504b0304")))return {};
            // The source may grow after the initial size check. Stop
            // immediately rather than filling storage with an unbounded
            // recovery copy that would only fail the final size check.
            if(count>size-copied || count>copyLimit-copied)return {};
            copied+=count;
            if(destination.write(block.constData(),count)!=count)return {};
            hash.addData(block.constData(),count);
        }
        // Always compare the streamed bytes against the opened source
        // size, even when a legacy entry lacks size metadata and a hash.
        // A concurrent truncate must never publish a partial KRA.
        if(count!=0 || copied!=size ||
           (version.bytes>0 && copied!=version.bytes) ||
           (!expectedHash.isEmpty() && hash.result().toHex()!=expectedHash) ||
           (cancelled && cancelled->load(std::memory_order_relaxed)))
            return {};
        // A cancelled large copy must not publish a temporary KRA.
        // QSaveFile removes the incomplete staging file on return.
        return destination.commit()?path:QString();
    }

    // A hard process kill bypasses the queued recovery-copy owner.
    // On a later launch, retire only old, validly named private copies.
    // Saved versions and autosave drafts live in other directories and
    // must never be touched. Enumeration streams paths instead of
    // allocating a potentially large QFileInfoList.
    static int cleanupStaleRecoveryCopies(const QString &rootOverride=QString(),
                                          qint64 minAgeMs=24LL*60*60*1000)
    {
        QMutexLocker guard(&lock());
        const QString folder=rootOverride.isEmpty()?
            recoveryDirectory():rootOverride;
        if(folder.isEmpty() || !QDir(folder).exists() || minAgeMs<0)return 0;
        const QDateTime now=QDateTime::currentDateTimeUtc();
        QDirIterator files(folder,{QStringLiteral("Recovered-*.kra")},
                           QDir::Files|QDir::NoSymLinks);
        int removed=0;
        while(files.hasNext()) {
            const QString path=files.next();
            const QFileInfo info=files.fileInfo();
            if(!info.isFile() || info.isSymLink() ||
               info.suffix()!=QStringLiteral("kra"))continue;
            const QString name=info.completeBaseName();
            if(!name.startsWith(QStringLiteral("Recovered-")) ||
               name.size()!=46 ||
               QUuid(name.mid(10)).isNull())continue;
            const qint64 age=info.lastModified().toUTC().msecsTo(now);
            if(age<minAgeMs)continue;
            if(QFile::remove(path))++removed;
        }
        return removed;
    }

    static bool isRecoveryCopy(const QString &path)
    {
        if(isProviderUri(path))return false;
        const QString local=localSourcePath(path);
        if(local.isEmpty())return false;
        const QFileInfo file(local);
        const QString name=file.completeBaseName();
        const QString folder=recoveryDirectory();
        return !folder.isEmpty() && file.absolutePath()==folder &&
            !file.isSymLink() && file.isFile() &&
            file.suffix()==QStringLiteral("kra") &&
            name.startsWith(QStringLiteral("Recovered-")) &&
            name.size()==46 &&
            !QUuid(name.mid(10)).isNull();
    }

private:
    // Archive snapshots already serialize on lock(), so launching a
    // worker per requested document in Qt's global pool leaves many
    // threads blocked on that mutex. Keep archive copies off the
    // global pool (used by interactive fill previews) and run only
    // one archive job at a time. Per-document request coalescing above
    // still preserves the latest save/background checkpoint.
    static QThreadPool &archivePool()
    {
        static QThreadPool pool;
        static const int configured=(pool.setMaxThreadCount(1),1);
        (void)configured;
        return pool;
    }

    static QString recoveryDirectory()
    {
        const QString base=QStandardPaths::writableLocation(
            QStandardPaths::AppDataLocation);
        return base.isEmpty()?QString():
            QDir(base).filePath(QStringLiteral("recovered-versions"));
    }

    static QMutex &lock()
    {
        static QMutex mutex(QMutex::Recursive);
        return mutex;
    }

    struct PendingDraftRequest {
        quint64 generation=1;
        bool background=false;
    };

    static QMutex &requestLock()
    {
        static QMutex mutex;
        return mutex;
    }

    static QHash<QString,PendingDraftRequest> &pendingDraftArchives()
    {
        // Protected only by requestLock(), never by the archive I/O lock.
        static QHash<QString,PendingDraftRequest> requests;
        return requests;
    }

    struct PendingSaveRequest {
        quint64 generation=1;
        QString source;
        QStringList drafts;
    };

    static QHash<QString,PendingSaveRequest> &pendingSaves()
    {
        static QHash<QString,PendingSaveRequest> requests;
        return requests;
    }

    static void migrateFolder(const QString &from, const QString &to)
    {
        if(from.isEmpty() || to.isEmpty() || from==to)return;
        QMutexLocker guard(&lock());
        const QDir fromDir(from);
        if(!fromDir.exists())return;

        // Even when the destination is absent, moving the entire source
        // directory would bypass per-KRA checksum verification below.
        // Always migrate archive/checksum pairs individually: a damaged
        // historical version must remain at its original recovery path.
        if(!QDir().mkpath(to))return;
        // Move complete KRA/sidecar pairs first. Legacy and canonical
        // folders may contain the same checkpoint name; never delete a
        // source version merely because a destination entry exists.
        // The source may contain a large backlog after interrupted saves.
        // Stream files instead of holding a duplicate QFileInfoList while
        // migrating completed archive/checksum pairs.
        QDirIterator versions(from,{QStringLiteral("*.kra")},
                              QDir::Files|QDir::Readable|QDir::NoSymLinks);
        while(versions.hasNext()) {
            versions.next();
            const QFileInfo entry=versions.fileInfo();
            QString targetPath=QDir(to).filePath(entry.fileName());
            const QString oldDigest=entry.absoluteFilePath()+
                                    QStringLiteral(".sha256");
            if(QFile::exists(targetPath) ||
               QFile::exists(targetPath+QStringLiteral(".sha256"))) {
                do {
                    targetPath=QDir(to).filePath(entry.completeBaseName()+
                        QLatin1Char('-')+
                        QUuid::createUuid().toString(QUuid::WithoutBraces)+
                        QStringLiteral(".kra"));
                } while(QFile::exists(targetPath) ||
                        QFile::exists(targetPath+QStringLiteral(".sha256")));
            }
            const QString targetDigest=targetPath+QStringLiteral(".sha256");
            const QFileInfo digestInfo(oldDigest);
            const bool hasDigest=digestInfo.exists() || digestInfo.isSymLink();
            // A corrupted checksum can be a very large file or a
            // substituted symlink. Never copy it during Save As or
            // migrate the KRA without its existing checksum: leave the
            // complete source pair available for recovery or repair.
            if(hasDigest) {
                if(!digestInfo.isFile() || digestInfo.isSymLink() ||
                   digestInfo.size()<0 || digestInfo.size()>128)
                    continue;
                QFile checksum(oldDigest);
                if(!checksum.open(QIODevice::ReadOnly))continue;
                const QByteArray expected=checksum.read(129).trimmed().toLower();
                // A small but malformed digest would migrate beside an
                // otherwise recoverable KRA and make it fail validation.
                // A correctly shaped SHA can also refer to corrupt KRA
                // bytes. Verify the complete source pair before moving it.
                if(expected.size()!=64 ||
                   !QRegularExpression(QStringLiteral("^[0-9a-f]{64}$"))
                       .match(QString::fromLatin1(expected)).hasMatch() ||
                   !hasPublishedCheckpoint({entry.absoluteFilePath(),
                                            entry.lastModified().toUTC(),
                                            entry.size()}))
                    continue;
            }
            // Install the tiny checksum sidecar first. If that copy
            // fails, leave the original KRA/digest pair untouched so
            // history migration can be retried. A failed KRA rename
            // removes only the newly copied destination sidecar.
            if(hasDigest && !QFile::copy(oldDigest,targetDigest))
                continue;
            if(!QFile::rename(entry.absoluteFilePath(),targetPath)) {
                if(hasDigest)QFile::remove(targetDigest);
                continue;
            }
            if(hasDigest)QFile::remove(oldDigest);
        }
        // Preserve any other metadata files; never overwrite unrelated
        // destination content, even if migration is retried.
        QDirIterator leftovers(from,QStringList(),
                               QDir::Files|QDir::Readable|QDir::Hidden|QDir::NoSymLinks);
        while(leftovers.hasNext()) {
            leftovers.next();
            const QFileInfo entry=leftovers.fileInfo();
            // Only the paired archive pass may move KRAs or their
            // checksums. A rejected/failed KRA must not be picked up as
            // "miscellaneous" and separated from its checksum here.
            // Orphaned digests also must not attach to another archive.
            if(entry.fileName().endsWith(QStringLiteral(".kra.sha256")) ||
               entry.fileName().endsWith(QStringLiteral(".kra")))
                continue;
            const QString targetPath=QDir(to).filePath(entry.fileName());
            if(!QFile::exists(targetPath))
                QFile::rename(entry.absoluteFilePath(),targetPath);
        }
        fromDir.rmdir(from); // succeeds only if fully migrated
        prune(to);
    }

    static bool hasPublishedCheckpoint(const Version &version)
    {
        if(version.path.isEmpty() || QFileInfo(version.path).isSymLink())
            return false;
        QFile archive(version.path);
        constexpr qint64 maxArchiveBytes=8LL*1024*1024*1024;
        if(!archive.open(QIODevice::ReadOnly) ||
           archive.size()<4 || archive.size()>maxArchiveBytes ||
           archive.peek(4)!=QByteArray::fromHex("504b0304") ||
           archive.size()!=version.bytes)return false;
        const QString digestPath=version.path+QStringLiteral(".sha256");
        if(QFileInfo(digestPath).isSymLink())return false;
        QFile digest(digestPath);
        if(!digest.open(QIODevice::ReadOnly) || digest.size()>128)return false;
        // Apply the same bounded sidecar policy as historical recovery.
        // A corrupt oversized digest must not consume memory while
        // checking whether a new autosave may be rate-limited.
        const QByteArray sha=digest.read(129).trimmed().toLower();
        if(sha.size()!=64 ||
           !QRegularExpression(QStringLiteral("^[0-9a-f]{64}$"))
                .match(QString::fromLatin1(sha)).hasMatch())return false;
        // A valid-looking sidecar alone does not prove that the newest
        // checkpoint is still recoverable. In particular, same-size
        // corruption must not postpone replacement for the entire gap.
        QCryptographicHash actual(QCryptographicHash::Sha256);
        QByteArray block(256*1024,Qt::Uninitialized);
        qint64 count=0;
        qint64 hashed=0;
        while((count=archive.read(block.data(),block.size()))>0) {
            // A concurrent writer can grow an initially valid file.
            // Stop rather than hashing beyond the scanned archive size.
            if(count>version.bytes-hashed) return false;
            hashed+=count;
            actual.addData(block.constData(),count);
        }
        return count==0 && hashed==version.bytes &&
               actual.result().toHex()==sha;
    }

    static QVector<Version> scan(const QString &folder,int maxResults=0)
    {
        QVector<Version> result;
        if(folder.isEmpty())return result;
        const QDir dir(folder);
        if(!dir.exists())return result;
        // Full retention scans still enumerate every archive. Snapshot
        // rate-limiting and deduplication only need the most recent one:
        // stream a bounded heap instead of retaining a whole corrupted
        // or interrupted history directory during an autosave.
        const auto newer=[](const Version &a,const Version &b) {
            return a.path>b.path;
        };
        QDirIterator files(folder,{QStringLiteral("*.kra")},
                           QDir::Files|QDir::Readable|QDir::NoSymLinks);
        while(files.hasNext()) {
            files.next();
            const QFileInfo entry=files.fileInfo();
            if(entry.size()<=0)continue;
            Version version{entry.absoluteFilePath(),
                            entry.lastModified().toUTC(),entry.size()};
            if(maxResults<=0 || result.size()<maxResults) {
                result.append(std::move(version));
                if(maxResults>0)
                    std::push_heap(result.begin(),result.end(),newer);
            } else if(newer(version,result.front())) {
                std::pop_heap(result.begin(),result.end(),newer);
                result.last()=std::move(version);
                std::push_heap(result.begin(),result.end(),newer);
            }
        }
        // The generated timestamp/UUID filename defines version order;
        // filesystem modification time is deliberately not used.
        std::sort(result.begin(),result.end(),newer);
        return result;
    }

    static void prune(const QString &folder)
    {
        const QVector<Version> versions=scan(folder);
        if(versions.isEmpty())return;
        // Routine snapshots should not rehash an entire KRA merely to
        // discover that history is still below both retention quotas.
        qint64 totalBytes=0;
        for(const auto &entry:versions) {
            // The only decision here is whether history exceeds quota.
            // Saturate at quota+1 instead of overflowing qint64 on a
            // directory full of sparse or otherwise malformed archives.
            if(entry.bytes<0 || entry.bytes>maxBytes()-totalBytes) {
                totalBytes=maxBytes()+1;
                break;
            }
            totalBytes+=entry.bytes;
        }
        if(versions.size()<=maxVersions() && totalBytes<=maxBytes())return;
        // Preserve the newest entry for diagnosis, but do not let a
        // corrupt latest archive consume the only guaranteed retention
        // slot. Find the most recent verified older fallback before
        // enforcing the count/byte budget.
        QString fallback;
        if(!hasPublishedCheckpoint(versions.first())) {
            for(int i=1;i<versions.size();++i) {
                if(hasPublishedCheckpoint(versions.at(i))) {
                    fallback=versions.at(i).path;
                    break;
                }
            }
        }
        // Sparse or malformed archives may report a huge file size.
        // Retention only needs to know whether its quota is exceeded;
        // clamp accounting instead of overflowing signed qint64 when
        // reserving the first verified fallback.
        qint64 keptBytes=qBound(qint64(0),versions.first().bytes,
                               maxBytes()+1);
        QStringList retained{versions.first().path};
        if(!fallback.isEmpty()) {
            // Reserve a verified older recovery even if the newest KRA
            // was damaged and the usual quota has already been reached.
            for(const auto &entry:versions) {
                if(entry.path==fallback) {
                    retained.append(entry.path);
                    if(entry.bytes<0 || entry.bytes>maxBytes()-keptBytes)
                        keptBytes=maxBytes()+1;
                    else
                        keptBytes+=entry.bytes;
                    break;
                }
            }
        }
        // On quota pressure, always prefer verified older checkpoints
        // before damaged/legacy entries, even when the newest version
        // is healthy. Otherwise several corrupt intermediate files can
        // push every older valid recovery out of history.
        for(int i=1;i<versions.size() && retained.size()<maxVersions();++i) {
            const auto &entry=versions.at(i);
            if(entry.path==fallback || !hasPublishedCheckpoint(entry))continue;
            if(entry.bytes>=0 && keptBytes<=maxBytes() &&
               entry.bytes<=maxBytes()-keptBytes) {
                retained.append(entry.path);
                keptBytes+=entry.bytes;
            }
        }
        // Fill any remaining quota with older entries without deleting
        // them just because they lack a checksum (legacy archives may
        // still be recoverable).
        for(int i=1;i<versions.size() && retained.size()<maxVersions();++i) {
            const auto &entry=versions.at(i);
            if(!retained.contains(entry.path) &&
               entry.bytes>=0 && keptBytes<=maxBytes() &&
               entry.bytes<=maxBytes()-keptBytes) {
                retained.append(entry.path);
                keptBytes+=entry.bytes;
            }
        }
        for(const auto &entry:versions) {
            if(retained.contains(entry.path))continue;
            if(QFile::remove(entry.path))
                QFile::remove(entry.path+QStringLiteral(".sha256"));
        }
    }
};
