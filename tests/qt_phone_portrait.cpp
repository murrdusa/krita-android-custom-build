/* SPDX-License-Identifier: GPL-2.0-or-later */
#define QT_USE_QSTRINGBUILDER
#include <QApplication>
#include <QMainWindow>
#include <QTemporaryDir>
#include <QTest>
#include "mobile_core/native_command_layout.h"
static void check(bool ok,const char *why){if(!ok)qFatal("%s",why);}
int main(int argc,char **argv){
 QApplication app(argc,argv);QTemporaryDir temp;app.setOrganizationName("PhonePortrait");app.setApplicationName("Studio");
 QSettings::setDefaultFormat(QSettings::IniFormat);QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,temp.path());
 check(!MobileWorkspaceProfiles::narrowPhone({928,1080}) && !MobileWorkspaceProfiles::narrowPhone({600,1000}) && !MobileWorkspaceProfiles::narrowPhone({800,360}),"phone preset applies to unfolded/tablet/landscape");
 check(!MobileWorkspaceProfiles::matches({320,900},{280,900}) && !MobileWorkspaceProfiles::matches({260,900},{250,900}),"workspace tolerance reused rows that no longer fit");
 check(MobileWorkspaceProfiles::matches({360,900},{350,900}),"small safe phone resize duplicated its profile");
 for(int width:{240,280,320,360,412,540}){
  QSettings().clear();QMainWindow host;host.resize(width,900);auto *canvas=new QWidget;host.setCentralWidget(canvas);
  QPixmap pixel(32,32);pixel.fill(Qt::white);QIcon icon(pixel);QAction home("Home",&host);home.setIcon(icon);
  MobileNativeCommandLayout::Commands commands;QStringList ids{"paint","erase","blend","tools","layers","color","tool-settings","selection","transform","reference-images","liquify"};
  for(const auto &id:ids)commands.insert(id,new QAction(icon,id,&host));
  auto *layout=MobileNativeCommandLayout::install(&host,&home,icon,commands,ids,{});host.show();QTest::qWait(100);
  const QString profile=MobileWorkspaceProfiles::closest(QSettings(),canvas->size());check(!profile.isEmpty(),"phone profile missing");
  const QString prefix=MobileWorkspaceProfiles::group(profile);QSettings settings;
  check(settings.value(prefix+"layersHorizontal").toBool() && settings.value(prefix+"layersCollapsed").toBool(),"Layers not a horizontal popup");
  check(!settings.value(prefix+"showSizeSlider").toBool() && !settings.value(prefix+"showOpacitySlider").toBool(),"duplicate floating sliders enabled");
  for(const auto &id:ids)check(bool(layout->buttonForCommand(id))==QStringList({"paint","erase","blend","tools","layers","color","tool-settings"}).contains(id),"phone commands differ from requested minimal set");
  QList<QRect> occupied;int sliders=0;
  for(auto *frame:canvas->findChildren<QFrame*>(QString(),Qt::FindDirectChildrenOnly))if(frame->property("mobileCommandToolbar").toBool() && frame->isVisible()){
   check(frame->width()>=width-4 && frame->y()<160,"phone toolbar not full-width at top");
   for(const auto &rect:occupied)check(!rect.intersects(frame->geometry()),"stacked phone toolbars overlap");occupied.append(frame->geometry());
   for(auto *scroll:frame->findChildren<QScrollArea*>())check(scroll->horizontalScrollBar()->maximum()==0,"phone tools require horizontal scrolling");
   auto *size=frame->findChild<MobileInlineBrushSlider*>("_mobileInlineSize");auto *opacity=frame->findChild<MobileInlineBrushSlider*>("_mobileInlineOpacity");
   if(size && size->isVisible()){
    ++sliders;check(opacity && opacity->isVisible(),"opacity slider missing");
    check(size->width()+opacity->width()>=frame->width()/2,"sliders get less than half of phone row");
    check(size->width()>=65 && opacity->width()>=65,"phone sliders too short");
   }
  }
  check(sliders==1 && occupied.size()>=2,"phone toolbar rows or sliders missing");
  const auto before=settings.value(prefix+"toolbars");layout->reloadSettings();QTest::qWait(40);
  check(settings.value(prefix+"toolbars")==before,"reopening changed saved phone arrangement");
  if(width==360)host.grab().save("/tmp/studio-phone-layout.png");
 }
 qInfo("PASS: 240–540px phone toolbar wrapping, minimal commands, half-row sliders, horizontal Layers defaults and saved layout retention");
}