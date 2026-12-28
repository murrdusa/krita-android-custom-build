/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Touch-first Krita document launcher and local project index.
 * Keep existing native document and provider access behavior.
 */
#pragma once
#include "search_control.h"
#ifdef Q_OS_ANDROID

#include <functional>
#include <utility>
#include <QAbstractItemView>
#include <QAndroidJniObject>
#include <QAndroidJniEnvironment>
#include <QApplication>
#include <QBuffer>
#include <QDateTime>
#include <QDialog>
#include <QDialogButtonBox>
#include <QMenu>
#include "touch_action_picker.h"
#include "crash_report.h"
#include "native_document_path_policy.h"
#include "photoshop_thumbnail.h"
#include <QMargins>
#include <QMutex>
#include <QMutexLocker>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QtAndroid>
#include <QEvent>
#include <QFile>
#include <QFileInfo>
#include <QFrame>
#include <QGuiApplication>
#include <QHash>
#include <QHBoxLayout>
#include <QIcon>
#include <QImageReader>
#include <QInputDialog>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QMetaObject>
#include <QPainter>
#include <QPixmap>
#include <QPointer>
#include <QPushButton>
#include <QScopedPointer>
#include <QSaveFile>
#include <QScrollBar>
#include "touch_scroll.h"
#include <QSet>
#include <QSharedPointer>
#include <QStandardPaths>
#include <QSettings>
#include <QThreadPool>
#include <QThread>
#include <QTimer>
#include <QVBoxLayout>
#include <KoStore.h>
#include <KisRecentFilesManager.h>
#include <klocalizedstring.h>
#include <algorithm>
#include <atomic>
#include <memory>

#include "document_workflow.h"
#include "mobile_draft_recovery.h"
#include "project_preview_cache.h"
#include "project_library.h"
#include "project_file_operations.h"
#include "saved_version_archive.h"

// ---------------------------------------------------------------------------
// Persistent project index — survives app restarts so All Projects loads
// instantly without blocking on a full filesystem scan each time.
//
// Stored as JSON in AppDataLocation/project-index.json.
// Thumbnails cached as PNG files in AppDataLocation/project-thumbs/.
// Entries merge by canonical SAF identity. A provider file may be
// temporarily unavailable, so keep its location until explicitly deleted.
// ---------------------------------------------------------------------------
struct MobileProjectIndexEntry {
    QString path;        // local path or content:// URI (canonical)
    QString title;
    qint64  modified=0; // msecs since epoch; 0 = unknown
    QString source;     // "recent" | "scan" | "saf"
};

class MobileProjectIndex {
public:
    static QString indexPath() {
        const QString folder=QStandardPaths::writableLocation(
            QStandardPaths::AppDataLocation);
        // Missing app-private storage must never turn a cache write into
        // an attempted write to the filesystem root.
        return folder.isEmpty()?QString():
            QDir(folder).filePath(QStringLiteral("project-index.json"));
    }
    static QVector<MobileProjectIndexEntry> load() {
        QVector<MobileProjectIndexEntry> entries;
        const QString path=indexPath();
        if(path.isEmpty())return entries;
        QFile f(path);
        constexpr qint64 maxIndexBytes=16LL*1024*1024;
        constexpr int maxIndexEntries=20000;
        if(!f.open(QIODevice::ReadOnly) || !QFileInfo(f).isFile() ||
           QFileInfo(f).isSymLink() || f.size()<0 ||
           f.size()>maxIndexBytes)return entries;
        // The index is a cache, not artwork. An unexpectedly large or
        // changing JSON file must never exhaust memory at gallery startup.
        const QByteArray bytes=f.read(maxIndexBytes+1);
        if(bytes.size()>maxIndexBytes)return entries;
        const auto doc=QJsonDocument::fromJson(bytes);
        if(doc.isNull()||!doc.isObject())return entries;
        const auto arr=doc.object().value(QStringLiteral("entries")).toArray();
        if(arr.size()>maxIndexEntries)return entries;
        entries.reserve(arr.size());
        for(const auto &v:arr) {
            const auto o=v.toObject();
            const QString p=o.value(QStringLiteral("path")).toString();
            if(p.isEmpty() || MobileDraftRecovery::isDraft(p))continue;
            MobileProjectIndexEntry e;
            e.path=p;
            e.title=o.value(QStringLiteral("title")).toString();
            e.modified=qint64(o.value(QStringLiteral("modified")).toDouble());
            e.source=o.value(QStringLiteral("source")).toString();
            entries.append(e);
        }
        return entries;
    }

    static void save(const QVector<MobileProjectIndexEntry> &entries) {
        constexpr qint64 maxIndexBytes=16LL*1024*1024;
        constexpr int maxIndexEntries=20000;
        if(entries.size()>maxIndexEntries)return;
        const QString path=indexPath();
        if(path.isEmpty() || !QDir().mkpath(QFileInfo(path).absolutePath()))
            return;
        QJsonArray arr;
        for(const auto &e:entries) {
            QJsonObject o;
            o.insert(QStringLiteral("path"),e.path);
            o.insert(QStringLiteral("title"),e.title);
            o.insert(QStringLiteral("modified"),double(e.modified));
            o.insert(QStringLiteral("source"),e.source);
            arr.append(o);
        }
        QJsonObject root;
        root.insert(QStringLiteral("version"),1);
        root.insert(QStringLiteral("entries"),arr);
        // QSaveFile commits by atomic replacement; never delete the last
        // good index before its replacement is durably written.
        QSaveFile file(path);
        if(!file.open(QIODevice::WriteOnly))return;
        const QByteArray bytes=QJsonDocument(root).toJson(QJsonDocument::Compact);
        if(bytes.size()>maxIndexBytes) {
            file.cancelWriting();
            return;
        }
        if(file.write(bytes)!=bytes.size()) {
            file.cancelWriting();
            return;
        }
        file.commit();
    }

    static QString key(const QString &path)
    {
        const auto identity=MobileSavedVersionArchive::canonicalIdentity(path);
        return identity.isEmpty()?path:identity;
    }

    // Merge incoming entries into existing, dedup by canonical identity.
    // Incoming entries update timestamp and source of existing ones.
    static QVector<MobileProjectIndexEntry> merge(
        QVector<MobileProjectIndexEntry> existing,
        const QVector<MobileProjectIndexEntry> &incoming)
    {
        QHash<QString,int> byId;
        QSet<QString> refreshed;
        for(int i=0;i<existing.size();++i) {
            byId.insert(key(existing[i].path),i);
        }
        for(const auto &e:incoming) {
            const QString id=key(e.path);
            refreshed.insert(id);
            auto it=byId.find(id);
            if(it==byId.end()) {
                byId.insert(id,existing.size());
                existing.append(e);
            } else {
                auto &ex=existing[it.value()];
                if(e.modified>0)ex.modified=e.modified;
                if(!e.title.isEmpty())ex.title=e.title;
                ex.path=e.path;
                ex.source=e.source;
            }
        }
        // Scans may merge a full persisted index with thousands of new
        // projects. Never hand save() more entries than it can persist:
        // otherwise the write is rejected and every new discovery is lost.
        constexpr int maxIndexEntries=20000;
        if(existing.size()>maxIndexEntries) {
            std::stable_sort(existing.begin(),existing.end(),
                [&refreshed](const MobileProjectIndexEntry &a,
                             const MobileProjectIndexEntry &b) {
                    const bool aFresh=refreshed.contains(key(a.path));
                    const bool bFresh=refreshed.contains(key(b.path));
                    // A newly opened SAF document may have no reliable
                    // modified timestamp. Preserve it over an obsolete
                    // indexed entry when the disk quota is saturated.
                    if(aFresh!=bFresh)return aFresh;
                    return a.modified>b.modified;
                });
            existing.resize(maxIndexEntries);
        }
        return existing;
    }


};

class MobileDocumentHome final : public QFrame
{
public:
    MobileDocumentHome(const MobileEngineBridge &engine,
                       QSharedPointer<MobileDocumentHostPort> files,
                       QWidget *parent)
        : QFrame(parent),m_engine(engine),m_files(std::move(files))
    {
        m_scanner.setMaxThreadCount(1);
        // A scan refresh cancels queued scan jobs. Never share that
        // cancellable queue with durable index updates or startup cleanup.
        m_indexWorkers.setMaxThreadCount(1);
        // Qt image plugins may ignore scaled decoding and temporarily
        // allocate the full (up to 16 MP) preview bitmap. Two simultaneous
        // decoders can exceed a phone's available heap during gallery
        // navigation. Serialize decoding while keeping it off the UI thread.
        m_thumbnails.setMaxThreadCount(1);
        setObjectName(QStringLiteral("mobileDocumentHome"));
        setAttribute(Qt::WA_StyledBackground);
        setStyleSheet(QStringLiteral(
            "QFrame#mobileDocumentHome{background:#252529;color:#f4f4f5;}"
            "QLabel{color:#f4f4f5;}"
            "QPushButton{background:#36363c;color:#f4f4f5;"
            "border:1px solid #56565d;border-radius:8px;"
            "min-height:44px;padding:4px;}"
            "QPushButton:checked,QListWidget::item:selected{background:#505061;}"
            "QListWidget{background:#29292e;color:#f4f4f5;border:0;}"
            "QListWidget::item{min-height:44px;padding:5px;}"
            "QLineEdit{background:#34343a;color:#f4f4f5;"
            "border:1px solid #777;border-radius:7px;min-height:40px;"
            "padding:4px 10px;}"));
        auto *layout=new QVBoxLayout(this);
        layout->setContentsMargins(10,10,10,10);
        layout->setSpacing(7);
        auto *title=new QLabel(i18n("Krita Mobile Studio"),this);
        title->setStyleSheet(QStringLiteral("font-size:20px;font-weight:600;"));
        auto *heading=new QHBoxLayout;
        heading->addWidget(title,1);
        auto *crashReport=new QPushButton(i18n("Copy crash report"),this);
        heading->addWidget(crashReport);
        layout->addLayout(heading);
        connect(crashReport,&QPushButton::clicked,this,&MobileCrashReport::copy);

        auto *fileRow=new QHBoxLayout;
        auto *create=new QPushButton(i18n("New Canvas"),this);
        auto *browse=new QPushButton(i18n("Open file"),this);
        fileRow->addWidget(create);
        fileRow->addWidget(browse);
        layout->addLayout(fileRow);

        auto *tabs=new QHBoxLayout;
        m_recent=new QPushButton(i18n("Projects"),this);
        m_library=new QPushButton(i18n("Files"),this);
        for(QPushButton *button:{m_recent,m_library}) {
            button->setCheckable(true);
            tabs->addWidget(button);
        }
        layout->addLayout(tabs);

        auto *tools=new QHBoxLayout;
        m_search=new QLineEdit(this);
        m_search->setPlaceholderText(i18n("Search projects (e.g. .psd)"));
        m_search->setClearButtonEnabled(true);
        m_refresh=new QPushButton(i18n("Refresh"),this);
        m_refresh->setMinimumWidth(76);
        tabs->addWidget(MobileSearchControl::toggle(this,m_search));
        tools->addWidget(m_search,1);
        tools->addWidget(m_refresh);
        m_sort=new QPushButton(this);
        QSettings settings;
        const int previousSort=settings.value(
            QStringLiteral("MobileStudio/projectSortByName"),false).toBool()?Name:Newest;
        m_sortOrder=SortOrder(qBound(int(Newest),settings.value(
            QStringLiteral("MobileStudio/projectSortOrder"),previousSort).toInt(),int(Starred)));
        const auto favorites=settings.value(QStringLiteral("MobileStudio/starredProjects")).toStringList();
        for(const auto &identity:favorites)m_starred.insert(identity);
        loadHiddenProjects();
        auto *sortMenu=new QMenu(i18n("Sort projects"),m_sort);
        for(const auto order:{Newest,Name,Starred}) {
            auto *choice=sortMenu->addAction(sortLabel(order));
            connect(choice,&QAction::triggered,this,[this,order]() {
                m_sortOrder=order;
                QSettings().setValue(QStringLiteral("MobileStudio/projectSortOrder"),int(order));
                m_sort->setText(sortLabel(order));
                sortProjects();
            });
        }
        connect(m_sort,&QPushButton::clicked,this,[this,sortMenu]() {
            mobileShowMenu(this,m_sort,sortMenu);
        });
        m_sort->setText(sortLabel(m_sortOrder));
        tools->addWidget(m_sort);
        layout->addLayout(tools);

        m_access=new QPushButton(i18n("Allow file search"),this);
        layout->addWidget(m_access);
        m_message=new QLabel(this);
        m_message->setWordWrap(true);
        m_message->setStyleSheet(QStringLiteral("font-size:12px;color:#c3ccd7;"));
        layout->addWidget(m_message);

        m_list=new QListWidget(this);
        m_list->setViewMode(QListView::IconMode);
        m_list->setIconSize(QSize(124,124));
        m_list->setGridSize(QSize(148,164));
        m_list->setResizeMode(QListView::Adjust);
        m_list->setMovement(QListView::Static);
        m_list->setWordWrap(true);
        m_list->setSpacing(3);
        MobileTouchScroll::configureList(m_list);
        layout->addWidget(m_list,1);
        m_placeholder=createPlaceholder();

        connect(create,&QPushButton::clicked,this,[this]() {
            QTimer::singleShot(0,this,[this]() {
                if(!isVisible())return;
                MobileDocumentWorkflow::create(m_engine,this,[this]() {hide();});
            });
        });
        connect(browse,&QPushButton::clicked,this,[this]() {
            QTimer::singleShot(0,this,[this]() {
                if(isVisible() && m_engine.openFiles(window())>0)hide();
            });
        });
        connect(m_recent,&QPushButton::clicked,this,
                [this]() {showList(Recent);});
        connect(m_library,&QPushButton::clicked,this,
                [this]() {showList(AllProjects);});
        connect(m_refresh,&QPushButton::clicked,this,[this]() {
            m_cache.clear();
            showList(m_mode,true); // explicit Refresh always scans
        });
        connect(KisRecentFilesManager::instance(),&KisRecentFilesManager::fileAdded,
                this,[this](const QUrl &url) {
            const auto path=url.isLocalFile()?url.toLocalFile():url.toString();
            if(url.isLocalFile() && (!isIndexedProject(path) || MobileDraftRecovery::isDraft(path)))return;
            // Explicitly opening/saving a file restores its gallery entry.
            setProjectHidden(path,false);
            // A burst of recent-file notifications must not enqueue an
            // unbounded number of expensive index load/save jobs.
            // Coalesce duplicate paths and persist each pending batch in
            // one transaction on the existing serialized index pool.
            const auto state=m_recentWriteState;
            bool schedule=false;
            {
                QMutexLocker guard(&state->mutex);
                state->paths.insert(path);
                if(!state->queued) {
                    state->queued=true;
                    schedule=true;
                }
            }
            if(!schedule)return;
            m_indexWorkers.start([state]() {
                for(;;) {
                    QSet<QString> paths;
                    {
                        QMutexLocker guard(&state->mutex);
                        paths.swap(state->paths);
                    }
                    QVector<MobileProjectIndexEntry> recent;
                    recent.reserve(paths.size());
                    for(const QString &project:paths) {
                        const QString name=MobileSavedVersionArchive::projectName(project);
                        if(!isIndexedProject(project,name))continue;
                        recent.append({project,
                            name,
                            MobileSavedVersionArchive::projectModified(project),
                            QStringLiteral("recent")});
                    }
                    if(!recent.isEmpty())
                        MobileProjectIndex::save(MobileProjectIndex::merge(
                            MobileProjectIndex::load(),recent));
                    QMutexLocker guard(&state->mutex);
                    if(state->paths.isEmpty()) {
                        state->queued=false;
                        return;
                    }
                }
            });
        });
        connect(m_search,&QLineEdit::textChanged,this,
                [this](const QString &) {filterItems();});
        connect(m_access,&QPushButton::clicked,this,[this]() {requestSearchAccess();});
        connect(m_list,&QListWidget::itemClicked,this,[this](QListWidgetItem *item) {
            if(!item || !item->flags().testFlag(Qt::ItemIsEnabled))return;
            const QString path=item->data(Qt::UserRole).toString();
            if(path.isEmpty())return;
            const auto generation=m_homeListGeneration;
            QTimer::singleShot(0,this,[this,key=projectKey(path),generation]() {
                if(!isVisible() || generation!=m_homeListGeneration)return;
                const auto *current=m_projectItems.value(key);
                if(!current || current->isHidden())return;
                const QString path=current->data(Qt::UserRole).toString();
                projectActions(path,current->data(Qt::UserRole+3).toString(),
                               MobileDraftRecovery::isDraft(path));
            });
        });
        connect(m_list->verticalScrollBar(),&QScrollBar::valueChanged,
                this,[this](int) {scheduleThumbnails();});
        connect(qApp,&QGuiApplication::applicationStateChanged,
                this,[this](Qt::ApplicationState state) {
            if(state!=Qt::ApplicationActive || !isVisible())return;
            const bool access=hasAllFilesAccess();
            if(access==m_lastAccess)return;
            QSettings settings;
            settings.remove(QStringLiteral("MobileStudio/projectIndexKraPsdScanMs"));
            settings.remove(QStringLiteral("MobileStudio/projectIndexKraPsdPartialScanMs"));
            if(access || m_mode==AllProjects)showList(AllProjects,true);
            else m_lastAccess=access;
        });
        parent->installEventFilter(this);
        hide();
        // Hard Android kills skip Qt's queued recovery-copy cleanup.
        // Run conservative orphan pruning off the touch UI thread.
        m_indexWorkers.start([]() {
            MobileSavedVersionArchive::cleanupStaleRecoveryCopies();
            const QString data=QStandardPaths::writableLocation(
                QStandardPaths::AppDataLocation);
            if(!data.isEmpty())
                MobileProjectPreviewCache(
                    QDir(data).filePath(QStringLiteral("project-thumbs"))).prune();
        });
    }

    ~MobileDocumentHome() override
    {
        m_recoveryCopyCancelled->store(true);
        if(m_scanCancel)m_scanCancel->store(true);
        m_previewCancelled->store(true);
        m_thumbnails.clear();
        m_scanner.waitForDone();
        m_indexWorkers.waitForDone();
        m_thumbnails.waitForDone();
    }

    void showHome()
    {
        showList(m_mode==AllProjects?AllProjects:Recent);
        setGeometry(parentWidget()->rect());
        if(m_displayMargins)setContentsMargins(m_displayMargins(this));
        show();
        raise();
        scheduleThumbnails();
        const QString key=QStringLiteral("MobileStudio/askedForProjectSearch");
        QSettings settings;
        if(!hasAllFilesAccess() && !settings.value(key,false).toBool()) {
            settings.setValue(key,true);
            QTimer::singleShot(0,this,[this]() {
                if(isVisible() && !hasAllFilesAccess())requestSearchAccess();
            });
        }
    }

    void setDisplayMargins(std::function<QMargins(const QWidget*)> margins)
    {
        m_displayMargins=std::move(margins);
    }

    void showSavedVersions(const QString &path)
    {
        if(m_restoringVersion || !m_files)return;
        const QPointer<MobileDocumentHome> home(this);
        // The owning Android window can be destroyed while exec() runs.
        // A stack-allocated QObject child would then be deleted by Qt's
        // parent destructor, corrupting the enclosing stack frame.
        QPointer<QDialog> dialog(new QDialog(window()));
        MobileTouchScroll::styleMenuDialog(*dialog,QSize(440,560));
        dialog->setWindowTitle(i18n("Saved versions"));
        dialog->setMinimumWidth(qMin(300,qMax(1,window()->width()-24)));
        auto *layout=new QVBoxLayout(dialog.data());
        auto *explanation=new QLabel(i18n("Loading saved versions…"),dialog.data());
        explanation->setWordWrap(true);
        layout->addWidget(explanation);
        auto *list=new QListWidget(dialog.data());
        list->setIconSize(QSize(64,54));
        list->setStyleSheet(QStringLiteral("QListWidget::item{min-height:54px;padding:5px;}"));
        MobileTouchScroll::configureList(list);
        layout->addWidget(list,1);
        auto *buttons=new QDialogButtonBox(
            QDialogButtonBox::Open|QDialogButtonBox::Cancel,dialog.data());
        buttons->setStyleSheet(QStringLiteral("QPushButton{min-height:44px;}"));
        connect(buttons,&QDialogButtonBox::accepted,dialog.data(),&QDialog::accept);
        connect(buttons,&QDialogButtonBox::rejected,dialog.data(),&QDialog::reject);
        layout->addWidget(buttons);
        auto *open=buttons->button(QDialogButtonBox::Open);
        open->setEnabled(false);
        const auto versions=std::make_shared<QVector<MobileSavedVersionArchive::Version>>();
        const auto cancelled=std::make_shared<std::atomic_bool>(false);
        // A damaged or unpruned history folder may contain many more
        // entries than the normal retention quota. Bound decoded
        // previews awaiting the dialog event loop to four images.
        const auto queuedPreviews=std::make_shared<std::atomic_int>(0);
        const QPointer<QListWidget> target(list);
        const QPointer<QCoreApplication> application(qApp);
        const QPointer<QLabel> explanationGuard(explanation);
        const QPointer<QPushButton> openGuard(open);
        const QIcon placeholder=m_placeholder;
        // Version-history enumeration and preview extraction may read
        // many large KRA files. Share the serialized recovery I/O pool,
        // not the global Qt pool used by interactive drawing operations.
        recoveryPool().start(
            [path,target,application,explanationGuard,openGuard,placeholder,versions,cancelled,queuedPreviews]() {
            if(cancelled->load() || !application)return;
            const auto found=MobileSavedVersionArchive::listForBrowser(
                path,QString(),cancelled.get());
            if(cancelled->load() || !application)return;
            QMetaObject::invokeMethod(application.data(),
                [target,explanationGuard,openGuard,placeholder,versions,found,cancelled]() {
                if(cancelled->load() || !target || !explanationGuard || !openGuard)return;
                *versions=found;
                explanationGuard->setText(found.isEmpty()?
                    i18n("Earlier saves and completed checkpoints will appear here."):
                    i18n("Open a saved copy as a new canvas. Use Save As to keep it."));
                for(const auto &version:found) {
                    new QListWidgetItem(placeholder,i18n("%1  •  %2 MB",
                        version.createdUtc.toLocalTime().toString(QStringLiteral("yyyy-MM-dd  HH:mm")),
                        QString::number(version.bytes/(1024.0*1024.0),'f',1)),target);
                }
                if(!found.isEmpty())target->setCurrentRow(0);
                openGuard->setEnabled(!found.isEmpty());
            },Qt::QueuedConnection);
            for(int row=0;row<found.size() && !cancelled->load();++row) {
                const auto &version=found.at(row);
                const QImage image=cachedPreview(version.path,version.createdUtc.toMSecsSinceEpoch(),
                                                 false,cancelled.get());
                if(image.isNull())continue;
                constexpr int maxQueuedPreviews=4;
                while(queuedPreviews->load(std::memory_order_acquire)>=maxQueuedPreviews) {
                    // The modal event loop may have stopped draining
                    // queued updates while closing. Cancellation must
                    // release the background worker rather than hang it.
                    if(cancelled->load() || !application)return;
                    QThread::msleep(10);
                }
                if(cancelled->load() || !application)return;
                queuedPreviews->fetch_add(1,std::memory_order_acq_rel);
                if(!QMetaObject::invokeMethod(application.data(),
                    [target,image,row,cancelled,queuedPreviews]() {
                    queuedPreviews->fetch_sub(1,std::memory_order_acq_rel);
                    if(cancelled->load() || !target)return;
                    if(auto *item=target->item(row))
                        item->setIcon(QIcon(QPixmap::fromImage(image)));
                },Qt::QueuedConnection))
                    queuedPreviews->fetch_sub(1,std::memory_order_acq_rel);
            }
        });
        const int result=dialog->exec();
        cancelled->store(true);
        if(!dialog)return;
        if(!home) {
            // The gallery may have been destroyed while its window
            // survived; do not leave an orphaned hidden dialog behind.
            delete dialog.data();
            return;
        }
        const int row=list->currentRow();
        const bool selected=result==QDialog::Accepted &&
            row>=0 && row<versions->size();
        const MobileSavedVersionArchive::Version selectedVersion=
            selected?versions->at(row):MobileSavedVersionArchive::Version{};
        // Delete the completed dialog before opening another canvas.
        // That operation can synchronously tear down the home window.
        delete dialog.data();
        if(selected && home)home->openCopy(selectedVersion);
    }

protected:
    void hideEvent(QHideEvent *event) override
    {
        m_recoveryCopyCancelled->store(true);
        m_restoringVersion=false;
        ++m_recoveryGeneration;
        ++m_homeListGeneration;
        if(m_scanCancel && !m_scanCancel->exchange(true) && m_mode==AllProjects)
            persistIndex();
        resetThumbnailRequests();
        // The gallery can contain 20,000 list items plus retained icon
        // pixmaps. Painting does not need those hidden UI allocations,
        // and showHome() rebuilds the list from the persisted index.
        // Clear only after scheduling the index snapshot above.
        m_projectItems.clear();
        m_list->clear();
        m_latestDrafts.clear();
        m_savedPreviewRevisions.clear();
        m_attempted.clear();
        m_cache.clear();
        m_previewIconOrder.clear();
        QFrame::hideEvent(event);
    }

    bool eventFilter(QObject *watched,QEvent *event) override
    {
        if(watched==parentWidget() && event->type()==QEvent::Resize) {
            setGeometry(parentWidget()->rect());
            if(m_displayMargins)setContentsMargins(m_displayMargins(this));
            scheduleThumbnails();
        }
        return QFrame::eventFilter(watched,event);
    }

private:
    std::function<QMargins(const QWidget*)> m_displayMargins;
    enum Mode {Recent,AllProjects};
    enum SortOrder {Newest,Name,Starred};
    struct Project {
        QString path;
        QString title;
        qint64 timestamp=0;
        QString folder;
    };

    static QString sortLabel(SortOrder order)
    {
        switch(order) {
        case Newest:return i18n("Newest");
        case Name:return i18n("Name");
        case Starred:return i18n("Starred");
        }
        return {};
    }

    static QString projectKey(const QString &path)
    {
        return MobileProjectIndex::key(path);
    }

    void requestSearchAccess()
    {
        if(hasAllFilesAccess())return;
        // This permission prompt runs a nested event loop. Android can
        // destroy the gallery/window while the user is deciding.
        const QPointer<MobileDocumentHome> home(this);
        QPointer<QMessageBox> confirm(new QMessageBox(
            QMessageBox::Question,i18n("Search for projects?"),
            i18n("Allow Android file access to find Krita projects in shared storage. "
                 "You can also open individual documents with Open file."),
            QMessageBox::Yes|QMessageBox::No,this));
        confirm->setDefaultButton(QMessageBox::Yes);
        const int decision=confirm->exec();
        delete confirm.data();
        if(decision!=QMessageBox::Yes || !home || !home->isVisible() ||
           hasAllFilesAccess())return;
        QAndroidJniObject::callStaticMethod<void>(
            "org/krita/android/MainActivity","tabletRequestAllFilesAccess","()V");
    }

    void projectActions(const QString &path,const QString &title,bool draft)
    {
        if(m_restoringVersion)return;
        if(m_projectMenu)m_projectMenu->close();
        QMenu menu(title);
        enum Action {Open=1,Duplicate,History,Star,Delete,Rename,DiscardRecovery,Forget};
        auto *heading=menu.addAction(fontMetrics().elidedText(title,Qt::ElideRight,216));
        heading->setProperty("mobileSectionHeading",true);
        const auto add=[&](const QString &label,Action action) {
            menu.addAction(label)->setData(int(action));
        };
        const QString key=projectKey(path);
        const QString draftProject=draft?MobileDraftRecovery::projectFor(path):QString();
        add(i18n("Open"),Open);
        if(!draft || draftProject.isEmpty())add(i18n("Rename…"),Rename);
        if(!draft && (isKra(title) || isKra(path)))add(i18n("Duplicate"),Duplicate);
        add(i18n("Version history"),History);
        if(!draft)add(m_starred.contains(key)?i18n("Remove star"):i18n("Star project"),Star);
        const QString recoveryPath=m_latestDrafts.value(key).absoluteFilePath();
        if(!draft && !recoveryPath.isEmpty())add(i18n("Discard recovery draft…"),DiscardRecovery);
        const QPointer<MobileDocumentHome> home(this);
        // Missing/revoked provider entries must still offer a removal route.
        // Capability flags are advisory and cannot decide menu visibility.
        add(draft?i18n("Discard draft…"):i18n("Delete…"),Delete);
        if(!draft)add(i18n("Remove from Projects…"),Forget);
        if(!home || !home->isVisible())return;
        const auto generation=m_homeListGeneration;
        m_projectMenu=mobileShowActionList(this,nullptr,menu,this,
            [this,path,title,draft,key,draftProject,recoveryPath,generation](const QVariant &chosen) {
                if(!isVisible() || generation!=m_homeListGeneration || m_restoringVersion)return;
                const auto *current=m_projectItems.value(key);
                if(!current || current->data(Qt::UserRole).toString()!=path)return;
                switch(chosen.toInt()) {
                case Forget:
                    removeProjectReference(path,title);
                    break;
                case Rename: {
                    if(!draft){renameProject(path,title);break;}
                    // A modal text prompt processes Android lifecycle events.
                    // The owning gallery may be destroyed before it returns.
                    const QPointer<MobileDocumentHome> home(this);
                    QPointer<QInputDialog> prompt(new QInputDialog(this));
                    prompt->setWindowTitle(i18n("Rename draft"));
                    prompt->setLabelText(i18n("Name"));
                    prompt->setInputMode(QInputDialog::TextInput);
                    prompt->setTextEchoMode(QLineEdit::Normal);
                    prompt->setTextValue(title);
                    const int result=prompt->exec();
                    const QString name=prompt?prompt->textValue().trimmed():QString();
                    delete prompt.data();
                    if(!home || !home->isVisible() ||
                       generation!=home->m_homeListGeneration)return;
                    if(result==QDialog::Accepted && !name.isEmpty()) {
                        if(MobileDraftRecovery::rename(path,name))showList(m_mode);
                        else {
                            QPointer<QMessageBox> warning(new QMessageBox(
                                QMessageBox::Warning,i18n("Could not rename draft"),
                                i18n("The recovery file could not be updated."),
                                QMessageBox::Ok,this));
                            warning->exec();
                            delete warning.data();
                        }
                    }
                    break;
                }
                case Open:
                    if(!draftProject.isEmpty()) {
                        MobileSavedVersionArchive::Version source;
                        source.path=path;
                        openCopy(source);
                        break;
                    }
                    {
                        // Native document loading may process Android window
                        // teardown while this callback is still on the stack.
                        const QPointer<MobileDocumentHome> home(this);
                        const bool opened=m_files && m_files->openFile(path);
                        if(!home)return;
                        if(opened)home->hide();
                        else {
                            QPointer<QMessageBox> warning(new QMessageBox(
                                QMessageBox::Warning,i18n("Drawing not opened"),
                                i18n("Could not open this drawing. Open file can renew Android file access."),
                                QMessageBox::Ok,home.data()));
                            warning->exec();
                            delete warning.data();
                        }
                    }
                    break;
                case Duplicate: {
                    MobileSavedVersionArchive::Version source;
                    const auto *item=m_projectItems.value(key);
                    source.path=item?item->data(Qt::UserRole+4).toString():path;
                    openCopy(source);
                    break;
                }
                case History:showSavedVersions(draftProject.isEmpty()?path:draftProject);break;
                case Star:
                    if(!m_starred.remove(key))m_starred.insert(key);
                    saveStars();
                    if(auto *item=m_projectItems.value(key))updateProjectLabel(item);
                    if(m_mode==AllProjects && m_sortOrder==Starred)sortProjects();
                    break;
                case DiscardRecovery:
                    if(projectKey(MobileDraftRecovery::projectFor(recoveryPath))==key)
                        discardDraft(recoveryPath);
                    break;
                case Delete:
                    if(draft)discardDraft(path);
                    else deleteProject(path,title);
                    break;
                }
            });
    }

    // Recovery copies may involve large KRA archives. Keep those
    // disk-bound jobs away from Qt's global pool, which also serves
    // interactive paint/fill work. Only one copy runs at a time.
    static QThreadPool &recoveryPool()
    {
        static QThreadPool pool;
        static const int configured=(pool.setMaxThreadCount(1),1);
        (void)configured;
        return pool;
    }

    void openCopy(const MobileSavedVersionArchive::Version &version)
    {
        if(m_restoringVersion || !isVisible())return;
        m_restoringVersion=true;
        // Never reactivate the cancellation token of an older worker
        // still unwinding after a previous gallery close.
        m_recoveryCopyCancelled->store(true);
        m_recoveryCopyCancelled=std::make_shared<std::atomic_bool>(false);
        const auto cancellation=m_recoveryCopyCancelled;
        const auto generation=m_recoveryGeneration;
        const auto expected=m_engine.openDocuments();
        for(const auto &entry:expected) {
            if(!entry.nativeView || !entry.document) {
                m_restoringVersion=false;
                return;
            }
        }
        QPointer<MobileDocumentHome> home(this);
        const QPointer<QCoreApplication> application(qApp);
        recoveryPool().start([home,application,version,expected,generation,cancellation]() {
            if(!home || !application || cancellation->load())return;
            const QString copy=MobileSavedVersionArchive::materializeRecovery(
                version,QString(),cancellation.get());
            // The recovery result may be discarded with Qt's queued
            // events during shutdown. Own the temporary file with the
            // event's closure so that even an undelivered callback removes
            // it when Qt destroys the event (or invokeMethod fails).
            const auto ownedCopy=std::shared_ptr<QString>(
                new QString(copy),[](QString *path) {
                    if(!path->isEmpty())QFile::remove(*path);
                    delete path;
                });
            if(!home || !application || cancellation->load())return;
            QMetaObject::invokeMethod(application.data(),
                [home,ownedCopy,expected,generation,cancellation]() {
                const QString &copy=*ownedCopy;
                const auto current=home?home->m_engine.openDocuments():
                    QVector<MobileEngineBridge::OpenDocument>{};
                // A recovery may open beside multiple existing canvases,
                // but never after a view was replaced or switched.
                const bool sameCanvas=home && !cancellation->load() &&
                    home->isVisible() &&
                    generation==home->m_recoveryGeneration &&
                    MobileViewIdentityGuard::sameRecoveryWorkspace(
                        expected,current);
                const bool opened=home && sameCanvas && !copy.isEmpty() && home->m_files &&
                    home->m_files->openFile(copy);
                if(!home)return;
                // A canceled older copy can finish after the gallery
                // reopens and a newer recovery begins. Only the current
                // request may clear the in-progress state.
                if(home->m_recoveryCopyCancelled==cancellation)
                    home->m_restoringVersion=false;
                if(opened)home->hide();
                else if(sameCanvas) {
                    QPointer<QMessageBox> warning(new QMessageBox(
                        QMessageBox::Warning,i18n("Drawing not opened"),
                        copy.isEmpty()?
                            i18n("This copy could not be recovered. Its archive may be damaged or unreadable. The original drawing and other versions were not changed."):
                            i18n("Could not open the project copy."),
                        QMessageBox::Ok,home.data()));
                    warning->exec();
                    delete warning.data();
                }
            },Qt::QueuedConnection);
        });
    }

    void saveStars() const
    {
        QStringList identities;
        for(const auto &identity:m_starred)identities.append(identity);
        QSettings().setValue(QStringLiteral("MobileStudio/starredProjects"),identities);
    }

    bool projectIsOpen(const QString &path) const
    {
        const QString key=projectKey(path);
        for(const auto &entry:m_engine.openDocuments()) {
            const QPointer<KisDocument> document=qobject_cast<KisDocument*>(entry.document.data());
            if(!document)continue;
            const QString current=document->path();
            if(!document)continue;
            const QString draft=document->property("_mobileDraftPath").toString();
            const QString associated=MobileDraftRecovery::projectFor(draft);
            if(projectKey(current)==key || (!associated.isEmpty() && projectKey(associated)==key))return true;
        }
        return false;
    }

    void renameProject(const QString &path,const QString &title)
    {
        const QPointer<MobileDocumentHome> home(this);
        if(projectIsOpen(path)) {
            QPointer<QMessageBox> notice(new QMessageBox(QMessageBox::Information,
                i18n("Drawing is open"),i18n("Close the drawing before renaming its file."),QMessageBox::Ok,this));
            notice->exec();delete notice.data();return;
        }
        const QString storedName=MobileSavedVersionArchive::projectName(path);
        if(!home)return;
        const QString fileTitle=QFileInfo(storedName).suffix().isEmpty()?title:storedName;
        const auto generation=m_homeListGeneration;
        QPointer<QInputDialog> prompt(new QInputDialog(this));
        prompt->setWindowTitle(i18n("Rename file"));
        prompt->setLabelText(i18n("Name (.%1)",QFileInfo(fileTitle).suffix()));
        prompt->setInputMode(QInputDialog::TextInput);
        prompt->setTextValue(QFileInfo(fileTitle).completeBaseName());
        MobileTouchScroll::styleMenuDialog(*prompt,QSize(360,240));
        const int result=prompt->exec();
        const QString requested=prompt?prompt->textValue():QString();
        delete prompt.data();
        if(!home || !home->isVisible() || generation!=m_homeListGeneration || result!=QDialog::Accepted)return;
        const QString name=MobileProjectFileOperations::fileName(fileTitle,requested);
        if(name==fileTitle)return;
        if(name.isEmpty() || projectIsOpen(path)) {
            QPointer<QMessageBox> notice(new QMessageBox(QMessageBox::Warning,i18n("File not renamed"),
                name.isEmpty()?i18n("Enter a name without slashes or control characters."):
                    i18n("Close the drawing before renaming its file."),QMessageBox::Ok,this));
            notice->exec();delete notice.data();return;
        }
        const QString renamed=MobileProjectFileOperations::rename(path,fileTitle,requested);
        if(!home)return;
        if(renamed.isEmpty()) {
            QPointer<QMessageBox> notice(new QMessageBox(QMessageBox::Warning,i18n("File not renamed"),
                i18n("The destination name may already exist, or Android no longer allows access. "
                     "Use Open file to renew access. The original file has not been replaced."),QMessageBox::Ok,this));
            notice->exec();delete notice.data();return;
        }
        const QString key=projectKey(path),newKey=projectKey(renamed);
        const bool starred=m_starred.contains(key);
        forgetProject(path);
        if(!home)return;
        if(starred){m_starred.insert(newKey);saveStars();}
        const QString actualName=MobileNativeDocumentPathPolicy::isProviderUri(renamed)?
            MobileSavedVersionArchive::projectName(renamed):QFileInfo(renamed).fileName();
        const QString display=actualName.isEmpty()?name:actualName;
        const QUrl url=MobileNativeDocumentPathPolicy::recentFileUrl(renamed);
        if(!home)return;
        if(!url.isEmpty())KisRecentFilesManager::instance()->add(url);
        if(!home)return;
        m_indexWorkers.start([path,renamed,key,newKey,display]() {
            MobileSavedVersionArchive::adoptHistory(path,renamed);
            for(const auto &draft:MobileDraftRecovery::list())
                if(projectKey(MobileDraftRecovery::projectFor(draft.absoluteFilePath()))==key)
                    MobileDraftRecovery::setProject(draft.absoluteFilePath(),renamed);
            auto entries=MobileProjectIndex::load();
            entries.erase(std::remove_if(entries.begin(),entries.end(),[&](const auto &entry){
                const QString id=projectKey(entry.path);return id==key || id==newKey;
            }),entries.end());
            entries.append({renamed,display,MobileSavedVersionArchive::projectModified(renamed),QStringLiteral("renamed")});
            MobileProjectIndex::save(entries);
        });
        addProject({renamed,display,MobileSavedVersionArchive::projectModified(renamed),{}});
        if(m_mode==AllProjects)sortProjects();
        m_message->setText(i18n("File renamed."));
        scheduleThumbnails();
    }

    void removeProjectReference(const QString &path,const QString &title)
    {
        const QPointer<MobileDocumentHome> home(this);
        QPointer<QMessageBox> confirm(new QMessageBox(QMessageBox::Question,
            i18n("Remove from Projects?"),i18n("Remove %1 from this gallery? The file and its recovery copies will remain in storage. Use Open file to add it again.",title),
            QMessageBox::Yes|QMessageBox::Cancel,this));
        confirm->setDefaultButton(QMessageBox::Cancel);
        const int result=confirm->exec();delete confirm.data();
        if(result==QMessageBox::Yes && home && home->isVisible()) {
            setProjectHidden(path,true);
            forgetProject(path);if(home)m_message->setText(i18n("Removed from Projects."));
        }
    }

    void deleteProject(const QString &path,const QString &title)
    {
        const QString key=projectKey(path);
        const QPointer<MobileDocumentHome> home(this);
        // The Android activity can destroy its window during the nested
        // confirmation event loop; never parent a stack dialog to it.
        QPointer<QMessageBox> confirm(new QMessageBox(
            QMessageBox::Question,i18n("Delete drawing?"),
            i18n("Permanently delete %1 from storage?",title),
            QMessageBox::Yes|QMessageBox::Cancel,this));
        confirm->setDefaultButton(QMessageBox::Cancel);
        const int decision=confirm->exec();
        delete confirm.data();
        if(decision!=QMessageBox::Yes || !home || !home->isVisible())return;
        for(const auto &entry:m_engine.openDocuments()) {
            const auto *document=qobject_cast<KisDocument*>(entry.document.data());
            if(!document)continue;
            const QString backing=document->property(
                "_mobileDraftPath").toString();
            const QString associated=MobileDraftRecovery::projectFor(backing);
            if(projectKey(document->path())==key ||
               (!associated.isEmpty() && projectKey(associated)==key)) {
                QPointer<QMessageBox> notice(new QMessageBox(
                    QMessageBox::Information,i18n("Drawing is open"),
                    i18n("Close the drawing before deleting its project."),
                    QMessageBox::Ok,this));
                notice->exec();
                delete notice.data();
                return;
            }
        }
        if(MobileDraftRecovery::hasProjectDraft(path)) {
            QPointer<QMessageBox> notice(new QMessageBox(
                QMessageBox::Information,i18n("Recovery edits exist"),
                i18n("This project has a recovery draft. Recover or discard "
                     "that draft before deleting the original drawing."),
                QMessageBox::Ok,this));
            notice->exec();
            delete notice.data();
            return;
        }
        const bool provider=path.startsWith(QStringLiteral("content://"));
        const auto uri=QAndroidJniObject::fromString(path);
        const bool removed=provider?QAndroidJniObject::callStaticMethod<jboolean>(
            "org/krita/android/MainActivity","tabletDeleteProject","(Ljava/lang/String;)Z",
            uri.object<jstring>()):QFile::remove(path);
        // Android's file provider may dispatch activity/window events
        // during deletion. Do not mutate a gallery destroyed by that call.
        if(!home)return;
        if(!removed) {
            QPointer<QMessageBox> notice(new QMessageBox(
                QMessageBox::Warning,i18n("Could not delete drawing"),
                i18n("Android could not delete this file. It may have been moved, removed, or become inaccessible. "
                     "Use Open file to renew access, or remove its entry from Projects."),
                QMessageBox::Cancel,this));
            auto *forget=notice->addButton(i18n("Remove from Projects"),QMessageBox::ActionRole);
            notice->exec();
            const bool removeReference=notice && notice->clickedButton()==forget;
            delete notice.data();
            if(home && removeReference){setProjectHidden(path,true);forgetProject(path);}
            return;
        }
        forgetProject(path);
        if(home)m_message->setText(i18n("Drawing deleted."));
    }

    void loadHiddenProjects()
    {
        m_hiddenProjects.clear();
        const auto keys=QSettings().value(QStringLiteral("MobileStudio/hiddenProjects")).toStringList();
        for(const auto &key:keys)m_hiddenProjects.insert(key);
    }

    bool projectIsHidden(const QString &path) const
    {
        return m_hiddenProjects.contains(projectKey(path));
    }

    void setProjectHidden(const QString &path,bool hidden)
    {
        const QString key=projectKey(path);
        if(key.isEmpty() || m_hiddenProjects.contains(key)==hidden)return;
        if(hidden)m_hiddenProjects.insert(key);else m_hiddenProjects.remove(key);
        QSettings().setValue(QStringLiteral("MobileStudio/hiddenProjects"),QStringList(m_hiddenProjects.values()));
    }

    void forgetProject(const QString &path)
    {
        const QString key=projectKey(path);
        const QPointer<MobileDocumentHome> home(this);
        auto *recent=KisRecentFilesManager::instance();
        for(const auto &entry:recent->recentFiles()) {
            const QString candidate=entry.m_url.isLocalFile()?
                entry.m_url.toLocalFile():entry.m_url.toString();
            if(projectKey(candidate)==key)recent->remove(entry.m_url);
            if(!home)return;
        }
        if(m_scanCancel)m_scanCancel->store(true);
        m_scanner.clear();++m_scanGeneration;
        m_starred.remove(key);
        saveStars();
        m_cache.remove(path);
        m_previewIconOrder.removeAll(key);
        if(auto *item=m_projectItems.take(key))delete item;
        // Serialize removal after any queued index save.
        m_indexWorkers.start([key]() {
            auto entries=MobileProjectIndex::load();
            entries.erase(std::remove_if(entries.begin(),entries.end(),[&](const auto &entry) {
                return projectKey(entry.path)==key;
            }),entries.end());
            MobileProjectIndex::save(entries);
        });
    }

    void updateProjectLabel(QListWidgetItem *item) const
    {
        const QString title=item->data(Qt::UserRole+3).toString();
        const bool starred=m_starred.contains(projectKey(item->data(Qt::UserRole).toString()));
        item->setData(Qt::UserRole+6,starred);
        item->setText(starred?QStringLiteral("★ ")+title:title);
    }

    bool draftIsOpen(const QString &path) const
    {
        for(const auto &entry:m_engine.openDocuments()) {
            if(entry.document &&
               entry.document->property("_mobileDraftPath").toString()==path)
                return true;
        }
        return false;
    }

    void discardDraft(const QString &path)
    {
        if(!isVisible() || !MobileDraftRecovery::isDraft(path))return;
        if(draftIsOpen(path)) {
            QPointer<QMessageBox> notice(new QMessageBox(
                QMessageBox::Information,i18n("Draft is open"),
                i18n("Close the drawing without saving to discard its draft."),
                QMessageBox::Ok,this));
            notice->exec();
            delete notice.data();
            return;
        }
        const QPointer<MobileDocumentHome> home(this);
        QPointer<QMessageBox> confirm(new QMessageBox(
            QMessageBox::Question,i18n("Discard draft?"),
            i18n("Discard the unsaved changes in %1?",
                 MobileDraftRecovery::title(QFileInfo(path))),
            QMessageBox::Discard|QMessageBox::Cancel,this));
        confirm->setDefaultButton(QMessageBox::Cancel);
        const int decision=confirm->exec();
        delete confirm.data();
        if(decision!=QMessageBox::Discard || !home || !home->isVisible())return;
        if(draftIsOpen(path) || !MobileDraftRecovery::isDraft(path))return;
        if(!QFile::remove(path)) {
            QPointer<QMessageBox> warning(new QMessageBox(
                QMessageBox::Warning,i18n("Could not discard draft"),
                i18n("The recovery file could not be removed."),
                QMessageBox::Ok,this));
            warning->exec();
            delete warning.data();
            return;
        }
        // The document is no longer open, so any interrupted staging
        // file belongs to this discarded draft. Do not leave a stale
        // .pending.kra consuming space or a project association behind.
        QFile::remove(path+QStringLiteral(".pending.kra"));
        QFile::remove(path+QStringLiteral(".project"));
        QFile::remove(path+QStringLiteral(".title"));
        m_cache.remove(path);
        showList(m_mode);
    }

    static bool isKra(const QString &path)
    {
        return MobileSavedVersionArchive::isKritaProjectName(QFileInfo(path).fileName());
    }

    static bool isIndexedProject(const QString &path,const QString &title=QString())
    {
        const auto supported=[](const QString &name) {
            return isKra(name) || MobileNativeDocumentPathPolicy::isPhotoshopDocumentName(
                QFileInfo(name).fileName());
        };
        // SAF document IDs often have no filename extension. Their provider
        // display name identifies a drawing; the opaque URI cannot do so.
        return supported(path) || (MobileNativeDocumentPathPolicy::isProviderUri(path) && supported(title));
    }

    static bool hasAllFilesAccess()
    {
        return QAndroidJniObject::callStaticMethod<jboolean>(
            "org/krita/android/MainActivity",
            "tabletHasAllFilesAccess","()Z");
    }

    static QIcon createPlaceholder()
    {
        QPixmap pix(120,120);
        pix.fill(QColor(48,55,65));
        QPainter painter(&pix);
        painter.setPen(QColor(177,193,207));
        painter.setBrush(QColor(68,79,94));
        painter.drawRoundedRect(QRect(22,13,76,92),8,8);
        painter.setPen(QColor(236,242,247));
        painter.drawText(QRect(22,13,76,92),Qt::AlignCenter,
                         QStringLiteral("KRA"));
        return QIcon(pix);
    }

    static QImage decodePreview(const QByteArray &bytes,
                                const std::atomic_bool *cancelled=nullptr)
    {
        if((cancelled && cancelled->load()) ||
           bytes.isEmpty() || bytes.size()>8*1024*1024)return {};
        QBuffer buffer;
        buffer.setData(bytes);
        if(!buffer.open(QIODevice::ReadOnly))return {};
        QImageReader reader(&buffer,"png");
        const QSize original=reader.size();
        if(!MobileProjectPreviewCache::safePreviewDecodeSize(original))
            return {};
        reader.setScaledSize(original.scaled(124,124,Qt::KeepAspectRatio));
        if(cancelled && cancelled->load())return {};
        const QImage result=MobileProjectPreviewCache::boundedThumbnail(reader.read());
        return cancelled && cancelled->load()?QImage():result;
    }

    static QImage preview(const QString &path,
                          const std::atomic_bool *cancelled=nullptr,bool photoshop=false)
    {
        if(cancelled && cancelled->load())return {};
        if(photoshop) {
            QFile source(path);
            if(!source.open(QIODevice::ReadOnly))return {};
            return MobilePhotoshopThumbnail::read(source,cancelled);
        }
        if(path.startsWith(QStringLiteral("content:"),Qt::CaseInsensitive)) {
            // Only Android's ContentResolver can access documents opened
            // with SAF. Read just the small embedded KRA PNG preview.
            const QAndroidJniObject uri=QAndroidJniObject::fromString(path);
            const auto data=QAndroidJniObject::callStaticObjectMethod(
                "org/krita/android/MainActivity","tabletKraPreview",
                "(Ljava/lang/String;)[B",uri.object<jstring>());
            if(!data.isValid())return {};
            QAndroidJniEnvironment env;
            const jbyteArray array=data.object<jbyteArray>();
            const jsize size=env->GetArrayLength(array);
            if(size<=0 || size>8*1024*1024 ||
               (cancelled && cancelled->load()))return {};
            QByteArray bytes;
            bytes.resize(size);
            if(bytes.size()!=size || (cancelled && cancelled->load()))return {};
            env->GetByteArrayRegion(array,0,size,
                                    reinterpret_cast<jbyte*>(bytes.data()));
            // A provider/JVM failure can leave part of the buffer
            // unreadable. Never decode incomplete or undefined bytes
            // while a JNI exception is pending on this worker thread.
            if(env->ExceptionCheck()) {
                env->ExceptionClear();
                return {};
            }
            return decodePreview(bytes,cancelled);
        }
        const QFileInfo entry(path);
        // A gallery scan may encounter truncated, linked, or enormous
        // documents. Never hand those directly to Krita's ZIP preview
        // reader, where malformed archive indexing can be expensive.
        if(!entry.isFile() || entry.isSymLink() || !entry.isReadable())return {};
        if(!isKra(path)) {
            // Imported PNG/JPEG drawings are also part of Krita's recent
            // history. Read them with the native Qt image decoder.
            QImageReader reader(path);
            const QSize size=reader.size();
            if(!MobileProjectPreviewCache::safePreviewDecodeSize(size))
                return {};
            reader.setScaledSize(size.scaled(124,124,Qt::KeepAspectRatio));
            if(cancelled && cancelled->load())return {};
            const QImage result=MobileProjectPreviewCache::boundedThumbnail(reader.read());
            return cancelled && cancelled->load()?QImage():result;
        }
        if((cancelled && cancelled->load()) ||
           !MobileProjectPreviewCache::safeLocalKraSource(path))return {};
        QScopedPointer<KoStore> store(KoStore::createStore(path,KoStore::Read));
        if(!store || store->bad())return {};
        for(const QString &part:{QStringLiteral("preview.png"),
                                 QStringLiteral("Thumbnails/thumbnail.png")}) {
            if(cancelled && cancelled->load())return {};
            if(!store->hasFile(part) || !store->open(part))continue;
            const qint64 size=store->size();
            if(size<=0 || size>8LL*1024*1024) {
                store->close();
                continue;
            }
            const QByteArray bytes=store->read(size);
            store->close();
            if(cancelled && cancelled->load())return {};
            const QImage image=decodePreview(bytes,cancelled);
            if(!image.isNull())return image;
        }
        return {};
    }

    static QString draftTitle(const QFileInfo &draft)
    {
        const QString generated=i18n("Recovered drawing %1 · %2",
            draft.lastModified().toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm")),
            draft.fileName().left(6));
        return MobileDraftRecovery::displayTitle(draft,generated);
    }

    void showList(Mode mode,bool forceScan=false)
    {
        ++m_homeListGeneration;
        if(mode!=m_mode)++m_recoveryGeneration;
        if(m_projectMenu)m_projectMenu->close();
        if(m_mode==AllProjects && m_list->count()>0)persistIndex();
        m_mode=mode;
        m_savedPreviewRevisions=MobileSavedVersionArchive::previewRevisions();
        m_forceThumbnailRefresh=forceScan;
        if(forceScan)m_cache.clear();
        m_recent->setChecked(mode==Recent);
        m_library->setChecked(mode==AllProjects);
        // The gallery displays at most 20k projects; avoid retaining
        // every historical draft in memory on a damaged recovery folder.
        // Full checkpoint/discard lookups still use the unlimited list.
        const auto drafts=MobileDraftRecovery::list(20000);
        m_latestDrafts.clear();
        QVector<Project> unnamed;
        QHash<QString,QString> draftProjects;
        for(const auto &draft:drafts) {
            const QString path=draft.absoluteFilePath();
            // Enumerating the recovery gallery runs on the UI thread.
            // A ZIP/KoStore open for every untitled draft can stall Home
            // for seconds after an app crash or with a large draft backlog.
            // The cheap bounded ZIP-header check is enough to *list* a
            // private draft; opening it still uses Krita's normal loader.
            if(!MobileDraftRecovery::hasKraHeader(path))continue;
            const auto project=MobileDraftRecovery::projectFor(path);
            if(project.isEmpty()) {
                unnamed.append({path,draftTitle(draft),
                                draft.lastModified().toMSecsSinceEpoch(),{}});
            } else {
                // list() is newest-first. Once a valid checkpoint has
                // been chosen for this project, older drafts cannot
                // replace it; skip their costly ZIP/KoStore validation.
                // Do not mark a key before validation, since a damaged
                // recent draft must not hide an older usable checkpoint.
                const QString key=projectKey(project);
                if(m_latestDrafts.contains(key))continue;
                if(!MobileDraftRecovery::hasReadableProject(path))continue;
                m_latestDrafts.insert(key,draft);
                draftProjects.insert(key,project);
            }
        }
        m_refresh->setVisible(mode==AllProjects);
        m_lastAccess=hasAllFilesAccess();
        m_access->setVisible(mode==AllProjects && !m_lastAccess);
        m_sort->setVisible(mode==AllProjects);
        m_projectItems.clear();
        m_previewIconOrder.clear();
        m_displayLimitReached=false;
        m_list->clear();
        resetThumbnailRequests();
        m_attempted.clear();
        if(m_scanCancel)m_scanCancel->store(true);
        for(const auto &draft:unnamed)addProject(draft);
        // App-owned projects remain visible without a shared-storage grant
        // and when Android has evicted an older entry from Recent.
        for(const auto &project:MobileProjectLibrary::projects())
            addProject({project.absoluteFilePath(),project.completeBaseName(),
                        project.lastModified().toMSecsSinceEpoch(),{}});
        if(mode==Recent) {
            m_message->setText(i18n("Saved projects and unfinished drawings"));
            QHash<QString,MobileProjectIndexEntry> indexed;
            for(const auto &entry:MobileProjectIndex::load())
                indexed.insert(projectKey(entry.path),entry);
            const auto recent=KisRecentFilesManager::instance()->recentFiles();
            for(auto it=recent.crbegin();it!=recent.crend();++it) {
                if(it->m_url.isEmpty())continue;
                const QString path=it->m_url.isLocalFile()?
                    it->m_url.toLocalFile():it->m_url.toString();
                if(MobileDraftRecovery::isDraft(path))continue;
                const auto known=indexed.value(projectKey(path));
                QString name=!known.title.isEmpty()?known.title:
                    it->m_displayName.isEmpty()?QFileInfo(path).fileName():it->m_displayName;
                if(!isIndexedProject(path,name) && MobileNativeDocumentPathPolicy::isProviderUri(path))
                    name=MobileSavedVersionArchive::projectName(path);
                if(!isIndexedProject(path,name))continue;
                const qint64 modified=qMax(known.modified,
                    MobileSavedVersionArchive::projectModified(path));
                addProject({path,name,modified,{}});
            }
            addMissingDraftProjects(draftProjects);
        } else {
            m_message->setText(m_lastAccess?
                i18n("Searching accessible storage for Krita and Photoshop projects…"):
                i18n("Checking accessible files and Android file grants…"));
            // Load persisted index immediately so the list is populated
            // before the background scan starts.  The scan will add new
            // entries and update timestamps; on completion the merged index
            // is saved back to disk.
            const auto indexed=MobileProjectIndex::load();
            for(const auto &e:indexed)
                if(isIndexedProject(e.path,e.title))addProject({e.path,e.title,e.modified,{}});
            // Always include Krita's Recent files in All Projects so SAF
            // documents that live outside the scan roots are never missing.
            {
                const auto recent=KisRecentFilesManager::instance()->recentFiles();
                for(auto it=recent.crbegin();it!=recent.crend();++it) {
                    if(it->m_url.isEmpty())continue;
                    const QString p=it->m_url.isLocalFile()?
                        it->m_url.toLocalFile():it->m_url.toString();
                    if(p.isEmpty() || MobileDraftRecovery::isDraft(p))continue;
                    const auto *known=m_projectItems.value(projectKey(p));
                    QString name=known?known->data(Qt::UserRole+3).toString():
                        it->m_displayName.isEmpty()?QFileInfo(p).fileName():it->m_displayName;
                    if(!isIndexedProject(p,name) && MobileNativeDocumentPathPolicy::isProviderUri(p))
                        name=MobileSavedVersionArchive::projectName(p);
                    if(!isIndexedProject(p,name))continue;
                    const qint64 mod=qMax(known?known->data(Qt::UserRole+1).toLongLong():0,
                        MobileSavedVersionArchive::projectModified(p));
                    addProject({p,name,mod,{}});
                }
            }
            addMissingDraftProjects(draftProjects);
            // Keep the index visible during refresh and reuse it between scans.
            const qint64 now=QDateTime::currentMSecsSinceEpoch();
            const QSettings settings;
            const qint64 last=settings.value(
                QStringLiteral("MobileStudio/projectIndexKraPsdScanMs"),0).toLongLong();
            const qint64 partial=settings.value(
                QStringLiteral("MobileStudio/projectIndexKraPsdPartialScanMs"),0).toLongLong();
            const bool complete=last>0 && last<=now && now-last<24LL*60*60*1000;
            const bool coolingDown=partial>0 && partial<=now && now-partial<10LL*60*1000;
            const bool needsScan=forceScan || (!complete && !coolingDown);
            if(needsScan) {
                if(m_list->count()>0) {
                    m_message->setText(i18n("Updating saved projects in background…"));
                    // Retain newly opened Recent files even if a long scan
                    // is canceled when the user switches away from Home.
                    persistIndex();
                }
                startScan(forceScan);
            } else {
                const int count=m_list->count();
                m_message->setText(!complete && count>0?
                    i18n("%1 indexed projects. Tap Refresh to finish searching shared storage.",count):
                    count==0?
                    i18n("No indexed projects. Tap Refresh or use Open file."):
                    i18np("%1 indexed project", "%1 indexed projects",count));
                // New recent entries are remembered immediately rather than
                // waiting for a full scan to finish.
                persistIndex();
            }
        }
        if(mode!=AllProjects && m_list->count()==0) {
            auto *empty=new QListWidgetItem(i18n("No projects yet. Create a canvas or open a file."),m_list);
            empty->setFlags(Qt::NoItemFlags);
        }
        if(mode==AllProjects)sortProjects();
        else filterItems();
    }

    void addMissingDraftProjects(const QHash<QString,QString> &draftProjects)
    {
        for(auto it=draftProjects.cbegin();it!=draftProjects.cend();++it) {
            if(m_projectItems.contains(it.key()))continue;
            const QString &path=it.value();
            addProject({path,MobileSavedVersionArchive::projectName(path),
                        MobileSavedVersionArchive::projectModified(path),{}});
        }
    }

    void addProject(const Project &project)
    {
        if(project.path.isEmpty() || projectIsHidden(project.path))return;
        const QString key=projectKey(project.path);
        auto found=m_projectItems.find(key);
        if(found!=m_projectItems.end()) {
            // Scanned results can be newer than the persisted index. Update
            // the metadata and invalidate a stale thumbnail, rather than
            // duplicating the tile or retaining its old preview forever.
            auto *item=found.value();
            const QString existingPath=item->data(Qt::UserRole).toString();
            const qint64 previous=item->data(Qt::UserRole+1).toLongLong();
            const bool refreshedPath=existingPath!=project.path;
            const bool modified=project.timestamp>0 && project.timestamp!=previous;
            // An index record may carry an older SAF tree/direct URI for
            // this same canonical document. Replace it with the most
            // recently discovered usable location (Recent or current scan),
            // otherwise the tile can keep opening a stale provider grant.
            // Do not change the canonical key or any version-history files.
            if(refreshedPath) {
                item->setData(Qt::UserRole,project.path);
                const QString location=project.folder.isEmpty()?
                    project.path:project.folder;
                item->setData(Qt::UserRole+2,location);
                item->setToolTip(location);
                m_cache.remove(existingPath);
            }
            if(modified)
                item->setData(Qt::UserRole+1,project.timestamp);
            if(!project.title.isEmpty() && item->data(Qt::UserRole+3).toString()!=project.title) {
                item->setData(Qt::UserRole+3,project.title);
                updateProjectLabel(item);
                filterItem(item,m_search->text().trimmed());
            }
            if(refreshedPath || modified) {
                m_cache.remove(project.path);
                updatePreviewSource(item);
                filterItem(item,m_search->text().trimmed());
                scheduleThumbnails();
            }
            return;
        }
        // Combining a full saved index with a fresh scan must not
        // allocate an unbounded number of QWidget list entries/icons.
        // Existing entries are still updated by the branch above.
        if(m_mode==AllProjects && m_projectItems.size()>=20000) {
            m_displayLimitReached=true;
            return;
        }
        auto *item=new QListWidgetItem(m_placeholder,project.title,m_list);
        m_projectItems.insert(key,item);
        item->setData(Qt::UserRole,project.path);
        item->setData(Qt::UserRole+1,project.timestamp);
        item->setData(Qt::UserRole+3,project.title);
        updateProjectLabel(item);
        const QString location=project.folder.isEmpty()?
            project.path:project.folder;
        item->setData(Qt::UserRole+2,location);
        item->setToolTip(location);
        filterItem(item,m_search->text().trimmed());
        updatePreviewSource(item);
    }

    void updatePreviewSource(QListWidgetItem *item)
    {
        const QString project=item->data(Qt::UserRole).toString();
        const qint64 savedTime=qMax(item->data(Qt::UserRole+1).toLongLong(),
            m_savedPreviewRevisions.value(projectKey(project)).toLongLong());
        const auto draft=m_latestDrafts.value(projectKey(project));
        const qint64 draftTime=draft.lastModified().toMSecsSinceEpoch();
        const bool useDraft=draftTime>savedTime;
        const QString path=useDraft?draft.absoluteFilePath():project;
        const qint64 modified=useDraft?draftTime:savedTime;
        item->setData(Qt::UserRole+4,path);
        item->setData(Qt::UserRole+5,modified);
        m_attempted.remove(path);
        const auto cached=m_cache.find(path);
        if(cached!=m_cache.end() && cached->modified==modified) {
            item->setIcon(cached->icon);
            retainPreviewIcon(item);
        } else {
            if(cached!=m_cache.end())m_cache.erase(cached);
            m_previewIconOrder.removeAll(projectKey(project));
            item->setIcon(m_placeholder);
        }
    }

    // A bounded PNG cache is insufficient on its own: QListWidgetItem
    // keeps a second QIcon reference even after its cache entry is
    // evicted. Retire icons from previously visited, offscreen rows so
    // scrolling through thousands of paintings cannot retain them all.
    void retainPreviewIcon(QListWidgetItem *item)
    {
        if(!item)return;
        const QString key=projectKey(item->data(Qt::UserRole).toString());
        m_previewIconOrder.removeAll(key);
        m_previewIconOrder.append(key);
        constexpr int maxResidentIcons=128;
        while(m_previewIconOrder.size()>maxResidentIcons) {
            const QString oldKey=m_previewIconOrder.takeFirst();
            auto *old=m_projectItems.value(oldKey);
            if(!old)continue;
            const QString path=old->data(Qt::UserRole+4).toString();
            const qint64 revision=old->data(Qt::UserRole+5).toLongLong();
            old->setIcon(m_placeholder);
            m_cache.remove(path);
            // Reentering this row should load its preview again.
            m_attempted.remove(path);
        }
    }

    void startScan(bool fullScan)
    {
        // Keep identities loaded from the index and Recent. Clearing them
        // here would duplicate every indexed project during the scan.
        // Refresh can be tapped repeatedly while the one-thread scanner
        // is busy. Cancel the active scan and discard older queued scans
        // before scheduling the newest request; otherwise each refresh
        // accumulates a superseded runnable and delays the latest result.
        if(m_scanCancel)m_scanCancel->store(true);
        m_scanner.clear();
        const auto cancel=std::make_shared<std::atomic_bool>(false);
        m_scanCancel=cancel;
        const int generation=++m_scanGeneration;
        m_scanDiscoveredCount=0;
        QPointer<MobileDocumentHome> home(this);
        const QPointer<QCoreApplication> application(qApp);
        const bool broadAccess=m_lastAccess;
        // The scanner can outrun a busy UI by thousands of 32-item
        // batches. Bound outstanding queued deliveries to avoid an
        // unbounded event-queue/memory backlog on large storage trees.
        const auto queued=std::make_shared<std::atomic_int>(0);
        m_scanner.start([home,application,cancel,queued,generation,fullScan,broadAccess]() {
            // Prioritize common directories during a timed background scan.
            // Refresh walks all accessible shared directories.
            QElapsedTimer timer;
            timer.start();
            const qint64 automaticLimitMs=12000;
            bool truncated=false;
            bool limitReached=false;
            const auto androidList=[](const char *method) {
                const auto result=QAndroidJniObject::callStaticObjectMethod(
                    "org/krita/android/MainActivity",method,"()Ljava/lang/String;");
                return QJsonDocument::fromJson(result.toString().toUtf8()).array();
            };
            QStringList roots,common;
            for(const auto &volume:androidList("tabletProjectRoots")) {
                const QString root=volume.toString();
                if(root.isEmpty())continue;
                if(broadAccess)roots.append(root);
                for(const auto &folder:{QStringLiteral("Pictures"),QStringLiteral("Documents"),
                                       QStringLiteral("Download")})
                    common.append(QDir(root).filePath(folder));
            }
            roots.append(common);
            QSet<QString> seen,visited;
            // A complete Android storage tree may contain millions of
            // directories. Bound the in-memory traversal and project
            // list to the same 20k entries supported by the JSON index.
            constexpr int maxScannedProjects=20000;
            constexpr int maxVisitedDirectories=50000;
            int discovered=0;
            QVector<Project> batch;
            const auto deliverBatch=[&]() {
                if(batch.isEmpty() || cancel->load())return;
                constexpr int maxQueuedBatches=8;
                while(queued->load(std::memory_order_acquire)>=maxQueuedBatches) {
                    // With no Qt event loop, queued batches cannot drain.
                    // Do not strand the thread pool during application exit.
                    if(cancel->load() || !application)return;
                    QThread::msleep(10);
                }
                if(cancel->load())return;
                auto deliver=std::move(batch);
                batch.clear();
                if(!application || cancel->load())return;
                queued->fetch_add(1,std::memory_order_release);
                if(!QMetaObject::invokeMethod(application.data(),
                    [home,cancel,queued,generation,deliver]() {
                        queued->fetch_sub(1,std::memory_order_acq_rel);
                        if(home && !cancel->load())
                            home->appendBatch(generation,deliver);
                    },Qt::QueuedConnection))
                    queued->fetch_sub(1,std::memory_order_acq_rel);
            };
            while(!roots.isEmpty() && !cancel->load() && application) {
                if(discovered>=maxScannedProjects ||
                   visited.size()>=maxVisitedDirectories) {
                    truncated=true;
                    limitReached=true;
                    break;
                }
                if(!fullScan && timer.elapsed()>automaticLimitMs) {
                    truncated=true;
                    break;
                }
                const QString root=roots.takeLast();
                if(visited.contains(root))continue;
                visited.insert(root);
                QDirIterator it(root,QDir::Dirs|QDir::Files|QDir::Hidden|
                    QDir::NoDotAndDotDot|QDir::NoSymLinks);
                while(!cancel->load() && application && it.hasNext()) {
                    if(discovered>=maxScannedProjects ||
                       visited.size()>=maxVisitedDirectories ||
                       roots.size()>=maxVisitedDirectories) {
                        truncated=true;
                        limitReached=true;
                        break;
                    }
                    if(!fullScan && timer.elapsed()>automaticLimitMs) {
                        truncated=true;
                        break;
                    }
                    const QString path=it.next();
                    const QFileInfo info=it.fileInfo();
                    if(info.isDir()) {
                        if(!info.fileName().startsWith(QLatin1Char('.')) &&
                           !path.endsWith(QStringLiteral("/Android/data")) &&
                           !path.endsWith(QStringLiteral("/Android/obb")))
                            roots.append(path);
                    } else if(info.isReadable() && isIndexedProject(path) &&
                              !info.fileName().startsWith(QLatin1Char('.'))) {
                        const QString canonical=QDir::cleanPath(path);
                        if(seen.contains(canonical))continue;
                        seen.insert(canonical);
                        ++discovered;
                        batch.append({path,info.fileName(),
                                      info.lastModified().toMSecsSinceEpoch(),{}});
                        if(batch.size()>=32)deliverBatch();
                    }
                }
                if(limitReached)break;
            }
            deliverBatch();
            if(cancel->load())return;
            if(cancel->load() || !application)return;
            for(const auto &project:androidList("tabletGrantedProjects")) {
                if(cancel->load() || !application)return;
                if(discovered>=maxScannedProjects) {
                    truncated=true;
                    limitReached=true;
                    break;
                }
                const auto entry=project.toObject();
                if(seen.contains(QDir::cleanPath(entry.value(QStringLiteral("localPath")).toString())))
                    continue;
                ++discovered;
                batch.append({entry.value(QStringLiteral("uri")).toString(),
                              entry.value(QStringLiteral("name")).toString(),
                              qint64(entry.value(QStringLiteral("modified")).toDouble()),
                              entry.value(QStringLiteral("folder")).toString()});
                if(batch.size()>=32)deliverBatch();
            }
            deliverBatch();
            if(!application)return;
            QMetaObject::invokeMethod(application.data(),
                [home,cancel,generation,truncated,limitReached]() {
                if(home && !cancel->load())
                    home->finishScan(generation,truncated,limitReached);
            },Qt::QueuedConnection);
        });
    }

    void appendBatch(int generation,const QVector<Project> &projects)
    {
        if(generation!=m_scanGeneration || m_mode!=AllProjects)return;
        for(const auto &p:projects)addProject(p);
        m_scanDiscoveredCount+=projects.size();
        if(m_scanDiscoveredCount>0)
            m_message->setText(i18np(
                "Checking folders… %1 project discovered",
                "Checking folders… %1 projects discovered",
                m_scanDiscoveredCount));
        scheduleThumbnails();
    }

    void persistIndex()
    {
        QVector<MobileProjectIndexEntry> entries;
        entries.reserve(m_list->count());
        for(int i=0;i<m_list->count();++i) {
            const auto *item=m_list->item(i);
            if(!item || item->data(Qt::UserRole).toString().isEmpty())continue;
            MobileProjectIndexEntry entry;
            entry.path=item->data(Qt::UserRole).toString();
            if(MobileDraftRecovery::isDraft(entry.path))continue;
            entry.title=item->data(Qt::UserRole+3).toString();
            entry.modified=item->data(Qt::UserRole+1).toLongLong();
            entry.source=QStringLiteral("index");
            entries.append(entry);
        }
        // Several gallery refreshes can queue 20k-entry snapshots while
        // the scanner is busy. Retain only the latest pending snapshot;
        // one worker drains it and reruns if a refresh arrived mid-write.
        const auto state=m_indexWriteState;
        bool schedule=false;
        {
            QMutexLocker guard(&state->mutex);
            state->latest=std::move(entries);
            if(!state->queued) {
                state->queued=true;
                schedule=true;
            }
        }
        if(!schedule)return;
        m_indexWorkers.start([state]() {
            for(;;) {
                QVector<MobileProjectIndexEntry> latest;
                {
                    QMutexLocker guard(&state->mutex);
                    latest.swap(state->latest);
                }
                MobileProjectIndex::save(
                    MobileProjectIndex::merge(MobileProjectIndex::load(),latest));
                QMutexLocker guard(&state->mutex);
                if(state->latest.isEmpty()) {
                    state->queued=false;
                    return;
                }
            }
        });
    }

    void finishScan(int generation,bool truncated,bool limitReached)
    {
        if(generation!=m_scanGeneration || m_mode!=AllProjects)return;
        m_scanCancel.reset();
        sortProjects();
        const int count=m_list->count();
        if(limitReached || m_displayLimitReached) {
            m_message->setText(i18n(
                "%1 indexed projects. Storage scan reached its safety limit; "
                "use Open file to open any missing projects.",count));
        } else if(truncated) {
            m_message->setText(
                i18n("%1 indexed projects. Tap Refresh to finish searching shared storage.",count));
        } else {
            m_message->setText(count==0?
                i18n("No projects found. Try Open file."):
                i18np("%1 project found", "%1 projects found",count));
        }
        QSettings settings;
        settings.setValue(truncated?QStringLiteral("MobileStudio/projectIndexKraPsdPartialScanMs"):
                                   QStringLiteral("MobileStudio/projectIndexKraPsdScanMs"),
                          QDateTime::currentMSecsSinceEpoch());
        if(!truncated)settings.remove(QStringLiteral("MobileStudio/projectIndexKraPsdPartialScanMs"));
        persistIndex();
    }

    void sortProjects()
    {
        if(m_list->count()<2) {
            filterItems();
            return;
        }
        const auto selected=m_list->currentItem();
        const auto top=m_list->itemAt(QPoint(4,4));
        m_list->setUpdatesEnabled(false);
        QList<QListWidgetItem*> sorted;
        while(m_list->count())sorted.append(m_list->takeItem(0));
        std::stable_sort(sorted.begin(),sorted.end(),
            [this](QListWidgetItem *a,QListWidgetItem *b) {
                const qint64 am=a->data(Qt::UserRole+5).toLongLong();
                const qint64 bm=b->data(Qt::UserRole+5).toLongLong();
                if(m_sortOrder==Starred) {
                    const bool aStar=a->data(Qt::UserRole+6).toBool();
                    const bool bStar=b->data(Qt::UserRole+6).toBool();
                    if(aStar!=bStar)return aStar;
                }
                if(m_sortOrder!=Name && am!=bm)return am>bm;
                const int name=QString::localeAwareCompare(
                    a->data(Qt::UserRole+3).toString().toCaseFolded(),
                    b->data(Qt::UserRole+3).toString().toCaseFolded());
                return name==0?am>bm:name<0;
            });
        for(QListWidgetItem *item:sorted)m_list->addItem(item);
        filterItems();
        if(selected && !selected->isHidden())m_list->setCurrentItem(selected);
        if(top && !top->isHidden())m_list->scrollToItem(top,QAbstractItemView::PositionAtTop);
        m_list->setUpdatesEnabled(true);
    }

    void filterItem(QListWidgetItem *item,const QString &query) const
    {
        item->setHidden(!query.isEmpty() &&
            !item->data(Qt::UserRole+3).toString().contains(query,Qt::CaseInsensitive));
    }

    void filterItems()
    {
        const QString query=m_search->text().trimmed();
        for(int i=0;i<m_list->count();++i)filterItem(m_list->item(i),query);
        scheduleThumbnails();
    }

    static QImage cachedPreview(const QString &path,qint64 revision,bool refresh,
                                const std::atomic_bool *cancelled,bool photoshop=false)
    {
        if(cancelled->load())return {};
        // A missing app-private data root must disable disk thumbnails,
        // not silently resolve "project-thumbs" against the process CWD.
        const QString dataRoot=QStandardPaths::writableLocation(
            QStandardPaths::AppDataLocation);
        const MobileProjectPreviewCache cache(dataRoot.isEmpty()?QString():
            QDir(dataRoot).filePath(QStringLiteral("project-thumbs")));
        QImage image=refresh?QImage():cache.load(path,revision,cancelled);
        // A gallery dismissal or refresh may cancel this work while the
        // previous cached PNG is being decoded. Do not start the much
        // more expensive project/SAF preview extraction afterward.
        if(cancelled->load())return {};
        if(image.isNull()) {
            image=preview(path,cancelled,photoshop);
            if(cancelled->load())return {};
            cache.store(path,revision,image,cancelled);
        }
        return cancelled->load()?QImage():image;
    }

    void scheduleThumbnails()
    {
        if(!isVisible() || !m_list)return;
        if(m_thumbnailScheduled)return;
        m_thumbnailScheduled=true;
        QTimer::singleShot(50,this,[this]() {
            m_thumbnailScheduled=false;
            requestVisibleThumbnails();
        });
    }

    void resetThumbnailRequests()
    {
        m_previewCancelled->store(true);
        m_previewCancelled=std::make_shared<std::atomic_bool>(false);
        m_thumbnails.clear();
        m_pending.clear();
    }

    void requestVisibleThumbnails()
    {
        if(!isVisible())return;
        const QRect region=m_list->viewport()->rect().adjusted(0,-170,0,170);
        int budget=qMin(10,12-m_pending.size());
        // At the end of a 20k-project list, walking every preceding
        // QListWidgetItem on every scroll/completion can stall Android's
        // UI thread. Start near the first visible row and stop once the
        // following rows are below the overscan region.
        int firstRow=0;
        if(auto *first=m_list->itemAt(QPoint(8,8)))
            firstRow=qMax(0,m_list->row(first)-8);
        for(int i=firstRow;i<m_list->count() && budget>0;++i) {
            auto *item=m_list->item(i);
            if(item->isHidden())continue;
            const QRect bounds=m_list->visualItemRect(item);
            if(bounds.isValid() && bounds.top()>region.bottom())break;
            if(!bounds.intersects(region))continue;
            const QString project=item->data(Qt::UserRole).toString();
            const QString path=item->data(Qt::UserRole+4).toString();
            const qint64 modified=item->data(Qt::UserRole+5).toLongLong();
            const bool photoshop=path==project &&
                MobileNativeDocumentPathPolicy::isPhotoshopDocumentName(
                    item->data(Qt::UserRole+3).toString());
            const auto request=qMakePair(path,modified);
            const auto cached=m_cache.constFind(path);
            if(path.isEmpty() || m_pending.contains(request) ||
               (m_attempted.contains(path) && m_attempted.value(path)==modified) ||
               (cached!=m_cache.cend() && cached->modified==modified))continue;
            m_pending.insert(request);
            --budget;
            const QPointer<MobileDocumentHome> home(this);
            const QPointer<QCoreApplication> application(qApp);
            const auto cancelled=m_previewCancelled;
            const bool refresh=m_forceThumbnailRefresh;
            m_thumbnails.start([home,application,project,request,cancelled,refresh,photoshop]() {
                if(cancelled->load() || !application)return;
                const QImage image=cachedPreview(request.first,request.second,refresh,cancelled.get(),photoshop);
                if(cancelled->load() || !application)return;
                QMetaObject::invokeMethod(application.data(),
                    [home,project,request,image,cancelled]() {
                    if(cancelled->load() || !home)return;
                    home->m_pending.remove(request);
                    const auto &path=request.first;
                    const auto modified=request.second;
                    auto *current=home->m_projectItems.value(projectKey(project));
                    if(!current || current->data(Qt::UserRole).toString()!=project ||
                       current->data(Qt::UserRole+4).toString()!=path ||
                       current->data(Qt::UserRole+5).toLongLong()!=modified) {
                        // A scan or save replaced this project while decoding.
                        // Let the current revision request its own preview.
                        home->scheduleThumbnails();
                        return;
                    }
                    home->m_attempted.insert(path,modified);
                    if(!image.isNull()) {
                        if(home->m_cache.size()>=96)home->m_cache.erase(
                            home->m_cache.begin());
                        const QIcon icon(QPixmap::fromImage(image));
                        home->m_cache.insert(path,{icon,modified});
                        current->setIcon(icon);
                        home->retainPreviewIcon(current);
                    }
                    home->scheduleThumbnails();
                },Qt::QueuedConnection);
            });
        }
    }

    MobileEngineBridge m_engine;
    QSharedPointer<MobileDocumentHostPort> m_files;
    QListWidget *m_list=nullptr;
    QPushButton *m_recent=nullptr,*m_library=nullptr;
    QPushButton *m_refresh=nullptr,*m_access=nullptr,*m_sort=nullptr;
    QLineEdit *m_search=nullptr;
    QLabel *m_message=nullptr;
    QIcon m_placeholder;
    Mode m_mode=Recent;
    bool m_lastAccess=false;
    SortOrder m_sortOrder=Newest;
    QSet<QString> m_starred;
    QSet<QString> m_hiddenProjects;
    QPointer<MobileTransientPanel> m_projectMenu;
    bool m_restoringVersion=false;
    std::shared_ptr<std::atomic_bool> m_recoveryCopyCancelled=
        std::make_shared<std::atomic_bool>(false);
    quint64 m_recoveryGeneration=0;
    quint64 m_homeListGeneration=0;
    bool m_thumbnailScheduled=false;
    bool m_forceThumbnailRefresh=false;
    int m_scanGeneration=0;
    int m_scanDiscoveredCount=0;
    std::shared_ptr<std::atomic_bool> m_scanCancel;
    struct IndexWriteState {
        QMutex mutex;
        QVector<MobileProjectIndexEntry> latest;
        bool queued=false;
    };
    std::shared_ptr<IndexWriteState> m_indexWriteState=
        std::make_shared<IndexWriteState>();
    struct RecentWriteState {
        QMutex mutex;
        QSet<QString> paths;
        bool queued=false;
    };
    std::shared_ptr<RecentWriteState> m_recentWriteState=
        std::make_shared<RecentWriteState>();
    // Only m_scanner is cleared on refresh. Durable index writes and
    // maintenance stay queued in the separate single-threaded pool.
    QThreadPool m_scanner,m_indexWorkers,m_thumbnails;
    QHash<QString,QListWidgetItem*> m_projectItems;
    bool m_displayLimitReached=false;
    QHash<QString,QFileInfo> m_latestDrafts;
    QVariantMap m_savedPreviewRevisions;
    QSet<QPair<QString,qint64>> m_pending;
    // At most one attempted revision per project; repeated edits must not
    // accumulate historical failed-preview records across a long session.
    QHash<QString,qint64> m_attempted;
    struct CachedPreview {QIcon icon; qint64 modified=0;};
    QHash<QString,CachedPreview> m_cache;
    QList<QString> m_previewIconOrder;
    std::shared_ptr<std::atomic_bool> m_previewCancelled=
        std::make_shared<std::atomic_bool>(false);
};
#endif
