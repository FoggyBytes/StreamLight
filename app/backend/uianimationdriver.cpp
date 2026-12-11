#include "uianimationdriver.h"

#include "streaming/session.h"

#include <QGuiApplication>
#include <QQuickWindow>
#include <QScreen>
#include <QWindow>
#include <QtMath>

namespace {
UiAnimationDriver* s_Driver = nullptr;
bool s_Installed = false;
}

/*
 * ⚠️ 9.0.0 (01/12/2026, Marcello: animations up to 120 Hz and beyond, smooth): the driver now steps
 * on the window's own frames. Each frame the window presents (frameSwapped — on the basic render
 * loop that is the GUI thread, after a vsync'd present) advances the animations once, so every
 * presented frame carries exactly one new step. The 8.0.0 driver ticked a precise timer at whole
 * milliseconds — 8 ms for 120 Hz, i.e. 125 steps against 120 frames — and every couple of dozen
 * frames one of them carried two steps: a regular hitch, the "scattoso" of a moving keyboard.
 *
 * The timer stays, as a watchdog: an animation that changes nothing visible (a FrameAnimation
 * whose work is a property nobody draws, a pause) presents no frame, and without it the clock
 * would stop. It is restarted on every step, so it only fires when a frame is late.
 */
UiAnimationDriver::UiAnimationDriver(QObject* parent)
    : QAnimationDriver(parent)
{
    // Precise: a coarse timer on Windows rounds to the 15.6 ms system tick.
    m_Timer.setTimerType(Qt::PreciseTimer);
    m_Timer.setSingleShot(true);
    connect(&m_Timer, &QTimer::timeout, this, &UiAnimationDriver::step);
}

void UiAnimationDriver::apply(bool unlocked)
{
    if (unlocked == s_Installed) {
        return;
    }
    if (s_Driver == nullptr) {
        s_Driver = new UiAnimationDriver(qApp);
    }
    if (unlocked) {
        s_Driver->install();
    }
    else {
        s_Driver->uninstall();
    }
    s_Installed = unlocked;
    qInfo() << "[ui] animation frame rate:" << (unlocked ? "display refresh rate (stepped on presented frames)"
                                                         : "Qt default (60)");
}

void UiAnimationDriver::hookWindow()
{
    if (!m_Window.isNull()) {
        return;
    }
    const auto windows = QGuiApplication::topLevelWindows();
    for (QWindow* w : windows) {
        if (auto* qw = qobject_cast<QQuickWindow*>(w)) {
            m_Window = qw;
            // Queued: the step runs in the next turn of the event loop, never inside the
            // window's own render pass.
            m_Swapped = connect(qw, &QQuickWindow::frameSwapped, this, [this]() {
                if (m_Running) {
                    step();
                }
            }, Qt::QueuedConnection);
            break;
        }
    }
}

void UiAnimationDriver::start()
{
    QAnimationDriver::start();
    m_Running = true;
    hookWindow();
    retime();
    // The first step at once: it changes something, the window draws, and from then on each
    // presented frame brings the next.
    QTimer::singleShot(0, this, [this]() { if (m_Running) step(); });
}

void UiAnimationDriver::stop()
{
    m_Running = false;
    m_Timer.stop();
    QAnimationDriver::stop();
}

void UiAnimationDriver::step()
{
    retime();
    advance();
    if (m_Running) {
        m_Timer.start();          // the watchdog, one frame and a half from now
    }
}

int UiAnimationDriver::screenHz()
{
    QScreen* screen = nullptr;
    const auto windows = QGuiApplication::topLevelWindows();
    for (QWindow* w : windows) {
        if (w->isVisible() && w->screen() != nullptr) {
            screen = w->screen();
            break;
        }
    }
    if (screen == nullptr) {
        screen = QGuiApplication::primaryScreen();
    }
    return (screen != nullptr && screen->refreshRate() > 1.0)
            ? qBound(30, qRound(screen->refreshRate()), 500) : 0;
}

// The watchdog's interval: a frame and a half at the refresh rate of the screen the window is on,
// or at 60 while a stream runs (the interface is behind it then, and the main thread is the
// session's). Read on every step: the window can move to another monitor at any time.
void UiAnimationDriver::retime()
{
    int hz = 60;
    if (Session::get() == nullptr) {
        const int screen = screenHz();
        if (screen > 0) {
            hz = screen;
        }
    }

    const int interval = qMax(2, qCeil(1500.0 / hz));
    if (m_Timer.interval() != interval) {
        m_Timer.setInterval(interval);
        // Once per change, so the log says what the switch actually does on this machine.
        qInfo() << "[ui] animation: stepped on presented frames at" << hz << "Hz, watchdog" << interval << "ms";
    }
}
