#pragma once

#include <atomic>

#include <QAtomicInt>
#include <QElapsedTimer>
#include <QSemaphore>
#include <QQuickWindow>
#include <QStringList>
#include <QTimer>

#include <Limelight.h>
#include <opus_multistream.h>
#include "settings/streamingpreferences.h"
#include "input/input.h"
#include "video/decoder.h"
#include "audio/renderers/renderer.h"
#include "video/overlaymanager.h"
#include "../HostMetricsPoller.h"
#include "clipboardsync.h"
#include "micshare.h"
#include "../backend/linkmatcher.h"
#include "../backend/launchgate.h"
#include "launchcurtain.h"
#include "../SessionTelemetrySampler.h"

class SupportedVideoFormatList : public QList<int>
{
public:
    operator int() const
    {
        int value = 0;

        for (const int v : *this) {
            value |= v;
        }

        return value;
    }

    void
    removeByMask(int mask)
    {
        int i = 0;
        while (i < this->length()) {
            if (this->value(i) & mask) {
                this->removeAt(i);
            }
            else {
                i++;
            }
        }
    }

    void
    deprioritizeByMask(int mask)
    {
        QList<int> deprioritizedList;

        int i = 0;
        while (i < this->length()) {
            if (this->value(i) & mask) {
                deprioritizedList.append(this->takeAt(i));
            }
            else {
                i++;
            }
        }

        this->append(std::move(deprioritizedList));
    }

    int maskByServerCodecModes(int serverCodecModes)
    {
        int mask = 0;

        const QMap<int, int> mapping = {
            {SCM_H264, VIDEO_FORMAT_H264},
            {SCM_H264_HIGH8_444, VIDEO_FORMAT_H264_HIGH8_444},
            {SCM_HEVC, VIDEO_FORMAT_H265},
            {SCM_HEVC_MAIN10, VIDEO_FORMAT_H265_MAIN10},
            {SCM_HEVC_REXT8_444, VIDEO_FORMAT_H265_REXT8_444},
            {SCM_HEVC_REXT10_444, VIDEO_FORMAT_H265_REXT10_444},
            {SCM_AV1_MAIN8, VIDEO_FORMAT_AV1_MAIN8},
            {SCM_AV1_MAIN10, VIDEO_FORMAT_AV1_MAIN10},
            {SCM_AV1_HIGH8_444, VIDEO_FORMAT_AV1_HIGH8_444},
            {SCM_AV1_HIGH10_444, VIDEO_FORMAT_AV1_HIGH10_444},
            {SCM_PYROWAVE, VIDEO_FORMAT_PYROWAVE},
            {SCM_PYROWAVE_444, VIDEO_FORMAT_PYROWAVE_444},
            {SCM_PYROWAVE_HDR10, VIDEO_FORMAT_PYROWAVE_HDR10},
            {SCM_PYROWAVE_HDR10_444, VIDEO_FORMAT_PYROWAVE_HDR10_444},
        };

        for (QMap<int, int>::const_iterator it = mapping.cbegin(); it != mapping.cend(); ++it) {
            if (serverCodecModes & it.key()) {
                mask |= it.value();
                serverCodecModes &= ~it.key();
            }
        }

        // Make sure nobody forgets to update this for new SCM values
        SDL_assert(serverCodecModes == 0);

        int val = *this;
        return val & mask;
    }
};

class Session : public QObject
{
    Q_OBJECT

    /**
     * Everything the launch curtain shows. QML binds to it for the whole launch: the stream
     * window stays hidden until the game is on screen, so there is only ever one curtain.
     */
    Q_PROPERTY(LaunchCurtain* curtain READ curtain CONSTANT)

    /**
     * Is this launch actually holding the stream back until the game is on screen?
     *
     * The EFFECTIVE value — the cascade lands in this session's own preferences, so a per-game
     * or per-profile override is already in it; reading the singleton would read the bottom of
     * the cascade. The launch screen needs it to know whether "press B to see the host now"
     * means anything: with the wait off the window is revealed on the first frame regardless,
     * and the prompt was advertising an escape from something nobody was being held by.
     */
    Q_PROPERTY(bool waitsForGame READ waitsForGame CONSTANT)

    /**
     * The badges along the top of the launch curtain (7.0.0): the host, then what this stream
     * will be, in the badges of Home's dock (10/12/2026, Marcello: «allineali») — each a map
     * { glyph, text }, grouped as there: the picture (resolution · frame rate · HDR), the
     * bitrate, the codec, the audio. Until then four bare words, no icons. From the
     * EFFECTIVE preferences, like waitsForGame, so a host profile or a per-game override is in
     * them; the stream config itself is only filled in later, by initialize().
     */
    Q_PROPERTY(QString hostName READ hostName CONSTANT)
    Q_PROPERTY(QVariantList streamBadges READ streamBadges CONSTANT)

    /**
     * When the launch screen calls this game late, in ms from the moment the host starts
     * opening it (7.0.2). Learnt per host and game from the launches that reached the game —
     * see PlaytimeManager::slowLaunchAfterMs — so a title with a slow start is not "taking
     * longer than usual" every time. 20 s for a game never launched here.
     */
    Q_PROPERTY(int slowLaunchAfterMs READ slowLaunchAfterMs CONSTANT)

    friend class SdlInputHandler;
    friend class DeferredSessionCleanupTask;
    friend class AsyncConnectionStartThread;

public:
    LaunchCurtain* curtain() { return &m_Curtain; }
    // ⚠️ The single answer to "will the launch gate actually run?", and it has to be used
    // everywhere that question is asked. GAMESTATE is a StreamTweak verb, so a host with the
    // integration off has no gate no matter what the preference says — and when the gate site
    // and the reveal site disagreed about that, the window was never revealed at all: nothing
    // started the gate, and nothing took the reveal-on-first-frame path either. The curtain
    // stayed up until the user pressed B. It also drives the launch screen's "press B" prompt
    // and its slow-launch hint, neither of which should appear when nothing is being waited on.
    bool waitsForGame() const {
        // 5.9.0: never for a Vibeshine / Vibepollo host control. Remote Input and Remote Monitor
        // put no game window on screen, and Terminate or a Disconnect never stream at all, so
        // a wait for "the game on screen" would only run to its cap.
        //
        // 6.3.0: never on a resume either, game or app alike. What we are rejoining is already
        // on the host's screen, and the host's launch watcher is still reporting on the launch
        // that started it — a phase that has nothing to do with this connection, and that kept
        // the curtain up over a picture ready from the first frame.
        // 8.4.0: never for an entry under APPS (the Desktop above all) — see m_IsAppEntry.
        return !m_UnlockMode && !m_RejoinsRunningApp && !m_IsAppEntry
            && m_StreamTweakEnabled && m_Preferences->waitForGameOnScreen
            && hostControlKind(m_App.id, m_App.uuid, m_App.name) == HostControl::None;
    }

    QString hostName() const;
    QVariantList streamBadges() const;
    int slowLaunchAfterMs() const;

    // 7.0.2: the stream ended with Quit, the host accepted it, and the game is still running
    // there (quitApp()'s 599). Read by the launch screen in sessionFinished(), after it is set.
    Q_INVOKABLE bool hostAppStillRunning() const { return m_HostAppStillRunning; }
    // 7.0.2: the stream ended by quitting the app on the host (Quit session, or the
    // preference), not by pausing or a disconnect — the case worth asking GAMEALIVE about.
    Q_INVOKABLE bool endedWithQuit() const { return m_EndedWithQuit; }
    Q_INVOKABLE QString hostUuid() const { return m_Computer ? m_Computer->uuid : QString(); }

    explicit Session(NvComputer* computer, NvApp& app, StreamingPreferences *preferences = nullptr);
    virtual ~Session();

    Q_INVOKABLE bool initialize(QQuickWindow* qtWindow);
    Q_INVOKABLE void start();
    Q_INVOKABLE void interrupt();

    // Give up on a launch that has not produced a picture yet — X behind the launch screen.
    // Same teardown as interrupt(), plus a mark so the segue knows the end that follows was
    // asked for and shows no error over it. Safe at any point: LiInterruptConnection() aborts
    // a handshake in progress, and a session that never started simply never runs.
    Q_INVOKABLE void cancelLaunch();

    // Request a clean shutdown of an established session. Unlike interrupt(),
    // this does NOT call LiInterruptConnection() — it only pushes SDL_QUIT and
    // lets the SDL event loop perform an orderly LiStopConnection() with a
    // protocol-level BYE to the host. Use this for stop requests that arrive
    // after the stream is fully running (e.g. StreamTweak "Return to client").
    void requestGracefulStop();

    // A one-line notice from the shared clipboard (6.3.0, §79), in the status corner for 4 s.
    // It gives way to what already uses that corner — a connection warning, another notice.
    void showClipboardNotice(const QString& text);

    // The microphone shortcut (9.5.0): mutes, unmutes, or asks again for a microphone that could
    // not be shared. False, and nothing done, while sharing is off in Settings: it never opens one by surprise.
    // pad: the one the combination was pressed on, null from the keyboard — the notice shows its buttons.
    bool toggleMicrophone(SDL_GameController* pad);

    // Its tile in the Stream Settings panel: what it says, and ▲▼ on it. There Off can be turned on,
    // for this stream only: it is a control, not a combination hit by chance.
    struct MicrophoneTile { QString value, hint; bool locked; };
    MicrophoneTile microphoneTile() const;
    void changeMicrophone();
    Q_PROPERTY(QStringList launchWarnings MEMBER m_LaunchWarnings NOTIFY launchWarningsChanged);

    static
    void getDecoderInfo(SDL_Window* window,
                        bool& isHardwareAccelerated, bool& isFullScreenOnly,
                        bool& isHdrSupported, QSize& maxResolution);

    static Session* get()
    {
        return s_ActiveSession;
    }

    Overlay::OverlayManager& getOverlayManager()
    {
        return m_OverlayManager;
    }

    // Host and app of this session — used by the live Stream Settings overlay to
    // resolve which profile layer (per-game / host profile / global) to save to.
    NvComputer* getComputer() const { return m_Computer; }

    // The colour range this stream negotiated. PyroWave (6.4.0) carries none in its
    // bitstream, so its decoder stamps each frame with this one.
    int streamColorRange() const { return m_StreamConfig.colorRange; }

    // Whether THIS session runs VRR pacing — the snapshot, which the renderer can still
    // turn false by refusing it. The live Stream Settings overlay locks Frame pacing on it.
    bool isVrrActive() const { return m_PresentationSettings.enableVrr; }

    // Whether the user asked for VRR on this session, and — when it is not running — why
    // Session refused it or turned it off. The reason is a string literal behind an atomic
    // pointer: it can change mid-stream (display refresh changed) while the decoder thread
    // formats the overlay. nullptr when nothing was refused here.
    bool isVrrRequested() const { return m_VrrRequested; }
    const char* vrrInactiveReason() const { return m_VrrInactiveReason.load(); }
    const NvApp& getApp() const { return m_App; }

    // Show or hide the performance overlay — bound to the overlay hotkey
    // (Ctrl+Alt+Shift+S / Select+L1+R1+X).
    //
    // It used to cycle Off -> Minimal -> Default -> Full, because verbosity was the only
    // thing there was to choose. Since the content is picked line by line in Settings,
    // three levels would be three answers to a question the user has already answered, so
    // the key does the one thing left: shows it or hides it.
    //
    // 9.2.0 (§122.2): the Card and the Bar each on their own shortcut, one at a time. Asking for
    // the one on screen hides it; asking for the other swaps them. What was last shown is what
    // Settings → Overlay → At stream start says, as before.
    void togglePerfOverlay(StreamingPreferences::OverlayLayout layout)
    {
        auto* global = StreamingPreferences::get();
        const bool wasOn = m_Preferences->showPerfOverlay;
        const bool same = global->overlayLayout == layout;
        const bool show = !(wasOn && same);

        // A swap: off first, so the other shape's last reading never shows in the new place —
        // the decoder fills the new one within a second (OverlayManager empties on disable).
        if (wasOn && !same) {
            m_OverlayManager.setOverlayState(Overlay::OverlayDebug, false);
        }
        if (show) {
            global->overlayLayout = layout;
            m_Preferences->overlayLayout = layout;
        }
        // Apply to the live session preferences (which may be a per-game clone).
        m_Preferences->showPerfOverlay = show;
        // Persist on the GLOBAL singleton — not the session clone — so Settings >
        // Overlay stays in sync and we never write per-game overrides to the
        // global store.
        global->showPerfOverlay = show;
        global->save();
        m_OverlayManager.setOverlayState(Overlay::OverlayDebug, show);
    }

    /** Thread-safe snapshot of the latest host metrics from StreamTweak. */
    HostMetrics getHostMetrics() const
    {
        if (m_HostMetricsPoller)
            return m_HostMetricsPoller->latestMetrics();
        return HostMetrics{};
    }

    /** Accessors used by SessionTelemetrySampler for thread-safe decoder stat reads. */
    SDL_mutex*    decoderLock()  const { return m_DecoderLock;  }
    // True while Session is replacing the decoder after a renderer reset (6.0.0, §73.19).
    // Readers that can run inside a window-message pump on this thread — Qt timers — must
    // skip, because videoDecoder() is not a usable object for that whole stretch.
    bool          isReplacingVideoDecoder() const { return m_ReplacingVideoDecoder; }
    IVideoDecoder* videoDecoder() const { return m_VideoDecoder; }
    QString vrrCalibrationContext() const;

    void flushWindowEvents();

    void setShouldExit(bool quitHostApp = false);

    // The two ways out a user asks for from inside the stream (Quit session / Pause session
    // shortcuts): end the stream, and close the app on the host — or leave it running to be
    // resumed. Either answer overrides "Quit app on host after closing the stream", which is
    // left to decide every other way a stream ends (closing the window, a signal, a CLI
    // launch's default).
    void requestEnd(bool quitHostApp);

    // True if the last connection terminated because no video traffic ever
    // arrived from the host (ML_ERROR_NO_VIDEO_TRAFFIC). This is usually a
    // transient host warm-up race (virtual display / HDR / AV1 encoder not yet
    // producing frames on a cold game-session start), so the UI auto-retries once.
    Q_INVOKABLE bool wasNoVideoTraffic() const { return m_NoVideoTraffic; }

    // The same failure, but with audio having arrived first. Audio and video travel the
    // same way — UDP from the host to us — so the media path demonstrably works and the
    // fault is at the far end. The single definition of that diagnosis: it picks the error
    // message in clConnectionTerminated and suppresses the network advice in StreamSegue.
    Q_INVOKABLE bool hostSideVideoFailure() const { return m_NoVideoTraffic && m_AudioSampleCount > 0; }

    /*
     * 9.0.0: the control stream could not be opened (STAGE_CONTROL_STREAM_START). Seen on the
     * SER9 on 22/11/2026 right after a wake: the launch was accepted, the RTSP handshake done,
     * and the ENet connect failed in a second with socket error 10055 (WSAENOBUFS) while the
     * client's network was still settling (DNS failed in the same second). Pressing Unlock again
     * six seconds later worked. The host holds the session, so the UI retries once as a resume
     * (StreamSegue, like the no-video retry).
     */
    Q_INVOKABLE bool wasControlConnectFailure() const { return m_ControlConnectFailed; }

    // Build a fresh Session for the same host+app, used to auto-resume after a
    // transient no-video failure. The new session resumes since the game session
    // already exists on the host.
    Q_INVOKABLE Session* createRetrySession();

    // --- Live "Stream Settings" reconfigure (4.4.0) ---
    // Request applying new stream parameters mid-session. Since the bitrate /
    // resolution / fps / HDR are negotiated only in the start SDP, this is done
    // host-agnostically by ending the current session and resuming with new
    // preferences (a brief reconnect "blip"). The params are stored and the
    // current connection is interrupted; StreamSegue then resumes via
    // createReconfiguredSession(). Frame pacing alone is client-side and must NOT
    // come through here (it's applied live without a reconnect).
    Q_INVOKABLE void requestReconfigure(int width, int height, int fps,
                                        int bitrateKbps, bool enableHdr, int framePacingMode);
    Q_INVOKABLE bool hasPendingReconfigure() const { return m_HasPendingReconfigure; }
    Q_INVOKABLE Session* createReconfiguredSession();

    /**
     * Asks the host to match its wired link speed to this device, before we connect.
     * Lives on Session because every launch path — app grid, next app, CLI, quit-and-
     * relaunch, and the 4.4.0 resume flows — builds a Session and hands it to StreamSegue,
     * so hooking it here means no path can silently skip it.
     *
     * Always emits linkMatchFinished exactly once, including on every failure: the launch
     * must never be blocked by a tuning feature. Call it before initialize()/start().
     */
    Q_INVOKABLE void beginLinkMatch();

    /**
     * Brings the stream window on screen. It is created hidden and stays that way for the
     * whole launch, so that the curtain covering the wait is the QML one and only that one —
     * there is no handover between two renderings of the same screen, and therefore nothing
     * to keep aligned across resolutions, DPI settings and scaling factors.
     *
     * <p>Safe to call from any thread and before the window exists: it only records the
     * request and hands it to the SDL loop, which does the work at the top of an iteration
     * rather than re-entrantly from inside a message dispatch.</p>
     */
    /// @param onDemand the user asked for it (B / Esc), so show the window whether or not any
    ///        picture has arrived. The gate's own reveal waits for the first frame instead —
    ///        see revealWindowNow() — but "show me now" has to mean now, including when the
    ///        answer is a black screen, because that is exactly when it gets pressed.
    Q_INVOKABLE void revealStreamWindow(bool onDemand = false);

    /// Called by whichever decoder path is live when the first frame of a session arrives.
    /// ⚠️ There are two, and both must call it: a pull renderer (the FFmpeg decoder, i.e. the
    /// normal path on Windows) never goes through Session::drSubmitDecodeUnit at all.
    static void notifyFirstFrame();

    // --- Remote PIN unlock ---
    //
    // This session exists only to type a PIN into the host's logon screen, and its window
    // must never appear: the user is looking at the QML pad, and behind it is a lock screen
    // they explicitly said they never want to see. Setting this before initialize() also
    // skips the link match (renegotiating the adapter before the host has even logged in
    // would black out the link for a session lasting as long as a PIN), the launch gate
    // (which exists to reveal the window, the one thing we must not do) and telemetry
    // (nothing here is worth recording).
    Q_INVOKABLE void setUnlockMode(bool on) { m_UnlockMode = on; }

    /**
     * A left click, to dismiss the lock-screen shade. Deliberately not a keystroke: if the
     * PIN field happens to be showing already, a key would land in it as a stray digit and
     * burn an attempt, whereas a click is inert either way.
     */
    Q_INVOKABLE void unlockClick();

    /*
     * 9.2.1: a tap of Shift, which types nothing. For the pad opened without StreamTweak, where
     * nobody is signed in on the host: there Vibeshine's virtual keyboard (VHF) stops working on
     * the first input, and the keys that arrive while it switches to SendInput are dropped — the
     * PIN, on 17/12/2026. Sent before the user can type, so the switch is over by then.
     */
    Q_INVOKABLE void unlockWarmUp();

    /**
     * The PIN is buffered here and not sent digit by digit, so a mistake can be taken back
     * with unlockBackspace() instead of becoming a failed attempt. It lives in a plain byte
     * buffer that is wiped after use — never in a QString or a QML property, which we could
     * neither pin down nor overwrite. QML is told the count and nothing else.
     */
    Q_INVOKABLE void unlockDigit(int digit);
    Q_INVOKABLE void unlockBackspace();
    Q_INVOKABLE void unlockClearPin();
    Q_INVOKABLE int  unlockPinLength() const { return m_UnlockPinLen; }

    /** Sends the buffered digits, then wipes the buffer. Windows Hello submits on its own
     *  once the PIN reaches its configured length, so there is no Enter to press. */
    Q_INVOKABLE void unlockSubmitPin();

signals:
    /**
     * The stream window is now on screen, so whoever is still showing the curtain should
     * stop. Emitted on the SDL/main thread, after the window is up — never before, or the
     * desktop would show through in between.
     */
    void streamWindowRevealed();

    /** Progress line for the launch screen while the host's link is being switched. */
    void linkMatchStage(QString text);

    /** @param warning non-empty when the attempt failed; show it and carry on regardless. */
    void linkMatchFinished(bool changed, QString warning);

    /**
     * The host's view of the launch, from the moment the stream starts until the game is on
     * screen. This is the part of the wait the client cannot see for itself: everything on
     * this side is already done, and what the stream carries meanwhile is the host's desktop
     * reconfiguring itself.
     */
    void launchPhaseChanged(int phase, QString foreground, qint64 elapsedMs);

    /** The curtain must come down. Always emitted once per session that raised it. */
    void launchGateFinished(int finalPhase);

    void stageStarting(QString stage);

    void stageFailed(QString stage, int errorCode, QString failingPorts);

    void connectionStarted();

    void displayLaunchError(QString text);

    // 5.9.0. The host answered the launch with HTTP 410: not a failure but a finished action
    // (Terminate, Disconnect) or a request to confirm by launching the same entry again. Apollo
    // established the convention and Vibeshine / Vibepollo 2.0 use it for their host controls.
    void launchNotice(QString text, bool needsConfirmation);

    void quitStarting();

    void sessionFinished(int portTestResult);

    // Emitted after sessionFinished() when the session is ready to be destroyed
    void readyForDeletion();

    void launchWarningsChanged();

private:
    void exec();

    bool startConnectionAsync();

    bool validateLaunch(SDL_Window* testWindow);

    void refreshHostCapabilities();

    void emitLaunchWarning(QString text);

    bool populateDecoderProperties(SDL_Window* window);

    void snapshotPresentationSettings(SDL_Window* window);

    IAudioRenderer* createAudioRenderer(const POPUS_MULTISTREAM_CONFIGURATION opusConfig);

    bool initializeAudioRenderer();

    bool testAudio(int audioConfiguration);

    int getAudioRendererCapabilities(int audioConfiguration);

    void getWindowDimensions(int& x, int& y,
                             int& width, int& height);

    void toggleFullscreen();

    /** Does the actual reveal. SDL loop only — never call it from a Qt callback. */
    void revealWindowNow();

    // In the status corner for 4 s, over whatever is there.
    void showNotice(const QByteArray& text);
    bool canShareMicrophone() const;
    void startMicrophone();
    void microphoneChanged();
    void noteMicrophone(bool muted);
    void fadeNotice(int id, int step);
    void showConnectionWarning();

    // `pad`: the controller that turned it on, for the glyphs of its buttons.
    void notifyMouseEmulationMode(bool enabled, SDL_GameController* pad = nullptr);

    /** Banks the seconds streamed since the last flush. Cheap, and safe to call twice. */
    void flushPlaytime();

    /** Banks the rest and records this as the game last played on this host. */
    void endPlaytime();

    void updateOptimalWindowDisplayMode();

    enum class DecoderAvailability {
        None,
        Software,
        Hardware
    };

    static
    DecoderAvailability getDecoderAvailability(SDL_Window* window,
                                               StreamingPreferences::VideoDecoderSelection vds,
                                               int videoFormat, int width, int height, int frameRate);

    static
    bool chooseDecoder(StreamingPreferences::VideoDecoderSelection vds,
                       SDL_Window* window, int videoFormat, int width, int height,
                       int frameRate, bool enableVsync, bool enableFramePacing,
                       bool testOnly,
                       IVideoDecoder*& chosenDecoder,
                       int framePacingMode = 0,
                       bool fractionalVsync = false,
                       // VRR (6.0.0): enableVrr is the request, effectiveVrr the answer —
                       // the renderer can still refuse it. vrrDisplayRefreshHz is strict:
                       // zero means the session was never qualified for VRR.
                       bool enableVrr = false, int vrrDisplayRefreshHz = 0,
                       bool* effectiveVrr = nullptr, bool smoothVrrFrameTiming = true,
                       int vrrLatencyMode = 0);

    static
    void clStageStarting(int stage);

    static
    void clStageFailed(int stage, int errorCode);

    static
    void clConnectionTerminated(int errorCode);

    static
    void clLogMessage(const char* format, ...);

    static
    void clRumble(unsigned short controllerNumber, unsigned short lowFreqMotor, unsigned short highFreqMotor);

    static
    void clConnectionStatusUpdate(int connectionStatus);

    static
    void clSetHdrMode(bool enabled);

    static
    void clRumbleTriggers(uint16_t controllerNumber, uint16_t leftTrigger, uint16_t rightTrigger);

    static
    void clSetMotionEventState(uint16_t controllerNumber, uint8_t motionType, uint16_t reportRateHz);

    static
    void clSetControllerLED(uint16_t controllerNumber, uint8_t r, uint8_t g, uint8_t b);

    static
    void clSetAdaptiveTriggers(uint16_t controllerNumber, uint8_t eventFlags, uint8_t typeLeft, uint8_t typeRight, uint8_t *left, uint8_t *right);

    static
    int arInit(int audioConfiguration,
               const POPUS_MULTISTREAM_CONFIGURATION opusConfig,
               void* arContext, int arFlags);

    static
    void arCleanup();

    static
    void arDecodeAndPlaySample(char* sampleData, int sampleLength);

    static
    int drSetup(int videoFormat, int width, int height, int frameRate, void*, int);

    static
    void drCleanup();

    static
    int drSubmitDecodeUnit(PDECODE_UNIT du);

    struct PresentationSettings {
        bool effectiveVsync = false;
        bool enableFramePacing = false;
        bool enableVrr = false;
        int vrrLatencyMode = 0;
        bool smoothVrrFrameTiming = true;
        // Resolved in snapshotPresentationSettings(): the §64 cascade, and off whenever
        // VRR is on — the two are mutually exclusive.
        bool fractionalVsync = false;
        int refreshRate = 0;
        StreamingPreferences::WindowMode effectiveWindowMode = StreamingPreferences::WM_WINDOWED;
        StreamingPreferences::VideoDecoderSelection decoderSelection = StreamingPreferences::VDS_AUTO;
    };

    StreamingPreferences* m_Preferences;
    PresentationSettings m_PresentationSettings;
    bool m_VrrRequested = false;
    std::atomic<const char*> m_VrrInactiveReason{nullptr};
    // Main thread only, like its one reader (SessionTelemetrySampler): the re-entrancy it
    // guards against is on the same thread, so there is nothing to synchronise.
    bool m_ReplacingVideoDecoder = false;
    bool m_IsFullScreen;
    SupportedVideoFormatList m_SupportedVideoFormats; // Sorted in order of descending priority
    STREAM_CONFIGURATION m_StreamConfig;
    DECODER_RENDERER_CALLBACKS m_VideoCallbacks;
    AUDIO_RENDERER_CALLBACKS m_AudioCallbacks;
    NvComputer* m_Computer;
    NvApp m_App;
    SDL_Window* m_Window;

    // The window is created hidden and revealed when the launch is over. Both flags belong
    // to the SDL loop and are only touched there; m_RevealRequested is the one crossing over
    // from the Qt side, so it is the only one that has to be atomic.
    QAtomicInt m_RevealRequested { 0 };
    // Set by the decode thread on the first unit in, read by the SDL loop.
    QAtomicInt m_FirstFrameSeen { 0 };
    // The user pressed B/Esc, so the wait for a first frame no longer applies.
    bool m_RevealOnDemand = false;
    bool m_WindowRevealed = false;
    bool m_CaptureOnReveal = false;

    IVideoDecoder* m_VideoDecoder;
    SDL_mutex* m_DecoderLock;
    bool m_AudioDisabled;
    bool m_AudioMuted;
    Uint32 m_FullScreenFlag;
    QQuickWindow* m_QtWindow;
    bool m_UnexpectedTermination;
    bool m_NoVideoTraffic = false;
    bool m_ControlConnectFailed = false;
    // 9.0.0: the connection ended with -1 — the host's control stream dropped us without a
    // termination. Its message waits until the end of the session, when the host is asked
    // whether the game is still there (DeferredSessionCleanupTask; issue #18).
    bool m_PendingUnexpectedDisconnect = false;
    // Set from the launch/resume response: the host is capturing a virtual display.
    // Only used to name the right suspect when no video ever arrives.
    bool m_HostVirtualDisplay = false;
    // Pending live-reconfigure request (4.4.0). Applied via a resume reconnect.
    bool m_HasPendingReconfigure = false;
    int m_RcWidth = 0, m_RcHeight = 0, m_RcFps = 0, m_RcBitrateKbps = 0, m_RcFramePacing = 0;
    bool m_RcEnableHdr = false;
    SdlInputHandler* m_InputHandler;
    // The host's on-screen keyboard, for mouse control's View button (9.3.0). See the .cpp.
    void toggleHostKeyboard();
    StreamTweakBridge* m_KeyboardBridge = nullptr;
    bool m_KeyboardAsked = false;       // KEYBOARD sent, no reply yet
    bool m_ClassicKeyboard = false;     // this host has no KEYBOARD: not asked again this stream

    int m_MouseEmulationRefCount;
    int m_FlushingWindowEventsRef;
    QStringList m_LaunchWarnings;
    bool m_ShouldExit;

    // What requestEnd() asked for: -1 = nothing (the preference decides), 0 = keep the host
    // app running, 1 = quit it. Written on the main thread before the SDL_QUIT that ends the
    // loop, read by the cleanup task that the loop's end starts.
    int m_HostAppOnEnd = -1;

    bool m_AsyncConnectionSuccess;
    int m_PortTestResults;

    int m_ActiveVideoFormat;
    int m_ActiveVideoWidth;
    int m_ActiveVideoHeight;
    int m_ActiveVideoFrameRate;

    OpusMSDecoder* m_OpusDecoder;
    IAudioRenderer* m_AudioRenderer;
    OPUS_MULTISTREAM_CONFIGURATION m_ActiveAudioConfig;
    OPUS_MULTISTREAM_CONFIGURATION m_OriginalAudioConfig;
    int m_AudioSampleCount;
    Uint32 m_DropAudioEndTime;

    Overlay::OverlayManager m_OverlayManager;
    HostMetricsPoller*       m_HostMetricsPoller      = nullptr;
    ClipboardSync*           m_ClipboardSync          = nullptr;
    MicShare*                m_MicShare               = nullptr;   // only while sharing is on
    bool                     m_MicMuted               = false;     // and after this stream, for a reconnect
    bool                     m_MicThisStream          = false;     // turned on from the panel, sharing off in Settings
    int                      m_MicGlyphs              = -1;        // the GlyphSet its notice is drawn with; -1 = keys
    // The notice in the status corner, by number, while nothing has written over it: 0 = none.
    // Cleared from the connection-status callback (another thread), hence atomic; so is whether
    // that callback's last word was "poor".
    std::atomic<int>         m_NoticeShown{0};
    int                      m_LastNotice             = 0;
    std::atomic<bool>        m_ConnectionPoor{false};
    bool                     m_EventLoopDone          = false;   // exec()'s loop has returned
    LinkMatcher*             m_LinkMatcher            = nullptr;
    LaunchGate*              m_LaunchGate             = nullptr;
    // The host's elapsed_ms when it reported this game ready (7.0.2): what a launch that
    // reached the game took, kept for PlaytimeManager::recordLaunchTime. 0 = never ready.
    qint64                   m_GateReadyMs            = 0;
    // Set by the cleanup task before it emits sessionFinished (see hostAppStillRunning()).
    bool                     m_HostAppStillRunning    = false;
    bool                     m_EndedWithQuit          = false;
    LaunchCurtain            m_Curtain;
    SessionTelemetrySampler* m_TelemetrySampler       = nullptr;

    // ── Play time (5.7.0) ────────────────────────────────────────────────────────────────
    /*
     * How long this session has been streaming, for the per-game total the host card and the
     * host page are drawn from.
     *
     * Deliberately NOT the telemetry sampler's clock, and not gated the way it is: the
     * sampler only runs when this host's StreamTweak integration is on, and hours are ours
     * to keep whether or not the host has StreamTweak at all. It starts and stops at the same
     * two moments though — stream up, and just before the decoder is torn down — so a failed
     * connection or a launch the user cancelled never counts as time played.
     *
     * ⚠️ The flush timer is why an app that is killed rather than closed still keeps its
     * hours: no destructor runs in that case, so a total written only at the end would lose
     * the whole session. Sixty seconds is also the threshold below which a session does not
     * become "last played", so the first flush and the first eligible moment coincide.
     */
    QElapsedTimer            m_PlaytimeTimer;
    QTimer*                  m_PlaytimeFlushTimer     = nullptr;
    qint64                   m_PlaytimeFlushedSecs    = 0;
    bool                     m_PlaytimeTracking       = false;

    // Whether this host's StreamTweak integration is switched on, captured once at
    // construction. Deliberately a snapshot and not a live read: the flag can only change
    // from the Settings tab, which is unreachable during a session, and honouring a
    // mid-session change would be worse than ignoring it — it would mean starting the
    // telemetry sampler or the launch gate halfway through, or dropping them, at a moment
    // nothing else expects it. Gates the metrics poller, the telemetry sampler, the launch
    // gate and the link match.
    bool m_StreamTweakEnabled = false;

    // 6.3.0: the host was already running this very app when the session was built — Resume
    // from Home or from the host page, a no-video retry, a live reconfigure. Latched for the
    // same reason as the flag above: waitsForGame() is read at the gate AND at the reveal, and
    // currentGameId turns non-zero halfway through every fresh launch, so a live read would
    // make the two disagree and the window would never be revealed. Compared with the app's
    // id, not just with zero: a different game still running is one the UI is about to quit,
    // and the launch that follows is a real one. The /resume-or-/launch choice on the wire,
    // in startConnectionAsync(), is untouched.
    bool m_RejoinsRunningApp = false;
    // 8.4.0: the entry sits under APPS on the host page — the Desktop, Steam Big Picture, a
    // tool — with the user's moves between GAMES and APPS honoured, as AppModel::isApp() does.
    // The launch curtain waits for a GAME window; an app has none to wait for, and the wait
    // only ran to its cap, or to "See the host" (Marcello, 03/11/2026). Fixed in the constructor.
    bool m_IsAppEntry = false;

    // Remote PIN unlock. The buffer is fixed and small: a Windows Hello PIN is a handful of
    // digits, and a fixed array is something we can actually overwrite afterwards.
    bool m_UnlockMode = false;

    // The user pressed X behind the launch screen. Read by the segue when the session ends, so
    // a cancellation is not dressed up as a failure.
    bool m_LaunchCancelled = false;
    static constexpr int MaxUnlockPinDigits = 16;
    char m_UnlockPin[MaxUnlockPinDigits] = {};
    int  m_UnlockPinLen = 0;
    void wipeUnlockPin();

    static CONNECTION_LISTENER_CALLBACKS k_ConnCallbacks;
    static Session* s_ActiveSession;
    static QSemaphore s_ActiveSessionSemaphore;
};
