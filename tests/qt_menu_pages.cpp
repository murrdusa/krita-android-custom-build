/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <QApplication>
#include <QDialog>
#include <QLineEdit>
#include <QTest>
#include "mobile_core/touch_action_picker.h"
static void require(bool ok,const char *message) {if(!ok)qFatal("%s",message);}
static MobileTransientPanel *page(QWidget &host) {for(auto *p:host.findChildren<MobileTransientPanel*>())if(p->isVisible())return p;return nullptr;}
static QPushButton *back(QWidget *panel) {for(auto *button:panel->findChildren<QPushButton*>())if(button->text()==QStringLiteral("‹ Back"))return button;return nullptr;}
static void settle(){QTest::qWait(40);}
int main(int argc,char **argv) {
    QApplication app(argc,argv);
    QWidget host;host.resize(600,700);host.show();
    QPushButton anchor("Settings",&host);anchor.setGeometry(10,10,60,44);anchor.show();
    int resumed=0;
    MobileMenuPage::Context navigation{&host,&anchor,[&](){++resumed;},{}};
    {
        QDialog donor;auto *layout=new QVBoxLayout(&donor);auto *value=new QLineEdit("old",&donor);layout->addWidget(value);
        QTimer::singleShot(0,&donor,[&]() {
            auto *root=page(host);require(root && root->window()==&host,"settings page opened a separate centered window");
            require(root->x()<80 && root->y()<110,"settings page is not near opener");
            require(!donor.layout() && root->isAncestorOf(value),"settings controls did not move into menu page");
            value->setText("changed");
            QDialog inner;auto *inside=new QVBoxLayout(&inner);inside->addWidget(new QLabel("Nested setting",&inner));
            QTimer::singleShot(0,&inner,[&]() {require(!root->isVisible(),"parent page stayed visible behind nested page");auto *child=page(host);require(child && child!=root && back(child),"nested page has no Back");back(child)->click();});
            require(MobileMenuPage::exec(inner,MobileMenuPage::nested(),QSize(280,220))==QDialog::Accepted,"nested Back failed");
            settle();require(root->isVisible() && root->isAncestorOf(value),"nested Back lost parent controls");
            back(root)->click();
        });
        require(MobileMenuPage::exec(donor,navigation)==QDialog::Accepted,"Back did not accept settings edits");
        require(donor.layout() && value->parentWidget()==&donor && value->text()==QString("changed"),"returning from settings destroyed edited values");
        settle();require(resumed==1,"settings Back did not return once");
    }
    {
        QDialog donor;auto *layout=new QVBoxLayout(&donor);layout->addWidget(new QLabel("Dismiss",&donor));
        QTimer::singleShot(0,&donor,[&](){page(host)->close();});
        require(MobileMenuPage::exec(donor,navigation)==QDialog::Rejected,"outside dismissal must cancel page");settle();require(resumed==1,"outside dismissal unexpectedly reopened menu");
    }
    {
        QWidget floating(&host);floating.setGeometry(0,0,600,700);floating.hide();
        QMenu source("Settings");QAction wheel("Floating color wheel");wheel.setCheckable(true);wheel.setProperty("mobileKeepMenuOpen",true);source.addAction(&wheel);
        QObject::connect(&wheel,&QAction::triggered,&floating,[&](){floating.show();floating.raise();});
        QMenu child("Submenu");source.addMenu(&child);child.addAction("Leaf");
        mobileShowMenu(&host,&anchor,&source);settle();QPointer<MobileTransientPanel> panel=page(host);require(panel,"menu missing");
        auto *list=panel->findChild<QListWidget*>();require(list && list->count()==3,"menu rows mismatch");
        Q_EMIT list->itemClicked(list->item(1));settle();
        require(panel && panel->isVisible() && wheel.isChecked(),"wheel toggle closed menu");
        require(panel->isAncestorOf(host.childAt(panel->geometry().center())),"new floating widget covered the settings menu");
        require(list->item(1)->text().startsWith(QStringLiteral("✓")) && list->item(0)->text()==QString("Settings"),"toggle checkmark/title did not refresh correctly");
        Q_EMIT list->itemClicked(list->item(1));settle();require(panel && !wheel.isChecked(),"second toggle lost menu");
        Q_EMIT list->itemClicked(list->item(2));settle();require(!panel,"submenu did not replace parent menu");
        auto *sub=page(host);auto *rows=sub->findChild<QListWidget*>();require(rows->item(1)->text().contains("Back"),"submenu Back missing");
        Q_EMIT rows->itemClicked(rows->item(1));settle();require(page(host),"submenu Back did not return");page(host)->close();settle();
    }
    {
        QPointer<QWidget> doomed=new QWidget;doomed->resize(400,500);doomed->show();
        QDialog donor;auto *layout=new QVBoxLayout(&donor);layout->addWidget(new QLabel("Close host",&donor));
        QTimer::singleShot(0,&donor,[&](){delete doomed.data();});
        require(MobileMenuPage::exec(donor,{doomed,nullptr,[]{},{}})==QDialog::Rejected,"host destruction stranded settings page");
    }
    {
        host.resize(600,700);
        QMenu source("Commands");auto *action=source.addAction("Short command");
        action->setProperty("mobileKeepMenuOpen",true);
        mobileShowMenu(&host,&anchor,&source);settle();auto *panel=page(host);
        auto *list=panel->findChild<QListWidget*>();auto *row=list->item(1);
        const int compact=row->sizeHint().height();
        action->setText("A much longer native command that needs several readable lines when the phone window is narrow");
        action->setEnabled(false);settle();
        require(!(row->flags()&Qt::ItemIsEnabled),"live menu did not reflect disabled command");
        require(row->sizeHint().height()>compact,"changed command text retained its short row height");
        const int wide=row->sizeHint().height();host.resize(210,700);settle();settle();
        require(row->sizeHint().height()>wide,"narrow window did not reflow wrapped menu rows");
        require(list->horizontalScrollBar()->maximum()==0,"wrapped menu introduced horizontal scrolling");
        action->setVisible(false);settle();require(row->isHidden(),"hidden native command stayed in open menu");
        action->setVisible(true);action->setEnabled(true);action->setText("Short command");settle();
        require(!row->isHidden() && (row->flags()&Qt::ItemIsEnabled),"command did not return to live menu");
        require(row->sizeHint().height()==compact,"short command retained excessive wrapped height");
        delete action;settle();require(row->isHidden(),"deleted command stayed in live menu");
        panel->close();settle();host.resize(600,700);
    }
    qInfo("PASS: anchored settings pages, nested Back, edit preservation, outside/host dismissal persistent live menu states and responsive wrapped command rows");
}