/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Floating toolbar for the independent Krita canvas. Layout entries
 * are stable command IDs. Qt's defaultAction drives every button.
 */
#pragma once
#include "search_control.h"
#if defined(Q_OS_ANDROID) || defined(KRITA_MOBILE_QT_TEST)
#include <QAction>
#include <QCheckBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QEvent>
#include <QFormLayout>
#include <QSpinBox>
#include <QStackedWidget>
#include <QFrame>
#include <QGraphicsOpacityEffect>
#include <QHBoxLayout>
#include <QInputMethod>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMainWindow>
#include <QMargins>
#include <QMap>
#include <QMenu>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QScopedValueRollback>
#include <QScopeGuard>
#include <QTimer>
#include <QTabBar>
#include <QSet>
#include <QSettings>
#include <QSignalBlocker>
#include <QVector>
#include <QToolButton>
#include <QVBoxLayout>
#include <QtMath>
#include <algorithm>
#include "touch_scroll.h"
#include "inline_brush_slider.h"
#include "touch_action_picker.h"
#include "workspace_profiles.h"
#include "recent_colors.h"
#include "canvas_layout_editor.h"
#include "overlay_placement.h"
#include "toolbar_drag_gesture.h"
#ifdef Q_OS_ANDROID
#include <QAndroidJniObject>
#endif

class MobileNativeCommandLayout final : public QObject
{
public:
    using Commands=QMap<QString,QPointer<QAction>>;

    static MobileNativeCommandLayout *install(QMainWindow *host,QAction *home,const QIcon &settingsIcon,
                        const Commands &commands,const QStringList &defaults,
                        const QList<QAction*> &moreActions,QAction *canvasOnly=nullptr,
                        MobileToolbarGestureButton::InlineAdjustment adjust={},
                        MobileToolbarGestureButton::ColorSample sample={},
                        std::function<void(const QColor &)> selectColor={},
                        MobileToolbarGestureButton::ColorSample eyedropperSample={},
                        std::function<MobileToolbarGestureButton::Hold(const QString &)> holdFor={})
    {
        QWidget *canvas=host?host->centralWidget():nullptr;
        if(!canvas || !home || toolbar(canvas))return nullptr;
        MobileToolbarDrag::migrateSizeDefault();
        auto *layout=new MobileNativeCommandLayout(canvas,commands,defaults);
        layout->m_adjust=std::move(adjust);
        layout->m_sample=std::move(sample);
        layout->m_eyedropperSample=std::move(eyedropperSample);
        layout->m_holdFor=std::move(holdFor);
        layout->m_selectColor=std::move(selectColor);
        layout->m_recentColors=MobileRecentColors::load();
        layout->m_historyEnabled=bool(layout->m_selectColor);
        auto *row=new QHBoxLayout(layout->m_toolbar);
        row->setContentsMargins(0,0,0,0);
        row->setSpacing(1);
        auto *legacyHome=layout->makeButton(layout->m_toolbar,home,QStringLiteral("home"));
        legacyHome->setProperty("_mobileMergedHome",true);legacyHome->hide();row->addWidget(legacyHome);

        layout->m_scroll=new QScrollArea(layout->m_toolbar);
        layout->m_scroll->setObjectName(QStringLiteral("_mobileNativeCommandScroll"));
        layout->m_scroll->setFrameShape(QFrame::NoFrame);
        layout->m_scroll->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Ignored);
        layout->m_scroll->setStyleSheet(QStringLiteral(
            "QScrollArea#_mobileNativeCommandScroll{background:transparent;border:0;}"));
        layout->m_scroll->viewport()->setAutoFillBackground(false);
        MobileTouchScroll::configure(layout->m_scroll);
        row->addWidget(layout->m_scroll,1);

        auto *settings=new QAction(settingsIcon,QObject::tr("Home, settings and tools"),layout);
        auto *more=layout->makeButton(layout->m_toolbar,settings,QStringLiteral("settings-menu"));
        more->setObjectName(QStringLiteral("_mobileNativeMoreButton"));
        row->addWidget(more);
        auto *menu=new QMenu(more);
        menu->setObjectName(QStringLiteral("_mobileNativeSettingsMenu"));
        menu->setTitle(QObject::tr("Home, settings and tools"));
        QObject::connect(settings,&QAction::triggered,menu,[canvas,more,menu]() {
            const bool tools=QSettings().value(QStringLiteral("MobileStudio/settingsMenuTab"),menu->property("mobileActiveTab")).toInt()==1;
            auto *tab=tools?menu->findChild<QMenu*>(QStringLiteral("_mobileNativeToolsMenu")):menu;
            mobileShowMenu(canvas,more,tab?tab:menu);
        });

        QMenu *preferences=nullptr;
        for(auto *entry:moreActions) {
            auto *group=entry?entry->menu():nullptr;
            if(group && group->objectName()==QStringLiteral("mobileSettingsGroup")) {
                preferences=group;
                break;
            }
        }
        if(!preferences)preferences=new QMenu(QObject::tr("Settings"),menu);
        auto *toolsTab=new QMenu(QObject::tr("Tools"),menu);
        toolsTab->setObjectName(QStringLiteral("_mobileNativeToolsMenu"));
        menu->setProperty("mobileMenuTabs",true);
        toolsTab->setProperty("mobileMenuTabs",true);
        // Keep the preferences source for action ownership and dynamic state.
        QObject::connect(menu,&QMenu::aboutToShow,preferences,[preferences]() {Q_EMIT preferences->aboutToShow();});
        auto *edit=preferences->addAction(QObject::tr("Edit UI Layout…"));
        QObject::connect(edit,&QAction::triggered,layout,[layout]() {
            QTimer::singleShot(0,layout,[layout]() {layout->editCanvasLayout();});
        });
        auto *toolbars=preferences;
        layout->m_toolbarsMenu=toolbars;
        auto *commandsAction=toolbars->addAction(QObject::tr("Customize toolbar commands…"));
        commandsAction->setProperty("mobileSettingsPage",true);
        QObject::connect(commandsAction,&QAction::triggered,layout,[layout]() {
            QTimer::singleShot(0,layout,[layout]() {layout->editToolbar();});
        });
        auto *drawing=toolbars->addMenu(QObject::tr("Drawing commands"));
        for(const auto &id:defaults)
            if(auto action=commands.value(id))drawing->addAction(action);
        drawing->menuAction()->setVisible(!drawing->isEmpty());
        drawing->menuAction()->setProperty("mobileToolsTab",true);
        for(auto *action:preferences->actions())if(action->objectName()==QStringLiteral("mobileSettingsPresets")) {
            preferences->removeAction(action);preferences->addAction(action);break;
        }
        for(auto *action:preferences->actions())
            (action->property("mobileToolsTab").toBool()?toolsTab:menu)->addAction(action);
        layout->m_toolbarsMenu=menu;
        for(QAction *action:moreActions) {
            if(!action || action==preferences->menuAction())continue;
            (action->property("mobileToolsTab").toBool()?toolsTab:menu)->addAction(action);
        }

        if(canvasOnly) {
            auto *restore=new QToolButton(canvas);
            layout->m_restore=restore;
            restore->setObjectName(QStringLiteral("_mobileNativeRestoreControls"));
            restore->setText(QObject::tr("Show Controls"));
            restore->setMinimumSize(110,44);
            restore->setStyleSheet(QStringLiteral(
                "QToolButton{background:#252529;color:#f4f4f5;"
                "border:1px solid #55555c;border-radius:8px;}"));
            restore->adjustSize();
            restore->move(2,2);
            restore->setVisible(canvasOnly->isChecked());
            QObject::connect(restore,&QToolButton::clicked,canvasOnly,
                             [canvasOnly]() {canvasOnly->setChecked(false);});
            QObject::connect(canvasOnly,&QAction::toggled,layout,
                             [layout,restore](bool enabled) {
                layout->m_canvasOnly=enabled;
                if(enabled && layout->m_editor)layout->m_editor->closeEditor(false);
                layout->m_toolbar->setVisible(!enabled);
                restore->setVisible(enabled);
                layout->position();
            });
        }
        canvas->installEventFilter(layout);
        if(auto *stack=qobject_cast<QStackedWidget*>(canvas)) {
            QObject::connect(stack,&QStackedWidget::currentChanged,layout,[layout,menu](int) {
                layout->cancelToolbarGestures();
                if(menu->isVisible())menu->hide();
                if(layout->m_editor)layout->m_editor->closeEditor(false);
                layout->requestPosition();
            });
        }
        QObject::connect(qApp,&QGuiApplication::applicationStateChanged,layout,
                         [layout](Qt::ApplicationState state) {
            if(state!=Qt::ApplicationActive)layout->cancelToolbarGestures();
        });
        layout->m_canvasOnly=canvasOnly && canvasOnly->isChecked();
        layout->m_toolbar->setVisible(!layout->m_canvasOnly);
        layout->m_workspaceTimer.setSingleShot(true);
        layout->m_workspaceTimer.setInterval(150);
        QObject::connect(&layout->m_workspaceTimer,&QTimer::timeout,layout,
                         [layout]() {layout->switchWorkspace();});
        QObject::connect(QGuiApplication::inputMethod(),&QInputMethod::visibleChanged,layout,
                         [layout]() {layout->m_workspaceTimer.start();});
        layout->switchWorkspace();
        if(layout->m_profile.isEmpty())layout->rebuild();
        return layout;
    }

    void setHomeAction(QAction *home)
    {
        m_homeAction=home;
        if(!m_toolbarsMenu)return;
        const auto actions=m_toolbarsMenu->actions();
        auto *before=actions.isEmpty()?nullptr:actions.first();
        if(home)m_toolbarsMenu->insertAction(before,home);
        // Saving the project and exporting a file are distinct, common
        // operations. Keep both beside Home rather than only in Documents.
        for(const auto &id:{QStringLiteral("save"),QStringLiteral("export"),QStringLiteral("versions")})
            if(const auto action=m_commands.value(id))m_toolbarsMenu->insertAction(before,action);
    }
    static QString inlinePreference(){return QStringLiteral("MobileStudio/extendDrawingToolbar");}
    static bool inlineEnabled(){return QSettings().value(inlinePreference(),true).toBool();}
    void setInlineEnabled(bool enabled){
        QSettings().setValue(inlinePreference(),enabled);int best=m_bars.size()>1?1:0;
        for(int i=best+1;i<m_bars.size();++i)if(m_bars[i].ids.size()>m_bars[best].ids.size())best=i;
        for(int i=0;i<m_bars.size();++i)m_bars[i].extend=enabled && i==best;
        saveBars();requestPosition();
    }
    std::function<void(const QString&,qreal,bool)> onInlineParameter;
    std::function<void()> beforeInlineAdjustment;
    void syncInlineParameters(qreal size,qreal opacity,qreal maximum) {
        m_inlineSize=size;m_inlineOpacity=opacity;m_inlineMaximum=maximum;
        QVector<QFrame*> frames=m_extra;frames.prepend(m_toolbar);
        for(auto *frame:frames) {
            if(auto *slider=frame->findChild<MobileInlineBrushSlider*>(QStringLiteral("_mobileInlineSize"))) {
                slider->setRange(.01,maximum);slider->setValue(size);
            }
            if(auto *slider=frame->findChild<MobileInlineBrushSlider*>(QStringLiteral("_mobileInlineOpacity")))slider->setValue(opacity);
        }
    }
    void configureInlineParameter(const QString &role,const QString &label,const QString &unit,
                                  qreal low,qreal high,qreal value,bool cubic,bool enabled=true,QObject *target=nullptr) {
        QVector<QFrame*> frames=m_extra;frames.prepend(m_toolbar);
        const QString name=role==QStringLiteral("size")?QStringLiteral("_mobileInlineSize"):QStringLiteral("_mobileInlineOpacity");
        for(auto *frame:frames)if(auto *slider=frame->findChild<MobileInlineBrushSlider*>(name)) {
            slider->configureParameter(label,unit,low,high,value,cubic,enabled,target);
        }
    }
    QList<QPair<QString,QString>> visibleGestureButtons() const
    {
        QList<QPair<QString,QString>> result;
        QSet<QString> seen;
        const auto append=[&](QFrame *frame) {
            if(!frame->isVisible())return;
            for(auto *button:frame->findChildren<QToolButton*>()) {
                const auto id=button->property("_mobileToolbarCommandId").toString();
                if(id.isEmpty() || seen.contains(id) || !button->isVisibleTo(frame))continue;
                seen.insert(id);
                result.append({id,button->accessibleName()});
            }
        };
        append(m_toolbar);
        for(auto *frame:m_extra)append(frame);
        return result;
    }

    QWidget *buttonForCommand(const QString &id) const
    {
        for(auto *button:static_cast<QWidget*>(parent())->findChildren<QToolButton*>())
            if(button->property("_mobileToolbarCommandId").toString()==id && button->isVisible())
                return button;
        return nullptr;
    }

    std::function<void()> onToolbarPositioned;

    void syncToolbarGestures()
    {
        for(auto *button:static_cast<QWidget*>(parent())->findChildren<QToolButton*>()) {
            if(auto *gesture=dynamic_cast<MobileToolbarGestureButton*>(button))
                gesture->syncGesturePolicy();
        }
    }

    void cancelToolbarGestures()
    {
        for(auto *button:static_cast<QWidget*>(parent())->findChildren<QToolButton*>())
            if(auto *gesture=dynamic_cast<MobileToolbarGestureButton*>(button))
                gesture->cancelGesture();
    }

    void setLayoutPanels(std::function<QVector<MobileCanvasLayoutEditor::Target>()> panels,
                         std::function<void(bool)> editing)
    {
        m_layoutPanels=std::move(panels);
        m_layoutEditing=std::move(editing);
    }

    void bindWorkspace(std::function<void(const QString &,bool)> apply)
    {
        m_applyWorkspace=std::move(apply);
        if(!m_profile.isEmpty())m_applyWorkspace(m_profile,m_portrait);
    }

    void reloadSettings()
    {
        m_historyEnabled=bool(m_selectColor);
        if(!m_profile.isEmpty())loadWorkspace();
    }

    void updateStrokeColors(const QStringList &colors)
    {
        if(m_recentColors==colors)return;
        m_recentColors=colors;
        if(m_historyEnabled)requestPosition();
    }

    static const char *overlayBoundsProperty()
    {
        return "_mobileToolbarOverlayBounds";
    }

    static QRect overlayBounds(QWidget *canvas)
    {
        if(!canvas)return {};
        const QVariant saved=canvas->property(overlayBoundsProperty());
        return saved.isValid()?saved.toRect():controlBounds(canvas);
    }

    static QMargins cameraMargins(const QWidget *widget)
    {
#ifdef Q_OS_ANDROID
        const quint64 insets=QAndroidJniObject::callStaticMethod<jlong>(
            "org/krita/android/MainActivity","studioCutoutInsets","()J");
        const qreal scale=widget->devicePixelRatioF();
        return QMargins(qCeil(((insets>>48)&0xffff)/scale),
                        qCeil(((insets>>32)&0xffff)/scale),
                        qCeil(((insets>>16)&0xffff)/scale),
                        qCeil((insets&0xffff)/scale));
#else
        Q_UNUSED(widget);
        return {};
#endif
    }

    static QList<QRect> cameraCutouts(const QWidget *widget)
    {
        QList<QRect> result;
#ifdef Q_OS_ANDROID
        const QString packed=QAndroidJniObject::callStaticObjectMethod(
            "org/krita/android/MainActivity","studioCutoutRects","()Ljava/lang/String;").toString();
        const qreal scale=widget->devicePixelRatioF();
        const QPoint origin=widget->mapToGlobal(QPoint());
        for(const auto &entry:packed.split(QLatin1Char(';'),Qt::SkipEmptyParts)) {
            const auto values=entry.split(QLatin1Char(','));
            if(values.size()!=4)continue;
            const QRect rect(qFloor(values[0].toInt()/scale)-origin.x(),
                             qFloor(values[1].toInt()/scale)-origin.y(),
                             qCeil(values[2].toInt()/scale),qCeil(values[3].toInt()/scale));
            if(rect.intersects(widget->rect()))result.append(rect);
        }
#else
        Q_UNUSED(widget);
#endif
        return result;
    }

    static QRect controlBounds(const QWidget *canvas)
    {
        // The canvas already uses Qt's actual content geometry. Avoid the
        // camera's rectangle when placing controls, rather than insetting
        // the entire top edge (or applying the system's inset twice).
        return canvas->rect().adjusted(2,2,-2,-2);
    }

    static int panelTopInset(QWidget *canvas)
    {
        return overlayBounds(canvas).top();
    }

protected:
    bool eventFilter(QObject *watched,QEvent *event) override
    {
        if(watched==parent() &&
           (event->type()==QEvent::Resize || event->type()==QEvent::Show)) {
            if(m_editor)m_editor->setGeometry(static_cast<QWidget*>(parent())->rect());
            else {
                requestPosition();
                if(event->type()==QEvent::Show) switchWorkspace();
                else m_workspaceTimer.start();
            }
        }
        return false;
    }

private:
#ifdef KRITA_MOBILE_QT_TEST
    friend struct MobileCommandLayoutTestAccess;
#endif
    enum Edge {Top,Bottom,Left,Right};
    struct Bar {
        QString name;
        QStringList ids;
        Edge edge=Top;
        int alignment=0;
        int target=40;
        int icon=36;
        int spacing=0;
        int opacity=66;
        int homeOpacity=100;
        QRectF placement;
        bool adaptive=false;
        bool colorHistory=true;
        bool settingsBeforeCommands=false;
        bool extend=false;
        bool fillWidth=false;
    };

    MobileNativeCommandLayout(QWidget *canvas,const Commands &commands,
                              const QStringList &defaults)
        : QObject(canvas),m_commands(commands),m_defaults(defaults)
    {
        m_bars.append(defaultBar());
        m_toolbar=new QFrame(canvas);
        m_toolbar->setObjectName(QStringLiteral("_mobileNativeToolbar"));
    }

    void switchWorkspace()
    {
        if(m_editor || QGuiApplication::inputMethod()->isVisible())return;
        const auto *canvas=static_cast<QWidget*>(parent());
        const QSize size=canvas->size();
        if(!canvas->isVisible() || size.width()<120 || size.height()<120)return;
        const bool portrait=MobileWorkspaceProfiles::portraitDefault(size,m_portrait);
        if(!m_profile.isEmpty() && MobileWorkspaceProfiles::matches(size,m_profileSize) &&
           portrait==m_portrait)return;
        if(QApplication::activeModalWidget()) {
            m_workspaceTimer.start();
            return;
        }
        m_profileSize=size;
        m_portrait=portrait;
        QSettings settings;
        m_profile=MobileWorkspaceProfiles::closest(settings,size);
        if(m_profile.isEmpty())m_profile=QUuid::createUuid().toString(QUuid::WithoutBraces);
        const QString prefix=MobileWorkspaceProfiles::group(m_profile);
        const QString migrated=QStringLiteral("MobileStudio/workspacesMigrated");
        if(!settings.value(migrated,false).toBool()) {
            const QString studio=QStringLiteral("MobileStudio/");
            for(const auto *suffix:{"toolbars","primaryToolbarCommands","canvasPanelPlacements",
                                    "layersHorizontal","layerCorner","layerWidth","layerHeight",
                                    "layersCollapsed","showBrushSliders","showSizeSlider","showOpacitySlider",
                                    "sizeSliderCorner","sizeSliderWidth","opacitySliderCorner","opacitySliderWidth"}) {
                const QString key=QString::fromLatin1(suffix);
                if(!settings.contains(studio+key))continue;
                settings.setValue(prefix+key,settings.value(studio+key));
                MobileWorkspaceProfiles::remember(settings,m_profile,size);
            }
            settings.setValue(migrated,true);
        }
        loadWorkspace();
    }

    void loadWorkspace()
    {
        m_bars={defaultBar()};
        QSettings settings;
        MobileWorkspaceProfiles::upgradePhoneDefault(settings,m_profile,m_profileSize);
        bool hadInline=false;for(const auto &value:settings.value(settingsKey()).toList())if(value.toMap().contains(QStringLiteral("extend")))hadInline=true;
        if(!settings.contains(settingsKey()) && !settings.contains(
            MobileWorkspaceProfiles::group(m_profile)+QStringLiteral("primaryToolbarCommands"))) {
            const auto factory=MobileWorkspaceProfiles::narrowPhone(m_profileSize)?MobileWorkspaceProfiles::phonePortraitLayout(m_profileSize):MobileWorkspaceProfiles::singleToolbarPreset().value(QStringLiteral("layout")).toMap();
            for(auto it=factory.cbegin();it!=factory.cend();++it)
                settings.setValue(MobileWorkspaceProfiles::group(m_profile)+it.key(),it.value());
            MobileWorkspaceProfiles::remember(settings,m_profile,m_profileSize);
        }
        const auto saved=settings.value(settingsKey()).toList();
        m_builtin=saved.isEmpty() && !settings.contains(
            MobileWorkspaceProfiles::group(m_profile)+QStringLiteral("primaryToolbarCommands"));
        if(saved.isEmpty()) {
            if(!m_builtin)m_bars.first().edge=Top;
            m_bars.first().ids=settings.value(
                MobileWorkspaceProfiles::group(m_profile)+QStringLiteral("primaryToolbarCommands"),m_defaults).toStringList();
        } else {
            m_bars.clear();
            for(const auto &item:saved) {
                const auto data=item.toMap();
                Bar bar;
                bar.name=data.value(QStringLiteral("name")).toString();
                bar.ids=data.value(QStringLiteral("commands")).toStringList();
                bar.edge=Edge(qBound(0,data.value(QStringLiteral("edge")).toInt(),3));
                bar.alignment=qBound(0,data.value(QStringLiteral("alignment")).toInt(),2);
                bar.target=qBound(30,data.value(QStringLiteral("target"),40).toInt(),72);
                bar.icon=qBound(16,data.value(QStringLiteral("icon"),36).toInt(),qMin(64,bar.target-2));
                bar.spacing=qBound(0,data.value(QStringLiteral("spacing"),0).toInt(),12);
                bar.opacity=qBound(0,data.value(QStringLiteral("opacity"),66).toInt(),100);
                bar.homeOpacity=100;
                bar.colorHistory=data.value(QStringLiteral("colorHistory"),
                    settings.value(QStringLiteral("MobileStudio/toolbarColorHistory"),true)).toBool();
                bar.settingsBeforeCommands=data.value(QStringLiteral("settingsBeforeCommands"),false).toBool();
                bar.extend=data.value(QStringLiteral("extend"),false).toBool();
                bar.fillWidth=data.value(QStringLiteral("fillWidth"),false).toBool();
                bar.placement=data.value(QStringLiteral("placement")).toRectF();
                m_bars.append(bar);
            }
        }
        if(!m_commands.contains(QStringLiteral("shortcut")))
            for(auto &bar:m_bars)bar.ids.removeAll(QStringLiteral("shortcut"));
        // Upgrade existing layouts once, retaining their other commands and geometry.
        const QString navigationMigration=MobileWorkspaceProfiles::group(m_profile)+
            QStringLiteral("topBarNavigationV1");
        if(!settings.value(navigationMigration,false).toBool()) {
            if(m_commands.contains(QStringLiteral("reference-images"))) {
                for(auto &bar:m_bars)bar.ids.removeAll(QStringLiteral("reference-images"));
                m_bars.first().ids.prepend(QStringLiteral("reference-images"));
            }
            saveBars();
            settings.setValue(navigationMigration,true);
        }
        const QString selectionMigration=MobileWorkspaceProfiles::group(m_profile)+
            QStringLiteral("selectionToolbarV1");
        if(m_commands.contains(QStringLiteral("selection")) &&
           !settings.value(selectionMigration,false).toBool()) {
            bool present=false;
            int side=-1;
            for(int i=0;i<m_bars.size();++i) {
                present|=m_bars[i].ids.contains(QStringLiteral("selection"));
                if(side<0 && verticalEdge(m_bars[i].edge))side=i;
            }
            if(!present) {
                if(side<0) {
                    Bar bar;
                    bar.name=QObject::tr("Drawing tools");
                    bar.edge=Left;
                    bar.colorHistory=false;
                    m_bars.append(bar);
                    side=m_bars.size()-1;
                }
                auto &ids=m_bars[side].ids;
                const int transform=ids.indexOf(QStringLiteral("transform"));
                ids.insert(transform<0?ids.size():transform,QStringLiteral("selection"));
                saveBars();
            }
            settings.setValue(selectionMigration,true);
        }
        const QString compactMigration=MobileWorkspaceProfiles::group(m_profile)+QStringLiteral("compactToolbarV1");
        if(!settings.value(compactMigration,false).toBool()) {
            for(auto &bar:m_bars)if(bar.target==44 && bar.icon==24 && bar.spacing<=1) {
                bar.target=40;bar.icon=36;bar.spacing=0;
            }
            if(m_bars.first().opacity==0)m_bars.first().opacity=66;
            saveBars();settings.setValue(compactMigration,true);
        }
        const QString mergedKey=MobileWorkspaceProfiles::group(m_profile)+QStringLiteral("singleLeftToolbarV1");
        if(!settings.value(mergedKey,false).toBool()) {
            Bar merged=m_bars.first();for(const auto &bar:m_bars)if(bar.ids.size()>merged.ids.size())merged=bar;
            QStringList ids;for(const auto &bar:m_bars)for(const auto &id:bar.ids)if(!ids.contains(id))ids.append(id);
            merged.ids=ids;merged.name=QObject::tr("Drawing toolbar");merged.edge=Left;merged.placement={};merged.settingsBeforeCommands=true;merged.adaptive=false;
            m_bars={merged};m_builtin=false;saveBars();
            settings.setValue(MobileWorkspaceProfiles::group(m_profile)+QStringLiteral("showSizeSlider"),false);
            settings.setValue(MobileWorkspaceProfiles::group(m_profile)+QStringLiteral("showOpacitySlider"),false);
            settings.setValue(mergedKey,true);
        }
        const QString inlineKey=MobileWorkspaceProfiles::group(m_profile)+QStringLiteral("inlinePerToolbarV1");
        if(!settings.value(inlineKey,false).toBool()){
            if(!hadInline && inlineEnabled()){int best=m_bars.size()>1?1:0;for(int i=best+1;i<m_bars.size();++i)if(m_bars[i].ids.size()>m_bars[best].ids.size())best=i;m_bars[best].extend=true;}
            settings.setValue(inlineKey,true);saveBars();
        }
        m_bars.first().adaptive=m_builtin;
        rebuild();
        if(m_applyWorkspace)m_applyWorkspace(m_profile,m_portrait);
    }

    Bar defaultBar() const
    {
        Bar bar;
        bar.name=QObject::tr("Main toolbar");
        bar.ids=m_defaults;
        bar.edge=m_portrait?Bottom:Left;
        bar.colorHistory=QSettings().value(QStringLiteral("MobileStudio/toolbarColorHistory"),true).toBool();
        return bar;
    }

    QString settingsKey() const
    {
        return MobileWorkspaceProfiles::group(m_profile)+QStringLiteral("toolbars");
    }

    static QString toolbarStyle(const Bar &bar)
    {
        return QStringLiteral(
            "QFrame[mobileCommandToolbar=\"true\"]{background:rgba(26,29,34,%1);"
            "border:1px solid rgba(255,255,255,%2);border-radius:8px;}"
            "QToolButton{background:transparent;color:white;border:1px solid transparent;"
            "border-radius:5px;padding:0;}"
            "QToolButton:pressed,QToolButton:checked{background:#234e62;border-color:#a7def1;}"
            "QToolButton:disabled{color:#b6b8bc;}"
            "QToolButton::menu-indicator{image:none;width:0;}")
            .arg(bar.opacity*255/100).arg(bar.opacity*98/100);
    }

    void saveBars() const
    {
        QVariantList values;
        for(const auto &bar:m_bars) {
            const QVariantMap value{
                {QStringLiteral("name"),bar.name},{QStringLiteral("commands"),bar.ids},
                {QStringLiteral("edge"),int(bar.edge)},{QStringLiteral("alignment"),bar.alignment},
                {QStringLiteral("target"),bar.target},{QStringLiteral("icon"),bar.icon},
                {QStringLiteral("spacing"),bar.spacing},{QStringLiteral("opacity"),bar.opacity},
                {QStringLiteral("placement"),bar.placement},
                {QStringLiteral("colorHistory"),bar.colorHistory},
                {QStringLiteral("settingsBeforeCommands"),bar.settingsBeforeCommands},
                {QStringLiteral("extend"),bar.extend},
                {QStringLiteral("fillWidth"),bar.fillWidth},
                {QStringLiteral("homeOpacity"),bar.homeOpacity}
            };
            values.append(value);
        }
        QSettings settings;
        const auto *canvas=static_cast<const QWidget*>(parent());
        const QSize stored=MobileWorkspaceProfiles::sizeForSave(
            canvas->size(),m_profileSize,m_portrait);
        MobileWorkspaceProfiles::remember(settings,m_profile,stored);
        settings.setValue(settingsKey(),values);
    }

    static QFrame *toolbar(QWidget *canvas)
    {
        return canvas?canvas->findChild<QFrame*>(
            QStringLiteral("_mobileNativeToolbar"),Qt::FindDirectChildrenOnly):nullptr;
    }

    MobileToolbarGestureButton *makeButton(QWidget *parent,QAction *action,const QString &id,
                                           int target=40,int icon=36,bool vertical=false,bool square=true)
    {
        auto hold=m_holdFor?m_holdFor(id):MobileToolbarGestureButton::Hold{};
        if(id==QStringLiteral("settings-menu"))hold=[this]() {
            const QPointer<QAction> home=m_homeAction;
            if(m_toolbar)for(auto *frame:m_toolbar->parentWidget()->findChildren<QFrame*>())
                if(auto *panel=dynamic_cast<MobileTransientPanel*>(frame))if(panel->isVisible())panel->close();
            if(home)QTimer::singleShot(0,home,[home]() {if(home)home->trigger();});
        };
        auto *button=new MobileToolbarGestureButton(parent,id,vertical,m_adjust,
            id==QStringLiteral("eyedropper")?m_eyedropperSample:m_sample,std::move(hold));
        button->setProperty("_mobileToolbarCommandId",id);
        button->setDefaultAction(action);
        button->setFocusPolicy(Qt::NoFocus);
        button->setIconSize(QSize(icon,icon));
        const auto sync=[button,action,target,vertical,square]() {
            QString label=action->text();
            label.remove(QLatin1Char('&'));
            button->setAccessibleName(label);
            button->setVisible(action->isVisible() && !button->property("_mobileMergedHome").toBool());
            button->setToolButtonStyle(action->icon().isNull()?
                Qt::ToolButtonTextOnly:Qt::ToolButtonIconOnly);
            const int width=action->icon().isNull() && !vertical && !square?
                qBound(target,button->fontMetrics().horizontalAdvance(label)+10,132):target;
            button->setFixedSize(width,target);
            button->setToolTip(action->toolTip().isEmpty()?label:action->toolTip());
        };
        QObject::connect(action,&QAction::changed,button,sync);
        sync();
        return button;
    }

    static constexpr int historyThickness=22;

    void placeHistory(QFrame *frame,Edge edge,int margin,bool show)
    {
        auto *history=frame->findChild<QFrame*>(QStringLiteral("_mobileToolbarColorHistory"),
                                                Qt::FindDirectChildrenOnly);
        int left=margin,top=margin,right=margin,bottom=margin;
        if(show) {
            switch(edge) {
            case Top:bottom+=historyThickness;break;
            case Bottom:top+=historyThickness;break;
            case Left:right+=historyThickness;break;
            case Right:left+=historyThickness;break;
            }
        }
        frame->layout()->setContentsMargins(left,top,right,bottom);
        if(!show) {
            if(history)history->hide();
            return;
        }
        const bool vertical=edge==Left || edge==Right;
        if(!history) {
            history=new QFrame(frame);
            history->setObjectName(QStringLiteral("_mobileToolbarColorHistory"));
            history->setAccessibleName(QObject::tr("Toolbar color history"));
            history->setStyleSheet(QStringLiteral(
                "QFrame#_mobileToolbarColorHistory{background:transparent;border:0;}"));
            auto *row=new QBoxLayout(vertical?QBoxLayout::TopToBottom:
                                             QBoxLayout::LeftToRight,history);
            row->setContentsMargins(2,2,2,2);
            row->setSpacing(2);
            for(int i=0;i<8;++i) {
                auto *swatch=new QToolButton(history);
                swatch->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Ignored);
                swatch->setMaximumSize(vertical?18:44,vertical?44:18);
                row->addWidget(swatch,1);
                QObject::connect(swatch,&QToolButton::clicked,history,[this,i]() {
                    const QColor color(m_recentColors.value(i));
                    if(color.isValid())m_selectColor(color);
                });
            }
            row->addStretch();
        }
        const int length=vertical?frame->height():frame->width();
        const int count=qMin(m_recentColors.size(),qMax(1,length/32));
        for(int i=0;i<8;++i) {
            auto *swatch=static_cast<QToolButton*>(history->layout()->itemAt(i)->widget());
            swatch->setVisible(i<count);
            if(i>=count)continue;
            const QColor color(m_recentColors.at(i));
            const auto name=color.name(QColor::HexRgb);
            if(swatch->accessibleName()==name && swatch->property("swatchColor").value<QColor>()==color)
                continue;
            swatch->setAccessibleName(name);
            swatch->setToolTip(name);
            swatch->setProperty("swatchColor",color);
            swatch->setStyleSheet(QStringLiteral(
                "QToolButton{background:rgba(%1,%2,%3,%4);border:1px solid #a6a6ae;border-radius:3px;}"
                "QToolButton:pressed{border:2px solid white;}")
                .arg(color.red()).arg(color.green()).arg(color.blue()).arg(color.alpha()));
        }
        const int x=edge==Left?frame->width()-historyThickness:0;
        const int y=edge==Top?frame->height()-historyThickness:0;
        history->setGeometry(x,y,vertical?historyThickness:length,
                                 vertical?length:historyThickness);
        history->show();
        history->raise();
    }

    static bool verticalEdge(Edge edge) {return edge==Left || edge==Right;}

    static void reserveEdge(QRect &usable,const QRect &bar,Edge edge,bool filled=false)
    {
        switch(edge) {
        case Top:MobileWorkspaceProfiles::reserveTopToolbarRow(usable,bar,filled);break;
        case Bottom:if(qAbs(bar.bottom()-usable.bottom())<=8)usable.setBottom(bar.top()-3);break;
        case Left:if(qAbs(bar.left()-usable.left())<=8)usable.setLeft(bar.right()+3);break;
        case Right:if(qAbs(bar.right()-usable.right())<=8)usable.setRight(bar.left()-3);break;
        }
    }

    QRect editedBarGeometry(QFrame *frame,const Bar &bar,const QRect &bounds,
                            bool history,const QList<QRect> &occupied) const
    {
        QRect rect=MobileCanvasLayoutEditor::absolute(bar.placement,bounds);
        const bool vertical=verticalEdge(bar.edge);
        const int breadth=bar.target+2+(history?historyThickness:0);
        const int minimumLength=frame==m_toolbar?bar.target+4:bar.target+2;
        const int available=vertical?bounds.height():bounds.width();
        const auto *scroll=frame==m_toolbar?m_scroll:
            static_cast<QScrollArea*>(frame->layout()->itemAt(0)->widget());
        const auto *commands=scroll->widget();
        const int commandLength=commands?(vertical?commands->height():commands->width()):0;
        if(frame!=m_toolbar && commandLength<=0)return {};
        const int padding=frame==m_toolbar?bar.target+4:2;
        const int savedLength=vertical?rect.height():rect.width();
        const int length=qMin(padding+commandLength,qMin(available,qMax(minimumLength,savedLength)));
        const int cross=qMin(breadth,vertical?bounds.width():bounds.height());
        rect.setSize(vertical?QSize(cross,length):QSize(length,cross));
        rect.moveTo(bounds.x()+qRound(bar.placement.x()*(bounds.width()-rect.width())),
                    bounds.y()+qRound(bar.placement.y()*(bounds.height()-rect.height())));
        const int minimum=qMin(minimumLength,available);
        return MobileOverlayPlacement::nearest(rect,bounds,occupied,
            vertical?QSize(cross,minimum):QSize(minimum,cross));
    }

    void chooseWorkspaceLayout()
    {
        if(!m_editor || m_profile.isEmpty())return;
        const QSettings stored;
        QMenu menu(QObject::tr("Screen layouts"));
        auto *reset=menu.addAction(QObject::tr("Restore defaults for this screen"));
        for(const auto &id:MobileWorkspaceProfiles::saved(stored)) {
            if(id==m_profile)continue;
            const auto size=stored.value(MobileWorkspaceProfiles::group(id)+QStringLiteral("size")).toSize();
            auto *copy=menu.addAction(QObject::tr("Copy layout from %1 × %2").arg(size.width()).arg(size.height()));
            copy->setData(id);
        }
        const QPointer<MobileNativeCommandLayout> alive(this);
        auto *chosen=mobilePickAction(m_editor,menu);
        if(!alive || !chosen || !m_editor)return;
        // Closing the editor calls back into the workspace controller,
        // potentially rebuilding/destroying it. Resolve the selection
        // and copy profile identity before that synchronous callback.
        const QString selected=chosen==reset?QString():chosen->data().toString();
        const QString profile=m_profile;
        const QSize profileSize=m_profileSize;
        m_editor->closeEditor(false);
        if(!alive)return;
        QSettings settings;
        MobileWorkspaceProfiles::replace(settings,profile,profileSize,selected);
        if(alive)alive->loadWorkspace();
    }

    void editCanvasLayout()
    {
        if(m_editor || m_canvasOnly)return;
        const QPointer<MobileNativeCommandLayout> alive(this);
        auto *canvas=static_cast<QWidget*>(parent());
        cancelToolbarGestures();
        if(!alive)return;
        const auto editing=m_layoutEditing;
        if(editing)editing(true);
        if(!alive)return;
        const auto panels=m_layoutPanels;
        auto targets=panels?panels():QVector<MobileCanvasLayoutEditor::Target>();
        if(!alive)return;
        const auto addToolbar=[&](QFrame *frame,int index) {
            const bool vertical=verticalEdge(m_bars.at(index).edge);
            const auto name=QStringLiteral("_mobileToolbarColorHistory");
            const auto *history=frame->findChild<QFrame*>(name,Qt::FindDirectChildrenOnly);
            const int strip=history && history->isVisible()?historyThickness:0;
            const int minimumBreadth=32+strip;
            const int minimumLength=index==0?100:32;
            MobileCanvasLayoutEditor::Target target{frame,vertical?QSize(minimumBreadth,minimumLength):
                                           QSize(minimumLength,minimumBreadth),true,
                [this,canvas,index,strip,vertical](const QRect &rect,bool rotate) {
                    const QRect bounds=controlBounds(canvas);
                    auto &bar=m_bars[index];
                    const bool finalVertical=vertical!=rotate;
                    const int target=qBound(30,(finalVertical?rect.width():rect.height())-2-strip,72);
                    bar.icon=qBound(16,qRound(bar.icon*target/qreal(bar.target)),qMin(64,target-2));
                    bar.target=target;
                    bar.edge=finalVertical?(rect.center().x()<bounds.center().x()?Left:Right):
                                            (rect.center().y()<bounds.center().y()?Top:Bottom);
                    bar.placement=MobileCanvasLayoutEditor::relative(rect,bounds);
                    m_editedBars=true;
                }};
            auto *scroll=index==0?m_scroll:static_cast<QScrollArea*>(frame->layout()->itemAt(0)->widget());
            target.commandViewport=QRect(scroll->viewport()->mapTo(frame,QPoint()),scroll->viewport()->size()).intersected(frame->rect());
            target.commandVertical=vertical;
            target.commandSpacing=m_bars[index].spacing;
            QVector<QPointer<QToolButton>> captured;
            QVector<int> textWidths;
            for(auto *button:frame->findChildren<QToolButton*>()) {
                if(!button->isVisibleTo(frame))continue;
                const QString id=button->property("_mobileToolbarCommandId").toString();
                MobileCanvasLayoutEditor::Command command{id,
                    QRect(button->mapTo(frame,QPoint()),button->size()),button->grab()};
                if(m_bars[index].ids.contains(id)) {
                    target.commands.append(command);
                    QString label=button->text();label.remove(QLatin1Char('&'));
                    textWidths.append(0);
                } else target.fixedCommands.append(command);
                captured.append(button);
            }
            std::stable_sort(target.commands.begin(),target.commands.end(),[vertical](const auto &a,const auto &b) {
                return vertical?a.rect.top()<b.rect.top():a.rect.left()<b.rect.left();
            });
            const int spacing=m_bars[index].spacing;
            const bool extended=m_bars[index].extend;
            target.fitSize=[canvas=QPointer<QWidget>(canvas),vertical,strip,index,spacing,textWidths,extended](const QSize &requested,bool rotated) {
                if(!canvas)return requested;
                const QRect bounds=controlBounds(canvas);
                const bool finalVertical=vertical!=rotated;
                const int cross=finalVertical?requested.width():requested.height();
                const int target=qBound(30,cross-2-strip,72);
                int length=index==0?target+4:2;
                for(int hint:textWidths)length+=finalVertical?target:qMax(target,hint);
                length+=qMax(0,textWidths.size()-1)*spacing;
                const int minimum=index==0?target+4:target+2;
                const int requestedLength=finalVertical?requested.height():requested.width();
                length=extended?requestedLength:qMin(length,qMax(minimum,requestedLength));
                length=qMin(length,finalVertical?bounds.height():bounds.width());
                const int breadth=qMin(target+2+strip,finalVertical?bounds.width():bounds.height());
                return finalVertical?QSize(breadth,length):QSize(length,breadth);
            };
            // Capture chrome once without tool images; the editor can then
            // rearrange snapshots without ever invoking a drawing action.
            for(auto button:captured)if(button)button->hide();
            target.background=frame->grab();
            for(auto button:captured)if(button)button->show();
            if(target.background.isNull()) {target.commands.clear();target.fixedCommands.clear();}
            target.saveOrder=[this,index](const QStringList &order) {
                auto ids=m_bars[index].ids;
                int next=0;
                for(int i=0;i<ids.size();++i)
                    if(order.contains(ids[i]) && next<order.size())ids[i]=order[next++];
                if(next==order.size() && ids!=m_bars[index].ids) {
                    m_bars[index].ids=ids;m_editedBars=true;
                }
            };
            targets.append(target);
        };
        addToolbar(m_toolbar,0);
        for(int i=0;i<m_extra.size();++i)addToolbar(m_extra.at(i),i+1);
        m_editor=new MobileCanvasLayoutEditor(canvas,targets,[alive]() {
            if(!alive)return;
            alive->m_editor.clear();
            if(alive->m_editedBars) {
                alive->m_editedBars=false;
                alive->m_builtin=false;
                alive->m_bars.first().adaptive=false;
                alive->saveBars();
                if(!alive)return;
                alive->rebuild();
            } else alive->position();
            if(!alive)return;
            const auto editing=alive->m_layoutEditing;
            if(editing)editing(false);
            if(alive)alive->m_workspaceTimer.start();
        },[alive]() {
            if(alive)alive->chooseWorkspaceLayout();
        });
    }

    void arrangeInline(QFrame *frame,const Bar &bar,bool enabled) {
        auto *scroll=frame==m_toolbar?m_scroll:static_cast<QScrollArea*>(frame->layout()->itemAt(0)->widget());
        auto *size=frame->findChild<MobileInlineBrushSlider*>(QStringLiteral("_mobileInlineSize"));
        auto *opacity=frame->findChild<MobileInlineBrushSlider*>(QStringLiteral("_mobileInlineOpacity"));
        const bool vertical=verticalEdge(bar.edge);
        auto *row=static_cast<QBoxLayout*>(frame->layout());
        row->setDirection(vertical?QBoxLayout::TopToBottom:QBoxLayout::LeftToRight);
        const int extent=vertical?scroll->widget()->height():scroll->widget()->width();
        const QMargins margins=row->contentsMargins();
        const int length=(vertical?frame->height()-margins.top()-margins.bottom():frame->width()-margins.left()-margins.right())-2;
        const int cross=qMax(1,(vertical?frame->width()-margins.left()-margins.right():frame->height()-margins.top()-margins.bottom())-2);
        const int extra=length-extent-(frame==m_toolbar?bar.target:0);
        if(enabled && extra>=64) {
            scroll->setFixedSize(vertical?QSize(cross,extent):QSize(extent,cross));
            size->setOrientation(vertical?Qt::Vertical:Qt::Horizontal);opacity->setOrientation(vertical?Qt::Vertical:Qt::Horizontal);
            size->setFixedSize(vertical?QSize(cross,extra/2):QSize(extra/2,cross));
            opacity->setFixedSize(vertical?QSize(cross,extra-extra/2):QSize(extra-extra/2,cross));
            size->show();opacity->show();
        } else {
            size->hide();opacity->hide();scroll->setMinimumSize(0,0);scroll->setMaximumSize(QWIDGETSIZE_MAX,QWIDGETSIZE_MAX);
        }
        row->activate();
    }
    void position()
    {
        if(m_editor)return;
        auto *canvas=static_cast<QWidget*>(parent());
        const QRect bounds=controlBounds(canvas);
        if(!bounds.isValid())return;
        QRect usable=bounds;
        if(m_builtin && adaptiveTarget(bounds)!=m_bars.first().target) {
            rebuild();
            return;
        }
        const auto &main=m_bars.first();
        const auto *row=m_toolbar->layout();
        const bool mainVertical=verticalEdge(main.edge);
        const auto *home=row->itemAt(0)->widget();
        const auto *settings=m_toolbar->findChild<QToolButton*>(QStringLiteral("_mobileNativeMoreButton"));
        const int pinned=(home->isHidden()?0:(mainVertical?home->height():home->width()))+(mainVertical?settings->height():settings->width());
        const auto *commands=m_scroll->widget();
        const int stripLength=commands?(mainVertical?commands->height():commands->width()):0;
        const bool historyAvailable=m_historyEnabled && !m_canvasOnly && !m_recentColors.isEmpty();
        const bool history=historyAvailable && main.colorHistory;
        if(main.placement.isValid()) {
            if(m_bars.first().extend) {
                auto geometry=MobileCanvasLayoutEditor::absolute(main.placement,bounds);
                if(mainVertical){geometry.setWidth(main.target+2+(history?historyThickness:0));geometry.setBottom(bounds.bottom());}
                else {geometry.setHeight(main.target+2+(history?historyThickness:0));geometry.setRight(bounds.right());}
                m_toolbar->setGeometry(geometry);
            } else m_toolbar->setGeometry(editedBarGeometry(m_toolbar,main,bounds,history,{}));
        } else {
            const int available=mainVertical?bounds.height():bounds.width();
            const int breadth=main.target+2+(history?historyThickness:0);
            const int length=(main.extend || main.fillWidth)?available:qMin(pinned+stripLength+4,available);
            const int offset=(available-length)*main.alignment/2;
            const int x=mainVertical?(main.edge==Left?bounds.left():bounds.right()-breadth+1):
                                     bounds.left()+offset;
            const int y=mainVertical?bounds.top()+offset:
                        (main.edge==Top?bounds.top():bounds.bottom()-breadth+1);
            m_toolbar->setGeometry(x,y,mainVertical?breadth:length,mainVertical?length:breadth);
        }
        const auto cutouts=cameraCutouts(canvas);
        if(!cutouts.isEmpty()) {
            const auto geometry=MobileOverlayPlacement::nearest(m_toolbar->geometry(),bounds,cutouts,
                                                               m_toolbar->size());
            if(geometry.isValid())m_toolbar->setGeometry(geometry);
        }
        placeHistory(m_toolbar,main.edge,0,history);
        m_toolbar->setProperty("mobileToolbarExtended",main.extend || main.fillWidth);
        arrangeInline(m_toolbar,main,m_bars.first().extend);
        QList<QRect> occupied=cutouts;
        if(!m_canvasOnly) {
            occupied.append(m_toolbar->geometry());
            reserveEdge(usable,m_toolbar->geometry(),main.edge,main.fillWidth);
        }
        const int minimumWidth=qMax(140,usable.width()*2/3);
        const int minimumHeight=qMax(190,usable.height()*2/3);
        // Horizontal bars reserve their rows before the side rails are placed.
        for(const auto edge:{Top,Bottom,Left,Right}) {
            const bool vertical=edge==Left || edge==Right;
            for(int i=0;i<m_extra.size();++i) {
                const auto &spec=m_bars.at(i+1);
                if(spec.edge!=edge)continue;
                auto *frame=m_extra.at(i);
                const bool extended=spec.extend;
                frame->setProperty("mobileToolbarExtended",spec.extend || spec.fillWidth);
                if(spec.placement.isValid()) {
                    bool showHistory=historyAvailable && spec.colorHistory;
                    QRect geometry;
                    if(!m_canvasOnly) {
                        if(extended) {
                            geometry=MobileCanvasLayoutEditor::absolute(spec.placement,bounds);
                            const int cross=spec.target+2+(showHistory?historyThickness:0);
                            if(vertical){geometry.setWidth(cross);geometry.setBottom(bounds.bottom());}
                            else {geometry.setHeight(cross);geometry.setRight(bounds.right());}
                            geometry=MobileOverlayPlacement::nearest(geometry,bounds,occupied,
                                vertical?QSize(cross,spec.target+2):QSize(spec.target+2,cross));
                        } else geometry=editedBarGeometry(frame,spec,bounds,showHistory,occupied);
                        if(!geometry.isValid() && showHistory) {
                            showHistory=false;
                            geometry=editedBarGeometry(frame,spec,bounds,false,occupied);
                        }
                    }
                    frame->setVisible(geometry.isValid());
                    if(geometry.isValid()) {
                        frame->setGeometry(geometry);
                        placeHistory(frame,edge,0,showHistory);
                        arrangeInline(frame,spec,extended);
                        frame->raise();
                        occupied.append(geometry);
                        reserveEdge(usable,geometry,edge,spec.fillWidth);
                    }
                    continue;
                }
                auto *scroll=static_cast<QScrollArea*>(frame->layout()->itemAt(0)->widget());
                const int extent=vertical?scroll->widget()->height():scroll->widget()->width();
                const int available=vertical?usable.height():usable.width();
                const int toolbarBreadth=spec.target+2;
                const int remaining=vertical?usable.width()-minimumWidth:usable.height()-minimumHeight;
                const bool showHistory=historyAvailable && spec.colorHistory &&
                    remaining>=toolbarBreadth+historyThickness+2;
                const int breadth=toolbarBreadth+(showHistory?historyThickness:0);
                const bool fits=!m_canvasOnly && extent>0 && available>=toolbarBreadth && remaining>=breadth+2;
                frame->setVisible(fits);
                if(!fits)continue;

                const int length=(extended || spec.fillWidth)?available:qMin(available,extent+2);
                const int offset=(available-length)*spec.alignment/2;
                const int x=vertical?(edge==Left?usable.left():usable.right()-breadth+1):
                                     usable.left()+offset;
                const int y=vertical?usable.top()+offset:
                    (edge==Top?usable.top():usable.bottom()-breadth+1);
                const QRect geometry=MobileOverlayPlacement::nearest(
                    QRect(x,y,vertical?breadth:length,vertical?length:breadth),usable,occupied,
                    vertical?QSize(breadth,toolbarBreadth):QSize(toolbarBreadth,breadth));
                frame->setVisible(geometry.isValid());
                if(!geometry.isValid())continue;
                frame->setGeometry(geometry);
                occupied.append(geometry);
                placeHistory(frame,edge,0,showHistory);
                arrangeInline(frame,spec,extended);
                frame->raise();
                reserveEdge(usable,geometry,edge,spec.fillWidth);
            }
        }
        m_toolbar->raise();
        if(m_restore)m_restore->raise();
        if(canvas->property(overlayBoundsProperty()).toRect()!=usable)
            canvas->setProperty(overlayBoundsProperty(),usable);
        if(onToolbarPositioned)onToolbarPositioned();
        // Geometry refreshes must not lift toolbars over an open menu.
        for(auto *child:canvas->children())if(auto *panel=dynamic_cast<MobileTransientPanel*>(child))
            if(panel->isVisible())panel->raise();
    }

    void createInline(QFrame *frame,QBoxLayout *row,Edge edge)
    {
        for(const auto &role:{QStringLiteral("size"),QStringLiteral("opacity")}) {
            auto *slider=new MobileInlineBrushSlider(role,verticalEdge(edge)?Qt::Vertical:Qt::Horizontal,frame);
            slider->setRange(role==QStringLiteral("size")?.01:0,role==QStringLiteral("size")?m_inlineMaximum:1);
            slider->setValue(role==QStringLiteral("size")?m_inlineSize:m_inlineOpacity);
            slider->beforeAdjustment=[this]() {const auto refresh=beforeInlineAdjustment;if(refresh)refresh();};
            slider->onValueChanged=[this,role](qreal value,bool final) {const auto changed=onInlineParameter;if(changed)changed(role,value,final);};
            slider->hide();row->addWidget(slider);
        }
    }

    void populate(QScrollArea *scroll,const Bar &bar,bool vertical)
    {
        MobileTouchScroll::restrictAxis(scroll,vertical?Qt::Vertical:Qt::Horizontal);
        auto *strip=new QWidget;
        strip->setAttribute(Qt::WA_TranslucentBackground);
        auto *row=new QBoxLayout(vertical?QBoxLayout::TopToBottom:QBoxLayout::LeftToRight,strip);
        row->setContentsMargins(0,0,0,0);
        row->setSpacing(bar.spacing);
        const auto shortcut=m_commands.value(QStringLiteral("shortcut"));
        QToolButton *shortcutButton=nullptr;
        for(const auto &id:bar.ids) {
            auto action=m_commands.value(id);
            if(!action)continue;
            auto *button=makeButton(strip,action,id,bar.target,bar.icon,vertical,true);
            if(action==shortcut)shortcutButton=button;
            row->addWidget(button);
        }
        const auto updateSize=[this,scroll,strip,row,vertical,bar,shortcutButton]() {
            if(scroll->widget()!=strip)return;
            if(shortcutButton && shortcutButton->defaultAction()) {
                auto *action=shortcutButton->defaultAction();
                const auto *target=action->data().value<QObject*>();
                bool duplicate=false;
                if(target) {
                    for(int i=0;i<row->count();++i) {
                        auto *button=static_cast<QToolButton*>(row->itemAt(i)->widget());
                        auto *candidate=button->defaultAction();
                        if(button!=shortcutButton && candidate==target && candidate->isVisible()) {
                            duplicate=true;
                            break;
                        }
                    }
                }
                shortcutButton->setVisible(action->isVisible() && !duplicate);
            }
            int length=0,count=0;
            for(int i=0;i<row->count();++i) {
                const auto *button=row->itemAt(i)->widget();
                if(!button || button->isHidden())continue;
                length+=vertical?button->height():button->width();
                ++count;
            }
            length+=qMax(0,count-1)*bar.spacing;
            const QSize size=vertical?QSize(bar.target,length):QSize(length,bar.target);
            if(strip->size()!=size)strip->setFixedSize(size);
            if(scroll==m_scroll)scroll->setVisible(count>0);
        };
        for(int i=0;i<row->count();++i) {
            auto *button=static_cast<QToolButton*>(row->itemAt(i)->widget());
            QObject::connect(button->defaultAction(),&QAction::changed,button,[this,updateSize]() {
                updateSize();
                requestPosition();
            });
        }
        scroll->setWidget(strip);
        strip->setAutoFillBackground(false);
        updateSize();
    }

    void requestPosition()
    {
        if(m_positionPending)return;
        m_positionPending=true;
        QTimer::singleShot(0,this,[this]() {
            m_positionPending=false;
            position();
        });
    }

    int adaptiveTarget(const QRect &bounds) const
    {
        const int length=verticalEdge(m_bars.first().edge)?bounds.height():bounds.width();
        return MobileWorkspaceProfiles::toolbarTarget(length-2,m_defaults.size()+1);
    }

    void rebuild()
    {
        m_toolbar->setProperty("mobileCommandToolbar",true);
        m_toolbar->setAttribute(Qt::WA_StyledBackground,true);
        m_toolbar->setStyleSheet(toolbarStyle(m_bars.first()));
        auto &main=m_bars.first();
        if(m_builtin) {
            main.target=adaptiveTarget(controlBounds(static_cast<QWidget*>(parent())));
            main.icon=qBound(16,main.target-4,40);
            main.spacing=0;
        }
        const bool vertical=verticalEdge(main.edge);
        auto *mainRow=static_cast<QBoxLayout*>(m_toolbar->layout());
        delete m_toolbar->findChild<QFrame*>(QStringLiteral("_mobileToolbarColorHistory"),
                                            Qt::FindDirectChildrenOnly);
        mainRow->setSpacing(0);
        mainRow->setDirection(vertical?QBoxLayout::TopToBottom:QBoxLayout::LeftToRight);
        auto *home=static_cast<MobileToolbarGestureButton*>(mainRow->itemAt(0)->widget());
        auto *settings=static_cast<MobileToolbarGestureButton*>(m_toolbar->findChild<QToolButton*>(QStringLiteral("_mobileNativeMoreButton")));
        auto *homeEffect=new QGraphicsOpacityEffect(home);
        homeEffect->setOpacity(main.homeOpacity/100.0);
        home->setGraphicsEffect(homeEffect);
        home->hide();
        for(const auto &name:{QStringLiteral("_mobileInlineSize"),QStringLiteral("_mobileInlineOpacity")})
            if(auto *old=m_toolbar->findChild<MobileInlineBrushSlider*>(name)){mainRow->removeWidget(old);delete old;}
        mainRow->setSizeConstraint(QLayout::SetNoConstraint);
        mainRow->removeWidget(settings);
        mainRow->removeWidget(m_scroll);
        mainRow->addWidget(main.settingsBeforeCommands?static_cast<QWidget*>(settings):m_scroll);
        mainRow->addWidget(main.settingsBeforeCommands?static_cast<QWidget*>(m_scroll):settings);
        for(auto *button:{home,settings}) {
            button->setFixedSize(main.target,main.target);
            button->setVertical(vertical);
            button->setIconSize(QSize(main.icon,main.icon));
        }
        m_scroll->setMinimumSize(vertical?main.target:0,vertical?0:main.target);
        populate(m_scroll,main,vertical);
        createInline(m_toolbar,mainRow,main.edge);
        qDeleteAll(m_extra);
        m_extra.clear();
        qDeleteAll(m_toolbarFallbacks);
        m_toolbarFallbacks.clear();
        auto *canvas=static_cast<QWidget*>(parent());
        for(int i=1;i<m_bars.size();++i) {
            const auto &bar=m_bars.at(i);
            auto *frame=new QFrame(canvas);
            frame->setObjectName(QStringLiteral("_mobileCustomToolbar"));
            frame->setAccessibleName(bar.name);
            frame->setProperty("mobileCommandToolbar",true);
            frame->setAttribute(Qt::WA_StyledBackground,true);
            frame->setStyleSheet(toolbarStyle(bar));
            auto *row=new QBoxLayout(verticalEdge(bar.edge)?QBoxLayout::TopToBottom:QBoxLayout::LeftToRight,frame);
            row->setSpacing(0);row->setSizeConstraint(QLayout::SetNoConstraint);
            row->setContentsMargins(0,0,0,0);
            auto *scroll=new QScrollArea(frame);
            scroll->setObjectName(QStringLiteral("_mobileCustomToolbarScroll"));
            scroll->setFrameShape(QFrame::NoFrame);
            scroll->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Ignored);
            scroll->setStyleSheet(QStringLiteral(
                "QScrollArea#_mobileCustomToolbarScroll{background:transparent;border:0;}"));
            scroll->viewport()->setAutoFillBackground(false);
            MobileTouchScroll::configure(scroll);
            row->addWidget(scroll);
            populate(scroll,bar,bar.edge==Left || bar.edge==Right);
            createInline(frame,row,bar.edge);
            m_extra.append(frame);

            auto *fallback=m_toolbarsMenu->addMenu(bar.name);
            m_toolbarFallbacks.append(fallback);
            for(const auto &id:bar.ids)
                if(auto action=m_commands.value(id))fallback->addAction(action);
            fallback->menuAction()->setEnabled(!fallback->isEmpty());
        }
        if(m_toolbarsMenu) {
            for(auto *action:m_toolbarsMenu->actions()) {
                if(action->objectName()!=QStringLiteral("mobileSettingsPresets"))continue;
                m_toolbarsMenu->removeAction(action);
                m_toolbarsMenu->addAction(action);
                break;
            }
        }
        position();
    }

    QString chooseCommand(QWidget *parent,const QStringList &existing)
    {
        // A nested command picker must not be a stack-owned QObject
        // child of a modal toolbar editor that can be rejected on
        // Android window teardown.
        QDialog dialog;
        if(parent) {
            QObject::connect(parent,&QObject::destroyed,&dialog,&QDialog::reject);
            if(auto *ownerDialog=qobject_cast<QDialog*>(parent))
                QObject::connect(ownerDialog,&QDialog::rejected,&dialog,&QDialog::reject);
        }
        dialog.setWindowTitle(QObject::tr("Add command"));
        MobileTouchScroll::styleMenuDialog(dialog,QSize(510,650));
        auto *layout=new QVBoxLayout(&dialog);
        auto *tabs=new QHBoxLayout;
        auto *commonButton=new QPushButton(QObject::tr("Common Tools"),&dialog);
        auto *allButton=new QPushButton(QObject::tr("All Tools"),&dialog);
        commonButton->setObjectName(QStringLiteral("mobileCommonTools"));
        allButton->setObjectName(QStringLiteral("mobileAllTools"));
        for(auto *button:{commonButton,allButton}){button->setCheckable(true);tabs->addWidget(button);}
        commonButton->setChecked(true);
        layout->addLayout(tabs);
        auto *search=new QLineEdit(&dialog);
        search->setPlaceholderText(QObject::tr("Search commands"));
        search->setClearButtonEnabled(true);
        search->setMinimumHeight(42);
        layout->addWidget(MobileSearchControl::header(search->parentWidget(),search,QObject::tr("Commands")));
        layout->addWidget(search);
        auto *list=new QListWidget(&dialog);
        list->setStyleSheet(QStringLiteral("QListWidget::item{min-height:42px;padding:4px;}"));
        MobileTouchScroll::configureList(list);
        layout->addWidget(list,1);
        static const QSet<QString> commonNative={
            QStringLiteral("KritaSelected/KisToolColorSampler"),
            QStringLiteral("KritaFill/KisToolFill"),
            QStringLiteral("KritaFill/KisToolGradient"),
            QStringLiteral("KisToolSelectOutline"),
            QStringLiteral("KisToolSelectRectangular"),
            QStringLiteral("KisToolSelectContiguous"),
            QStringLiteral("KritaTransform/KisToolMove"),
            QStringLiteral("KisToolTransform"),
            QStringLiteral("KisToolCrop"),
            QStringLiteral("mirror_canvas"),
            QStringLiteral("deselect")
        };
        for(auto command=m_commands.cbegin();command!=m_commands.cend();++command) {
            if(!command.value() || existing.contains(command.key()) ||
               command.value()->property("mobileExcludeToolbarPicker").toBool())continue;
            QString name=command.value()->text();
            name.remove(QLatin1Char('&'));
            if(name.isEmpty())continue;
            auto *item=new QListWidgetItem(command.value()->icon(),name,list);
            const QString &id=command.key();
            item->setData(Qt::UserRole,id);
            // Studio commands use unprefixed IDs, so new custom commands
            // automatically appear in Common Tools.
            item->setData(Qt::UserRole+1,!id.startsWith(QStringLiteral("krita/")) ||
                                        commonNative.contains(id.mid(6)));
        }
        list->sortItems();
        const auto filter=[commonButton,search,list]() {
            const QString term=search->text().trimmed();
            const bool common=commonButton->isChecked();
            for(int i=0;i<list->count();++i) {
                auto *item=list->item(i);
                const bool matches=item->text().contains(term,Qt::CaseInsensitive) ||
                    item->data(Qt::UserRole).toString().contains(term,Qt::CaseInsensitive);
                item->setHidden(!matches || (common && !item->data(Qt::UserRole+1).toBool()));
            }
            list->scrollToTop();
        };
        QObject::connect(commonButton,&QPushButton::clicked,&dialog,[=]() {
            commonButton->setChecked(true);allButton->setChecked(false);filter();
        });
        QObject::connect(allButton,&QPushButton::clicked,&dialog,[=]() {
            commonButton->setChecked(false);allButton->setChecked(true);filter();
        });
        QObject::connect(search,&QLineEdit::textChanged,&dialog,filter);
        filter();
        QString selected;
        QObject::connect(list,&QListWidget::itemClicked,&dialog,[&](QListWidgetItem *item) {
            selected=item->data(Qt::UserRole).toString();
            dialog.accept();
        });
        auto *cancel=new QDialogButtonBox(QDialogButtonBox::Cancel,&dialog);
        layout->addWidget(cancel);
        QObject::connect(cancel,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
        cancel->button(QDialogButtonBox::Cancel)->setFocus(Qt::OtherFocusReason);
        return MobileMenuPage::exec(dialog,MobileMenuPage::nested(),QSize(320,500))==QDialog::Accepted?selected:QString();
    }

    void editToolbar()
    {
        if(m_editing || !m_toolbar)return;
        const QPointer<MobileNativeCommandLayout> alive(this);
        const QPointer<QWidget> owner(m_toolbar->window());
        if(!owner)return;
        const auto navigation=MobileMenuPage::take();
        m_editing=true;
        const auto editing=qScopeGuard([alive]() {
            if(alive)alive->m_editing=false;
        });
        // Do not parent a stack QDialog to the Android window. The
        // window may die during exec(), before this stack frame exits.
        QDialog dialog;
        QObject::connect(owner.data(),&QObject::destroyed,
                         &dialog,&QDialog::reject);
        dialog.setWindowTitle(QObject::tr("Customize toolbar commands"));
        MobileTouchScroll::styleMenuDialog(dialog,QSize(520,660));
        auto *layout=new QVBoxLayout(&dialog);
        auto *selector=new MobileTouchComboBox(&dialog);
        selector->setAnchoredPopup(true);
        selector->setMinimumHeight(44);
        layout->addWidget(selector);
        auto *list=new QListWidget(&dialog);
        list->setStyleSheet(QStringLiteral("QListWidget::item{min-height:42px;padding:4px;}"));
        MobileTouchScroll::configureList(list);list->setMinimumHeight(120);
        layout->addWidget(list,1);
        auto bars=m_bars;
        for(auto &bar:bars)bar.adaptive=false;
        int current=0;
        const auto ids=[&]() -> QStringList& {return bars[current].ids;};
        const auto refresh=[&](int index) {
            list->clear();
            for(const auto &id:ids()) {
                if(auto action=m_commands.value(id)) {
                    QString text=action->text();
                    text.remove(QLatin1Char('&'));
                    new QListWidgetItem(action->icon(),text,list);
                } else {
                    new QListWidgetItem(id,list);
                }
            }
            list->setCurrentRow(qBound(-1,index,list->count()-1));
        };
        auto *barRow=new QHBoxLayout;
        layout->insertLayout(1,barRow);
        // Toolbar name, spacing and transparency belong to the toolbar
        // editor, not a second modal Appearance dialog. They stay
        // collapsed unless explicitly requested, saving Fold screen
        // space while preserving every previously saved preference.
        auto *properties=new QWidget(&dialog);
        auto *propertyForm=new QFormLayout(properties);
        propertyForm->setContentsMargins(2,2,2,2);
        auto *barName=new QLineEdit(properties);
        auto *barSpacing=new QSpinBox(properties);
        barSpacing->setRange(0,12);
        barSpacing->setMinimumHeight(44);
        auto *barOpacity=new MobileTouchSlider(properties);
        barOpacity->setRange(0,100);
        barOpacity->setAccessibleName(QObject::tr("Toolbar opacity"));
        auto *opacityValue=new QLabel(properties);
        auto *opacityRow=new QHBoxLayout;
        opacityRow->addWidget(barOpacity,1);
        opacityRow->addWidget(opacityValue);
        const auto showOpacity=[opacityValue](int value) {
            opacityValue->setText(QObject::tr("%1%").arg(value));
        };
        propertyForm->addRow(QObject::tr("Toolbar name"),barName);
        propertyForm->addRow(QObject::tr("Button spacing"),barSpacing);
        propertyForm->addRow(QObject::tr("Toolbar opacity"),opacityRow);
        auto *barExtend=new MobileMenuCheckBox(QObject::tr("Extend to screen edge with Size / Opacity"),properties);
        barExtend->setObjectName(QStringLiteral("mobileToolbarExtend"));propertyForm->addRow(barExtend);
        QObject::connect(barExtend,&QCheckBox::toggled,&dialog,[&](bool enabled){bars[current].extend=enabled;});
        auto *barHistory=new MobileMenuCheckBox(QObject::tr("Show color history on this toolbar"),&dialog);
        layout->insertWidget(2,barHistory);
        barHistory->setVisible(bool(m_selectColor));
        layout->insertWidget(2,properties);
        properties->hide();
        const auto updateProperties=[&]() {
            if(current<0 || current>=bars.size())return;
            QSignalBlocker nameBlock(barName);
            QSignalBlocker spacingBlock(barSpacing);
            QSignalBlocker opacityBlock(barOpacity);
            QSignalBlocker historyBlock(barHistory);QSignalBlocker extendBlock(barExtend);barExtend->setChecked(bars.at(current).extend);
            barName->setText(bars.at(current).name);
            barName->setEnabled(current>0);
            barSpacing->setValue(bars.at(current).spacing);
            barOpacity->setValue(bars.at(current).opacity);
            barHistory->setChecked(bars.at(current).colorHistory);
            showOpacity(barOpacity->value());
        };
        QObject::connect(barName,&QLineEdit::textEdited,&dialog,
            [&](const QString &text) {
                if(current<=0 || current>=bars.size())return;
                const QString value=text.trimmed();
                // Keep changes on the *currently selected* toolbar,
                // even when a finger switches the selector before its
                // text editor emits editingFinished.
                if(value.isEmpty())return;
                bars[current].name=value;
                QSignalBlocker block(selector);
                selector->setItemText(current,value);
            });
        QObject::connect(barHistory,&QCheckBox::toggled,&dialog,[&](bool enabled) {
            if(current>=0 && current<bars.size())bars[current].colorHistory=enabled;
        });
        QObject::connect(barSpacing,QOverload<int>::of(&QSpinBox::valueChanged),
            &dialog,[&](int value) {
                if(current>=0 && current<bars.size())bars[current].spacing=value;
            });
        QObject::connect(barOpacity,&QSlider::valueChanged,
            &dialog,[&](int value) {
                if(current>=0 && current<bars.size())bars[current].opacity=value;
                showOpacity(value);
            });
        auto *commandRow=new QHBoxLayout;
        layout->addLayout(commandRow);
        const auto addButton=[&](QHBoxLayout *row,const QString &label,auto callback) {
            auto *button=new QPushButton(label,&dialog);
            button->setMinimumHeight(44);
            row->addWidget(button);
            QObject::connect(button,&QPushButton::clicked,&dialog,callback);
            return button;
        };
        QPushButton *deleteBar=nullptr;
        const auto refillBars=[&]() {
            QSignalBlocker block(selector);
            selector->clear();
            for(const auto &bar:bars)selector->addItem(bar.name);
            selector->setCurrentIndex(current);
            deleteBar->setEnabled(current>0);
            refresh(0);
            updateProperties();
        };
        addButton(barRow,QObject::tr("New"),[&]() {
            Bar bar;
            bar.name=QObject::tr("Toolbar %1").arg(bars.size()+1);
            bar.edge=Right;
            bars.append(bar);
            current=bars.size()-1;
            refillBars();
        });
        auto *propertiesButton=addButton(barRow,QObject::tr("Details"),[&]() {
            properties->setVisible(!properties->isVisible());
            if(properties->isVisible())updateProperties();
        });
        propertiesButton->setCheckable(true);
        propertiesButton->setToolTip(QObject::tr(
            "Toolbar name, spacing and background opacity"));
        deleteBar=addButton(barRow,QObject::tr("Delete"),[&]() {
            if(current==0)return;
            bars.removeAt(current);
            current=qMin(current,bars.size()-1);
            refillBars();
        });
        QObject::connect(selector,QOverload<int>::of(&QComboBox::currentIndexChanged),
                         &dialog,[&](int index) {
            if(index<0)return;
            current=index;
            deleteBar->setEnabled(current>0);
            refresh(0);
            updateProperties();
        });

        addButton(commandRow,QObject::tr("Add"),[&]() {
            const QString id=chooseCommand(&dialog,ids());
            if(id.isEmpty())return;
            ids().append(id);
            refresh(ids().size()-1);
        });
        auto *remove=addButton(commandRow,QObject::tr("Remove"),[&]() {
            const int i=list->currentRow();
            if(i<0)return;
            ids().removeAt(i);
            refresh(i);
        });
        const auto move=[&](int step) {
            const int i=list->currentRow(),target=i+step;
            if(i<0 || target<0 || target>=ids().size())return;
            ids().move(i,target);
            refresh(target);
        };
        auto *up=addButton(commandRow,QObject::tr("Up"),[&]() {move(-1);});
        auto *down=addButton(commandRow,QObject::tr("Down"),[&]() {move(1);});
        const auto sync=[&](int i) {
            remove->setEnabled(i>=0);
            up->setEnabled(i>0);
            down->setEnabled(i>=0 && i+1<ids().size());
        };
        QObject::connect(list,&QListWidget::currentRowChanged,&dialog,sync);
        auto *buttons=new QDialogButtonBox(QDialogButtonBox::Save|QDialogButtonBox::Cancel,&dialog);
        auto *resetRow=new QHBoxLayout;
        layout->addLayout(resetRow);
        addButton(resetRow,QObject::tr("Restore default toolbars"),[&]() {
            bars={defaultBar()};
            bars.first().adaptive=true;
            current=0;
            refillBars();
        });
        QObject::connect(buttons,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);
        QObject::connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
        layout->addWidget(buttons);
        refillBars();
        sync(list->currentRow());
        if(MobileMenuPage::exec(dialog,navigation,QSize(320,560))!=QDialog::Accepted || !alive || !owner)return;
        // Android may accept a dialog without moving focus out of the
        // currently edited QLineEdit. Commit its current text explicitly.
        if(current>0 && current<bars.size() &&
           !barName->text().trimmed().isEmpty())
            bars[current].name=barName->text().trimmed();
        m_bars=bars;
        m_builtin=bars.size()==1 && bars.first().adaptive &&
            bars.first().ids==m_defaults && !bars.first().placement.isValid();
        m_bars.first().adaptive=m_builtin;
        if(m_builtin) {
            QSettings().remove(settingsKey());
            QSettings().remove(MobileWorkspaceProfiles::group(m_profile)+QStringLiteral("primaryToolbarCommands"));
        } else saveBars();
        rebuild();
        m_workspaceTimer.start();
    }

    qreal m_inlineSize=25,m_inlineOpacity=1,m_inlineMaximum=1000;
    Commands m_commands;
    MobileToolbarGestureButton::InlineAdjustment m_adjust;
    MobileToolbarGestureButton::ColorSample m_sample,m_eyedropperSample;
    QPointer<QAction> m_homeAction;
    std::function<MobileToolbarGestureButton::Hold(const QString &)> m_holdFor;
    std::function<void(const QColor &)> m_selectColor;
    QStringList m_recentColors;
    bool m_historyEnabled=false;
    QStringList m_defaults;
    QVector<Bar> m_bars;
    QVector<QFrame*> m_extra;
    QMenu *m_toolbarsMenu=nullptr;
    QVector<QMenu*> m_toolbarFallbacks;
    QFrame *m_toolbar=nullptr;
    QScrollArea *m_scroll=nullptr;
    QToolButton *m_restore=nullptr;
    QPointer<MobileCanvasLayoutEditor> m_editor;
    std::function<QVector<MobileCanvasLayoutEditor::Target>()> m_layoutPanels;
    std::function<void(bool)> m_layoutEditing;
    QTimer m_workspaceTimer;
    QString m_profile;
    QSize m_profileSize;
    bool m_portrait=false,m_builtin=true;
    std::function<void(const QString &,bool)> m_applyWorkspace;
    bool m_canvasOnly=false,m_editing=false,m_positionPending=false,m_editedBars=false;
};
#endif
