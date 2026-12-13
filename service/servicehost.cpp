#include "servicehost.h"

#include "eventwatch.h"
#include "servicecore.h"
#include "servicelog.h"

#include <windows.h>

#include <cstdio>
#include <mutex>

namespace
{

// With no TV paired the service has nothing to do: it stops, and StreamLight starts it again when
// it needs it (TvLink, while Settings → TV is open). ⚠️ 9.2.0 (issue #65, Soladus: «I don't use
// them»): the 10 minutes after every boot of 8.4.0-9.1.0 were a service running for nobody.
// Now: started by Windows and never asked anything, it stops after k_NoRequestMs — TvLink, which
// starts it and tries the pipe for 12 × 700 ms, is long in by then; once asked, it stays until
// k_IdleWithoutTvMs after the last answer, never during a request (a pairing waits on the TV).
constexpr ULONGLONG k_NoRequestMs = 15 * 1000;
constexpr ULONGLONG k_IdleWithoutTvMs = 60 * 1000;
constexpr DWORD k_IdleCheckMs = 5000;

// The core the power notices go to. The lock keeps a notice from running into its teardown.
std::mutex s_CoreLock;
ServiceCore* s_Core = nullptr;

// 11/12/2026: when a user session last signed out (GetTickCount64, 0 = not since the last sign-in).
// With Fast Startup, Start → Shut down signs the user out and then suspends session 0; a sleep
// signs nobody out. The SER9 shut down that day with no event 1074 at all, and the suspend was
// taken for a sleep — see PowerPolicy::suspending.
ULONGLONG s_SignedOutAt = 0;
// How close the sign-out must be to the suspend: Windows goes from one to the other in a few
// seconds; a user who signs out and then sleeps the PC from the sign-in screen takes longer.
constexpr ULONGLONG k_SignOutBeforeSuspendMs = 30 * 1000;

// Sleep and wake leave the TV as it is (03/11/2026): they only matter to the restart/shutdown
// bookkeeping. See PowerPolicy for why the TV no longer follows the screen.
void handlePowerEvent(DWORD type)
{
    std::lock_guard<std::mutex> lock(s_CoreLock);
    if (!s_Core)
        return;
    if (type == PBT_APMSUSPEND)
        s_Core->suspending(s_SignedOutAt != 0 && GetTickCount64() - s_SignedOutAt < k_SignOutBeforeSuspendMs);
    else if (type == PBT_APMRESUMEAUTOMATIC)
        s_Core->resumed();
}

// 10/12/2026: how long a preshutdown waits for its 1074. On the SER9 (15/11) Windows Update's
// "Riavvia" was logged in the same second as the preshutdown and the query ran just before it.
// 3 s, three times the delay seen; no longer, because Windows gives a preshutdown about 10 s (we ask
// for no more) and a late "Spegni" still needs up to 5 s to turn the TV off — 3 + 5 fits the 8 s
// announced below. A longer wait would not help the restarts that log no 1074: none ever comes.
constexpr int k_Wait1074Ms = 3000;
constexpr int k_Wait1074StepMs = 200;

void handleShutdown(const QString& source)
{
    QString type;
    bool restart = EventWatch::latestShutdownIsRestart(&type);
    for (int waited = 0; type.isEmpty() && waited < k_Wait1074Ms; waited += k_Wait1074StepMs) {
        Sleep(k_Wait1074StepMs);
        restart = EventWatch::latestShutdownIsRestart(&type);
    }
    // Still no 1074: Windows did not say. A restart asked of the kernel directly (servicing, a
    // setup) logs none — on the SER9 every such preshutdown, 4 of 4, was a restart, while every
    // shut down (Start menu, StreamLight, Windows Update) had its 1074. So it is a restart, and
    // the TV stays on (Marcello, 10/12/2026: a restart must never turn the TV off). PowerPolicy
    // logs it as such.
    if (type.isEmpty())
        restart = true;
    std::lock_guard<std::mutex> lock(s_CoreLock);
    if (s_Core)
        s_Core->shutdownRequested(source, restart, type);
}

void attach(ServiceCore* core)
{
    std::lock_guard<std::mutex> lock(s_CoreLock);
    s_Core = core;
}

// ── As a service ─────────────────────────────────────────────────────────────

SERVICE_STATUS_HANDLE s_StatusHandle = nullptr;
SERVICE_STATUS s_Status = {};
HANDLE s_StopEvent = nullptr;
DWORD s_CheckPoint = 1;

void report(DWORD state, DWORD waitHint = 0)
{
    s_Status.dwServiceType = SERVICE_WIN32_OWN_PROCESS;
    s_Status.dwCurrentState = state;
    s_Status.dwControlsAccepted = state == SERVICE_RUNNING
            ? SERVICE_ACCEPT_STOP | SERVICE_ACCEPT_PRESHUTDOWN | SERVICE_ACCEPT_POWEREVENT | SERVICE_ACCEPT_SESSIONCHANGE
            : 0;
    s_Status.dwWin32ExitCode = NO_ERROR;
    s_Status.dwWaitHint = waitHint;
    s_Status.dwCheckPoint = state == SERVICE_RUNNING || state == SERVICE_STOPPED ? 0 : s_CheckPoint++;
    SetServiceStatus(s_StatusHandle, &s_Status);
}

DWORD WINAPI serviceHandler(DWORD control, DWORD eventType, LPVOID eventData, LPVOID)
{
    switch (control) {
    case SERVICE_CONTROL_SESSIONCHANGE: {
        // Only sign-outs and sign-ins: what tells a Fast Startup shut down from a sleep (above).
        const DWORD session = eventData ? static_cast<WTSSESSION_NOTIFICATION*>(eventData)->dwSessionId : 0;
        if (eventType == WTS_SESSION_LOGOFF) {
            s_SignedOutAt = GetTickCount64();
            ServiceLog::write(QStringLiteral("session: session %1 signed out").arg(session));
        }
        else if (eventType == WTS_SESSION_LOGON) {
            s_SignedOutAt = 0;
        }
        return NO_ERROR;
    }
    case SERVICE_CONTROL_STOP:
        report(SERVICE_STOP_PENDING, 3000);
        SetEvent(s_StopEvent);
        return NO_ERROR;
    case SERVICE_CONTROL_PRESHUTDOWN:
        // The last notice with the network still up; the TV gets its POWER before we stop.
        report(SERVICE_STOP_PENDING, 8000);
        handleShutdown(QStringLiteral("preshutdown"));
        SetEvent(s_StopEvent);
        return NO_ERROR;
    case SERVICE_CONTROL_POWEREVENT:
        handlePowerEvent(eventType);
        return NO_ERROR;
    case SERVICE_CONTROL_INTERROGATE:
        return NO_ERROR;
    default:
        return ERROR_CALL_NOT_IMPLEMENTED;
    }
}

void WINAPI serviceMain(DWORD, LPWSTR*)
{
    s_StatusHandle = RegisterServiceCtrlHandlerExW(ServiceHost::ServiceName, serviceHandler, nullptr);
    if (!s_StatusHandle)
        return;
    report(SERVICE_START_PENDING, 5000);
    s_StopEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);

    ServiceCore core;
    if (!core.start(false)) {
        report(SERVICE_STOPPED);
        return;
    }
    attach(&core);
    report(SERVICE_RUNNING);
    for (;;) {
        if (WaitForSingleObject(s_StopEvent, k_IdleCheckMs) == WAIT_OBJECT_0)
            break;
        if (core.handlingRequest() || core.hasTv())
            continue;
        const bool asked = core.hadRequest();
        if (GetTickCount64() - core.lastActivity() > (asked ? k_IdleWithoutTvMs : k_NoRequestMs)) {
            ServiceLog::write(asked ? QStringLiteral("service: no TV paired and nothing asked for a minute, stopping")
                                    : QStringLiteral("service: no TV paired, stopping"));
            break;
        }
    }

    attach(nullptr);
    core.stop();
    CloseHandle(s_StopEvent);
    report(SERVICE_STOPPED);
}

// ── In the foreground ────────────────────────────────────────────────────────

DWORD s_MainThread = 0;

LRESULT CALLBACK windowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
    switch (message) {
    case WM_POWERBROADCAST:
        handlePowerEvent(static_cast<DWORD>(wParam));
        return TRUE;
    case WM_QUERYENDSESSION:
        return TRUE;
    case WM_ENDSESSION:
        if (wParam)
            handleShutdown(QStringLiteral("end of session"));
        return 0;
    default:
        return DefWindowProcW(window, message, wParam, lParam);
    }
}

BOOL WINAPI consoleHandler(DWORD)
{
    PostThreadMessageW(s_MainThread, WM_QUIT, 0, 0);
    return TRUE;
}

}

namespace ServiceHost
{

int runAsService()
{
    SERVICE_TABLE_ENTRYW table[] = {
        { const_cast<LPWSTR>(ServiceName), serviceMain },
        { nullptr, nullptr },
    };
    if (!StartServiceCtrlDispatcherW(table)) {
        std::fprintf(stderr, "Not started by the service manager (error %lu). Use --run or --console.\n", GetLastError());
        return 1;
    }
    return 0;
}

int runInForeground()
{
    ServiceCore core;
    if (!core.start(true))
        return 1;
    attach(&core);

    // A real top-level window, never shown: a message-only window gets no broadcasts, and
    // WM_POWERBROADCAST is one.
    WNDCLASSW windowClass = {};
    windowClass.lpfnWndProc = windowProc;
    windowClass.hInstance = GetModuleHandleW(nullptr);
    windowClass.lpszClassName = L"StreamLightServiceWindow";
    RegisterClassW(&windowClass);
    HWND window = CreateWindowExW(0, windowClass.lpszClassName, L"StreamLight service", WS_OVERLAPPED,
                                  0, 0, 0, 0, nullptr, nullptr, windowClass.hInstance, nullptr);

    s_MainThread = GetCurrentThreadId();
    SetConsoleCtrlHandler(consoleHandler, TRUE);
    ServiceLog::write(QStringLiteral("service: running, Ctrl+C to stop"));
    MSG message;
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }

    DestroyWindow(window);
    attach(nullptr);
    core.stop();
    return 0;
}

}
