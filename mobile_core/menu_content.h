/* SPDX-License-Identifier: GPL-2.0-or-later */
#pragma once
#include <QWidget>
#include <QFormLayout>
#include <QLabel>
#include <QScrollArea>
#include <QCheckBox>
#include <QPainter>
#include <QStyleOptionButton>
#include <QEvent>
#include <QTimer>
#include <QVBoxLayout>
#include <QListWidget>
#include <QCoreApplication>

class MobileMenuCheckBox final:public QCheckBox {
public:
    explicit MobileMenuCheckBox(const QString &text,QWidget *parent=nullptr):QCheckBox(text,parent){
        QSizePolicy policy(QSizePolicy::Expanding,QSizePolicy::Minimum);policy.setHeightForWidth(true);setSizePolicy(policy);
    }
    explicit MobileMenuCheckBox(QWidget *parent=nullptr):MobileMenuCheckBox(QString(),parent){}
    int heightForWidth(int width) const override {
        const int indent=style()->pixelMetric(QStyle::PM_IndicatorWidth,nullptr,this)+10;
        return qMax(40,fontMetrics().boundingRect(QRect(0,0,qMax(1,width-indent),10000),Qt::TextWordWrap|Qt::TextShowMnemonic,text()).height()+12);
    }
    QSize sizeHint() const override{return QSize(180,heightForWidth(180));}
    QSize minimumSizeHint() const override{return QSize(60,40);}
protected:
    bool hitButton(const QPoint &point) const override{return rect().contains(point);}
    void paintEvent(QPaintEvent *) override {
        QStyleOptionButton option;initStyleOption(&option);option.text.clear();QPainter painter(this);
        style()->drawControl(QStyle::CE_CheckBox,&option,&painter,this);
        const int indent=style()->pixelMetric(QStyle::PM_IndicatorWidth,&option,this)+10;
        painter.setPen(palette().color(isEnabled()?QPalette::Active:QPalette::Disabled,QPalette::WindowText));
        painter.drawText(rect().adjusted(indent,3,-3,-3),Qt::AlignVCenter|Qt::TextWordWrap|Qt::TextShowMnemonic,text());
    }
};
namespace MobileMenuContent {
inline QRect logicalKeyboardRect(const QRectF &native,qreal pixelRatio,const QPoint &hostOffset={},const QSize &windowSize={}) {
    const qreal scale=pixelRatio>0?pixelRatio:1;
    QRect result=QRectF(native.x()/scale,native.y()/scale,native.width()/scale,native.height()/scale)
        .translated(-hostOffset).toAlignedRect();
    // The pinned Android bridge mixes screen X/display height with window Y
    // in freeform mode. A docked IME spans the window: retain its local top
    // edge and normalize the other edges to that window, not the display.
    if(!result.isEmpty() && windowSize.isValid() && result.width()*10>=windowSize.width()*9) {
        result.setLeft(-hostOffset.x());
        result.setRight(windowSize.width()-hostOffset.x()-1);
        result.setBottom(windowSize.height()-hostOffset.y()-1);
    }
    return result;
}

// Keep a form's fixed actions above a docked keyboard. Floating keyboards
// should not collapse the whole form, and unrelated windows are unchanged.
inline QRect fitAboveKeyboard(const QRect &requested,const QRect &bounds,const QRect &keyboard) {
    const QRect overlap=bounds.intersected(keyboard);
    if(overlap.isEmpty() || overlap.width()<bounds.width()/2 ||
       keyboard.bottom()<bounds.bottom()-2)return requested;
    QRect room=bounds.adjusted(8,8,-8,-8);
    room.setBottom(qMin(room.bottom(),overlap.top()-8));
    if(!room.isValid())return requested;
    const QSize size=requested.size().boundedTo(room.size());
    return QRect(QPoint(qBound(room.left(),requested.left(),room.right()-size.width()+1),
                        qBound(room.top(),requested.top(),room.bottom()-size.height()+1)),size);
}

// Action labels can change while open, and fold/split-screen changes width.
// Measure the actual viewport rather than freezing heights at initial creation.
class ActionRows final:public QObject {
    QListWidget *m_list;bool m_pending=false;
public:
    explicit ActionRows(QListWidget *list):QObject(list),m_list(list){
        list->setWordWrap(true);list->setTextElideMode(Qt::ElideNone);
        list->installEventFilter(this);list->viewport()->installEventFilter(this);
        connect(list->model(),&QAbstractItemModel::dataChanged,this,[this](){update();});
        connect(list->model(),&QAbstractItemModel::rowsInserted,this,[this](){update();});
        update();
    }
    void update(){
        if(m_pending)return;m_pending=true;QTimer::singleShot(0,this,[this](){
            m_pending=false;bool changed=false;int total=0;
            const int available=qMax(1,m_list->viewport()->width()-24);
            for(int i=0;i<m_list->count();++i){
                auto *item=m_list->item(i);if(item->isHidden())continue;
                const QFontMetrics metrics(item->font().resolve(m_list->font()));
                const int width=qMax(1,available-(item->icon().isNull()?0:qMax(m_list->iconSize().width(),m_list->style()->pixelMetric(QStyle::PM_SmallIconSize,nullptr,m_list))+8));
                const QSize size(0,qMax(40,metrics.boundingRect(QRect(0,0,width,10000),Qt::TextWordWrap,item->text()).height()+12));
                total+=size.height();
                if(item->sizeHint()!=size){item->setSizeHint(size);changed=true;}
            }
            if(m_list->property("mobileContentSizedList").toBool())m_list->setMaximumHeight(total+2*m_list->frameWidth());
            if(changed)for(auto *parent=m_list->parentWidget();parent;parent=parent->parentWidget())
                if(parent->property("_mobileMenuPanel").toBool()){
                    QCoreApplication::postEvent(parent,new QEvent(QEvent::LayoutRequest));break;
                }
        });
    }
    bool eventFilter(QObject *,QEvent *event) override {
        if(event->type()==QEvent::Resize || event->type()==QEvent::Show || event->type()==QEvent::FontChange)update();
        return false;
    }
};
inline int bodyHeight(QWidget *body,int width) {
    auto *layout=body?body->layout():nullptr;if(!layout)return body?body->sizeHint().height():0;
    return qMax(layout->totalMinimumSize().height(),layout->hasHeightForWidth()?layout->totalHeightForWidth(width):layout->totalSizeHint().height());
}
class ScrollBody final:public QObject {
    QScrollArea *m_area;bool m_pending=false;
public:
    explicit ScrollBody(QScrollArea *area):QObject(area),m_area(area){
        setObjectName(QStringLiteral("_mobileScrollBody"));area->viewport()->installEventFilter(this);area->widget()->installEventFilter(this);update();
    }
    void update(){
        if(m_pending)return;m_pending=true;QTimer::singleShot(0,this,[this](){
            m_pending=false;auto *body=m_area->widget();if(!body)return;
            const int height=bodyHeight(body,m_area->viewport()->width());
            if(body->minimumHeight()!=height)body->setMinimumHeight(height);
            for(auto *parent=m_area->parentWidget();parent;parent=parent->parentWidget())if(parent->property("_mobileMenuPanel").toBool()){
                QCoreApplication::postEvent(parent,new QEvent(QEvent::LayoutRequest));break;
            }
        });
    }
    bool eventFilter(QObject *,QEvent *event) override {
        if(event->type()==QEvent::Resize || event->type()==QEvent::Show || event->type()==QEvent::LayoutRequest)update();return false;
    }
};
inline void fit(QWidget *root) {
    if(!root)return;
    for(auto *form:root->findChildren<QFormLayout*>()) {
        // Separate spanning rows give labels their full available width and
        // propagate wrapped text height, including Android's larger fonts.
        for(int row=form->rowCount()-1;row>=0;--row){
            auto *item=form->itemAt(row,QFormLayout::LabelRole);
            auto *label=item?qobject_cast<QLabel*>(item->widget()):nullptr;if(!label)continue;
            auto taken=form->takeRow(row);auto *group=new QWidget(form->parentWidget());group->setProperty("_mobileFormRow",true);
            auto *stack=new QVBoxLayout(group);stack->setContentsMargins(0,0,0,0);stack->setSpacing(4);
            label->setWordWrap(true);label->setMinimumWidth(0);label->setMaximumWidth(QWIDGETSIZE_MAX);label->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Minimum);
            label->setProperty("_mobileFormLabel",true);stack->addWidget(label);delete taken.labelItem;
            if(taken.fieldItem){
                if(auto *field=taken.fieldItem->widget()){stack->addWidget(field);delete taken.fieldItem;}
                else if(auto *layout=taken.fieldItem->layout())stack->addLayout(layout);
            }
            form->insertRow(row,group);
        }
        form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);form->setFormAlignment(Qt::AlignLeft|Qt::AlignTop);form->setVerticalSpacing(7);
    }
    for(auto *label:root->findChildren<QLabel*>())if(!label->text().isEmpty() && label->sizePolicy().horizontalPolicy()!=QSizePolicy::Ignored){
        label->setWordWrap(true);label->setMinimumWidth(0);label->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Minimum);
    }
    for(auto *area:root->findChildren<QScrollArea*>())if(area->widgetResizable() && area->widget()) {
        auto *body=area->widget();QPalette palette=body->palette();palette.setColor(QPalette::Window,QColor("#25262b"));body->setPalette(palette);body->setAutoFillBackground(true);body->setMinimumWidth(0);body->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        if(body->layout())body->layout()->setSizeConstraint(QLayout::SetNoConstraint);
        if(!area->findChild<QObject*>(QStringLiteral("_mobileScrollBody"),Qt::FindDirectChildrenOnly))new ScrollBody(area);
    }
}
inline int desiredHeight(QWidget *root,int width,int fallback){
    int desired=qMax(fallback,bodyHeight(root,width));
    for(auto *area:root->findChildren<QScrollArea*>())if(area->isVisibleTo(root) && area->widget()){
        const int chrome=qMax(0,root->height()-area->viewport()->height());
        desired=qMax(desired,chrome+bodyHeight(area->widget(),qMax(60,area->viewport()->width())));
    }
    for(auto *view:root->findChildren<QAbstractItemView*>())if(view->isVisibleTo(root) && view->model()){
        const int rows=qMin(2000,view->model()->rowCount());
        int content=rows*qMax(40,view->sizeHintForRow(0));
        if(auto *list=qobject_cast<QListWidget*>(view)){content=0;for(int i=0;i<rows;++i)content+=qMax(40,list->sizeHintForRow(i));}
        desired=qMax(desired,qMax(0,root->height()-view->viewport()->height())+content);
    }
    return desired;
}
}
