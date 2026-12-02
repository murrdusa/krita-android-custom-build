/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <QApplication>
#include <QComboBox>
#include <QTest>
#include "mobile_core/menu_content.h"
#include "mobile_core/touch_scroll.h"
#include "mobile_core/flick_motion.h"
static void check(bool ok,const char *why){if(!ok)qFatal("%s",why);}
int main(int argc,char **argv){
 QApplication app(argc,argv);
 for(int width:{260,320,420,600}){
  QWidget root;root.resize(width,520);auto *outer=new QVBoxLayout(&root);auto *area=new QScrollArea;
  auto *body=new QWidget;auto *form=new QFormLayout(body);outer->addWidget(area);area->setWidget(body);area->setWidgetResizable(true);
  for(const QString &name:{QStringLiteral("One-finger double tap"),QStringLiteral("Two-finger drag: zoom, rotate and move canvas"),QStringLiteral("Volume down / hold"),QStringLiteral("Toolbar drag adjustment"),QStringLiteral("Opacity"),QStringLiteral("Long press delay")}){
   auto *combo=new QComboBox;combo->addItem("Default (Flip Canvas)");form->addRow(name,combo);
  }
  MobileTouchScroll::configure(area);MobileMenuContent::fit(&root);root.show();QTest::qWait(30);
  check(area->horizontalScrollBar()->maximum()==0,"settings require sideways scrolling");
  int last=0;
  auto groups=body->findChildren<QWidget*>(QString(),Qt::FindDirectChildrenOnly);
  std::sort(groups.begin(),groups.end(),[](QWidget *a,QWidget *b){return a->y()<b->y();});
  for(auto *group:groups)if(group->property("_mobileFormRow").toBool()){
   auto *label=group->findChild<QLabel*>();auto *field=group->findChild<QComboBox*>();
   check(label && field && label->width()>20 && label->height()>=15,"gesture label collapsed");
   check(label->geometry().right()<group->width(),"long gesture label clips at the right edge");
   check(field->y()>label->geometry().bottom(),"gesture field overlaps its label");
   check(group->y()-last<25,"excessive empty vertical space");last=group->geometry().bottom();
  }
  const int old=body->minimumHeight();root.resize(260,520);QTest::qWait(25);
  check(body->minimumHeight()>=old,"wrapped content shrank vertically at narrow width");
  MobileMenuCheckBox option("Drag reference images with one finger in any drawing tool",&root);
  option.resize(220,option.heightForWidth(220));check(option.height()>40,"checkbox text does not wrap");

 }
 MobileFlickMotion::Tracker motion;motion.begin(300,0);motion.move(240,20);motion.move(180,40);
 check(motion.target(300,0,2000,41)>300,"pen flick lacks momentum");
 check(motion.target(300,0,2000,250)==300,"old movement still flicks");
 check(motion.target(1990,0,2000,41)==2000,"flick exceeds end of content");
 qInfo("PASS: readable stacked gesture labels, compact rows and zero horizontal scroll at 260/320/420/600px; bounded flick motion");
}
