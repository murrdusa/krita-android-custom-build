/* SPDX-License-Identifier: GPL-2.0-or-later */
#pragma once
#include <QApplication>
#include <QInputMethod>
#include <QInputDialog>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPlainTextEdit>
#include <QTextEdit>
#include <QTouchEvent>
#include <QTabletEvent>
#include <QTimer>
#include <QPointer>
#include <QDebug>
#include <QWindow>

class StudioTextInput final : public QObject
{
public:
    using QObject::QObject;

    // A dialog's initial focus does not count as an Android editor tap.
    // Wait until its surface is shown and focus has reached the editor before
    // requesting the IME; keep the same ordering for touch/pen activation.
    static void activateEditor(QWidget *widget,bool selectAll=false)
    {
        const QPointer<QWidget> editor=textEditor(widget);
        if(!editor)return;
        QTimer::singleShot(0,editor.data(),[editor,selectAll]() {
            if(selectAll)qInfo() << "Mobile Studio: text prompt activation"
                << QGuiApplication::applicationState() << canActivate(editor);
            if(!canActivate(editor))return;
            editor->setFocus(Qt::OtherFocusReason);
            if(!editor)return;
            if(selectAll)if(auto *line=qobject_cast<QLineEdit*>(editor.data()))line->selectAll();
            if(!editor)return;
            QTimer::singleShot(0,editor.data(),[editor,selectAll]() {
                if(selectAll)qInfo() << "Mobile Studio: text prompt input request"
                    << QGuiApplication::applicationState() << (editor && editor->hasFocus())
                    << (QGuiApplication::focusObject()==editor.data())
                    << (QGuiApplication::focusWindow()!=nullptr);
                if(!canActivate(editor) || !editor->hasFocus())return;
                auto *input=QGuiApplication::inputMethod();
                input->update(Qt::ImEnabled|Qt::ImHints|Qt::ImCursorRectangle);
                input->show();
            });
        });
    }

protected:
    bool eventFilter(QObject *object,QEvent *event) override
    {
        QPoint global;
        bool start=false,end=false;
        switch(event->type()) {
        case QEvent::Show:
            if(auto *dialog=qobject_cast<QInputDialog*>(object))
                if(dialog->inputMode()==QInputDialog::TextInput)
                    activateEditor(dialog->findChild<QLineEdit*>(),true);
            return false;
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
                    activateEditor(m_target);
                }
                m_target.clear();
            }
        }
        return false;
    }

private:
    static bool canActivate(const QPointer<QWidget> &editor)
    {
        if(!editor || !editor->isVisible() || !textEditor(editor.data()))return false;
        auto *modal=QApplication::activeModalWidget();
        return !modal || modal==editor->window();
    }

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
