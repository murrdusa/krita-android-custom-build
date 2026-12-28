#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Build the production gallery action definitions against Qt-only metadata."""
from pathlib import Path
import os
import subprocess
import tempfile
repo=Path(__file__).resolve().parents[1]
source=(repo/'mobile_core/document_home.h').read_text()
start=source.index('        QMenu menu(title);',source.index('    void projectActions('))
menu=source[start:source.index('        if(!home || !home->isVisible())return;',start)]
start=source.index('    static bool isIndexedProject(')
classification=source[start:source.index('    static bool hasAllFilesAccess()',start)]
start=source.index('    void loadHiddenProjects()')
visibility=source[start:source.index('    void forgetProject(',start)]
fixture=r'''
#include <QtWidgets>
#include "mobile_core/touch_action_picker.h"
#include "mobile_core/native_document_path_policy.h"
#include "mobile_core/saved_version_archive.h"
#define i18n QObject::tr
struct MobileDraftRecovery {static QString projectFor(const QString &){return {};}};
struct MobileDocumentHome:QWidget {
    QSet<QString> m_starred,m_hiddenProjects;QHash<QString,QFileInfo> m_latestDrafts;
    static QString projectKey(const QString &path){return MobileSavedVersionArchive::canonicalIdentity(path);}
    static bool isKra(const QString &path){return path.endsWith(".kra",Qt::CaseInsensitive);}
    /* CLASSIFICATION */
    /* VISIBILITY */
    QStringList actions(const QString &path,const QString &title,bool draft=false) {
        /* PRODUCTION */
        QStringList labels;for(auto *action:menu.actions())labels.append(action->text());return labels;
    }
};
static void check(bool ok,const char *message){if(!ok)qFatal("%s",message);}
int main(int argc,char **argv){QApplication app(argc,argv);MobileDocumentHome home;home.show();
    QTemporaryDir settings;QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,settings.path());
    app.setOrganizationName("StudioTests");app.setApplicationName("GalleryVisibility");
    const QString local="/storage/emulated/0/Drawings/art.kra";
    const QString alias="content://com.android.externalstorage.documents/document/primary%3ADrawings%2Fart.kra";
    home.setProjectHidden(local,true);
    check(home.projectIsHidden(alias),"provider alias bypassed removed project visibility");
    MobileDocumentHome restarted;restarted.loadHiddenProjects();
    check(restarted.projectIsHidden(local),"removed project returned after gallery restart");
    restarted.setProjectHidden(alias,false);
    home.loadHiddenProjects();
    check(!home.projectIsHidden(local),"explicitly reopened drawing stayed hidden");
    const QString provider="content://downloads/document/1341";
    for(const auto &name:{"Drawing.kra","Drawing.KRA","Layers.psd","Large.psb"})
        check(home.isIndexedProject(provider,name),"opaque Android document ID hid a native drawing");
    for(const auto &name:{"Photo.png","Photo.jpg","Archive.kra.zip","1341",""})
        check(!home.isIndexedProject(provider,name),"non-project provider file entered drawing gallery");
    check(!home.isIndexedProject("/tmp/photo.png","Drawing.kra"),"a local title overrode its actual format");
    for(const auto &path:{QString("/tmp/drawing.kra"),QString("content://downloads/document/1341")}){
        const auto actions=home.actions(path,"Drawing.kra");
        check(actions.contains("Rename…"),"saved file has no Rename action");
        check(actions.contains("Delete…"),"unavailable provider file hid Delete");
        check(actions.contains("Remove from Projects…"),"stale gallery reference has no removal route");
        check(actions.contains("Version history") && actions.contains("Open"),"file menu lost existing operations");
    }
    check(home.actions("/private/projects/id/Artwork.kra","Artwork").contains("Duplicate"),"extension-free gallery title hid native project actions");
    const auto draft=home.actions("/private/draft.kra","Draft",true);
    check(draft.contains("Rename…") && draft.contains("Discard draft…") && !draft.contains("Delete…"),"draft menu was confused with a saved file");
    qInfo("PASS: production Home menus, opaque provider formats, persistent removal, canonical aliases, reopening and preserved draft actions");
}
'''.replace('        /* PRODUCTION */',menu).replace('    /* CLASSIFICATION */',classification).replace('    /* VISIBILITY */',visibility)
with tempfile.TemporaryDirectory() as directory:
    out=Path(directory);cpp=out/'home_menu.cpp';cpp.write_text(fixture)
    flags=subprocess.check_output(['pkg-config','--cflags','--libs','Qt5Widgets'],text=True).split()
    binary=out/'home_menu'
    subprocess.run(['c++','-std=c++17','-fPIC','-O1','-g','-DKRITA_MOBILE_QT_TEST','-I'+str(repo),str(cpp),'-o',str(binary),*flags],check=True)
    subprocess.run([str(binary)],env={**os.environ,'QT_QPA_PLATFORM':'offscreen'},check=True)
