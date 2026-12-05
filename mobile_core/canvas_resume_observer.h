/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Resume a native canvas activation after its Qt window becomes visible.
 * A deferred activation may run while Android has paused/hidden the
 * window; never lose that activation permanently.
 *
 * Qt-only: no Krita engine, desktop MDI, or additional painting state.
 */
#pragma once
#if defined(Q_OS_ANDROID) || defined(KRITA_MOBILE_QT_TEST)
#include <QEvent>
#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QWidget>
#include <QWindow>
#include <functional>
#include <utility>

// Pure Qt policy used by the native GL first-swap observer. Keep the
// capped exponential backoff testable without constructing KisView or
// an Android OpenGL surface.
class MobileFirstSwapRetryPolicy final
{
public:
    static int boundedAttempt(int stored)
    {
        return qBound(0,stored,3);
    }
    static int timeoutMs(int stored)
    {
        return 2000 << boundedAttempt(stored);
    }
    static int afterTimeoutScheduled(int stored)
    {
        return qMin(boundedAttempt(stored)+1,3);
    }
    static int afterSurfaceReady()
    {
        // A restored GL context may be valid before its next swap
        // notification. Future context losses should start at 2 s.
        return 0;
    }
};

class MobileCanvasResumeObserver final : public QObject
{
public:
    static MobileCanvasResumeObserver *attach(
        QWidget *window,QWidget *canvasRoot,QObject *owner,
        std::function<void()> activate,QWidget *paintSurface=nullptr)
    {
        if(!window || !canvasRoot || !owner || !activate)return nullptr;
        auto *observer=new MobileCanvasResumeObserver(
            window,canvasRoot,owner,std::move(activate));
        observer->m_paintSurface=paintSurface;
        if(paintSurface && paintSurface!=window && paintSurface!=canvasRoot)
            paintSurface->installEventFilter(observer);
        // The view manager may outlive a replaced native canvas root
        // or Android window. Do not retain an observer on its old GL
        // surface until the entire manager finally shuts down.
        QObject::connect(window,&QObject::destroyed,observer,
                         &QObject::deleteLater);
        if(canvasRoot!=window)
            QObject::connect(canvasRoot,&QObject::destroyed,observer,
                             &QObject::deleteLater);
        window->installEventFilter(observer);
        if(canvasRoot!=window)canvasRoot->installEventFilter(observer);
        // On Android the first QWidget::Show can precede exposure of
        // the native surface. That first exposure must activate and
        // repaint the real OpenGL canvas just like a resume does.
        observer->syncSurface();
        observer->request();
        return observer;
    }

    // Coalesce bursts of Show/WindowActivate into one event-loop turn.
    // The caller revalidates the actual selected view before activating.
    void request()
    {
        if(m_queued)return;
        m_queued=true;
        QTimer::singleShot(0,this,[this]() {
            m_queued=false;
            if(!m_window || !m_root || !m_window->isVisible() ||
               !m_root->isVisible())return;
            // Activation may close the last native canvas and destroy
            // this observer as a side effect. Invoke a local copy: the
            // std::function stored on this QObject must not be freed
            // while its own operator() is still executing.
            const auto activate=m_activate;
            if(activate)activate();
        });
    }

protected:
    bool eventFilter(QObject *watched,QEvent *event) override
    {
        if(watched==m_paintSurface.data() &&
           event->type()==QEvent::DynamicPropertyChange &&
           static_cast<QDynamicPropertyChangeEvent*>(event)->propertyName()==
               "_mobileCanvasGLInitialized") {
            // initializeGL can follow the first activation, before any
            // frameSwapped/Expose notification. Retry after Qt returns from
            // initialization instead of depending on a later screen refresh.
            request();
        } else if(watched==m_surface.data() &&
           event->type()==QEvent::Expose) {
            request();
        } else if((watched==m_window.data() ||
                   watched==m_root.data() || watched==m_paintSurface.data()) &&
                  (event->type()==QEvent::Show ||
                   event->type()==QEvent::WindowActivate ||
                   ((watched==m_root.data() || watched==m_paintSurface.data()) && (event->type()==QEvent::Resize ||
                                              event->type()==QEvent::LayoutRequest)))) {
            request();
        }
        if(watched==m_window.data() &&
           event->type()==QEvent::WinIdChange) {
            // Android surface recreation can replace a still-live
            // QWindow, not merely a destroyed/null previous handle.
            // Stop observing the old surface and resume on the new one.
            syncSurface();
            request();
        }
        return QObject::eventFilter(watched,event);
    }

private:
    void syncSurface()
    {
        QWindow *next=m_window?m_window->windowHandle():nullptr;
        if(next==m_surface.data())return;
        if(m_surface)m_surface->removeEventFilter(this);
        m_surface=next;
        if(m_surface)m_surface->installEventFilter(this);
    }

    MobileCanvasResumeObserver(
        QWidget *window,QWidget *root,QObject *owner,
        std::function<void()> activate)
        : QObject(owner),m_window(window),m_root(root),
          m_activate(std::move(activate)) {}

    QPointer<QWidget> m_window;
    QPointer<QWidget> m_root;
    QPointer<QWidget> m_paintSurface;
    QPointer<QWindow> m_surface;
    std::function<void()> m_activate;
    bool m_queued=false;
};
#endif
