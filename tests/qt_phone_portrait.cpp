/* SPDX-License-Identifier: GPL-2.0-or-later */
#define QT_USE_QSTRINGBUILDER
#include <QApplication>
#include <QMainWindow>
#include <QTemporaryDir>
#include <QTest>
#include "mobile_core/native_command_layout.h"
#include "mobile_core/layer_rail_geometry.h"
static void check(bool ok,const char *why){if(!ok)qFatal("%s",why);}
int main(int argc,char **argv){
 QApplication app(argc,argv);QTemporaryDir temp;app.setOrganizationName("PhonePortrait");app.setApplicationName("Studio");
 QSettings::setDefaultFormat(QSettings::IniFormat);QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,temp.path());
 check(!MobileWorkspaceProfiles::narrowPhone({928,1080}) && !MobileWorkspaceProfiles::narrowPhone({600,1000}) && !MobileWorkspaceProfiles::narrowPhone({800,360}),"phone preset applies to unfolded/tablet/landscape");
 check(!MobileWorkspaceProfiles::matches({320,900},{280,900}) && !MobileWorkspaceProfiles::matches({260,900},{250,900}),"workspace tolerance reused rows that no longer fit");
 check(MobileWorkspaceProfiles::matches({360,900},{350,900}),"small safe phone resize duplicated its profile");
 // An Android-restored old factory profile must upgrade without clearing data.
 {
  QSettings settings;const QString id=QStringLiteral("restored-phone"),prefix=MobileWorkspaceProfiles::group(id);
  const auto old=MobileWorkspaceProfiles::singleToolbarPreset().value(QStringLiteral("layout")).toMap();
  for(auto it=old.cbegin();it!=old.cend();++it)settings.setValue(prefix+it.key(),it.value());
  check(MobileWorkspaceProfiles::upgradePhoneDefault(settings,id,{369,869}),"restored factory phone layout was not upgraded");
  check(settings.value(prefix+"toolbars").toList().size()==2 && settings.value(prefix+"layersHorizontal").toBool(),"migration did not select portrait rows and horizontal Layers");
  check(!settings.value(prefix+"previousPhoneDefault").toMap().isEmpty(),"migration did not back up previous layout");
  check(!MobileWorkspaceProfiles::upgradePhoneDefault(settings,id,{369,869}),"phone default migrated more than once");
  settings.clear();auto custom=old.value("toolbars").toList();auto bar=custom.first().toMap();bar.insert("opacity",75);custom[0]=bar;settings.setValue(prefix+"toolbars",custom);
  check(!MobileWorkspaceProfiles::upgradePhoneDefault(settings,id,{369,869}) && settings.value(prefix+"toolbars")==custom,"migration overwrote customized toolbar");
  settings.clear();for(auto it=old.cbegin();it!=old.cend();++it)settings.setValue(prefix+it.key(),it.value());
  settings.setValue(prefix+"canvasPanelPlacements",QVariantMap{{"layers",QRectF(.5,.3,.2,.5)}});
  check(!MobileWorkspaceProfiles::upgradePhoneDefault(settings,id,{369,869}),"migration overwrote custom panel placement");
 }
 {
  QRect room(2,2,365,865);const QRect first(2,40,365,42),second(2,84,365,42),camera(150,2,30,30);
  auto floating=room;MobileWorkspaceProfiles::reserveTopToolbarRow(floating,first,false);
  check(floating==room,"floating toolbar unexpectedly reserved camera gap");
  MobileWorkspaceProfiles::reserveTopToolbarRow(room,first,true);MobileWorkspaceProfiles::reserveTopToolbarRow(room,second,true);
  const QRect anchor(room.topLeft(),QSize(room.width(),64));
  const auto rail=MobileLayerRailGeometry::expand(anchor,room,180,true,false,{first,second,camera});
  check(rail.isValid() && rail.width()==180 && rail.top()>second.bottom(),"camera-displaced toolbar rows collapsed horizontal Layers");
 }
 {
  QWidget host;host.resize(400,300);QWidget oldViewport(&host);oldViewport.setGeometry(0,0,100,200);
  QScrollArea horizontal(&host);horizontal.setGeometry(110,0,280,100);horizontal.setWidgetResizable(true);
  auto *body=new QWidget;body->setMinimumSize(500,80);horizontal.setWidget(body);
  auto *row=new QWidget(&oldViewport);row->setGeometry(130,10,60,40);host.show();row->show();QTest::qWait(20);
  check(!MobileLayerRailGeometry::rowRect(row,horizontal.viewport()).isValid(),"stale vertical tile mapped into horizontal viewport");
  row->setParent(body);row->setGeometry(130,10,60,40);row->show();horizontal.horizontalScrollBar()->setValue(100);QTest::qWait(20);
  const auto rect=MobileLayerRailGeometry::rowRect(row,horizontal.viewport());
  check(rect.isValid() && rect.size()==QSize(60,40) && rect.x()==30,"current horizontal tile mapping or scroll offset incorrect");
  row->hide();check(!MobileLayerRailGeometry::rowRect(row,horizontal.viewport()).isValid(),"hidden tile retained a thumbnail rectangle");
 }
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
  QToolButton *opener=nullptr;for(auto *button:canvas->findChildren<QToolButton*>())
   if(button->property("_mobileToolbarCommandId").toString()=="home")opener=button;
  check(opener,"Home opener missing");QMenu menu("Home");menu.addAction("Open");menu.addAction("Save");
  auto *panel=mobileShowActionList(canvas,opener,menu,&host,[](const QVariant&){});QTest::qWait(40);
  check(panel && panel->geometry().top()>=MobileNativeCommandLayout::overlayBounds(canvas).top(),"top toolbar menu opened behind toolbar rows");
  panel->close();QTest::qWait(10);
 }
 qInfo("PASS: 240–540px phone toolbar wrapping, minimal commands, half-row sliders, horizontal Layers defaults and saved layout retention");
}