/* SPDX-License-Identifier: GPL-2.0-or-later */
#define QT_USE_QSTRINGBUILDER
#include <QApplication>
#include <QMainWindow>
#include <QTemporaryDir>
#include <QTest>
#include "mobile_core/native_command_layout.h"
#include "mobile_core/layer_rail_geometry.h"
struct MobileCommandLayoutTestAccess {
 static QString choose(MobileNativeCommandLayout *layout,QWidget *parent) {return layout->chooseCommand(parent,{});}
 static QString profile(MobileNativeCommandLayout *layout) {return layout->m_profile;}
 static int opacity(MobileNativeCommandLayout *layout) {return layout->m_bars.isEmpty()?-1:layout->m_bars.first().opacity;}
};
static void check(bool ok,const char *why){if(!ok)qFatal("%s",why);}
int main(int argc,char **argv){
 QApplication app(argc,argv);QTemporaryDir temp;app.setOrganizationName("PhonePortrait");app.setApplicationName("Studio");
 QSettings::setDefaultFormat(QSettings::IniFormat);QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,temp.path());
 check(!MobileWorkspaceProfiles::narrowPhone({928,1080}) && !MobileWorkspaceProfiles::narrowPhone({600,1000}) && !MobileWorkspaceProfiles::narrowPhone({800,360}),"phone preset applies to unfolded/tablet/landscape");
 check(!MobileWorkspaceProfiles::matches({320,900},{280,900}) && !MobileWorkspaceProfiles::matches({260,900},{250,900}),"workspace tolerance reused rows that no longer fit");
 check(MobileWorkspaceProfiles::matches({360,900},{350,900}),"small safe phone resize duplicated its profile");
 // Empty transient viewport dimensions must not match or overwrite a saved layout.
 {
  QSettings settings;
  const QString id=QStringLiteral("valid-viewport");
  const QString prefix=MobileWorkspaceProfiles::group(id);
  const QSize original(360,900);
  MobileWorkspaceProfiles::remember(settings,id,original);
  settings.setValue(prefix+QStringLiteral("layersCollapsed"),true);
  for(const QSize invalid:{QSize(),QSize(0,900),QSize(360,0),QSize(0,0)}) {
   check(!MobileWorkspaceProfiles::matches(invalid,invalid),"empty viewport matched a profile");
   MobileWorkspaceProfiles::remember(settings,id,invalid);
   MobileWorkspaceProfiles::remember(settings,QStringLiteral("invalid-viewport"),invalid);
   check(settings.value(prefix+QStringLiteral("size")).toSize()==original,"empty viewport overwrote profile dimensions");
   check(MobileWorkspaceProfiles::saved(settings)==QStringList{id},"empty viewport registered a new profile");
   check(MobileWorkspaceProfiles::closest(settings,invalid).isEmpty(),"empty viewport resolved to a saved profile");
  }
  check(settings.value(prefix+QStringLiteral("layersCollapsed")).toBool(),"viewport rejection altered layout settings");
  settings.clear();
 }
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
   if(button->objectName()=="_mobileNativeMoreButton")opener=button;
  check(opener && opener->isVisible(),"unified launcher missing");
  for(auto *button:canvas->findChildren<QToolButton*>())if(button->property("_mobileToolbarCommandId").toString()=="home")
   check(button->isHidden(),"duplicate Home button still consumes toolbar space");QMenu menu("Home");menu.addAction("Open");menu.addAction("Save");
  auto *panel=mobileShowActionList(canvas,opener,menu,&host,[](const QVariant&){});QTest::qWait(40);
  check(panel && panel->geometry().top()>=MobileNativeCommandLayout::overlayBounds(canvas).top(),"top toolbar menu opened behind toolbar rows");
  panel->close();QTest::qWait(10);
 }
 {
  QSettings().clear();QMainWindow host;host.resize(360,900);auto *canvas=new QWidget;host.setCentralWidget(canvas);
  QPixmap pixel(24,24);pixel.fill(Qt::white);QIcon icon(pixel);QAction home("Home",&host),paint("Paint",&host),toolList("Drawing tools",&host),nativeExtra("Native extra command",&host);home.setIcon(icon);paint.setIcon(icon);toolList.setIcon(icon);
  QMenu preferences(&host);preferences.setObjectName("mobileSettingsGroup");preferences.addAction("Settings");preferences.addAction("Keyboard shortcuts");auto *presets=preferences.addAction("Settings presets");presets->setObjectName("mobileSettingsPresets");
  QMenu drawing("Drawing",&host),selection("Selection",&host),view("Canvas View",&host);QAction commands("All Krita Commands",&host);
  for(auto *action:{drawing.menuAction(),selection.menuAction(),view.menuAction(),&commands})action->setProperty("mobileToolsTab",true);
  QAction save("Save project",&host),exportCopy("Export…",&host),versions("Version history",&host);
  auto *layout=MobileNativeCommandLayout::install(&host,&home,icon,{{"paint",&paint},{"tools",&toolList},{"krita/test-extra",&nativeExtra},{"save",&save},{"export",&exportCopy},{"versions",&versions}},{"paint","tools"},{preferences.menuAction(),drawing.menuAction(),selection.menuAction(),view.menuAction(),&commands});
  QAction gallery("Home",&host);layout->setHomeAction(&gallery);host.show();QTest::qWait(80);
  auto *main=canvas->findChild<QMenu*>("_mobileNativeSettingsMenu");auto *tools=main->findChild<QMenu*>("_mobileNativeToolsMenu");
  check(main->actions()[0]==&gallery && main->actions()[1]==&save && main->actions()[2]==&exportCopy && main->actions()[3]==&versions && main->actions()[4]->text()=="Settings","project Save/Export/history are not beside Home in Main menu");
  QStringList names;for(auto *action:tools->actions())names.append(action->text());
  check(names==QStringList({"Drawing commands","Drawing","Selection","Canvas View","All Krita Commands"}),"Tools menu grouping contains duplicate tools or misplaced settings");
  names.clear();for(auto *action:main->actions())names.append(action->text());
  check(names.contains("Settings") && names.contains("Keyboard shortcuts") && !names.contains("New") && !names.contains("Open") && !names.contains("Save"),"Main settings/navigation grouping incorrect");
  int homeClosures=0;QObject::connect(&gallery,&QAction::triggered,&host,[&](){++homeClosures;});
  auto *launcher=canvas->findChild<QToolButton*>("_mobileNativeMoreButton");
  QTest::mousePress(launcher,Qt::LeftButton,Qt::NoModifier,QPoint(20,20));QTest::qWait(480);
  QTest::mouseRelease(launcher,Qt::LeftButton,Qt::NoModifier,QPoint(20,20));QTest::qWait(30);
  check(homeClosures==1,"holding Home launcher did not request the native close flow");
  QLineEdit field(&host);field.setText("test");auto *search=MobileSearchControl::toggle(&host,&field);search->show();
  check(field.isHidden(),"search consumes space before it is requested");
  search->click();check(!field.isHidden(),"search cannot be expanded");
  search->click();check(field.isHidden() && field.text().isEmpty(),"hidden search retains an invisible filter");
  auto *browser=new MobileTransientPanel(canvas);auto *browserRow=new QVBoxLayout(browser);
  auto *displayButton=new QPushButton("Display",browser);browserRow->addWidget(displayButton);
  browser->anchorTo(launcher,QSize(300,400),true);browser->present();
  QMenu displayOptions;displayOptions.addAction("Grid")->setData(true);int displayChanges=0;
  auto *displayPanel=mobileShowActionList(browser,displayButton,displayOptions,browser,[&](const QVariant &){++displayChanges;});
  QTest::qWait(30);auto *displayList=displayPanel->findChild<QListWidget*>();
  QTest::mouseClick(displayList->viewport(),Qt::LeftButton,Qt::NoModifier,displayList->visualItemRect(displayList->item(0)).center());QTest::qWait(30);
  check(browser->isVisible() && displayChanges==1,"nested display option dismissed its brush browser");
  delete browser;
  MobileMenuPage::active()={canvas,launcher,{},{}};
  QTimer::singleShot(80,canvas,[&]() {
    auto *all=canvas->findChild<QPushButton*>("mobileAllTools");
    check(all && all->isVisible(),"All Tools selector missing from actual command picker");
    auto *list=all->parentWidget()->findChild<QListWidget*>();check(list,"command list missing");
    QListWidgetItem *extra=nullptr;for(int i=0;i<list->count();++i)if(list->item(i)->text()=="Native extra command")extra=list->item(i);
    check(extra && extra->isHidden(),"Common Tools unexpectedly contains every native action");
    QTest::mouseClick(all,Qt::LeftButton);QApplication::processEvents();
    check(!extra->isHidden(),"All Tools tap was swallowed by menu scrolling");
    list->scrollToItem(extra);QApplication::processEvents();
    QTest::mouseClick(list->viewport(),Qt::LeftButton,Qt::NoModifier,list->visualItemRect(extra).center());
  });
  QTimer watchdog;watchdog.setSingleShot(true);QObject::connect(&watchdog,&QTimer::timeout,&host,[](){qFatal("command picker tap timed out");});watchdog.start(2000);
  check(MobileCommandLayoutTestAccess::choose(layout,&host)=="krita/test-extra","All Tools did not select the native command");
  watchdog.stop();MobileMenuPage::active()={};
  home.setText("Home shortcut");QTest::qWait(10);
  for(auto *b:canvas->findChildren<QToolButton*>())if(b->property("_mobileToolbarCommandId").toString()=="home")check(b->isHidden(),"legacy Home reappeared after shortcut/action change");
 }
 {
  QSettings().clear();
  QMainWindow host;host.resize(360,900);auto *canvas=new QWidget;host.setCentralWidget(canvas);
  QPixmap pixel(32,32);pixel.fill(Qt::white);QIcon icon(pixel);QAction home("Home",&host);home.setIcon(icon);
  MobileNativeCommandLayout::Commands commands;
  const QStringList ids{"paint","erase","blend","tools","layers","color","tool-settings","selection","transform","reference-images","liquify"};
  for(const auto &id:ids)commands.insert(id,new QAction(icon,id,&host));
  auto *layout=MobileNativeCommandLayout::install(&host,&home,icon,commands,ids,{});
  check(layout,"transition fixture installation failed");
  host.show();QTest::qWait(250);
  QSettings settings;
  const QString folded=MobileWorkspaceProfiles::closest(settings,canvas->size());
  check(!folded.isEmpty(),"initial folded profile missing");
  const QString foldedKey=MobileWorkspaceProfiles::group(folded)+"toolbars";
  auto foldedBars=settings.value(foldedKey).toList();
  check(!foldedBars.isEmpty(),"initial folded toolbars missing");
  auto first=foldedBars.first().toMap();first.insert("opacity",83);foldedBars[0]=first;
  settings.setValue(foldedKey,foldedBars);layout->reloadSettings();QTest::qWait(250);
  host.resize(928,1080);QTest::qWait(350);
  const QString unfolded=MobileWorkspaceProfiles::closest(settings,canvas->size());
  check(!unfolded.isEmpty() && unfolded!=folded,"unfolded viewport did not receive its own profile");
  const QString unfoldedKey=MobileWorkspaceProfiles::group(unfolded)+"toolbars";
  auto unfoldedBars=settings.value(unfoldedKey).toList();
  check(!unfoldedBars.isEmpty(),"unfolded toolbars missing");
  first=unfoldedBars.first().toMap();first.insert("opacity",71);unfoldedBars[0]=first;
  settings.setValue(unfoldedKey,unfoldedBars);layout->reloadSettings();QTest::qWait(250);
  host.resize(280,900);QTest::qWait(350);
  const QString narrow=MobileWorkspaceProfiles::closest(settings,canvas->size());
  check(!narrow.isEmpty() && narrow!=folded && narrow!=unfolded,"narrow window did not receive an independent profile");
  const auto profileIds=MobileWorkspaceProfiles::saved(settings);
  for(int cycle=0;cycle<2;++cycle){
   for(const QSize size:{QSize(360,900),QSize(928,1080),QSize(280,900)}){
    host.resize(size);QTest::qWait(350);
    const QString expected=size.width()==360?folded:size.width()==928?unfolded:narrow;
    check(MobileWorkspaceProfiles::closest(settings,canvas->size())==expected,"screen transition lost its original profile");
    check(MobileCommandLayoutTestAccess::profile(layout)==expected,"active workspace did not switch to the expected profile");
    if(expected==folded)check(MobileCommandLayoutTestAccess::opacity(layout)==83,"folded toolbar customization was not loaded");
    if(expected==unfolded)check(MobileCommandLayoutTestAccess::opacity(layout)==71,"unfolded toolbar customization was not loaded");
    check(MobileWorkspaceProfiles::saved(settings)==profileIds,"repeated transitions created redundant profiles");
    check(settings.value(foldedKey).toList()==foldedBars && settings.value(unfoldedKey).toList()==unfoldedBars,"screen transition overwrote customized toolbar settings");
    check(layout->buttonForCommand("paint"),"screen transition lost the paint command");
   }
  }
 }
 qInfo("PASS: phone toolbar wrapping, minimal commands, horizontal Layers defaults and repeated folded/unfolded/narrow workspace profile restoration");
}
