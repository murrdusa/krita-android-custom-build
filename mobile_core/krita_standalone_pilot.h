/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Production Android drawing session. Uses Krita's real engine and
 * native document services; the desktop launch-mode selector is gone.
 */
#pragma once
#ifdef Q_OS_ANDROID
#include <QAction>
#include <QApplication>
#include <QDebug>
#include <QDialog>
#include <QDialogButtonBox>
#include <QMap>
#include <QIcon>
#include <QLabel>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPixmap>
#include <QPointer>
#include <QSharedPointer>
#include <QSettings>
#include <functional>
#include <initializer_list>
#include <QTimer>
#include <QToolBar>
#include <QVBoxLayout>
#include <QWidget>

#include "document_service.h"
#include "document_home.h"
#include "android_document_intents.h"
#include "deferred_view_command.h"
#include "document_workflow.h"
#include "krita_engine_session.h"
#include "krita_native_workspace.h"
#include "native_command_layout.h"
#include "kis_config.h"
#include <filter/kis_filter.h>
#include <filter/kis_filter_registry.h>

class MobileKritaStandalonePilot final
{
public:
    static bool launch(MobileLightweightCanvasHost *window,
                       std::function<void(bool)> firstCanvasReady={})
    {
        if(!window || !window->isWindow() || !window->isVisible() ||
           window->nativeViewPort())return false;

        QSettings gestureSettings;
        MobileVolumeBindings::installDefaults(gestureSettings);
        if(!gestureSettings.value(QStringLiteral("MobileStudio/menuDefaultsV2"),false).toBool()){
            gestureSettings.setValue(QStringLiteral("TabletUi/quickPinch"),true);
            gestureSettings.setValue(QStringLiteral("MobileStudio/keepLayersOpen"),false);
            gestureSettings.setValue(QStringLiteral("MobileStudio/keepColorOpen"),false);
            gestureSettings.setValue(QStringLiteral("MobileStudio/menuDefaultsV2"),true);
        }
        if(!gestureSettings.value(QStringLiteral("MobileStudio/pinchZoomDefaultV1"),false).toBool()) {
            const QString pinch=QStringLiteral("MobileStudio/touchGestures/")+QString::number(KisShortcutConfiguration::TwoFingerDrag);
            if(!gestureSettings.contains(pinch))gestureSettings.setValue(pinch,QStringList{QStringLiteral("Zoom and Rotate Canvas"),QStringLiteral("0")});
            gestureSettings.setValue(QStringLiteral("MobileStudio/pinchZoomDefaultV1"),true);
        }
        const QString cursorMigration=QStringLiteral("MobileStudio/hiddenBrushCursor");
        if(!gestureSettings.value(cursorMigration,false).toBool()) {
            KisConfig config(false);
            config.setNewOutlineStyle(OUTLINE_NONE);
            config.setEraserOutlineStyle(OUTLINE_NONE);
            config.setNewCursorStyle(CURSOR_STYLE_NO_CURSOR);
            config.setEraserCursorStyle(CURSOR_STYLE_NO_CURSOR);
            gestureSettings.setValue(cursorMigration,true);
        }
        const QString tapKey=QStringLiteral("TabletUi/doubleTapMs");
        const QString migration=QStringLiteral("TabletUi/doubleTapDefaultV4");
        if(!gestureSettings.value(migration,false).toBool()) {
            if(gestureSettings.value(tapKey).toInt()==150)
                gestureSettings.remove(tapKey);
            gestureSettings.setValue(migration,true);
        }

        // Persist the last startup phase and emit logcat checkpoints.
        auto stage=[](const char *name,bool pending=true) {
            QSettings settings;
            settings.setValue(
                QStringLiteral("MobileStudio/standaloneLastPhase"),
                QString::fromLatin1(name));
            settings.setValue(
                QStringLiteral("MobileStudio/standaloneLaunchPending"),pending);
            settings.sync();
            qWarning() << "Standalone engine checkpoint:" << name;
        };
        stage("Creating independent Krita engine session");
        // Engine bootstrap can enter Qt/Krita callbacks which may close
        // and destroy this host before attach() reports failure. Never
        // delete the original raw pointer after such teardown.
        const QPointer<MobileLightweightCanvasHost> bootWindow(window);
        MobileKritaEngineSession *engineSession=
            MobileKritaEngineSession::attach(window);
        if(!bootWindow)return false;
        if(!engineSession) {
            delete bootWindow.data();
            return false;
        }
        // Suppressing desktop status chrome can emit synchronous Qt
        // visibility notifications. Keep the attached engine session
        // and its host guarded before creating mobile controls.
        const QPointer<MobileKritaEngineSession> guardedSession(engineSession);
        if(!bootWindow || !guardedSession)return false;
        const bool statusHidden=bootWindow->suppressNativeStatusChrome();
        if(!bootWindow || !guardedSession)return false;
        if(!statusHidden)
            qWarning() << "Independent status footer was not found";
        stage("Native Krita services connected");
        if(!bootWindow || !guardedSession)return false;
        const MobileHostServices services=guardedSession->services();
        auto documents=QSharedPointer<MobileDocumentService>::create(
            services.documents,services.views);
        if(!bootWindow || !guardedSession)return false;
        QPointer<MobileLightweightCanvasHost> alive=bootWindow;
        const QPointer<KisViewManager> manager=guardedSession->viewManager();
        if(!alive || !guardedSession || !manager)return false;
        const MobileEngineBridge nativeBridge(services,manager.data());
        // Native controls now use the independent manager and host ports,
        // not the old desktop MDI window or its docker instances.
        auto *workspace=new MobileKritaNativeWorkspace(
            alive.data(),services,manager.data());
        if(!alive || !guardedSession || !manager)return false;

        // Reuse every real QAction callback from the validated engine,
        // but present the controls in short native rows, not one
        // overflowing desktop-style toolbar.
        auto makeAction=[window](const char *label) {
            return new QAction(QObject::tr(label),window);
        };
        auto *newAction=makeAction("New");
        auto *openAction=makeAction("Open");
        auto *homeAction=makeAction("Home");
        auto *undoAction=makeAction("Undo");
        auto *redoAction=makeAction("Redo");
        auto *saveAction=makeAction("Save");
        auto *saveAsAction=makeAction("Save As");
        auto *exportAction=makeAction("Export Copy…");
        auto *versionsAction=makeAction("Saved versions…");
        auto *closeAction=makeAction("Close view");
        auto *previousCanvasAction=makeAction("Previous Canvas");
        auto *nextCanvasAction=makeAction("Next Canvas");
        auto *brushesAction=makeAction("Paint");
        auto *eraserAction=makeAction("Erase");
        auto *blendBrushAction=makeAction("Blend");
        auto *layersAction=makeAction("Layers");
        auto *colorAction=makeAction("Color");
        auto *colorWheelAction=makeAction("Floating color wheel");
        auto *lightingSphereAction=makeAction("Floating lighting sphere");
        auto *eyedropperAction=makeAction("One-shot eyedropper");
        workspace->bindEyedropper(eyedropperAction);
        eyedropperAction->setShortcut(QKeySequence(QStringLiteral("Ctrl+Alt+P")));
        auto *eyedropperSourceAction=makeAction("Toggle eyedropper source (visible colors / active layer)");
        eyedropperSourceAction->setShortcut(QKeySequence(QStringLiteral("Ctrl+Alt+Shift+P")));
        QObject::connect(eyedropperSourceAction,&QAction::triggered,workspace,[workspace]() {workspace->toggleEyedropperSource();});
        auto *referenceAction=makeAction("Reference images");
        workspace->bindReferenceShortcut(referenceAction);
        QObject::connect(referenceAction,&QAction::triggered,workspace,[nativeBridge]() {
            for(const auto &tool:nativeBridge.tools()) {
                if(tool.id.section(QLatin1Char('/'),-1)==QStringLiteral("ToolReferenceImages")) {
                    nativeBridge.selectTool(tool.id);
                    return;
                }
            }
        });
        auto *selectionAction=makeAction("Selection");
        QObject::connect(selectionAction,&QAction::triggered,workspace,[nativeBridge]() {
            for(const auto &tool:nativeBridge.tools()) {
                if(tool.id.section(QLatin1Char('/'),-1)==QStringLiteral("KisToolSelectOutline")) {
                    nativeBridge.selectTool(tool.id);
                    return;
                }
            }
        });
        auto *transformAction=makeAction("Transform");
        auto *liquifyAction=makeAction("Liquify");
        QObject::connect(transformAction,&QAction::triggered,workspace,[workspace]() {workspace->activateTransform(false);});
        QObject::connect(liquifyAction,&QAction::triggered,workspace,[workspace]() {workspace->activateTransform(true);});
        auto *toolsAction=makeAction("Tools");
        auto *optionsAction=makeAction("Tool Settings");
        auto *commandsAction=makeAction("All Krita Commands");
        commandsAction->setObjectName(QStringLiteral("mobileBrowseCommands"));
        commandsAction->setProperty("mobileExcludeToolbarPicker",true);
        auto *settingsAction=makeAction("Workspace Settings");
        auto *inputAction=makeAction("Touch, Pressure & Buttons");
        auto *keyboardAction=makeAction("Keyboard shortcuts");
        const auto studioIcon=[](const char *name) {
            return QIcon(QStringLiteral(":/light_%1.svg").arg(QString::fromLatin1(name)));
        };
        const auto setStudioIcon=[&studioIcon](QAction *action,const char *name) {
            action->setIcon(studioIcon(name));
        };
        setStudioIcon(homeAction,"go-home");
        setStudioIcon(undoAction,"edit-undo");
        setStudioIcon(redoAction,"edit-redo");
        setStudioIcon(saveAction,"document-save");
        setStudioIcon(brushesAction,"krita_tool_freehand");
        setStudioIcon(layersAction,"all-layers");
        setStudioIcon(toolsAction,"tools-wizard");
        setStudioIcon(selectionAction,"tool_outline_selection");
        setStudioIcon(transformAction,"krita_tool_transform");
        setStudioIcon(liquifyAction,"transform_icons_liquify_main");
        setStudioIcon(eraserAction,"draw-eraser");
        setStudioIcon(blendBrushAction,"colorsmudge");
        if(auto *provider=nativeBridge.brushResources()) {
            const auto updateSwatch=[colorAction](const KoColor &foreground) {
                QPixmap swatch(46,46);
                swatch.fill(Qt::transparent);
                QPainter paint(&swatch);
                paint.setRenderHint(QPainter::Antialiasing);
                paint.setPen(QPen(QColor(QStringLiteral("#e2e2e7")),2));
                paint.setBrush(foreground.toQColor());
                paint.drawEllipse(QRectF(4,4,38,38));
                paint.end();
                colorAction->setIcon(QIcon(swatch));
            };
            updateSwatch(provider->fgColor());
            QObject::connect(provider,&KisCanvasResourceProvider::sigFGColorChanged,
                             colorAction,updateSwatch);
        }
        auto *canvasOnlyAction=makeAction("Canvas Only");
        canvasOnlyAction->setCheckable(true);
        if(auto *collection=engineSession->viewManager()->actionCollection()) {
            collection->addAction(QStringLiteral("mobile_gesture_undo"),undoAction);
            collection->addAction(QStringLiteral("mobile_gesture_redo"),redoAction);
            collection->addAction(QStringLiteral("mobile_canvas_only"),canvasOnlyAction);
        }
        auto *cloneSourceAction=makeAction("Set Clone Source");
        cloneSourceAction->setIcon(studioIcon("krita_tool_color_sampler"));
        if(auto *collection=engineSession->viewManager()->actionCollection())
            collection->addAction(QStringLiteral("mobile_set_clone_source"),
                                  cloneSourceAction);
        QObject::connect(cloneSourceAction,&QAction::triggered,workspace,[workspace]() {
            workspace->pickCloneSource();
        });
        auto *exitAction=makeAction("Close app");
        QObject::connect(canvasOnlyAction,&QAction::toggled,workspace,
                         &MobileKritaNativeWorkspace::setCanvasOnly);
        workspace->bindBrushModes(brushesAction,eraserAction,blendBrushAction);
        workspace->bindPanelActions(layersAction,colorAction,optionsAction,toolsAction);
        QObject::connect(brushesAction,&QAction::triggered,window,
                         [workspace]() {workspace->toggleBrushes(0);});
        QObject::connect(eraserAction,&QAction::triggered,window,
                         [workspace]() {workspace->toggleBrushes(1);});
        QObject::connect(blendBrushAction,&QAction::triggered,window,
                         [workspace]() {workspace->toggleBrushes(2);});
        QObject::connect(layersAction,&QAction::triggered,window,
                         [workspace]() {workspace->toggleLayers();});
        QObject::connect(colorAction,&QAction::triggered,window,
                         [workspace]() {workspace->toggleColor();});
        QObject::connect(colorWheelAction,&QAction::triggered,workspace,
                         [workspace,colorWheelAction]() {workspace->toggleStandaloneColorWheel();colorWheelAction->setChecked(workspace->floatingColorEnabled("MobileStudio/showColorWheel"));});
        QObject::connect(lightingSphereAction,&QAction::triggered,workspace,
                         [workspace,lightingSphereAction]() {workspace->toggleLightingSphere();lightingSphereAction->setChecked(workspace->floatingColorEnabled("MobileStudio/showLightingSphere"));});
        QObject::connect(toolsAction,&QAction::triggered,window,
                         [workspace]() {workspace->chooseTool();});
        QObject::connect(optionsAction,&QAction::triggered,window,
                         [workspace]() {workspace->toggleToolSettings();});
        QObject::connect(commandsAction,&QAction::triggered,window,
                         [workspace]() {workspace->browseCommands();});
        QObject::connect(settingsAction,&QAction::triggered,window,
                         [workspace]() {workspace->openSettings();});
        QObject::connect(inputAction,&QAction::triggered,window,
                         [workspace]() {workspace->openInputSettings();});
        QObject::connect(keyboardAction,&QAction::triggered,window,[workspace]() {
            QTimer::singleShot(0,workspace,[workspace]() {workspace->openKeyboardSettings();});
        });
        workspace->bindVolumeHistory(undoAction,redoAction);
        // Krita's selection manager already provides these native,
        // undoable actions. Expose them directly rather than inventing
        // mobile selection commands or simulating keyboard shortcuts.
        auto *selectionMenu=new QMenu(QObject::tr("Selection"),window);
        for(const char *name : {"select_all","deselect","reselect",
                                "invert_selection","edit_selection",
                                "convert_to_vector_selection",
                                "convert_to_raster_selection",
                                "selectopaque","selectopaque_add",
                                "selectopaque_subtract",
                                "selectopaque_intersect",
                                "colorrange","featherselection",
                                "growselection","shrinkselection",
                                "borderselection","smoothselection"}) {
            if(QAction *action=nativeBridge.action(name))
                selectionMenu->addAction(action);
        }
        // General drawing commands unavailable in the trimmed mobile
        // toolbar remain usable through Krita's real QAction registry.
        // A selected operation stays owned by Krita (including document
        // validation, undo and tool-specific prompts); no painting logic
        // or second command history is implemented here.
        auto *drawingMenu=new QMenu(QObject::tr("Drawing"),window);
        const auto addDrawingGroup=[&nativeBridge,drawingMenu](
            const char *heading,std::initializer_list<const char*> ids) {
            auto *group=new QMenu(QObject::tr(heading),drawingMenu);
            for(const char *id:ids) {
                if(QAction *native=nativeBridge.action(id))
                    group->addAction(native);
            }
            if(group->isEmpty())delete group;
            else drawingMenu->addMenu(group);
        };
        addDrawingGroup("Fill and stroke",{
            "fill_selection_foreground_color",
            "fill_selection_background_color",
            "fill_selection_pattern",
            "stroke_selection",
            "stroke_shapes"
        });
        auto *fillResourcesMenu=new QMenu(QObject::tr("Gradients and Patterns"),drawingMenu);
        for(bool gradient:{true,false}) {
            auto *action=fillResourcesMenu->addAction(
                gradient?QObject::tr("Choose gradient…"):QObject::tr("Choose pattern…"));
            QObject::connect(action,&QAction::triggered,workspace,[workspace,gradient]() {
                workspace->chooseFillResource(gradient);
            });
        }
        drawingMenu->addMenu(fillResourcesMenu);
        drawingMenu->addAction(cloneSourceAction);
        if(auto *editor=nativeBridge.action("show_brush_editor"))
            drawingMenu->addAction(editor);
        addDrawingGroup("Brush smoothing",{
            "set_no_brush_smoothing",
            "set_simple_brush_smoothing",
            "set_weighted_brush_smoothing",
            "set_stabilizer_brush_smoothing",
            "set_pixel_perfect_smoothing"
        });
        addDrawingGroup("Brush symmetry",{
            "hmirror_action",
            "vmirror_action"
        });
        addDrawingGroup("Clipboard and canvas edits",{
            "edit_cut",
            "edit_copy",
            "copy_merged",
            "edit_paste",
            "paste_at",
            "paste_into",
            "clear",
            "cut_selection_to_new_layer",
            "copy_selection_to_new_layer"
        });
        addDrawingGroup("Assistants and guides",{
            "view_toggle_painting_assistants",
            "view_toggle_assistant_previews",
            "view_show_guides",
            "view_lock_guides",
            "view_grid",
            "view_pixel_grid"
        });
        addDrawingGroup("Snap to",{
            "view_snap_to_guides",
            "view_snap_to_grid",
            "view_snap_to_pixel",
            "view_snap_orthogonal",
            "view_snap_node",
            "view_snap_extension",
            "view_snap_intersection",
            "view_snap_bounding_box",
            "view_snap_image_bounds",
            "view_snap_image_center"
        });
        // These commands manipulate Krita's current view/document,
        // never the mobile QWidget or its GL surface directly.
        // Actions absent from the standalone native registry are
        // intentionally hidden rather than replaced by shortcuts.
        auto *viewMenu=new QMenu(QObject::tr("Canvas View"),window);
        viewMenu->addAction(canvasOnlyAction);
        viewMenu->addSeparator();
        for(const char *id:{
            "view_zoom_in",
            "view_zoom_out",
            "zoom_to_100pct",
            "zoom_to_fit",
            "rotate_canvas_left",
            "rotate_canvas_right",
            "reset_canvas_rotation",
            "mirror_canvas",
            "reset_display"}) {
            if(QAction *native=nativeBridge.action(id))
                viewMenu->addAction(native);
        }
        auto *wrapMenu=new QMenu(QObject::tr("Seamless Tiling"),viewMenu);
        for(const char *id:{"wrap_around_mode","wrap_around_hv_axis",
                            "wrap_around_h_axis","wrap_around_v_axis"}) {
            if(QAction *native=nativeBridge.action(id))wrapMenu->addAction(native);
        }
        if(!wrapMenu->isEmpty())viewMenu->addMenu(wrapMenu);

        addDrawingGroup("Image and layer transforms",{
            "imagesize",
            "canvassize",
            "rotateimage",
            "rotateImageCW90",
            "rotateImageCCW90",
            "mirrorImageHorizontal",
            "mirrorImageVertical",
            "layersize",
            "rotatelayer",
            "rotateLayerCW90",
            "rotateLayerCCW90",
            "mirrorNodeX",
            "mirrorNodeY",
            "offsetlayer"
        });
        auto *filtersMenu=new QMenu(QObject::tr("Filters"),window);
        for(const char *id:{"filter_apply_again","filter_apply_reprompt"}) {
            if(QAction *native=nativeBridge.action(id))filtersMenu->addAction(native);
        }
        QMap<QString,QMenu*> filterGroups;
        auto *filterRegistry=KisFilterRegistry::instance();
        QStringList filterIds=filterRegistry->keys();
        filterIds.sort();
        for(const QString &id:filterIds) {
            const auto filter=filterRegistry->value(id);
            QAction *native=nativeBridge.action(QStringLiteral("krita_filter_")+id);
            if(!filter || !native)continue;
            const QString name=filter->menuCategory().name();
            auto *&group=filterGroups[name];
            if(!group)group=new QMenu(name,filtersMenu);
            group->addAction(native);
        }
        if(!filterGroups.isEmpty() && !filtersMenu->isEmpty())filtersMenu->addSeparator();
        for(auto *group:filterGroups)filtersMenu->addMenu(group);

        auto *documentMenu=new QMenu(QObject::tr("Documents"),window);
        documentMenu->addActions({newAction,openAction,saveAsAction,exportAction,
                                  versionsAction});
        // Rebuild only when opened: a canvas may be renamed, closed or
        // modified while its menu is hidden. Capture guarded view identities,
        // never integer tab indices, so deferred clicks cannot select a
        // different document after a close or reorder.
        auto *openCanvases=new QMenu(QObject::tr("Switch Canvas"),documentMenu);
        QObject::connect(openCanvases,&QMenu::aboutToShow,window,
                         [openCanvases,views=services.views,window]() {
            openCanvases->clear();
            if(!views)return;
            const auto open=views->openViews();
            if(open.isEmpty()) {
                auto *empty=openCanvases->addAction(
                    QObject::tr("No open canvases"));
                empty->setEnabled(false);
                return;
            }
            for(const auto &entry:open) {
                const auto identity=entry.nativeView;
                if(!identity || !entry.document)continue;
                const QString title=entry.title.isEmpty()?
                    QObject::tr("Untitled"):entry.title;
                auto *action=openCanvases->addAction(
                    entry.modified?title+QStringLiteral(" *"):title);
                action->setCheckable(true);
                action->setChecked(entry.active);
                QObject::connect(action,&QAction::triggered,window,
                                 [views,identity]() {
                    if(views && identity)views->activateView(identity);
                });
            }
        });
        documentMenu->addMenu(openCanvases);
        // Native next/previous navigation is also available through
        // customizable Quick Actions. Resolve positions on each invocation
        // rather than keeping stale indices across tab closures.
        auto cycleCanvas=[views=services.views](int step) {
            if(!views)return;
            const auto open=views->openViews();
            if(open.size()<2)return;
            for(int i=0;i<open.size();++i) {
                if(!open.at(i).active)continue;
                const int next=(i+step+open.size())%open.size();
                const auto identity=open.at(next).nativeView;
                if(identity)views->activateView(identity);
                return;
            }
        };
        QObject::connect(previousCanvasAction,&QAction::triggered,window,
                         [cycleCanvas]() {cycleCanvas(-1);});
        QObject::connect(nextCanvasAction,&QAction::triggered,window,
                         [cycleCanvas]() {cycleCanvas(1);});
        documentMenu->addActions({previousCanvasAction,nextCanvasAction});
        documentMenu->addSeparator();
        documentMenu->addAction(closeAction);
        auto *preferences=new QMenu(QObject::tr("Settings"),window);
        preferences->setObjectName(QStringLiteral("mobileSettingsGroup"));
        auto *presetsAction=new QAction(QObject::tr("Settings presets…"),preferences);
        presetsAction->setObjectName(QStringLiteral("mobileSettingsPresets"));
        QObject::connect(presetsAction,&QAction::triggered,workspace,[workspace]() {
            workspace->openSettingsPresets();
        });
        for(auto *action:{settingsAction,inputAction,keyboardAction,presetsAction})action->setProperty("mobileSettingsPage",true);
        for(auto *action:{colorWheelAction,lightingSphereAction}) {
            action->setCheckable(true);action->setProperty("mobileKeepMenuOpen",true);
        }
        QObject::connect(preferences,&QMenu::aboutToShow,workspace,[workspace,colorWheelAction,lightingSphereAction]() {
            colorWheelAction->setChecked(workspace->floatingColorEnabled("MobileStudio/showColorWheel"));
            lightingSphereAction->setChecked(workspace->floatingColorEnabled("MobileStudio/showLightingSphere"));
        });
        preferences->addActions({settingsAction,inputAction,keyboardAction});
        auto *wheelHistory=new QAction(QObject::tr("Show recent colors below floating wheel"),preferences);
        workspace->bindWheelHistory(wheelHistory);
        wheelHistory->setProperty("mobileKeepMenuOpen",true);
        colorWheelAction->setChecked(workspace->floatingColorEnabled("MobileStudio/showColorWheel"));
        lightingSphereAction->setChecked(workspace->floatingColorEnabled("MobileStudio/showLightingSphere"));
        workspace->bindFloatingColorActions(colorWheelAction,lightingSphereAction,wheelHistory);
        preferences->addAction(presetsAction);
        for(auto *action:{viewMenu->menuAction(),selectionMenu->menuAction(),drawingMenu->menuAction(),
                          commandsAction,keyboardAction,toolsAction})action->setProperty("mobileToolsTab",true);
        commandsAction->setProperty("mobileSettingsPage",true);
        toolsAction->setText(QObject::tr("Drawing tools"));
        QList<QAction*> moreActions{preferences->menuAction()};
        for(auto *menu:{filtersMenu,documentMenu,drawingMenu,selectionMenu,viewMenu})
            if(!menu->isEmpty())moreActions.append(menu->menuAction());
        moreActions.append(commandsAction);
        moreActions.append(exitAction);
        MobileNativeCommandLayout::Commands toolbarCommands;
        for(auto *action:nativeBridge.availableActions()) {
            if(!action || action->objectName().isEmpty() || action->menu() ||
               action->text().isEmpty() || action->isSeparator() ||
               action->objectName().startsWith(QStringLiteral("mobile_")))continue;
            toolbarCommands.insert(QStringLiteral("krita/")+action->objectName(),action);
        }
        const QList<QPair<const char*,QAction*>> studioCommands{
            {"paint",brushesAction},{"erase",eraserAction},{"blend",blendBrushAction},
            {"tool-settings",optionsAction},{"color",colorAction},{"layers",layersAction},
            {"eyedropper",eyedropperAction},{"eyedropper-source",eyedropperSourceAction},{"reference-images",referenceAction},
            {"selection",selectionAction},{"transform",transformAction},{"liquify",liquifyAction},
            {"tools",toolsAction},{"undo",undoAction},{"redo",redoAction},{"save",saveAction},
            {"new",newAction},{"open",openAction},
            {"previous-canvas",previousCanvasAction},{"next-canvas",nextCanvasAction},
            {"save-as",saveAsAction},{"export",exportAction},{"versions",versionsAction},
            {"close",closeAction},{"canvas-only",canvasOnlyAction},
            {"clone-source",cloneSourceAction},{"input-settings",inputAction},
            {"workspace-settings",settingsAction},
            {"floating-color-wheel",colorWheelAction},{"lighting-sphere",lightingSphereAction},
            {"commands",commandsAction},{"keyboard-shortcuts",keyboardAction}
        };
        for(const auto &entry:studioCommands)
            toolbarCommands.insert(QString::fromLatin1(entry.first),entry.second);
        for(const auto &entry:studioCommands)
            if(!window->actions().contains(entry.second))window->addAction(entry.second);
        workspace->bindKeyboardCommands(toolbarCommands);
        setStudioIcon(optionsAction,"paintop_settings_02");
        auto *commandLayout=MobileNativeCommandLayout::install(window,homeAction,studioIcon("configure-thicker"),
            toolbarCommands,{"paint","erase","blend","tool-settings","color",
                             "tools","undo","redo"},
            moreActions,canvasOnlyAction,
            [workspace](const QString &parameter,qreal delta,const QPoint &global,MobileToolbarDrag::Phase phase) {
                workspace->adjustToolbarDrag(parameter,delta,global,phase);
            },
            [workspace](const QPoint &global,MobileToolbarDrag::Phase phase) {
                workspace->sampleToolbarColor(global,phase);
            },
            [nativeBridge](const QColor &color) {
                if(auto *provider=nativeBridge.brushResources()) {
                    const auto foreground=provider->fgColor();
                    if(foreground.colorSpace())
                        provider->setFGColor(KoColor(color,foreground.colorSpace()));
                }
            },
            [workspace](const QPoint &global,MobileToolbarDrag::Phase phase) {
                workspace->sampleEyedropperDrag(global,phase);
            },
            [workspace](const QString &id) -> MobileToolbarGestureButton::Hold {
                if(id==QStringLiteral("layers"))return [workspace]() {workspace->toggleKeepLayersOpen();};
                if(id==QStringLiteral("color"))return [workspace]() {workspace->openLightingSphere();};
                if(id==QStringLiteral("eyedropper"))return [workspace]() {workspace->toggleEyedropperSource();};
                if(id==QStringLiteral("reference-images") ||
                   id==QStringLiteral("krita/view_toggle_reference_images") ||
                   id==QStringLiteral("krita/ToolReferenceImages")) {
                    return [workspace]() {workspace->toggleReferenceVisibility();};
                }
                return {};
            });
        if(commandLayout) {
            workspace->bindToolbarLayout(commandLayout);
            commandLayout->bindWorkspace([workspace](const QString &id,bool portrait) {
                workspace->applyScreenWorkspace(id,portrait);
            });
            commandLayout->setLayoutPanels([workspace]() {return workspace->layoutPanels();},
                [workspace](bool editing) {workspace->setCanvasLayoutEditing(editing);});
            if(auto *provider=nativeBridge.brushResources())
                QObject::connect(provider,&KisCanvasResourceProvider::sigMobileStrokeColorsChanged,
                                 commandLayout,&MobileNativeCommandLayout::updateStrokeColors);
        } else {
            qWarning() << "Independent Krita command layout unavailable";
        }

        auto *home=new MobileDocumentHome(nativeBridge,services.documents,window);
        const QPointer<MobileDocumentHome> guardedHome(home);
        home->setDisplayMargins([](const QWidget *widget) {
            return MobileNativeCommandLayout::cameraMargins(widget);
        });
        QObject::connect(newAction,&QAction::triggered,window,
                         [alive,nativeBridge]() {
            // New canvas now uses the same configurable native document
            // workflow as the earlier mobile UI: actual Krita documents,
            // configurable dimensions, no second serializer.
            if(!alive)return;
            QTimer::singleShot(0,alive.data(),[alive,nativeBridge]() {
                if(alive)MobileDocumentWorkflow::create(
                    nativeBridge,alive.data());
            });
        });
        QObject::connect(openAction,&QAction::triggered,window,
                         [alive,documents]() {
            // Android native file pickers should not appear while Qt
            // is still dispatching the initiating toolbar action.
            if(!alive)return;
            QTimer::singleShot(0,alive.data(),[alive,documents]() {
                if(alive)documents->openFiles(alive.data());
            });
        });
        // Exercise Krita's own undo stack, never a mobile shadow
        // history. Defer outside the toolbar callback, just like Save,
        // and require the SAME active canvas/document before dispatch:
        // switching documents must never undo another drawing.
        auto history=[alive,views=services.views](bool redo) {
            if(!alive || !views)return;
            MobileDeferredViewCommand::schedule(
                alive.data(),views,
                [views,redo](const QPointer<QObject> &selected) {
                    if(!views)return;
                    const auto current=views->currentDocument();
                    if(!MobileViewIdentityGuard::maySave(
                           views->openViews(),selected,current))return;
                    auto *doc=qobject_cast<KisDocument*>(current.data());
                    if(!doc || !doc->undoStack())return;
                    if(redo)doc->undoStack()->redo();
                    else doc->undoStack()->undo();
                });
        };
        QObject::connect(undoAction,&QAction::triggered,window,
                         [history](){history(false);});
        QObject::connect(redoAction,&QAction::triggered,window,
                         [history](){history(true);});
        // Qt timer dispatch prevents native Android dialog stacking.
        // Capture both view and document before deferring, and recheck
        // identity before Save / Save As / Close can touch artwork.
        auto deferViewCommand=[alive,views=services.views](
            MobileDeferredViewCommand::Command command) {
            return alive && MobileDeferredViewCommand::schedule(
                alive.data(),views,std::move(command));
        };
        QObject::connect(saveAction,&QAction::triggered,window,
                         [alive,documents,deferViewCommand]() {
            deferViewCommand([alive,documents](
                    const QPointer<QObject> &selected) {
                if(alive && !documents->saveDocumentView(selected))
                    qWarning() << "Independent Krita Save canceled or rejected";
            });
        });
        QObject::connect(saveAsAction,&QAction::triggered,window,
                         [alive,documents,deferViewCommand]() {
            deferViewCommand([alive,documents](
                    const QPointer<QObject> &selected) {
                if(alive && !documents->saveDocumentView(selected,true))
                    qWarning() << "Independent Krita Save As canceled or rejected";
            });
        });
        QObject::connect(exportAction,&QAction::triggered,window,
                         [documents,deferViewCommand]() {
            deferViewCommand([documents](const QPointer<QObject> &selected) {
                documents->exportDocumentView(selected);
            });
        });

        QObject::connect(versionsAction,&QAction::triggered,window,
                         [alive,guardedHome,views=services.views]() {
            if(!alive || !guardedHome || !views)return;
            const QPointer<KisDocument> doc=qobject_cast<KisDocument*>(
                views->currentDocument().data());
            if(!alive || !guardedHome || !doc)return;
            const QString path=doc->path();
            // A document provider lookup can close the current canvas
            // and its Home widget before the deferred gallery opens.
            if(!alive || !guardedHome || !doc)return;
            QTimer::singleShot(0,guardedHome.data(),
                               [alive,guardedHome,path]() {
                if(alive && guardedHome)
                    guardedHome->showSavedVersions(path);
            });
        });

        QObject::connect(closeAction,&QAction::triggered,window,
                         [alive,documents,deferViewCommand]() {
            deferViewCommand([alive,documents](
                    const QPointer<QObject> &selected) {
                if(alive && !documents->closeDocumentView(selected))
                    qWarning() << "Independent Krita close canceled or rejected";
            });
        });
        auto *homeMenu=new QMenu(QObject::tr("Home"),window);
        auto *galleryAction=homeMenu->addAction(QObject::tr("Home gallery"));
        QObject::connect(galleryAction,&QAction::triggered,window,[guardedHome](){if(guardedHome)guardedHome->showHome();});
        auto *closeToHome=homeMenu->addAction(QObject::tr("Close current canvas and go Home"));
        homeMenu->addActions({newAction,openAction,saveAction});
        QObject::connect(homeAction,&QAction::triggered,window,[window,homeMenu,homeAction](){
            auto *canvas=window->centralWidget();QWidget *anchor=nullptr;
            for(auto *button:canvas->findChildren<QToolButton*>())if(button->defaultAction()==homeAction){anchor=button;break;}
            mobileShowMenu(canvas,anchor,homeMenu);
        });
        QObject::connect(closeToHome,&QAction::triggered,window,
                         [alive,guardedHome,documents,deferViewCommand]() {
            if(!alive || !guardedHome)return;
            const bool empty=documents->openDocuments().isEmpty();
            if(!alive || !guardedHome)return;
            if(empty) {
                guardedHome->showHome();
                return;
            }
            deferViewCommand([alive,guardedHome,documents](
                    const QPointer<QObject> &selected) {
                if(!alive || !guardedHome)return;
                // Close can enter Save/Discard/Cancel, which may close
                // the parent window and delete Home synchronously.
                const bool closed=documents->closeDocumentView(selected);
                if(closed && alive && guardedHome)
                    guardedHome->showHome();
            });
        });

        // Close uses the existing Krita Save/Discard/Cancel transaction.
        QPointer<QWidget> topLevel=window;
        QObject::connect(exitAction,&QAction::triggered,window,
                         [alive,topLevel]() {
            if(!alive)return;
            QTimer::singleShot(0,alive.data(),[alive,topLevel]() {
                if(!alive)return;
                // In engine-only mode there is no desktop to return to.
                // Close the SINGLE native top-level; its closeEvent
                // enforces the native Save/Discard/Cancel transaction.
                if(topLevel && topLevel->property(
                       "_mobileNativeEngineOnlyRoot").toBool())
                    topLevel->close();
                else
                    alive->close();
            });
        });

        // Native activation already repaints on first exposure. Keep
        // the Android window alive during the Home-to-canvas transition.
        const auto firstCanvas=[alive,stage]() {
            if(!alive)return;
            // A failed bootstrap may discard its empty native root
            // while this startup/intent callback is still queued.
            const auto views=alive->nativeViewPort();
            if(!alive || !views)return;
            const auto document=views->currentDocument();
            if(!alive || !document)return;
            const bool alreadyReady=alive->property(
                "_mobileFirstCanvasAttached").toBool();
            if(!alive || alreadyReady)return;
            alive->setProperty("_mobileFirstCanvasAttached",true);
            if(!alive)return;
            alive->suppressNativeStatusChrome();
            if(!alive)return;
            stage("First native Krita canvas ready",false);
        };
        if(auto *stack=dynamic_cast<MobileNativeViewStack*>(window->nativeCanvas())) {
            const QPointer<MobileNativeViewStack> root(stack);
            const QPointer<KisViewManager> manager(engineSession->viewManager());
            const QPointer<MobileDocumentHome> gallery(home);
            QObject::connect(stack,&QStackedWidget::currentChanged,window,
                             [alive,gallery,firstCanvas,root,manager](int) {
                if(!alive || !gallery || !root)return;
                const bool wasHome=gallery->isVisible();
                const QPointer<QWidget> selected=root->currentWidget();
                QTimer::singleShot(0,alive.data(),[=]() {
                    if(!alive || !gallery || !root || root->currentWidget()!=selected)return;
                    if(root->currentDocument()) {
                        if(wasHome) {
                            gallery->hide();
                            if(!alive || !root)return;
                            alive->update();
                            MobileKritaNativeViewFactory::refreshAfterHome(manager,root);
                        }
                        firstCanvas();
                    } else if(root->openViews().isEmpty()) {
                        gallery->showHome();
                    }
                });
            });
        }

        stage("Showing native Studio window");
        // Keep Qt's own window state consistent with Android immersive mode.
        // Otherwise late native-surface creation explicitly shows system bars.
        window->showFullScreen();
        window->raise();
        window->suppressNativeStatusChrome();
        QTimer::singleShot(0,window,
                           [alive,guardedHome,stage,firstCanvas,firstCanvasReady,
                            intentHost=services.documents]() {
            if(!alive || !guardedHome)return;
            const int opened=MobileAndroidDocumentIntents::attachAndOpen(
                alive.data(),intentHost);
            // Opening an Android intent may close the original window
            // or replace Home while a native file picker is active.
            if(!alive || !guardedHome)return;
            if(opened==0) {
                guardedHome->showHome();
                if(!alive || !guardedHome)return;
                stage("Document Home ready",false);
                KritaMobileBrushWorkspace::warmCatalogOnHome(guardedHome);
            } else {
                firstCanvas();
            }
            if(alive && guardedHome && firstCanvasReady)
                firstCanvasReady(true);
        });
        return true;
    }
};
#endif
