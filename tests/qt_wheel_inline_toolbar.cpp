/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <QApplication>
#include <QMainWindow>
#include <QTemporaryDir>
#include <QTest>
#include "mobile_core/native_command_layout.h"
#include "mobile_core/hue_wheel.h"
static void check(bool ok,const char *why){if(!ok)qFatal("%s",why);}
static void mouse(QWidget *widget,QEvent::Type type,QPoint point){QMouseEvent e(type,point,widget->mapToGlobal(point),Qt::LeftButton,type==QEvent::MouseButtonRelease?Qt::NoButton:Qt::LeftButton,Qt::NoModifier);QApplication::sendEvent(widget,&e);}
static QFrame *drawing(MobileNativeCommandLayout *layout){auto *widget=layout->buttonForCommand("paint");while(widget&&!widget->property("mobileCommandToolbar").toBool())widget=widget->parentWidget();return qobject_cast<QFrame*>(widget);}
int main(int argc,char **argv){
    QApplication app(argc,argv);QTemporaryDir temp;check(temp.isValid(),"temporary test directory");
    app.setOrganizationName("InlineToolbarTest");app.setApplicationName("Studio");QSettings::setDefaultFormat(QSettings::IniFormat);QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,temp.path());
    qreal ratio=0;
    for(int side:{85,170,340}) {
        MobileHueWheel wheel;wheel.setMinimumSize(0,0);wheel.resize(side,side);wheel.setAttribute(Qt::WA_TranslucentBackground);wheel.show();QTest::qWait(10);
        const QImage image=wheel.grab().toImage();int thickness=0;for(int y=0;y<side/5;++y)if(image.pixelColor(side/2,y).alpha()>10)++thickness;
        const qreal current=thickness/qreal(side);check(current>.035&&current<.10,"hue ring has wrong relative thickness");if(ratio)check(qAbs(current-ratio)<.025,"hue ring does not scale with wheel");ratio=current;
        QColor chosen;wheel.onChosen=[&](QColor value,bool){chosen=value;};
        const QPoint point(side/2,qRound(side*10/170.0));mouse(&wheel,QEvent::MouseButtonPress,point);mouse(&wheel,QEvent::MouseButtonRelease,point);
        check(chosen.isValid()&&qAbs(chosen.hsvHue()-90)<3,"scaled hue ring hit testing missed its visible ring");
    }
    {
        QWidget host;host.resize(200,240);host.show();MobileInlineBrushSlider size("size",Qt::Vertical,&host);size.setRange(0.01,1000);size.setValue(25);size.setGeometry(0,0,40,200);size.show();
        int changes=0;size.onValueChanged=[&](qreal,bool){++changes;};mouse(&size,QEvent::MouseButtonPress,{20,100});check(qAbs(size.value()-125)<1,"size slider lost nonlinear brush response");mouse(&size,QEvent::MouseButtonRelease,{20,6});check(qAbs(size.value()-1000)<.001&&changes==2,"vertical size input failed");
        size.setValue(25);
        QTouchDevice device;device.setType(QTouchDevice::TouchScreen);
        const auto touch=[&](QEvent::Type type,QPoint pos) {
            const auto state=type==QEvent::TouchBegin?Qt::TouchPointPressed:type==QEvent::TouchEnd?Qt::TouchPointReleased:Qt::TouchPointMoved;
            QTouchEvent::TouchPoint point(0);point.setState(state);point.setPos(pos);point.setScreenPos(size.mapToGlobal(pos));
            QTouchEvent event(type,&device,Qt::NoModifier,state,{point});QApplication::sendEvent(&size,&event);
        };
        touch(QEvent::TouchBegin,{20,100});QTouchEvent cancel(QEvent::TouchCancel,&device);QApplication::sendEvent(&size,&cancel);
        check(qAbs(size.value()-25)<.001,"cancelled touch slider did not restore brush value");
        touch(QEvent::TouchBegin,{20,100});touch(QEvent::TouchEnd,{20,100});const int after=changes;
        QMouseEvent duplicate(QEvent::MouseButtonPress,{20,0},{20,0},size.mapToGlobal({20,0}),Qt::LeftButton,Qt::LeftButton,Qt::NoModifier,Qt::MouseEventSynthesizedByQt);QApplication::sendEvent(&size,&duplicate);
        check(changes==after,"Android synthesized mouse duplicated the inline slider input");
        MobileInlineBrushSlider opacity("opacity",Qt::Horizontal,&host);opacity.setRange(0,1);opacity.setGeometry(0,201,200,38);opacity.show();mouse(&opacity,QEvent::MouseButtonPress,{100,20});mouse(&opacity,QEvent::MouseButtonRelease,{100,20});check(qAbs(opacity.value()-.5)<.001,"horizontal opacity input failed");
    }
    QMainWindow window;auto *canvas=new QWidget;window.setCentralWidget(canvas);window.resize(420,900);
    QAction home("Home",&window);QPixmap pixel(24,24);pixel.fill(Qt::white);QIcon icon(pixel);home.setIcon(icon);
    MobileNativeCommandLayout::Commands commands;QStringList defaults;
    const auto factory=MobileWorkspaceProfiles::twoToolbarPreset().value("layout").toMap().value("toolbars").toList();
    for(const auto &bar:factory)for(const QString &id:bar.toMap().value("commands").toStringList())if(!commands.contains(id)){auto *action=new QAction(icon,id,&window);commands.insert(id,action);defaults.append(id);}
    auto *layout=MobileNativeCommandLayout::install(&window,&home,icon,commands,defaults,{});check(layout,"layout installation");window.show();QTest::qWait(80);
    auto *bar=drawing(layout);check(bar,"drawing toolbar missing");
    const auto active=MobileWorkspaceProfiles::closest(QSettings(),canvas->size());
    const auto prefix=MobileWorkspaceProfiles::group(active);
    check(QSettings().value(prefix+"toolbars").toList().size()==1,"default is not one toolbar");
    check(!QSettings().value(prefix+"showSizeSlider",true).toBool()&&!QSettings().value(prefix+"showOpacitySlider",true).toBool(),"floating sliders still enabled by default");
    check(layout->buttonForCommand("layers")&&layout->buttonForCommand("selection")&&bar->findChild<QToolButton*>("_mobileNativeMoreButton"),"merged toolbar lost navigation or drawing controls");
    auto *size=bar->findChild<MobileInlineBrushSlider*>("_mobileInlineSize");auto *opacity=bar->findChild<MobileInlineBrushSlider*>("_mobileInlineOpacity");
    check(size&&opacity&&size->isVisible()&&opacity->isVisible(),"default drawing toolbar lacks inline sliders");
    check(bar->geometry().bottom()==canvas->height()-3,"drawing toolbar did not extend to screen edge");
    check(qAbs(size->height()-opacity->height())<=1,"extra space not split equally");
    auto *paint=layout->buttonForCommand("paint");check(paint->width()==paint->height()&&paint->width()==40,"tool buttons are not compact squares");
    auto *paintButton=qobject_cast<QToolButton*>(paint);check(paintButton->iconSize()==QSize(36,36),"icons still have excessive inner padding");
    auto *top=canvas->findChild<QFrame*>("_mobileNativeToolbar");check(top->styleSheet().contains("rgba(26,29,34,168)"),"top toolbar background remains transparent");
    const int full=bar->height();layout->setInlineEnabled(false);QTest::qWait(60);check(bar->height()<full&&!size->isVisible()&&!opacity->isVisible(),"disabling expansion did not pack toolbar");
    layout->setInlineEnabled(true);QTest::qWait(60);check(bar->height()==full&&size->isVisible(),"enabling expansion failed");
    int adjusted=0;layout->onInlineParameter=[&](QString role,qreal value,bool){if(role=="opacity"&&value>=0&&value<=1)++adjusted;};mouse(opacity,QEvent::MouseButtonPress,{opacity->width()/2,opacity->height()/2});mouse(opacity,QEvent::MouseButtonRelease,{opacity->width()/2,opacity->height()/2});check(adjusted==2,"inline slider did not reach native bridge callback");
    window.resize(1000,650);QTest::qWait(320);
    const QString profile=MobileWorkspaceProfiles::closest(QSettings(),canvas->size());const QString key=MobileWorkspaceProfiles::group(profile)+"toolbars";auto bars=QSettings().value(key).toList();check(bars.size()==1,"default toolbar was not merged");auto changed=bars[0].toMap();changed.insert("edge",0);changed.remove("placement");bars[0]=changed;QSettings().setValue(key,bars);layout->reloadSettings();QTest::qWait(70);
    bar=drawing(layout);size=bar->findChild<MobileInlineBrushSlider*>("_mobileInlineSize");opacity=bar->findChild<MobileInlineBrushSlider*>("_mobileInlineOpacity");
    check(bar->width()>bar->height()&&size->isVisible()&&size->width()>size->height(),"rotated inline controls are not aligned with toolbar");
    check(qAbs(size->width()-opacity->width())<=1&&bar->geometry().right()==canvas->width()-3,"horizontal expansion or 50/50 split failed");
    auto stored=QSettings().value(key).toList();auto extra=stored.first().toMap();extra.insert("name","Second");extra.insert("edge",3);extra.insert("commands",QStringList{"paint","erase"});extra.insert("extend",true);extra.remove("placement");stored.append(extra);QSettings().setValue(key,stored);layout->reloadSettings();QTest::qWait(70);
    auto *second=canvas->findChild<QFrame*>("_mobileCustomToolbar");check(second&&second->isVisible(),"second toolbar missing");
    auto *secondSize=second->findChild<MobileInlineBrushSlider*>("_mobileInlineSize");check(secondSize&&secondSize->isVisible(),"independent second toolbar expansion failed");
    extra.insert("extend",false);stored[1]=extra;QSettings().setValue(key,stored);layout->reloadSettings();QTest::qWait(70);
    second=canvas->findChild<QFrame*>("_mobileCustomToolbar");check(second&&!second->findChild<MobileInlineBrushSlider*>("_mobileInlineSize")->isVisible(),"disabled secondary toolbar still extended");
    check(canvas->findChild<QFrame*>("_mobileNativeToolbar")->findChild<MobileInlineBrushSlider*>("_mobileInlineSize")->isVisible(),"second toolbar preference disabled primary expansion");
    qInfo("PASS: proportional hue ring and hit testing, compact squares, top background, native inline values and edge expansion in both orientations");
}