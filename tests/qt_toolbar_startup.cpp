/* SPDX-License-Identifier: GPL-2.0-or-later */
// Android/Krita enables this flag. Host tests must exercise its lazy strings too.
#ifndef QT_USE_QSTRINGBUILDER
#define QT_USE_QSTRINGBUILDER
#endif
#include <QApplication>
#include <QMainWindow>
#include <QTemporaryDir>
#include <QEventLoop>
#include <QTimer>
#include "mobile_core/native_command_layout.h"
static void settle(){QEventLoop loop;QTimer::singleShot(30,&loop,&QEventLoop::quit);loop.exec();}
static void check(bool pass,const char *message){if(!pass)qFatal("%s",message);}
int main(int argc,char **argv){
 QApplication app(argc,argv);QTemporaryDir temp;check(temp.isValid(),"temporary settings directory");
 app.setOrganizationName("ToolbarStartup");app.setApplicationName("Studio");QSettings::setDefaultFormat(QSettings::IniFormat);QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,temp.path());
 for(int launch=0;launch<2;++launch){
  QMainWindow host;host.resize(360,900);auto *canvas=new QWidget;host.setCentralWidget(canvas);
  QAction home("Home",&host),paint("Paint",&host);QPixmap pixel(24,24);pixel.fill(Qt::white);QIcon icon(pixel);home.setIcon(icon);paint.setIcon(icon);
  auto *layout=MobileNativeCommandLayout::install(&host,&home,icon,{{"paint",&paint}},{"paint"},{});check(layout,"toolbar installation failed");host.show();settle();
  QSettings settings;const QString profile=MobileWorkspaceProfiles::closest(settings,canvas->size());check(!profile.isEmpty(),"startup profile was not saved");
  const QString key=MobileWorkspaceProfiles::group(profile)+QStringLiteral("inlinePerToolbarV1");check(settings.value(key).toBool(),"inline toolbar migration failed");
  check(layout->buttonForCommand("paint"),"painting control lost at startup");layout->reloadSettings();settle();
 }
 qInfo("PASS: cold/warm toolbar startup and migration with Android QStringBuilder enabled");
}
