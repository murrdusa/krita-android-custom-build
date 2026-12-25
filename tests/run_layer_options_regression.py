#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Exercise the production layer sheet layout with Qt-only node metadata."""
import os
from pathlib import Path
import subprocess
import tempfile

repo = Path(__file__).resolve().parents[1]
source = (repo / 'mobile_core/layer_workspace.h').read_text()
start = source.index('        const bool isMask=node->inherits("KisMask");')
end = source.index('        if(!alive || result==QDialog::Rejected', start)
sheet = source[start:end].replace('const QPointer<KritaMobileLayersPanel> alive(this);', '')
fixture = r'''
#include <QtWidgets>
#include <QTest>
#include "mobile_core/touch_action_picker.h"
static QString i18n(const char *text){return QString::fromUtf8(text);}
static QString i18n(const char *text,const QString &value){return QString::fromUtf8(text).arg(value);}
struct Node {
    bool mask=false;
    bool inherits(const char *) const {return mask;}
    QString name() const {return QStringLiteral("A layer with a long readable name");}
    Node *parent() {return this;}
    QString compositeOpId() const {return "normal";}
    int opacity() const {return 255;}
};
struct KoCompositeOpRegistry {
    static KoCompositeOpRegistry &instance(){static KoCompositeOpRegistry r;return r;}
    QString getCompositeOpDisplayName(const QString &) const{return "Normal";}
};
static void require(bool ok,const char *message){if(!ok)qFatal("%s",message);}
static MobileTransientPanel *page(QWidget *host){
    for(auto *widget:host->findChildren<QWidget*>())
        if(auto *panel=dynamic_cast<MobileTransientPanel*>(widget))if(panel->isVisible())return panel;
    return nullptr;
}
struct Rail:QWidget {
    int edited=-1;QAction *picked=nullptr;
    int options(bool maskNode=false) {
        Node storage;storage.mask=maskNode;Node *node=&storage,*clipBase=nullptr;bool clipped=false;
        QMenu menu;QAction *rename=menu.addAction("Rename"),*blendAction=menu.addAction("Blend");
        QAction *properties=menu.addAction("Properties"),*visibility=menu.addAction("Hide"),*lock=menu.addAction("Lock");
        QAction *moveUp=menu.addAction("Move up"),*moveDown=menu.addAction("Move down"),*remove=menu.addAction("Delete");
        QAction *duplicate=menu.addAction("Duplicate"),*clear=menu.addAction("Clear"),*alphaLock=menu.addAction("Alpha lock");
        QAction *merge=menu.addAction("Merge"),*inheritAlpha=menu.addAction("Clip to layer below"),*group=menu.addAction("Group selected layers");
        alphaLock->setCheckable(true);alphaLock->setChecked(true);clear->setEnabled(false);
        QMenu *select=menu.addMenu("Select opaque"),*mask=menu.addMenu("Add mask");
        /* PRODUCTION */
        edited=opacitySlider->value();picked=chosen;return result;
    }
};
int main(int argc,char **argv){
    QApplication app(argc,argv);QWidget host;host.resize(600,700);host.show();
    Rail rail;rail.setParent(&host);rail.setGeometry(0,120,48,400);rail.show();
    for(int width:{240,320,540})for(bool mask:{false,true}){
        host.resize(width,700);
        QTimer::singleShot(0,&rail,[&](){
            QTest::qWait(50);auto *panel=page(&host);
            require(panel && panel->window()==&host,"layer options opened a centered window");
            require(host.rect().contains(panel->geometry()),"layer popup exceeds host bounds");
            auto *area=panel->findChild<QScrollArea*>();require(area,"layer sheet has no scroll area");
            require(area->horizontalScrollBar()->maximum()==0,"layer options overflow horizontally");
            host.resize(width==240?540:240,460);QTest::qWait(50);
            require(host.rect().contains(panel->geometry()),"layer popup did not fit after fold/rotation");
            require(area->horizontalScrollBar()->maximum()==0,"layer options overflow after fold/rotation");
            for(auto *button:area->widget()->findChildren<QPushButton*>())
                require(button->geometry().left()>=0 && button->geometry().right()<area->widget()->width(),"layer action extends beyond popup width");
            auto *slider=panel->findChild<QSlider*>();
            if(!mask){require(slider,"opacity slider missing");slider->setValue(37);}
            else require(!slider,"mask exposed layer opacity control");
            QPushButton *done=nullptr;
            for(auto *button:panel->findChildren<QPushButton*>())if(button->text()=="Done")done=button;
            require(done,"Done action missing");done->click();
        });
        require(rail.options(mask)==QDialog::Accepted && rail.edited==(mask?100:37),"layer Done lost opacity edit");
    }
    QTimer::singleShot(0,&rail,[&](){auto *panel=page(&host);require(panel,"layer popup missing");
        panel->findChild<QSlider*>()->setValue(21);
        QTest::mouseClick(&host,Qt::LeftButton,Qt::NoModifier,QPoint(host.width()-2,host.height()-2));});
    require(rail.options()==QDialog::Rejected,"outside tap did not cancel layer edits");
    QTimer::singleShot(0,&rail,[&](){require(MobileTransientPanel::closeForAnchor(&host,&rail),"same rail did not close layer popup");});
    require(rail.options()==QDialog::Rejected,"same opener committed layer edits");
    QMenu menu("More layer options");QAction *action=menu.addAction("A long native layer operation that must wrap on a narrow screen");
    host.resize(240,700);
    QTimer::singleShot(0,&rail,[&](){QTest::qWait(40);auto *panel=page(&host);require(panel,"anchored action list missing");
        auto *list=panel->findChild<QListWidget*>();require(list && list->wordWrap(),"layer action names do not wrap");
        require(list->horizontalScrollBar()->maximum()==0,"layer action list scrolls horizontally");
        Q_EMIT list->itemClicked(list->item(0));});
    require(mobilePickAction(&host,menu,&rail)==action,"anchored layer action did not return native action");
    qInfo("PASS: production layer and mask popups, narrow layout, opacity acceptance, outside/same-opener cancellation and anchored native actions");
}
'''.replace('        /* PRODUCTION */', sheet)
with tempfile.TemporaryDirectory() as directory:
    out = Path(directory)
    cpp = out / 'layer_options.cpp'
    cpp.write_text(fixture)
    flags = subprocess.check_output(['pkg-config', '--cflags', '--libs', 'Qt5Widgets', 'Qt5Test'], text=True).split()
    binary = out / 'layer_options'
    subprocess.run(['c++', '-std=c++17', '-fPIC', '-O1', '-g', '-I' + str(repo), str(cpp), '-o', str(binary), *flags], check=True)
    subprocess.run([str(binary)], env={**os.environ, 'QT_QPA_PLATFORM': 'offscreen'}, check=True)
