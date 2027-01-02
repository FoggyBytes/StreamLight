#include <Limelight.h>
#include "SDL_compat.h"
#include "streaming/session.h"
#include "streaming/input/dualsensehaptics.h"
#include "settings/mappingmanager.h"
#include "settings/shortcutmanager.h"
#include "streaming/video/streamsettingsoverlay.h"
#include "streaming/video/quickmenuoverlay.h"
#include "path.h"
#include "utils.h"

#include <QtGlobal>
#include <QDir>
#include <QGuiApplication>

SdlInputHandler::SdlInputHandler(StreamingPreferences& prefs, int streamWidth, int streamHeight)
    : m_MultiController(prefs.multiController),
      m_GamepadMouse(prefs.gamepadMouse),
      m_SwapMouseButtons(prefs.swapMouseButtons),
      m_ReverseScrollDirection(prefs.reverseScrollDirection),
      m_SwapFaceButtons(prefs.swapFaceButtons),
      m_MouseWasInVideoRegion(false),
      m_PendingMouseButtonsAllUpOnVideoRegionLeave(false),
      m_PointerRegionLockActive(false),
      m_PointerRegionLockToggledByUser(false),
      m_FakeMouseCaptureActive(false),
      m_KeyboardCaptureActive(false),
      m_CaptureSystemKeysMode(prefs.captureSysKeysMode),
      m_MouseCursorCapturedVisibilityState(SDL_DISABLE),
      m_LongPressTimer(0),
      m_StreamWidth(streamWidth),
      m_StreamHeight(streamHeight),
      m_AbsoluteMouseMode(prefs.absoluteMouseMode),
      m_AbsoluteTouchMode(prefs.absoluteTouchMode),
      m_DisabledTouchFeedback(false),
      m_LeftButtonReleaseTimer(0),
      m_RightButtonReleaseTimer(0),
      m_DragTimer(0),
      m_DragButton(0),
      m_NumFingersDown(0)
{
    // System keys are always captured when running without a DE
    if (!WMUtils::isRunningDesktopEnvironment()) {
        m_CaptureSystemKeysMode = StreamingPreferences::CSK_ALWAYS;
    }

    // SDL3 breaks our auto-capture-on-leave logic because the mouse focus has already
    // been lost by the time we attempt to call SDL_CaptureMouse(). Fortunately, SDL3's
    // own auto-capture logic seems to be stable now (unlike SDL2), so we can rely on
    // that instead of our own hack when running on sdl2-compat.
    // https://github.com/libsdl-org/SDL/commit/e54001b02809dcebbb822bd0297919c8c76976a1
    SDL_version ver;
    SDL_GetVersion(&ver);
    m_NeedsManualCaptureOnLeave = !(ver.major == 2 && ver.minor >= 30 && ver.patch >= 50) && !SDL_GetHint("SDL3_VERSION");
    if (m_NeedsManualCaptureOnLeave) {
        // Disable the buggy auto-capture on earlier SDL2 builds
        SDL_SetHint(SDL_HINT_MOUSE_AUTO_CAPTURE, "0");
    }

    // Allow gamepad input when the app doesn't have focus if requested
    m_BackgroundGamepad = prefs.backgroundGamepad;
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, m_BackgroundGamepad ? "1" : "0");

#if !SDL_VERSION_ATLEAST(2, 0, 15)
    // For older versions of SDL (2.0.14 and earlier), use SDL_HINT_GRAB_KEYBOARD
    SDL_SetHintWithPriority(SDL_HINT_GRAB_KEYBOARD,
                            m_CaptureSystemKeysMode != StreamingPreferences::CSK_OFF ? "1" : "0",
                            SDL_HINT_OVERRIDE);
#endif

    // Opt-out of SDL's built-in Alt+Tab handling while keyboard grab is enabled
    SDL_SetHint(SDL_HINT_ALLOW_ALT_TAB_WHILE_GRABBED, "0");

    // Allow clicks to pass through to us when focusing the window. If we're in
    // absolute mouse mode, this will avoid the user having to click twice to
    // trigger a click on the host if the Moonlight window is not focused. In
    // relative mode, the click event will trigger the mouse to be recaptured.
    SDL_SetHint(SDL_HINT_MOUSE_FOCUS_CLICKTHROUGH, "1");

    // Enabling extended input reports allows rumble to function on Bluetooth PS4/PS5
    // controllers, but breaks DirectInput applications. We will enable it because
    // it's likely that working rumble is what the user is expecting. If they don't
    // want this behavior, they can override it with the environment variable.
    SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI_PS4_RUMBLE, "1");
    SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI_PS5_RUMBLE, "1");
    // SDL3's name for the same switch (7.0.0, with the waveform haptics, as in Nonary's tree).
#ifdef SDL_HINT_JOYSTICK_ENHANCED_REPORTS
    SDL_SetHint(SDL_HINT_JOYSTICK_ENHANCED_REPORTS, "1");
#endif

    // Populate special key combo configuration from the user's saved shortcuts.
    // The KeyCombo enum order matches ShortcutManager::KbAction 1:1.
    static_assert((int)KeyComboMax == (int)ShortcutManager::KB_COUNT,
                  "KeyCombo and ShortcutManager::KbAction must stay in sync");
    const bool isEglfs = (QGuiApplication::platformName() == "eglfs");
    for (int i = 0; i < KeyComboMax; i++) {
        ShortcutManager::KbBinding b = ShortcutManager::loadKb(i);
        m_SpecialKeyCombos[i].keyCombo = (KeyCombo)i;
        m_SpecialKeyCombos[i].modifiers = b.modifiers;
        m_SpecialKeyCombos[i].keyCode = (SDL_Keycode)b.sdlKeycode;
        m_SpecialKeyCombos[i].scanCode = (SDL_Scancode)b.sdlScancode;
        m_SpecialKeyCombos[i].enabled = b.enabled;
    }

    // These combos drive window-management actions that are meaningless (and
    // historically disabled) when running without a desktop environment.
    if (isEglfs) {
        m_SpecialKeyCombos[KeyComboUngrabInput].enabled = false;
        m_SpecialKeyCombos[KeyComboToggleFullScreen].enabled = false;
        m_SpecialKeyCombos[KeyComboToggleMinimize].enabled = false;
    }

    // User-configurable gamepad combos.
    // An Off combo (Settings → Shortcuts, 9.1.0) is mask 0, which gamepad.cpp never matches.
    auto padMask = [](int action) {
        const ShortcutManager::PadBinding b = ShortcutManager::loadPad(action);
        return b.enabled ? b.buttonMask : 0;
    };
    m_PadQuitMask = padMask(ShortcutManager::PAD_QUIT);
    m_PadPauseMask = padMask(ShortcutManager::PAD_PAUSE);
    m_PadStatsMask = padMask(ShortcutManager::PAD_STATS);
    m_PadStreamSettingsMask = padMask(ShortcutManager::PAD_STREAM_SETTINGS);
    m_PadBarMask = padMask(ShortcutManager::PAD_BAR);
    m_PadQuickMenuMask = padMask(ShortcutManager::PAD_QUICK_MENU);
    m_PadMicMask = padMask(ShortcutManager::PAD_MIC);

    // Live "Stream Settings" overlay (seeded from the session's preferences).
    m_StreamSettings = new StreamSettingsOverlay(&prefs, this);
    m_QuickMenu = new QuickMenuOverlay();
    m_QuickMenuHeld = 0;

    m_OldIgnoreDevices = SDL_GetHint(SDL_HINT_GAMECONTROLLER_IGNORE_DEVICES);
    m_OldIgnoreDevicesExcept = SDL_GetHint(SDL_HINT_GAMECONTROLLER_IGNORE_DEVICES_EXCEPT);

    QString streamIgnoreDevices = qgetenv("STREAM_GAMECONTROLLER_IGNORE_DEVICES");
    QString streamIgnoreDevicesExcept = qgetenv("STREAM_GAMECONTROLLER_IGNORE_DEVICES_EXCEPT");

    if (!streamIgnoreDevices.isEmpty() && !streamIgnoreDevices.endsWith(',')) {
        streamIgnoreDevices += ',';
    }
    streamIgnoreDevices += m_OldIgnoreDevices;

    // STREAM_IGNORE_DEVICE_GUIDS allows to specify additional devices to be ignored when starting
    // the stream in case the scope of STREAM_GAMECONTROLLER_IGNORE_DEVICES is too broad. One such
    // case is "Steam Virtual Gamepad" where everything is under the same VID/PID, but different GUIDs.
    // Multiple GUIDs can be provided, but need to be separated by commas:
    //
    //     <GUID>,<GUID>,<GUID>,...
    //
    QString streamIgnoreDeviceGuids = qgetenv("STREAM_IGNORE_DEVICE_GUIDS");
#if QT_VERSION >= QT_VERSION_CHECK(5, 14, 0)
    m_IgnoreDeviceGuids = streamIgnoreDeviceGuids.split(',', Qt::SkipEmptyParts);
#else
    m_IgnoreDeviceGuids = streamIgnoreDeviceGuids.split(',', QString::SkipEmptyParts);
#endif

    // For SDL_HINT_GAMECONTROLLER_IGNORE_DEVICES, we use the union of SDL_GAMECONTROLLER_IGNORE_DEVICES
    // and STREAM_GAMECONTROLLER_IGNORE_DEVICES while streaming. STREAM_GAMECONTROLLER_IGNORE_DEVICES_EXCEPT
    // overrides SDL_GAMECONTROLLER_IGNORE_DEVICES_EXCEPT while streaming.
    SDL_SetHint(SDL_HINT_GAMECONTROLLER_IGNORE_DEVICES, streamIgnoreDevices.toUtf8());
    SDL_SetHint(SDL_HINT_GAMECONTROLLER_IGNORE_DEVICES_EXCEPT, streamIgnoreDevicesExcept.toUtf8());

    // We must initialize joystick explicitly before gamecontroller in order
    // to ensure we receive gamecontroller attach events for gamepads where
    // SDL doesn't have a built-in mapping. By starting joystick first, we
    // can allow mapping manager to update the mappings before GC attach
    // events are generated.
    SDL_assert(!SDL_WasInit(SDL_INIT_JOYSTICK));
    if (SDL_InitSubSystem(SDL_INIT_JOYSTICK) != 0) {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                     "SDL_InitSubSystem(SDL_INIT_JOYSTICK) failed: %s",
                     SDL_GetError());
    }

    MappingManager mappingManager;
    mappingManager.applyMappings();

    // Flush gamepad arrival and departure events which may be queued before
    // starting the gamecontroller subsystem again. This prevents us from
    // receiving duplicate arrival and departure events for the same gamepad.
    SDL_FlushEvent(SDL_CONTROLLERDEVICEADDED);
    SDL_FlushEvent(SDL_CONTROLLERDEVICEREMOVED);

    // We need to reinit this each time, since you only get
    // an initial set of gamepad arrival events once per init.
    //
    // ⚠️ …and that is only true when the subsystem was actually down. If anything else is
    // still holding it — SdlGamepadKeyNavigation, which keeps GUI navigation alive while the
    // launch screen is up — SDL_InitSubSystem just bumps a refcount, no arrival burst is
    // generated, and this handler never learns about a single controller: m_GamepadState stays
    // empty and every button event is dropped by findStateForGamepad(). That is exactly what
    // happened to the remote PIN pad on 12/08, where GUI navigation is deliberately kept on
    // until the connection starts. So: notice, and attach them ourselves below.
    //
    // The SDL_assert two lines down would have caught it in a debug build; it is compiled out
    // in release, which is why this was silent.
    bool gcWasAlreadyInitialized = SDL_WasInit(SDL_INIT_GAMECONTROLLER) != 0;
    SDL_assert(!SDL_WasInit(SDL_INIT_GAMECONTROLLER));
    if (SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER) != 0) {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                     "SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER) failed: %s",
                     SDL_GetError());
    }

#if !SDL_VERSION_ATLEAST(2, 0, 9)
    SDL_assert(!SDL_WasInit(SDL_INIT_HAPTIC));
    if (SDL_InitSubSystem(SDL_INIT_HAPTIC) != 0) {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                     "SDL_InitSubSystem(SDL_INIT_HAPTIC) failed: %s",
                     SDL_GetError());
    }
#endif

    // Initialize the gamepad mask with currently attached gamepads to avoid
    // causing gamepads to unexpectedly disappear and reappear on the host
    // during stream startup as we detect currently attached gamepads one at a time.
    m_GamepadMask = getAttachedGamepadMask();

    SDL_zero(m_GamepadState);
    SDL_zero(m_LastTouchDownEvent);
    SDL_zero(m_LastTouchUpEvent);
    SDL_zero(m_TouchDownEvent);

    m_MissedGamepadArrivals = gcWasAlreadyInitialized;
}

void SdlInputHandler::attachAlreadyConnectedGamepads()
{
    // Nothing to do when SDL gave us the arrival burst itself.
    if (!m_MissedGamepadArrivals) {
        return;
    }
    m_MissedGamepadArrivals = false;

    // No arrival burst is coming (see the constructor), so walk the attached controllers and
    // run the same attach path by hand — the same trick, for the same reason, as
    // SdlGamepadKeyNavigation::enable(): "we can't depend on them due to overlapping
    // lifetimes … so we will attach ourselves".
    //
    // ⚠️ Called from Session::exec() and not from the constructor, because the tail of that
    // path sends LiSendControllerArrivalEvent — the host's only source of controller type and
    // capabilities. Before LiStartConnection it is dropped, and the host would spend the whole
    // session emulating a generic pad.
    SDL_JoystickUpdate();

    int numJoysticks = SDL_NumJoysticks();
    for (int i = 0; i < numJoysticks; i++) {
        if (!SDL_IsGameController(i)) {
            continue;
        }

        // `which` is a device index on ADDED (an instance ID on every other controller event),
        // which is what SDL_GameControllerOpen() wants.
        SDL_ControllerDeviceEvent addEvent = {};
        addEvent.type = SDL_CONTROLLERDEVICEADDED;
        addEvent.which = i;
        handleControllerDeviceEvent(&addEvent);
    }

    // Whatever SDL queued while the other holder was running is stale for us: we have just
    // taken stock of reality, and a duplicate add would be logged and dropped anyway.
    SDL_FlushEvent(SDL_CONTROLLERDEVICEADDED);
}

void SdlInputHandler::setGamepadMouse(bool on)
{
    m_GamepadMouse = on;
    if (on) return;
    for (int i = 0; i < MAX_GAMEPADS; i++) {
        if (m_GamepadState[i].mouseEmulationTimer != 0) {
            stopPadMouse(&m_GamepadState[i]);
            Session::get()->notifyMouseEmulationMode(false);
        }
    }
}

SDL_GameController* SdlInputHandler::firstGamepad() const
{
    for (const GamepadState& state : m_GamepadState) {
        if (state.controller != nullptr) return state.controller;
    }
    return nullptr;
}

void SdlInputHandler::refreshStreamSettings()
{
    if (m_StreamSettings != nullptr) m_StreamSettings->refresh();
}

SdlInputHandler::~SdlInputHandler()
{
    delete m_StreamSettings;
    delete m_QuickMenu;

    for (int i = 0; i < MAX_GAMEPADS; i++) {
        if (m_GamepadState[i].mouseEmulationTimer != 0) {
            Session::get()->notifyMouseEmulationMode(false);
            stopPadMouse(&m_GamepadState[i]);
        }
#if !SDL_VERSION_ATLEAST(2, 0, 9)
        if (m_GamepadState[i].haptic != nullptr) {
            SDL_HapticClose(m_GamepadState[i].haptic);
        }
#endif
        if (m_GamepadState[i].controller != nullptr) {
            // The waveform worker may still touch the controller: join it first.
            if (m_GamepadState[i].hapticsAttached) DualSenseHaptics::detach(m_GamepadState[i].index);
            SDL_GameControllerClose(m_GamepadState[i].controller);
        }
    }

    SDL_RemoveTimer(m_LongPressTimer);
    SDL_RemoveTimer(m_LeftButtonReleaseTimer);
    SDL_RemoveTimer(m_RightButtonReleaseTimer);
    SDL_RemoveTimer(m_DragTimer);

#if !SDL_VERSION_ATLEAST(2, 0, 9)
    SDL_QuitSubSystem(SDL_INIT_HAPTIC);
    SDL_assert(!SDL_WasInit(SDL_INIT_HAPTIC));
#endif

    SDL_QuitSubSystem(SDL_INIT_GAMECONTROLLER);
    SDL_assert(!SDL_WasInit(SDL_INIT_GAMECONTROLLER));

    SDL_QuitSubSystem(SDL_INIT_JOYSTICK);
    SDL_assert(!SDL_WasInit(SDL_INIT_JOYSTICK));

    // Return background event handling to off
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "0");

    // Restore the ignored devices
    SDL_SetHint(SDL_HINT_GAMECONTROLLER_IGNORE_DEVICES, m_OldIgnoreDevices.toUtf8());
    SDL_SetHint(SDL_HINT_GAMECONTROLLER_IGNORE_DEVICES_EXCEPT, m_OldIgnoreDevicesExcept.toUtf8());

#ifdef STEAM_LINK
    // Hide SDL's cursor on Steam Link after quitting the stream.
    // FIXME: We should also do this for other situations where SDL
    // and Qt will draw their own mouse cursors like KMSDRM or RPi
    // video backends.
    SDL_ShowCursor(SDL_DISABLE);
#endif
}

void SdlInputHandler::setWindow(SDL_Window *window)
{
    m_Window = window;
}

void SdlInputHandler::notifyFocusLost()
{
    // Release mouse cursor when another window is activated (e.g. by using ALT+TAB).
    // This lets user to interact with our window's title bar and with the buttons in it.
    // Doing this while the window is full-screen breaks the transition out of FS
    // (desktop and exclusive), so we must check for that before releasing mouse capture.
    if (!(SDL_GetWindowFlags(m_Window) & SDL_WINDOW_FULLSCREEN) && !m_AbsoluteMouseMode) {
        setCaptureActive(false);
    }

    // Drop the keyboard grab while we lack focus — even in fullscreen, where the
    // mouse capture above is intentionally kept. This re-enables Alt+F4 and stops
    // the "locked out with dead shortcuts" state. Re-applied on focus gain.
    updateKeyboardGrabState();

    // Raise all keys that are currently pressed. If we don't do this, certain keys
    // used in shortcuts that cause focus loss (such as Alt+Tab) may get stuck down.
    raiseAllKeys();
}

void SdlInputHandler::notifyFocusGained()
{
    // Re-assert the keyboard grab now that we have focus again (it is released on
    // focus loss; see updateKeyboardGrabState). In fullscreen the capture is still
    // active, so this restores system-key capture after a transient focus blip.
    updateKeyboardGrabState();
}

bool SdlInputHandler::isCaptureActive()
{
    if (SDL_GetRelativeMouseMode()) {
        return true;
    }

    // Some platforms don't support SDL_SetRelativeMouseMode
    return m_FakeMouseCaptureActive;
}

void SdlInputHandler::updateKeyboardGrabState()
{
    if (m_CaptureSystemKeysMode == StreamingPreferences::CSK_OFF) {
        return;
    }

    bool shouldGrab = isCaptureActive();
    Uint32 windowFlags = SDL_GetWindowFlags(m_Window);

    // Never hold the keyboard grab (and the Alt+F4 block below) while we don't
    // actually have keyboard focus. In exclusive fullscreen we intentionally keep
    // the *mouse* capture across a focus loss to avoid breaking the FS transition
    // (see notifyFocusLost), but keeping the *keyboard* grab in that state would
    // leave the user locked out — no key events reach our shortcut handler, yet
    // the grab + disabled Alt+F4 persist, forcing a Task Manager kill. The grab is
    // re-applied from notifyFocusGained() once focus returns.
    if (!(windowFlags & SDL_WINDOW_INPUT_FOCUS)) {
        shouldGrab = false;
    }

    if (m_CaptureSystemKeysMode == StreamingPreferences::CSK_FULLSCREEN &&
            !(windowFlags & SDL_WINDOW_FULLSCREEN)) {
        // Ungrab if it's fullscreen only and we left fullscreen
        shouldGrab = false;
    }

    // Don't close the window on Alt+F4 when keyboard grab is enabled
    SDL_SetHint(SDL_HINT_WINDOWS_NO_CLOSE_ON_ALT_F4, shouldGrab ? "1" : "0");

#if SDL_VERSION_ATLEAST(2, 0, 15)
    // On SDL 2.0.15+, we can get keyboard-only grab on Win32, X11, and Wayland.
    // SDL 2.0.18 adds keyboard grab on macOS (if built with non-AppStore APIs).
    SDL_SetWindowKeyboardGrab(m_Window, shouldGrab ? SDL_TRUE : SDL_FALSE);
#endif

    m_KeyboardCaptureActive = shouldGrab;
}

bool SdlInputHandler::isSystemKeyCaptureActive()
{
    if (m_CaptureSystemKeysMode == StreamingPreferences::CSK_OFF) {
        return false;
    }

    if (m_Window == nullptr) {
        return false;
    }

    // NB: We used to check SDL_WINDOW_KEYBOARD_GRABBED here, but this isn't
    // always set when capture "fails" on SDL3, even though the user may have
    // configured the compositor to pass through system keys to us anyway.
    // See issues #1776 and #1900 for details.
    Uint32 windowFlags = SDL_GetWindowFlags(m_Window);
    if (!(windowFlags & SDL_WINDOW_INPUT_FOCUS) || !m_KeyboardCaptureActive) {
        return false;
    }

    if (m_CaptureSystemKeysMode == StreamingPreferences::CSK_FULLSCREEN &&
            !(windowFlags & SDL_WINDOW_FULLSCREEN)) {
        return false;
    }

    return true;
}

void SdlInputHandler::setStreamWindowHidden(bool hidden)
{
    m_StreamWindowHidden = hidden;

    // While the curtain is up the pad has to be polled even though nothing of ours holds the
    // focus — the Qt window does. Put the user's own setting back afterwards rather than
    // leaving it on, or alt-tabbing away mid-stream would keep driving the game.
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS,
                (hidden || m_BackgroundGamepad) ? "1" : "0");
}

void SdlInputHandler::setUnlockMode(bool on)
{
    m_UnlockMode = on;
}

void SdlInputHandler::setCaptureActive(bool active)
{
    if (active) {
        // If we're in relative mode, try to activate SDL's relative mouse mode
        if (m_AbsoluteMouseMode || SDL_SetRelativeMouseMode(SDL_TRUE) < 0) {
            // Relative mouse mode didn't work or was disabled, so we'll just hide the cursor
            SDL_ShowCursor(m_MouseCursorCapturedVisibilityState);
            m_FakeMouseCaptureActive = true;
        }

        // Synchronize the client and host cursor when activating absolute capture
        if (m_AbsoluteMouseMode) {
            int mouseX, mouseY;
            int windowX, windowY;

            // We have to use SDL_GetGlobalMouseState() because macOS may not reflect
            // the new position of the mouse when outside the window.
            SDL_GetGlobalMouseState(&mouseX, &mouseY);

            // Convert global mouse state to window-relative
            SDL_GetWindowPosition(m_Window, &windowX, &windowY);
            mouseX -= windowX;
            mouseY -= windowY;

            if (isMouseInVideoRegion(mouseX, mouseY)) {
                // Synthesize a mouse event to synchronize the cursor
                SDL_MouseMotionEvent motionEvent = {};
                motionEvent.type = SDL_MOUSEMOTION;
                motionEvent.timestamp = SDL_GetTicks();
                motionEvent.windowID = SDL_GetWindowID(m_Window);
                motionEvent.x = mouseX;
                motionEvent.y = mouseY;
                handleMouseMotionEvent(&motionEvent);
            }
        }
    }
    else {
        if (m_FakeMouseCaptureActive) {
            // Display the cursor again
            SDL_ShowCursor(SDL_ENABLE);
            m_FakeMouseCaptureActive = false;
        }
        else {
            SDL_SetRelativeMouseMode(SDL_FALSE);
        }
    }

    // Update mouse pointer region constraints
    updatePointerRegionLock();

    // Now update the keyboard grab
    updateKeyboardGrabState();
}

void SdlInputHandler::handleTouchFingerEvent(SDL_TouchFingerEvent* event)
{
#if SDL_VERSION_ATLEAST(2, 0, 10)
    if (SDL_GetTouchDeviceType(event->touchId) != SDL_TOUCH_DEVICE_DIRECT) {
        // Ignore anything that isn't a touchscreen. We may get callbacks
        // for trackpads, but we want to handle those in the mouse path.
        return;
    }
#elif defined(Q_OS_DARWIN)
    // SDL2 sends touch events from trackpads by default on
    // macOS. This totally screws our actual mouse handling,
    // so we must explicitly ignore touch events on macOS
    // until SDL 2.0.10 where we have SDL_GetTouchDeviceType()
    // to tell them apart.
    return;
#endif

    if (m_AbsoluteTouchMode) {
        handleAbsoluteFingerEvent(event);
    }
    else {
        handleRelativeFingerEvent(event);
    }
}
