/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <QApplication>
#include <QAction>
#include <QTemporaryDir>
#include <QSettings>
#include <QScrollBar>
#include <QScroller>
#include <QtTest/QTest>
#include "mobile_core/native_command_layout.h"
static void require(bool ok,const char *why){if(!ok)qFatal("Layout reorder regression: %s",why);}
static void mouse(QWidget *target,QEvent::Type type,QPoint pos)
{
    QMouseEvent event(type,pos,target->mapToGlobal(pos),type==QEvent::MouseMove?Qt::NoButton:Qt::LeftButton,
                      type==QEvent::MouseButtonRelease?Qt::NoButton:Qt::LeftButton,Qt::NoModifier);
    QApplication::sendEvent(target,&event);
}
static void touch(QWidget *target,QEvent::Type type,QPoint pos)
{
    static QTouchDevice device;device.setType(QTouchDevice::TouchScreen);
    const auto state=type==QEvent::TouchBegin?Qt::TouchPointPressed:type==QEvent::TouchEnd?Qt::TouchPointReleased:Qt::TouchPointMoved;
    QTouchEvent::TouchPoint point(0);point.setState(state);point.setPos(pos);point.setScreenPos(target->mapToGlobal(pos));
    QTouchEvent event(type,&device,Qt::NoModifier,state,{point});QApplication::sendEvent(target,&event);
}
static void pen(QWidget *target,QEvent::Type type,QPoint pos)
{
    const bool release=type==QEvent::TabletRelease;
    QTabletEvent event(type,pos,target->mapToGlobal(pos),QTabletEvent::Stylus,QTabletEvent::Pen,
        release?0:0.5,0,0,0,0,0,Qt::NoModifier,1,type==QEvent::TabletMove?Qt::NoButton:Qt::LeftButton,
        release?Qt::NoButton:Qt::LeftButton);QApplication::sendEvent(target,&event);
}
static void settle(){QApplication::processEvents();QTest::qWait(20);QApplication::processEvents();}
int main(int argc,char **argv)
{
    QApplication app(argc,argv);QTemporaryDir temp;
    QSettings::setDefaultFormat(QSettings::IniFormat);QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,temp.path());
    app.setOrganizationName("LayoutReorderTest");app.setApplicationName("Studio");
    QMainWindow host;host.resize(360,800);auto *canvas=new QWidget(&host);host.setCentralWidget(canvas);
    QPixmap pixel(20,20);pixel.fill(Qt::white);QIcon icon(pixel);QAction home(icon,"Home",&host);
    MobileNativeCommandLayout::Commands commands;QStringList defaults;
    const auto factory=MobileWorkspaceProfiles::twoToolbarPreset().value("layout").toMap().value("toolbars").toList();
    int clicks=0;
    for(const auto &bar:factory)for(const auto &id:bar.toMap().value("commands").toStringList()) {
        auto *action=new QAction(icon,id,&host);commands.insert(id,action);defaults.append(id);
        QObject::connect(action,&QAction::triggered,[&](){++clicks;});
    }
    auto *layout=MobileNativeCommandLayout::install(&host,&home,icon,commands,defaults,{});
    host.show();settle();QTest::qWait(180);settle();
    const auto checkAxes=[&]() {
        for(auto *frame:canvas->findChildren<QFrame*>(QString(),Qt::FindDirectChildrenOnly)) {
            if(!frame->property("mobileCommandToolbar").toBool() || !frame->isVisible())continue;
            auto *scroll=frame->findChild<QScrollArea*>();if(!scroll)continue;
            const bool vertical=frame->height()>frame->width();
            require((vertical?scroll->horizontalScrollBar():scroll->verticalScrollBar())->maximum()==0,"toolbar can scroll across its short axis");
            const auto properties=QScroller::scroller(scroll->viewport())->scrollerProperties();
            const auto value=properties.scrollMetric(vertical?QScrollerProperties::HorizontalOvershootPolicy:QScrollerProperties::VerticalOvershootPolicy);
            require(value.value<QScrollerProperties::OvershootPolicy>()==QScrollerProperties::OvershootAlwaysOff,"toolbar can bounce across its short axis");
        }
    };
    checkAxes();
    QAction *edit=nullptr;for(auto *action:host.findChildren<QAction*>())if(action->text()==QString::fromUtf8("Edit UI Layout…"))edit=action;
    require(edit,"missing edit action");
    const auto open=[&]() {
        edit->trigger();settle();auto *editor=dynamic_cast<MobileCanvasLayoutEditor*>(canvas->findChild<QWidget*>("_mobileCanvasLayoutEditor"));
        require(editor,"editor did not open");return editor;
    };
    const auto point=[&](const QString &id) {auto *button=layout->buttonForCommand(id);require(button,"missing toolbar tool");return button->mapTo(canvas,button->rect().center());};
    QPoint paint=point("paint"),erase=point("erase");
    auto *editor=open();mouse(editor,QEvent::MouseButtonPress,paint);QTest::qWait(510);
    mouse(editor,QEvent::MouseMove,erase+QPoint(0,9));mouse(editor,QEvent::MouseButtonRelease,erase+QPoint(0,9));editor->closeEditor(true);settle();
    require(point("paint").y()>point("erase").y() && clicks==0,"mouse reorder activated a tool or was not saved");
    paint=point("paint");const auto blend=point("blend");editor=open();
    touch(editor,QEvent::TouchBegin,paint);QTest::qWait(510);touch(editor,QEvent::TouchUpdate,blend+QPoint(0,9));
    touch(editor,QEvent::TouchEnd,blend+QPoint(0,9));editor->closeEditor(false);settle();
    require(point("paint")==paint && clicks==0,"Cancel changed tool order");
    editor=open();touch(editor,QEvent::TouchBegin,paint);QTest::qWait(510);
    touch(editor,QEvent::TouchUpdate,blend+QPoint(0,9));touch(editor,QEvent::TouchEnd,blend+QPoint(0,9));
    // Ignore Android's synthesized mouse replay after native touch input.
    for(auto type:{QEvent::MouseButtonPress,QEvent::MouseMove,QEvent::MouseButtonRelease}) {
        const QPoint pos=type==QEvent::MouseButtonPress?paint:paint+QPoint(100,0);
        QMouseEvent replay(type,pos,pos,editor->mapToGlobal(pos),type==QEvent::MouseMove?Qt::NoButton:Qt::LeftButton,
            type==QEvent::MouseButtonRelease?Qt::NoButton:Qt::LeftButton,Qt::NoModifier,Qt::MouseEventSynthesizedByQt);
        QApplication::sendEvent(editor,&replay);
    }
    editor->closeEditor(true);settle();
    require(point("paint").y()>point("blend").y() && point("paint").x()==paint.x() && clicks==0,"finger reorder failed or mouse replay moved the toolbar");
    paint=point("paint");erase=point("erase");editor=open();
    pen(editor,QEvent::TabletPress,paint);QTest::qWait(510);pen(editor,QEvent::TabletMove,erase-QPoint(0,9));
    pen(editor,QEvent::TabletRelease,erase-QPoint(0,9));editor->closeEditor(true);settle();
    require(point("paint").y()<point("erase").y() && clicks==0,"pen reverse reorder failed");
    host.resize(360,260);QTest::qWait(260);settle();checkAxes();
    QSettings settings;const auto profile=MobileWorkspaceProfiles::closest(settings,canvas->size());
    settings.setValue(MobileWorkspaceProfiles::group(profile)+"toolbars",factory);layout->reloadSettings();settle();
    paint=point("paint");auto *button=layout->buttonForCommand("paint");QWidget *bar=button;
    while(bar && !bar->property("mobileCommandToolbar").toBool())bar=bar->parentWidget();
    require(bar,"missing side toolbar");auto *scroll=bar->findChild<QScrollArea*>();
    require(scroll->verticalScrollBar()->maximum()>0,"long toolbar no longer scrolls along its length");
    const QPoint bottom=scroll->viewport()->mapTo(canvas,QPoint(scroll->viewport()->width()/2,scroll->viewport()->height()-6));
    editor=open();mouse(editor,QEvent::MouseButtonPress,paint);QTest::qWait(510);mouse(editor,QEvent::MouseMove,bottom);
    QTest::qWait(450);mouse(editor,QEvent::MouseButtonRelease,bottom);editor->closeEditor(true);settle();
    const auto bars=QSettings().value(MobileWorkspaceProfiles::group(profile)+"toolbars").toList();
    const auto ids=bars.last().toMap().value("commands").toStringList();
    require(ids.indexOf("paint")>4 && ids.size()==factory.last().toMap().value("commands").toStringList().size() && clicks==0,
            "edge drag did not scroll/reorder the long toolbar safely");
    checkAxes();
    // Rotation keeps item order and icon orientation; dragging still follows
    // the visible toolbar axis rather than its original axis.
    for(bool vertical:{false,true}) {
        QWidget surface;surface.resize(500,500);surface.show();QWidget frame(&surface);
        frame.setGeometry(vertical?QRect(40,80,46,140):QRect(40,80,140,46));frame.show();
        MobileCanvasLayoutEditor::Target target{&frame,QSize(32,32),true,{}};
        target.commandVertical=vertical;target.commandSpacing=1;
        target.commandViewport=QRect(1,1,vertical?44:138,vertical?138:44);
        target.background=QPixmap(frame.size());target.background.fill(Qt::darkGray);
        const QColor colors[]={Qt::red,Qt::green,Qt::blue};
        for(int i=0;i<3;++i) {
            QPixmap tile(44,44);tile.fill(colors[i]);QPainter marker(&tile);marker.fillRect(4,4,5,5,Qt::white);marker.end();
            target.commands.append({QString::number(i),QRect(vertical?QPoint(1,1+45*i):QPoint(1+45*i,1),QSize(44,44)),tile});
        }
        QStringList reordered;target.saveOrder=[&](const QStringList &order){reordered=order;};
        auto *rotated=new MobileCanvasLayoutEditor(&surface,{target},[](){});
        const QPoint select(62,102);
        mouse(rotated,QEvent::MouseButtonPress,select);mouse(rotated,QEvent::MouseButtonRelease,select);
        for(auto *control:rotated->findChildren<QPushButton*>())if(control->text()==QString("Rotate toolbar"))control->click();
        const QPoint first=vertical?QPoint(24,149):QPoint(109,55),last=vertical?QPoint(114,149):QPoint(109,145);
        touch(rotated,QEvent::TouchBegin,first);QTest::qWait(510);
        const QPoint drop=last+(vertical?QPoint(9,0):QPoint(0,9));
        touch(rotated,QEvent::TouchUpdate,drop);touch(rotated,QEvent::TouchEnd,drop);settle();
        const auto image=rotated->grab().toImage();const qreal dpi=image.devicePixelRatio();
        const auto colorAt=[&](QPoint pos){return image.pixelColor(qRound(pos.x()*dpi),qRound(pos.y()*dpi));};
        require(colorAt(first)==QColor(Qt::green) && colorAt(last)==QColor(Qt::red) &&
                colorAt(first-QPoint(14,14))==QColor(Qt::white),"rotated preview order or icon orientation is inconsistent");
        rotated->closeEditor(true);settle();
        require(reordered==QStringList({"1","2","0"}),"rotated toolbar drag did not save the visible order");
    }
    qInfo("PASS: compact single-axis toolbars and edit-only mouse/finger/pen reordering with Cancel, rotation and edge scrolling");
}
