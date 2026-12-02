/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <QApplication>
#include <QMainWindow>
#include <QTemporaryDir>
#include <QTest>
#include "mobile_core/native_command_layout.h"
static void check(bool ok,const char *why){if(!ok)qFatal("%s",why);}
int main(int argc,char **argv){
 QApplication app(argc,argv);QTemporaryDir temp;QSettings::setDefaultFormat(QSettings::IniFormat);QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,temp.path());app.setOrganizationName("MenuExpansion");app.setApplicationName("Studio");
 QFont font=app.font();font.setPixelSize(19);app.setFont(font);
 QMainWindow host;host.resize(360,1000);auto *canvas=new QWidget;host.setCentralWidget(canvas);
 QAction home("Home",&host);QPixmap pixel(24,24);pixel.fill(Qt::white);QIcon icon(pixel);home.setIcon(icon);
 MobileNativeCommandLayout::Commands commands;QStringList defaults;
 for(const auto &value:MobileWorkspaceProfiles::singleToolbarPreset().value("layout").toMap().value("toolbars").toList())for(const auto &id:value.toMap().value("commands").toStringList()){commands.insert(id,new QAction(icon,id,&host));defaults.append(id);}
 auto *layout=MobileNativeCommandLayout::install(&host,&home,icon,commands,defaults,{});check(layout,"layout missing");host.show();QTest::qWait(80);
 auto *more=canvas->findChild<QToolButton*>("_mobileNativeMoreButton");check(more,"Settings launcher missing");
 QSettings().setValue("MobileStudio/settingsMenuTab",1);more->click();QTest::qWait(25);
 auto *menu=canvas->findChild<QFrame*>("mobileContextOptionList");check(menu&&menu->isVisible(),"remembered Tools menu missing");
 check(menu->findChild<QTabBar*>()->currentIndex()==1,"Settings did not reopen on saved Tools tab");
 menu->findChild<QTabBar*>()->setCurrentIndex(0);QTest::qWait(25);check(QSettings().value("MobileStudio/settingsMenuTab").toInt()==0,"Main tab was not persisted");
 QTest::mouseClick(canvas,Qt::LeftButton,Qt::NoModifier,{350,950});QTest::qWait(20);
 more->click();QTest::qWait(25);menu=canvas->findChild<QFrame*>("mobileContextOptionList");check(menu&&menu->findChild<QTabBar*>()->currentIndex()==0,"Settings forgot Main tab after outside dismissal");
 QTest::mouseClick(canvas,Qt::LeftButton,Qt::NoModifier,{350,950});QTest::qWait(20);
 QAction *edit=nullptr;for(auto *action:host.findChildren<QAction*>())if(action->text()==QString::fromUtf8("Customize toolbar commands…"))edit=action;check(edit,"toolbar editor missing");
 MobileMenuPage::pending()={canvas,layout->buttonForCommand("paint"),{}, {}};
 QTimer::singleShot(70,&host,[&](){
  auto *page=canvas->findChild<QFrame*>("mobileSettingsPage");check(page,"toolbar page missing");
  for(auto *button:page->findChildren<QPushButton*>())if(button->text()=="Details")button->click();
  QTimer::singleShot(70,&host,[&,page](){
   page->grab().save("/home/appimage/persistent/cpm-checks/expanded-toolbar.png");
   check(page->height()>=canvas->height()-30,"long toolbar list did not use available screen height");
   auto *extend=page->findChild<QCheckBox*>("mobileToolbarExtend");check(extend&&extend->isVisible(),"per-toolbar expansion control missing");
   auto *list=page->findChild<QListWidget*>();check(list&&list->height()>=120,"toolbar tools list crushed");
   for(auto *row:page->findChildren<QWidget*>())if(row->property("_mobileFormRow").toBool()){
    auto *stack=row->layout();check(stack&&stack->count()==2,"form row malformed");auto *label=stack->itemAt(0)->widget();auto *field=stack->itemAt(1)->widget();
    if(field)check(field->geometry().top()>label->geometry().bottom(),"toolbar labels overlap controls");
   }
   auto *scroll=page->findChild<QScrollArea*>();check(scroll&&scroll->horizontalScrollBar()->maximum()==0,"toolbar details require side scrolling");
   page->grab().save("/home/appimage/persistent/cpm-checks/expanded-toolbar.png");
   for(auto *button:page->findChildren<QPushButton*>())if(button->text()==QString::fromUtf8("‹ Back")){button->click();break;}
  });
 });
 edit->trigger();QTest::qWait(250);qInfo("PASS: actual toolbar editor grows to available height, retains tools and wraps details at large font");
}
