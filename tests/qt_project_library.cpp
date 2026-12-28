/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <QCoreApplication>
#include <QTemporaryDir>
#include <QFile>
#include "mobile_core/project_library.h"
#include "mobile_core/open_document_destination_policy.h"
static void check(bool ok,const char *message){if(!ok)qFatal("%s",message);}
int main(int argc,char **argv){
    QCoreApplication app(argc,argv);QStandardPaths::setTestModeEnabled(true);
    app.setOrganizationName("StudioTests");app.setApplicationName("ProjectLibrary-"+QUuid::createUuid().toString(QUuid::WithoutBraces));
    const QString first=MobileProjectLibrary::allocate("../../Sketch: draft"),second=MobileProjectLibrary::allocate("../../Sketch: draft");
    check(!first.isEmpty() && first!=second && first.startsWith(MobileProjectLibrary::directory()+"/"),"new projects collide or escape library");
    check(!QFileInfo(first).fileName().contains('/') && !QFileInfo(first).fileName().contains(':'),"project name was not sanitized");
    check(MobileProjectLibrary::projects().isEmpty(),"unwritten project was shown as saved");
    {QFile file(first);check(file.open(QIODevice::WriteOnly) && file.write("PK\x03\x04 saved")==10,"project fixture failed");}
    check(MobileProjectLibrary::projects().size()==1,"saved project missing from library");
    {QFile file(first);check(file.open(QIODevice::WriteOnly) && file.write("PK\x03\x04 updated")==12,"repeat save fixture failed");}
    check(MobileProjectLibrary::projects().size()==1,"repeat project save duplicated gallery entry");
    const QString local="/storage/emulated/0/Drawings/art.kra";
    const QString provider="content://com.android.externalstorage.documents/tree/primary%3ADrawings/document/primary%3ADrawings%2Fart.kra";
    check(MobileSavedVersionArchive::canonicalIdentity(provider)==MobileSavedVersionArchive::canonicalIdentity(local),"picker and storage scan duplicated one project");
    check(MobileOpenDocumentDestinationPolicy::sameFile(provider,local),"provider alias bypassed destination protection");
    check(MobileSavedVersionArchive::canonicalIdentity("content://cloud.example/document/primary%3ADrawings%2Fart.kra")!=MobileSavedVersionArchive::canonicalIdentity(local),"cloud provider incorrectly merged with shared storage");
    QDir(MobileProjectLibrary::directory()).removeRecursively();
    qInfo("PASS: owned project destinations, repeat-save gallery identity, safe names and SAF/filesystem deduplication");
}
