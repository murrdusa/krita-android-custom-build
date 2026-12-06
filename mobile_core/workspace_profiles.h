// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QSettings>
#include <QSize>
#include <QRect>
#include <QUuid>
#include <QVariantMap>

namespace MobileWorkspaceProfiles
{
// Logical pixels: exclude unfolded Fold screens and portrait tablets.
inline bool narrowPhone(const QSize &size)
{
    return size.width()>0 && size.width()<600 && size.height()*100>=size.width()*155;
}

inline int phonePrimaryCommands(const QSize &size) { return qBound(1,(size.width()-6)/40-2,5); }
inline int phoneSliderCommands(const QSize &size) { return qMax(1,(size.width()/2-6)/40); }
inline int phoneRowFit(const QSize &size) {
    const int first=phonePrimaryCommands(size);
    return first*10+qMin(7-first,phoneSliderCommands(size));
}

// A full-width top row may be shifted below a camera cutout. Its gap is
// still reserved space, otherwise horizontal overlays collide with the row.
inline void reserveTopToolbarRow(QRect &usable,const QRect &bar,bool filled)
{
    if(filled || qAbs(bar.top()-usable.top())<=8)usable.setTop(bar.bottom()+3);
}

inline bool portraitDefault(const QSize &size,bool previous)
{
    return size.width()>0 && size.height()*100>size.width()*(previous?112:122);
}

inline int orientation(const QSize &size)
{
    const int delta=size.height()-size.width();
    if(qAbs(delta)<=qMax(16,qMin(size.width(),size.height())/12))return 0;
    return delta>0?1:-1;
}

inline bool matches(const QSize &a,const QSize &b)
{
    return !a.isEmpty() && !b.isEmpty() && orientation(a)==orientation(b) &&
        narrowPhone(a)==narrowPhone(b) && (!narrowPhone(a) || phoneRowFit(a)==phoneRowFit(b)) &&
        qAbs(a.width()-b.width())<=qMax(44,b.width()/12) &&
        qAbs(a.height()-b.height())<=qMax(56,b.height()/10);
}

// Save the actual viewport after an in-profile resize, but do not
// overwrite an old profile with a different fold/orientation before
// the delayed workspace switch can complete.
inline QSize sizeForSave(const QSize &current,const QSize &profile,bool portrait)
{
    return current.width()>0 && current.height()>0 &&
           matches(current,profile) &&
           portraitDefault(current,portrait)==portrait?current:profile;
}

inline int toolbarTarget(int available,int commands)
{
    return qBound(30,(available-2)/qMax(1,commands),44);
}

inline QString group(const QString &id)
{
    return QStringLiteral("MobileStudio/workspaces/")+id+QLatin1Char('/');
}

inline QStringList saved(const QSettings &settings)
{
    return settings.value(QStringLiteral("MobileStudio/workspaceIds")).toStringList();
}

inline QString closest(const QSettings &settings,const QSize &size)
{
    QString best;
    int distance=0;
    for(const auto &id:saved(settings)) {
        const QSize candidate=settings.value(group(id)+QStringLiteral("size")).toSize();
        if(!matches(size,candidate))continue;
        const int difference=qAbs(size.width()-candidate.width())+qAbs(size.height()-candidate.height());
        if(best.isEmpty() || difference<distance) {
            best=id;
            distance=difference;
        }
    }
    return best;
}

inline void remember(QSettings &settings,const QString &id,const QSize &size)
{
    if(id.isEmpty() || size.isEmpty())return;
    auto ids=saved(settings);
    if(!ids.contains(id)) {
        ids.append(id);
        settings.setValue(QStringLiteral("MobileStudio/workspaceIds"),ids);
    }
    // Existing profiles also need their latest usable viewport size.
    // Fold-state insets and split-screen dividers can move gradually;
    // retaining the original dimensions creates redundant profiles
    // and leaves the customized layout behind.
    const QString key=group(id)+QStringLiteral("size");
    if(settings.value(key).toSize()!=size)settings.setValue(key,size);
}

inline void replace(QSettings &settings,const QString &target,const QSize &size,const QString &source={})
{
    QVariantMap values;
    if(!source.isEmpty()) {
        settings.beginGroup(group(source));
        for(const auto &key:settings.allKeys())
            if(key!=QStringLiteral("size"))values.insert(key,settings.value(key));
        settings.endGroup();
    }
    settings.remove(group(target).chopped(1));
    auto ids=saved(settings);
    ids.removeAll(target);
    settings.setValue(QStringLiteral("MobileStudio/workspaceIds"),ids);
    if(source.isEmpty())return;
    remember(settings,target,size);
    for(auto it=values.cbegin();it!=values.cend();++it)
        settings.setValue(group(target)+it.key(),it.value());
}
// Named presets capture behavior and the current screen's layout only.
inline bool presetPreference(const QString &key)
{
    static const QStringList groups{
        QStringLiteral("MobileStudio/touchGestures/"),
        QStringLiteral("MobileStudio/keyboardShortcuts/"),
        QStringLiteral("MobileStudio/lightingSphere/"),
        QStringLiteral("MobileStudio/fingerPressure")
    };
    for(const auto &prefix:groups)
        if(key.startsWith(prefix))return true;
    static const QStringList keys{
        QStringLiteral("MobileStudio/extendDrawingToolbar"),
        QStringLiteral("MobileStudio/keepLayersOpen"),
        QStringLiteral("MobileStudio/keepColorOpen"),
        QStringLiteral("MobileStudio/showColorWheel"),
        QStringLiteral("MobileStudio/showLightingSphere"),
        QStringLiteral("MobileStudio/fadePanels"),
        QStringLiteral("MobileStudio/fadeSphere"),
        QStringLiteral("MobileStudio/fadeToolbars"),
        QStringLiteral("MobileStudio/idlePanelOpacity"),
        QStringLiteral("MobileStudio/panelFadeDelay"),
        QStringLiteral("MobileStudio/protectCanvasBack"),
        QStringLiteral("MobileStudio/eyedropperActiveLayer"),
        QStringLiteral("MobileStudio/mirrorAtPen"),
        QStringLiteral("MobileStudio/colorWheelHistory"),
        QStringLiteral("MobileStudio/toolbarColorHistory"),
        QStringLiteral("MobileStudio/toolbarDrag/sample"),
        QStringLiteral("MobileStudio/toolbarVerticalSlider/opacity"),
        QStringLiteral("MobileStudio/toolbarVerticalSlider/size"),
        QStringLiteral("TabletUi/doubleTapMs"),
        QStringLiteral("TabletUi/quickPinch"),
        QStringLiteral("TabletUi/pinchMs"),
        QStringLiteral("TabletUi/referenceFingerDrag"),
        QStringLiteral("TabletUi/referenceTwoFinger"),
        QStringLiteral("TabletUi/referenceDoubleTapEnabled"),
        QStringLiteral("TabletUi/referenceDoubleTapMs"),
        QStringLiteral("TabletUi/volumeKeys"),
        QStringLiteral("TabletUi/volumeDownShort"),
        QStringLiteral("TabletUi/volumeUpShort"),
        QStringLiteral("TabletUi/volumeDownLong"),
        QStringLiteral("TabletUi/volumeUpLong"),
        QStringLiteral("TabletUi/volumeLongMs")
    };
    return keys.contains(key);
}

inline QVariantMap capturePreset(const QSettings &settings,const QString &screen)
{
    QVariantMap preferences,layout;
    const QString prefix=group(screen);
    for(const auto &key:settings.allKeys()) {
        if(presetPreference(key))preferences.insert(key,settings.value(key));
        if(!screen.isEmpty() && key.startsWith(prefix) && key!=prefix+QStringLiteral("size"))
            layout.insert(key.mid(prefix.size()),settings.value(key));
    }
    return {{QStringLiteral("preferences"),preferences},{QStringLiteral("layout"),layout}};
}

// Factory layout is independent of saved user presets and never overwrites them.
inline QVariantMap twoToolbarPreset()
{
    const QVariantMap top{
        {QStringLiteral("name"),QObject::tr("Top toolbar")},
        {QStringLiteral("commands"),QStringList{QStringLiteral("reference-images"),QStringLiteral("layers")}},
        {QStringLiteral("edge"),0},{QStringLiteral("alignment"),2},{QStringLiteral("extend"),false},
        {QStringLiteral("opacity"),66},{QStringLiteral("colorHistory"),false},
        {QStringLiteral("settingsBeforeCommands"),true},
        {QStringLiteral("homeOpacity"),100}
    };
    const QVariantMap left{
        {QStringLiteral("name"),QObject::tr("Drawing tools")},
        {QStringLiteral("commands"),QStringList{
            QStringLiteral("paint"),QStringLiteral("erase"),QStringLiteral("blend"),
            QStringLiteral("tool-settings"),QStringLiteral("color"),
            QStringLiteral("eyedropper"),QStringLiteral("selection"),QStringLiteral("transform"),
            QStringLiteral("liquify"),QStringLiteral("tools")}},
        {QStringLiteral("edge"),2},{QStringLiteral("colorHistory"),false},{QStringLiteral("extend"),true}
    };
    return {
        {QStringLiteral("preferences"),QVariantMap{
            {QStringLiteral("MobileStudio/extendDrawingToolbar"),true},
            {QStringLiteral("MobileStudio/showColorWheel"),true},
            {QStringLiteral("MobileStudio/showLightingSphere"),true},
            {QStringLiteral("MobileStudio/idlePanelOpacity"),50},
            {QStringLiteral("MobileStudio/toolbarColorHistory"),false},
            {QStringLiteral("MobileStudio/colorWheelHistory"),false}}},
        {QStringLiteral("layout"),QVariantMap{
            {QStringLiteral("toolbars"),QVariantList{top,left}},
            {QStringLiteral("layersHorizontal"),false},
            {QStringLiteral("layerCorner"),1},
            {QStringLiteral("showSizeSlider"),true},
            {QStringLiteral("showOpacitySlider"),true},
            {QStringLiteral("sizeSliderCorner"),0},
            {QStringLiteral("opacitySliderCorner"),1},
            {QStringLiteral("sizeSliderWidth"),136},
            {QStringLiteral("opacitySliderWidth"),136}}}
    };
}

inline QVariantMap singleToolbarPreset()
{
    auto preset=twoToolbarPreset();auto layout=preset.value(QStringLiteral("layout")).toMap();
    const auto bars=layout.value(QStringLiteral("toolbars")).toList();auto bar=bars.last().toMap();QStringList commands;
    for(const auto &entry:bars)for(const auto &id:entry.toMap().value(QStringLiteral("commands")).toStringList())if(!commands.contains(id))commands.append(id);
    bar.insert(QStringLiteral("commands"),commands);bar.insert(QStringLiteral("name"),QObject::tr("Drawing toolbar"));
    bar.insert(QStringLiteral("edge"),2);bar.insert(QStringLiteral("settingsBeforeCommands"),true);
    layout.insert(QStringLiteral("toolbars"),QVariantList{bar});layout.insert(QStringLiteral("showSizeSlider"),false);layout.insert(QStringLiteral("showOpacitySlider"),false);
    preset.insert(QStringLiteral("layout"),layout);return preset;
}

// Compact phone default; extra rows are explicit toolbars and remain editable.
inline QVariantMap phonePortraitLayout(const QSize &size)
{
    QVariantList bars;
    const auto row=[](const QString &name,const QStringList &ids,bool sliders){
        return QVariantMap{{QStringLiteral("name"),name},{QStringLiteral("commands"),ids},
            {QStringLiteral("edge"),0},{QStringLiteral("fillWidth"),true},
            {QStringLiteral("extend"),sliders},{QStringLiteral("colorHistory"),false},
            {QStringLiteral("settingsBeforeCommands"),true}};
    };
    QStringList tools{QStringLiteral("paint"),QStringLiteral("erase"),QStringLiteral("blend"),QStringLiteral("tools"),QStringLiteral("layers")};
    const int first=phonePrimaryCommands(size);
    bars.append(row(QObject::tr("Phone tools"),tools.mid(0,first),false));
    QStringList rest=tools.mid(first);rest<<QStringLiteral("color")<<QStringLiteral("tool-settings");
    const int sliderCommands=phoneSliderCommands(size);
    while(rest.size()>sliderCommands){
        const int count=qMin(qMax(1,(size.width()-6)/40),rest.size()-sliderCommands);
        bars.append(row(QObject::tr("More phone tools"),rest.mid(0,count),false));rest=rest.mid(count);
    }
    bars.append(row(QObject::tr("Color and brush controls"),rest,true));
    QVariantMap layout{{QStringLiteral("toolbars"),bars},{QStringLiteral("layersHorizontal"),true},
        {QStringLiteral("layersCollapsed"),true},{QStringLiteral("showSizeSlider"),false},
        {QStringLiteral("showOpacitySlider"),false}};
    // These older migrations add commands or merge bars; this preset supersedes them.
    for(const auto *key:{"topBarNavigationV1","selectionToolbarV1","compactToolbarV1","singleLeftToolbarV1","inlinePerToolbarV1","phonePortraitDefaultV1"})
        layout.insert(QString::fromLatin1(key),true);
    return layout;
}

// Android reinstall/backup can restore the old factory side rail. Upgrade only
// that exact unedited default, retaining its previous layout for recovery.
inline bool upgradePhoneDefault(QSettings &settings,const QString &screen,const QSize &size)
{
    if(!narrowPhone(size))return false;
    const QString prefix=group(screen);
    const QString marker=prefix+QStringLiteral("phonePortraitDefaultV1");
    if(settings.value(marker,false).toBool())return false;
    const auto bars=settings.value(prefix+QStringLiteral("toolbars")).toList();
    if(bars.size()!=1)return false;
    const auto bar=bars.first().toMap();
    const auto factory=singleToolbarPreset().value(QStringLiteral("layout")).toMap().value(QStringLiteral("toolbars")).toList().first().toMap();
    if(bar.value(QStringLiteral("commands")).toStringList()!=factory.value(QStringLiteral("commands")).toStringList() ||
       bar.value(QStringLiteral("edge")).toInt()!=2 || bar.value(QStringLiteral("placement")).toRectF().isValid() ||
       !settings.value(prefix+QStringLiteral("canvasPanelPlacements")).toMap().isEmpty())return false;
    const QVariantMap expected{{QStringLiteral("target"),40},{QStringLiteral("icon"),36},{QStringLiteral("spacing"),0},
        {QStringLiteral("opacity"),66},{QStringLiteral("alignment"),0},{QStringLiteral("colorHistory"),false},
        {QStringLiteral("extend"),true},{QStringLiteral("settingsBeforeCommands"),true}};
    for(auto it=expected.cbegin();it!=expected.cend();++it)
        if(bar.value(it.key(),it.value())!=it.value())return false;
    if(settings.value(prefix+QStringLiteral("layersHorizontal"),false).toBool())return false;
    settings.setValue(prefix+QStringLiteral("previousPhoneDefault"),capturePreset(settings,screen).value(QStringLiteral("layout")));
    const auto layout=phonePortraitLayout(size);
    for(auto it=layout.cbegin();it!=layout.cend();++it)settings.setValue(prefix+it.key(),it.value());
    settings.setValue(marker,true);return true;
}

inline void applyPreset(QSettings &settings,const QString &screen,const QSize &size,
                        const QVariantMap &preset)
{
    const QVariantMap preferences=preset.value(QStringLiteral("preferences")).toMap();
    const QVariantMap layout=preset.value(QStringLiteral("layout")).toMap();
    const QString prefix=group(screen);
    for(const auto &key:settings.allKeys()) {
        if(presetPreference(key) ||
           (!screen.isEmpty() && key.startsWith(prefix) && key!=prefix+QStringLiteral("size")))
            settings.remove(key);
    }
    for(auto it=preferences.cbegin();it!=preferences.cend();++it)
        if(presetPreference(it.key()))settings.setValue(it.key(),it.value());
    if(screen.isEmpty())return;
    if(!layout.isEmpty())remember(settings,screen,size);
    for(auto it=layout.cbegin();it!=layout.cend();++it)
        if(it.key()!=QStringLiteral("size"))settings.setValue(prefix+it.key(),it.value());
    // Applying an explicit preset is already a layout choice.
    if(layout.contains(QStringLiteral("toolbars")))settings.setValue(prefix+QStringLiteral("singleLeftToolbarV1"),true);
}
}
