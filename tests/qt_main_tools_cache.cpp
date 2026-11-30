/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <QApplication>
#include <QMainWindow>
#include <QTemporaryDir>
#include <QTest>
#include "mobile_core/native_command_layout.h"
#include "mobile_core/brush_capability_cache.h"
static void check(bool ok,const char *why){if(!ok)qFatal("%s",why);}
static QFrame *visibleMenu(QWidget *host){for(auto *p:host->findChildren<QFrame*>("mobileContextOptionList"))if(p->isVisible())return p;return nullptr;}
int main(int argc,char **argv){
    QApplication app(argc,argv);QTemporaryDir temp;check(temp.isValid(),"temporary folder");
    app.setOrganizationName("MobileMenuTabsTest");app.setApplicationName("Studio");
    QSettings::setDefaultFormat(QSettings::IniFormat);QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,temp.path());
    {
        MobileBrushCapabilityCache::Store cache(nullptr);int flags=-1;
        check(!cache.lookup("new-content",flags),"unseen brush was cached");
        cache.insert("hash-A",13);cache.insert("hash-zero",0);cache.insert("",4);cache.flush();
        MobileBrushCapabilityCache::Store reloaded(nullptr);
        check(reloaded.lookup("hash-A",flags)&&flags==13,"brush classification did not survive restart");
        check(reloaded.lookup("hash-zero",flags)&&flags==0,"unsupported brush classification not cached");
        check(!reloaded.lookup("hash-B",flags)&&!reloaded.lookup("",flags),"changed or absent content hash reused old classification");
    }
    QMainWindow window;auto *canvas=new QWidget;window.setCentralWidget(canvas);window.resize(420,700);
    QAction home("Home",&window),paint("Paint",&window),tools("Drawing tools",&window),workspace("Workspace settings",&window),touch("Touch, pressure and buttons",&window),keyboard("Keyboard shortcuts",&window),all("All Krita Commands",&window);
    keyboard.setProperty("mobileToolsTab",true);all.setProperty("mobileToolsTab",true);
    QMenu preferences("Settings",&window);preferences.setObjectName("mobileSettingsGroup");preferences.addActions({&workspace,&touch,&keyboard});
    QMenu view("Canvas View",&window),selection("Selection",&window);view.addAction("Fit canvas");selection.addAction("Select all");
    view.menuAction()->setProperty("mobileToolsTab",true);selection.menuAction()->setProperty("mobileToolsTab",true);
    QPixmap pixel(20,20);pixel.fill(Qt::white);QIcon icon(pixel);
    MobileNativeCommandLayout::Commands commands{{"paint",&paint},{"tools",&tools}};
    check(MobileNativeCommandLayout::install(&window,&home,icon,commands,{"paint","tools"},{preferences.menuAction(),view.menuAction(),selection.menuAction(),&all}),"toolbar install");
    window.show();QTest::qWait(40);
    auto *more=canvas->findChild<QToolButton*>("_mobileNativeMoreButton");auto *main=more->findChild<QMenu*>("_mobileNativeSettingsMenu");auto *advanced=main->findChild<QMenu*>("_mobileNativeToolsMenu");
    check(main->actions().contains(&workspace)&&main->actions().contains(&touch)&&!main->actions().contains(preferences.menuAction()),"Settings were not flattened into Main");
    check(advanced && advanced->actions().contains(&keyboard)&&advanced->actions().contains(&all)&&advanced->actions().contains(view.menuAction())&&advanced->actions().contains(selection.menuAction())&&advanced->actions().contains(&tools),"Tools tab lost requested commands");
    more->click();QTest::qWait(40);auto *panel=visibleMenu(canvas);check(panel,"main menu missing");
    auto *tabs=panel->findChild<QTabBar*>();check(tabs&&tabs->count()==2&&!tabs->usesScrollButtons(),"tabs require sideways scrolling");
    tabs->setCurrentIndex(1);QTest::qWait(40);panel=visibleMenu(canvas);check(panel && panel->findChild<QTabBar*>()->currentIndex()==1,"Tools tab navigation failed");
    auto *rows=panel->findChild<QListWidget*>();QListWidgetItem *item=nullptr;for(int i=0;i<rows->count();++i)if(rows->item(i)->text().contains("Canvas View"))item=rows->item(i);
    check(item,"Canvas View missing");Q_EMIT rows->itemClicked(item);QTest::qWait(40);
    rows=visibleMenu(canvas)->findChild<QListWidget*>();item=nullptr;for(int i=0;i<rows->count();++i)if(rows->item(i)->text().contains("Back"))item=rows->item(i);
    check(item,"Canvas View has no Back");Q_EMIT rows->itemClicked(item);QTest::qWait(40);
    panel=visibleMenu(canvas);check(panel && panel->findChild<QTabBar*>()->currentIndex()==1,"submenu Back lost Tools tab");
    panel->findChild<QTabBar*>()->setCurrentIndex(0);QTest::qWait(40);check(visibleMenu(canvas)->findChild<QTabBar*>()->currentIndex()==0,"Main return failed");
    qInfo("PASS: flattened Main, separate Tools tab, submenu Back history and exact-content persistent brush cache");
}