/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <QApplication>
#include <QLineEdit>
#include <QVBoxLayout>
#include <QEventLoop>
#include <QTimer>
#include <QDialogButtonBox>
#include <QPushButton>
#include "mobile_core/studio_text_input.h"

// Suppress the editor's own mouse focus handling so that focus changes
// demonstrate the actual StudioTextInput deferred activation path.
class TestEditor final : public QLineEdit {
protected:
    void mousePressEvent(QMouseEvent *e) override { e->accept(); }
    void mouseMoveEvent(QMouseEvent *e) override { e->accept(); }
    void mouseReleaseEvent(QMouseEvent *e) override { e->accept(); }
};

static void settle()
{
    QEventLoop loop;
    QTimer::singleShot(30,&loop,&QEventLoop::quit);
    loop.exec();
}

static void sendMouse(QWidget *widget,QEvent::Type type,const QPoint &pos)
{
    QMouseEvent event(type,QPointF(pos),QPointF(widget->mapToGlobal(pos)),
        type==QEvent::MouseMove?Qt::NoButton:Qt::LeftButton,
        type==QEvent::MouseButtonRelease?Qt::NoButton:Qt::LeftButton,Qt::NoModifier);
    QApplication::sendEvent(widget,&event);
}

int main(int argc,char **argv)
{
    QApplication app(argc,argv);
    StudioTextInput filter;
    app.installEventFilter(&filter);
    QWidget window;
    QVBoxLayout layout(&window);
    QLineEdit anchor;
    TestEditor editor;
    layout.addWidget(&anchor);
    layout.addWidget(&editor);
    window.resize(320,180);
    window.show();
    window.activateWindow();
    settle();
    anchor.setFocus();
    if(!anchor.hasFocus())return 1;
    const QPoint tap=editor.rect().center();
    sendMouse(&editor,QEvent::MouseButtonPress,tap);
    sendMouse(&editor,QEvent::MouseButtonRelease,tap);
    settle();
    if(!editor.hasFocus())return 2;
    anchor.setFocus();
    sendMouse(&editor,QEvent::MouseButtonPress,tap);
    sendMouse(&editor,QEvent::MouseMove,tap+QPoint(QApplication::startDragDistance()+5,0));
    sendMouse(&editor,QEvent::MouseMove,tap);
    sendMouse(&editor,QEvent::MouseButtonRelease,tap);
    settle();
    if(!anchor.hasFocus())return 3;
    sendMouse(&editor,QEvent::MouseButtonPress,tap);
    QEvent deactivate(QEvent::ApplicationDeactivate);
    QApplication::sendEvent(&app,&deactivate);
    sendMouse(&editor,QEvent::MouseButtonRelease,tap);
    settle();
    if(editor.hasFocus())return 4;
    auto *temporary=new TestEditor;
    layout.addWidget(temporary);
    temporary->show();
    settle();
    const QPoint tempTap=temporary->rect().center();
    sendMouse(temporary,QEvent::MouseButtonPress,tempTap);
    sendMouse(temporary,QEvent::MouseButtonRelease,tempTap);
    delete temporary;
    settle();

    // Text prompts must request editor activation even without a tap. Put
    // focus on Cancel after show to distinguish our deferred path from Qt's
    // ordinary initial QInputDialog focus.
    QInputDialog rename(&window);
    rename.setInputMode(QInputDialog::TextInput);
    rename.setTextValue("Drawing name");
    rename.setWindowModality(Qt::ApplicationModal);
    rename.show();
    auto *buttons=rename.findChild<QDialogButtonBox*>();
    auto *name=rename.findChild<QLineEdit*>();
    if(!buttons || !name)return 5;
    buttons->button(QDialogButtonBox::Cancel)->setFocus();
    settle();
    if(!name->hasFocus() || name->selectedText()!=QStringLiteral("Drawing name"))return 6;
    rename.reject();
    settle();

    // A canceled prompt or a newly opened modal must not receive a delayed
    // focus/keyboard request from a previous interaction.
    anchor.setFocus();
    StudioTextInput::activateEditor(&editor,true);
    QDialog other(&window);
    other.setWindowModality(Qt::ApplicationModal);
    QVBoxLayout otherLayout(&other);
    QLineEdit otherEditor;
    otherLayout.addWidget(&otherEditor);
    other.show();otherEditor.setFocus();
    settle();
    if(!otherEditor.hasFocus())return 7;
    other.reject();window.activateWindow();settle();
    anchor.setFocus();
    StudioTextInput::activateEditor(&editor,true);
    editor.hide();settle();
    if(!anchor.hasFocus())return 8;
    editor.show();editor.setReadOnly(true);
    StudioTextInput::activateEditor(&editor,true);settle();
    if(!anchor.hasFocus())return 9;
    editor.setReadOnly(false);
    auto *queued=new QLineEdit(&window);
    queued->show();StudioTextInput::activateEditor(queued);delete queued;settle();

    QInputDialog number(&window);
    number.setInputMode(QInputDialog::IntInput);
    number.show();
    auto *numberButtons=number.findChild<QDialogButtonBox*>();
    numberButtons->button(QDialogButtonBox::Cancel)->setFocus();settle();
    if(!numberButtons->button(QDialogButtonBox::Cancel)->hasFocus())return 10;
    number.reject();
    app.removeEventFilter(&filter);
    qInfo("PASS: automatic text-dialog activation and selection, modal/hidden/read-only/deleted guards, numeric prompts and deferred touch focus");
    return 0;
}
