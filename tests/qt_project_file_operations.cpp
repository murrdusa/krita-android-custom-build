/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <QCoreApplication>
#include <QTemporaryDir>
#include "mobile_core/project_file_operations.h"
#include "mobile_core/saved_version_archive.h"
#include "mobile_core/mobile_draft_recovery.h"
static void check(bool ok,const char *message){if(!ok)qFatal("%s",message);}
static void write(const QString &path,const QByteArray &bytes){QFile file(path);check(file.open(QIODevice::WriteOnly)&&file.write(bytes)==bytes.size(),"write fixture");}
static QByteArray read(const QString &path){QFile file(path);check(file.open(QIODevice::ReadOnly),"read fixture");return file.readAll();}
int main(int argc,char **argv){
    QCoreApplication app(argc,argv);QTemporaryDir root;check(root.isValid(),"temporary project folder");
    using Ops=MobileProjectFileOperations;
    check(Ops::fileName("Sketch.kra","New name")=="New name.kra" &&
          Ops::fileName("Sketch.kra","New name.KRA")=="New name.kra" &&
          Ops::fileName("Sketch.psd","Layered")=="Layered.psd","rename lost or duplicated extension");
    for(const auto &name:{""," ","..","../outside","folder/file","folder\\file","line\nbreak"})
        check(Ops::fileName("Sketch.kra",name).isEmpty(),"unsafe filename was accepted");
    const QString old=root.filePath("Sketch.kra"),collision=root.filePath("Existing.kra");
    const QByteArray pixels=QByteArray::fromHex("504b0304")+"original artwork",other=QByteArray::fromHex("504b0304")+"other artwork";
    write(old,pixels);write(collision,other);
    check(Ops::rename(old,"Sketch.kra","Existing").isEmpty() && read(old)==pixels && read(collision)==other,"rename overwrote an existing drawing");
    const QString archive=root.filePath("history");
    check(MobileSavedVersionArchive::snapshot(old,archive),"create project history");
    const QString renamed=Ops::rename(QUrl::fromLocalFile(old).toString(),"Sketch.kra","Renamed");
    check(renamed==root.filePath("Renamed.kra") && !QFile::exists(old) && read(renamed)==pixels,"rename failed to preserve actual file bytes");
    MobileSavedVersionArchive::adoptHistory(old,renamed,archive);
    const auto history=MobileSavedVersionArchive::list(renamed,archive);
    check(history.size()==1 && read(history.first().path)==pixels,"renamed project lost version history");
    check(Ops::rename(renamed,"Renamed.kra","Renamed.kra")==renamed,"unchanged name was rejected");
    check(Ops::rename(old,"Sketch.kra","Missing").isEmpty(),"missing file was reported renamed");
    qInfo("PASS: local/file-URL rename, extension retention, invalid names, collision refusal, byte preservation and history migration");
}
