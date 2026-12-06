// SPDX-License-Identifier: GPL-2.0-or-later
#include <QApplication>
#include <QTest>
#include "mobile_core/document_close_prompt.h"
#include "mobile_core/file_format_picker.h"
#include "mobile_core/export_options_menu.h"
#include <QSpinBox>
static void check(bool ok,const char *why){if(!ok)qFatal("%s",why);}
static MobileTransientPanel *page(QWidget &host){for(auto *frame:host.findChildren<QFrame*>())if(auto *panel=dynamic_cast<MobileTransientPanel*>(frame))if(panel->isVisible())return panel;return nullptr;}
static QPushButton *button(QWidget *panel,const QString &text){for(auto *b:panel->findChildren<QPushButton*>())if(b->text()==text)return b;qFatal("close button missing");return nullptr;}
int main(int argc,char **argv){
 QApplication app(argc,argv);QWidget host;host.resize(360,800);QFrame toolbar(&host);toolbar.setProperty("mobileCommandToolbar",true);toolbar.setGeometry(0,0,360,44);
 QToolButton anchor(&toolbar);anchor.setObjectName("_mobileNativeMoreButton");anchor.setGeometry(0,0,40,40);QWidget view(&host);view.setGeometry(0,50,360,750);host.show();host.activateWindow();QApplication::setActiveWindow(&host);QTest::qWait(30);
 QTimer::singleShot(20,&host,[&](){auto *panel=page(host);check(panel && panel->y()<100,"close confirmation is centered away from launcher");QTest::mouseClick(button(panel,"Save"),Qt::LeftButton);});
 check(mobileConfirmDocumentClose(&view,"Test")==QMessageBox::Yes,"Save result lost");QTest::qWait(20);
 QTimer::singleShot(20,&host,[&](){auto *panel=page(host);auto *discard=button(panel,"Hold to discard");QTest::mousePress(discard,Qt::LeftButton);QTest::qWait(550);QTest::mouseRelease(discard,Qt::LeftButton);check(panel->isVisible(),"short hold discarded document");QTest::mouseClick(button(panel,"Cancel"),Qt::LeftButton);});
 check(mobileConfirmDocumentClose(&view,"Test")==QDialog::Rejected,"partial hold/cancel discarded document");QTest::qWait(20);
 QElapsedTimer elapsed;
 QTimer::singleShot(2500,&host,[&](){if(auto *p=page(host))p->close();});
 QTimer::singleShot(20,&host,[&](){auto *panel=page(host);QApplication::setActiveWindow(&host);host.activateWindow();elapsed.start();QTest::mousePress(button(panel,"Hold to discard"),Qt::LeftButton);});
 check(mobileConfirmDocumentClose(&view,"Test")==QMessageBox::No,"full hold did not discard");check(elapsed.elapsed()>=1000 && elapsed.elapsed()<1800,"discard is not a one-second hold");QTest::qWait(20);
 QTimer::singleShot(20,&host,[&](){page(host)->close();});check(mobileConfirmDocumentClose(&view,"Test")==QDialog::Rejected,"outside dismissal must cancel");QTest::qWait(20);
 QTimer::singleShot(20,&host,[&](){button(page(host),QString::fromUtf8("‹ Back"))->click();});check(mobileConfirmDocumentClose(&view,"Test")==QDialog::Rejected,"Back must not save/discard");QTest::qWait(20);
 auto *doomed=new QWidget(&host);doomed->show();QTimer::singleShot(20,&host,[&](){delete doomed;});check(mobileConfirmDocumentClose(doomed,"Test")==QDialog::Rejected,"destroyed view caused Save/Discard");
 const MobileFileFormatPicker::Formats formats{{"application/x-krita","Krita document (.kra)"},{"image/png","PNG image (.png)"}};
 QTest::qWait(20);QTimer::singleShot(30,&host,[&](){auto *panel=page(host);check(panel && panel->y()<100,"format picker is centered");auto *list=panel->findChild<QListWidget*>("mobileFileFormats");check(list && list->count()==2,"format choices lost");QTest::mouseClick(list->viewport(),Qt::LeftButton,Qt::NoModifier,list->visualItemRect(list->item(1)).center());});
 check(MobileFileFormatPicker::choose(&host,&anchor,formats,"application/x-krita","Save as")=="image/png","format picker selected wrong MIME");
 QTest::qWait(20);QTimer::singleShot(30,&host,[&](){button(page(host),QString::fromUtf8("‹ Back"))->click();});
 check(MobileFileFormatPicker::choose(&host,&anchor,formats,"application/x-krita","Save as").isEmpty(),"Back must not start native file save");
 QTest::qWait(20);QTimer::singleShot(30,&host,[&](){page(host)->close();});
 check(MobileFileFormatPicker::choose(&host,&anchor,formats,"application/x-krita","Save as").isEmpty(),"outside must cancel format picker");
 QWidget gridPage;auto *grid=new QGridLayout(&gridPage);auto *label=new QLabel("Compression",&gridPage);auto *field=new QSpinBox(&gridPage);grid->addWidget(label,0,0);grid->addWidget(field,0,1);
 auto *nativeCheck=new MobileMenuCheckBox("Long native option that must wrap without losing its native checkbox identity",&gridPage);nativeCheck->setChecked(true);grid->addWidget(nativeCheck,1,1);
 MobileExportOptions::fitNativeRows(&gridPage);int row,col,rs,cs;grid->getItemPosition(grid->indexOf(nativeCheck),&row,&col,&rs,&cs);check(col==0 && cs==2 && nativeCheck->isChecked(),"native option lost state or retained an empty label column");
 QTest::qWait(20);QDialog options;auto *nativePage=new QWidget(&options);auto *nativeLayout=new QVBoxLayout(nativePage);auto *compression=new QSpinBox(nativePage);compression->setValue(3);nativeLayout->addWidget(compression);
 QTimer::singleShot(30,&host,[&](){auto *panel=page(host);check(panel && panel->y()<100,"native export options are centered");button(panel,"Save")->click();});
 check(MobileExportOptions::exec(options,nativePage,"PNG image")==QDialog::Accepted && compression->value()==3,"native export controls destroyed before configuration was read");
 QTest::qWait(20);QDialog cancelOptions;auto *cancelPage=new QWidget(&cancelOptions);new QVBoxLayout(cancelPage);
 QTimer::singleShot(30,&host,[&](){button(page(host),QString::fromUtf8("‹ Back"))->click();});
 check(MobileExportOptions::exec(cancelOptions,cancelPage,"PNG image")==QDialog::Rejected,"Back must not confirm native export options");
 qInfo("PASS: anchored close confirmation, Save, one-second discard, partial-hold cancellation, Back/outside and owner destruction");
}