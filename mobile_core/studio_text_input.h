/* SPDX-License-Identifier: GPL-2.0-or-later */
#pragma once
#include <QApplication>
#include <QInputMethod>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPlainTextEdit>
#include <QTextEdit>
#include <QTouchEvent>
#include <QTabletEvent>
#include <QTimer>
#include <QPointer>

class StudioTextInput final : public QObject
{
public:
    using QObject::QObject;

protected:
    bool eventFilter(QObject *object,QEvent *event) override
    {
        QPoint global;
        bool start=false,end=false;
        switch(event->type()) {
        case QEvent::MouseButtonPress:
        case QEvent::MouseButtonRelease:
        case QEvent::MouseMove: {
            const auto *mouse=static_cast<QMouseEvent*>(event);
            if(event->type()==QEvent::MouseMove) {
                if(!m_target || !(mouse->buttons() & Qt::LeftButton))return false;
            } else if(mouse->button()!=Qt::LeftButton)return false;
            start=event->type()==QEvent::MouseButtonPress;
            end=event->type()==QEvent::MouseButtonRelease;
            global=mouse->globalPos();
            break;
        }
        case QEvent::TabletPress:
        case QEvent::TabletRelease:
        case QEvent::TabletMove:
            if(event->type()==QEvent::TabletMove && !m_target)return false;
            start=event->type()==QEvent::TabletPress;
            end=event->type()==QEvent::TabletRelease;
            global=static_cast<QTabletEvent*>(event)->globalPos();
            break;
        case QEvent::TouchBegin:
        case QEvent::TouchUpdate:
        case QEvent::TouchEnd: {
            const auto &points=static_cast<QTouchEvent*>(event)->touchPoints();
            if(points.size()>1 || (points.isEmpty() && event->type()!=QEvent::TouchEnd)) {
                m_target.clear();
                return false;
            }
            global=points.isEmpty()?m_last:points.first().screenPos().toPoint();
            start=event->type()==QEvent::TouchBegin;
            end=event->type()==QEvent::TouchEnd;
            break;
        }
        case QEvent::ApplicationDeactivate:
        case QEvent::TouchCancel:
            m_target.clear();
            return false;
        default:
            return false;
        }
        m_last=global;
        if(start) {
            m_target=textEditor(qobject_cast<QWidget*>(object));
            if(!m_target)m_target=textEditor(QApplication::widgetAt(global));
            m_start=global;
        } else {
            if((global-m_start).manhattanLength()>=QApplication::startDragDistance())
                m_target.clear();
            if(end) {
                if(m_target && m_target->rect().contains(m_target->mapFromGlobal(global))) {
                    const QPointer<QWidget> editor=m_target;
                    QTimer::singleShot(0,editor.data(),[editor]() {
                        if(!editor || !editor->isVisible() || !textEditor(editor.data()))return;
                        editor->setFocus(Qt::MouseFocusReason);
                        if(!editor)return;
                        QTimer::singleShot(0,editor.data(),[editor]() {
                            if(!editor || !editor->isVisible() || !editor->hasFocus() || !textEditor(editor.data()))return;
                            auto *input=QGuiApplication::inputMethod();
                            input->update(Qt::ImEnabled|Qt::ImHints|Qt::ImCursorRectangle);
                            input->show();
                        });
                    });
                }
                m_target.clear();
            }
        }
        return false;
    }

private:
    static QWidget *textEditor(QWidget *widget)
    {
        for(;widget && widget->isEnabled();widget=widget->parentWidget()) {
            if(auto *line=qobject_cast<QLineEdit*>(widget))
                return line->isReadOnly()?nullptr:line;
            if(auto *plain=qobject_cast<QPlainTextEdit*>(widget))
                return plain->isReadOnly()?nullptr:plain;
            if(auto *rich=qobject_cast<QTextEdit*>(widget))
                return rich->isReadOnly()?nullptr:rich;
            if(widget->isWindow())break;
        }
        return nullptr;
    }

    QPointer<QWidget> m_target;
    QPoint m_start,m_last;
};
