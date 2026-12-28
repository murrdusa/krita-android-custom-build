/*
 * Independent mobile brush controls: all strokes and resources still use
 * Krita's own paint engines. No Q_OBJECT; usable in Android QWidget shell.
 */
#pragma once
#include "search_control.h"
#ifdef Q_OS_ANDROID

#include <QHBoxLayout>
#include <QHash>
#include <QElapsedTimer>
#include <QSet>
#include <QLabel>
#include <QFile>
#include <QFileInfo>
#include <QBuffer>
#include <QAndroidJniObject>
#include <KoFileDialog.h>
#include <QCheckBox>
#include <QInputMethod>
#include <QInputDialog>
#include <QDialogButtonBox>
#include <QMessageBox>
#include <QLineEdit>
#include "tool_parameter.h"
#include "inline_brush_slider.h"
#include <QListView>
#include <QTreeWidget>
#include <QListWidget>
#include <QUuid>
#include "transient_panel.h"
#include "touch_action_picker.h"
#include <factory_brush_preset.h>
#include <KoResourceBundle.h>
#include <KisGlobalResourcesInterface.h>
#include <KisResourceUserOperations.h>
#include <QSortFilterProxyModel>
#include <QPointer>
#include <QPalette>
#include <QPushButton>
#include "touch_scroll.h"
#include "brush_capability_cache.h"
#include <QSettings>
#include <QScopedValueRollback>
#include <QScopeGuard>
#include <QSignalBlocker>
#include <QToolButton>
#include <QVBoxLayout>
#include <QFrame>
#include <QTimer>
#include <QPixmap>
#include <QPixmapCache>
#include <QImage>
#include <QShowEvent>
#include <QHideEvent>

#include "engine_bridge.h"
#include "kis_canvas_resource_provider.h"
#include "kis_paintop_box.h"
#include "kis_slider_spin_box.h"
#include "kis_image_config.h"
#include <KisResourceModel.h>
#include <brushengine/kis_paintop_preset.h>
#include <KoToolManager.h>
#include <KoCompositeOpRegistry.h>
#include "kis_node.h"
#include <brushengine/kis_paintop_settings.h>
#include <filter/kis_filter.h>
#include <filter/kis_filter_category_ids.h>
#include <filter/kis_filter_configuration.h>
#include <filter/kis_filter_registry.h>
#include <QScrollArea>
#include <QStyledItemDelegate>
#include <QRegularExpression>
#include <QPainter>
#include <QPainterPath>
#include <QMouseEvent>
#include <functional>
#include <memory>
#include <cmath>
#include <klocalizedstring.h>

class KritaMobileBrushWorkspace final : public QFrame {
public:
    std::function<void(qreal)> onSizeAdjusted,onOpacityAdjusted;
    std::function<bool(const QString&,MobileToolParameter&)> toolParameter;
    explicit KritaMobileBrushWorkspace(const MobileEngineBridge &engine,
                                       QWidget *parent,bool slidersOnly=false,
                                       bool toolSettings=false)
        : QFrame(parent),m_engine(engine),m_hasSelectedMode(!slidersOnly)
    {
        setObjectName(QStringLiteral("mobileBrushWorkspace"));
        setStyleSheet(
            "QFrame#mobileBrushWorkspace{background:#252529;"
            "border:1px solid #48484e;border-radius:13px;}"
            "QToolButton{background:#34343a;color:#f4f4f5;"
            "border:1px solid #55555c;border-radius:8px;padding:5px;"
            "font-size:13px;}"
            "QToolButton:checked{background:#276b8b;border:2px solid #a5d9f0;}"
            "QLabel{color:#e9f4fd;}");
        auto *root=new QVBoxLayout(this);
        root->setContentsMargins(7,7,7,7);
        root->setSpacing(5);
        if(!slidersOnly) {
            auto *buttons=new QHBoxLayout;
            buttons->setSpacing(5);
            const QStringList labels={i18n("Paint"),i18n("Erase"),i18n("Blend")};
            for(int i=0;i<3;++i) {
                auto *button=new QToolButton(this);
                button->setText(labels.at(i));
                button->setMinimumHeight(42);
                button->setCheckable(true);
                button->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
                m_modes[i]=button;
                buttons->addWidget(button,1);
                connect(button,&QToolButton::clicked,this,[this,i,button]() {
                    if(m_hasSelectedMode && m_slot==i) {
                        openPresetBrowser(i,nullptr,button);
                    } else switchMode(i);
                });
            }
            auto *browse=new QToolButton(this);
            browse->setText(i18n("Presets"));
            browse->setMinimumHeight(42);
            browse->setToolTip(i18n("Search Krita brush presets"));
            buttons->addWidget(browse,1);
            connect(browse,&QToolButton::clicked,this,[this,browse]() {
                openPresetBrowser(m_slot,nullptr,browse);
            });
            m_detailToggle=new QToolButton(this);
            m_detailToggle->setToolTip(i18n("Show or hide detailed brush controls"));
            m_detailToggle->setMinimumSize(36,42);
            buttons->addWidget(m_detailToggle);
            connect(m_detailToggle,&QToolButton::clicked,this,[this]() {
                setDetailsExpanded(!m_detailsExpanded);
            });
            root->addLayout(buttons);

        }
        m_controls=new QWidget(this);
        auto *details=new QVBoxLayout(m_controls);
        details->setContentsMargins(0,0,0,0);
        details->setSpacing(4);
        auto *sizeAndOpacity=new QBoxLayout(toolSettings?QBoxLayout::TopToBottom:QBoxLayout::LeftToRight);
        sizeAndOpacity->setContentsMargins(0,0,0,0);
        sizeAndOpacity->setSpacing(4);
        if(!slidersOnly || toolSettings) {
            m_presetName=new PresetLabel(m_controls);
            details->addWidget(m_presetName);
        }
        m_size=new KisDoubleSliderSpinBox(this);
        m_size->setRange(0.01,KisImageConfig(true).maxBrushSize(),2);
        m_size->setExponentRatio(3.0);
        m_size->setPrefix(i18n("Size: "));
        m_size->setSuffix(i18n(" px"));
        m_size->setSingleStep(1);
        styleBrushSlider(m_size);
        sizeAndOpacity->addWidget(m_size,2);
        if(slidersOnly && !toolSettings) {
            // Floating size uses the same relative/recentering control as
            // toolbar size. Keep numeric editing in the full brush settings.
            sizeAndOpacity->removeWidget(m_size);m_size->hide();
            m_adaptiveSize=new MobileInlineBrushSlider(QStringLiteral("size"),Qt::Horizontal,this);
            m_adaptiveSize->setMinimumHeight(36);
            sizeAndOpacity->addWidget(m_adaptiveSize,2);
            m_adaptiveSize->beforeAdjustment=[this](){refresh();};
            m_adaptiveSize->onValueChanged=[this](qreal value,bool final) {
                MobileToolParameter tool;
                if(toolParameter && toolParameter(QStringLiteral("size"),tool)){tool.write(value,final);return;}
                if(auto *provider=resources()) {
                    provider->setSize(value);
                    if(onSizeAdjusted)onSizeAdjusted(value);
                }
            };
        }
        m_opacity=new KisDoubleSliderSpinBox(this);
        m_opacity->setRange(0,100,0);
        m_opacity->setPrefix(i18n("Opacity: "));
        m_opacity->setSuffix(QStringLiteral("%"));
        m_opacity->setSingleStep(5);
        styleBrushSlider(m_opacity);
        sizeAndOpacity->addWidget(m_opacity,2);
        if(slidersOnly && !toolSettings) {
            // Keep only the numeric value, units and drag track on the canvas.
            // Names remain available to accessibility and tooltips.
            m_size->setPrefix(QString());
            m_opacity->setPrefix(QString());
            m_size->setAccessibleName(i18n("Brush size"));
            m_opacity->setAccessibleName(i18n("Brush opacity"));
            m_size->setToolTip(i18n("Brush size"));
            m_opacity->setToolTip(i18n("Brush opacity"));
            setStyleSheet(QStringLiteral(
                "QFrame#mobileBrushWorkspace{background:transparent;"
                "border:0;border-radius:0;}"));
            for(auto *slider:{m_size,m_opacity}) {
                slider->setButtonSymbols(QAbstractSpinBox::NoButtons);
                slider->setFixedHeight(36);
                QPalette colors=slider->palette();
                colors.setColor(QPalette::Base,QColor(38,46,55,160));
                colors.setColor(QPalette::Button,QColor(38,46,55,160));
                slider->setPalette(colors);
                slider->setStyleSheet(QStringLiteral(
                    "QAbstractSpinBox{background:transparent;border:1px solid #9299a5;border-radius:4px;"
                    "padding:0 3px;font-size:11px;}"));
            }
        }
        details->addLayout(sizeAndOpacity);
        if(toolSettings) {
            m_flow=new KisDoubleSliderSpinBox(m_controls);
            m_flow->setRange(0,100,0);
            m_flow->setPrefix(i18n("Flow: "));
            m_flow->setSuffix(QStringLiteral("%"));
            styleBrushSlider(m_flow);
            details->addWidget(m_flow);
            connect(m_flow,QOverload<qreal>::of(&KisDoubleSliderSpinBox::valueChanged),
                    this,[this](qreal percent) {
                auto *provider=resources();
                if(m_syncing || !provider)return;
                const auto preset=provider->currentPreset();
                if(!supportsFlow(preset))return;
                preset->settings()->setPaintOpFlow(percent/100.0);
                provider->setFlow(percent/100.0);
            });

        }
        if(toolSettings) {
            const auto slider=[this,details](const QString &label,int minimum,int maximum,const QString &suffix) {
                auto *control=new KisDoubleSliderSpinBox(m_controls);
                control->setRange(minimum,maximum,0);
                control->setPrefix(label+QStringLiteral(" "));
                control->setSuffix(suffix);
                styleBrushSlider(control);
                details->addWidget(control);
                return control;
            };
            m_angle=slider(i18n("Tip angle:"),-180,180,QStringLiteral("°"));
            m_smudgeStrength=slider(i18n("Smudge strength:"),0,100,QStringLiteral("%"));
            m_smudgeRadius=slider(i18n("Smudge radius:"),0,300,QStringLiteral("%"));
            m_blurAmount=slider(i18n("Blur radius:"),0,100,i18n(" px"));
            m_blurAmount->setExponentRatio(2.0);
            m_blurAngle=slider(i18n("Blur direction:"),0,360,QStringLiteral("°"));
            m_sampleLayers=new MobileMenuCheckBox(i18n("Sample merged layers"),m_controls);
            m_sampleLayers->setMinimumHeight(44);
            m_sampleLayers->setStyleSheet(QStringLiteral("color:#f4f4f5;"));
            details->addWidget(m_sampleLayers);
            m_accumulateBlur=new MobileMenuCheckBox(i18n("Accumulate blur along stroke"),m_controls);
            m_accumulateBlur->setMinimumHeight(44);
            m_accumulateBlur->setStyleSheet(QStringLiteral("color:#f4f4f5;"));
            details->addWidget(m_accumulateBlur);
            const auto settings=[this]() -> KisPaintOpSettingsSP {
                auto *provider=resources();
                const auto preset=provider?provider->currentPreset():KisPaintOpPresetSP{};
                return !m_syncing && preset?preset->settings():KisPaintOpSettingsSP{};
            };
            connect(m_angle,QOverload<qreal>::of(&KisDoubleSliderSpinBox::valueChanged),this,[settings](qreal degrees) {
                if(auto active=settings())active->setPaintOpAngle(degrees);
            });
            connect(m_smudgeStrength,QOverload<qreal>::of(&KisDoubleSliderSpinBox::valueChanged),this,[settings](qreal value) {
                if(auto active=settings()) {
                    active->setProperty(QStringLiteral("PressureSmudgeRate"),true);
                    active->setProperty(QStringLiteral("SmudgeRateValue"),value/100);
                }
            });
            connect(m_smudgeRadius,QOverload<qreal>::of(&KisDoubleSliderSpinBox::valueChanged),this,[settings](qreal value) {
                if(auto active=settings()) {
                    active->setProperty(QStringLiteral("PressureSmudgeRadius"),true);
                    active->setProperty(QStringLiteral("SmudgeRadiusVersion"),2);
                    active->setProperty(QStringLiteral("SmudgeRadiusValue"),value/100);
                }
            });
            connect(m_sampleLayers,&QCheckBox::toggled,this,[settings](bool enabled) {
                if(auto active=settings())active->setProperty(QStringLiteral("MergedPaint"),enabled);
            });
            connect(m_blurAmount,QOverload<qreal>::of(&KisDoubleSliderSpinBox::valueChanged),this,[settings](qreal value) {
                auto active=settings();
                if(!active)return;
                const auto filter=blurFilter(active);
                auto config=blurConfiguration(active,filter);
                if(!config)return;
                const auto id=filter->id();
                if(id==QStringLiteral("gaussian blur")) {
                    config->setProperty(QStringLiteral("horizRadius"),value);
                    config->setProperty(QStringLiteral("vertRadius"),value);
                } else if(id==QStringLiteral("blur")) {
                    config->setProperty(QStringLiteral("halfWidth"),qRound(value));
                    config->setProperty(QStringLiteral("halfHeight"),qRound(value));
                } else if(id==QStringLiteral("motion blur")) {
                    config->setProperty(QStringLiteral("blurLength"),qRound(value));
                } else return;
                active->setProperty(QStringLiteral("Filter/configuration"),config->toXML());
            });
            connect(m_blurAngle,QOverload<qreal>::of(&KisDoubleSliderSpinBox::valueChanged),this,[settings](qreal value) {
                auto active=settings();
                if(!active)return;
                const auto filter=blurFilter(active);
                if(!filter || filter->id()!=QStringLiteral("motion blur"))return;
                auto config=blurConfiguration(active,filter);
                config->setProperty(QStringLiteral("blurAngle"),qRound(value));
                active->setProperty(QStringLiteral("Filter/configuration"),config->toXML());
            });
            connect(m_accumulateBlur,&QCheckBox::toggled,this,[settings](bool enabled) {
                if(auto active=settings())active->setProperty(QStringLiteral("Filter/smudgeMode"),enabled);
            });
        }
        if(toolSettings) {
            m_composite=new QPushButton(i18n("Brush blending mode…"),m_controls);
            m_composite->setAccessibleName(i18n("Brush blending mode"));
            m_composite->setToolTip(i18n("Brush blending mode"));
            m_composite->setMinimumHeight(44);
            details->addWidget(m_composite);
            connect(m_composite,&QPushButton::clicked,this,
                    [this]() {openBrushBlendModes();});
        }
        if(toolSettings) {
            auto *scroll=new QScrollArea(this);
            scroll->setFrameShape(QFrame::NoFrame);
            scroll->setWidgetResizable(true);
            MobileTouchScroll::configure(scroll);
            scroll->setWidget(m_controls);
            root->addWidget(scroll,1);
            auto *advanced=new QPushButton(i18n("Advanced Brush Settings"),this);
            advanced->setMinimumHeight(44);
            root->addWidget(advanced);
            connect(advanced,&QPushButton::clicked,this,[this]() {
                hide();
                openAdvancedBrushSettings();
            });
        } else {
            root->addWidget(m_controls);
        }
        if(slidersOnly) {
            root->setContentsMargins(2,2,2,2);
        } else {
            setDetailsExpanded(QSettings().value(
                QStringLiteral("MobileStudio/brushDetailsExpanded"),true).toBool());
        }

        connect(m_size,QOverload<qreal>::of(&KisDoubleSliderSpinBox::valueChanged),
                this,[this](qreal size) {
            if(m_syncing)return;
            MobileToolParameter tool;
            if(toolParameter && toolParameter(QStringLiteral("size"),tool)) {tool.write(size,false);return;}
            if(auto *provider=resources()) {
                provider->setSize(size);
                if(onSizeAdjusted)onSizeAdjusted(size);
            }
        });
        connect(m_opacity,QOverload<qreal>::of(&KisDoubleSliderSpinBox::valueChanged),
                this,[this](qreal percent) {
            if(m_syncing)return;
            MobileToolParameter tool;
            if(toolParameter && toolParameter(QStringLiteral("opacity"),tool)) {
                tool.write(tool.unit==QStringLiteral("percent")?percent/100.0:percent,false);return;
            }
            if(auto *provider=resources()){provider->setOpacity(percent/100.0);if(onOpacityAdjusted)onOpacityAdjusted(percent/100.0);}
        });
        if(auto *provider=resources()) {
            connect(provider,&KisCanvasResourceProvider::sigPaintOpPresetChanged,
                    this,[this](KisPaintOpPresetSP preset) {
                if(!preset || preset->settings()->getBool(QStringLiteral("MobileStudio/temporaryVolumeBrush")) || m_internalChange || !isVisible())return;
                QTimer::singleShot(0,this,[this,preset]() {
                    if(!isVisible() || !resources() || resources()->currentPreset()!=preset)return;
                    if(isActiveMode(m_slot))rememberPreset(m_slot,preset->settings()->getBool(QStringLiteral("MobileStudio/temporarySmudge")) && m_smudgeSource?m_smudgeSource:preset);
                    refresh();
                });
            });
        }
        m_refresh=new QTimer(this);
        m_refresh->setInterval(700);
        connect(m_refresh,&QTimer::timeout,this,[this]() {refresh();});
        // Hidden brushes/sliders should not poll the engine. The show
        // event starts a single timer and refreshes immediately.
        refresh();
    }

    bool isActiveMode(int slot) const
    {
        if(m_engine.activeTool().section(QLatin1Char('/'),-1)!=QStringLiteral("KisToolBrush"))
            return false;
        auto *provider=resources();
        if(provider && (provider->eraserMode() ||
                        provider->currentCompositeOp()==COMPOSITE_ERASE))return slot==1;
        if(slot==1)return false;
        const bool blending=provider && capabilities(provider->currentPreset()).blend;
        return slot==(blending?2:0);
    }

    bool activateCloneBrush()
    {
        const QPointer<KritaMobileBrushWorkspace> self(this);
        const QPointer<KisCanvasResourceProvider> provider(resources());
        if(!provider)return false;
        auto preset=provider->currentPreset();
        if(!preset || preset->paintOp().id()!=QStringLiteral("duplicate")) {
            preset.clear();
            auto *source=model();
            for(int row=0;row<source->rowCount();++row) {
                auto candidate=source->resourceForIndex(source->index(row,0))
                                     .dynamicCast<KisPaintOpPreset>();
                if(candidate && candidate->valid() &&
                   candidate->paintOp().id()==QStringLiteral("duplicate")) {
                    preset=candidate;
                    break;
                }
            }
            if(!preset)return false;
        }
        const MobileEngineBridge engine=m_engine;
        engine.freehandBrush();
        if(!self || !provider || resources()!=provider)return false;
        if(provider->currentPreset()!=preset && !setNativePreset(preset))return false;
        if(!self || !provider || resources()!=provider)return false;
        setEraser(false);
        if(!self)return false;
        m_slot=0;
        m_hasSelectedMode=true;
        refresh();
        return self && provider && resources()==provider && provider->currentPreset() &&
               provider->currentPreset()->paintOp().id()==QStringLiteral("duplicate");
    }

    bool activateTemporaryEraser()
    {
        const QPointer<KritaMobileBrushWorkspace> self(this);
    const QPointer<KisCanvasResourceProvider> provider(resources());
    if(!provider)return false;
    auto preset=findPreset(1);
        if(!preset || !capabilities(preset).eraser)preset=firstPresetFor(1);
        if(!self || !provider || resources()!=provider || !preset || !preset->valid() || !preset->settings() || !capabilities(preset).eraser)return false;
        auto temporary=preset->clone().dynamicCast<KisPaintOpPreset>();
        if(!temporary || !temporary->valid() || !temporary->settings())return false;
        temporary->settings()->setProperty(QStringLiteral("MobileStudio/temporaryVolumeBrush"),true);
        if(!self || !provider || resources()!=provider)return false;
    const MobileEngineBridge engine=m_engine;
    engine.freehandBrush();
    if(!self || !provider || resources()!=provider || !setNativePreset(temporary))return false;
    if(!self || !provider || resources()!=provider)return false;
        setEraser(true);
    if(!self || !provider || resources()!=provider)return false;
    refresh();
    return self && provider && resources()==provider && provider->currentPreset()==temporary && provider->eraserMode();
    }
    bool activateTemporaryBlur()
    {
        auto *source=model();
        for(int row=0;row<source->rowCount();++row) {
            auto preset=source->resourceForIndex(source->index(row,0)).dynamicCast<KisPaintOpPreset>();
            if(!preset || !preset->valid() || !preset->settings() || !blurFilter(preset->settings()))continue;
      const QPointer<KritaMobileBrushWorkspace> self(this);
      const QPointer<KisCanvasResourceProvider> provider(resources());
      if(!provider)return false;
            // A private clone prevents temporary size changes from altering
            // the saved filter brush or the remembered Blend slot.
      if(!self || !provider || resources()!=provider)return false;
            auto temporary=preset->clone().dynamicCast<KisPaintOpPreset>();
            if(!temporary || !temporary->valid() || !temporary->settings())return false;
            temporary->settings()->setProperty(QStringLiteral("MobileStudio/temporaryVolumeBrush"),true);
            m_engine.freehandBrush();
            if(!self || !provider || resources()!=provider || !setNativePreset(temporary))return false;
      if(!self || !provider || resources()!=provider)return false;
            setEraser(false);
      if(!self || !provider || resources()!=provider)return false;
      refresh();
      return self && provider && resources()==provider && provider->currentPreset()==temporary && !provider->eraserMode();
        }
        return false;
    }
    void activateMode(int slot) { switchMode(slot); }
    // Prepare the native catalogue while Home is idle, before the first
    // document/menu competes for the GUI thread. Stop when Home is hidden.
    static void warmCatalogOnHome(QWidget *home)
    {
        if(!home)return;
        auto *timer=new QTimer(home);
        timer->setInterval(16);
        connect(timer,&QTimer::timeout,home,[home=QPointer<QWidget>(home),timer,row=0]() mutable {
            if(!home || !home->isVisible()) {timer->stop();timer->deleteLater();return;}
            if(QGuiApplication::applicationState()!=Qt::ApplicationActive)return;
            auto *source=sharedPresetModel();
            QElapsedTimer budget;budget.start();
            while(row<source->rowCount()) {
                const int current=row++;
                const QString digest=source->index(current,KisAbstractResourceModel::MD5).data().toString();
                int flags;
                if(!source->index(current,KisAbstractResourceModel::Dirty).data().toBool() &&
                   !MobileBrushCapabilityCache::store().lookup(digest,flags)) {
                    const auto preset=source->resourceForIndex(source->index(current,0)).dynamicCast<KisPaintOpPreset>();
                    const auto available=capabilities(preset);
                    if(preset && preset->valid() && preset->settings())
                        MobileBrushCapabilityCache::store().insert(digest,available.flags());
                }
                if(current<48)source->index(current,KisAbstractResourceModel::Thumbnail).data();
                if(budget.elapsed()>=4)return;
            }
            MobileBrushCapabilityCache::store().flush();
            timer->stop();timer->deleteLater();
        });
        QTimer::singleShot(500,timer,[timer]() {timer->start();});
    }
    void warmBrushCatalog()
    {
        if(m_catalogWarm)return;
        m_catalogWarm=new QTimer(this);m_catalogWarm->setInterval(16);
        connect(m_catalogWarm,&QTimer::timeout,this,[this]() {
            if(QGuiApplication::applicationState()!=Qt::ApplicationActive)return;
            const QPointer<KritaMobileBrushWorkspace> alive(this);
            const QPointer<KisResourceModel> source=model();QElapsedTimer budget;budget.start();
            while(m_catalogWarmRow<source->rowCount()) {
                cachedCapabilities(m_catalogWarmRow++);
                if(!alive || !source)return;
                if(budget.elapsed()>=4)return;
            }
            m_catalogWarm->stop();MobileBrushCapabilityCache::store().flush();
        });
        QTimer::singleShot(250,m_catalogWarm,[this]() {m_catalogWarm->start();});
    }
    void browsePresets(int slot,QAction *action,QWidget *opener=nullptr) {openPresetBrowser(slot,action,opener);}
    void dismissPresetBrowser() {if(m_presetBrowser)m_presetBrowser->close();}

    void setSliderVisibility(bool size,bool opacity)
    {
        m_size->setVisible(size && !m_adaptiveSize);
        if(m_adaptiveSize)m_adaptiveSize->setVisible(size);
        m_opacity->setVisible(opacity);
    }

    void refresh()
    {
        auto *provider=resources();
        if(!provider)return;
        m_syncing=true;
        if(m_adaptiveSize) {
            MobileToolParameter tool;
            if(toolParameter && toolParameter(QStringLiteral("size"),tool))
                m_adaptiveSize->configureParameter(tool.label,tool.unit,tool.low,tool.high,tool.value,tool.cubic,
                    tool.source && tool.source->isEnabled(),tool.source);
            else m_adaptiveSize->configureParameter(i18n("Size"),QStringLiteral("px"),.01,
                KisImageConfig(true).maxBrushSize(),provider->size(),true,true,provider);
        }
        for(const auto &role:{QStringLiteral("size"),QStringLiteral("opacity")}) {
            const bool size=role==QStringLiteral("size");auto *slider=size?m_size:m_opacity;
            MobileToolParameter tool;
            if(toolParameter && toolParameter(role,tool)) {
                const qreal scale=tool.unit==QStringLiteral("percent")?100:1;
                slider->setEnabled(tool.source && tool.source->isEnabled());
                slider->setRange(tool.low*scale,tool.high*scale,2);slider->setValue(tool.value*scale);
                slider->setPrefix(tool.label+QStringLiteral(": "));slider->setSuffix(tool.unit==QStringLiteral("percent")?QStringLiteral("%"):tool.unit);
                slider->setExponentRatio(tool.cubic?3:1);
            } else {
                slider->setEnabled(true);slider->setRange(size?.01:0,size?KisImageConfig(true).maxBrushSize():100,size?2:0);
                slider->setPrefix(size?i18n("Size: "):i18n("Opacity: "));slider->setSuffix(size?i18n(" px"):QStringLiteral("%"));
                slider->setExponentRatio(size?3:1);slider->setValue(size?provider->size():provider->opacity()*100.0);
            }
        }
        if(m_flow) {
            m_flow->setVisible(supportsFlow(provider->currentPreset()));
            m_flow->setValue(provider->flow()*100.0);
        }
        if(m_angle) {
            const auto preset=provider->currentPreset();
            const auto settings=preset?preset->settings():KisPaintOpSettingsSP{};
            const bool tip=settings && !settings->getString(QStringLiteral("brush_definition")).isEmpty();
            const bool smudge=isSmudge(preset) && !provider->eraserMode();
            m_angle->setVisible(tip);
            if(tip)m_angle->setValue(std::remainder(settings->paintOpAngle(),360.0));
            m_smudgeStrength->setVisible(smudge);
            m_sampleLayers->setVisible(smudge);
            const bool dulling=smudge && settings->getInt(QStringLiteral("SmudgeRateMode"))==1;
            m_smudgeRadius->setVisible(dulling);
            if(smudge) {
                m_smudgeStrength->setValue(settings->getBool(QStringLiteral("PressureSmudgeRate"))?
                    settings->getDouble(QStringLiteral("SmudgeRateValue"),1)*100:100);
                m_sampleLayers->setChecked(settings->getBool(QStringLiteral("MergedPaint")));
            }
            if(dulling) {
                m_smudgeRadius->setRange(0,settings->getBool(QStringLiteral("SmudgeRateUseNewEngine"))?100:300,0);
                const double scale=settings->getInt(QStringLiteral("SmudgeRadiusVersion"),1)<2?1:100;
                m_smudgeRadius->setValue(settings->getBool(QStringLiteral("PressureSmudgeRadius"))?
                    settings->getDouble(QStringLiteral("SmudgeRadiusValue"))*scale:0);
            }
        }
        if(m_blurAmount) {
            const auto preset=provider->currentPreset();
            const auto settings=preset?preset->settings():KisPaintOpSettingsSP{};
            const auto filter=blurFilter(settings);
            const QString id=filter?filter->id():QString();
            const bool gaussian=id==QStringLiteral("gaussian blur");
            const bool basic=id==QStringLiteral("blur");
            const bool motion=id==QStringLiteral("motion blur");
            m_blurAmount->setVisible(gaussian || basic || motion);
            m_blurAngle->setVisible(motion);
            m_accumulateBlur->setVisible(bool(filter));
            if(filter)m_accumulateBlur->setChecked(settings->getBool(QStringLiteral("Filter/smudgeMode")));
            if(gaussian || basic || motion) {
                const auto config=blurConfiguration(settings,filter);
                if(config) {
                    const auto key=gaussian?QStringLiteral("horizRadius"):
                                   basic?QStringLiteral("halfWidth"):QStringLiteral("blurLength");
                    const auto amount=config->getDouble(key,5);
                    m_blurAmount->setPrefix(motion?i18n("Blur length: "):i18n("Blur radius: "));
                    m_blurAmount->setRange(0,qMax(100.0,amount),gaussian?1:0);
                    m_blurAmount->setValue(amount);
                    if(motion)m_blurAngle->setValue(config->getDouble(QStringLiteral("blurAngle")));
                }
            }
        }
        if(m_composite) {
            auto *view=m_engine.manager();
            const auto node=view?view->activeNode():KisNodeSP();
            const auto *space=node?node->colorSpace():nullptr;
            const bool eraser=provider->eraserMode();
            const QString mode=provider->currentCompositeOp();
            // Registry category walks and widget relayout are only needed
            // when the active layer's color space or brush mode changes.
            if(space!=m_compositeSpace || eraser!=m_compositeEraser ||
               mode!=m_compositeMode) {
                m_compositeSpace=space;
                m_compositeEraser=eraser;
                m_compositeMode=mode;
                const auto &registry=KoCompositeOpRegistry::instance();
                const bool available=space && !registry.getCompositeOps(space).isEmpty();
                m_composite->setVisible(available && !eraser);
                const QString name=registry.getCompositeOpDisplayName(mode);
                m_composite->setText(i18n("Blending mode: %1").arg(
                    name.isEmpty()?i18n("Normal"):name));
            }
        }
        if(m_presetName) {
            const auto preset=provider->currentPreset();
            m_presetName->setPreset(preset?preset->name():i18n("Current brush"));
        }
        m_syncing=false;
        for(int i=0;i<3;++i)
            if(m_modes[i])m_modes[i]->setChecked(m_hasSelectedMode && m_slot==i);
    }

protected:
    void showEvent(QShowEvent *event) override
    {
        QFrame::showEvent(event);
        if(m_refresh)m_refresh->start();
        refresh();
    }

    void hideEvent(QHideEvent *event) override
    {
        if(m_refresh)m_refresh->stop();
        QFrame::hideEvent(event);
    }

private:
    static void styleBrushSlider(KisDoubleSliderSpinBox *slider)
    {
        slider->setButtonSymbols(QAbstractSpinBox::NoButtons);
        slider->setMinimumHeight(44);
        QPalette colors=slider->palette();
        colors.setColor(QPalette::Base,QColor("#30323b"));
        colors.setColor(QPalette::Highlight,QColor("#32617a"));
        colors.setColor(QPalette::Text,QColor("#f1f2f5"));
        colors.setColor(QPalette::HighlightedText,Qt::white);
        slider->setPalette(colors);
    }

    // Match Layers' Favorites-first, categorized native composite picker.
    // Only apply an operation if this is still the same active canvas.
    void openBrushBlendModes()
    {
        auto *provider=resources();
        auto *view=m_engine.manager();
        const auto node=view?view->activeNode():KisNodeSP();
        const auto *space=node?node->colorSpace():nullptr;
        if(!provider || provider->eraserMode() || !space)return;
        const auto &registry=KoCompositeOpRegistry::instance();
        const auto modes=registry.getCompositeOps(space);
        if(modes.isEmpty())return;
        const KisImageSP original=view->image().toStrongRef();
        if(!original)return;
        if(MobileTransientPanel::closeForAnchor(parentWidget(),m_composite))return;
        auto *panel=new MobileTransientPanel(parentWidget());
        panel->setAccessibleName(i18n("Brush blending mode"));
        panel->setObjectName(QStringLiteral("mobileBrushComposite"));
        auto *layout=new QVBoxLayout(panel);
        auto *tree=new QTreeWidget(panel);
        tree->setHeaderHidden(true);
        MobileTouchScroll::configureList(tree);
        layout->addWidget(tree);
        const QString current=provider->currentCompositeOp();
        const auto addMode=[&](QTreeWidgetItem *parent,const KoID &mode) {
            auto *item=new QTreeWidgetItem(parent,{mode.name()});
            item->setData(0,Qt::UserRole,mode.id());
            if(mode.id()==current)item->setCheckState(0,Qt::Checked);
            item->setFlags(item->flags() & ~Qt::ItemIsUserCheckable);
        };
        auto *favorites=new QTreeWidgetItem(tree,{i18n("Favorites")});
        for(const auto &id:{COMPOSITE_OVER,COMPOSITE_MULT,COMPOSITE_OVERLAY,
                            COMPOSITE_SCREEN,COMPOSITE_ERASE,COMPOSITE_DARKEN,
                            COMPOSITE_LIGHTEN,COMPOSITE_DODGE,COMPOSITE_BURN}) {
            for(const auto &mode:modes)
                if(mode.id()==id) {addMode(favorites,mode);break;}
        }
        favorites->setExpanded(true);
        for(const auto &category:registry.getCategories()) {
            const auto categoryModes=registry.getCompositeOps(category,space);
            if(categoryModes.isEmpty())continue;
            auto *entry=new QTreeWidgetItem(tree,{category.name()});
            for(const auto &mode:categoryModes)addMode(entry,mode);
        }
        connect(tree,&QTreeWidget::itemClicked,this,
                [this,panel,view,provider,space,original](QTreeWidgetItem *item,int) {
            const QString id=item->data(0,Qt::UserRole).toString();
            if(id.isEmpty()) {item->setExpanded(!item->isExpanded());return;}
            panel->close();
            auto *now=m_engine.manager();
            if(now!=view || !now || now->image().toStrongRef()!=original ||
               resources()!=provider || provider->eraserMode() ||
               !now->activeNode() || now->activeNode()->colorSpace()!=space)return;
            if(space->compositeOp(id)) {
                provider->setCurrentCompositeOp(id);
                refresh();
            }
        });
        panel->anchorTo(m_composite,QSize(300,365));
        panel->present();
    }

    static QString displayPresetName(QString name)
    {
        static const QRegularExpression categoryPrefix(QStringLiteral(R"(^[a-z]\)\s+)"));
        return name.remove(categoryPrefix);
    }

    class PresetLabel final : public QLabel
    {
    public:
        explicit PresetLabel(QWidget *parent) : QLabel(parent)
        {
            setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
            setContentsMargins(5,3,5,3);
            setStyleSheet(QStringLiteral(
                "background:#252529;color:#f4f4f5;font-size:14px;"));
        }

        void setPreset(const QString &name)
        {
            if(m_name==name)return;
            m_name=name;
            setAccessibleName(name);
            setToolTip(name);
            fit();
        }

    protected:
        void resizeEvent(QResizeEvent *event) override
        {
            QLabel::resizeEvent(event);
            fit();
        }

    private:
        void fit()
        {
            setText(fontMetrics().elidedText(displayPresetName(m_name),
                Qt::ElideRight,qMax(0,contentsRect().width())));
        }

        QString m_name;
    };

    class PresetRow final : public QStyledItemDelegate
    {
    public:
        PresetRow(QListView *view,std::function<void(const QString &)> onFavorite,
                  std::function<void(const QModelIndex &)> onMenu)
            : QStyledItemDelegate(view),m_view(view),m_onFavorite(std::move(onFavorite)),
              m_onMenu(std::move(onMenu)),
              m_favorites(QSettings().value(
                  QStringLiteral("MobileStudio/brushFavorites")).toStringList()) {}

        QSize sizeHint(const QStyleOptionViewItem &,const QModelIndex &) const override
        {
            return m_view->property("mobileBrushGrid").toBool()?QSize(104,128):QSize(1,58);
        }

        void paint(QPainter *painter,const QStyleOptionViewItem &option,
                   const QModelIndex &index) const override
        {
            painter->save();
            painter->setRenderHint(QPainter::Antialiasing);
            const QRect row=option.rect.adjusted(3,2,-3,-2);
            if(option.state & QStyle::State_Selected) {
                painter->setPen(Qt::NoPen);
                painter->setBrush(QColor("#394459"));
                painter->drawRoundedRect(row,8,8);
            }

            const bool grid=m_view->property("mobileBrushGrid").toBool();
            const int side=grid?qMin(row.width()-8,row.height()-28):42;
            const QRect preview(grid?row.center().x()-side/2:row.left()+5,
                                grid?row.top()+3:row.center().y()-21,side,side);
            QPainterPath clip;
            clip.addRoundedRect(preview,7,7);
            painter->save();
            painter->setClipPath(clip);
            painter->fillRect(preview,QColor("#363942"));
            painter->drawPixmap(preview,index.data(Qt::DecorationRole).value<QIcon>().pixmap(QSize(qMax(64,side),qMax(64,side))));
            painter->restore();

            const QRect star=starArea(option.rect);
            const QRect caption=grid?QRect(row.left()+3,preview.bottom()+3,row.width()-6,22):
                QRect(preview.right()+10,row.top(),qMax(0,star.left()-preview.right()-12),row.height());
            QFont font=option.font;
            font.setPixelSize(14);
            painter->setFont(font);
            painter->setPen(QColor("#f1f2f5"));
            painter->drawText(caption,Qt::AlignVCenter|(grid?Qt::AlignHCenter:Qt::AlignLeft),
                painter->fontMetrics().elidedText(index.data().toString(),Qt::ElideRight,caption.width()));

            const bool favorite=m_favorites.contains(resourceName(index));
            font.setPixelSize(21);
            painter->setFont(font);
            painter->setPen(favorite?QColor("#ffd478"):QColor("#9da4b3"));
            painter->drawText(star,Qt::AlignCenter,favorite?QStringLiteral("★"):QStringLiteral("☆"));
            painter->setPen(Qt::NoPen);
            painter->setBrush(QColor("#c6ccd7"));
            const QPoint center=menuArea(option.rect).center();
            for(int offset:{-6,0,6})painter->drawEllipse(center+QPoint(0,offset),2,2);
            painter->restore();
        }

        bool editorEvent(QEvent *event,QAbstractItemModel *,const QStyleOptionViewItem &option,
                         const QModelIndex &index) override
        {
            if(event->type()!=QEvent::MouseButtonRelease)return false;
            auto *mouse=static_cast<QMouseEvent*>(event);
            if(mouse->button()!=Qt::LeftButton)return false;
            const bool menu=menuArea(option.rect).contains(mouse->pos());
            if(!menu && !starArea(option.rect).contains(mouse->pos()))return false;
            m_view->setProperty("_mobilePresetActionTap",true);
            if(menu) {
                const QPersistentModelIndex row(index);
                QTimer::singleShot(0,this,[this,row]() {if(row.isValid())m_onMenu(row);});
            } else {
                m_onFavorite(resourceName(index));
                m_favorites=QSettings().value(
                    QStringLiteral("MobileStudio/brushFavorites")).toStringList();
                m_view->viewport()->update();
            }
            QTimer::singleShot(0,m_view,[view=m_view]() {
                view->setProperty("_mobilePresetActionTap",false);
            });
            return true;
        }

    private:
        QRect menuArea(const QRect &row) const
        {
            return m_view->property("mobileBrushGrid").toBool()?
                QRect(row.right()-31,row.top(),32,38):QRect(row.right()-43,row.top(),44,row.height());
        }
        QRect starArea(const QRect &row) const
        {
            return m_view->property("mobileBrushGrid").toBool()?
                QRect(row.left(),row.top(),32,38):menuArea(row).translated(-44,0);
        }

        static QString resourceName(const QModelIndex &index)
        {
            const auto *proxy=qobject_cast<const QSortFilterProxyModel*>(index.model());
            const auto source=proxy?proxy->mapToSource(index):index;
            return source.sibling(source.row(),KisAbstractResourceModel::Name).data().toString();
        }

        QListView *m_view;
        std::function<void(const QString &)> m_onFavorite;
        std::function<void(const QModelIndex &)> m_onMenu;
        QStringList m_favorites;
    };

    static bool supportsFlow(const KisPaintOpPresetSP &preset)
    {
        return preset && (preset->paintOp().id()==QStringLiteral("paintbrush") || isSmudge(preset));
    }

    static bool isSmudge(const KisPaintOpPresetSP &preset)
    {
        return preset && preset->paintOp().id()==QStringLiteral("colorsmudge");
    }

    void setDetailsExpanded(bool expanded)
    {
        m_detailsExpanded=expanded;
        if(m_controls)m_controls->setVisible(expanded);
        if(m_detailToggle)m_detailToggle->setText(
            expanded?QStringLiteral("−"):QStringLiteral("+"));
        QSettings().setValue(
            QStringLiteral("MobileStudio/brushDetailsExpanded"),expanded);
    }
    static KisFilterSP blurFilter(const KisPaintOpSettingsSP &settings)
    {
        if(!settings || settings->getString(QStringLiteral("paintop"))!=QStringLiteral("filter"))return {};
        const auto filter=KisFilterRegistry::instance()->get(settings->getString(QStringLiteral("Filter/id")));
        return filter && filter->supportsPainting() && filter->menuCategory()==FiltersCategoryBlurId?
            filter:KisFilterSP{};
    }

    static KisFilterConfigurationSP blurConfiguration(const KisPaintOpSettingsSP &settings,
                                                      const KisFilterSP &filter)
    {
        if(!filter)return {};
        auto config=filter->defaultConfiguration(settings->resourcesInterface());
        config->fromXML(settings->getString(QStringLiteral("Filter/configuration")),false);
        return config;
    }

    struct PresetCapabilities {
        bool paint=false;
        bool eraser=false;
        bool blend=false;
        bool convertible=false;

        int flags() const {return int(paint)|(int(eraser)<<1)|(int(blend)<<2)|(int(convertible)<<3);}
        static PresetCapabilities fromFlags(int value) {return {bool(value&1),bool(value&2),bool(value&4),bool(value&8)};}
        bool supports(int slot) const
        {
            if(slot==0)return paint;
            if(slot==1)return paint || eraser;
            return blend || convertible;
        }
    };

    static PresetCapabilities capabilities(const KisPaintOpPresetSP &preset)
    {
        if(!preset || !preset->valid() || !preset->settings())return {};
        const auto settings=preset->settings();
        const QString engine=preset->paintOp().id();
        const bool eraser=settings->getString(QStringLiteral("CompositeOp"))==COMPOSITE_ERASE;
        const bool smudgeOnly=isSmudge(preset) &&
            (!settings->getBool(QStringLiteral("PressureColorRate")) ||
             settings->getDouble(QStringLiteral("ColorRateValue"),1.0)<=0.0);
        const bool samplesCanvas=
            (engine==QStringLiteral("gridbrush") &&
             settings->getBool(QStringLiteral("ColorOption/sampleInputColor"))) ||
            (engine==QStringLiteral("hairybrush") &&
             settings->getBool(QStringLiteral("HairyInk/enabled")) &&
             settings->getBool(QStringLiteral("HairyInk/soak")));
        const bool effect=engine==QStringLiteral("duplicate") ||
                          engine==QStringLiteral("filter") ||
                          engine==QStringLiteral("deform");
        const bool paint=!eraser && !smudgeOnly && !samplesCanvas && !effect;
        const bool blur=bool(blurFilter(settings));
        return {paint,eraser && !effect,!eraser && (smudgeOnly || samplesCanvas || blur),
                paint && !settings->getString(QStringLiteral("brush_definition")).isEmpty()};
    }

    static int paintingFamily(const QString &name)
    {
        const QString text=displayPresetName(name).toLower();
        if(text.contains(QStringLiteral("basic")) &&
           !text.contains(QStringLiteral("water")))return 9;
        if(text.contains(QStringLiteral("watercolor")) || text.contains(QStringLiteral("waterc")))return 14;
        if(text.contains(QStringLiteral("airbrush")))return 15;
        if(text.contains(QStringLiteral("pencil")) || text.contains(QStringLiteral("chalk")) ||
           text.contains(QStringLiteral("charcoal")) || text.contains(QStringLiteral("pastel")))return 10;
        if(text.contains(QStringLiteral("ink")) || text.contains(QStringLiteral("pen")) ||
           text.contains(QStringLiteral("marker")))return 11;
        if(text.contains(QStringLiteral("texture")) || text.contains(QStringLiteral("stamp")) ||
           text.contains(QStringLiteral("pattern")) || text.contains(QStringLiteral("spray")))return 12;
        return 13;
    }

    static QList<QPair<int,QString>> brushFamilies()
    {
        return {{9,i18n("Basic")},{10,i18n("Sketch")},{11,i18n("Inking")},
                {13,i18n("Painting")},{14,i18n("Watercolor")},{15,i18n("Airbrush")},
                {12,i18n("Texture")}};
    }

    static QString familyAssignment(int family)
    {
        return QStringLiteral("family/%1").arg(family);
    }

    static bool isFamilyAssignment(const QString &assignment)
    {
        for(const auto &family:brushFamilies())
            if(assignment==familyAssignment(family.first))return true;
        return false;
    }

    static QString presetCategoryKey(int id)
    {
        return QStringLiteral("MobileStudio/brushCategory/%1").arg(id);
    }

    static QStringList customCategories()
    {
        return QSettings().value(QStringLiteral("MobileStudio/brushCategories")).toStringList();
    }

    void openAdvancedBrushSettings()
    {
        const auto view=MobileViewIdentityGuard::uniqueActive(m_engine.openDocuments());
        QTimer::singleShot(0,this,[this,view]() {
            if(!view || view!=MobileViewIdentityGuard::uniqueActive(m_engine.openDocuments()))return;
            auto *manager=m_engine.manager();
            if(manager && manager->paintOpBox() && resources() && resources()->currentPreset())
                QMetaObject::invokeMethod(manager->paintOpBox(),"togglePresetEditor",Qt::DirectConnection);
        });
    }

    static constexpr int importCategory=-7;

    int importBrushPresets(QWidget *owner)
    {
        const QPointer<KritaMobileBrushWorkspace> self(this);
        KoFileDialog picker(owner,KoFileDialog::ImportFiles,QStringLiteral("MobileBrushImport"));
        picker.setCaption(i18n("Import Krita brush presets"));
        // Android providers commonly label .kpp files as generic binary.
        picker.setNameFilter(i18n("All files (*)"));
        const auto paths=picker.filenames();
        if(!self || paths.isEmpty())return -1;

        QSettings settings;
        const QString key=QStringLiteral("MobileStudio/importedBrushPresetIds");
        QStringList imported=settings.value(key).toStringList();
        int count=0;
        for(const auto &path:paths) {
            QFile file(path);
            QString name=QFileInfo(path).fileName();
            if(path.startsWith(QStringLiteral("content://"))) {
                const auto uri=QAndroidJniObject::fromString(path);
                const auto display=QAndroidJniObject::callStaticObjectMethod(
                    "org/krita/android/MainActivity","tabletProjectName",
                    "(Ljava/lang/String;)Ljava/lang/String;",uri.object<jstring>());
                if(display.isValid() && !display.toString().isEmpty())
                    name=QFileInfo(display.toString()).fileName();
            }
            if(!name.endsWith(QStringLiteral(".kpp"),Qt::CaseInsensitive) ||
               !file.open(QIODevice::ReadOnly))continue;
            constexpr qint64 maxPresetBytes=32*1024*1024;
            QByteArray data=file.read(maxPresetBytes+1);
            if(data.isEmpty() || data.size()>maxPresetBytes)continue;
            QBuffer buffer(&data);
            buffer.open(QIODevice::ReadOnly);
            const auto preset=model()->importResource(name,&buffer,false);
            if(!self)return count;
            if(!preset)continue;
            const auto id=QString::number(preset->resourceId());
            if(!imported.contains(id))imported.append(id);
            ++count;
        }
        if(count)settings.setValue(key,imported);
        return count;
    }

    class PresetFilter final : public QSortFilterProxyModel
    {
    public:
        PresetFilter(KritaMobileBrushWorkspace *owner,KisResourceModel *source,int slot,QObject *parent)
            : QSortFilterProxyModel(parent),m_owner(owner),m_source(source),m_slot(slot)
        {
            reloadPersonalLists();
            m_scan.setSingleShot(true);
            connect(&m_scan,&QTimer::timeout,this,[this]() {scanBatch();});
        }

        std::function<void()> onScanProgress;
        bool scanning() const {return !m_pending.isEmpty();}

        void attach()
        {
            setSourceModel(m_source);
            sort(KisAbstractResourceModel::Name);
        }

        void setCategory(int category,const QString &custom={})
        {
            if(m_category==category && m_custom==custom)return;
            m_category=category;
            m_custom=custom;
            m_pending.clear();
            invalidate();
            sort(KisAbstractResourceModel::Name);
        }

        void reloadPersonalLists()
        {
            const QSettings settings;
            m_assignments.clear();
            m_imported=settings.value(QStringLiteral("MobileStudio/importedBrushPresetIds")).toStringList();
            m_favorites=settings.value(
                QStringLiteral("MobileStudio/brushFavorites")).toStringList();
            m_recent=settings.value(
                QStringLiteral("MobileStudio/brushRecent%1").arg(m_slot)).toStringList();
            invalidate();
            sort(KisAbstractResourceModel::Name);
        }

        void refreshRecent()
        {
            const auto recent=QSettings().value(
                QStringLiteral("MobileStudio/brushRecent%1").arg(m_slot)).toStringList();
            if(recent==m_recent)return;
            m_recent=recent;
            if(m_category==-5)invalidate();
        }

        void setSearch(const QString &search)
        {
            m_search=search.trimmed();
            m_pending.clear();
            invalidateFilter();
        }

        QVariant data(const QModelIndex &index,int role) const override
        {
            if(role==Qt::DecorationRole && index.isValid()) {
                const auto source=mapToSource(index);
                const auto thumbnail=source.sibling(source.row(),KisAbstractResourceModel::Thumbnail)
                    .data(Qt::DecorationRole).value<QImage>();
                if(thumbnail.isNull())return {};
                // Image cacheKey changes when the underlying thumbnail
                // changes. Use Qt's bounded, shared pixmap cache instead of
                // rescaling the same resource on every item repaint.
                const QString cacheKey=QStringLiteral("mobile-preset-thumb-56-%1")
                    .arg(thumbnail.cacheKey());
                QPixmap scaled;
                if(!QPixmapCache::find(cacheKey,&scaled)) {
                    scaled=QPixmap::fromImage(thumbnail.scaled(
                        QSize(56,56),Qt::KeepAspectRatio,Qt::SmoothTransformation));
                    QPixmapCache::insert(cacheKey,scaled);
                }
                return QIcon(scaled);
            }
            const auto value=QSortFilterProxyModel::data(index,role);
            if(index.column()==KisAbstractResourceModel::Name && role==Qt::DisplayRole)
                return displayPresetName(value.toString());
            return value;
        }

    protected:
        bool lessThan(const QModelIndex &left,const QModelIndex &right) const override
        {
            const QStringList *order=m_category==-5?&m_recent:
                                     m_category==-4?&m_favorites:nullptr;
            if(order || m_category==-1) {
                const QString a=left.sibling(left.row(),KisAbstractResourceModel::Name).data().toString();
                const QString b=right.sibling(right.row(),KisAbstractResourceModel::Name).data().toString();
                if(order) {
                    const int ia=order->indexOf(a),ib=order->indexOf(b);
                    if(ia>=0 && ib>=0 && ia!=ib)return ia<ib;
                } else {
                    const int ia=paintingFamily(a),ib=paintingFamily(b);
                    if(ia!=ib)return ia<ib;
                }
            }
            return QSortFilterProxyModel::lessThan(left,right);
        }

        bool filterAcceptsRow(int row,const QModelIndex &parent) const override
        {
            if(!m_source)return false;
            const QString name=m_source->index(row,KisAbstractResourceModel::Name,parent)
                .data().toString();
            if(!name.contains(m_search,Qt::CaseInsensitive))return false;
            if(m_category==-4 && !m_favorites.contains(name))return false;
            if(m_category==-5 && !m_recent.contains(name))return false;
            if(m_category==importCategory &&
               !m_imported.contains(m_source->index(row,KisAbstractResourceModel::Id,parent).data().toString()))
                return false;
            const auto assignment=(m_category>=9 || !m_custom.isEmpty())?categoryAssignment(row):QString();
            if(!m_custom.isEmpty() && assignment!=m_custom)return false;
            if(m_category>=9) {
                if(!assignment.isEmpty() && assignment!=familyAssignment(m_category))return false;
                if(assignment.isEmpty() && paintingFamily(name)!=m_category)return false;
            }
            if(!m_owner)return false;
            const auto idIndex=m_source->index(row,KisAbstractResourceModel::Id,parent);
            const int id=idIndex.data().toInt();
            PresetCapabilities available;
            if(!m_owner->knownCapabilities(row,available)) {
                m_pending.insert(id,QPersistentModelIndex(idIndex));
                if(!m_scan.isActive())m_scan.start(1);
                return false;
            }
            if(!available.supports(m_slot))return false;
            if(m_category==1)return available.eraser;
            if(m_category==2)return available.blend;
            if(m_slot==2 && m_category>=9 && assignment.isEmpty())return available.convertible;
            return true;
        }

    private:
        QString categoryAssignment(int row) const
        {
            const int id=m_source->index(row,KisAbstractResourceModel::Id).data().toInt();
            auto it=m_assignments.constFind(id);
            if(it!=m_assignments.cend())return it.value();
            return m_assignments.insert(id,QSettings().value(presetCategoryKey(id)).toString()).value();
        }

        void scanBatch()
        {
            const auto *panel=qobject_cast<QWidget*>(parent());
            if(!m_owner || !m_source || !panel || !panel->isVisible())return;
            const QPointer<PresetFilter> self(this);
            QElapsedTimer budget;
            budget.start();
            for(int rows=0;rows<24 && !m_pending.isEmpty();++rows) {
                const auto next=m_pending.begin();
                const auto index=next.value();
                m_pending.erase(next);
                if(index.isValid())m_owner->cachedCapabilities(index.row());
                if(!self || !m_owner || !m_source)return;
                if(budget.elapsed()>=6)break;
            }
            invalidateFilter();
            if(!self)return;
            if(!m_pending.isEmpty())m_scan.start(1);
            const auto report=onScanProgress;
            if(report)report();
        }

        QPointer<KritaMobileBrushWorkspace> m_owner;
        QPointer<KisResourceModel> m_source;
        mutable QHash<int,QPersistentModelIndex> m_pending;
        mutable QTimer m_scan;
        int m_category=-1;
        QString m_search,m_custom;
        mutable QHash<int,QString> m_assignments;
        QStringList m_favorites,m_recent,m_imported;
        int m_slot;
    };

    KisCanvasResourceProvider *resources() const
    {
        return m_engine.brushResources();
    }
    static KisResourceModel *sharedPresetModel()
    {
        static QPointer<KisResourceModel> source;
        if(!source)source=new KisResourceModel(ResourceType::PaintOpPresets,QCoreApplication::instance());
        return source;
    }
    KisResourceModel *model()
    {
        if(!m_model) {
            m_model=sharedPresetModel();
            const auto clear=[this]() {
                m_presetCapabilities.clear();
            };
            connect(m_model,&QAbstractItemModel::dataChanged,this,
                    [this](const QModelIndex &first,const QModelIndex &last) {
                for(int row=first.row();row<=last.row();++row)
                    m_presetCapabilities.remove(
                        m_model->index(row,KisAbstractResourceModel::Id).data().toInt());
            });
            connect(m_model,&QAbstractItemModel::modelReset,this,clear);
            connect(m_model,&QAbstractItemModel::rowsRemoved,this,clear);
        }
        return m_model;
    }

    bool knownCapabilities(int row,PresetCapabilities &result)
    {
        auto *source=model();
        const int id=source->index(row,KisAbstractResourceModel::Id).data().toInt();
        const auto found=m_presetCapabilities.constFind(id);
        if(found!=m_presetCapabilities.cend()) {result=found.value();return true;}
        if(source->index(row,KisAbstractResourceModel::Dirty).data().toBool())return false;
        const QString digest=source->index(row,KisAbstractResourceModel::MD5).data().toString();
        int flags;
        if(!MobileBrushCapabilityCache::store().lookup(digest,flags))return false;
        result=PresetCapabilities::fromFlags(flags);m_presetCapabilities.insert(id,result);return true;
    }
    PresetCapabilities cachedCapabilities(int row)
    {
        const QPointer<KritaMobileBrushWorkspace> self(this);
        auto *source=model();
        const QPersistentModelIndex index(source->index(row,KisAbstractResourceModel::Id));
        if(!index.isValid())return {};
        const int id=index.data().toInt();
        PresetCapabilities known;if(knownCapabilities(row,known))return known;
        const auto preset=source->resourceForIndex(index).dynamicCast<KisPaintOpPreset>();
        const auto result=capabilities(preset);
        if(preset && preset->valid() && preset->settings() && !source->index(row,KisAbstractResourceModel::Dirty).data().toBool())
            MobileBrushCapabilityCache::store().insert(source->index(row,KisAbstractResourceModel::MD5).data().toString(),result.flags());
        if(self && index.isValid() && index.data().toInt()==id)
            m_presetCapabilities.insert(id,result);
        return result;
    }

    static void rememberPreset(int slot,const KisPaintOpPresetSP &preset)
    {
        QSettings settings;
        const QString key=QStringLiteral("MobilePilot/brushSlot%1").arg(slot);
        settings.setValue(key,preset->name());
        settings.setValue(key+QStringLiteral("ResourceId"),preset->resourceId());
        const QString recentKey=QStringLiteral("MobileStudio/brushRecent%1").arg(slot);
        QStringList recent=settings.value(recentKey).toStringList();
        recent.removeAll(preset->name());
        recent.prepend(preset->name());
        while(recent.size()>16)recent.removeLast();
        settings.setValue(recentKey,recent);
    }

    KisPaintOpPresetSP findPreset(int slot)
    {
        const QSettings settings;
        const QString key=QStringLiteral("MobilePilot/brushSlot%1").arg(slot);
        const QString name=settings.value(key).toString();
        if(slot==2 && m_temporarySmudge && m_smudgeSource && m_smudgeSource->name()==name)return m_temporarySmudge;
        if(name.isEmpty())return {};
        const auto resolve=[this,slot](const KisPaintOpPresetSP &preset) {
            return slot==2 && !capabilities(preset).blend && capabilities(preset).convertible?
                makeBlender(preset,false):preset;
        };
        auto *src=model();
        const int id=settings.value(key+QStringLiteral("ResourceId"),-1).toInt();
        if(id>=0) {
            const auto index=src->indexForResourceId(id);
            if(index.isValid()) {
                auto preset=src->resourceForIndex(index).dynamicCast<KisPaintOpPreset>();
                if(preset && preset->valid() && preset->name()==name)return resolve(preset);
            }
        }
        for(int i=0;i<src->rowCount();++i) {
            if(src->index(i,KisAbstractResourceModel::Name).data().toString()!=name)continue;
            auto preset=src->resourceForIndex(src->index(i,0))
                           .dynamicCast<KisPaintOpPreset>();
            if(preset && preset->valid())
                return resolve(preset);
        }
        return {};
    }
    KisPaintOpPresetSP firstPresetFor(int slot,bool smudgeEngineOnly=false)
    {
        auto *src=model();
        KisPaintOpPresetSP fallback;
        for(int row=0;row<src->rowCount();++row) {
            const auto available=cachedCapabilities(row);
            if(!available.supports(slot) || (slot==2 && !available.blend))continue;
            if(slot==1 && !available.eraser && fallback)continue;
            auto preset=src->resourceForIndex(src->index(row,0)).dynamicCast<KisPaintOpPreset>();
            if(slot==1 && !available.eraser)fallback=preset;
            else if(slot!=2 || !smudgeEngineOnly)return preset;
            else if(isSmudge(preset)) {
                // Use a neutral dulling blender for cross-engine brush tips.
                // Smearing presets may depend on their original specialized tip.
                if(preset->settings()->getInt(QStringLiteral("SmudgeRateMode"),0)==1)return preset;
                if(!fallback)fallback=preset;
            }
        }
        return fallback;
    }
    void setEraser(bool enabled)
    {
        m_engine.setEraser(enabled);
    }
    bool setNativePreset(const KisPaintOpPresetSP &preset)
    {
        if(!preset || m_internalChange)return false;
        const QPointer<KritaMobileBrushWorkspace> self(this);
        const MobileEngineBridge engine=m_engine;
        m_internalChange=true;
        const bool selected=engine.selectBrushPreset(preset);
        if(!self)return false;
        m_internalChange=false;
        return selected;
    }
    void switchMode(int slot)
    {
        const QPointer<KritaMobileBrushWorkspace> self(this);
        const QPointer<KisCanvasResourceProvider> provider(resources());
        if(!provider || slot<0 || slot>2)return;
        // Changing presets never replaces Krita's tool or input manager.
        const MobileEngineBridge engine=m_engine;
        engine.freehandBrush();
        if(!self || !provider || resources()!=provider)return;
        KisPaintOpPresetSP preset=findPreset(slot);
        const auto available=capabilities(preset);
        if(!available.supports(slot) || (slot==2 && !available.blend))preset.clear();
        if(!preset && slot==0 && capabilities(provider->currentPreset()).paint)
            preset=provider->currentPreset();
        if(!preset)preset=firstPresetFor(slot);
        if(slot==2 && !preset)return;
        if(preset && !setNativePreset(preset))return;
        if(!self || !provider || resources()!=provider)return;
        setEraser(slot==1);
        if(!self)return;
        m_slot=slot;
        m_hasSelectedMode=true;
        if(preset)rememberPreset(slot,preset->settings()->getBool(QStringLiteral("MobileStudio/temporarySmudge")) && m_smudgeSource?m_smudgeSource:preset);
        refresh();
    }
    bool usePreset(int slot,const KisPaintOpPresetSP &preset)
    {
        const QPointer<KritaMobileBrushWorkspace> self(this);
        const QPointer<KisCanvasResourceProvider> provider(resources());
        if(!provider)return false;
        const MobileEngineBridge engine=m_engine;
        engine.freehandBrush();
        if(!self || !provider || resources()!=provider || !setNativePreset(preset))return false;
        if(!self || !provider || resources()!=provider)return false;
        setEraser(slot==1);
        if(!self)return false;
        m_slot=slot;
        m_hasSelectedMode=true;
        rememberPreset(slot,preset->settings()->getBool(QStringLiteral("MobileStudio/temporarySmudge")) && m_smudgeSource?m_smudgeSource:preset);
        refresh();
        return bool(self);
    }

    bool savePresetCopy(const KisPaintOpPresetSP &copy,const QString &name)
    {
        copy->setResourceId(-1);
        copy->setVersion(-1);
        copy->setMD5Sum(QString());
        copy->setFilename(QStringLiteral("studio-brush-")+
                          QUuid::createUuid().toString(QUuid::WithoutBraces)+QStringLiteral(".kpp"));
        copy->setName(name);
        return model()->addResourceDeduplicateFileName(copy);
    }

    bool revertPreset(const KisPaintOpPresetSP &preset,const QString &factorySource)
    {
        if(factorySource.isEmpty())return model()->reloadResource(preset);

        const QString filename=MobileFactoryBrushPreset::originalFilename(preset);
        auto original=KisPaintOpPresetSP::create(filename);
        if(factorySource.endsWith(QStringLiteral(".bundle"),Qt::CaseInsensitive)) {
            KoResourceBundle bundle(factorySource);
            if(!bundle.loadResource(original))return false;
        } else {
            QFile file(factorySource);
            if(!file.open(QIODevice::ReadOnly) ||
               !original->loadFromDevice(&file,KisGlobalResourcesInterface::instance()))return false;
        }
        if(!original->valid())return false;

        preset->setSettings(original->settings());
        preset->setImage(original->image());
        preset->setName(original->name());
        return model()->updateResource(preset);
    }

    static void renamePersonalEntries(const QString &oldName,const QString &newName)
    {
        QSettings settings;
        QStringList keys={QStringLiteral("MobileStudio/brushFavorites")};
        for(int slot=0;slot<3;++slot) {
            const QString key=QStringLiteral("MobilePilot/brushSlot%1").arg(slot);
            if(settings.value(key).toString()==oldName) {
                if(newName.isEmpty()) {
                    settings.remove(key);
                    settings.remove(key+QStringLiteral("ResourceId"));
                } else settings.setValue(key,newName);
            }
            keys.append(QStringLiteral("MobileStudio/brushRecent%1").arg(slot));
        }
        for(const auto &key:keys) {
            auto names=settings.value(key).toStringList();
            if(!names.contains(oldName))continue;
            if(newName.isEmpty())names.removeAll(oldName);
            else for(auto &name:names) {
                if(name==oldName)name=newName;
            }
            names.removeDuplicates();
            settings.setValue(key,names);
        }
    }

    void showPresetActions(MobileTransientPanel *drawer,const KisPaintOpPresetSP &preset,
                           std::function<void(const QString &)> refreshList)
    {
        if(!preset || preset->resourceId()<0)return;
        enum Operation { Duplicate, Revert, Rename, Remove, Move };
        const int id=preset->resourceId();
        const QString factory=MobileFactoryBrushPreset::sourcePath(preset);
        const QString title=displayPresetName(preset->name());
        QMenu menu(title);
        menu.addAction(i18n("Duplicate brush"))->setData(Duplicate);
        menu.addAction(factory.isEmpty()?i18n("Revert to saved preset"):
                                        i18n("Restore factory preset"))->setData(Revert);
        if(factory.isEmpty()) {
            menu.addAction(i18n("Move to category…"))->setData(Move);
            menu.addAction(i18n("Rename brush…"))->setData(Rename);
            menu.addAction(i18n("Delete brush…"))->setData(Remove);
        }
        const QPointer<MobileTransientPanel> alive=drawer;
        const QPointer<KritaMobileBrushWorkspace> workspace(this);
        mobileShowActionList(drawer,nullptr,menu,this,[this,alive,workspace,id,title,refreshList](const QVariant &value) {
            if(!alive || !alive->isVisible())return;
            auto *source=model();
            auto preset=source->resourceForId(id).dynamicCast<KisPaintOpPreset>();
            if(!preset)return;
            const QString factory=MobileFactoryBrushPreset::sourcePath(preset);
            const QString oldName=preset->name();
            bool success=false;
            switch(value.toInt()) {
            case Duplicate: {
                bool accepted=false;
                const auto name=QInputDialog::getText(parentWidget(),i18n("Duplicate brush"),i18n("Name"),
                    QLineEdit::Normal,i18n("%1 Copy",title),&accepted).trimmed();
                if(!workspace || !accepted || name.isEmpty())return;
                const auto copy=preset->clone().dynamicCast<KisPaintOpPreset>();
                success=copy && savePresetCopy(copy,name);
                break;
            }
            case Revert:
                if(!factory.isEmpty() && QMessageBox::question(parentWidget(),i18n("Restore factory preset"),
                    i18n("Restore the original settings for “%1”?",title))!=QMessageBox::Yes)return;
                if(!workspace)return;
                success=revertPreset(preset,factory);
                if(success && oldName!=preset->name())renamePersonalEntries(oldName,preset->name());
                break;
            case Rename: {
                if(!factory.isEmpty())return;
                bool accepted=false;
                const auto name=QInputDialog::getText(parentWidget(),i18n("Rename brush"),i18n("Name"),
                    QLineEdit::Normal,oldName,&accepted).trimmed();
                // The modal name editor can close the Android drawing
                // window. Never use parentWidget() or brush workspace
                // state after returning from a destroyed host.
                if(!workspace || !accepted || name.isEmpty() || name==oldName)return;
                success=KisResourceUserOperations::renameResourceWithUserInput(parentWidget(),preset,name);
                if(!workspace)return;
                if(success)renamePersonalEntries(oldName,name);
                break;
            }
            case Move: {
                if(!factory.isEmpty())return;
                QSettings settings;
                const QString key=presetCategoryKey(id);
                QPointer<QDialog> prompt(new QDialog(parentWidget()));
                const auto cleanup=qScopeGuard([&prompt]() {delete prompt.data();});
                auto &dialog=*prompt;
                MobileTouchScroll::styleMenuDialog(dialog,QSize(380,300));
                dialog.setWindowTitle(i18n("Move brush"));
                auto *layout=new QVBoxLayout(&dialog);
                auto *choices=new QListWidget(&dialog);
                choices->setAccessibleName(i18n("Brush category"));
                choices->setStyleSheet(QStringLiteral(
                    "QListWidget{background:#252529;color:#f4f4f5;}"
                    "QListWidget::item{min-height:42px;padding:0 8px;}"
                    "QListWidget::item:selected{background:#3b586f;}"));
                const QString current=settings.value(key).toString();
                const auto addChoice=[choices,&current](const QString &label,const QString &value) {
                    auto *item=new QListWidgetItem(label,choices);
                    item->setData(Qt::UserRole,value);
                    if(value==current)choices->setCurrentItem(item);
                };
                addChoice(i18n("Automatic category"),{});
                for(const auto &family:brushFamilies())
                    addChoice(family.second,familyAssignment(family.first));
                auto names=customCategories();
                for(const auto &name:names)addChoice(name,name);
                auto *createChoice=new QListWidgetItem(i18n("New category…"),choices);
                if(!choices->currentItem())choices->setCurrentRow(0);
                MobileTouchScroll::configureList(choices);
                layout->addWidget(choices,1);
                auto *newName=new QLineEdit(&dialog);
                newName->setPlaceholderText(i18n("Category name"));
                newName->setMinimumHeight(44);
                newName->hide();
                layout->addWidget(newName);
                auto *buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel,&dialog);
                for(auto *button:buttons->buttons())button->setMinimumHeight(44);
                layout->addWidget(buttons);
                connect(choices,&QListWidget::currentItemChanged,&dialog,
                        [newName,createChoice](QListWidgetItem *item) {newName->setVisible(item==createChoice);});
                connect(buttons,&QDialogButtonBox::accepted,&dialog,[&]() {
                    if(choices->currentItem()!=createChoice || !newName->text().trimmed().isEmpty())
                        dialog.accept();
                });
                connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
                dialog.resize(qMin(350,parentWidget()->width()),qMin(470,parentWidget()->height()));
                const int result=dialog.exec();
                if(!workspace || !prompt || result!=QDialog::Accepted ||
                   !choices->currentItem())return;

                const bool create=choices->currentItem()==createChoice;
                QString assignment=choices->currentItem()->data(Qt::UserRole).toString();
                if(create) {
                    assignment=newName->text().trimmed();
                    for(const auto &existing:names) {
                        if(existing.compare(assignment,Qt::CaseInsensitive)==0) {assignment=existing;break;}
                    }
                    for(const auto &family:brushFamilies()) {
                        if(family.second.compare(assignment,Qt::CaseInsensitive)==0) {
                            assignment=familyAssignment(family.first);
                            break;
                        }
                    }
                    if(!isFamilyAssignment(assignment) && !names.contains(assignment)) {
                        names.append(assignment);
                        settings.setValue(QStringLiteral("MobileStudio/brushCategories"),names);
                    }
                }
                if(assignment.isEmpty())settings.remove(key);
                else settings.setValue(key,assignment);
                if(!assignment.isEmpty()) {
                    const QString category=isFamilyAssignment(assignment)?
                        assignment.mid(7):QStringLiteral("custom/%1").arg(assignment);
                    settings.setValue(QStringLiteral("MobileStudio/brushLastCategory/%1").arg(m_browserSlot),category);
                }
                if(alive && alive->isVisible())refreshList(assignment);
                return;
            }
            case Remove: {
                if(!factory.isEmpty() || QMessageBox::question(parentWidget(),i18n("Delete brush"),
                    i18n("Remove “%1” from your presets?",title))!=QMessageBox::Yes)return;
                if(!workspace)return;
                const auto index=source->indexForResourceId(id);
                if(!index.isValid())return;
                success=source->setResourceActive(index,false);
                if(success) {
                    renamePersonalEntries(oldName,{});
                    QSettings().remove(presetCategoryKey(id));
                    if(resources() && resources()->currentPreset() &&
                       resources()->currentPreset()->resourceId()==id) {
                        if(auto fallback=firstPresetFor(m_slot))usePreset(m_slot,fallback);
                    }
                }
                break;
            }
            }
            if(!workspace)return;
            if(!success)QMessageBox::warning(parentWidget(),i18n("Brush presets"),i18n("Could not update “%1”.",title));
            if(!workspace)return;
            if(alive && alive->isVisible())refreshList({});
            refresh();
        });
    }

    KisPaintOpPresetSP makeBlender(const KisPaintOpPresetSP &source,bool persist=true)
    {
        if(!capabilities(source).convertible)return {};
        const auto base=isSmudge(source)?source:firstPresetFor(2,true);
        if(!base)return {};
        auto preset=base->clone().dynamicCast<KisPaintOpPreset>();
        if(!preset)return {};
        auto settings=preset->settings()->clone();
        const auto original=source->settings();
        settings->setProperty(QStringLiteral("brush_definition"),
                              original->getProperty(QStringLiteral("brush_definition")));
        for(const auto &option:{QStringLiteral("Size"),QStringLiteral("Opacity"),
                                QStringLiteral("Rotation"),QStringLiteral("Scatter")}) {
            for(const auto &suffix:{"Sensor","UseCurve","UseSameCurve","Value","curveMode","commonCurve"}) {
                const QString key=option+QString::fromLatin1(suffix);
                QVariant value;
                if(original->getProperty(key,value))settings->setProperty(key,value);
            }
            const QString key=QStringLiteral("Pressure")+option;
            QVariant value;
            if(original->getProperty(key,value))settings->setProperty(key,value);
        }
        settings->setResourcesInterface(original->resourcesInterface());
        settings->setPaintOpSize(original->paintOpSize());
        settings->setProperty(QStringLiteral("CompositeOp"),COMPOSITE_OVER);
        settings->setProperty(QStringLiteral("EraserMode"),false);
        settings->setProperty(QStringLiteral("PressureColorRate"),false);
        settings->setProperty(QStringLiteral("ColorRateValue"),0.0);
        // Cross-engine tips can use lightness maps, which require
        // Krita's current smudge algorithm.
        if(!isSmudge(source))settings->setProperty(QStringLiteral("SmudgeRateUseNewEngine"),true);
        settings->setProperty(QStringLiteral("PressureSmudgeRate"),true);
        settings->setProperty(QStringLiteral("SmudgeRateValue"),
                              qMax(0.35,settings->getDouble(QStringLiteral("SmudgeRateValue"),0.5)));
        preset->setSettings(settings);
        preset->setImage(source->image());
        if(!persist) {
            preset->setResourceId(-1);preset->setVersion(-1);preset->setMD5Sum(QString());
            preset->setName(source->name());
            preset->settings()->setProperty(QStringLiteral("MobileStudio/temporarySmudge"),true);
            m_temporarySmudge=preset;m_smudgeSource=source;
            return preset;
        }
        return savePresetCopy(preset,i18n("%1 Blender",displayPresetName(source->name())))?
            preset:KisPaintOpPresetSP();
    }

    void openPresetBrowser(int slot,QAction *action=nullptr,QWidget *opener=nullptr)
    {
        if(m_presetBrowser && m_presetBrowser->isVisible()) {
            dismissPresetBrowser();
            if(m_browserSlot==slot)return;
        }
        if(!resources() || !parentWidget())return;
        const auto view=MobileViewIdentityGuard::uniqueActive(m_engine.openDocuments());
        if(!view)return;
        auto *panel=new MobileTransientPanel(parentWidget());
        m_presetBrowser=panel;
        m_browserSlot=slot;
        panel->setOpener(opener,action);
        panel->setFocusPolicy(Qt::StrongFocus);
        panel->setObjectName(QStringLiteral("mobilePresetBrowser"));
        panel->setAccessibleName(slot==1?i18n("Eraser presets"):slot==2?i18n("Blend presets"):i18n("Brush presets"));
        populatePresetBrowser(slot,action,opener,panel);
    }

    void populatePresetBrowser(int slot,QAction *action,QWidget *opener,MobileTransientPanel *panel)
    {
        const auto view=MobileViewIdentityGuard::uniqueActive(m_engine.openDocuments());
        if(!view || !resources()) {panel->close();return;}
        panel->setStyleSheet(MobileMenuStyle::panel()+QStringLiteral(
            "QListWidget#brushCategories{background:#202126;color:#bfc3ce;border-radius:8px;}"
            "QListWidget#brushCategories::item:selected{background:#394459;color:#e0e7fb;}"));
        auto *layout=new QHBoxLayout(panel);
        layout->setContentsMargins(7,7,7,7);
        layout->setSpacing(6);

        auto *categories=new QListWidget(panel);
        categories->setObjectName(QStringLiteral("brushCategories"));
        categories->setAccessibleName(i18n("Brush categories"));
        MobileTouchScroll::configureList(categories);
        layout->addWidget(categories);
        const auto category=[categories](const QString &name,int id) {
            auto *item=new QListWidgetItem(name,categories);
            item->setData(Qt::UserRole,id);
        };
        auto *source=model();
        auto *filter=new PresetFilter(this,source,slot,panel);
        category(i18n("Favorites"),-4);
        category(i18n("Recent"),-5);
        if(slot==2)category(i18n("Blenders"),2);
        category(i18n("All"),-1);
        if(slot==1)category(i18n("Erasers"),1);
        category(i18n("Import"),importCategory);
        for(const auto &entry:brushFamilies())category(entry.second,entry.first);
        const auto addCustom=[categories](const QString &name) {
            auto *item=new QListWidgetItem(name,categories);
            item->setData(Qt::UserRole,-6);
            item->setData(Qt::UserRole+1,name);
            return item;
        };
        for(const auto &name:customCategories())addCustom(name);
        const auto categoryKey=[](QListWidgetItem *item) {
            const auto custom=item->data(Qt::UserRole+1).toString();
            return custom.isEmpty()?item->data(Qt::UserRole).toString():QStringLiteral("custom/")+custom;
        };
        const QString lastCategoryKey=QStringLiteral("MobileStudio/brushLastCategory/%1").arg(slot);
        const QString saved=QSettings().value(lastCategoryKey).toString();
        int initialCategory=2;
        for(int row=0;row<categories->count();++row)
            if(categoryKey(categories->item(row))==saved) {initialCategory=row;break;}
        const auto order=QSettings().value(QStringLiteral("MobileStudio/brushCategoryOrder")).toStringList();
        for(int target=0;target<order.size();++target)for(int row=target;row<categories->count();++row)
            if(categoryKey(categories->item(row))==order[target]) {categories->insertItem(target,categories->takeItem(row));break;}
        initialCategory=0;
        for(int row=0;row<categories->count();++row)if(saved.isEmpty()?categories->item(row)->data(Qt::UserRole).toInt()==-1:categoryKey(categories->item(row))==saved)initialCategory=row;
        categories->setCurrentRow(initialCategory);

        auto *body=new QVBoxLayout;
        body->setSpacing(4);
        layout->addLayout(body,1);
        auto *search=new QLineEdit(panel);
        search->setPlaceholderText(i18n("Search brushes"));
        search->setClearButtonEnabled(true);
        search->setMinimumWidth(0);
        search->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
        auto *header=new QHBoxLayout;
        auto *categoryTitle=new QLabel(categories->currentItem()->text(),panel);
        categoryTitle->setWordWrap(true);header->addWidget(categoryTitle,1);
        header->addWidget(MobileSearchControl::toggle(panel,search));
        auto *display=MobileSearchControl::button(panel,QStringLiteral("grid"),i18n("Brush display"));
        auto *more=MobileSearchControl::button(panel,QStringLiteral("more"),i18n("Brush group options"));
        header->addWidget(display);header->addWidget(more);
        body->addLayout(header);body->addWidget(search);
        auto *importButton=new QToolButton(panel);
        importButton->setText(i18n("Import brush presets…"));
        importButton->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
        body->addWidget(importButton);
        auto *importHelp=new QLabel(i18n("Choose .kpp files. Here you’ll see imported presets that work in this mode."),panel);
        importHelp->setWordWrap(true);
        body->addWidget(importHelp);
        const auto showImport=[importButton,importHelp](int category) {
            importButton->setVisible(category==importCategory);
            importHelp->setVisible(category==importCategory);
        };
        showImport(categories->currentItem()->data(Qt::UserRole).toInt());

        auto *list=new QListView(panel);
        list->setObjectName(QStringLiteral("brushRows"));
        list->setAccessibleName(i18n("Brush presets"));
        list->setUniformItemSizes(true);
        list->setLayoutMode(QListView::Batched);
        list->setBatchSize(32);
        list->setEditTriggers(QAbstractItemView::NoEditTriggers);
        body->addWidget(list,1);
        auto *empty=new QLabel(i18n("No matching brushes"),panel);
        empty->setAlignment(Qt::AlignCenter);
        empty->setWordWrap(true);
        empty->hide();
        body->addWidget(empty,1);

        auto selectionRequest=std::make_shared<unsigned>(0);
        list->setModel(filter);
        filter->setCategory(categories->currentItem()->data(Qt::UserRole).toInt(),
                            categories->currentItem()->data(Qt::UserRole+1).toString());
        const QPointer<KritaMobileBrushWorkspace> workspace(this);
        const QPointer<MobileTransientPanel> drawer(panel);
        const auto valid=[workspace,drawer,view]() {
            return workspace && drawer && drawer->isVisible() && view &&
                view==MobileViewIdentityGuard::uniqueActive(workspace->m_engine.openDocuments()) &&
                workspace->resources();
        };
        const auto updateSelected=[this,list,source,filter]() {
            const auto preset=resources()?resources()->currentPreset():KisPaintOpPresetSP();
            if(!preset)return;
            const auto row=source->indexForResourceId(preset->resourceId());
            list->setCurrentIndex(filter->mapFromSource(row.sibling(row.row(),KisAbstractResourceModel::Name)));
        };
        const auto clearExtras=[selectionRequest]() {++*selectionRequest;};
        const auto updateList=[list,empty,filter,body]() {
            const bool hasRows=filter->rowCount()>0,loading=filter->scanning();
            list->setVisible(hasRows);
            empty->setText(loading?(hasRows?i18n("Loading more brushes…"):i18n("Loading brushes…")):i18n("No matching brushes"));
            body->setStretchFactor(empty,hasRows?0:1);
            empty->setMaximumHeight(hasRows?28:QWIDGETSIZE_MAX);
            empty->setVisible(!hasRows || loading);
        };
        filter->onScanProgress=[list,updateList,updateSelected,valid]() {
            if(!valid())return;
            updateList();
            if(!list->currentIndex().isValid())updateSelected();
        };
        connect(filter,&QAbstractItemModel::rowsInserted,panel,updateList);
        connect(filter,&QAbstractItemModel::rowsRemoved,panel,updateList);
        connect(filter,&QAbstractItemModel::modelReset,panel,updateList);
        const auto chooseCategory=[filter,list,clearExtras,updateSelected,showImport,lastCategoryKey,categoryKey,categoryTitle](QListWidgetItem *item) {
            categoryTitle->setText(item->text());
            clearExtras();
            QSettings().setValue(lastCategoryKey,categoryKey(item));
            showImport(item->data(Qt::UserRole).toInt());
            filter->setCategory(item->data(Qt::UserRole).toInt(),item->data(Qt::UserRole+1).toString());
            list->scrollToTop();
            updateSelected();
        };
        connect(categories,&QListWidget::itemClicked,panel,chooseCategory);
        connect(categories,&QListWidget::itemActivated,panel,chooseCategory);
        connect(search,&QLineEdit::textChanged,panel,[filter,list,clearExtras,updateSelected](const QString &query) {
            clearExtras();
            filter->setSearch(query);
            list->scrollToTop();
            updateSelected();
        });
        const auto hideSearchHandle=[search,panel]() {
            search->deselect();
            panel->setFocus(Qt::OtherFocusReason);
            if(QGuiApplication::inputMethod()->isVisible())QGuiApplication::inputMethod()->hide();
        };
        connect(importButton,&QToolButton::clicked,panel,[=]() {
            hideSearchHandle();
            const QPointer<MobileTransientPanel> openPanel(panel);
            const QPointer<KritaMobileBrushWorkspace> workspace(this);
            QTimer::singleShot(0,this,[workspace,openPanel,filter,importHelp,updateList]() {
                if(!workspace || !openPanel)return;
                const int count=workspace->importBrushPresets(openPanel);
                if(!openPanel || count<0)return;
                filter->reloadPersonalLists();
                updateList();
                importHelp->setText(count>0?i18np("%1 preset imported.", "%1 presets imported.",count):
                    i18n("No presets imported. Choose a valid .kpp file with a new filename."));
            });
        });
        const auto openRowMenu=[=](const QModelIndex &index) {
            hideSearchHandle();
            if(!valid())return;
            updateSelected();
            const auto selected=filter->mapToSource(index);
            const auto preset=source->resourceForIndex(selected).dynamicCast<KisPaintOpPreset>();
            showPresetActions(panel,preset,[=](const QString &name) {
                filter->reloadPersonalLists();
                if(name.isEmpty()) {
                    updateSelected();
                    return;
                }
                QListWidgetItem *item=nullptr;
                for(int row=0;row<categories->count();++row) {
                    auto *entry=categories->item(row);
                    if(entry->data(Qt::UserRole+1).toString()==name ||
                       (entry->data(Qt::UserRole).toInt()>=9 &&
                        familyAssignment(entry->data(Qt::UserRole).toInt())==name)) {item=entry;break;}
                }
                if(!item && isFamilyAssignment(name)) {
                    const int id=name.mid(7).toInt();
                    for(const auto &entry:brushFamilies()) {
                        if(entry.first!=id)continue;
                        item=new QListWidgetItem(entry.second,categories);
                        item->setData(Qt::UserRole,id);
                        break;
                    }
                }
                if(!item)item=addCustom(name);
                categories->setCurrentItem(item);
                chooseCategory(item);
            });
        };
        auto *delegate=new PresetRow(list,[filter,updateSelected](const QString &name) {
            QSettings settings;
            const QString key=QStringLiteral("MobileStudio/brushFavorites");
            QStringList favorites=settings.value(key).toStringList();
            if(favorites.contains(name))favorites.removeAll(name);
            else favorites.prepend(name);
            settings.setValue(key,favorites);
            QTimer::singleShot(0,filter,[filter,updateSelected]() {
                filter->reloadPersonalLists();
                updateSelected();
            });
        },openRowMenu);
        list->setItemDelegate(delegate);
        MobileTouchScroll::configureList(list);
        const auto fitDisplay=[list]() {
            if(!list->property("mobileBrushGrid").toBool())return;
            const int width=qMax(1,list->viewport()->width());
            const int columns=qMax(1,width/104);
            list->setGridSize(QSize(qMax(1,width/columns),128));
        };
        const auto setDisplay=[list,fitDisplay](bool grid) {
            list->setProperty("mobileBrushGrid",grid);
            list->setViewMode(grid?QListView::IconMode:QListView::ListMode);
            list->setResizeMode(QListView::Adjust);list->setMovement(QListView::Static);
            list->setWrapping(grid);list->setSpacing(0);
            if(!grid)list->setGridSize(QSize());
            fitDisplay();list->doItemsLayout();list->viewport()->update();
            QSettings().setValue(QStringLiteral("MobileStudio/brushGrid"),grid);
        };
        setDisplay(QSettings().value(QStringLiteral("MobileStudio/brushGrid"),true).toBool());
        connect(display,&QToolButton::clicked,panel,[=]() {
            hideSearchHandle();QMenu choices(i18n("Brush display"));
            auto *grid=choices.addAction(MobileSearchControl::icon("grid"),i18n("Grid · large brush icons"));grid->setData(true);
            auto *rows=choices.addAction(MobileSearchControl::icon("list"),i18n("List · icons and names"));rows->setData(false);
            for(auto *action:{grid,rows}){action->setCheckable(true);action->setChecked(action->data().toBool()==list->property("mobileBrushGrid").toBool());}
            mobileShowActionList(panel,display,choices,panel,[=](const QVariant &value){setDisplay(value.toBool());});
        });
        connect(more,&QToolButton::clicked,panel,[=]() {
            hideSearchHandle();QMenu choices(categoryTitle->text());
            auto *up=choices.addAction(i18n("Move group up"));up->setData(-1);up->setEnabled(categories->currentRow()>0);
            auto *down=choices.addAction(i18n("Move group down"));down->setData(1);down->setEnabled(categories->currentRow()+1<categories->count());
            auto *advanced=choices.addAction(i18n("Advanced Brush Settings"));advanced->setData(0);
            mobileShowActionList(panel,more,choices,panel,[=](const QVariant &value){
                const int step=value.toInt();
                if(!step){panel->close();openAdvancedBrushSettings();return;}
                const int row=categories->currentRow(),next=row+step;
                if(row<0 || next<0 || next>=categories->count())return;
                auto *item=categories->takeItem(row);categories->insertItem(next,item);categories->setCurrentItem(item);
                QStringList order;for(int i=0;i<categories->count();++i)order.append(categoryKey(categories->item(i)));
                QSettings().setValue(QStringLiteral("MobileStudio/brushCategoryOrder"),order);
            });
        });
        connect(categories,&QListWidget::itemClicked,panel,hideSearchHandle);
        connect(list,&QListView::clicked,panel,[=](const QModelIndex &index) {
            const QPersistentModelIndex clicked(index);
            hideSearchHandle();
            if(!clicked.isValid() || !valid() || list->property("_mobilePresetActionTap").toBool())return;
            ++*selectionRequest;
            const auto selected=filter->mapToSource(clicked);
            const auto preset=source->resourceForIndex(selected.sibling(selected.row(),0))
                .dynamicCast<KisPaintOpPreset>();
            if(!preset || !preset->valid())return;
            const auto available=capabilities(preset);
            if(!available.supports(slot))return;
            const auto samePreset=[preset](const KisPaintOpPresetSP &other) {
                return other && (other==preset || (preset->resourceId()>=0 &&
                                                    preset->resourceId()==other->resourceId()));
            };
            if(slot==2 && !available.blend) {
                const auto smudge=makeBlender(preset,false);
                if(smudge && usePreset(2,smudge)){filter->refreshRecent();updateSelected();}
                return;
            }
            if(samePreset(resources()->currentPreset())) {
                panel->close();
                return;
            }
            clearExtras();
            const unsigned request=*selectionRequest;
            QTimer::singleShot(0,panel,[=]() {
                if(request!=*selectionRequest || !panel->isVisible() ||
                   !valid() || !usePreset(slot,preset))return;
                if(!valid())return;
                filter->refreshRecent();
                updateSelected();
            });
        });
        const auto fit=[panel,categories,fitDisplay]() {
            categories->setFixedWidth(qBound(82,panel->width()*28/100,134));
            fitDisplay();
        };
        panel->onRefresh=fit;
        panel->anchorTo(opener,QSize(510,650),true);
        panel->present();
        panel->setFocus(Qt::OtherFocusReason);
        categories->scrollToItem(categories->currentItem(),QAbstractItemView::EnsureVisible);
        fit();
        list->hide();
        empty->setText(i18n("Loading brushes…"));
        empty->show();
        QTimer::singleShot(0,panel,[=]() {
            if(!panel->isVisible() || !valid())return;
            filter->attach();
            if(!valid())return;
            list->setModelColumn(KisAbstractResourceModel::Name);
            empty->setText(i18n("No matching brushes"));
            updateSelected();
            updateList();
        });
    }

    KisPaintOpPresetSP m_temporarySmudge,m_smudgeSource;
    QPointer<MobileTransientPanel> m_presetBrowser;
    int m_browserSlot=-1;
    MobileEngineBridge m_engine;
    QToolButton *m_modes[3]={nullptr,nullptr,nullptr};
    PresetLabel *m_presetName=nullptr;
    QWidget *m_controls=nullptr;
    QToolButton *m_detailToggle=nullptr;
    bool m_detailsExpanded=true;
    KisDoubleSliderSpinBox *m_size=nullptr,*m_opacity=nullptr,*m_flow=nullptr;
    MobileInlineBrushSlider *m_adaptiveSize=nullptr;
    KisDoubleSliderSpinBox *m_angle=nullptr,*m_smudgeStrength=nullptr,*m_smudgeRadius=nullptr;
    KisDoubleSliderSpinBox *m_blurAmount=nullptr,*m_blurAngle=nullptr;
    QCheckBox *m_sampleLayers=nullptr,*m_accumulateBlur=nullptr;
    QPushButton *m_composite=nullptr;
    const KoColorSpace *m_compositeSpace=nullptr;
    QString m_compositeMode;
    bool m_compositeEraser=false;
    KisResourceModel *m_model=nullptr;
    QTimer *m_catalogWarm=nullptr;
    int m_catalogWarmRow=0;
    QHash<int,PresetCapabilities> m_presetCapabilities;
    QTimer *m_refresh=nullptr;
    bool m_syncing=false,m_internalChange=false,m_hasSelectedMode=true;
    int m_slot=0;
};
#endif // Q_OS_ANDROID
