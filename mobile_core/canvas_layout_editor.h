/* SPDX-License-Identifier: GPL-2.0-or-later */
#pragma once

#include <QApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPointer>
#include <QPushButton>
#include <QResizeEvent>
#include <QTabletEvent>
#include <QTouchEvent>
#include <QTimer>
#include <QElapsedTimer>
#include <QPixmap>
#include <QTransform>
#include <QStringList>
#include "layout_snap.h"
#include <functional>

class MobileCanvasLayoutEditor final : public QWidget
{
public:
    struct Command {
        QString id;
        QRect rect;
        QPixmap image;
    };
    struct Target {
        QPointer<QWidget> widget;
        QSize minimum;
        bool rotatable=false;
        std::function<void(const QRect &,bool)> save;
        QString rotateLabel;
        Qt::Orientations thicknessAxis={};
        QVector<Command> commands,fixedCommands;
        QRect commandViewport;
        bool commandVertical=false;
        int commandSpacing=0;
        QPixmap background;
        std::function<void(const QStringList &)> saveOrder;
        std::function<QSize(const QSize &,bool)> fitSize;
    };

    MobileCanvasLayoutEditor(QWidget *canvas,const QVector<Target> &targets,
                             std::function<void()> finished,
                             std::function<void()> workspaceOptions={})
        : QWidget(canvas),m_finished(std::move(finished))
    {
        setObjectName(QStringLiteral("_mobileCanvasLayoutEditor"));
        setAccessibleName(tr("Edit UI Layout"));
        setAccessibleDescription(tr("Drag panels to snap them together. Hold a toolbar tool to reorder it."));
        m_reorderHold.setSingleShot(true);
        m_reorderHold.setInterval(450);
        connect(&m_reorderHold,&QTimer::timeout,this,[this]() {startReorder();});
        m_reorderScroll.setInterval(90);
        connect(&m_reorderScroll,&QTimer::timeout,this,[this]() {scrollReorder();});
        setAttribute(Qt::WA_AcceptTouchEvents);
        setFocusPolicy(Qt::StrongFocus);
        setStyleSheet(QStringLiteral(
            "QPushButton{background:#252529;color:#ffffff;border:1px solid #a0c1d2;"
            "border-radius:8px;padding:4px;}"
            "QPushButton:pressed{background:#365c78;}"));
        m_done=new QPushButton(tr("Done"),this);
        m_cancel=new QPushButton(tr("Cancel"),this);
        m_rotate=new QPushButton(tr("Rotate toolbar"),this);
        connect(m_done,&QPushButton::clicked,this,[this]() {closeEditor(true);});
        connect(m_cancel,&QPushButton::clicked,this,[this]() {closeEditor(false);});
        connect(m_rotate,&QPushButton::clicked,this,[this]() {
            if(m_selected<0)return;
            auto &item=m_items[m_selected];
            const QRect before=item.rect;
            item.rotated=!item.rotated;
            const QSize desired=fit(QSize(before.height(),before.width()),bounds().size());
            item.rect.setSize(item.target.fitSize?item.target.fitSize(desired,item.rotated):desired);
            item.rect.moveCenter(before.center());
            item.rect=clamp(item.rect,bounds());
            update();
        });
        if(workspaceOptions) {
            m_workspaces=new QPushButton(tr("Layouts…"),this);
            connect(m_workspaces,&QPushButton::clicked,this,std::move(workspaceOptions));
        }
        m_rotate->hide();
        setGeometry(canvas->rect());
        for(const auto &target:targets) {
            if(!target.widget || !target.widget->isVisible())continue;
            const QRect rect=target.widget->geometry();
            if(!rect.isValid())continue;
            QRect preview=rect;
            if(target.fitSize)preview.setSize(target.fitSize(rect.size(),false));
            preview=clamp(preview,bounds());
            m_items.append({target,rect,preview,target.background.isNull()?target.widget->grab():target.background,
                            false,target.commands,0});
        }
        for(const auto &item:m_items)item.target.widget->hide();

        show();
        raise();
        setFocus();
    }

    static QRectF relative(const QRect &rect,const QRect &bounds)
    {
        const qreal scale=qMax(1,qMin(bounds.width(),bounds.height()));
        const auto pos=rect.topLeft()-bounds.topLeft();
        return QRectF(qBound(0.0,pos.x()/qreal(qMax(1,bounds.width()-rect.width())),1.0),
                      qBound(0.0,pos.y()/qreal(qMax(1,bounds.height()-rect.height())),1.0),
                      rect.width()/scale,rect.height()/scale);
    }

    static QRect absolute(const QRectF &placement,const QRect &bounds)
    {
        const int scale=qMin(bounds.width(),bounds.height());
        const QSize size=fit(QSize(qRound(placement.width()*scale),
                                   qRound(placement.height()*scale)),bounds.size());
        return QRect(bounds.x()+qRound(placement.x()*(bounds.width()-size.width())),
                     bounds.y()+qRound(placement.y()*(bounds.height()-size.height())),
                     size.width(),size.height());
    }

    void closeEditor(bool save)
    {
        if(m_closing)return;
        m_closing=true;
        m_reorderHold.stop();m_reorderScroll.stop();
        // Restoring a control or saving its placement can rebuild the
        // workspace and synchronously destroy this editor. Keep the
        // completion callable alive and stop touching editor members
        // as soon as its QObject has been deleted.
        const QPointer<MobileCanvasLayoutEditor> alive(this);
        const auto finished=m_finished;
        hide();
        if(!alive)return;
        for(auto &item:m_items) {
            if(!item.target.widget)continue;
            item.target.widget->show();
            if(!alive)return;
            if(save && (item.rotated || item.rect!=item.original)) {
                const auto persist=item.target.save;
                const QRect placement=item.rect;
                const bool rotated=item.rotated;
                if(persist)persist(placement,rotated);
                if(!alive)return;
            }
            if(save && commandIds(item.commands)!=commandIds(item.target.commands)) {
                const auto persist=item.target.saveOrder;
                const auto order=commandIds(item.commands);
                if(persist)persist(order);
                if(!alive)return;
            }
        }
        if(finished)finished();
        if(alive)alive->deleteLater();
    }

protected:
    bool event(QEvent *event) override
    {
        switch(event->type()) {
        case QEvent::TouchBegin:
        case QEvent::TouchUpdate:
        case QEvent::TouchEnd:
        case QEvent::TouchCancel: {
            m_nativeInput.restart();
            auto *touch=static_cast<QTouchEvent*>(event);
#if QT_VERSION >= QT_VERSION_CHECK(6,0,0)
            const auto &points=touch->points();
            const auto point=points.isEmpty()?m_pointer:points.first().position().toPoint();
#else
            const auto &points=touch->touchPoints();
            const auto point=points.isEmpty()?m_pointer:points.first().pos().toPoint();
#endif
            if(event->type()==QEvent::TouchBegin && points.size()==1)begin(point);
            else if(event->type()==QEvent::TouchUpdate && points.size()==1)move(point);
            else if(event->type()==QEvent::TouchEnd) {move(point);finish();}
            else {
                if(m_active)m_items[m_selected].rect=m_initial;
                finish(false);
                update();
            }
            event->accept();
            return true;
        }
        case QEvent::Wheel:
        case QEvent::ContextMenu:
        case QEvent::ShortcutOverride:
            event->accept();
            return true;
        default:
            return QWidget::event(event);
        }
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        if(duplicateMouse(event)) {event->accept();return;}
        if(event->button()==Qt::LeftButton)begin(event->pos());
        event->accept();
    }

    void mouseMoveEvent(QMouseEvent *event) override {if(!duplicateMouse(event))move(event->pos());}
    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if(duplicateMouse(event)) {event->accept();return;}
        if(event->button()==Qt::LeftButton) { move(event->pos()); finish(); }
    }

    void tabletEvent(QTabletEvent *event) override
    {
        m_nativeInput.restart();
        if(event->type()==QEvent::TabletPress)begin(event->pos());
        else if(event->type()==QEvent::TabletMove)move(event->pos());
        else {move(event->pos());finish();}
        event->accept();
    }

    void keyPressEvent(QKeyEvent *event) override
    {
        if(event->key()==Qt::Key_Escape || event->key()==Qt::Key_Back)closeEditor(false);
        else event->accept();
    }

    void resizeEvent(QResizeEvent *event) override
    {
        if(event->oldSize().isValid() && event->oldSize()!=event->size()) {
            const QRect old=QRect(QPoint(),event->oldSize()).adjusted(2,2,-2,-2);
            if(old.isValid()) {
                for(auto &item:m_items) {
                    item.rect=absolute(relative(item.rect,old),bounds());
                    if(item.target.fitSize)item.rect.setSize(item.target.fitSize(item.rect.size(),item.rotated));
                    item.rect=clamp(item.rect,bounds());
                }
            }
            finish(false);
        }
        const int x=qMax(2,width()-190);
        const int y=qMax(2,height()-54);
        m_cancel->setGeometry(x,y,86,46);
        m_done->setGeometry(x+92,y,90,46);
        if(m_workspaces)m_workspaces->setGeometry(4,y,qMin(90,qMax(0,x-8)),46);
        const bool rotateBeside=x>=(m_workspaces?246:152);
        m_rotate->setGeometry(rotateBeside?x-150:x,rotateBeside?y:qMax(2,y-50),144,46);
    }

    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        painter.fillRect(rect(),QColor(12,16,22,100));
        if(m_active && !m_reordering) {
            painter.setPen(QPen(QColor("#8ae5ff"),1,Qt::DashLine));
            if(m_snapX.active)painter.drawLine(m_snapX.coordinate,bounds().top(),m_snapX.coordinate,bounds().bottom());
            if(m_snapY.active)painter.drawLine(bounds().left(),m_snapY.coordinate,bounds().right(),m_snapY.coordinate);
        }
        for(int i=0;i<m_items.size();++i) {
            const auto &item=m_items.at(i);
            const bool selected=i==m_selected;
            const auto transform=itemTransform(item);
            painter.save();
            painter.setTransform(transform,true);
            painter.drawPixmap(QRect(QPoint(),item.original.size()),item.image);
            painter.restore();
            if(!item.target.commands.isEmpty()) {
                painter.save();painter.setClipRect(item.rect);
                for(const auto &command:item.target.fixedCommands)
                    painter.drawPixmap(transform.mapRect(command.rect),command.image);
                painter.setClipRect(transform.mapRect(item.target.commandViewport),Qt::IntersectClip);
                const auto cells=commandRects(item);
                for(int j=0;j<item.commands.size();++j) {
                    const bool dragged=m_reordering && selected && j==m_dragCommand;
                    painter.setOpacity(dragged?0.25:1.0);
                    painter.drawPixmap(transform.mapRect(cells.at(j)),item.commands.at(j).image);
                }
                painter.restore();
                if(m_reordering && selected && m_dragCommand>=0) {
                    const auto &command=item.commands.at(m_dragCommand);
                    QRect ghost=transform.mapRect(QRect(QPoint(),command.rect.size()));
                    ghost.moveCenter(m_pointer);
                    painter.save();painter.setOpacity(0.9);
                    painter.drawPixmap(ghost,command.image);
                    painter.setPen(QPen(QColor("#8ae5ff"),2));painter.drawRect(ghost.adjusted(0,0,-1,-1));
                    painter.restore();
                }
            }
            painter.setPen(QPen(selected?QColor("#8ae5ff"):QColor("#91aab8"),selected?2:1));
            painter.setBrush(Qt::NoBrush);
            painter.drawRect(item.rect.adjusted(0,0,-1,-1));
            if(selected) {
                for(const auto &corner:corners(item.rect))
                    painter.fillRect(QRect(corner-QPoint(6,6),QSize(13,13)),QColor("#8ae5ff"));
            }
        }
    }

private:
    struct Item {
        Target target;
        QRect original,rect;
        QPixmap image;
        bool rotated;
        QVector<Command> commands;
        int scrollShift=0;
    };

    bool duplicateMouse(const QMouseEvent *event) const
    {
        return event->source()!=Qt::MouseEventNotSynthesized &&
               m_nativeInput.isValid() && m_nativeInput.elapsed()<400;
    }
    static QStringList commandIds(const QVector<Command> &commands)
    {
        QStringList result;for(const auto &command:commands)result.append(command.id);return result;
    }
    static QTransform itemTransform(const Item &item)
    {
        const qreal w=qMax(1,item.original.width()),h=qMax(1,item.original.height());
        if(item.rotated && !item.target.commands.isEmpty())
            return QTransform(0,item.rect.height()/w,item.rect.width()/h,0,item.rect.x(),item.rect.y());
        QTransform transform;
        if(item.rotated) {
            transform.translate(item.rect.x()+item.rect.width(),item.rect.y());
            transform.rotate(90);transform.scale(item.rect.height()/w,item.rect.width()/h);
        } else {
            transform.translate(item.rect.x(),item.rect.y());transform.scale(item.rect.width()/w,item.rect.height()/h);
        }
        return transform;
    }
    static QVector<QRect> commandRects(const Item &item)
    {
        QVector<QRect> result;if(item.target.commands.isEmpty())return result;
        QPoint origin=item.target.commands.first().rect.topLeft();
        if(item.target.commandVertical)origin.ry()+=item.scrollShift;else origin.rx()+=item.scrollShift;
        for(const auto &command:item.commands) {
            const QRect slot(origin,command.rect.size());result.append(slot);
            if(item.target.commandVertical)origin.ry()+=slot.height()+item.target.commandSpacing;
            else origin.rx()+=slot.width()+item.target.commandSpacing;
        }
        return result;
    }
    void startReorder()
    {
        if(!m_active || m_selected<0 || m_reorderCandidate<0)return;
        auto &item=m_items[m_selected];
        if(!item.target.widget)return;
        m_reordering=true;m_dragCommand=m_reorderCandidate;m_reorderCandidate=-1;
        m_reorderInitial=item.commands;m_initialScroll=item.scrollShift;
        m_snapX={};m_snapY={};m_reorderScroll.start();update();
    }
    void reorderAt(const QPoint &point)
    {
        if(!m_reordering || m_selected<0)return;
        auto &item=m_items[m_selected];
        const QPoint local=itemTransform(item).inverted().map(point);
        if(!item.target.commandViewport.contains(local)) {update();return;}
        const bool vertical=item.target.commandVertical;
        const int position=vertical?local.y():local.x();
        auto cells=commandRects(item);
        while(m_dragCommand+1<cells.size() && position>(vertical?cells[m_dragCommand+1].center().y():cells[m_dragCommand+1].center().x())) {
            item.commands.move(m_dragCommand,m_dragCommand+1);++m_dragCommand;cells=commandRects(item);
        }
        while(m_dragCommand>0 && position<(vertical?cells[m_dragCommand-1].center().y():cells[m_dragCommand-1].center().x())) {
            item.commands.move(m_dragCommand,m_dragCommand-1);--m_dragCommand;cells=commandRects(item);
        }
        update();
    }
    void scrollReorder()
    {
        if(!m_reordering || m_selected<0)return;
        auto &item=m_items[m_selected];
        const QPoint local=itemTransform(item).inverted().map(m_pointer);
        const auto viewport=item.target.commandViewport;
        const bool vertical=item.target.commandVertical;
        const int position=vertical?local.y():local.x();
        const int cross=vertical?local.x():local.y();
        if(cross<(vertical?viewport.left():viewport.top()) || cross>(vertical?viewport.right():viewport.bottom()))return;
        const int low=vertical?viewport.top():viewport.left(),high=(vertical?viewport.bottom():viewport.right())+1;
        const int direction=position<low+16?-1:position>high-16?1:0;
        if(!direction)return;
        const auto cells=commandRects(item);if(cells.isEmpty())return;
        const int first=vertical?cells.first().top():cells.first().left();
        const int last=(vertical?cells.last().bottom():cells.last().right())+1;
        if(last-first<=high-low)return;
        const int next=qBound(high-(last-first),first-direction*18,low);
        if(next==first)return;
        item.scrollShift+=next-first;reorderAt(m_pointer);
    }

    QRect bounds() const {return rect().adjusted(2,2,-2,-2);}
    static QSize fit(const QSize &size,const QSize &limit)
    {
        return size.width()>limit.width() || size.height()>limit.height()?
            size.scaled(limit,Qt::KeepAspectRatio):size;
    }

    static QRect clamp(QRect rect,const QRect &bounds)
    {
        rect.setSize(fit(rect.size(),bounds.size()));
        rect.moveTo(qBound(bounds.left(),rect.x(),bounds.right()-rect.width()+1),
                    qBound(bounds.top(),rect.y(),bounds.bottom()-rect.height()+1));
        return rect;
    }

    static QVector<QPoint> corners(const QRect &rect)
    {
        return {rect.topLeft(),rect.topRight(),rect.bottomLeft(),rect.bottomRight()};
    }

    void begin(const QPoint &point)
    {
        if(m_active || m_pressedControl)return;
        if(auto *button=qobject_cast<QPushButton*>(childAt(point))) {
            m_pressedControl=button;
            m_pointer=m_start=point;
            button->setDown(true);
            return;
        }
        m_handle=-1;
        if(m_selected>=0) {
            const auto handles=corners(m_items.at(m_selected).rect);
            for(int i=0;i<handles.size();++i)
                if((handles.at(i)-point).manhattanLength()<=20) {m_handle=i;break;}
        }
        if(m_handle<0) {
            m_selected=-1;
            for(int i=m_items.size()-1;i>=0;--i)
                if(m_items.at(i).rect.contains(point)) {m_selected=i;break;}
        }
        const bool rotatable=m_selected>=0 && m_items.at(m_selected).target.rotatable;
        if(rotatable) {
            const auto &label=m_items.at(m_selected).target.rotateLabel;
            m_rotate->setText(label.isEmpty()?tr("Rotate toolbar"):label);
        }
        m_rotate->setVisible(rotatable);
        if(m_selected>=0) {
            m_snapX={};m_snapY={};
            m_active=true;
            m_moved=false;
            m_pointer=m_start=point;
            m_initial=m_items.at(m_selected).rect;
            m_reorderHold.stop();m_reorderCandidate=-1;
            const auto &item=m_items.at(m_selected);
            if(m_handle<0 && item.commands.size()>1) {
                const QPoint local=itemTransform(item).inverted().map(point);
                if(item.target.commandViewport.contains(local)) {
                    const auto cells=commandRects(item);
                    for(int j=0;j<cells.size();++j)if(cells[j].contains(local)) {
                        m_reorderCandidate=j;m_reorderHold.start();break;
                    }
                }
            }
        }
        update();
    }

    void move(const QPoint &point)
    {
        m_pointer=point;
        if(m_pressedControl) {
            m_pressedControl->setDown(m_pressedControl->geometry().contains(point) &&
                (point-m_start).manhattanLength()<QApplication::startDragDistance());
            return;
        }
        if(!m_active || m_selected<0)return;
        if(m_reordering) {reorderAt(point);return;}
        if(m_reorderCandidate>=0) {
            const QPoint delta=point-m_start;
            const int slop=qMax(16,QApplication::startDragDistance()*2);
            if(QPoint::dotProduct(delta,delta)<slop*slop)return;
            m_reorderHold.stop();m_reorderCandidate=-1;
        }
        m_moved=m_moved || (point-m_start).manhattanLength()>=QApplication::startDragDistance();
        if(!m_moved)return;
        auto &item=m_items[m_selected];
        QVector<int> xs{bounds().left(),bounds().right()+1};
        QVector<int> ys{bounds().top(),bounds().bottom()+1};
        for(int i=0;i<m_items.size();++i) {
            if(i==m_selected)continue;
            const QRect r=m_items.at(i).rect;
            xs << r.left() << r.right()+1 << r.left()-MobileLayoutSnap::gap << r.right()+1+MobileLayoutSnap::gap;
            ys << r.top() << r.bottom()+1 << r.top()-MobileLayoutSnap::gap << r.bottom()+1+MobileLayoutSnap::gap;
        }

        const auto offset=point-m_start;
        if(m_handle<0) {
            QVector<QRect> others;
            for(int i=0;i<m_items.size();++i)if(i!=m_selected)others.append(m_items.at(i).rect);
            item.rect=MobileLayoutSnap::moved(m_initial.translated(offset),bounds(),others,m_snapX,m_snapY);
        } else {
            const auto originalCorners=corners(m_initial);
            const auto anchor=originalCorners.at(3-m_handle);
            const int signX=(m_handle%2)?1:-1,signY=(m_handle>=2)?1:-1;
            const auto moving=originalCorners.at(m_handle)+offset;
            const qreal w=qMax(1,m_initial.width()),h=qMax(1,m_initial.height());
            const qreal dx=(moving.x()-anchor.x())*signX+1;
            const qreal dy=(moving.y()-anchor.y())*signY+1;
            const qreal sx=MobileLayoutSnap::point(moving.x()+(signX>0?1:0),xs,m_snapX);
            const qreal sy=MobileLayoutSnap::point(moving.y()+(signY>0?1:0),ys,m_snapY);
            qreal factor=(dx*w+dy*h)/(w*w+h*h);
            const QSize minimum=item.rotated?item.target.minimum.transposed():item.target.minimum;
            const qreal limitX=(signX>0?bounds().right()-anchor.x()+1:anchor.x()-bounds().left()+1)/w;
            const qreal limitY=(signY>0?bounds().bottom()-anchor.y()+1:anchor.y()-bounds().top()+1)/h;
            QSize size;
            const auto thickness=item.target.thicknessAxis;
            if(thickness) {
                const bool width=(thickness==Qt::Horizontal)!=item.rotated;
                if(width)m_snapY.active=false;else m_snapX.active=false;
                const int limit=qMax(1,qRound(width?limitX*w:limitY*h));
                const int lower=qMin(limit,width?minimum.width():minimum.height());
                const int value=qBound(lower,qRound(width?dx+sx*signX:dy+sy*signY),limit);
                size=width?QSize(value,m_initial.height()):QSize(m_initial.width(),value);
            } else {
                if(m_snapX.active && (!m_snapY.active || qAbs(sx)<=qAbs(sy))) {
                    factor=(dx+sx*signX)/w;m_snapY.active=false;
                } else if(m_snapY.active) {factor=(dy+sy*signY)/h;m_snapX.active=false;}
                const qreal limit=qMin(limitX,limitY);
                factor=qBound(qMin(limit,qMax(minimum.width()/w,minimum.height()/h)),factor,limit);
                size=QSize(qMax(1,qRound(w*factor)),qMax(1,qRound(h*factor)));
            }
            if(item.target.fitSize)size=item.target.fitSize(size,item.rotated);
            item.rect=clamp(QRect(QPoint(anchor.x()+(signX<0?1-size.width():0),
                                         anchor.y()+(signY<0?1-size.height():0)),size),bounds());
            if(m_snapX.active && (signX>0?item.rect.right()+1:item.rect.left())!=m_snapX.coordinate)m_snapX.active=false;
            if(m_snapY.active && (signY>0?item.rect.bottom()+1:item.rect.top())!=m_snapY.coordinate)m_snapY.active=false;
        }
        update();
    }

    void finish(bool accept=true)
    {
        m_reorderHold.stop();m_reorderScroll.stop();m_reorderCandidate=-1;
        if(m_reordering && m_selected>=0) {
            auto &item=m_items[m_selected];
            const QPoint local=itemTransform(item).inverted().map(m_pointer);
            if(!accept || !item.target.commandViewport.contains(local)) {
                item.commands=m_reorderInitial;item.scrollShift=m_initialScroll;
            }
        }
        m_reordering=false;m_dragCommand=-1;m_reorderInitial.clear();
        update();
        m_active=false;
        m_snapX={};m_snapY={};
        auto *button=m_pressedControl.data();
        m_pressedControl.clear();
        if(!button)return;
        const bool click=accept && button->isDown();
        button->setDown(false);
        if(click)button->click();
    }

    QVector<Item> m_items;
    std::function<void()> m_finished;
    QPushButton *m_done=nullptr,*m_cancel=nullptr,*m_rotate=nullptr,*m_workspaces=nullptr;
    QPointer<QPushButton> m_pressedControl;
    int m_selected=-1,m_handle=-1;
    bool m_active=false,m_moved=false,m_closing=false;
    QPoint m_start,m_pointer;
    QRect m_initial;
    MobileLayoutSnap::Lock m_snapX,m_snapY;
    QTimer m_reorderHold,m_reorderScroll;
    QElapsedTimer m_nativeInput;
    QVector<Command> m_reorderInitial;
    int m_reorderCandidate=-1,m_dragCommand=-1,m_initialScroll=0;
    bool m_reordering=false;
};
