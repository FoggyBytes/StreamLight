#include <QNetworkInterface>
#include <QSysInfo>
#include "session.h"
#include "settings/playtime.h"
#include "settings/shortcutmanager.h"
#include "settings/streamingpreferences.h"
#include "settings/theme.h"
#include "streaming/streamutils.h"
#include "backend/nvhttp.h"
#include "streaming/vrrratepolicy.h"
#include "backend/richpresencemanager.h"
#include "backend/networkbuffers.h"
#include "backend/pyrowavetest.h"
#include "backend/uisound.h"
#include "streaming/input/dualsensehaptics.h"
#include "streaming/video/streamsettingsoverlay.h"
#include "streaming/video/quickmenuoverlay.h"

#include <Limelight.h>
#include "SDL_compat.h"
#include "utils.h"

#ifdef HAVE_FFMPEG
#include "video/ffmpeg.h"
#include "video/ffmpeg-renderers/pacer/vrr/receivedeadline.h"
#endif

#ifdef HAVE_SLVIDEO
#include "video/slvid.h"
#endif

#ifdef Q_OS_WIN32
// Scaling the icon down on Win32 looks dreadful, so render at lower res
#define ICON_SIZE 32
#else
#define ICON_SIZE 64
#endif

#define SDL_CODE_FLUSH_WINDOW_EVENT_BARRIER 100
#define SDL_CODE_GAMECONTROLLER_RUMBLE 101
#define SDL_CODE_GAMECONTROLLER_RUMBLE_TRIGGERS 102
#define SDL_CODE_GAMECONTROLLER_SET_MOTION_EVENT_STATE 103
#define SDL_CODE_GAMECONTROLLER_SET_CONTROLLER_LED 104
#define SDL_CODE_GAMECONTROLLER_SET_ADAPTIVE_TRIGGERS 105
#define SDL_CODE_REVEAL_STREAM_WINDOW 106

#include <openssl/rand.h>

#include <QtEndian>
#include <QCoreApplication>
#include <QThreadPool>
#include <QThread>
#include <QNetworkAccessManager>
#include <QPainter>
#include <QImage>
#include <QGuiApplication>
#include <QCursor>
#include <QScreen>

#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
#include <QQuickOpenGLUtils>
#endif

// ⚠️ Display mode selection here is upstream Moonlight's, and nothing of ours sits on
// top of it any more. A Windows-only restoreDesktopDisplayModeIfChanged() lived here
// until 5.2.0; "Match refresh rate" then put the same idea back in 5.2.1 as a post-pass
// at the tail of this function, and 5.5.0 removed it — measured as worse than what it
// replaced, by the user it was built for, on his own hardware. Do not put it back
// without a measurement that says otherwise.

#define CONN_TEST_SERVER "qt.conntest.moonlight-stream.org"

CONNECTION_LISTENER_CALLBACKS Session::k_ConnCallbacks = {
    Session::clStageStarting,
    nullptr,
    Session::clStageFailed,
    nullptr,
    Session::clConnectionTerminated,
    Session::clLogMessage,
    Session::clRumble,
    Session::clConnectionStatusUpdate,
    Session::clSetHdrMode,
    Session::clRumbleTriggers,
    Session::clSetMotionEventState,
    Session::clSetControllerLED,
    Session::clSetAdaptiveTriggers,
    // controllerHaptics: DualSense waveform haptics (7.0.0, from Nonary's tree; the
    // protocol came in 6.4.0). Non-null advertises ML_FF_HAPTICS_PCM in the SDP, and
    // each pad with a backend adds LI_CCAP_HAPTICS_PCM to its arrival. Runs on the
    // control receive thread: DualSenseHaptics::receive only queues, never blocks.
#if SDL_VERSION_ATLEAST(2, 24, 0)
    DualSenseHaptics::receive
#else
    nullptr
#endif
};

Session* Session::s_ActiveSession;
QSemaphore Session::s_ActiveSessionSemaphore(1);

void Session::clStageStarting(int stage)
{
    // We know this is called on the same thread as LiStartConnection()
    // which happens to be the main thread, so it's cool to interact
    // with the GUI in these callbacks.
    emit s_ActiveSession->stageStarting(QString::fromLocal8Bit(LiGetStageName(stage)));
}

void Session::clStageFailed(int stage, int errorCode)
{
    // 9.0.0: read by StreamSegue to retry once (see Session::wasControlConnectFailure).
    if (stage == STAGE_CONTROL_STREAM_START) {
        s_ActiveSession->m_ControlConnectFailed = true;
    }

    // Perform the port test now, while we're on the async connection thread and not blocking the UI.
    unsigned int portFlags = LiGetPortFlagsFromStage(stage);
    s_ActiveSession->m_PortTestResults = LiTestClientConnectivity(CONN_TEST_SERVER, 443, portFlags);

    char failingPorts[128];
    LiStringifyPortFlags(portFlags, ", ", failingPorts, sizeof(failingPorts));
    emit s_ActiveSession->stageFailed(QString::fromLocal8Bit(LiGetStageName(stage)), errorCode, QString(failingPorts));
}

void Session::clConnectionTerminated(int errorCode)
{
    unsigned int portFlags = LiGetPortFlagsFromTerminationErrorCode(errorCode);
    s_ActiveSession->m_PortTestResults = LiTestClientConnectivity(CONN_TEST_SERVER, 443, portFlags);

    // Display the termination dialog if this was not intended
    switch (errorCode) {
    case ML_ERROR_GRACEFUL_TERMINATION:
        break;

    case ML_ERROR_NO_VIDEO_TRAFFIC:
        s_ActiveSession->m_UnexpectedTermination = true;
        s_ActiveSession->m_NoVideoTraffic = true;

        // Audio arrived, video never did. Both travel the same way — UDP from the host to
        // us — so media from the host demonstrably reaches this machine and the firewall
        // advice below is not merely unhelpful here, it is provably wrong. It sent one user
        // (27/08/2026) hunting ports for an NVIDIA driver bug that had left the host's
        // virtual display unable to produce a picture: the launch was accepted, the RTSP
        // handshake completed, the first audio packet landed at 0 ms, and the connection
        // still died for lack of video. What failed sits upstream of the network.
        //
        // The read races the audio thread, which owns the counter. It is benign: the value
        // only ever climbs away from zero, so the worst a stale read can do is fall back to
        // the message we would have shown anyway.
        if (s_ActiveSession->hostSideVideoFailure()) {
            emit s_ActiveSession->displayLaunchError(tr("The host started the session but sent no video.") + "\n\n" +
                                                     (s_ActiveSession->m_HostVirtualDisplay
                                                          ? tr("Check the virtual display and graphics drivers on the host PC.")
                                                          : tr("Check the display and graphics drivers on the host PC.")));
            break;
        }

        char ports[128];
        SDL_assert(portFlags != 0);
        LiStringifyPortFlags(portFlags, ", ", ports, sizeof(ports));

        // Nothing arrived at all, so the media path really is the suspect — but the
        // connectivity test above already ran, and when it comes back 0 it has validated
        // those very ports from this machine. Telling the user to check the firewall we
        // just measured as open is how the old message wasted an evening; send them to the
        // other end instead. Note what the test does NOT cover: it probes a public server,
        // not the host, so a clean result clears this side only — the host's firewall and
        // the path between are exactly what is left. ML_TEST_RESULT_INCONCLUSIVE (-1, the
        // test server unreachable) proves nothing either way and keeps the old wording.
        if (s_ActiveSession->m_PortTestResults == 0) {
            emit s_ActiveSession->displayLaunchError(tr("No video received from host.") + "\n\n"+
                                                     tr("Check the firewall on the host PC for port(s): %1").arg(ports));
        }
        else {
            emit s_ActiveSession->displayLaunchError(tr("No video received from host.") + "\n\n"+
                                                     tr("Check your firewall and port forwarding rules for port(s): %1").arg(ports));
        }
        break;

    case ML_ERROR_NO_VIDEO_FRAME:
        s_ActiveSession->m_UnexpectedTermination = true;
        emit s_ActiveSession->displayLaunchError(tr("Your network connection isn't performing well. Reduce your video bitrate setting or try a faster connection."));
        break;

    case ML_ERROR_PROTECTED_CONTENT:
    case ML_ERROR_UNEXPECTED_EARLY_TERMINATION:
        s_ActiveSession->m_UnexpectedTermination = true;
        emit s_ActiveSession->displayLaunchError(tr("Something went wrong on your host PC when starting the stream.") + "\n\n" +
                                                 tr("Make sure you don't have any DRM-protected content open on your host PC. You can also try restarting your host PC."));
        break;

    case ML_ERROR_FRAME_CONVERSION:
        s_ActiveSession->m_UnexpectedTermination = true;
        emit s_ActiveSession->displayLaunchError(tr("The host PC reported a fatal video encoding error.") + "\n\n" +
                                                 tr("Try disabling HDR mode, changing the streaming resolution, or changing your host PC's display resolution."));
        break;

    case -1:
        /*
         * 9.0.0 (issue #18, and TW3 on the SER9 on 22/11/2026): -1 is the host's control stream
         * disconnecting with no termination message. When a game ends on Vibeshine/Vibepollo the
         * host sends the termination and drops the ENet peer a few ms later; with pad traffic in
         * flight the client receives both in one round and ENet throws the termination away
         * (memory streamlight-issue-18). So a game quit inside the game came out as
         * "Connection terminated, error -1". The message is held: at the end of the session the
         * host is asked whether a game is still running — none, and it was the game ending; still
         * one, or no answer, and the message is shown as before (DeferredSessionCleanupTask).
         */
        s_ActiveSession->m_UnexpectedTermination = true;
        s_ActiveSession->m_PendingUnexpectedDisconnect = true;
        break;

    default:
        s_ActiveSession->m_UnexpectedTermination = true;

        // We'll assume large errors are hex values
        bool hexError = qAbs(errorCode) > 1000;
        emit s_ActiveSession->displayLaunchError(tr("Connection terminated") + "\n\n" +
                                                 tr("Error code: %1").arg(errorCode, hexError ? 8 : 0, hexError ? 16 : 10, QChar('0')));
        break;
    }

    SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                 "Connection terminated: %d",
                 errorCode);

    // Push a quit event to the main loop
    SDL_Event event;
    event.type = SDL_QUIT;
    event.quit.timestamp = SDL_GetTicks();
    SDL_PushEvent(&event);
}

void Session::clLogMessage(const char* format, ...)
{
    va_list ap;

    va_start(ap, format);
    SDL_LogMessageV(SDL_LOG_CATEGORY_APPLICATION,
                    SDL_LOG_PRIORITY_INFO,
                    format,
                    ap);
    va_end(ap);
}

void Session::clRumble(unsigned short controllerNumber, unsigned short lowFreqMotor, unsigned short highFreqMotor)
{
    // We push an event for the main thread to handle in order to properly synchronize
    // with the removal of game controllers that could result in our game controller
    // going away during this callback.
    SDL_Event rumbleEvent = {};
    rumbleEvent.type = SDL_USEREVENT;
    rumbleEvent.user.code = SDL_CODE_GAMECONTROLLER_RUMBLE;
    rumbleEvent.user.data1 = (void*)(uintptr_t)controllerNumber;
    rumbleEvent.user.data2 = (void*)(uintptr_t)((lowFreqMotor << 16) | highFreqMotor);
    SDL_PushEvent(&rumbleEvent);
}

void Session::clConnectionStatusUpdate(int connectionStatus)
{
    SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                "Connection status update: %d",
                connectionStatus);

    if (!s_ActiveSession->m_Preferences->connectionWarnings) {
        return;
    }

    switch (connectionStatus)
    {
    case CONN_STATUS_POOR:
        s_ActiveSession->m_ConnectionPoor = true;
        // The warning takes the corner: a notice in it must not hide it when its time runs out.
        s_ActiveSession->m_NoticeShown = 0;
        s_ActiveSession->showConnectionWarning();
        break;
    case CONN_STATUS_OKAY:
        s_ActiveSession->m_ConnectionPoor = false;
        if (s_ActiveSession->m_NoticeShown == 0) {
            s_ActiveSession->m_OverlayManager.setOverlayState(Overlay::OverlayStatusUpdate, false);
        }
        break;
    }
}

void Session::showConnectionWarning()
{
    // 9.0.0 (S52, G7 D6): the host by its name, never "PC".
    const QString host = m_Computer != nullptr ? m_Computer->name : QStringLiteral("the host");
    const QByteArray text = (m_StreamConfig.bitrate > 5000
                             ? QStringLiteral("Slow connection to %1\nLower the bitrate")
                             : QStringLiteral("Poor connection to %1")).arg(host).toUtf8();
    m_OverlayManager.updateOverlayText(Overlay::OverlayStatusUpdate, text.constData());
    m_OverlayManager.setOverlayState(Overlay::OverlayStatusUpdate, true);
}

void Session::clSetHdrMode(bool enabled)
{
    // If we're in the process of recreating our decoder when we get
    // this callback, we'll drop it. The main thread will make the
    // callback when it finishes creating the new decoder.
    if (SDL_TryLockMutex(s_ActiveSession->m_DecoderLock) == 0) {
        IVideoDecoder* decoder = s_ActiveSession->m_VideoDecoder;
        if (decoder != nullptr) {
            decoder->setHdrMode(enabled);
        }
        SDL_UnlockMutex(s_ActiveSession->m_DecoderLock);
    }
}

void Session::clRumbleTriggers(uint16_t controllerNumber, uint16_t leftTrigger, uint16_t rightTrigger)
{
    // We push an event for the main thread to handle in order to properly synchronize
    // with the removal of game controllers that could result in our game controller
    // going away during this callback.
    SDL_Event rumbleEvent = {};
    rumbleEvent.type = SDL_USEREVENT;
    rumbleEvent.user.code = SDL_CODE_GAMECONTROLLER_RUMBLE_TRIGGERS;
    rumbleEvent.user.data1 = (void*)(uintptr_t)controllerNumber;
    rumbleEvent.user.data2 = (void*)(uintptr_t)((leftTrigger << 16) | rightTrigger);
    SDL_PushEvent(&rumbleEvent);
}

void Session::clSetMotionEventState(uint16_t controllerNumber, uint8_t motionType, uint16_t reportRateHz)
{
    // We push an event for the main thread to handle in order to properly synchronize
    // with the removal of game controllers that could result in our game controller
    // going away during this callback.
    SDL_Event setMotionEventStateEvent = {};
    setMotionEventStateEvent.type = SDL_USEREVENT;
    setMotionEventStateEvent.user.code = SDL_CODE_GAMECONTROLLER_SET_MOTION_EVENT_STATE;
    setMotionEventStateEvent.user.data1 = (void*)(uintptr_t)controllerNumber;
    setMotionEventStateEvent.user.data2 = (void*)(uintptr_t)((motionType << 16) | reportRateHz);
    SDL_PushEvent(&setMotionEventStateEvent);
}

void Session::clSetControllerLED(uint16_t controllerNumber, uint8_t r, uint8_t g, uint8_t b)
{
    // We push an event for the main thread to handle in order to properly synchronize
    // with the removal of game controllers that could result in our game controller
    // going away during this callback.
    SDL_Event setControllerLEDEvent = {};
    setControllerLEDEvent.type = SDL_USEREVENT;
    setControllerLEDEvent.user.code = SDL_CODE_GAMECONTROLLER_SET_CONTROLLER_LED;
    setControllerLEDEvent.user.data1 = (void*)(uintptr_t)controllerNumber;
    setControllerLEDEvent.user.data2 = (void*)(uintptr_t)(r << 16 | g << 8 | b);
    SDL_PushEvent(&setControllerLEDEvent);
}

void Session::clSetAdaptiveTriggers(uint16_t controllerNumber, uint8_t eventFlags, uint8_t typeLeft, uint8_t typeRight, uint8_t *left, uint8_t *right){
    // We push an event for the main thread to handle in order to properly synchronize
    // with the removal of game controllers that could result in our game controller
    // going away during this callback.
    SDL_Event setControllerLEDEvent = {};
    setControllerLEDEvent.type = SDL_USEREVENT;
    setControllerLEDEvent.user.code = SDL_CODE_GAMECONTROLLER_SET_ADAPTIVE_TRIGGERS;
    setControllerLEDEvent.user.data1 = (void*)(uintptr_t)controllerNumber;

    // Based on the following SDL code:
    // https://github.com/libsdl-org/SDL/blob/120c76c84bbce4c1bfed4e9eb74e10678bd83120/test/testgamecontroller.c#L286-L307
    // Only the trigger validity bits (dualsensetriggers.h): a waveform being played must
    // not be switched back to emulated rumble by a trigger change.
    DualSenseOutputReport *state = (DualSenseOutputReport *) SDL_malloc(sizeof(DualSenseOutputReport));
    if (!state || !left || !right) {
        SDL_free(state);
        return;
    }
    *state = makeDualSenseTriggerReport(eventFlags, typeLeft, typeRight, left, right);

    setControllerLEDEvent.user.data2 = (void *) state;
    if (SDL_PushEvent(&setControllerLEDEvent) <= 0) {
        SDL_free(state);
    }
}


bool Session::chooseDecoder(StreamingPreferences::VideoDecoderSelection vds,
                            SDL_Window* window, int videoFormat, int width, int height,
                            int frameRate, bool enableVsync, bool enableFramePacing, bool testOnly, IVideoDecoder*& chosenDecoder,
                            int framePacingMode, bool fractionalVsync,
                            bool enableVrr, int vrrDisplayRefreshHz,
                            [[maybe_unused]] bool* effectiveVrr, bool smoothVrrFrameTiming,
                            int vrrLatencyMode)
{
    DECODER_PARAMETERS params = {};

    // We should never have vsync enabled for test-mode.
    // It introduces unnecessary delay for renderers that may
    // block while waiting for a backbuffer swap.
    SDL_assert(!enableVsync || !testOnly);
    SDL_assert(!enableVrr || !testOnly);

    params.width = width;
    params.height = height;
    params.frameRate = frameRate;
    params.videoFormat = videoFormat;
    params.window = window;
    params.enableVsync = enableVsync;
    params.enableFramePacing = enableFramePacing;
    params.framePacingMode = framePacingMode;

    // 5.6.0 (issue #11). Passed in by the caller, exactly like enableVsync and
    // framePacingMode above and for the same reason: a host profile can override it, and
    // profile overrides are applied to the session's *cloned* preferences. This function
    // is static, so it has no clone to read.
    //
    // ⚠️ An earlier version of this read StreamingPreferences::get() here. That was wrong
    // the moment the setting became overridable per profile — the global singleton never
    // carries an override, so a profile that switched this on would have been ignored and
    // a profile that switched it off would have run with it on. Nothing would have said so
    // except the `Fractional V-Sync:` log line disagreeing with the profile.
    //
    // The eight probe call sites leave this at its default false; they pass V-sync off, so
    // the renderer's gate would reject it anyway.
    params.fractionalVsync = !testOnly && fractionalVsync;

    params.enableVrr = enableVrr;
    params.vrrLatencyMode = vrrLatencyMode;
    params.smoothVrrFrameTiming = smoothVrrFrameTiming;
    params.vrrDisplayRefreshHz = vrrDisplayRefreshHz;
    params.testOnly = testOnly;
    params.vds = vds;

    SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                "V-sync %s",
                enableVsync ? "enabled" : "disabled");
    SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                "VRR %s",
                enableVrr ? "enabled" : "disabled");

#ifdef HAVE_SLVIDEO
    // SLVideo owns its own presentation path and has no VRR backend. Try it
    // as the normal fixed-presentation fallback without passing a misleading
    // active-VRR request; if it cannot initialize, FFmpeg still receives the
    // original parameters and may provide a real VRR-capable renderer.
    DECODER_PARAMETERS slVideoParams = params;
    slVideoParams.enableVrr = false;
    slVideoParams.vrrDisplayRefreshHz = 0;
    chosenDecoder = new SLVideoDecoder(testOnly);
    if (chosenDecoder->initialize(&slVideoParams)) {
        if (enableVrr) {
            SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                        "VRR pacing unavailable: unsupported renderer (SLVideo); using fixed presentation");
            if (effectiveVrr != nullptr) {
                // Keep the session snapshot aligned with the decoder that was
                // actually selected without changing the stored preference.
                *effectiveVrr = false;
            }
        }
        SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                    "SLVideo video decoder chosen");
        return true;
    }
    else {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                     "Unable to load SLVideo decoder");
        delete chosenDecoder;
        chosenDecoder = nullptr;
    }
#endif

#ifdef HAVE_FFMPEG
    chosenDecoder = new FFmpegVideoDecoder(testOnly);
    if (chosenDecoder->initialize(&params)) {
        SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                    "FFmpeg-based video decoder chosen");
        return true;
    }
    else {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                     "Unable to load FFmpeg decoder");
        delete chosenDecoder;
        chosenDecoder = nullptr;
    }
#endif

#if !defined(HAVE_FFMPEG) && !defined(HAVE_SLVIDEO)
#error No video decoding libraries available!
#endif

    // If we reach this, we didn't initialize any decoders successfully
    return false;
}

int Session::drSetup(int videoFormat, int width, int height, int frameRate, void *, int)
{
    s_ActiveSession->m_ActiveVideoFormat = videoFormat;
    s_ActiveSession->m_ActiveVideoWidth = width;
    s_ActiveSession->m_ActiveVideoHeight = height;
    s_ActiveSession->m_ActiveVideoFrameRate = frameRate;

    // Defer decoder setup until we've started streaming so we
    // don't have to hide and show the SDL window (which seems to
    // cause pointer hiding to break on Windows).

    SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION, "Video stream is %dx%dx%d (format 0x%x)",
                width, height, frameRate, videoFormat);

    return 0;
}

void Session::notifyFirstFrame()
{
    // The first frame to arrive is what lets the curtain come down — see revealWindowNow().
    // A launch the host accepts and then cannot capture (Vibeshine losing DXGI access to the
    // virtual display it just created, 06/08) connects, sends nothing, and is torn down ten
    // seconds later by the no-video timeout. Revealing on "connected" showed the user that
    // failure and the automatic retry behind it; waiting for a frame shows neither, and costs
    // the ~300 ms a healthy launch takes to deliver one.
    //
    // ⚠️ Called from BOTH decoder paths, and it has to be. With a pull renderer — which the
    // FFmpeg decoder is, so this is the normal path on Windows — populateDecoderProperties()
    // sets submitDecodeUnit to nullptr and drSubmitDecodeUnit is never invoked at all. Hooking
    // only that one left the curtain up on a perfectly good launch, with the game audible
    // behind it.
    if (s_ActiveSession == nullptr) {
        return;
    }

    if (s_ActiveSession->m_FirstFrameSeen.testAndSetRelease(0, 1)) {
        // A reveal that was asked for while we had nothing to show is still pending: now
        // there is something, so ask the SDL loop again.
        if (s_ActiveSession->m_RevealRequested.loadAcquire() != 0) {
            SDL_Event event = {};
            event.type = SDL_USEREVENT;
            event.user.code = SDL_CODE_REVEAL_STREAM_WINDOW;
            SDL_PushEvent(&event);
        }
    }
}

int Session::drSubmitDecodeUnit(PDECODE_UNIT du)
{
    notifyFirstFrame();

    // Use a lock since we'll be yanking this decoder out
    // from underneath the session when we initiate destruction.
    // We need to destroy the decoder on the main thread to satisfy
    // some API constraints (like DXVA2). If we can't acquire it,
    // that means the decoder is about to be destroyed, so we can
    // safely return DR_OK and wait for the IDR frame request by
    // the decoder reinitialization code.

    if (SDL_TryLockMutex(s_ActiveSession->m_DecoderLock) == 0) {
        IVideoDecoder* decoder = s_ActiveSession->m_VideoDecoder;
        if (decoder != nullptr) {
            int ret = decoder->submitDecodeUnit(du);
            SDL_UnlockMutex(s_ActiveSession->m_DecoderLock);
            return ret;
        }
        else {
            SDL_UnlockMutex(s_ActiveSession->m_DecoderLock);
            return DR_OK;
        }
    }
    else {
        // Decoder is going away. Ignore anything coming in until
        // the lock is released.
        return DR_OK;
    }
}

void Session::getDecoderInfo(SDL_Window* window,
                             bool& isHardwareAccelerated, bool& isFullScreenOnly,
                             bool& isHdrSupported, QSize& maxResolution)
{
    IVideoDecoder* decoder;

    // Since AV1 support on the host side is in its infancy, let's not consider
    // _only_ a working AV1 decoder to be acceptable and still show the warning
    // dialog indicating lack of hardware decoding support.

    // Try an HEVC Main10 decoder first to see if we have HDR support
    if (chooseDecoder(StreamingPreferences::VDS_FORCE_HARDWARE,
                      window, VIDEO_FORMAT_H265_MAIN10, 1920, 1080, 60,
                      false, false, true, decoder)) {
        isHardwareAccelerated = decoder->isHardwareAccelerated();
        isFullScreenOnly = decoder->isAlwaysFullScreen();
        isHdrSupported = decoder->isHdrSupported();
        maxResolution = decoder->getDecoderMaxResolution();
        delete decoder;

        return;
    }

    // Try an AV1 Main10 decoder next to see if we have HDR support
    if (chooseDecoder(StreamingPreferences::VDS_FORCE_HARDWARE,
                      window, VIDEO_FORMAT_AV1_MAIN10, 1920, 1080, 60,
                      false, false, true, decoder)) {
        // If we've got a working AV1 Main 10-bit decoder, we'll enable the HDR checkbox
        // but we will still continue probing to get other attributes for HEVC or H.264
        // decoders. See the AV1 comment at the top of the function for more info.
        isHdrSupported = decoder->isHdrSupported();
        delete decoder;
    }
    else {
        // If we found no hardware decoders with HDR, check for a renderer
        // that supports HDR rendering with software decoded frames.
        if (chooseDecoder(StreamingPreferences::VDS_FORCE_SOFTWARE,
                          window, VIDEO_FORMAT_H265_MAIN10, 1920, 1080, 60,
                          false, false, true, decoder) ||
            chooseDecoder(StreamingPreferences::VDS_FORCE_SOFTWARE,
                          window, VIDEO_FORMAT_AV1_MAIN10, 1920, 1080, 60,
                          false, false, true, decoder)) {
            isHdrSupported = decoder->isHdrSupported();
            delete decoder;
        }
        else {
            // We weren't compiled with an HDR-capable renderer or we don't
            // have the required GPU driver support for any HDR renderers.
            isHdrSupported = false;
        }
    }

    // Try a regular hardware accelerated HEVC decoder now
    if (chooseDecoder(StreamingPreferences::VDS_FORCE_HARDWARE,
                      window, VIDEO_FORMAT_H265, 1920, 1080, 60,
                      false, false, true, decoder)) {
        isHardwareAccelerated = decoder->isHardwareAccelerated();
        isFullScreenOnly = decoder->isAlwaysFullScreen();
        maxResolution = decoder->getDecoderMaxResolution();
        delete decoder;

        return;
    }


#if 0 // See AV1 comment at the top of this function
    if (chooseDecoder(StreamingPreferences::VDS_FORCE_HARDWARE,
                      window, VIDEO_FORMAT_AV1_MAIN8, 1920, 1080, 60,
                      false, false, true, decoder)) {
        isHardwareAccelerated = decoder->isHardwareAccelerated();
        isFullScreenOnly = decoder->isAlwaysFullScreen();
        maxResolution = decoder->getDecoderMaxResolution();
        delete decoder;

        return;
    }
#endif

    // If we still didn't find a hardware decoder, try H.264 now.
    // This will fall back to software decoding, so it should always work.
    if (chooseDecoder(StreamingPreferences::VDS_AUTO,
                      window, VIDEO_FORMAT_H264, 1920, 1080, 60,
                      false, false, true, decoder)) {
        isHardwareAccelerated = decoder->isHardwareAccelerated();
        isFullScreenOnly = decoder->isAlwaysFullScreen();
        maxResolution = decoder->getDecoderMaxResolution();
        delete decoder;

        return;
    }

    SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                 "Failed to find ANY working H.264 or HEVC decoder!");
}

Session::DecoderAvailability
Session::getDecoderAvailability(SDL_Window* window,
                                StreamingPreferences::VideoDecoderSelection vds,
                                int videoFormat, int width, int height, int frameRate)
{
    IVideoDecoder* decoder;

    if (!chooseDecoder(vds, window, videoFormat, width, height, frameRate, false, false, true, decoder)) {
        return DecoderAvailability::None;
    }

    bool hw = decoder->isHardwareAccelerated();

    delete decoder;

    return hw ? DecoderAvailability::Hardware : DecoderAvailability::Software;
}

bool Session::populateDecoderProperties(SDL_Window* window)
{
    IVideoDecoder* decoder;

    if (!chooseDecoder(m_Preferences->videoDecoderSelection,
                       window,
                       m_SupportedVideoFormats.first(),
                       m_StreamConfig.width,
                       m_StreamConfig.height,
                       m_StreamConfig.fps,
                       false, false, true, decoder)) {
        return false;
    }

    m_VideoCallbacks.capabilities = decoder->getDecoderCapabilities();
    if (m_VideoCallbacks.capabilities & CAPABILITY_PULL_RENDERER) {
        // It is an error to pass a push callback when in pull mode
        m_VideoCallbacks.submitDecodeUnit = nullptr;
    }
    else {
        m_VideoCallbacks.submitDecodeUnit = drSubmitDecodeUnit;
    }

    if (Utils::getEnvironmentVariableOverride("COLOR_SPACE_OVERRIDE", &m_StreamConfig.colorSpace)) {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                    "Using colorspace override: %d",
                    m_StreamConfig.colorSpace);
    }
    else {
        m_StreamConfig.colorSpace = decoder->getDecoderColorspace();
    }

    if (Utils::getEnvironmentVariableOverride("COLOR_RANGE_OVERRIDE", &m_StreamConfig.colorRange)) {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                    "Using color range override: %d",
                    m_StreamConfig.colorRange);
    }
    else {
        m_StreamConfig.colorRange = decoder->getDecoderColorRange();
    }

    if (decoder->isAlwaysFullScreen()) {
        m_IsFullScreen = true;
    }

    delete decoder;

    return true;
}

QString Session::hostName() const
{
    return m_Computer ? m_Computer->name : QString();
}

int Session::slowLaunchAfterMs() const
{
    const QString uuid = m_Computer ? m_Computer->uuid : QString();
    return static_cast<int>(PlaytimeManager::get()->slowLaunchAfterMs(uuid, m_App.name));
}

QVariantList Session::streamBadges() const
{
    // Home's dock (HostStage) and the host page (AppsScreen) build the same four badges in QML:
    // the words of _resLabel / _codecLabel / _audioLabel and the same icons of Segoe Fluent
    // Icons, so a stream reads the same on the card you launched from and on the curtain.
    auto badge = [](char16_t glyph, const QString& text) {
        return QVariantMap { { QStringLiteral("glyph"), QString(QChar(glyph)) },
                             { QStringLiteral("text"), text } };
    };

    QStringList video;
    const int w = m_Preferences->width, h = m_Preferences->height;
    if (w == 3840 && h == 2160)      video << QStringLiteral("4K");
    else if (w == 2560 && h == 1440) video << QStringLiteral("1440p");
    else if (w == 1920 && h == 1080) video << QStringLiteral("1080p");
    else if (w == 1280 && h == 720)  video << QStringLiteral("720p");
    else                             video << QStringLiteral("%1×%2").arg(w).arg(h);
    video << QStringLiteral("%1 FPS").arg(m_Preferences->fps);
    if (m_Preferences->enableHdr) video << QStringLiteral("HDR");

    QString codec;
    switch (m_Preferences->videoCodecConfig) {
    case StreamingPreferences::VCC_FORCE_H264:     codec = QStringLiteral("H.264"); break;
    case StreamingPreferences::VCC_FORCE_HEVC:
    case StreamingPreferences::VCC_FORCE_HEVC_HDR_DEPRECATED:
                                                    codec = QStringLiteral("HEVC"); break;
    case StreamingPreferences::VCC_FORCE_AV1:      codec = QStringLiteral("AV1"); break;
    case StreamingPreferences::VCC_FORCE_PYROWAVE: codec = QStringLiteral("PyroWave"); break;
    default:                                        codec = QObject::tr("Auto codec"); break;
    }

    const QString audio = m_Preferences->audioConfig == StreamingPreferences::AC_51_SURROUND ? QStringLiteral("5.1")
                        : m_Preferences->audioConfig == StreamingPreferences::AC_71_SURROUND ? QStringLiteral("7.1")
                        : QObject::tr("Stereo");

    return {
        badge(u'', video.join(QStringLiteral(" · "))),                                         // Video
        badge(u'', QStringLiteral("%1 Mbps").arg(qRound(m_Preferences->bitrateKbps / 1000.0))), // SpeedHigh
        badge(u'', codec),                                                                       // MapLayers
        badge(u'', audio),                                                                       // Volume
    };
}

Session::Session(NvComputer* computer, NvApp& app, StreamingPreferences *preferences)
    : m_Preferences(preferences ? preferences : StreamingPreferences::get()),
      m_IsFullScreen(m_Preferences->windowMode != StreamingPreferences::WM_WINDOWED || !WMUtils::isRunningDesktopEnvironment()),
      m_Computer(computer),
      m_App(app),
      m_Window(nullptr),
      m_VideoDecoder(nullptr),
      m_DecoderLock(SDL_CreateMutex()),
      m_AudioMuted(false),
      m_QtWindow(nullptr),
      m_UnexpectedTermination(true), // Failure prior to streaming is unexpected
      m_InputHandler(nullptr),
      m_MouseEmulationRefCount(0),
      m_FlushingWindowEventsRef(0),
      m_ShouldExit(false),
      m_AsyncConnectionSuccess(false),
      m_PortTestResults(0),
      m_OpusDecoder(nullptr),
      m_AudioRenderer(nullptr),
      m_AudioSampleCount(0),
      m_DropAudioEndTime(0)
{
    {
        QReadLocker lock(&computer->lock);
        m_StreamTweakEnabled = computer->streamTweakEnabled;
        // 6.3.0: rejoining what is already running, not launching it — see m_RejoinsRunningApp.
        m_RejoinsRunningApp = computer->currentGameId != 0 && computer->currentGameId == app.id;
        // 8.4.0: GAMES or APPS as the host page shows it — the user's move first, except for the
        // host controls, which never leave APPS (AppModel::isApp()).
        m_IsAppEntry = isAppsCategory(app);
        if (!isHostControlEntry(app)) {
            const auto moved = PlaytimeManager::get()->categoryOverridesOn(computer->uuid);
            auto it = moved.constFind(normaliseGameName(app.name));
            if (it != moved.constEnd()) m_IsAppEntry = *it;
        }
        // 8.3.0: the name on the overlay card's chip, taken once here under the computer's lock.
        // The card is built on the decoder thread every second, and reading the name there
        // would race the polling thread that can rewrite it.
        m_OverlayManager.setHostName(computer->name);
    }

    // The StreamTweak host-metrics poller. Owned by this Session (parent = this). Polling fails
    // gracefully if StreamTweak is not reachable — all metrics stay at -1.
    //
    // ⚠️ Created here, started once the connection is up (next to the telemetry sampler) and
    // stopped when exec() is done (6.3.1). It used to start here and never stop, and this
    // object outlives its stream by as long as the QML engine takes to collect it — see
    // ~Session. So it polled STATS once a second, a new connection and an RSA signature each
    // time, for sessions that never started (the one a quit-and-launch builds in advance),
    // through the launch and long after the stream had ended, alongside the next session's own
    // poller. Worse, the host's Stop stream is a one-shot handed to whoever asks STATS first,
    // and it arrives here as SDL_QUIT: outside the stream loop the one reading SDL's queue is
    // the GUI's gamepad navigation, which answers SDL_QUIT by quitting the whole app. That is
    // also why the start waits for the connection: GUI navigation steps aside only then
    // (StreamSegue.connectionStarted), and a Stop pressed during the launch stays on the host
    // until the first poll of the stream, which ends the stream rather than StreamLight.
    //
    // Not created at all when the integration is off for this host: it would otherwise poll
    // a port nobody is listening on once a second for the whole session. The overlay's host
    // section already hides itself when every field reads -1, so nothing downstream needs to
    // know the poller is absent.
    if (m_StreamTweakEnabled) {
        m_HostMetricsPoller = new HostMetricsPoller(computer->activeAddress.address(), this);

        // If StreamTweak sends a stop signal via the STATS response, terminate the session
        // gracefully. We must NOT call interrupt() here because it forcibly aborts ENet via
        // LiInterruptConnection() before SDL_QUIT, which on an established session leaves the
        // host without a BYE and corrupts teardown (observed on ROG Ally / AMD: hard hang in
        // the renderer / WASAPI release path requiring power-cycle). requestGracefulStop()
        // skips LiInterruptConnection() and only pushes SDL_QUIT, letting the SDL event loop
        // perform a clean LiStopConnection() — the same path used by the local stop hotkey.
        connect(m_HostMetricsPoller, &HostMetricsPoller::stopRequested,
                this,                &Session::requestGracefulStop);
    }

    // Session telemetry sampler: sends one sample of client stats to StreamTweak every second.
    // start() is called later in exec() once the stream is running (after LiStartConnection).
    m_TelemetrySampler = new SessionTelemetrySampler(this);

    // Play time. Created here, with the sampler, because both own a QTimer and both need it
    // to belong to the Qt main thread — the connection completes on
    // AsyncConnectionStartThread, and a QTimer created there would never fire.
    m_PlaytimeFlushTimer = new QTimer(this);
    m_PlaytimeFlushTimer->setInterval(PlaytimeManager::kMinSessionSeconds * 1000);
    m_PlaytimeFlushTimer->setSingleShot(false);
    connect(m_PlaytimeFlushTimer, &QTimer::timeout, this, &Session::flushPlaytime);
}

void Session::flushPlaytime()
{
    if (!m_PlaytimeTracking || !m_PlaytimeTimer.isValid())
        return;

    const qint64 elapsed = m_PlaytimeTimer.elapsed() / 1000;
    const qint64 unbanked = elapsed - m_PlaytimeFlushedSecs;
    if (unbanked <= 0)
        return;

    PlaytimeManager::get()->addSeconds(m_Computer->uuid, m_App.name, m_App.id, unbanked);
    m_PlaytimeFlushedSecs = elapsed;
}

void Session::endPlaytime()
{
    if (!m_PlaytimeTracking)
        return;

    // Stop first: the record below is written once, and a flush landing between the two
    // would bank the same seconds twice.
    m_PlaytimeTracking = false;
    if (m_PlaytimeFlushTimer)
        m_PlaytimeFlushTimer->stop();

    const qint64 elapsed = m_PlaytimeTimer.isValid() ? m_PlaytimeTimer.elapsed() / 1000 : 0;
    const qint64 unbanked = qMax<qint64>(0, elapsed - m_PlaytimeFlushedSecs);

    // How the session went, read off the decoder while it is still alive. An empty set of
    // stats — every field at -1 — is what a session that never rendered a frame leaves
    // behind, and the panel prints dashes for it rather than zeroes.
    PlaytimeSessionStats stats;
    SDL_LockMutex(m_DecoderLock);
    if (m_VideoDecoder) {
        auto* ffDec = dynamic_cast<FFmpegVideoDecoder*>(m_VideoDecoder);
        if (ffDec)
            stats = ffDec->getSessionStats();
    }
    SDL_UnlockMutex(m_DecoderLock);
    stats.targetFps = m_StreamConfig.fps;

    // Only the tail goes towards the total — the flushes already took the rest — while the
    // full length is what decides "last played" and what gets stored as the session's
    // duration.
    PlaytimeManager::get()->endSession(m_Computer->uuid, m_App.name, m_App.id,
                                       unbanked, elapsed, stats);
}

Session::~Session()
{
    // NB: This may not get destroyed for a long time! Don't put any non-trivial cleanup here.
    // Use Session::exec() or DeferredSessionCleanupTask instead.

    SDL_DestroyMutex(m_DecoderLock);
}

void Session::snapshotPresentationSettings(SDL_Window* window)
{
    const bool requestedVrr = m_Preferences->enableVrr;
    m_VrrRequested = requestedVrr;
    m_VrrInactiveReason = nullptr;
    m_PresentationSettings.decoderSelection = m_Preferences->videoDecoderSelection;
    m_PresentationSettings.effectiveWindowMode = m_Preferences->windowMode;

    int strictRefreshRate = 0;
    const bool hasStrictRefreshRate = StreamUtils::tryGetDisplayRefreshRate(window, strictRefreshRate);
    m_PresentationSettings.refreshRate = hasStrictRefreshRate ? strictRefreshRate : 0;

    // Retain the legacy V-sync behavior when display information is incomplete,
    // but do not use its 60 Hz fallback to qualify VRR.
    const int vsyncRefreshRate = hasStrictRefreshRate ? strictRefreshRate : 60;
    if (!hasStrictRefreshRate) {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                    "Refresh rate unavailable; assuming 60 Hz for legacy pacing");
    }
    m_PresentationSettings.effectiveVsync = m_Preferences->enableVsync;
    if (m_PresentationSettings.effectiveVsync && vsyncRefreshRate + 5 < m_StreamConfig.fps) {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                    "Disabling V-sync because refresh rate limit exceeded");
        m_PresentationSettings.effectiveVsync = false;
    }

    m_PresentationSettings.enableFramePacing = m_PresentationSettings.effectiveVsync &&
                                               m_Preferences->framePacingMode != StreamingPreferences::FP_OFF;
    m_PresentationSettings.enableVrr = false;
    m_PresentationSettings.vrrLatencyMode = m_Preferences->vrrLatencyMode;
    m_PresentationSettings.smoothVrrFrameTiming = m_Preferences->smoothVrrFrameTiming;

    if (requestedVrr) {
        const bool hasAdaptiveHeadroom = hasStrictRefreshRate &&
            VrrRatePolicy::hasAdaptiveHeadroom(m_StreamConfig.fps,
                                               strictRefreshRate);
        if (!hasStrictRefreshRate) {
            SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                        "VRR disabled: invalid display refresh");
            m_VrrInactiveReason = "display refresh unknown";
        }
        if (!m_PresentationSettings.effectiveVsync) {
            SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                        "VRR disabled: ineffective V-sync");
            // ⚠️ V-Sync the user left ON was switched off just above because the frame rate
            // is past refresh + 5. Saying "V-Sync off" then blamed a setting that is on, while
            // Settings rightly names the frame rate (§73.16).
            m_VrrInactiveReason = m_Preferences->enableVsync ? "frame rate above display refresh"
                                                             : "V-Sync off";
        }
        if (hasStrictRefreshRate && m_PresentationSettings.effectiveVsync &&
                !hasAdaptiveHeadroom) {
            SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                        "VRR disabled: %d FPS exceeds the display maximum of %d Hz",
                        m_StreamConfig.fps, strictRefreshRate);
            m_VrrInactiveReason = "frame rate above display refresh";
        }
        if (hasStrictRefreshRate && m_PresentationSettings.effectiveVsync &&
                hasAdaptiveHeadroom) {
            m_PresentationSettings.enableVrr = true;
            m_PresentationSettings.effectiveWindowMode = StreamingPreferences::WM_FULLSCREEN_DESKTOP;
            SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                        "VRR requested at %d Hz; forcing borderless desktop fullscreen for this session",
                        strictRefreshRate);
        }
    }

    // A rejected VRR request still uses the seamless fixed-V-sync fallback.
    // Keep that fallback paced even when the separate frame-pacing preference
    // is off, matching renderer-level VRR rejection later in initialization.
    if (requestedVrr &&
            !m_PresentationSettings.enableVrr &&
            m_PresentationSettings.effectiveVsync) {
        m_PresentationSettings.enableFramePacing = true;
    }

    // 5.6.0 Fractional V-Sync (§64), resolved HERE and nowhere else, with the cascade it
    // has always had: V-Sync (which the refresh-rate check above can force off whatever
    // the profile says), frame pacing, and the setting itself — all read from
    // m_Preferences, the CLONE that carries host-profile overrides. Reading the global
    // singleton instead is the defect §64 shipped once and caught by accident.
    m_PresentationSettings.fractionalVsync = m_PresentationSettings.effectiveVsync &&
                                             m_PresentationSettings.enableFramePacing &&
                                             m_Preferences->fractionalVsync;

    // ⚠️ VRR and Fractional V-Sync are mutually exclusive, and VRR wins. On the VRR path
    // the present uses sync interval 0 (or the tearing flag), so a fractional interval
    // cannot apply at all: leaving the setting "on" would make it lie rather than do
    // anything. Said out loud in the log, because a dependent setting ignored in silence
    // is precisely what appsettings.h warns about for this family of options.
    //
    // ⚠️ The consequence worth knowing: a session that qualifies for VRR but has it
    // refused by the renderer later runs on fixed V-sync WITHOUT the fractional cadence.
    // Switching VRR off restores it. Re-deciding after the renderer has answered would
    // mean two places owning this setting, which is the arrangement §64 exists to prevent.
    if (m_PresentationSettings.enableVrr && m_PresentationSettings.fractionalVsync) {
        SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                    "Fractional V-Sync switched off for this session: VRR is active and "
                    "presents with sync interval 0");
        m_PresentationSettings.fractionalVsync = false;
    }

    // This is session-local state.  The stored window preference remains
    // untouched, so disabling VRR for a later stream returns to that choice.
    m_IsFullScreen = m_PresentationSettings.effectiveWindowMode != StreamingPreferences::WM_WINDOWED ||
                     !WMUtils::isRunningDesktopEnvironment();

    SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                "Presentation snapshot: V-sync %s, VRR requested %s, VRR enabled %s, "
                "fractional V-sync %s, refresh %d Hz, window mode %d",
                m_PresentationSettings.effectiveVsync ? "enabled" : "disabled",
                requestedVrr ? "yes" : "no",
                m_PresentationSettings.enableVrr ? "yes" : "no",
                m_PresentationSettings.fractionalVsync ? "on" : "off",
                m_PresentationSettings.refreshRate,
                static_cast<int>(m_PresentationSettings.effectiveWindowMode));
}

bool Session::initialize(QQuickWindow* qtWindow)
{
    m_QtWindow = qtWindow;

#ifdef Q_OS_DARWIN
    if (qEnvironmentVariableIntValue("I_WANT_BUGGY_FULLSCREEN") == 0) {
        // If we have a notch and the user specified one of the two native display modes
        // (notched or notchless), override the fullscreen mode to ensure it works as expected.
        // - SDL_HINT_VIDEO_MAC_FULLSCREEN_SPACES=0 will place the video underneath the notch
        // - SDL_HINT_VIDEO_MAC_FULLSCREEN_SPACES=1 will place the video below the notch
        bool shouldUseFullScreenSpaces = m_Preferences->windowMode != StreamingPreferences::WM_FULLSCREEN;
        SDL_DisplayMode desktopMode;
        SDL_Rect safeArea;
        for (int displayIndex = 0; StreamUtils::getNativeDesktopMode(displayIndex, &desktopMode, &safeArea); displayIndex++) {
            // Check if this display has a notch (safeArea != desktopMode)
            if (desktopMode.h != safeArea.h || desktopMode.w != safeArea.w) {
                // Check if we're trying to stream at the full native resolution (including notch)
                if (m_Preferences->width == desktopMode.w && m_Preferences->height == desktopMode.h) {
                    SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                                "Overriding default fullscreen mode for native fullscreen resolution");
                    shouldUseFullScreenSpaces = false;
                    break;
                }
                else if (m_Preferences->width == safeArea.w && m_Preferences->height == safeArea.h) {
                    SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                                "Overriding default fullscreen mode for native safe area resolution");
                    shouldUseFullScreenSpaces = true;
                    break;
                }
            }
        }

        // Using modesetting on modern versions of macOS is extremely unreliable
        // and leads to hangs, deadlocks, and other nasty stuff. The only time
        // people seem to use it is to get the full screen on notched Macs,
        // which setting SDL_HINT_VIDEO_MAC_FULLSCREEN_SPACES=1 also accomplishes
        // with much less headache.
        //
        // https://github.com/moonlight-stream/moonlight-qt/issues/973
        // https://github.com/moonlight-stream/moonlight-qt/issues/999
        // https://github.com/moonlight-stream/moonlight-qt/issues/1211
        // https://github.com/moonlight-stream/moonlight-qt/issues/1218
        SDL_SetHint(SDL_HINT_VIDEO_MAC_FULLSCREEN_SPACES, shouldUseFullScreenSpaces ? "1" : "0");
    }
#endif

    // Capability gate: refresh host capabilities right before codec/HDR
    // negotiation reads them. Eliminates the first-launch fallback to
    // H.264/SDR that happens when m_Computer->serverCodecModeSupport is
    // stale from an earlier background poll (e.g. host HDR display was
    // off, or the host had not yet finished encoder init).
    refreshHostCapabilities();

    if (SDL_InitSubSystem(SDL_INIT_VIDEO) != 0) {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                     "SDL_InitSubSystem(SDL_INIT_VIDEO) failed: %s",
                     SDL_GetError());
        return false;
    }

    // Stop text input. SDL enables it by default
    // when we initialize the video subsystem, but this
    // causes an IME popup when certain keys are held down
    // on macOS.
    SDL_StopTextInput();

    LiInitializeStreamConfiguration(&m_StreamConfig);
    m_StreamConfig.width = m_Preferences->width;
    m_StreamConfig.height = m_Preferences->height;

    int x, y, width, height;
    getWindowDimensions(x, y, width, height);

    // Create a hidden window to use for decoder initialization tests
    SDL_Window* testWindow = StreamUtils::createTestWindow();
    if (!testWindow) {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                     "Failed to create window for hardware decode test: %s",
                     SDL_GetError());
        SDL_QuitSubSystem(SDL_INIT_VIDEO);
        return false;
    }

    // createTestWindow() normally starts on display zero.  Move it to the
    // display selected for the real streaming window before snapshotting the
    // refresh rate, otherwise a multi-monitor session could qualify VRR using
    // the wrong panel's refresh.
    SDL_SetWindowPosition(testWindow, x, y);

    qInfo() << "Server GPU:" << m_Computer->gpuModel;
    qInfo() << "Server GFE version:" << m_Computer->gfeVersion;

    LiInitializeVideoCallbacks(&m_VideoCallbacks);
    m_VideoCallbacks.setup = drSetup;

    m_StreamConfig.fps = m_Preferences->fps;
    snapshotPresentationSettings(testWindow);
    m_StreamConfig.bitrate = m_Preferences->bitrateKbps;

#ifndef STEAM_LINK
    // Opt-in to all encryption features if we detect that the platform
    // has AES cryptography acceleration instructions and more than 2 cores.
    if (StreamUtils::hasFastAes() && SDL_GetCPUCount() > 2) {
        m_StreamConfig.encryptionFlags = ENCFLG_ALL;
    }
    else {
        // Enable audio encryption as long as we're not on Steam Link.
        // That hardware can hardly handle Opus decoding at all.
        m_StreamConfig.encryptionFlags = ENCFLG_AUDIO;
    }
#endif

    SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                "Video bitrate: %d kbps",
                m_StreamConfig.bitrate);

    RAND_bytes(reinterpret_cast<unsigned char*>(m_StreamConfig.remoteInputAesKey),
               sizeof(m_StreamConfig.remoteInputAesKey));

    // Only the first 4 bytes are populated in the RI key IV
    RAND_bytes(reinterpret_cast<unsigned char*>(m_StreamConfig.remoteInputAesIv), 4);

    switch (m_Preferences->audioConfig)
    {
    case StreamingPreferences::AC_STEREO:
        m_StreamConfig.audioConfiguration = AUDIO_CONFIGURATION_STEREO;
        break;
    case StreamingPreferences::AC_51_SURROUND:
        m_StreamConfig.audioConfiguration = AUDIO_CONFIGURATION_51_SURROUND;
        break;
    case StreamingPreferences::AC_71_SURROUND:
        m_StreamConfig.audioConfiguration = AUDIO_CONFIGURATION_71_SURROUND;
        break;
    }

    LiInitializeAudioCallbacks(&m_AudioCallbacks);
    m_AudioCallbacks.init = arInit;
    m_AudioCallbacks.cleanup = arCleanup;
    m_AudioCallbacks.decodeAndPlaySample = arDecodeAndPlaySample;
    m_AudioCallbacks.capabilities = getAudioRendererCapabilities(m_StreamConfig.audioConfiguration);

    SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                "Audio channel count: %d",
                CHANNEL_COUNT_FROM_AUDIO_CONFIGURATION(m_StreamConfig.audioConfiguration));
    SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                "Audio channel mask: %X",
                CHANNEL_MASK_FROM_AUDIO_CONFIGURATION(m_StreamConfig.audioConfiguration));

    // Start with all codecs and profiles in priority order
    m_SupportedVideoFormats.append(VIDEO_FORMAT_AV1_HIGH10_444);
    m_SupportedVideoFormats.append(VIDEO_FORMAT_AV1_MAIN10);
    m_SupportedVideoFormats.append(VIDEO_FORMAT_H265_REXT10_444);
    m_SupportedVideoFormats.append(VIDEO_FORMAT_H265_MAIN10);
    m_SupportedVideoFormats.append(VIDEO_FORMAT_AV1_HIGH8_444);
    m_SupportedVideoFormats.append(VIDEO_FORMAT_AV1_MAIN8);
    m_SupportedVideoFormats.append(VIDEO_FORMAT_H265_REXT8_444);
    m_SupportedVideoFormats.append(VIDEO_FORMAT_H265);
    m_SupportedVideoFormats.append(VIDEO_FORMAT_H264_HIGH8_444);
    m_SupportedVideoFormats.append(VIDEO_FORMAT_H264);

    switch (m_Preferences->videoCodecConfig)
    {
    case StreamingPreferences::VCC_AUTO:
    {
        // Codecs are checked in order of ascending decode complexity to ensure
        // the the deprioritized list prefers lighter codecs for software decoding

        // H.264 is already the lowest priority codec, so we don't need to do
        // any probing for deprioritization for it here.

        auto hevcDA = getDecoderAvailability(testWindow,
                                             m_Preferences->videoDecoderSelection,
                                             m_Preferences->enableYUV444 ?
                                                 (m_Preferences->enableHdr ? VIDEO_FORMAT_H265_REXT10_444 : VIDEO_FORMAT_H265_REXT8_444) :
                                                 (m_Preferences->enableHdr ? VIDEO_FORMAT_H265_MAIN10 : VIDEO_FORMAT_H265),
                                             m_StreamConfig.width,
                                             m_StreamConfig.height,
                                             m_StreamConfig.fps);
        if (hevcDA == DecoderAvailability::None && m_Preferences->enableHdr) {
            // Remove all 10-bit HEVC profiles
            m_SupportedVideoFormats.removeByMask(VIDEO_FORMAT_MASK_H265 & VIDEO_FORMAT_MASK_10BIT);

            // Check if we have 10-bit AV1 support
            auto av1DA = getDecoderAvailability(testWindow,
                                                m_Preferences->videoDecoderSelection,
                                                m_Preferences->enableYUV444 ? VIDEO_FORMAT_AV1_HIGH10_444 : VIDEO_FORMAT_AV1_MAIN10,
                                                m_StreamConfig.width,
                                                m_StreamConfig.height,
                                                m_StreamConfig.fps);
            if (av1DA == DecoderAvailability::None) {
                // Remove all 10-bit AV1 profiles
                m_SupportedVideoFormats.removeByMask(VIDEO_FORMAT_MASK_AV1 & VIDEO_FORMAT_MASK_10BIT);

                // There are no available 10-bit profiles, so reprobe for 8-bit HEVC
                // and we'll proceed as normal for an SDR streaming scenario.
                SDL_assert(!(m_SupportedVideoFormats & VIDEO_FORMAT_MASK_10BIT));
                hevcDA = getDecoderAvailability(testWindow,
                                                m_Preferences->videoDecoderSelection,
                                                m_Preferences->enableYUV444 ? VIDEO_FORMAT_H265_REXT8_444 : VIDEO_FORMAT_H265,
                                                m_StreamConfig.width,
                                                m_StreamConfig.height,
                                                m_StreamConfig.fps);
            }
        }

        if (hevcDA != DecoderAvailability::Hardware) {
            // Deprioritize HEVC unless the user forced software decoding and enabled HDR.
            // We need HEVC in that case because we cannot support 10-bit content with H.264,
            // which would ordinarily be prioritized for software decoding performance.
            if (m_Preferences->videoDecoderSelection != StreamingPreferences::VDS_FORCE_SOFTWARE || !m_Preferences->enableHdr) {
                m_SupportedVideoFormats.deprioritizeByMask(VIDEO_FORMAT_MASK_H265);
            }
        }

        // Deprioritize AV1 unless we can't hardware decode HEVC, and have HDR enabled
        // or we're on Windows or a non-x86 Linux/BSD.
        //
        // Normally, we'd assume hardware that can't decode HEVC definitely can't decode
        // AV1 either, and we wouldn't even bother probing for AV1 support. However, some
        // Windows business systems have HEVC support disabled in firmware from the factory,
        // yet they can still decode AV1 in hardware. To avoid falling back to H.264 on
        // these systems, we don't deprioritize AV1. This firmware-based HEVC licensing
        // behavior seems to be unique to Windows, and Linux on the same system is able
        // to decode HEVC in hardware normally using VAAPI.
        // https://www.reddit.com/r/GeForceNOW/comments/1omsckt/psa_be_wary_of_purchasing_dell_computers_with/
        //
        // Some embedded Linux platforms have incomplete V4L2 decoding support which can
        // lead to unusual cases where a system might support H.264 and AV1 but not HEVC,
        // even if the underlying hardware supports all three. RK3588 is an example of
        // such a SoC. To handle this situation, we will also probe for AV1 if we're on
        // a non-x86 non-macOS UNIX system.
        //
        // We want to keep AV1 at the top of the list for HDR with software decoding
        // because dav1d is higher performance than FFmpeg's HEVC software decoder.
        if (hevcDA == DecoderAvailability::Hardware
#if !defined(Q_OS_WIN32) && (!(defined(Q_OS_UNIX) && !defined(Q_OS_DARWIN)) || defined(Q_PROCESSOR_X86))
            || !m_Preferences->enableHdr
#endif
            ) {
            m_SupportedVideoFormats.deprioritizeByMask(VIDEO_FORMAT_MASK_AV1);
        }
        else if (!m_Preferences->enableHdr &&
                   getDecoderAvailability(testWindow,
                                          m_Preferences->videoDecoderSelection,
                                          m_Preferences->enableYUV444 ? VIDEO_FORMAT_AV1_HIGH8_444 : VIDEO_FORMAT_AV1_MAIN8,
                                          m_StreamConfig.width,
                                          m_StreamConfig.height,
                                          m_StreamConfig.fps) != DecoderAvailability::Hardware) {
            m_SupportedVideoFormats.deprioritizeByMask(VIDEO_FORMAT_MASK_AV1);
        }

#ifdef Q_OS_DARWIN
        {
            // Prior to GFE 3.11, GFE did not allow us to constrain
            // the number of reference frames, so we have to fixup the SPS
            // to allow decoding via VideoToolbox on macOS. Since we don't
            // have fixup code for HEVC, just avoid it if GFE is too old.
            QVector<int> gfeVersion = NvHTTP::parseQuad(m_Computer->gfeVersion);
            if (gfeVersion.isEmpty() || // Very old versions don't have GfeVersion at all
                    gfeVersion[0] < 3 ||
                    (gfeVersion[0] == 3 && gfeVersion[1] < 11)) {
                SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                            "Disabling HEVC on macOS due to old GFE version");
                m_SupportedVideoFormats.removeByMask(VIDEO_FORMAT_MASK_H265);
            }
        }
#endif
        break;
    }
    case StreamingPreferences::VCC_FORCE_H264:
        m_SupportedVideoFormats.removeByMask(~VIDEO_FORMAT_MASK_H264);
        break;
    case StreamingPreferences::VCC_FORCE_HEVC:
    case StreamingPreferences::VCC_FORCE_HEVC_HDR_DEPRECATED:
        m_SupportedVideoFormats.removeByMask(~VIDEO_FORMAT_MASK_H265);
        break;
    case StreamingPreferences::VCC_FORCE_AV1:
        // We'll try to fall back to HEVC first if AV1 fails. We'd rather not fall back
        // straight to H.264 if the user asked for AV1 and the host doesn't support it.
        m_SupportedVideoFormats.removeByMask(~(VIDEO_FORMAT_MASK_AV1 | VIDEO_FORMAT_MASK_H265));
        break;
    case StreamingPreferences::VCC_FORCE_PYROWAVE:
        // PyroWave is only ever used on request, since it needs a wired link with
        // hundreds of Mbps to spare. H.264 remains the fallback for other hosts.
        // The 4:4:4 and 10-bit profiles are masked below like the other codecs'.
        m_SupportedVideoFormats.removeByMask(~VIDEO_FORMAT_MASK_H264);
        m_SupportedVideoFormats.prepend(VIDEO_FORMAT_PYROWAVE);
        m_SupportedVideoFormats.prepend(VIDEO_FORMAT_PYROWAVE_444);
        m_SupportedVideoFormats.prepend(VIDEO_FORMAT_PYROWAVE_HDR10);
        m_SupportedVideoFormats.prepend(VIDEO_FORMAT_PYROWAVE_HDR10_444);
        break;
    }

    // NB: Since deprioritization puts codecs in reverse order (at the bottom of the list),
    // we want to deprioritize for the most critical attributes last to ensure they are the
    // lowest priority codecs during server negotiation. Here we do that with YUV 4:4:4 and
    // HDR to ensure we never pick a codec profile that doesn't meet the user's requirement
    // if we can avoid it.

    // Mask off YUV 4:4:4 codecs if the option is not enabled
    if (!m_Preferences->enableYUV444) {
        m_SupportedVideoFormats.removeByMask(VIDEO_FORMAT_MASK_YUV444);
    }
    else {
        // Deprioritize YUV 4:2:0 codecs if the user wants YUV 4:4:4
        //
        // NB: Since this happens first before deprioritizing HDR, we will
        // pick a YUV 4:4:4 profile instead of a 10-bit profile if they
        // aren't both available together for any codec.
        m_SupportedVideoFormats.deprioritizeByMask(~VIDEO_FORMAT_MASK_YUV444);
    }

    // Mask off 10-bit codecs if HDR is not enabled
    if (!m_Preferences->enableHdr) {
        m_SupportedVideoFormats.removeByMask(VIDEO_FORMAT_MASK_10BIT);
    }
    else {
        // Deprioritize 8-bit codecs if HDR is enabled
        m_SupportedVideoFormats.deprioritizeByMask(~VIDEO_FORMAT_MASK_10BIT);
    }

    if (m_PresentationSettings.enableVrr) {
        // The session snapshot has already established that this is an active
        // VRR request.  Do not overwrite the saved mode, but always create the
        // streaming window in the compatible borderless mode.
        m_FullScreenFlag = SDL_WINDOW_FULLSCREEN_DESKTOP;
    }
    else {
        switch (m_PresentationSettings.effectiveWindowMode)
        {
        default:
            // Normally we'd default to fullscreen desktop when starting in windowed
            // mode, but in the case of a slow GPU, we want to use real fullscreen
            // to allow the display to assist with the video scaling work.
            if (WMUtils::isGpuSlow()) {
                m_FullScreenFlag = SDL_WINDOW_FULLSCREEN;
                break;
            }
            // Fall-through
        case StreamingPreferences::WM_FULLSCREEN_DESKTOP:
            // Only use full-screen desktop mode if we're running a desktop environment
            if (WMUtils::isRunningDesktopEnvironment()) {
                m_FullScreenFlag = SDL_WINDOW_FULLSCREEN_DESKTOP;
                break;
            }
            // Fall-through
        case StreamingPreferences::WM_FULLSCREEN:
#ifdef Q_OS_DARWIN
            if (qEnvironmentVariableIntValue("I_WANT_BUGGY_FULLSCREEN") == 0) {
                // Don't use "real" fullscreen on macOS by default. See comments above.
                m_FullScreenFlag = SDL_WINDOW_FULLSCREEN_DESKTOP;
            }
            else {
                m_FullScreenFlag = SDL_WINDOW_FULLSCREEN;
            }
#else
            m_FullScreenFlag = SDL_WINDOW_FULLSCREEN;
#endif
            break;
        }
    }

#if !SDL_VERSION_ATLEAST(2, 0, 11)
    // HACK: Using a full-screen window breaks mouse capture on the Pi's LXDE
    // GUI environment. Force the session to use windowed mode (which won't
    // really matter anyway because the MMAL renderer always draws full-screen).
    if (!m_PresentationSettings.enableVrr && qgetenv("DESKTOP_SESSION") == "LXDE-pi") {
        SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                    "Forcing windowed mode on LXDE-Pi");
        m_FullScreenFlag = 0;
    }
#endif

    // Check for validation errors/warnings and emit
    // signals for them, if appropriate
    bool ret = validateLaunch(testWindow);

    if (ret) {
        // Video format is now locked in
        m_StreamConfig.supportedVideoFormats = m_SupportedVideoFormats.front();

        // Populate decoder-dependent properties.
        // Must be done after validateLaunch() since m_StreamConfig is finalized.
        ret = populateDecoderProperties(testWindow);
    }

    SDL_DestroyWindow(testWindow);

    if (!ret) {
        SDL_QuitSubSystem(SDL_INIT_VIDEO);
        return false;
    }

    return true;
}

void Session::emitLaunchWarning(QString text)
{
    if (m_Preferences->configurationWarnings) {
        // Queue this launch warning to be displayed after validation
        m_LaunchWarnings.append(text);
        emit launchWarningsChanged();
    }
}

void Session::refreshHostCapabilities()
{
    // Skip when the user explicitly forces H.264 SDR without YUV 4:4:4 — none
    // of the stale-prone bits (HDR, AV1, HEVC, YUV444) matter on that path,
    // so the synchronous fetch would only add latency for no benefit.
    bool wantsAdvanced = m_Preferences->enableHdr
                      || m_Preferences->enableYUV444
                      || m_Preferences->videoCodecConfig != StreamingPreferences::VCC_FORCE_H264;
    if (!wantsAdvanced) {
        return;
    }

    qInfo() << "Capability gate: refreshing host serverinfo before launch";

    QNetworkAccessManager nam;
    for (auto& address : m_Computer->uniqueAddresses()) {
        if (address.isNull()) {
            continue;
        }

        // Mirror PcMonitorThread::tryPollComputer: pass 0 for httpsPort so
        // NvHTTP rediscovers it from the HTTP response. Using a cached value
        // here would risk failing if the port has changed.
        NvHTTP http(address, 0, m_Computer->serverCert, !m_Computer->isNvidiaServerSoftware, &nam);

        QString serverInfo;
        try {
            // fastFail=true uses a 2s timeout — bounded latency for the user.
            serverInfo = http.getServerInfo(NvHTTP::NvLogLevel::NVLL_NONE, true);
        } catch (...) {
            continue;
        }

        try {
            NvComputer freshState(http, serverInfo);
            if (freshState.uuid != m_Computer->uuid) {
                qWarning() << "Capability gate: UUID mismatch from"
                           << address.toString() << "— ignoring response";
                continue;
            }
            int oldScm = m_Computer->serverCodecModeSupport;
            m_Computer->update(freshState);
            qInfo() << "Capability gate: SCM"
                    << Qt::hex << oldScm << "->" << m_Computer->serverCodecModeSupport
                    << Qt::dec;
            return;
        } catch (...) {
            continue;
        }
    }

    qWarning() << "Capability gate: refresh failed on all addresses — proceeding with cached state";
}

bool Session::validateLaunch(SDL_Window* testWindow)
{
    if (m_Preferences->absoluteMouseMode && !m_App.isAppCollectorGame) {
        emitLaunchWarning(tr("Your selection to enable remote desktop mouse mode may cause problems in games."));
    }

    if (m_Preferences->videoDecoderSelection == StreamingPreferences::VDS_FORCE_SOFTWARE) {
        emitLaunchWarning(tr("Your settings selection to force software decoding may cause poor streaming performance."));
    }

    if (m_SupportedVideoFormats & VIDEO_FORMAT_MASK_PYROWAVE) {
        if (!(m_Computer->serverCodecModeSupport & SCM_PYROWAVE)) {
            emitLaunchWarning(tr("Your host PC doesn't support PyroWave. Using H.264 instead."));
            m_SupportedVideoFormats.removeByMask(VIDEO_FORMAT_MASK_PYROWAVE);
        }
        else if (getDecoderAvailability(testWindow,
                                        StreamingPreferences::VDS_FORCE_HARDWARE,
                                        m_SupportedVideoFormats.front(),
                                        m_StreamConfig.width,
                                        m_StreamConfig.height,
                                        m_StreamConfig.fps) == DecoderAvailability::None) {
            emitLaunchWarning(tr("This PC's GPU driver can't decode PyroWave. Using H.264 instead."));
            m_SupportedVideoFormats.removeByMask(VIDEO_FORMAT_MASK_PYROWAVE);
        }
        else {
            // One warning, about the narrower end (6.4.0). Nonary's two checks each spoke for
            // themselves, so a host and a client both on 2.5 Gbps showed the same sentence
            // twice; the stream is held back by the slower link, so that is the one to name.
            const int hostLinkMbps = int(m_Computer->pyrowaveHostLinkMbps);
            const int clientLinkMbps = NetworkBuffers::routedWiredLinkMbps(
                QHostAddress(m_Computer->activeAddress.address()));
            const bool hostShort = hostLinkMbps > 0 && m_StreamConfig.bitrate > hostLinkMbps * 800;
            const bool clientShort = clientLinkMbps > 0 && m_StreamConfig.bitrate > clientLinkMbps * 800;
            if (hostShort && clientShort && hostLinkMbps == clientLinkMbps) {
                emitLaunchWarning(tr("PyroWave is set to %1 Mbps, but the %2 Mbps wired links of the host and this PC leave room for only about %3 Mbps of video. Lower the bitrate.")
                                  .arg(m_StreamConfig.bitrate / 1000).arg(hostLinkMbps).arg(hostLinkMbps * 8 / 10));
            }
            else if (hostShort && (!clientShort || hostLinkMbps < clientLinkMbps)) {
                emitLaunchWarning(tr("PyroWave is set to %1 Mbps, but the host's %2 Mbps wired link leaves room for only about %3 Mbps of video. Lower the bitrate.")
                                  .arg(m_StreamConfig.bitrate / 1000).arg(hostLinkMbps).arg(hostLinkMbps * 8 / 10));
            }
            else if (clientShort) {
                emitLaunchWarning(tr("PyroWave is set to %1 Mbps, but this PC's %2 Mbps wired link leaves room for only about %3 Mbps of video. Lower the bitrate.")
                                  .arg(m_StreamConfig.bitrate / 1000).arg(clientLinkMbps).arg(clientLinkMbps * 8 / 10));
            }
            // Nonary's launchWarning() points to a fix button in his Settings that StreamLight
            // does not have (6.4.0), so the same check gets a message that says where to look.
            if (NetworkBuffers::receiveBufferTooSmall()) {
                emitLaunchWarning(tr("This PC's network adapter has a small receive buffer, so PyroWave frames may lose detail. Raise its receive buffers in the adapter's advanced properties in Device Manager."));
            }
        }
    }

    if (m_SupportedVideoFormats & VIDEO_FORMAT_MASK_AV1) {
        if (m_SupportedVideoFormats.maskByServerCodecModes(m_Computer->serverCodecModeSupport & SCM_MASK_AV1) == 0) {
            if (m_Preferences->videoCodecConfig == StreamingPreferences::VCC_FORCE_AV1) {
                emitLaunchWarning(tr("Your host software or GPU doesn't support encoding AV1."));
            }

            // Moonlight-common-c will handle this case already, but we want
            // to set this explicitly here so we can do our hardware acceleration
            // check below.
            m_SupportedVideoFormats.removeByMask(VIDEO_FORMAT_MASK_AV1);
        }
        else {
            if (!m_Preferences->enableHdr && // HDR is checked below
                 m_Preferences->videoDecoderSelection == StreamingPreferences::VDS_AUTO && // Force hardware decoding checked below
                 m_Preferences->videoCodecConfig != StreamingPreferences::VCC_AUTO && // Auto VCC is already checked in initialize()
                 getDecoderAvailability(testWindow,
                                        m_Preferences->videoDecoderSelection,
                                        VIDEO_FORMAT_AV1_MAIN8,
                                        m_StreamConfig.width,
                                        m_StreamConfig.height,
                                        m_StreamConfig.fps) != DecoderAvailability::Hardware) {
                emitLaunchWarning(tr("Using software decoding due to your selection to force AV1 without GPU support. This may cause poor streaming performance."));
            }

            if (m_Preferences->videoCodecConfig == StreamingPreferences::VCC_FORCE_AV1) {
                m_SupportedVideoFormats.removeByMask(~VIDEO_FORMAT_MASK_AV1);
            }
        }
    }

    if (m_SupportedVideoFormats & VIDEO_FORMAT_MASK_H265) {
        if (m_Computer->maxLumaPixelsHEVC == 0) {
            if (m_Preferences->videoCodecConfig == StreamingPreferences::VCC_FORCE_HEVC) {
                emitLaunchWarning(tr("Your host PC doesn't support encoding HEVC."));
            }

            // Moonlight-common-c will handle this case already, but we want
            // to set this explicitly here so we can do our hardware acceleration
            // check below.
            m_SupportedVideoFormats.removeByMask(VIDEO_FORMAT_MASK_H265);
        }
        else {
            if (!m_Preferences->enableHdr && // HDR is checked below
                 m_Preferences->videoDecoderSelection == StreamingPreferences::VDS_AUTO && // Force hardware decoding checked below
                 m_Preferences->videoCodecConfig != StreamingPreferences::VCC_AUTO && // Auto VCC is already checked in initialize()
                 getDecoderAvailability(testWindow,
                                        m_Preferences->videoDecoderSelection,
                                        VIDEO_FORMAT_H265,
                                        m_StreamConfig.width,
                                        m_StreamConfig.height,
                                        m_StreamConfig.fps) != DecoderAvailability::Hardware) {
                emitLaunchWarning(tr("Using software decoding due to your selection to force HEVC without GPU support. This may cause poor streaming performance."));
            }

            if (m_Preferences->videoCodecConfig == StreamingPreferences::VCC_FORCE_HEVC) {
                m_SupportedVideoFormats.removeByMask(~VIDEO_FORMAT_MASK_H265);
            }
        }
    }

    if (!(m_SupportedVideoFormats & ~VIDEO_FORMAT_MASK_H264) &&
            m_Preferences->videoDecoderSelection == StreamingPreferences::VDS_AUTO &&
            getDecoderAvailability(testWindow,
                                   m_Preferences->videoDecoderSelection,
                                   VIDEO_FORMAT_H264,
                                   m_StreamConfig.width,
                                   m_StreamConfig.height,
                                   m_StreamConfig.fps) != DecoderAvailability::Hardware) {

        if (m_Preferences->videoCodecConfig == StreamingPreferences::VCC_FORCE_H264) {
            emitLaunchWarning(tr("Using software decoding due to your selection to force H.264 without GPU support. This may cause poor streaming performance."));
        }
        else {
            if (m_Computer->maxLumaPixelsHEVC == 0 &&
                    getDecoderAvailability(testWindow,
                                           m_Preferences->videoDecoderSelection,
                                           VIDEO_FORMAT_H265,
                                           m_StreamConfig.width,
                                           m_StreamConfig.height,
                                           m_StreamConfig.fps) == DecoderAvailability::Hardware) {
                emitLaunchWarning(tr("Your host PC and client PC don't support the same video codecs. This may cause poor streaming performance."));
            }
            else {
                emitLaunchWarning(tr("Your client GPU doesn't support H.264 decoding. This may cause poor streaming performance."));
            }
        }
    }

    if (m_Preferences->enableHdr) {
        if (m_Preferences->videoCodecConfig == StreamingPreferences::VCC_FORCE_H264) {
            emitLaunchWarning(tr("HDR is not supported using the H.264 codec."));
            m_SupportedVideoFormats.removeByMask(VIDEO_FORMAT_MASK_10BIT);
        }
        else if (!(m_SupportedVideoFormats & VIDEO_FORMAT_MASK_10BIT)) {
            emitLaunchWarning(tr("This PC's GPU doesn't support 10-bit HEVC or AV1 decoding for HDR streaming."));
        }
        // Check that the server GPU supports HDR
        else if (m_SupportedVideoFormats.maskByServerCodecModes(m_Computer->serverCodecModeSupport & SCM_MASK_10BIT) == 0) {
            emitLaunchWarning(tr("Your host PC doesn't support HDR streaming."));
            m_SupportedVideoFormats.removeByMask(VIDEO_FORMAT_MASK_10BIT);
        }
        else if (m_Preferences->videoCodecConfig != StreamingPreferences::VCC_AUTO) { // Auto was already checked during init
            bool displayedHdrSoftwareDecodeWarning = false;

            // Check that the available HDR-capable codecs on the client and server are compatible
            if (m_SupportedVideoFormats.maskByServerCodecModes(m_Computer->serverCodecModeSupport & SCM_AV1_MAIN10)) {
                auto da = getDecoderAvailability(testWindow,
                                                 m_Preferences->videoDecoderSelection,
                                                 VIDEO_FORMAT_AV1_MAIN10,
                                                 m_StreamConfig.width,
                                                 m_StreamConfig.height,
                                                 m_StreamConfig.fps);
                if (da == DecoderAvailability::None) {
                    emitLaunchWarning(tr("This PC's GPU doesn't support AV1 Main10 decoding for HDR streaming."));
                    m_SupportedVideoFormats.removeByMask(VIDEO_FORMAT_AV1_MAIN10);
                }
                else if (da == DecoderAvailability::Software &&
                           m_Preferences->videoDecoderSelection != StreamingPreferences::VDS_FORCE_SOFTWARE &&
                           !displayedHdrSoftwareDecodeWarning) {
                    emitLaunchWarning(tr("Using software decoding due to your selection to force HDR without GPU support. This may cause poor streaming performance."));
                    displayedHdrSoftwareDecodeWarning = true;
                }
            }
            if (m_SupportedVideoFormats.maskByServerCodecModes(m_Computer->serverCodecModeSupport & SCM_HEVC_MAIN10)) {
                auto da = getDecoderAvailability(testWindow,
                                                 m_Preferences->videoDecoderSelection,
                                                 VIDEO_FORMAT_H265_MAIN10,
                                                 m_StreamConfig.width,
                                                 m_StreamConfig.height,
                                                 m_StreamConfig.fps);
                if (da == DecoderAvailability::None) {
                    emitLaunchWarning(tr("This PC's GPU doesn't support HEVC Main10 decoding for HDR streaming."));
                    m_SupportedVideoFormats.removeByMask(VIDEO_FORMAT_H265_MAIN10);
                }
                else if (da == DecoderAvailability::Software &&
                         m_Preferences->videoDecoderSelection != StreamingPreferences::VDS_FORCE_SOFTWARE &&
                         !displayedHdrSoftwareDecodeWarning) {
                    emitLaunchWarning(tr("Using software decoding due to your selection to force HDR without GPU support. This may cause poor streaming performance."));
                    displayedHdrSoftwareDecodeWarning = true;
                }
            }
        }

        // Check for compatibility between server and client codecs
        if ((m_SupportedVideoFormats & VIDEO_FORMAT_MASK_10BIT) && // Ignore this check if we already failed one above
            !(m_SupportedVideoFormats.maskByServerCodecModes(m_Computer->serverCodecModeSupport) & VIDEO_FORMAT_MASK_10BIT)) {
            emitLaunchWarning(tr("Your host PC and client PC don't support the same HDR video codecs."));
            m_SupportedVideoFormats.removeByMask(VIDEO_FORMAT_MASK_10BIT);
        }
    }

    if (m_Preferences->enableYUV444) {
        if (!(m_Computer->serverCodecModeSupport & SCM_MASK_YUV444)) {
            emitLaunchWarning(tr("Your host PC doesn't support YUV 4:4:4 streaming."));
            m_SupportedVideoFormats.removeByMask(VIDEO_FORMAT_MASK_YUV444);
        }
        else {
            m_SupportedVideoFormats.removeByMask(~m_SupportedVideoFormats.maskByServerCodecModes(m_Computer->serverCodecModeSupport));

            if (!m_SupportedVideoFormats.isEmpty() &&
                !(m_SupportedVideoFormats.front() & VIDEO_FORMAT_MASK_YUV444)) {
                emitLaunchWarning(tr("Your host PC doesn't support YUV 4:4:4 streaming for selected video codec."));
            }
            else if (m_Preferences->videoDecoderSelection != StreamingPreferences::VDS_FORCE_SOFTWARE) {
                while (!m_SupportedVideoFormats.isEmpty() &&
                       (m_SupportedVideoFormats.front() & VIDEO_FORMAT_MASK_YUV444) &&
                       getDecoderAvailability(testWindow,
                                              m_Preferences->videoDecoderSelection,
                                              m_SupportedVideoFormats.front(),
                                              m_StreamConfig.width,
                                              m_StreamConfig.height,
                                              m_StreamConfig.fps) != DecoderAvailability::Hardware) {
                    if (m_Preferences->videoDecoderSelection == StreamingPreferences::VDS_FORCE_HARDWARE) {
                        m_SupportedVideoFormats.removeFirst();
                    }
                    else {
                        emitLaunchWarning(tr("Using software decoding due to your selection to force YUV 4:4:4 without GPU support. This may cause poor streaming performance."));
                        break;
                    }
                }
                if (!m_SupportedVideoFormats.isEmpty() &&
                    !(m_SupportedVideoFormats.front() & VIDEO_FORMAT_MASK_YUV444)) {
                    emitLaunchWarning(tr("This PC's GPU doesn't support YUV 4:4:4 decoding for selected video codec."));
                }
            }
        }
    }

    if (m_StreamConfig.width >= 3840) {
        // Only allow 4K on GFE 3.x+
        if (m_Computer->gfeVersion.isEmpty() || m_Computer->gfeVersion.startsWith("2.")) {
            emitLaunchWarning(tr("GeForce Experience 3.0 or higher is required for 4K streaming."));

            m_StreamConfig.width = 1920;
            m_StreamConfig.height = 1080;
        }
    }

    // Test if audio works at the specified audio configuration
    bool audioTestPassed = testAudio(m_StreamConfig.audioConfiguration);

    // Gracefully degrade to stereo if surround sound doesn't work
    if (!audioTestPassed && CHANNEL_COUNT_FROM_AUDIO_CONFIGURATION(m_StreamConfig.audioConfiguration) > 2) {
        audioTestPassed = testAudio(AUDIO_CONFIGURATION_STEREO);
        if (audioTestPassed) {
            m_StreamConfig.audioConfiguration = AUDIO_CONFIGURATION_STEREO;
            emitLaunchWarning(tr("Your selected surround sound setting is not supported by the current audio device."));
        }
    }

    // If nothing worked, warn the user that audio will not work
    if (!audioTestPassed) {
        emitLaunchWarning(tr("Failed to open audio device. Audio will be unavailable during this session."));
    }

    // Check for unmapped gamepads
    if (!SdlInputHandler::getUnmappedGamepads().isEmpty()) {
        emitLaunchWarning(tr("An attached gamepad has no mapping and won't be usable. Visit the StreamLight help to resolve this."));
    }

    // If we removed all codecs with the checks above, use H.264 as the codec of last resort.
    if (m_SupportedVideoFormats.empty()) {
        m_SupportedVideoFormats.append(VIDEO_FORMAT_H264);
    }

    // NVENC will fail to initialize when any dimension exceeds 4096 using:
    // - H.264 on all versions of NVENC
    // - HEVC prior to Pascal
    //
    // However, if we aren't using Nvidia hosting software, don't assume anything about
    // encoding capabilities by using HEVC Main 10 support. It will likely be wrong.
    if ((m_StreamConfig.width > 4096 || m_StreamConfig.height > 4096) && m_Computer->isNvidiaServerSoftware) {
        // Pascal added support for 8K HEVC encoding support. Maxwell 2 could encode HEVC but only up to 4K.
        // We can't directly identify Pascal, but we can look for HEVC Main10 which was added in the same generation.
        if (m_Computer->maxLumaPixelsHEVC == 0 || !(m_Computer->serverCodecModeSupport & SCM_HEVC_MAIN10)) {
            emit displayLaunchError(tr("Your host PC's GPU doesn't support streaming video resolutions over 4K."));
            return false;
        }
        else if ((m_SupportedVideoFormats & ~VIDEO_FORMAT_MASK_H264) == 0) {
            emit displayLaunchError(tr("Video resolutions over 4K are not supported by the H.264 codec."));
            return false;
        }
    }

    if (m_Preferences->videoDecoderSelection == StreamingPreferences::VDS_FORCE_HARDWARE &&
            !(m_SupportedVideoFormats & VIDEO_FORMAT_MASK_10BIT) && // HDR was already checked for hardware decode support above
            getDecoderAvailability(testWindow,
                                   m_Preferences->videoDecoderSelection,
                                   m_SupportedVideoFormats.front(),
                                   m_StreamConfig.width,
                                   m_StreamConfig.height,
                                   m_StreamConfig.fps) != DecoderAvailability::Hardware) {
        if (m_Preferences->videoCodecConfig == StreamingPreferences::VCC_AUTO) {
            emit displayLaunchError(tr("Your selection to force hardware decoding cannot be satisfied due to missing hardware decoding support on this PC's GPU."));
        }
        else {
            emit displayLaunchError(tr("Your codec selection and force hardware decoding setting are not compatible. This PC's GPU lacks support for decoding your chosen codec."));
        }

        // Fail the launch, because we won't manage to get a decoder for the actual stream
        return false;
    }

    return true;
}


class DeferredSessionCleanupTask : public QRunnable
{
public:
    DeferredSessionCleanupTask(Session* session) :
        m_Session(session) {}

private:
    virtual ~DeferredSessionCleanupTask() override
    {
        // Allow another session to start now that we're cleaned up
        Session::s_ActiveSession = nullptr;
        Session::s_ActiveSessionSemaphore.release();

        // Notify that the session is ready to be cleaned up
        emit m_Session->readyForDeletion();
    }

    void run() override
    {
        // Only quit the running app if our session terminated gracefully. Quit session and
        // Pause session say what they want themselves; anything else follows the preference.
        const bool quitHostApp = m_Session->m_HostAppOnEnd >= 0
                ? m_Session->m_HostAppOnEnd == 1
                : m_Session->m_Preferences->quitAppAfter;
        bool shouldQuit =
                !m_Session->m_UnexpectedTermination &&
                quitHostApp;

        // ⚠️ There are two senders of /cancel: this one, and the UI's PendingQuitTask
        // behind the "Are you sure you want to quit X?" dialog. They are indistinguishable
        // in a log, which is what made "the host closed my game when I only paused" hard to
        // pin down on 22/08/2026. A [quit-diag] probe settled it: this path correctly left
        // the app running every time (quitAppAfter was off), and every /cancel came from
        // the dialog. If the question ever comes back, log which side fired rather than
        // reasoning about it.

        // 7.0.2: read by the launch screen in sessionFinished(), to ask StreamTweak afterwards
        // whether the game really went (Session::endedWithQuit()).
        m_Session->m_EndedWithQuit = shouldQuit;

        // 9.0.0 (#18): the -1 held back in clConnectionTerminated. Ask the host whether a game
        // is still running — twice, a second apart, because the host may still be tearing the
        // app down. No game: it was the game ending, and nothing is shown. A game, or no answer:
        // the connection really broke, and the message is the one it always was.
        if (m_Session->m_PendingUnexpectedDisconnect) {
            m_Session->m_PendingUnexpectedDisconnect = false;
            int currentGame = -1;
            for (int attempt = 0; attempt < 2 && currentGame != 0; attempt++) {
                if (attempt > 0) {
                    QThread::msleep(1000);
                }
                try {
                    NvHTTP http(m_Session->m_Computer);
                    currentGame = NvHTTP::getCurrentGame(http.getServerInfo(NvHTTP::NvLogLevel::NVLL_NONE, true));
                } catch (...) {
                    currentGame = -1;
                }
            }
            if (currentGame == 0) {
                qInfo() << "[end] control stream dropped (-1), but the host runs no game any more: the game ended on the host";
            }
            else {
                qInfo() << "[end] control stream dropped (-1); host current game:" << currentGame;
                emit m_Session->displayLaunchError(Session::tr("Connection terminated") + "\n\n" + Session::tr("Error code: %1").arg(-1));
            }
        }

        // Notify the UI
        if (shouldQuit) {
            emit m_Session->quitStarting();
        }
        else {
            emit m_Session->sessionFinished(m_Session->m_PortTestResults);
        }

        // The video decoder must already be destroyed, since it could
        // try to interact with APIs that can only be called between
        // LiStartConnection() and LiStopConnection().
        SDL_assert(m_Session->m_VideoDecoder == nullptr);

        // Finish cleanup of the connection state
        LiStopConnection();

        // Perform a best-effort app quit
        if (shouldQuit) {
            NvHTTP http(m_Session->m_Computer);

            // Logging is already done inside NvHTTP
            try {
                http.quitApp();
            } catch (const GfeHttpResponseException& e) {
                // 7.0.2: 599 is quitApp() reading the host back after /cancel and finding the
                // game still there — the host accepted the quit and could not carry it out.
                // Seen on 16/10/2026 with an Xbox app game (Gears of War: E-Day): Vibeshine
                // starts those through explorer.exe, cannot terminate the game's own process,
                // and the host page then rightly shows it as still running. Until now that was
                // swallowed here and the user was left to guess; the launch screen reads it in
                // sessionFinished() and says so.
                if (e.getStatusCode() == 599)
                    m_Session->m_HostAppStillRunning = true;
            } catch (const QtNetworkReplyException&) {
            }

            // Session is finished now
            emit m_Session->sessionFinished(m_Session->m_PortTestResults);
        }

        // Exit the entire program if requested
        if (m_Session->m_ShouldExit) {
            QCoreApplication::instance()->quit();
        }
    }

    Session* m_Session;
};

void Session::getWindowDimensions(int& x, int& y,
                                  int& width, int& height)
{
    int displayIndex = 0;

    if (m_Window != nullptr) {
        displayIndex = SDL_GetWindowDisplayIndex(m_Window);
        SDL_assert(displayIndex >= 0);
    }
    // Create our window on the same display that Qt's UI
    // was being displayed on.
    else {
        Q_ASSERT(m_QtWindow != nullptr);
        if (m_QtWindow != nullptr) {
            QScreen* screen = m_QtWindow->screen();
            if (screen != nullptr) {
                QRect displayRect = screen->geometry();

                SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                            "Qt UI screen is at (%d,%d)",
                            displayRect.x(), displayRect.y());
                for (int i = 0; i < SDL_GetNumVideoDisplays(); i++) {
                    SDL_Rect displayBounds;

                    if (SDL_GetDisplayBounds(i, &displayBounds) == 0) {
                        if (displayBounds.x == displayRect.x() &&
                            displayBounds.y == displayRect.y()) {
                            SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                                        "SDL found matching display %d",
                                        i);
                            displayIndex = i;
                            break;
                        }
                    }
                    else {
                        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                                    "SDL_GetDisplayBounds(%d) failed: %s",
                                    i, SDL_GetError());
                    }
                }
            }
            else {
                SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                            "Qt window is not associated with a QScreen!");
            }
        }
    }

    SDL_Rect usableBounds;
    if (SDL_GetDisplayUsableBounds(displayIndex, &usableBounds) == 0) {
        // If the stream resolution fits within the usable display area, use it directly
        if (m_StreamConfig.width <= usableBounds.w &&
            m_StreamConfig.height <= usableBounds.h) {
            width = m_StreamConfig.width;
            height = m_StreamConfig.height;
        } else {
            // Otherwise, use 80% of usable bounds and preserve aspect ratio
            SDL_Rect src, dst;
            src.x = src.y = dst.x = dst.y = 0;
            src.w = m_StreamConfig.width;
            src.h = m_StreamConfig.height;

            dst.w = ((int)(usableBounds.w * 0.80f)) & ~0x1;  // even width
            dst.h = ((int)(usableBounds.h * 0.80f)) & ~0x1;  // even height

            StreamUtils::scaleSourceToDestinationSurface(&src, &dst);

            width = dst.w;
            height = dst.h;
        }
    }
    else {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                     "SDL_GetDisplayUsableBounds() failed: %s",
                     SDL_GetError());

        width = m_StreamConfig.width;
        height = m_StreamConfig.height;
    }

    x = y = SDL_WINDOWPOS_CENTERED_DISPLAY(displayIndex);
}

// ⚠️ The refreshRateIsBetter() policy helper lived here and was removed in 5.2.0 with
// the "Refresh rate switching" setting. Mode selection is upstream Moonlight's again:
// the highest refresh rate the stream's FPS divides into, with no user choice. The
// Match-frame-rate option it used to implement was the way out of the 2:2 cadence,
// and the cadence went in the same release.

void Session::updateOptimalWindowDisplayMode()
{
    SDL_DisplayMode desktopMode, bestMode, mode;
    int displayIndex = SDL_GetWindowDisplayIndex(m_Window);

    // Try the current display mode first. On macOS, this will be the normal
    // scaled desktop resolution setting.
    if (SDL_GetDesktopDisplayMode(displayIndex, &desktopMode) == 0) {
        // If this doesn't fit the selected resolution, use the native
        // resolution of the panel (unscaled).
        if (desktopMode.w < m_ActiveVideoWidth || desktopMode.h < m_ActiveVideoHeight) {
            SDL_Rect safeArea;
            if (!StreamUtils::getNativeDesktopMode(displayIndex, &desktopMode, &safeArea)) {
                return;
            }
        }
    }
    else {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                    "SDL_GetDesktopDisplayMode() failed: %s",
                    SDL_GetError());
        return;
    }

    // On devices with slow GPUs, we will try to match the display mode
    // to the video stream to offload the scaling work to the display.
    //
    // We also try to match the video resolution if we're using KMSDRM,
    // because scaling on the display is generally higher quality than
    // scaling performed by drmModeSetPlane().
    bool matchVideo;
    if (!Utils::getEnvironmentVariableOverride("MATCH_DISPLAY_MODE_TO_VIDEO", &matchVideo)) {
        matchVideo = WMUtils::isGpuSlow() || QString(SDL_GetCurrentVideoDriver()) == "KMSDRM";
    }

    bestMode = desktopMode;
    bestMode.refresh_rate = 0;
    if (!matchVideo) {
        // Start with the native desktop resolution and try to find
        // the highest refresh rate that our stream FPS evenly divides.
        int numDisplayModes = SDL_GetNumDisplayModes(displayIndex);
        for (int i = 0; i < numDisplayModes; i++) {
            if (SDL_GetDisplayMode(displayIndex, i, &mode) == 0) {
                if (mode.w == desktopMode.w && mode.h == desktopMode.h &&
                    mode.refresh_rate % m_StreamConfig.fps == 0) {
                    SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                                "Found display mode with desktop resolution: %dx%dx%d",
                                mode.w, mode.h, mode.refresh_rate);
                    if (mode.refresh_rate > bestMode.refresh_rate) {
                        bestMode = mode;
                    }
                }
            }
        }
    }

    // If we didn't find a mode that matched the current resolution and
    // had a high enough refresh rate, start looking for lower resolution
    // modes that can meet the required refresh rate and minimum video
    // resolution. We will also try to pick a display mode that matches
    // aspect ratio closest to the video stream.
    if (bestMode.refresh_rate == 0) {
        float bestModeAspectRatio = 0;
        float videoAspectRatio = (float)m_ActiveVideoWidth / (float)m_ActiveVideoHeight;
        int numDisplayModes = SDL_GetNumDisplayModes(displayIndex);
        for (int i = 0; i < numDisplayModes; i++) {
            if (SDL_GetDisplayMode(displayIndex, i, &mode) == 0) {
                float modeAspectRatio = (float)mode.w / (float)mode.h;
                if (mode.w >= m_ActiveVideoWidth && mode.h >= m_ActiveVideoHeight &&
                        mode.refresh_rate % m_StreamConfig.fps == 0) {
                    SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                                "Found display mode with video resolution: %dx%dx%d",
                                mode.w, mode.h, mode.refresh_rate);
                    if (mode.refresh_rate >= bestMode.refresh_rate &&
                            (bestModeAspectRatio == 0 || fabs(videoAspectRatio - modeAspectRatio) <= fabs(videoAspectRatio - bestModeAspectRatio))) {
                        bestMode = mode;
                        bestModeAspectRatio = modeAspectRatio;
                    }
                }
            }
        }
    }

    if (bestMode.refresh_rate == 0) {
        // We may find no match if the user has moved a 120 FPS
        // stream onto a 60 Hz monitor (since no refresh rate can
        // divide our FPS setting). We'll stick to the default in
        // this case.
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                    "No matching display mode found; using desktop mode");
        bestMode = desktopMode;
    }

    // Always report the choice, and say plainly whether it will be used. The old
    // version printed nothing outside exclusive fullscreen, which made the two
    // cases — "we picked 120" and "we picked 60 and it went nowhere" — look
    // identical in a log, since the renderer's own refresh-rate line falls back to
    // the desktop mode in exactly the same conditions.
    //
    // NB: the window is created hidden (5.0.0), so this can read "not applied"
    // even in exclusive fullscreen, simply because the mode is applied when the
    // window is shown. That is worth knowing rather than hiding.
    const bool exclusiveFullscreen =
            (SDL_GetWindowFlags(m_Window) & SDL_WINDOW_FULLSCREEN_DESKTOP) == SDL_WINDOW_FULLSCREEN;
    SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                "Chosen best display mode: %dx%dx%d (%s)",
                bestMode.w, bestMode.h, bestMode.refresh_rate,
                exclusiveFullscreen ? "exclusive fullscreen, in effect now"
                                    : "window not in exclusive fullscreen yet — applied when it is, "
                                      "and never in borderless or windowed");

    SDL_SetWindowDisplayMode(m_Window, &bestMode);
}

void Session::toggleFullscreen()
{
    bool fullScreen = !(SDL_GetWindowFlags(m_Window) & m_FullScreenFlag);

#if defined(Q_OS_WIN32) || defined(Q_OS_DARWIN)
    // Destroy the video decoder before toggling full-screen because D3D9 can try
    // to put the window back into full-screen before we've managed to destroy
    // the renderer. This leads to excessive flickering and can cause the window
    // decorations to get messed up as SDL and D3D9 fight over the window style.
    //
    // On Apple Silicon Macs, the AVSampleBufferDisplayLayer may cause WindowServer
    // to deadlock when transitioning out of fullscreen. Destroy the decoder before
    // exiting fullscreen as a workaround. See issue #973.
    SDL_LockMutex(m_DecoderLock);
    // Detached before the delete (6.0.0, §73.19): the destructor tears down D3D11 and
    // can pump window messages, and a Qt timer running inside that pump must not find
    // a decoder half-destroyed behind this pointer.
    {
        IVideoDecoder* oldDecoder = m_VideoDecoder;
        m_VideoDecoder = nullptr;
        delete oldDecoder;
    }
    SDL_UnlockMutex(m_DecoderLock);
#endif

    // Actually enter/leave fullscreen
    SDL_SetWindowFullscreen(m_Window, fullScreen ? m_FullScreenFlag : 0);

#ifdef Q_OS_DARWIN
    // SDL on macOS has a bug that causes the window size to be reset to crazy
    // large dimensions when exiting out of true fullscreen mode. We can work
    // around the issue by manually resetting the position and size here.
    if (!fullScreen && m_FullScreenFlag == SDL_WINDOW_FULLSCREEN) {
        int x, y, width, height;
        getWindowDimensions(x, y, width, height);
        SDL_SetWindowSize(m_Window, width, height);
        SDL_SetWindowPosition(m_Window, x, y);
    }
#endif

    // Input handler might need to start/stop keyboard grab after changing modes
    m_InputHandler->updateKeyboardGrabState();

    // Input handler might need stop/stop mouse grab after changing modes
    m_InputHandler->updatePointerRegionLock();
}

void Session::revealStreamWindow(bool onDemand)
{
    if (onDemand) {
        m_RevealOnDemand = true;
    }

    if (m_UnlockMode) {
        // The user was explicit: during an unlock they must never see the session behind the
        // pad. Guarded here rather than only at the call sites so a path added later cannot
        // uncover a logon screen by accident.
        return;
    }

    // Recorded rather than acted on: this runs from a Qt callback, which on Windows is
    // reached from inside SDL's own message pump. Showing the window from there would call
    // back into SDL while it is dispatching, so the SDL loop is asked to do it instead — and
    // an SDL event is also the one way to say this before the window exists.
    m_RevealRequested.storeRelease(1);

    SDL_Event event = {};
    event.type = SDL_USEREVENT;
    event.user.code = SDL_CODE_REVEAL_STREAM_WINDOW;
    SDL_PushEvent(&event);
}

void Session::revealWindowNow()
{
    // Two ways in — the queued event and the check before the loop — and a session that is
    // torn down before it ever gets here.
    if (m_WindowRevealed || m_Window == nullptr) {
        return;
    }

    // Nothing has arrived to show yet. The request stays recorded and the first decode unit
    // pushes the event again, so the reveal happens on whichever comes last: the host saying
    // the game is on screen, or the picture actually turning up. Deliberately not applied to a
    // reveal the user asked for — B means "show me now", including when there is nothing.
    if (m_FirstFrameSeen.loadAcquire() == 0 && !m_RevealOnDemand) {
        return;
    }

    m_WindowRevealed = true;

    // Whatever brought us here — the gate finishing, or the user pressing B — there is nothing
    // left to decide, so the asking stops. Without this a manual reveal left the gate polling
    // the host for as long as the launch had to run (22 s on 29/07) and the curtain ticking
    // once a second into a window nobody could see. stop() is deliberately silent, so the
    // curtain has to be told separately; both are on this thread, which is also the Qt one.
    if (m_LaunchGate != nullptr) {
        m_LaunchGate->stop();
    }
    m_Curtain.finish();

    /*
     * ⚠️ Only for a window that was actually held back. On the default path the window was
     * created visible and at its final size, so there is nothing here to show and nothing to
     * resize — and showing and raising it anyway meant grabbing focus at the first decoded
     * frame, which upstream never does on that path.
     *
     * On the path that does hold it back, showing it is what applies the full-screen mode
     * recorded at creation time, which resizes the window; the resulting
     * SDL_WINDOWEVENT_SIZE_CHANGED is handled by the renderer as a swapchain resize, not a
     * recreation, so the picture already flowing stays flowing.
     *
     * ⚠️ The rest of this function is NOT conditional, and must not become so: it is also
     * what tells the GUI the stream is up. streamWindowRevealed() is what makes StreamSegue
     * pop and what calls window.hideForStream() — so an early return here would leave the
     * launch screen and the Qt window standing behind the stream on every launch.
     */
    if (m_UnlockMode || waitsForGame()) {
        SDL_ShowWindow(m_Window);
        SDL_RaiseWindow(m_Window);
    }

    // Reported after the fact, not before: whether the window came up full screen is the
    // one thing about this that can silently be wrong, and "the mode was applied on show"
    // is an assumption about SDL rather than something we control.
    int w = 0, h = 0;
    SDL_GetWindowSize(m_Window, &w, &h);
    SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                "Stream window revealed: %dx%d, fullscreen=%d",
                w, h, (SDL_GetWindowFlags(m_Window) & SDL_WINDOW_FULLSCREEN_DESKTOP) ? 1 : 0);

    // Input was left alone while nobody could see the window: capturing the mouse would have
    // hidden the cursor over the curtain, and the keyboard grab refuses a window without
    // focus anyway. Now that it is on screen, both are due — and input starts reaching the
    // host again, with the user's own background-gamepad preference back in force.
    m_InputHandler->setStreamWindowHidden(false);

    if (m_CaptureOnReveal) {
        m_CaptureOnReveal = false;
        m_InputHandler->setCaptureActive(true);
    }
    m_InputHandler->updateKeyboardGrabState();
    m_InputHandler->updatePointerRegionLock();

    // Last, and only now: the curtain in front of it can go. Direct connection on this
    // thread, so it has happened by the time we return.
    emit streamWindowRevealed();
}

void Session::notifyMouseEmulationMode(bool enabled, SDL_GameController* pad)
{
    m_MouseEmulationRefCount += enabled ? 1 : -1;
    SDL_assert(m_MouseEmulationRefCount >= 0);

    // 9.3.0 (Marcello, 22/12/2026): a notice each way. Until 9.2.1 "Mouse control on" stayed in the
    // corner for as long as it was on, and nothing said that it had gone off.
    if (enabled) {
        // 9.0.0 (S52): the name the Stream Settings panel gives it, and its own words. The buttons
        // as the pad in hand draws them, or as the glyph set chosen in Settings.
        const StreamingPreferences::GlyphSet chosen = StreamingPreferences::get()->glyphSet;
        const StreamingPreferences::GlyphSet gs = chosen != StreamingPreferences::GS_AUTO
                                                  ? chosen : StreamSettingsOverlay::glyphsFor(pad);
        const auto button = [gs](char pos) {
            return Overlay::OverlayManager::glyph(StreamSettingsOverlay::padIcon(gs, pos));
        };
        showNotice(QStringLiteral("Mouse control on\n%1  opens the keyboard\nHold  %2  to turn it off")
                       .arg(button('v'), button('m')).toUtf8());
    }
    else if (m_MouseEmulationRefCount == 0 && !m_EventLoopDone) {
        // Not for one pad of two, nor for the stream that is closing.
        showNotice(QByteArrayLiteral("Mouse control off"));
    }
}

/*
 * Mouse control's View button (9.3.0): Windows' TOUCH keyboard — large keys, the one the ROG Ally
 * shows — which no shortcut opens, so StreamTweak 10.6.0 does it. Any other host gets the classic
 * On-Screen Keyboard, whose Win + Ctrl + O travels as keys. Either way the same press closes it.
 *
 * StreamTweak is asked only while it is answering STATS: a host without it would cost the press the
 * bridge's whole timeout.
 */
void Session::toggleHostKeyboard()
{
    if (m_KeyboardAsked)
        return;
    if (m_ClassicKeyboard || m_HostMetricsPoller == nullptr || !m_HostMetricsPoller->hostAnswers()) {
        QuickMenuOverlay::sendKeyboardToggle();
        return;
    }

    if (m_KeyboardBridge == nullptr)
        m_KeyboardBridge = new StreamTweakBridge(this);
    m_KeyboardAsked = true;
    m_KeyboardBridge->toggleTouchKeyboard(m_Computer->activeAddress.address(), [this](const QString& reply) {
        m_KeyboardAsked = false;
        SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION, "Mouse control: touch keyboard: %s",
                    reply.isEmpty() ? "no answer" : qPrintable(reply));
        if (reply == QLatin1String("OK") || m_EventLoopDone)
            return;
        // ERR_KEYBOARD and silence may pass; a host that does not know the verb will not learn it.
        m_ClassicKeyboard = reply == QLatin1String("ERR");
        QuickMenuOverlay::sendKeyboardToggle();
    });
}

void Session::showClipboardNotice(const QString& text)
{
    // The corner is shared: never over another notice or a connection warning.
    if (!m_OverlayManager.isOverlayEnabled(Overlay::OverlayStatusUpdate))
        showNotice(text.toUtf8());
}

// Never behind a PIN unlock, and only where the StreamTweak integration is on.
bool Session::canShareMicrophone() const
{
    return !m_UnlockMode && m_StreamTweakEnabled && m_HostMetricsPoller != nullptr && !m_EventLoopDone;
}

// The clipboard's conditions, its thread and its guard (9.5.0, issue #68).
void Session::startMicrophone()
{
    if (m_MicShare != nullptr || !canShareMicrophone())
        return;
    SDL_GameController* pad = m_InputHandler ? m_InputHandler->firstGamepad() : nullptr;
    m_MicGlyphs = pad ? StreamSettingsOverlay::glyphsFor(pad) : -1;

    m_MicShare = new MicShare(m_Computer->activeAddress.address(), m_Computer->name, m_Preferences->microphone, m_MicMuted, this);
    connect(m_HostMetricsPoller, &HostMetricsPoller::hostMicSession, m_MicShare, &MicShare::onHostSession);
    connect(m_HostMetricsPoller, &HostMetricsPoller::hostRefused, m_MicShare, &MicShare::onHostRefused);
    connect(m_MicShare, &MicShare::changed, this, &Session::microphoneChanged);
    connect(m_MicShare, &MicShare::live, this, [this]() { noteMicrophone(false); });
    connect(m_MicShare, &MicShare::muted, this, [this]() { noteMicrophone(true); });
    connect(m_MicShare, &MicShare::problem, this, [this](const QString& text) { showNotice(text.toUtf8()); });
    m_MicShare->start();
}

bool Session::toggleMicrophone(SDL_GameController* pad)
{
    if (!m_MicShare)
        return false;
    m_MicGlyphs = pad ? StreamSettingsOverlay::glyphsFor(pad) : -1;
    m_MicShare->toggleMuted();
    return true;
}

void Session::changeMicrophone()
{
    if (m_MicShare) {
        m_MicShare->toggleMuted();
        return;
    }
    m_MicThisStream = true;
    startMicrophone();
}

Session::MicrophoneTile Session::microphoneTile() const
{
    if (!canShareMicrophone())
        return { QStringLiteral("Off"), QStringLiteral("Needs StreamTweak"), true };
    if (!m_MicShare)
        return { QStringLiteral("Off"), QStringLiteral("For this stream"), false };

    const QString wanted = m_MicShare->isMuted() ? QStringLiteral("Muted") : QStringLiteral("On");
    const QString reason = m_MicShare->reason();
    switch (m_MicShare->status()) {
    case MicShare::Starting: return { wanted, QStringLiteral("Connecting…"), false };
    case MicShare::Failed:   return { QStringLiteral("Off"), reason, m_MicShare->needsHost() };
    default:                 return { wanted, reason.isEmpty() ? QStringLiteral("At once") : reason, false };
    }
}

// Before the notice that goes with it, which stands above the icon.
void Session::microphoneChanged()
{
    if (m_MicShare)
        m_MicMuted = m_MicShare->isMuted();
    m_OverlayManager.setMicMuted(m_MicShare != nullptr && m_MicShare->status() == MicShare::Muted);
    if (m_InputHandler)
        m_InputHandler->refreshStreamSettings();
}

// What mutes and unmutes the microphone, on what is in the user's hands. Empty when it is off.
static QString microphoneShortcut(int glyphs)
{
    if (glyphs < 0)
        return ShortcutManager::keyboardText(ShortcutManager::KB_MIC);

    const StreamingPreferences::GlyphSet chosen = StreamingPreferences::get()->glyphSet;
    const auto set = chosen != StreamingPreferences::GS_AUTO ? chosen : static_cast<StreamingPreferences::GlyphSet>(glyphs);
    QStringList buttons;
    for (int flag : ShortcutManager::gamepadButtons(ShortcutManager::PAD_MIC))
        buttons << Overlay::OverlayManager::glyph(StreamSettingsOverlay::buttonIcon(set, flag));
    return buttons.join(QLatin1Char(' '));
}

void Session::noteMicrophone(bool muted)
{
    // With the Stream Settings panel open its tile says it, and the panel may cover this corner.
    if (m_OverlayManager.isOverlayEnabled(Overlay::OverlayStreamSettings))
        return;
    const QString keys = microphoneShortcut(m_MicGlyphs);
    QString text = muted ? QStringLiteral("Microphone muted") : QStringLiteral("Microphone on");
    if (!keys.isEmpty())
        text += QStringLiteral("\n%1  to %2").arg(keys, muted ? QStringLiteral("unmute") : QStringLiteral("mute"));
    showNotice(text.toUtf8());
}

void Session::showNotice(const QByteArray& text)
{
    const int id = ++m_LastNotice;
    m_NoticeShown = id;
    m_OverlayManager.updateOverlayText(Overlay::OverlayStatusUpdate, text.constData());
    m_OverlayManager.setOverlayState(Overlay::OverlayStatusUpdate, true);
    // 4 s, the app's notice (G8 D7; 3 s until 9.0.0).
    QTimer::singleShot(4000, this, [this, id]() { fadeNotice(id, 1); });
}

// The notice leaves in a quarter of a second, or at once with Reduce animations.
void Session::fadeNotice(int id, int step)
{
    constexpr int Steps = 10, StepMs = 25;

    // Only while this very notice is in the corner: a later one has its own time, and a warning
    // that arrived meanwhile stays.
    if (m_NoticeShown != id || m_EventLoopDone)
        return;

    const Theme* theme = Theme::get();
    if (step < Steps && (theme == nullptr || !theme->reduceAnimations())) {
        m_OverlayManager.setNoticeOpacity(1.0 - double(step) / Steps);
        // The warning comes from another thread: written between the two lines above, whole again.
        if (m_NoticeShown != id)
            m_OverlayManager.setNoticeOpacity(1.0);
        QTimer::singleShot(StepMs, this, [this, id, step]() { fadeNotice(id, step + 1); });
        return;
    }

    int shown = id;
    if (!m_NoticeShown.compare_exchange_strong(shown, 0))
        return;
    // A slow connection that this notice covered is still slow.
    if (m_ConnectionPoor)
        showConnectionWarning();
    else
        m_OverlayManager.setOverlayState(Overlay::OverlayStatusUpdate, false);
}

class AsyncConnectionStartThread : public QThread
{
public:
    AsyncConnectionStartThread(Session* session) :
        QThread(nullptr),
        m_Session(session)
    {
        setObjectName("Async Conn Start");
    }

    void run() override
    {
        m_Session->m_AsyncConnectionSuccess = m_Session->startConnectionAsync();
    }

    Session* m_Session;
};

// Called in a non-main thread
bool Session::startConnectionAsync()
{
    // A Vibeshine / Vibepollo 2.0 host control runs beside the game rather than replacing it,
    // and it is always reached through /launch: the server routes Resume, Remote Monitor and
    // Terminate itself, and a /resume for one of them would be asking to rejoin the game.
    const bool hostControl = hostControlKind(m_App.id, m_App.uuid, m_App.name) != HostControl::None;

    // The UI should have ensured the old game was already quit
    // if we decide to stream a different game.
    Q_ASSERT(m_Computer->currentGameId == 0 ||
             m_Computer->currentGameId == m_App.id ||
             hostControl);

    bool enableGameOptimizations;
    if (m_Computer->isNvidiaServerSoftware) {
        // GFE will set all settings to 720p60 if it doesn't recognize
        // the chosen resolution. Avoid that by disabling SOPS when it
        // is not streaming a supported resolution.
        enableGameOptimizations = false;
        for (const NvDisplayMode &mode : std::as_const(m_Computer->displayModes)) {
            if (mode.width == m_StreamConfig.width &&
                    mode.height == m_StreamConfig.height) {
                SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                            "Found host supported resolution: %dx%d",
                            mode.width, mode.height);
                enableGameOptimizations = m_Preferences->gameOptimizations;
                break;
            }
        }
    }
    else {
        // Always send SOPS to Sunshine because we may repurpose the
        // option to control whether the display mode is adjusted
        enableGameOptimizations = m_Preferences->gameOptimizations;
    }

    QString rtspSessionUrl;

    // The curtain's Connect segment ends here and Launch begins (7.0.0). Queued: this runs on
    // AsyncConnectionStartThread, and the curtain is a main-thread object QML is bound to.
    const bool resuming = m_Computer->currentGameId != 0 && !hostControl;
    QMetaObject::invokeMethod(&m_Curtain, [this, resuming]() {
        m_Curtain.onLaunchRequested(resuming);
    }, Qt::QueuedConnection);

    try {
        NvHTTP http(m_Computer);
        http.startApp(resuming ? "resume" : "launch",
                      m_Computer->isNvidiaServerSoftware,
                      m_App.id, &m_StreamConfig,
                      enableGameOptimizations,
                      m_Preferences->playAudioOnHost,
                      m_InputHandler->getAttachedGamepadMask(),
                      !m_Preferences->multiController,
                      m_PresentationSettings.enableVrr,
                      rtspSessionUrl,
                      m_HostVirtualDisplay);
    } catch (const GfeHttpResponseException& e) {
        // ⚠️ 410 is not an error. Apollo's convention, kept by Vibeshine and Vibepollo 2.0: a
        // host control that finishes without a stream (Terminate, Disconnect Monitor/Input)
        // answers 410 with a success message, and an action the server wants confirmed
        // (Terminate from a secondary client, replacing a running app) answers 410 asking to
        // launch the same entry again within 60 s. Only that wording tells the two apart —
        // the status code is the same — so it is matched on the one phrase both prompts share.
        if (e.getStatusCode() == 410) {
            const QString message = QString::fromUtf8(e.getStatusMessage());
            emit launchNotice(message, message.contains(QLatin1String("again within"), Qt::CaseInsensitive));
            return false;
        }
        emit displayLaunchError(tr("Host returned error: %1").arg(e.toQString()));
        return false;
    } catch (const QtNetworkReplyException& e) {
        emit displayLaunchError(e.toQString());
        return false;
    }

    QByteArray hostnameStr = m_Computer->activeAddress.address().toUtf8();
    QByteArray siAppVersion = m_Computer->appVersion.toUtf8();

    SERVER_INFORMATION hostInfo;
    hostInfo.address = hostnameStr.data();
    hostInfo.serverInfoAppVersion = siAppVersion.data();
    hostInfo.serverCodecModeSupport = m_Computer->serverCodecModeSupport;

    // Older GFE versions didn't have this field
    QByteArray siGfeVersion;
    if (!m_Computer->gfeVersion.isEmpty()) {
        siGfeVersion = m_Computer->gfeVersion.toUtf8();
    }
    if (!siGfeVersion.isEmpty()) {
        hostInfo.serverInfoGfeVersion = siGfeVersion.data();
    }

    // Older GFE and Sunshine versions didn't have this field
    QByteArray rtspSessionUrlStr;
    if (!rtspSessionUrl.isEmpty()) {
        rtspSessionUrlStr = rtspSessionUrl.toUtf8();
        hostInfo.rtspSessionUrl = rtspSessionUrlStr.data();
    }

    if (m_Preferences->packetSize != 0) {
        // Override default packet size and remote streaming detection
        // NB: Using STREAM_CFG_AUTO will cap our packet size at 1024 for remote hosts.
        m_StreamConfig.streamingRemotely = STREAM_CFG_LOCAL;
        m_StreamConfig.packetSize = m_Preferences->packetSize;
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                    "Using custom packet size: %d bytes",
                    m_Preferences->packetSize);
    }
    else {
        // Use 1392 byte video packets by default
        m_StreamConfig.packetSize = 1392;

        // getActiveAddressReachability() does network I/O, so we only attempt to check
        // reachability if we've already contacted the PC successfully.
        switch (m_Computer->getActiveAddressReachability()) {
        case NvComputer::RI_LAN:
            // This address is on-link, so treat it as a local address
            // even if it's not in RFC 1918 space or it's an IPv6 address.
            m_StreamConfig.streamingRemotely = STREAM_CFG_LOCAL;
            break;
        case NvComputer::RI_VPN:
            // It looks like our route to this PC is over a VPN, so cap at 1024 bytes.
            // Treat it as remote even if the target address is in RFC 1918 address space.
            m_StreamConfig.streamingRemotely = STREAM_CFG_REMOTE;
            m_StreamConfig.packetSize = 1024;
            break;
        default:
            // If we don't have reachability info, let moonlight-common-c decide.
            m_StreamConfig.streamingRemotely = STREAM_CFG_AUTO;
            break;
        }
    }

    // PyroWave pacing hints (7.0.0, with Nonary's protocol 9ab99497 + 9348def9). The SDP carries
    // them only on a PyroWave stream. The link is this device's wired link on the route to the
    // host; the pace is the PyroWave Test's for this host, and only while that link is the one
    // it was measured on and the host is on the LAN — over Tailscale or a VPN there is no
    // measured path. Zero means "unknown": the host keeps its own default.
    {
        const int clientLinkMbps = NetworkBuffers::routedWiredLinkMbps(QHostAddress(m_Computer->activeAddress.address()));
        const bool lan = m_Computer->getActiveAddressReachability() == NvComputer::RI_LAN;
        m_StreamConfig.pyrowaveLinkMbps = (std::max)(0, clientLinkMbps);
        m_StreamConfig.pyrowavePaceMbps = lan ? PyroWaveTest::paceMbpsFor(m_Computer->uuid, clientLinkMbps) : 0;
        SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION, "PyroWave pacing hints: link %d Mbps, tested pace %d Mbps",
                    m_StreamConfig.pyrowaveLinkMbps, m_StreamConfig.pyrowavePaceMbps);
    }

    // If the user has chosen YUV444 without adjusting the bitrate but the host doesn't
    // support YUV444 streaming, use the default non-444 bitrate for the stream instead.
    // This should provide equivalent image quality for YUV420 as the stream would have
    // had if the host supported YUV444 (though obviously with 4:2:0 subsampling).
    // If the user has adjusted the bitrate from default, we'll assume they really wanted
    // that value and not second guess them.
    if (m_Preferences->enableYUV444 &&
        !(m_StreamConfig.supportedVideoFormats & VIDEO_FORMAT_MASK_YUV444) &&
        m_StreamConfig.bitrate == StreamingPreferences::getDefaultBitrate(m_StreamConfig.width,
                                                                          m_StreamConfig.height,
                                                                          m_StreamConfig.fps,
                                                                          true)) {
        m_StreamConfig.bitrate = StreamingPreferences::getDefaultBitrate(m_StreamConfig.width,
                                                                         m_StreamConfig.height,
                                                                         m_StreamConfig.fps,
                                                                         false);
    }

    // Likewise, a PyroWave default bitrate is far too high for the H.264
    // fallback used when the host or this PC can't do PyroWave.
    if (m_Preferences->videoCodecConfig == StreamingPreferences::VCC_FORCE_PYROWAVE &&
        !(m_StreamConfig.supportedVideoFormats & VIDEO_FORMAT_MASK_PYROWAVE) &&
        m_StreamConfig.bitrate == StreamingPreferences::getDefaultPyroWaveBitrate(m_StreamConfig.width,
                                                                                  m_StreamConfig.height,
                                                                                  m_StreamConfig.fps,
                                                                                  m_Preferences->enableYUV444,
                                                                                  m_Preferences->enableHdr)) {
        m_StreamConfig.bitrate = StreamingPreferences::getDefaultBitrate(m_StreamConfig.width,
                                                                         m_StreamConfig.height,
                                                                         m_StreamConfig.fps,
                                                                         false);
    }

    // PyroWave partial frames: let the receive thread release a frame that
    // lost optional detail by its VRR slot instead of after a fixed silence.
    // Nothing is published unless the VRR pacer runs timestamp playout.
    VrrReceiveDeadline::clear();
    LiSetVideoReassemblyDeadlineCallback([](uint32_t rtpTimestamp) {
        return VrrReceiveDeadline::deadlineUs(rtpTimestamp, LiGetMicroseconds());
    });

    int err = LiStartConnection(&hostInfo, &m_StreamConfig, &k_ConnCallbacks,
                                &m_VideoCallbacks, &m_AudioCallbacks,
                                NULL, 0, NULL, 0);
    if (err != 0) {
        // We already displayed an error dialog in the stage failure
        // listener.
        return false;
    }

    emit connectionStarted();

    // Without the wait for the game this is the end of the launch, and the curtain's two
    // segments are both done; with it the host's watcher has the rest. Same thread rule as above.
    {
        const bool waits = waitsForGame();
        QMetaObject::invokeMethod(&m_Curtain, [this, waits]() {
            m_Curtain.onStreamStarted(waits);
        }, Qt::QueuedConnection);
    }

    // Start asking the host how the launch is going. This is the earliest useful moment:
    // LiStartConnection has returned, so the server has already run the app's command and
    // its log line — the one the host watches for — is a beat behind us at most.
    //
    // Same thread rule as the sampler below: we are on AsyncConnectionStartThread here, and
    // the gate owns a QTimer that must live on the main thread.
    //
    // Not in unlock mode: the gate exists to reveal the window once the game is on screen,
    // and revealing is the one thing that must never happen here. It would also answer
    // "not_applicable" for the Desktop app we launch, which finishes the gate immediately.
    //
    // And only when the user asked to wait. Off by default: StreamLight then behaves as it
    // always did, and the window appears on the first frame. Left on for a title that opens its
    // own launcher the gate would run to its ninety-second cap with the launcher sitting on
    // screen unseen, which is why the wait is overridable per game as well.
    //
    // And only when this host's integration is on: GAMESTATE is a StreamTweak verb, so with
    // it off the gate would count five empty replies and reveal anyway. Skipping it outright
    // means the window appears on the first frame, which is what the user gets on any host
    // without StreamTweak. Both this and the reveal below go through waitsForGame() so they
    // cannot disagree — see the note on it.
    if (!m_UnlockMode && waitsForGame()) {
        QString hostAddr = m_Computer->activeAddress.address();
        QMetaObject::invokeMethod(this, [this, hostAddr]() {
            if (m_LaunchGate == nullptr) {
                m_LaunchGate = new LaunchGate(this);
                connect(m_LaunchGate, &LaunchGate::phaseChanged, this,
                        [this](LaunchPhase p, QString fg, qint64 ms) {
                            if (p == LaunchPhase::Ready)
                                m_GateReadyMs = ms;
                            m_Curtain.onLaunchPhase(static_cast<int>(p), fg, ms);
                            emit launchPhaseChanged(static_cast<int>(p), fg, ms);
                        });
                connect(m_LaunchGate, &LaunchGate::finished, this,
                        [this](LaunchPhase p) {
                            // 7.0.2: a launch that reached the game teaches the launch screen
                            // how long this one takes. Only Ready counts — a timeout, a game
                            // that needs attention or a host that never answered says nothing
                            // about how long the game normally takes.
                            if (p == LaunchPhase::Ready && m_GateReadyMs > 0)
                                PlaytimeManager::get()->recordLaunchTime(m_Computer->uuid, m_App.name, m_GateReadyMs);
                            m_Curtain.finish();
                            // The window has been waiting behind the curtain for this. It
                            // goes up first and the curtain comes down after it, in that
                            // order, so the desktop is never uncovered in between.
                            revealStreamWindow();
                            emit launchGateFinished(static_cast<int>(p));
                        });
            }
            m_LaunchGate->start(hostAddr);
        }, Qt::QueuedConnection);
    }

    // The host-metrics poller starts here, and only now — see the note where it is created.
    // Queued for the thread rule above, and after connectionStarted, which is queued to the
    // same thread first: GUI navigation has stepped aside by the time the first STATS goes out.
    // A stream already over when this runs gets no poller at all (exec() has stopped it).
    if (m_HostMetricsPoller) {
        QMetaObject::invokeMethod(this, [this]() {
            if (!m_EventLoopDone)
                m_HostMetricsPoller->start();
        }, Qt::QueuedConnection);
    }

    // Queue start() on the main Qt thread (where the sampler and its QTimers
    // were created). Direct call here would be on AsyncConnectionStartThread,
    // violating QTimer thread affinity and causing timers to never fire.
    //
    // Skipped in unlock mode: there is nothing here worth recording, and leaving the sampler
    // silent means the host has no telemetry to suppress on its side either — including the
    // client-heartbeat watchdog, which only arms once SESSIONDATA has been seen.
    // Also skipped when this host's integration is off. ⚠️ What that costs is narrower than it
    // looks, and the narrower version is the one to state: the host still records the session
    // itself — the row, its duration and the games come from its own reading of the streaming
    // server's log, not from here. What it loses is everything measured on this side: the
    // quality grade, the client charts, and the host-metric series too, since those are
    // sampled once per batch as this feed arrives.
    if (m_TelemetrySampler && !m_UnlockMode && m_StreamTweakEnabled) {
        QString hostAddr = m_Computer->activeAddress.address();
        int fps = m_StreamConfig.fps;
        int bitrateKbps = m_StreamConfig.bitrate;
        QMetaObject::invokeMethod(m_TelemetrySampler, [this, hostAddr, fps, bitrateKbps]() {
            // The clipboard's guard, below, which this one lacked (6.3.1): a stream over before
            // this ran has already had flushAndStop(), and a timer started now would sample
            // whatever session is current — the next one — and file it under this host.
            if (m_EventLoopDone)
                return;
            m_TelemetrySampler->start(hostAddr, fps, bitrateKbps);
        }, Qt::QueuedConnection);
    }

    // The shared clipboard (6.3.0, §79): off unless turned on in Settings → StreamTweak, and
    // never for the PIN unlock, which is plumbing rather than a session. Created on the main
    // thread for the same reason as the sampler above — it owns a QTimer and a window. It
    // rides on the metrics poller, whose STATS carry the host's clipboard sequence number.
    if (!m_UnlockMode && m_StreamTweakEnabled && m_HostMetricsPoller && m_Preferences->clipboardSync) {
        QString hostAddr = m_Computer->activeAddress.address();
        QMetaObject::invokeMethod(this, [this, hostAddr]() {
            // A stream quit before this ran must not open a clipboard session after finish().
            if (m_EventLoopDone)
                return;
            m_ClipboardSync = new ClipboardSync(hostAddr, this);
            connect(m_HostMetricsPoller, &HostMetricsPoller::hostClipboardSeq,
                    m_ClipboardSync, &ClipboardSync::onHostClipboardSeq);
            connect(m_ClipboardSync, &ClipboardSync::notice, this, &Session::showClipboardNotice);
            m_ClipboardSync->start();
        }, Qt::QueuedConnection);
    }

    // This device's microphone on the host (9.5.0, issue #68). Off unless turned on.
    if (m_Preferences->shareMicrophone || m_MicThisStream)
        QMetaObject::invokeMethod(this, &Session::startMicrophone, Qt::QueuedConnection);

    // The play-time clock starts here too — same moment, deliberately different conditions.
    //
    // ⚠️ NOT gated on m_StreamTweakEnabled, unlike everything above: the hours are the
    // client's own record and belong to a plain Sunshine host as much as to a StreamTweak
    // one. It is gated on unlock mode, which is a session in every mechanical sense but was
    // never you playing anything, and on the app being a game at all.
    if (!m_UnlockMode && PlaytimeManager::isTracked(m_App.name)) {
        m_PlaytimeTracking = true;
        m_PlaytimeFlushedSecs = 0;
        m_PlaytimeTimer.start();
        // Queued for the same reason as the sampler's start(): the timer belongs to the Qt
        // main thread and we are not on it.
        QMetaObject::invokeMethod(m_PlaytimeFlushTimer, [this]() {
            m_PlaytimeFlushTimer->start();
        }, Qt::QueuedConnection);
    }

    return true;
}

void Session::flushWindowEvents()
{
    // Pump events to ensure all pending OS events are posted
    SDL_PumpEvents();

    // Insert a barrier to discard any additional window events.
    // We don't use SDL_FlushEvent() here because it could cause
    // important events to be lost.
    m_FlushingWindowEventsRef++;

    // This event will cause us to set m_FlushingWindowEvents back to false.
    SDL_Event flushEvent = {};
    flushEvent.type = SDL_USEREVENT;
    flushEvent.user.code = SDL_CODE_FLUSH_WINDOW_EVENT_BARRIER;
    SDL_PushEvent(&flushEvent);
}

void Session::setShouldExit(bool quitHostApp)
{
    // If the caller has explicitly asked us to quit the host app,
    // override whatever the preferences say and do it. If the
    // caller doesn't override to force quit, let the preferences
    // dictate what we do.
    if (quitHostApp) {
        m_Preferences->quitAppAfter = true;
    }

    m_ShouldExit = true;
}

void Session::requestEnd(bool quitHostApp)
{
    m_HostAppOnEnd = quitHostApp ? 1 : 0;

    // The same SDL_QUIT the shortcuts always pushed: the loop's orderly stop is unchanged,
    // only what happens to the host app afterwards is now decided here.
    SDL_Event event;
    event.type = SDL_QUIT;
    event.quit.timestamp = SDL_GetTicks();
    SDL_PushEvent(&event);
}

void Session::start()
{
    // Wait for any old session to finish cleanup
    s_ActiveSessionSemaphore.acquire();

    // We're now active
    s_ActiveSession = this;

    // Initialize the gamepad code with our preferences
    // NB: m_InputHandler must be initialize before starting the connection.
    m_InputHandler = new SdlInputHandler(*m_Preferences, m_StreamConfig.width, m_StreamConfig.height);

    // Kick off the async connection thread then return to the caller to pump the event loop
    auto thread = new AsyncConnectionStartThread(this);
    QObject::connect(thread, &QThread::finished, this, &Session::exec);
    QObject::connect(thread, &QThread::finished, thread, &QThread::deleteLater);
    thread->start();
}

Session* Session::createRetrySession()
{
    // Same host + app. The host already has an active game session from the
    // failed attempt, so this connects as a "resume" (currentGameId != 0).
    // Clone this session's (already per-game-resolved) preferences so the retry
    // keeps the same effective settings without sharing/owning our copy.
    StreamingPreferences* prefs = m_Preferences->clone();
    Session* session = new Session(m_Computer, m_App, prefs);
    prefs->setParent(session);
    // ⚠️ 11/12/2026 (SER9, Light, after a WOL): the PIN unlock's session too. The segue carried
    // unlockMode to the retry (9.0.0) but the Session did not, so after a 10055 the retry was an
    // ordinary stream: its window revealed over the pad, showing the host's logon screen, and the
    // pad's keys sent to the host. setUnlockMode() is the only state QML sets on a Session.
    session->m_UnlockMode = m_UnlockMode;
    session->m_MicMuted = m_MicMuted;
    session->m_MicThisStream = m_MicThisStream;
    return session;
}

void Session::requestReconfigure(int width, int height, int fps,
                                 int bitrateKbps, bool enableHdr, int framePacingMode)
{
    // Stash the new parameters and tear down the current connection. The QML
    // segue layer resumes with these via createReconfiguredSession() (one
    // reconnect "blip" applies the whole batch).
    m_RcWidth = width;
    m_RcHeight = height;
    m_RcFps = fps;
    m_RcBitrateKbps = bitrateKbps;
    m_RcEnableHdr = enableHdr;
    m_RcFramePacing = framePacingMode;
    m_HasPendingReconfigure = true;

    interrupt();
}

void Session::beginLinkMatch()
{
    if (m_UnlockMode) {
        // There is nothing to match yet: nobody has logged in on the host, and renegotiating
        // its adapter here would black out the link for a session that lasts as long as
        // typing a PIN. The speed is matched afterwards, from the home screen.
        //
        // Reported as "finished, nothing changed" rather than skipped silently, because this
        // signal is what releases the launch — the same answer a host that cannot switch
        // would give, through the same path.
        emit linkMatchFinished(false, QString());
        return;
    }

    // The curtain opens here, before anything else: this is the first moment the user has
    // committed to a launch, and from now until the game is on screen there is always
    // something to say.
    m_Curtain.begin(m_App.name, hostName());

    // ⚠️ After the curtain, not before: the launch screen takes the game's name from it, so
    // returning above this line would leave a nameless launch screen on every host whose
    // integration is off — which is most of them by default.
    if (!m_StreamTweakEnabled) {
        // Nothing to ask this host. Reported through the same "finished, nothing changed"
        // path as the unlock case, because that signal is what releases the launch.
        emit linkMatchFinished(false, QString());
        return;
    }

    // 5.9.0: nothing worth renegotiating the host's adapter for. Remote Input carries input
    // only, and Terminate / Disconnect finish with a message instead of a stream — dropping the
    // link for either would black out whatever else is streaming from that host.
    switch (hostControlKind(m_App.id, m_App.uuid, m_App.name)) {
    case HostControl::RemoteInput:
    case HostControl::Terminate:
    case HostControl::DisconnectMonitor:
    case HostControl::DisconnectInput:
        emit linkMatchFinished(false, QString());
        return;
    default:
        break;
    }

    // One matcher per session; a resume builds a new Session and therefore a new matcher.
    if (m_LinkMatcher == nullptr) {
        m_LinkMatcher = new LinkMatcher(this);
        connect(m_LinkMatcher, &LinkMatcher::stage, this, &Session::linkMatchStage);
        connect(m_LinkMatcher, &LinkMatcher::finished, this, &Session::linkMatchFinished);
        connect(m_LinkMatcher, &LinkMatcher::stage, &m_Curtain, &LaunchCurtain::onLinkStage);
        connect(m_LinkMatcher, &LinkMatcher::finished, &m_Curtain, &LaunchCurtain::onLinkFinished);
    }
    // m_Preferences, not the global singleton: it is the cascaded copy built by
    // AppSettingsManager::buildPrefs, so a host profile can override the setting.
    m_LinkMatcher->start(m_Computer, m_Preferences);
}

// ── Remote PIN unlock ────────────────────────────────────────────────────────────────

void Session::unlockClick()
{
    LiSendMouseButtonEvent(BUTTON_ACTION_PRESS, BUTTON_LEFT);
    LiSendMouseButtonEvent(BUTTON_ACTION_RELEASE, BUTTON_LEFT);
}

void Session::unlockWarmUp()
{
    // VK_SHIFT with the 0x8000 virtual-key mark, as in unlockSubmitPin().
    const short vk = static_cast<short>(0x8000 | 0x10);
    LiSendKeyboardEvent(vk, KEY_ACTION_DOWN, 0);
    LiSendKeyboardEvent(vk, KEY_ACTION_UP, 0);
    SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION, "[unlock] Shift sent to settle the host's keyboard");
}

void Session::unlockDigit(int digit)
{
    if (digit < 0 || digit > 9) return;
    if (m_UnlockPinLen >= MaxUnlockPinDigits) return;
    m_UnlockPin[m_UnlockPinLen++] = static_cast<char>('0' + digit);
}

void Session::unlockBackspace()
{
    if (m_UnlockPinLen <= 0) return;
    m_UnlockPin[--m_UnlockPinLen] = 0;
}

void Session::unlockClearPin()
{
    wipeUnlockPin();
}

void Session::unlockSubmitPin()
{
    // Sent as one burst: Windows Hello submits by itself the moment the PIN reaches its
    // configured length, so a digit that arrives late is a digit that arrives after the
    // attempt has already been judged.
    for (int i = 0; i < m_UnlockPinLen; i++) {
        // 0x8000 marks a Windows virtual-key code, the same convention keyboard.cpp uses.
        // VK_0..VK_9 are 0x30..0x39, which is the digit's ASCII value.
        short vk = static_cast<short>(0x8000 | static_cast<unsigned char>(m_UnlockPin[i]));
        LiSendKeyboardEvent(vk, KEY_ACTION_DOWN, 0);
        LiSendKeyboardEvent(vk, KEY_ACTION_UP, 0);
    }
    // When, and how long — never the digits.
    SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION, "[unlock] PIN sent (%d digits)", m_UnlockPinLen);

    wipeUnlockPin();
}

void Session::wipeUnlockPin()
{
    // volatile so the compiler cannot decide that overwriting a buffer nobody reads again
    // is dead code — which is exactly what it would conclude here.
    volatile char* p = m_UnlockPin;
    for (int i = 0; i < MaxUnlockPinDigits; i++) {
        p[i] = 0;
    }
    m_UnlockPinLen = 0;
}

Session* Session::createReconfiguredSession()
{
    // Clone the current (per-game-resolved) preferences and overlay the new
    // values, then build a fresh resume session — the host still has the active
    // game session, so it reconnects as a resume.
    StreamingPreferences* prefs = m_Preferences->clone();
    prefs->width = m_RcWidth;
    prefs->height = m_RcHeight;
    prefs->fps = m_RcFps;
    prefs->bitrateKbps = m_RcBitrateKbps;
    prefs->enableHdr = m_RcEnableHdr;
    prefs->framePacingMode = static_cast<StreamingPreferences::FramePacingMode>(m_RcFramePacing);

    Session* session = new Session(m_Computer, m_App, prefs);
    prefs->setParent(session);
    // ⚠️ A muted microphone must not come back open because the resolution changed (9.5.0).
    session->m_MicMuted = m_MicMuted;
    session->m_MicThisStream = m_MicThisStream;
    return session;
}

void Session::interrupt()
{
    // Stop any connection in progress
    LiInterruptConnection();

    // Inject a quit event to our SDL event loop
    SDL_Event event;
    event.type = SDL_QUIT;
    event.quit.timestamp = SDL_GetTicks();
    SDL_PushEvent(&event);
}

void Session::cancelLaunch()
{
    if (m_LaunchCancelled) {
        return;
    }
    m_LaunchCancelled = true;

    SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                "Launch cancelled by the user");

    interrupt();
}

void Session::requestGracefulStop()
{
    // Inject only SDL_QUIT — no LiInterruptConnection() here. This lets the SDL
    // event loop drive an orderly LiStopConnection() with a protocol-level BYE
    // to the host, identical to the local stop hotkey path. See the connect() in
    // the Session ctor for the rationale.
    SDL_Event event;
    event.type = SDL_QUIT;
    event.quit.timestamp = SDL_GetTicks();
    SDL_PushEvent(&event);
}

void Session::exec()
{
    // If the connection failed, clean up and abort the connection.
    if (!m_AsyncConnectionSuccess) {
        if (m_HostMetricsPoller)
            m_HostMetricsPoller->stop();   // see the note where it is created
        delete m_InputHandler;
        m_InputHandler = nullptr;
        SDL_QuitSubSystem(SDL_INIT_VIDEO);
        QThreadPool::globalInstance()->start(new DeferredSessionCleanupTask(this));
        return;
    }

    // 7.0.3: the interface sounds let the audio device go for the stream and take it back on
    // every way out of this function. Not for an unlock: its PIN pad is the interface, and
    // keeps its sounds.
    struct UiSoundHold {
        bool on;
        explicit UiSoundHold(bool hold) : on(hold) { if (on) UiSound::get()->setStreaming(true); }
        ~UiSoundHold() { if (on) UiSound::get()->setStreaming(false); }
    } uiSoundHold(!m_UnlockMode);

    // Pump the Qt event loop one last time before we create our SDL window
    // This is sometimes necessary for the QML code to process any signals
    // we've emitted from the async connection thread.
    QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
    QCoreApplication::sendPostedEvents();

    int x, y, width, height;
    getWindowDimensions(x, y, width, height);

#ifdef STEAM_LINK
    // We need a little delay before creating the window or we will trigger some kind
    // of graphics driver bug on Steam Link that causes a jagged overlay to appear in
    // the top right corner randomly.
    SDL_Delay(500);
#endif

    // Request at least 8 bits per color for GL
    SDL_GL_SetAttribute(SDL_GL_RED_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_GREEN_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_BLUE_SIZE, 8);

    // Disable depth and stencil buffers
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 0);
    SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 0);

    // We always want a resizable window with High DPI enabled.
    //
    // It is born hidden ONLY when something is actually going to hold it back: until the host
    // says the game is on screen there is nothing here worth showing — the stream carries a
    // desktop still reconfiguring itself — and the launch curtain in QML is already saying
    // what is happening. Staying hidden means that curtain is the only one, so there is no
    // second rendition of the same screen to keep in step with it across resolutions, DPI
    // settings and scaling factors.
    //
    // ⚠️ THE CONDITION IS THE POINT, AND IT USED TO BE MISSING. This flag was set on every
    // launch from 5.0.0 to 5.5.0, including the default path where nothing holds the window
    // back — the wait is opt-in and off by default. So everyone paid for a feature almost
    // nobody had switched on, and what they paid is not free:
    //
    //   born hidden -> SDL_SetWindowFullscreen only RECORDS the mode (see below)
    //               -> the decoder is built immediately, on purpose, so frames flow
    //               -> SDL_ShowWindow at the reveal applies the mode and RESIZES the window
    //               -> the renderer takes that as a swapchain resize, mid-stream
    //
    // A swapchain resized while frames are already being presented is exactly what an
    // overlay injector hooked into DXGI cannot survive, and StreamLight is the only client
    // that does it — upstream Moonlight creates this window visible and at its final size.
    // Reported by @Soladus on issue #11: freezes about a second into every stream, on two
    // different handhelds, with Special-K injected; no freeze with Special-K removed; no
    // freeze on the Moonlight nightly with the same injector; and no freeze on our own
    // 4.5.1, which is the last release built before this flag existed.
    //
    // Created visible, the mode is applied at creation instead — before the decoder exists
    // and before a single frame has been presented — and there is nothing to resize later.
    const bool holdWindowBack = m_UnlockMode || waitsForGame();

    Uint32 defaultWindowFlags = SDL_WINDOW_ALLOW_HIGHDPI | SDL_WINDOW_RESIZABLE;
    if (holdWindowBack) {
        defaultWindowFlags |= SDL_WINDOW_HIDDEN;
    }

    // If we're starting in windowed mode and the Moonlight GUI is maximized or
    // minimized, match that with the streaming window.
    if (!m_IsFullScreen && m_QtWindow != nullptr) {
#if QT_VERSION >= QT_VERSION_CHECK(5, 10, 0)
        // Qt 5.10+ can propagate multiple states together
        if (m_QtWindow->windowStates() & Qt::WindowMaximized) {
            defaultWindowFlags |= SDL_WINDOW_MAXIMIZED;
        }
        if (m_QtWindow->windowStates() & Qt::WindowMinimized) {
            defaultWindowFlags |= SDL_WINDOW_MINIMIZED;
        }
#else
        // Qt 5.9 only supports a single state at a time
        if (m_QtWindow->windowState() == Qt::WindowMaximized) {
            defaultWindowFlags |= SDL_WINDOW_MAXIMIZED;
        }
        else if (m_QtWindow->windowState() == Qt::WindowMinimized) {
            defaultWindowFlags |= SDL_WINDOW_MINIMIZED;
        }
#endif
    }

    // We use only the computer name on macOS to match Apple conventions where the
    // app name is featured in the menu bar and the document name is in the title bar.
#ifdef Q_OS_DARWIN
    std::string windowName = QString(m_Computer->name).toStdString();
#else
    std::string windowName = QString(m_Computer->name + " - StreamLight").toStdString();
#endif

    m_Window = SDL_CreateWindow(windowName.c_str(),
                                x,
                                y,
                                width,
                                height,
                                defaultWindowFlags | StreamUtils::getPlatformWindowFlags());
    if (!m_Window) {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                    "SDL_CreateWindow() failed with platform flags: %s",
                    SDL_GetError());

        m_Window = SDL_CreateWindow(windowName.c_str(),
                                    x,
                                    y,
                                    width,
                                    height,
                                    defaultWindowFlags);
        if (!m_Window) {
            SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                         "SDL_CreateWindow() failed: %s",
                         SDL_GetError());

            if (m_HostMetricsPoller)
                m_HostMetricsPoller->stop();   // see the note where it is created
            // No window, no stream: nor may a microphone stay open, or open now.
            m_EventLoopDone = true;
            if (m_MicShare)
                m_MicShare->finish();
            delete m_InputHandler;
            m_InputHandler = nullptr;
            SDL_QuitSubSystem(SDL_INIT_VIDEO);
            QThreadPool::globalInstance()->start(new DeferredSessionCleanupTask(this));
            return;
        }
    }

    m_InputHandler->setWindow(m_Window);

    // Nothing the user does reaches the host until they can see it, and B ends the wait.
    // Tied to the same condition as the flag above: a window that was never hidden must not
    // start with its input suppressed, or the default path would swallow everything until
    // the first frame lands.
    m_InputHandler->setStreamWindowHidden(holdWindowBack);

    // Make up for the arrival events SDL never sent, now that the connection is up and the
    // host can be told what kind of controller it is. A no-op on the ordinary path where SDL
    // did send them.
    m_InputHandler->attachAlreadyConnectedGamepads();

    // Without the wait there is no gate to finish, so the reveal is asked for now and happens
    // as soon as the first frame lands — the behaviour StreamLight has always had. This is the
    // default path; holding the window back is the opt-in.
    if (!m_UnlockMode && !waitsForGame()) {
        revealStreamWindow();
    }

    // …except in unlock mode, where the hidden window is behind a PIN pad the controller has
    // to drive. Still nothing reaches the host: the buttons become Qt keys for the pad.
    m_InputHandler->setUnlockMode(m_UnlockMode);

    QImage iconImage = QIcon(":/streamlight.ico").pixmap(ICON_SIZE, ICON_SIZE).toImage().convertToFormat(QImage::Format_RGBA8888);
    SDL_Surface* iconSurface = iconImage.isNull() ? nullptr :
        SDL_CreateRGBSurfaceWithFormatFrom((void*)iconImage.constBits(),
                                           iconImage.width(),
                                           iconImage.height(),
                                           32,
                                           4 * iconImage.width(),
                                           SDL_PIXELFORMAT_RGBA32);
#ifndef Q_OS_DARWIN
    // Other platforms seem to preserve our Qt icon when creating a new window.
    if (iconSurface != nullptr) {
        // This must be called before entering full-screen mode on Windows
        // or our icon will not persist when toggling to windowed mode
        SDL_SetWindowIcon(m_Window, iconSurface);
    }
#endif

    // Update the window display mode based on our current monitor
    // for if/when we enter full-screen mode.
    updateOptimalWindowDisplayMode();

    // Enter full screen if requested.
    //
    // On a HIDDEN window SDL only records the flag — the mode set and the resize happen when
    // the window is shown. That is deliberate on the path that holds the window back: doing
    // it now would light up the display while the curtain is still up.
    //
    // ⚠️ On the default path the window is visible by now, so this applies the mode HERE —
    // before the decoder is built a few lines down and before any frame has been presented.
    // That is the whole point of the condition above: the resize happens on an idle
    // swapchain instead of one mid-stream.
    if (m_IsFullScreen) {
        SDL_SetWindowFullscreen(m_Window, m_FullScreenFlag);
    }

    // Build the decoder now rather than at the reveal. Normally this is triggered by the
    // first SDL_WINDOWEVENT_SHOWN, which a hidden window never gets — and waiting would be
    // worse than a cold start: this decoder is a *pull* renderer, so with no decoder there
    // is no thread draining moonlight-common-c's decode-unit queue. It would overflow within
    // a second and ask the host for an IDR frame on every one after that, for the whole
    // launch. Decoding into a window nobody can see costs what discarding the frames costs,
    // and it means the picture is already flowing the instant the window goes up.
    {
        SDL_Event decoderEvent = {};
        decoderEvent.type = SDL_RENDER_DEVICE_RESET;
        SDL_PushEvent(&decoderEvent);
    }

    bool needsFirstEnterCapture = false;
    bool needsPostDecoderCreationCapture = false;

    // Avoid capturing the mouse initially for windowed relative mode.
    // We still capture in windowed absolute mode because it doesn't
    // constrain the motion of the cursor. This allows the user to
    // easily reposition or resize the window.
    if (m_IsFullScreen || m_Preferences->absoluteMouseMode) {
        // HACK: For Wayland, we wait until we get the first SDL_WINDOWEVENT_ENTER
        // event where it seems to work consistently on GNOME. For other platforms,
        // especially where SDL may call SDL_RecreateWindow(), we must only capture
        // after the decoder is created.
        if (strcmp(SDL_GetCurrentVideoDriver(), "wayland") == 0) {
            // Native Wayland: Capture on SDL_WINDOWEVENT_ENTER
            needsFirstEnterCapture = true;
        }
        else {
            // X11/XWayland: Capture after decoder creation
            needsPostDecoderCreationCapture = true;
        }
    }

    // Disable the screen saver if requested
    if (m_Preferences->keepAwake) {
        SDL_DisableScreenSaver();
    }

    // Hide Qt's fake mouse cursor on EGLFS systems
    if (QGuiApplication::platformName() == "eglfs") {
        QGuiApplication::setOverrideCursor(QCursor(Qt::BlankCursor));
    }

    // Set timer resolution to 1 ms on Windows for greater
    // sleep precision and more accurate callback timing.
    SDL_SetHint(SDL_HINT_TIMER_RESOLUTION, "1");

    int currentDisplayIndex = SDL_GetWindowDisplayIndex(m_Window);

    // Now that we're about to stream, any SDL_QUIT event is expected
    // unless it comes from the connection termination callback where
    // (m_UnexpectedTermination is set back to true).
    m_UnexpectedTermination = false;

    // Start rich presence to indicate we're in game
    RichPresenceManager presence(*m_Preferences, m_App.name);

    // Toggle the stats overlay if requested by the user
    m_OverlayManager.setOverlayState(Overlay::OverlayDebug,
                                     m_Preferences->showPerfOverlay);

    // Switch to async logging mode when we enter the SDL loop
    StreamUtils::enterAsyncLoggingMode();

    // The launch can be over before the window even exists — the Desktop entry has nothing
    // to wait for, and a host too old to answer is written off in a couple of seconds. The
    // request is waiting in the SDL queue in that case and would be honoured on the first
    // iteration anyway; doing it here just spares the user a frame of nothing.
    if (m_RevealRequested.loadAcquire() != 0) {
        revealWindowNow();
    }

    // Hijack this thread to be the SDL main thread. We have to do this
    // because we want to suspend all Qt processing until the stream is over.
    SDL_Event event;
    auto notifyDecoderWindowState = [this](uint32_t stateChangeFlags) {
        if (m_VideoDecoder == nullptr) {
            return;
        }

        WINDOW_STATE_CHANGE_INFO windowChangeInfo = {};
        windowChangeInfo.window = m_Window;
        windowChangeInfo.stateChangeFlags = stateChangeFlags;

        // State-only notifications are advisory.  Legacy renderers may return
        // false for these new flags, but they must never force a renderer reset.
        m_VideoDecoder->notifyWindowChanged(&windowChangeInfo);
    };

    for (;;) {
#if SDL_VERSION_ATLEAST(2, 0, 18) && !defined(STEAM_LINK)
        // SDL 2.0.18 has a proper wait event implementation that uses platform
        // support to block on events rather than polling on Windows, macOS, X11,
        // and Wayland. It will fall back to 1 ms polling if a joystick is
        // connected, so we don't use it for STEAM_LINK to ensure we only poll
        // every 10 ms.
        //
        // NB: This behavior was introduced in SDL 2.0.16, but had a few critical
        // issues that could cause indefinite timeouts, delayed joystick detection,
        // and other problems.
        if (!SDL_WaitEventTimeout(&event, 1000)) {
            // The clipboard is read on every wake, the idle one included: on Windows SDL
            // reports a clipboard change only when the window regains focus (§79.5b).
            if (m_ClipboardSync)
                m_ClipboardSync->poll();
            if (m_MicShare)
                m_MicShare->poll();
            presence.runCallbacks();
            continue;
        }
#else
        // We explicitly use SDL_PollEvent() and SDL_Delay() because
        // SDL_WaitEvent() has an internal SDL_Delay(10) inside which
        // blocks this thread too long for high polling rate mice and high
        // refresh rate displays.
        if (!SDL_PollEvent(&event)) {
#ifndef STEAM_LINK
            SDL_Delay(1);
#else
            // Waking every 1 ms to process input is too much for the low performance
            // ARM core in the Steam Link, so we will wait 10 ms instead.
            SDL_Delay(10);
#endif
            if (m_ClipboardSync)
                m_ClipboardSync->poll();
            if (m_MicShare)
                m_MicShare->poll();
            presence.runCallbacks();
            continue;
        }
#endif
        if (m_ClipboardSync)
            m_ClipboardSync->poll();
        if (m_MicShare)
            m_MicShare->poll();

        switch (event.type) {
        case SDL_QUIT:
            SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                        "Quit event received");
            goto DispatchDeferredCleanup;

        case SDL_APP_WILLENTERBACKGROUND:
            notifyDecoderWindowState(WINDOW_STATE_CHANGE_SUSPENDED);
            break;

        case SDL_APP_DIDENTERFOREGROUND:
            notifyDecoderWindowState(WINDOW_STATE_CHANGE_RESTORED);
            break;

        case SDL_USEREVENT:
            switch (event.user.code) {
            case SDL_CODE_FRAME_READY:
                if (m_VideoDecoder != nullptr) {
                    m_VideoDecoder->renderFrameOnMainThread();
                }
                break;
            case SDL_CODE_FLUSH_WINDOW_EVENT_BARRIER:
                m_FlushingWindowEventsRef--;
                break;
            case SDL_CODE_GAMECONTROLLER_RUMBLE:
                m_InputHandler->rumble((uint16_t)(uintptr_t)event.user.data1,
                                       (uint16_t)((uintptr_t)event.user.data2 >> 16),
                                       (uint16_t)((uintptr_t)event.user.data2 & 0xFFFF));
                break;
            case SDL_CODE_GAMECONTROLLER_RUMBLE_TRIGGERS:
                m_InputHandler->rumbleTriggers((uint16_t)(uintptr_t)event.user.data1,
                                               (uint16_t)((uintptr_t)event.user.data2 >> 16),
                                               (uint16_t)((uintptr_t)event.user.data2 & 0xFFFF));
                break;
            case SDL_CODE_GAMECONTROLLER_SET_MOTION_EVENT_STATE:
                m_InputHandler->setMotionEventState((uint16_t)(uintptr_t)event.user.data1,
                                                    (uint8_t)((uintptr_t)event.user.data2 >> 16),
                                                    (uint16_t)((uintptr_t)event.user.data2 & 0xFFFF));
                break;
            case SDL_CODE_GAMECONTROLLER_SET_CONTROLLER_LED:
                m_InputHandler->setControllerLED((uint16_t)(uintptr_t)event.user.data1,
                                                 (uint8_t)((uintptr_t)event.user.data2 >> 16),
                                                 (uint8_t)((uintptr_t)event.user.data2 >> 8),
                                                 (uint8_t)((uintptr_t)event.user.data2));
                break;
            case SDL_CODE_GAMECONTROLLER_SET_ADAPTIVE_TRIGGERS:
                m_InputHandler->setAdaptiveTriggers((uint16_t)(uintptr_t)event.user.data1,
                                                    (DualSenseOutputReport *)event.user.data2);
                break;
            case SDL_CODE_REVEAL_STREAM_WINDOW:
                revealWindowNow();
                break;
            default:
                SDL_assert(false);
            }
            break;

        case SDL_WINDOWEVENT:
            switch (event.window.event) {
            case SDL_WINDOWEVENT_MINIMIZED:
            case SDL_WINDOWEVENT_HIDDEN:
                notifyDecoderWindowState(WINDOW_STATE_CHANGE_MINIMIZED);
                break;
            case SDL_WINDOWEVENT_RESTORED:
            case SDL_WINDOWEVENT_SHOWN:
                notifyDecoderWindowState(WINDOW_STATE_CHANGE_RESTORED);
                break;
            }

            // Early handling of some events
            switch (event.window.event) {
            case SDL_WINDOWEVENT_FOCUS_LOST:
                if (m_Preferences->muteOnFocusLoss) {
                    m_AudioMuted = true;
                }
                m_InputHandler->notifyFocusLost();
                // Leaving the stream: fetch the host's clipboard now, for the Ctrl+V to come.
                if (m_ClipboardSync)
                    m_ClipboardSync->onFocusLost();
                break;
            case SDL_WINDOWEVENT_FOCUS_GAINED:
                if (m_Preferences->muteOnFocusLoss) {
                    m_AudioMuted = false;
                }
                m_InputHandler->notifyFocusGained();
                // Back in the stream: send what was copied meanwhile before it is pasted.
                if (m_ClipboardSync)
                    m_ClipboardSync->onFocusGained();
                break;
            case SDL_WINDOWEVENT_LEAVE:
                m_InputHandler->notifyMouseLeave();
                break;
            }

            presence.runCallbacks();

            // Capture the mouse on SDL_WINDOWEVENT_ENTER if needed
            if (needsFirstEnterCapture && event.window.event == SDL_WINDOWEVENT_ENTER) {
                m_InputHandler->setCaptureActive(true);
                needsFirstEnterCapture = false;
            }

            // We want to recreate the decoder for resizes (full-screen toggles) and the initial shown event.
            // We use SDL_WINDOWEVENT_SIZE_CHANGED rather than SDL_WINDOWEVENT_RESIZED because the latter doesn't
            // seem to fire when switching from windowed to full-screen on X11.
            if (event.window.event != SDL_WINDOWEVENT_SIZE_CHANGED &&
                (event.window.event != SDL_WINDOWEVENT_SHOWN || m_VideoDecoder != nullptr)) {
                // Check that the window display hasn't changed. If it has, we want
                // to recreate the decoder to allow it to adapt to the new display.
                // This will allow Pacer to pull the new display refresh rate.
#if SDL_VERSION_ATLEAST(2, 0, 18)
                // On SDL 2.0.18+, there's an event for this specific situation
                if (event.window.event != SDL_WINDOWEVENT_DISPLAY_CHANGED) {
                    break;
                }
#else
                // Prior to SDL 2.0.18, we must check the display index for each window event
                if (SDL_GetWindowDisplayIndex(m_Window) == currentDisplayIndex) {
                    break;
                }
#endif
            }
#ifdef Q_OS_WIN32
            // We can get a resize event after being minimized. Recreating the renderer at that time can cause
            // us to start drawing on the screen even while our window is minimized. Minimizing on Windows also
            // moves the window to -32000, -32000 which can cause a false window display index change. Avoid
            // that whole mess by never recreating the decoder if we're minimized.
            else if (SDL_GetWindowFlags(m_Window) & SDL_WINDOW_MINIMIZED) {
                break;
            }
#endif

            if (m_FlushingWindowEventsRef > 0) {
                // Ignore window events for renderer reset if flushing
                SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                            "Dropping window event during flush: %d (%d %d)",
                            event.window.event,
                            event.window.data1,
                            event.window.data2);
                break;
            }

            // Allow the renderer to handle the state change without being recreated
            if (m_VideoDecoder) {
                bool forceRecreation = false;

                WINDOW_STATE_CHANGE_INFO windowChangeInfo = {};
                windowChangeInfo.window = m_Window;

                if (event.window.event == SDL_WINDOWEVENT_SIZE_CHANGED) {
                    windowChangeInfo.stateChangeFlags |= WINDOW_STATE_CHANGE_SIZE;

                    windowChangeInfo.width = event.window.data1;
                    windowChangeInfo.height = event.window.data2;
                }

                int newDisplayIndex = SDL_GetWindowDisplayIndex(m_Window);

                // A DISPLAY_CHANGED notification can describe a refresh-mode
                // switch on the same monitor, not just a move to another
                // display. Some backends report that mode transition as a
                // size change instead, so cover both before letting an
                // adapter retain the old immutable timing period.
                bool refreshMayHaveChanged = newDisplayIndex != currentDisplayIndex ||
                    event.window.event == SDL_WINDOWEVENT_SIZE_CHANGED;
#if SDL_VERSION_ATLEAST(2, 0, 18)
                refreshMayHaveChanged = refreshMayHaveChanged ||
                    event.window.event == SDL_WINDOWEVENT_DISPLAY_CHANGED;
#endif
                if (m_PresentationSettings.enableVrr && refreshMayHaveChanged) {
                    int currentRefreshRate = 0;
                    if (!StreamUtils::tryGetDisplayRefreshRate(m_Window,
                                                               currentRefreshRate) ||
                            currentRefreshRate != m_PresentationSettings.refreshRate) {
                        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                                    "VRR disabled for this session after display refresh changed or became unavailable; falling back to fixed pacing");
                        m_PresentationSettings.enableVrr = false;
                        m_VrrInactiveReason = "display refresh changed";
                        forceRecreation = true;
                    }
                }

                if (newDisplayIndex != currentDisplayIndex) {
                    windowChangeInfo.stateChangeFlags |= WINDOW_STATE_CHANGE_DISPLAY;

                    windowChangeInfo.displayIndex = newDisplayIndex;

                    // A VRR session's refresh is intentionally immutable. If
                    // the window crosses to a display with a different (or
                    // unreadable) refresh, recreate the decoder on the safe
                    // legacy path instead of pacing against a stale period.
                    SDL_DisplayMode oldMode, newMode;
                    if (SDL_GetCurrentDisplayMode(currentDisplayIndex, &oldMode) < 0 ||
                            SDL_GetCurrentDisplayMode(newDisplayIndex, &newMode) < 0 ||
                            oldMode.refresh_rate != newMode.refresh_rate) {
                        SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                                    "Forcing renderer recreation due to refresh rate change between displays");
                        if (m_PresentationSettings.enableVrr) {
                            SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                                        "VRR disabled for this session after display refresh changed; falling back to fixed pacing");
                            m_PresentationSettings.enableVrr = false;
                            m_VrrInactiveReason = "display refresh changed";
                        }
                        forceRecreation = true;
                    }
                }

                if (!forceRecreation && m_VideoDecoder->notifyWindowChanged(&windowChangeInfo)) {
                    // Update the window display mode based on our current monitor
                    // NB: Avoid a useless modeset by only doing this if it changed.
                    if (newDisplayIndex != currentDisplayIndex) {
                        currentDisplayIndex = newDisplayIndex;
                        updateOptimalWindowDisplayMode();
                    }

                    break;
                }
            }

            SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                        "Recreating renderer for window event: %d (%d %d)",
                        event.window.event,
                        event.window.data1,
                        event.window.data2);

            // Fall through
        case SDL_RENDER_DEVICE_RESET:

            if (event.type != SDL_WINDOWEVENT) {
                SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                            "Recreating renderer by internal request: %d",
                            event.type);
            }

            SDL_LockMutex(m_DecoderLock);

            // ⚠️ 6.0.0 (§73.19) — the crash both dumps of 16/09 recorded. From here to the end
            // of chooseDecoder() this thread pumps window messages more than once
            // (flushWindowEvents(), the renderer teardown, D3D11 creation), and Qt runs its
            // timers inside those pumps. SessionTelemetrySampler then took m_DecoderLock — an
            // SDL mutex is recursive, so on the same thread it succeeds — and ran a
            // dynamic_cast on the decoder this block had just deleted; on freed memory MSVC
            // throws std::__non_rtti_object, and nothing catches it. VRR made it frequent,
            // because a decode-ready fence timeout lands here several times a minute.
            //
            // Two guards: the pointer is detached BEFORE the delete, and readers skip while
            // m_ReplacingVideoDecoder is set — chooseDecoder() assigns the new decoder before
            // initialising it and deletes it before nulling it on failure, so a null pointer
            // alone would not cover the whole window.
            m_ReplacingVideoDecoder = true;

            // Destroy the old decoder
            {
                IVideoDecoder* oldDecoder = m_VideoDecoder;
                m_VideoDecoder = nullptr;
                delete oldDecoder;
            }

            // Insert a barrier to discard any additional window events
            // that could cause the renderer to be and recreated again.
            // We don't use SDL_FlushEvent() here because it could cause
            // important events to be lost.
            flushWindowEvents();

            // Update the window display mode based on our current monitor
            // NB: Avoid a useless modeset by only doing this if it changed.
            if (currentDisplayIndex != SDL_GetWindowDisplayIndex(m_Window)) {
                currentDisplayIndex = SDL_GetWindowDisplayIndex(m_Window);
                updateOptimalWindowDisplayMode();
            }

            // Now that the old decoder is dead, flush any events it may
            // have queued to reset itself (if this reset was the result
            // of device loss or an internal error).
            SDL_PumpEvents();
            SDL_FlushEvent(SDL_RENDER_DEVICE_RESET);

            {
                // If the stream exceeds the display refresh rate (plus some slack),
                // forcefully disable V-sync to allow the stream to render faster
                // than the display.
                int displayHz = StreamUtils::getDisplayRefreshRate(m_Window);
                bool enableVsync = m_Preferences->enableVsync;
                if (displayHz + 5 < m_StreamConfig.fps) {
                    SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                                "Disabling V-sync because refresh rate limit exceeded");
                    enableVsync = false;
                }

                // Choose a new decoder (hopefully the same one, but possibly
                // not if a GPU was removed or something).
                if (!chooseDecoder(m_Preferences->videoDecoderSelection,
                                   m_Window, m_ActiveVideoFormat, m_ActiveVideoWidth,
                                   m_ActiveVideoHeight, m_ActiveVideoFrameRate,
                                   enableVsync,
                                   enableVsync && m_Preferences->framePacingMode != StreamingPreferences::FP_OFF,
                                   false,
                                   s_ActiveSession->m_VideoDecoder,
                                   enableVsync ? (int)m_Preferences->framePacingMode
                                               : (int)StreamingPreferences::FP_OFF,
                                   // 5.6.0 + 6.0.0: the cascade is no longer rebuilt here.
                                   // snapshotPresentationSettings() resolved it once, from
                                   // the session's cloned preferences, and also settled the
                                   // mutual exclusion with VRR. Two places deciding this was
                                   // the shape of the defect §64 warns about.
                                   m_PresentationSettings.fractionalVsync,
                                   // VRR (6.0.0): from the session snapshot, never from the live
                                   // preferences — it is taken once in initialize(), so a decoder
                                   // reset mid-stream cannot land on a different pacing mode than
                                   // the one the session was qualified for. effectiveVrr points
                                   // back at the snapshot: the renderer is allowed to refuse.
                                   m_PresentationSettings.enableVrr,
                                   m_PresentationSettings.refreshRate,
                                   &m_PresentationSettings.enableVrr,
                                   m_PresentationSettings.smoothVrrFrameTiming,
                                   m_PresentationSettings.vrrLatencyMode)) {
                    m_ReplacingVideoDecoder = false;
                    SDL_UnlockMutex(m_DecoderLock);
                    SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                                 "Failed to recreate decoder after reset");
                    emit displayLaunchError(tr("Unable to initialize video decoder. Please check your streaming settings and try again."));
                    goto DispatchDeferredCleanup;
                }

                m_ReplacingVideoDecoder = false;

                // The muted microphone is drawn once, not every second as the card is: its picture
                // went with the old renderer (9.5.0).
                m_OverlayManager.refreshMicMuted();

                // As of SDL 2.0.12, SDL_RecreateWindow() doesn't carry over mouse capture
                // or mouse hiding state to the new window. By capturing after the decoder
                // is set up, this ensures the window re-creation is already done.
                if (needsPostDecoderCreationCapture) {
                    // Not while the window is still hidden behind the curtain: capturing
                    // there puts the mouse into relative mode and hides the cursor over a
                    // window the user is actually looking at — the Qt one. Whichever of the
                    // two comes last does it.
                    if (m_WindowRevealed) {
                        m_InputHandler->setCaptureActive(true);
                    }
                    else {
                        m_CaptureOnReveal = true;
                    }
                    needsPostDecoderCreationCapture = false;
                }
            }

            // Request an IDR frame to complete the reset
            LiRequestIdrFrame();

            // Set HDR mode. We may miss the callback if we're in the middle
            // of recreating our decoder at the time the HDR transition happens.
            m_VideoDecoder->setHdrMode(LiGetCurrentHostDisplayHdrMode());

            // After a window resize, we need to reset the pointer lock region
            m_InputHandler->updatePointerRegionLock();

            SDL_UnlockMutex(m_DecoderLock);
            break;

        case SDL_KEYUP:
        case SDL_KEYDOWN:
            presence.runCallbacks();
            m_InputHandler->handleKeyEvent(&event.key);
            break;
        case SDL_MOUSEBUTTONDOWN:
        case SDL_MOUSEBUTTONUP:
            presence.runCallbacks();
            m_InputHandler->handleMouseButtonEvent(&event.button);
            break;
        case SDL_MOUSEMOTION:
            m_InputHandler->handleMouseMotionEvent(&event.motion);
            break;
        case SDL_MOUSEWHEEL:
            m_InputHandler->handleMouseWheelEvent(&event.wheel);
            break;
        case SDL_CONTROLLERAXISMOTION:
            m_InputHandler->handleControllerAxisEvent(&event.caxis);
            break;
        case SDL_CONTROLLERBUTTONDOWN:
        case SDL_CONTROLLERBUTTONUP:
            presence.runCallbacks();
            m_InputHandler->handleControllerButtonEvent(&event.cbutton);
            break;
#if SDL_VERSION_ATLEAST(2, 0, 14)
        case SDL_CONTROLLERSENSORUPDATE:
            m_InputHandler->handleControllerSensorEvent(&event.csensor);
            break;
        case SDL_CONTROLLERTOUCHPADDOWN:
        case SDL_CONTROLLERTOUCHPADUP:
        case SDL_CONTROLLERTOUCHPADMOTION:
            m_InputHandler->handleControllerTouchpadEvent(&event.ctouchpad);
            break;
#endif
#if SDL_VERSION_ATLEAST(2, 24, 0)
        case SDL_JOYBATTERYUPDATED:
            m_InputHandler->handleJoystickBatteryEvent(&event.jbattery);
            break;
#endif
        case SDL_CONTROLLERDEVICEADDED:
        case SDL_CONTROLLERDEVICEREMOVED:
            m_InputHandler->handleControllerDeviceEvent(&event.cdevice);
            break;
        case SDL_JOYDEVICEADDED:
            m_InputHandler->handleJoystickArrivalEvent(&event.jdevice);
            break;
        case SDL_FINGERDOWN:
        case SDL_FINGERMOTION:
        case SDL_FINGERUP:
            m_InputHandler->handleTouchFingerEvent(&event.tfinger);
            break;
        case SDL_DISPLAYEVENT:
            switch (event.display.event) {
            case SDL_DISPLAYEVENT_CONNECTED:
            case SDL_DISPLAYEVENT_DISCONNECTED:
                m_InputHandler->updatePointerRegionLock();
                break;
            }
            break;
        }
    }

DispatchDeferredCleanup:
    m_EventLoopDone = true;

    // ⚠️ First of all: the flush and the clipboard below wait for the network, seconds on a host that
    // no longer answers, and the microphone has a thread of its own that would go on sending.
    if (m_MicShare)
        m_MicShare->stopCapture();

    // No stream left to measure or to stop: see the note where the poller is created. Before
    // ClipboardSync::finish() below, which it no longer has anything to tell.
    if (m_HostMetricsPoller)
        m_HostMetricsPoller->stop();

    // Switch back to synchronous logging mode
    StreamUtils::exitAsyncLoggingMode();

    // Uncapture the mouse and hide the window immediately,
    // so we can return to the Qt GUI ASAP.
    m_InputHandler->setCaptureActive(false);
    SDL_EnableScreenSaver();
    SDL_SetHint(SDL_HINT_TIMER_RESOLUTION, "0");
    if (QGuiApplication::platformName() == "eglfs") {
        QGuiApplication::restoreOverrideCursor();
    }

    // Raise any keys that are still down
    m_InputHandler->raiseAllKeys();

    // Destroy the input handler now. This must be destroyed
    // before allowwing the UI to continue execution or it could
    // interfere with SDLGamepadKeyNavigation.
    delete m_InputHandler;
    m_InputHandler = nullptr;

    // Flush and stop telemetry sampler before destroying the decoder,
    // so the final batch can still read stats from the live decoder.
    if (m_TelemetrySampler)
        m_TelemetrySampler->flushAndStop();

    // Same window: a last look at the host's clipboard, any password we hold dropped, the
    // key let go (CLIPEND). Blocking, like the flush above, and for the same reason.
    if (m_ClipboardSync)
        m_ClipboardSync->finish();

    // The microphone is closed by now, and the host is told (MICEND).
    if (m_MicShare)
        m_MicShare->finish();

    // Same window, and for the same reason: the play-time record keeps how the session went,
    // and those totals live in the decoder that is about to be deleted three lines below.
    endPlaytime();

    // Destroy the decoder, since this must be done on the main thread
    // NB: This must happen before LiStopConnection() for pull-based
    // decoders.
    SDL_LockMutex(m_DecoderLock);
    // Detached before the delete (6.0.0, §73.19): the destructor tears down D3D11 and
    // can pump window messages, and a Qt timer running inside that pump must not find
    // a decoder half-destroyed behind this pointer.
    {
        IVideoDecoder* oldDecoder = m_VideoDecoder;
        m_VideoDecoder = nullptr;
        delete oldDecoder;
    }
    SDL_UnlockMutex(m_DecoderLock);

    // Propagate state changes from the SDL window back to the Qt window
    //
    // NB: We're making a conscious decision not to propagate the maximized
    // or normal state of the window here. The thinking is that users may
    // routinely maximize the streaming window simply to view the stream
    // in a larger window, but they don't necessarily want the UI in such
    // a large window.
    if (!m_IsFullScreen && m_QtWindow != nullptr && m_Window != nullptr) {
#if QT_VERSION >= QT_VERSION_CHECK(5, 10, 0)
        if (SDL_GetWindowFlags(m_Window) & SDL_WINDOW_MINIMIZED) {
            m_QtWindow->setWindowStates(m_QtWindow->windowStates() | Qt::WindowMinimized);
        }
        else if (m_QtWindow->windowStates() & Qt::WindowMinimized) {
            m_QtWindow->setWindowStates(m_QtWindow->windowStates() & ~Qt::WindowMinimized);
        }
#else
        if (SDL_GetWindowFlags(m_Window) & SDL_WINDOW_MINIMIZED) {
            m_QtWindow->setWindowState(Qt::WindowMinimized);
        }
        else if (m_QtWindow->windowState() & Qt::WindowMinimized) {
            m_QtWindow->setWindowState(Qt::WindowNoState);
        }
#endif
    }

    // This must be called after the decoder is deleted, because
    // the renderer may want to interact with the window
    SDL_DestroyWindow(m_Window);

    if (iconSurface != nullptr) {
        SDL_FreeSurface(iconSurface);
    }

    SDL_QuitSubSystem(SDL_INIT_VIDEO);

    // Cleanup can take a while, so dispatch it to a worker thread.
    // When it is complete, it will release our s_ActiveSessionSemaphore
    // reference.
    QThreadPool::globalInstance()->start(new DeferredSessionCleanupTask(this));
}

QString Session::vrrCalibrationContext() const
{
    QStringList networks;
    for (const auto& iface : QNetworkInterface::allInterfaces()) {
        if (!(iface.flags() & QNetworkInterface::IsUp) ||
            !(iface.flags() & QNetworkInterface::IsRunning) ||
            (iface.flags() & QNetworkInterface::IsLoopBack)) continue;
        QStringList addresses;
        for (const auto& entry : iface.addressEntries()) addresses << entry.ip().toString();
        addresses.sort();
        networks << iface.hardwareAddress() + ":" + addresses.join(",");
    }
    networks.sort();
    return QString("vrr13-history-1|%1|%2|%3|%4|%5")
        .arg(m_Computer->uuid).arg(m_App.id).arg(m_StreamConfig.bitrate)
        .arg(QSysInfo::kernelVersion()).arg(networks.join(";"));
}
