/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include <QApplication>
#include <QDebug>
#include <QDialog>
#include <QTimer>
#include <QMainWindow>
#include <QPixmap>
#include <QPointer>
#include <QScrollArea>
#include <QScrollBar>
#include <QSettings>
#include <QTemporaryDir>
#include <QToolButton>
#include "mobile_core/native_command_layout.h"

static void verify(bool pass,const char *message)
{
    if(!pass)qFatal("Native engine command layout: %s",message);
}

static void drag(QWidget *editor,const QPoint &start,const QPoint &end)
{
    for(const auto type:{QEvent::MouseButtonPress,QEvent::MouseMove,QEvent::MouseButtonRelease}) {
        const QPoint pos=type==QEvent::MouseButtonPress?start:end;
        const auto button=type==QEvent::MouseMove?Qt::NoButton:Qt::LeftButton;
        const auto held=type==QEvent::MouseButtonRelease?Qt::NoButton:Qt::LeftButton;
        QMouseEvent event(type,pos,editor->mapToGlobal(pos),button,held,Qt::NoModifier);
        QApplication::sendEvent(editor,&event);
    }
}

int main(int argc,char **argv)
{
    QApplication app(argc,argv);
    QTemporaryDir config;
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,config.path());
    app.setOrganizationName(QStringLiteral("KritaToolbarTest"));
    app.setApplicationName(QStringLiteral("KritaToolbarTest"));

    QSettings().setValue(MobileNativeCommandLayout::inlinePreference(),false);
    QMainWindow host;
    host.resize(320,420);
    auto *canvas=new QWidget(&host);
    host.setCentralWidget(canvas);

    QAction home(QStringLiteral("Home"),&host);
    QAction brush(QStringLiteral("Paint"),&host);
    QAction tool(QStringLiteral("Tool Settings"),&host);
    QAction undo(QStringLiteral("Undo"),&host);
    QAction redo(QStringLiteral("Redo"),&host);
    QAction save(QStringLiteral("Save"),&host);
    QAction shortcut(QStringLiteral("Shortcut"),&host);
    QAction open(QStringLiteral("Open"),&host);
    QAction canvasOnly(QStringLiteral("Canvas Only"),&host);
    canvasOnly.setCheckable(true);
    brush.setCheckable(true);
    QPixmap pixmap(20,20);
    pixmap.fill(Qt::white);
    const QIcon icon(pixmap);
    for(auto *action:{&home,&brush,&tool,&undo,&redo,&save,&shortcut})
        action->setIcon(icon);

    const QStringList defaults{"brush","tool","undo","redo","save","shortcut"};
    const QStringList saved{"tool","redo","brush","save","undo","shortcut"};
    QSettings().setValue(QStringLiteral("MobileStudio/primaryToolbarCommands"),saved);
    const MobileNativeCommandLayout::Commands commands{
        {"brush",&brush},{"tool",&tool},{"undo",&undo},{"redo",&redo},
        {"save",&save},{"shortcut",&shortcut}
    };
    QSettings fixture;
    const QString fixtureId=QStringLiteral("horizontal-fixture");
    MobileWorkspaceProfiles::remember(fixture,fixtureId,QSize(320,420));
    const auto fixtureGroup=MobileWorkspaceProfiles::group(fixtureId);
    QVariantMap fixtureBar{{"name","Main"},{"commands",saved},{"edge",0},{"target",40}};
    fixture.setValue(fixtureGroup+QStringLiteral("toolbars"),QVariantList{fixtureBar});
    fixture.setValue(fixtureGroup+QStringLiteral("primaryToolbarCommands"),saved);
    fixture.setValue(fixtureGroup+QStringLiteral("singleLeftToolbarV1"),true);
    int triggered=0;
    QObject::connect(&brush,&QAction::triggered,&host,[&]() {++triggered;});
    verify(MobileNativeCommandLayout::install(
        &host,&home,icon,commands,defaults,{&open},&canvasOnly),"toolbar installation");
    host.show();
    QApplication::processEvents();

    auto *bar=canvas->findChild<QFrame*>(QStringLiteral("_mobileNativeToolbar"));
    auto *scroll=bar?bar->findChild<QScrollArea*>():nullptr;
    auto *more=bar?bar->findChild<QToolButton*>(QStringLiteral("_mobileNativeMoreButton")):nullptr;
    auto *settingsMenu=more?more->findChild<QMenu*>(QString(),Qt::FindDirectChildrenOnly):nullptr;
    verify(bar && scroll && more && settingsMenu,"toolbar or Settings missing");
    verify(!more->menu() && !more->defaultAction()->menu(),"Settings has an implicit wrapper menu");
    more->click();
    QApplication::processEvents();
    auto *settingsPanel=canvas->findChild<QFrame*>(QStringLiteral("mobileContextOptionList"));
    verify(settingsPanel && settingsPanel->isVisible(),"Settings touch list did not open");
    more->click();
    verify(!settingsPanel->isVisible(),"Settings touch list did not close");
    host.resize(1000,850);
    QApplication::processEvents();
    if(bar->height()>bar->width())
        verify(bar->height()<canvas->height()-30,"vertical toolbar fills unused height");
    else
        verify(bar->width()<canvas->width()-30,"horizontal toolbar fills unused width");
    host.resize(320,420);
    QApplication::processEvents();
    verify(canvas->rect().contains(bar->geometry()),"toolbar overflowed the narrow canvas");
    verify(scroll->horizontalScrollBar()->maximum()>0,"narrow toolbar does not scroll");
    verify(settingsMenu->actions().contains(&open),"file command disappeared");
    auto *strip=scroll->widget()->layout();
    verify(qobject_cast<QToolButton*>(strip->itemAt(0)->widget())->defaultAction()==&tool,
           "toolbar did not load the saved command order");

    auto *shortcutButton=qobject_cast<QToolButton*>(strip->itemAt(5)->widget());
    shortcut.setData(QVariant::fromValue<QObject*>(&tool));
    verify(shortcutButton && shortcutButton->isHidden(),"toolbar duplicated the shortcut target");
    shortcut.setData(QVariant::fromValue<QObject*>(&open));
    verify(!shortcutButton->isHidden(),"distinct shortcut disappeared");

    auto *button=qobject_cast<QToolButton*>(strip->itemAt(2)->widget());
    verify(button && button->defaultAction()==&brush && button->height()>=40,
           "brush does not have its original action or a finger-sized button");
    brush.setChecked(true);
    brush.setEnabled(false);
    brush.setText(QStringLiteral("Brush"));
    verify(button->isChecked() && !button->isEnabled() &&
           button->accessibleName()==QStringLiteral("Brush"),"button state diverged from its action");
    brush.setEnabled(true);
    button->click();
    verify(triggered==1,"toolbar button did not trigger the existing action");

    const QRect bounds=canvas->geometry();
    canvasOnly.trigger();
    auto *restore=canvas->findChild<QToolButton*>(QStringLiteral("_mobileNativeRestoreControls"));
    verify(restore && restore->isVisible() && !bar->isVisible(),"Canvas Only did not hide the toolbar");
    restore->click();
    verify(bar->isVisible() && !restore->isVisible() && canvas->geometry()==bounds,
           "restoring the toolbar changed canvas geometry");
    verify(!MobileNativeCommandLayout::install(&host,&home,icon,commands,defaults,{}),
           "duplicate toolbar installation accepted");
    const QVariantMap mainBar{{QStringLiteral("name"),QStringLiteral("Main")},
                              {QStringLiteral("commands"),saved}};
    const QVariantMap sideBar{{QStringLiteral("name"),QStringLiteral("Side")},
                              {QStringLiteral("commands"),QStringList{"brush","undo"}},
                              {QStringLiteral("edge"),3},
                              {QStringLiteral("target"),56}};
    QSettings().clear();
    QSettings().setValue(QStringLiteral("MobileStudio/toolbars"),QVariantList{mainBar,sideBar});
    QMainWindow second;
    second.resize(420,600);
    auto *secondCanvas=new QWidget(&second);
    second.setCentralWidget(secondCanvas);
    QSettings().setValue(QStringLiteral("MobileStudio/strokeColors"),
                         QStringList{QStringLiteral("#ffaa5500"),QStringLiteral("#ff0066ff")});
    QColor picked;
    QMenu preferences(QStringLiteral("Settings"),&second);
    preferences.setObjectName(QStringLiteral("mobileSettingsGroup"));
    auto *presets=preferences.addAction(QStringLiteral("Settings presets…"));
    presets->setObjectName(QStringLiteral("mobileSettingsPresets"));
    QSettings secondFixture;MobileWorkspaceProfiles::remember(secondFixture,"right-rail-fixture",QSize(420,600));
    secondFixture.setValue(MobileWorkspaceProfiles::group("right-rail-fixture")+"singleLeftToolbarV1",true);
    auto *secondLayout=MobileNativeCommandLayout::install(
        &second,&home,icon,commands,defaults,{preferences.menuAction()},&canvasOnly,{},{},
        [&picked](const QColor &color) {picked=color;});
    verify(secondLayout,"could not reload multiple toolbars");
    second.show();
    QApplication::processEvents();
    auto *side=secondCanvas->findChild<QFrame*>(QStringLiteral("_mobileCustomToolbar"));
    verify(side && side->isVisible() && side->height()>side->width() &&
           side->geometry().right()==secondCanvas->rect().right()-2,
           "saved right rail did not restore vertically at the edge");
    verify(MobileNativeCommandLayout::overlayBounds(secondCanvas).right()<side->geometry().left(),
           "right rail did not reserve space for floating panels");
    auto *secondMore=secondCanvas->findChild<QToolButton*>(QStringLiteral("_mobileNativeMoreButton"));
    auto *secondMenu=secondMore?secondMore->findChild<QMenu*>(QString(),Qt::FindDirectChildrenOnly):nullptr;
    verify(secondMenu,"second toolbar lost its Settings menu");
    auto *settingsGroup=secondMenu;
    verify(settingsGroup->property("mobileMenuTabs").toBool(),"Main/Tools tabs missing");
    verify(settingsGroup->actions().last()==presets,"settings presets were not last");
    QMenu *fallbackMenu=nullptr;
    bool hasCustomization=false;
    for(auto *action:settingsGroup->actions()) {
        if(action->text()==QStringLiteral("Customize toolbar commands…"))hasCustomization=true;

    }
    verify(hasCustomization,"toolbar customization was not accessible directly in Main");
    for(auto *action:secondMenu->findChild<QMenu*>(QStringLiteral("_mobileNativeToolsMenu"))->actions())
        if(action->text()==QStringLiteral("Drawing commands"))fallbackMenu=action->menu();
    auto *secondBar=secondCanvas->findChild<QFrame*>(QStringLiteral("_mobileNativeToolbar"));
    const auto stripName=QStringLiteral("_mobileToolbarColorHistory");
    auto *topHistory=secondBar->findChild<QFrame*>(stripName);
    auto *sideHistory=side->findChild<QFrame*>(stripName);
    verify(topHistory && topHistory->isVisible() && topHistory->width()==secondBar->width() &&
           topHistory->geometry().bottom()==secondBar->rect().bottom(),
           "top history did not span the inward edge");
    verify(sideHistory && sideHistory->isVisible() && sideHistory->height()==side->height() &&
           sideHistory->geometry().left()==side->rect().left(),
           "right history did not span the inward edge");
    sideHistory->findChild<QToolButton*>()->click();
    verify(picked==QColor("#aa5500"),"history did not select the recent color");
    canvasOnly.trigger();
    verify(!side->isVisible() && !topHistory->isVisible(),"Canvas Only left a toolbar visible");
    canvasOnly.trigger();
    QSettings settings;
    for(const auto &key:settings.allKeys()) {
        if(!key.endsWith(QStringLiteral("/toolbars")))continue;
        auto bars=settings.value(key).toList();
        if(bars.size()!=2)continue;
        auto main=bars[0].toMap();
        main.insert(QStringLiteral("colorHistory"),false);
        bars[0]=main;
        auto sideSettings=bars[1].toMap();
        sideSettings.insert(QStringLiteral("colorHistory"),true);
        bars[1]=sideSettings;
        settings.setValue(key,bars);
    }
    secondLayout->reloadSettings();
    QApplication::processEvents();
    side=secondCanvas->findChild<QFrame*>(QStringLiteral("_mobileCustomToolbar"));
    topHistory=secondBar->findChild<QFrame*>(stripName);
    sideHistory=side->findChild<QFrame*>(stripName);
    verify((!topHistory || !topHistory->isVisible()) && sideHistory && sideHistory->isVisible(),
           "a toolbar history preference affected another toolbar");
    second.resize(160,280);
    QApplication::processEvents();
    verify(!side->isVisible(),"oversized rail crowded a small canvas");
    verify(fallbackMenu && fallbackMenu->actions().contains(&brush),
           "the gear menu lost default drawing commands");
    bool fallback=false;
    for(auto *action:settingsGroup->actions())
        if(action->menu() && action->text()==QStringLiteral("Side") &&
           action->menu()->actions().contains(&brush))fallback=true;
    verify(fallback,"the gear menu lost commands from an overflow toolbar");
    second.resize(460,650);
    auto *panel=new QPushButton(QStringLiteral("Panel"),secondCanvas);
    const QRect panelStart(126,220,80,80);
    panel->setGeometry(panelStart);
    panel->show();
    bool editing=false;
    QRect savedPanel;
    secondLayout->setLayoutPanels([&]() {
        return QVector<MobileCanvasLayoutEditor::Target>{{panel,QSize(48,48),false,
            [&](const QRect &rect,bool) {savedPanel=rect;panel->setGeometry(rect);}}};
    },[&](bool value) {editing=value;});
    QAction *edit=nullptr;
    for(auto *action:settingsGroup->actions())
        if(action->text()==QStringLiteral("Edit UI Layout…"))edit=action;
    verify(edit,"missing canvas layout action");
    QApplication::processEvents();
    const QPoint mainCenter=secondBar->geometry().center();
    edit->trigger();
    QApplication::processEvents();
    auto *editor=secondCanvas->findChild<QWidget*>(QStringLiteral("_mobileCanvasLayoutEditor"));
    verify(editor && editing && !panel->isVisible() && !secondBar->isVisible(),
           "layout editor did not shield the real controls");
    drag(editor,panelStart.center(),panelStart.center()-QPoint(120,0));
    drag(editor,QPoint(81,299),QPoint(121,339));
    drag(editor,mainCenter,mainCenter);
    for(auto *button:editor->findChildren<QPushButton*>()) {
        if(button->text()==QStringLiteral("Rotate toolbar")) {
            verify(button->isVisible(),"toolbar rotation was not offered");
            button->click();
        }
    }
    for(auto *button:editor->findChildren<QPushButton*>())
        if(button->text()==QStringLiteral("Done"))button->click();
    verify(!editing && panel->isVisible() && savedPanel.left()==2 &&
           savedPanel.width()==savedPanel.height() && savedPanel.width()>80,
           "layout editor did not snap and proportionally resize the panel");
    verify(secondBar->height()>secondBar->width(),"main toolbar did not rotate");
    const QSettings stored;
    const auto id=MobileWorkspaceProfiles::closest(stored,secondCanvas->size());
    const auto layouts=stored.value(MobileWorkspaceProfiles::group(id)+QStringLiteral("toolbars")).toList();
    verify(!layouts.isEmpty() && layouts.first().toMap().value(QStringLiteral("placement")).toRectF().isValid(),
           "edited toolbar placement did not persist");

    // Workspace callbacks are allowed to synchronously destroy the
    // editor. Closing must not access its members or call deleteLater()
    // after the completion callback has deleted the QObject.
    QWidget teardownCanvas;
    teardownCanvas.resize(300,240);
    auto *teardownControl=new QPushButton(QStringLiteral("Control"),&teardownCanvas);
    teardownControl->setGeometry(20,20,80,45);
    teardownCanvas.show();
    teardownControl->show();
    QPointer<MobileCanvasLayoutEditor> teardownEditor;
    int finishedCount=0;
    teardownEditor=new MobileCanvasLayoutEditor(&teardownCanvas,
        {{teardownControl,QSize(40,40),false,{}}},
        [&]() {
            ++finishedCount;
            delete teardownEditor.data();
        });
    verify(teardownEditor && !teardownControl->isVisible(),
           "layout teardown fixture did not hide the target control");
    teardownEditor->closeEditor(false);
    verify(!teardownEditor && finishedCount==1 && teardownControl->isVisible(),
           "synchronous layout completion destroyed the editor unsafely");

    // Reopening Edit UI Layout, then rebuilding the workspace when it
    // closes, may destroy the toolbar layout controller synchronously.
    // Its completion callback must not restart the controller timer or
    // read its members after the owner has been destroyed.
    QCoreApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);
    QPointer<MobileNativeCommandLayout> controller(secondLayout);
    int controllerTeardowns=0;
    controller->setLayoutPanels([&]() {
        return QVector<MobileCanvasLayoutEditor::Target>{{
            panel,QSize(48,48),false,{}}};
    },[&](bool value) {
        if(!value) {
            ++controllerTeardowns;
            delete controller.data();
        }
    });
    edit->trigger();
    QApplication::processEvents();
    auto *finalEditor=dynamic_cast<MobileCanvasLayoutEditor*>(
        secondCanvas->findChild<QWidget*>(
            QStringLiteral("_mobileCanvasLayoutEditor")));
    verify(finalEditor && controller,"final editor did not open");
    finalEditor->closeEditor(false);
    verify(!controller && controllerTeardowns==1,
           "toolbar controller completion accessed a destroyed owner");

    // Android can tear down a drawing window while a toolbar-command
    // chooser is running inside its editor's nested event loop.
    // Neither of these stack dialogs is parent-owned; rejection of
    // the outer editor must also unwind the inner picker.
    {
        QPointer<QWidget> dyingOwner(new QWidget);
        QDialog outer;
        QDialog picker;
        QPointer<QDialog> outerAlive(&outer),pickerAlive(&picker);
        QObject::connect(dyingOwner.data(),&QObject::destroyed,
                         &outer,&QDialog::reject);
        QObject::connect(&outer,&QDialog::rejected,
                         &picker,&QDialog::reject);
        int pickerResult=QDialog::Accepted;
        QTimer::singleShot(0,&outer,[&]() {
            QTimer::singleShot(0,&app,[&]() {
                delete dyingOwner.data();
            });
            pickerResult=picker.exec();
        });
        const int outerResult=outer.exec();
        verify(!dyingOwner && outerAlive && pickerAlive &&
               outerResult==QDialog::Rejected &&
               pickerResult==QDialog::Rejected,
               "owner teardown did not unwind nested stack toolbar dialogs");
    }
    return 0;
}
