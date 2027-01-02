import Theme 1.0
import QtQuick 2.9
import QtQuick.Controls 2.2
import QtQuick.Window 2.2
import QtQuick.Controls.Material 2.2

import ComputerManager 1.0
import StreamingPreferences 1.0
import SystemProperties 1.0
import SdlGamepadKeyNavigation 1.0
import SignInLaunch 1.0
import WindowChrome 1.0
import UiSound 1.0

ApplicationWindow {
    property bool pollingActive: false

    // Debounce after a stream session pops: drops stale gamepad/keyboard
    // events that survive the StreamSegue and would otherwise re-trigger an
    // immediate resume on the focused running app.
    property bool _streamJustEnded: false
    Timer {
        id: _streamEndDebounceTimer
        interval: 3000
        onTriggered: window._streamJustEnded = false
    }
    function markStreamJustEnded() {
        window._streamJustEnded = true
        window._streamLaunching = false
        _streamEndDebounceTimer.restart()
    }

    // Guard against a queued second launch when the user double-taps A:
    // Session::start() in C++ serialises via a semaphore, so the second
    // create+push would auto-fire when the first session ends, looking
    // exactly like an unwanted auto-resume.
    property bool _streamLaunching: false
    Timer {
        id: _streamLaunchTimer
        interval: 5000
        onTriggered: window._streamLaunching = false
    }
    function markStreamLaunching() {
        window._streamLaunching = true
        _streamLaunchTimer.restart()
    }

    // Single quit funnel. Closing the window while it is in fullscreen tears
    // down the D3D11 swapchain in independent-flip/MPO state, which can hang
    // the GPU/display on AMD and NVIDIA (whole-system freeze, no crash dump
    // because no CPU exception is raised). Leaving fullscreen first puts the
    // swapchain back into a plain windowed state, so its destruction at exit
    // is benign. Qt.callLater defers the actual quit by one event-loop tick so
    // the windowed transition is applied before teardown begins.
    property bool _quitting: false
    function quitApp() {
        if (_quitting) return
        _quitting = true
        if (window.visibility === Window.FullScreen)
            window.showNormal()
        Qt.callLater(Qt.quit)
    }

    // Alt+F4 / window close button. Don't let Qt destroy the fullscreen window
    // directly — bounce through quitApp() so we drop out of fullscreen first.
    onClosing: function(close) {
        if (!_quitting && window.visibility === Window.FullScreen) {
            close.accepted = false
            quitApp()
        }
    }

    // Hiding and re-showing the window around a stream session is not symmetric under a shell
    // that hands out exclusive full screen — the Xbox full screen experience on handhelds. The
    // stream window takes that slot for the length of the session and the Qt window's
    // composition binding does not survive it: on return Qt keeps presenting at full rate,
    // exposed, foreground, not cloaked and correctly sized, while nothing reaches the display.
    // It reads as a grey page with perfectly clean logs. That binding belongs to the HWND,
    // which is why show(), raise(), requestActivate() and leaving and re-entering full screen
    // all change nothing — every one of them keeps the same HWND. Rebuilding the native window
    // is what fixes it; measured on an Ally, 03/08/2026. Full-screen path only.
    //
    // NB: showNormal() + showFullScreen() below was called redundant here, on the grounds
    // that recreateNativeWindow() re-applied the visibility itself. ⚠️ That call is gone in
    // this build, so the pair is no longer redundant on that reasoning — it is now the only
    // thing putting the window back into full screen, and it stays.
    //
    // (Measured separately on 29/08: after visible=false → visible=true the window already
    // reports FullScreen, so the pair may still be redundant for a different reason. Not
    // acted on — that measurement was taken on a normal desktop, not under the Xbox shell,
    // which is the only place any of this matters.)
    property int _preStreamVisibility: Window.Windowed

    /*
     * ⚠️ THE ANSWER, 01/09/2026. The diagnostic build that stood here tried curing the grey
     * screen with graphics persistence alone — releasing the window's graphics resources,
     * swap chain included, without touching the HWND — on the theory that the 5.0.0 note
     * ("only a new HWND gets a new swap chain and a fresh binding") had fused two things
     * that nobody had separated.
     *
     * Tested on the Ally, under the Xbox full screen experience, from the installed build:
     * the grey screen came back, identical. And the mechanism itself was not at fault — it
     * had been measured working beforehand (sceneGraphInvalidated 5/5 on hide with
     * persistence off, 0/5 with Qt's default). So the resources are genuinely released and
     * rebuilt, and it changes nothing.
     *
     * That separates the two halves and names the guilty one: what does not survive the
     * shell taking exclusive full screen is bound to the HWND, not to the graphics
     * resources. The demolition stays.
     *
     * setGraphicsPersistence() was written and measured for that experiment and removed in
     * the same release: it had no callers left, and a Qt call kept "in case" is a call
     * nobody can date. It is in the 5.5.0 history if the idea is ever worth reopening.
     *
     * And it no longer runs everywhere. It used to fire on EVERY full-screen exit, including
     * on ordinary desktops where the grey screen never happens. It is now gated on
     * isGamingPostureDevice: this machine is set up for the Xbox experience.
     *
     * ⚠️ Do NOT read this as a fix for the exit trouble on issue #11 — an earlier version of
     * this comment did, and it was wrong twice over. That issue reports a freeze at the START
     * of a stream, and the separate exit symptom @Soladus describes ("the GUI stays in full
     * screen and doesn't switch to windowed") turned up on a 4.5.1 rebuild, which does not
     * contain recreateNativeWindow at all — checked against the tag. Whatever the exit
     * trouble is, this is not the thing causing it.
     *
     * ⚠️ That gate is per DEVICE, not per session, because four measured cases showed the two
     * shells are indistinguishable from inside the process — see the note on the property in
     * systemproperties.h. So on a handheld the rebuild also runs in desktop mode. That is the
     * deliberate direction of the error: a hitch where it was not needed, never a grey screen
     * where it was.
     */
    function hideForStream() {
        _preStreamVisibility = window.visibility
        window.visible = false
    }

    function restoreAfterStream() {
        window.visible = true

        if (_preStreamVisibility === Window.FullScreen) {
            // Full-screen path only: this is the only path where the binding is lost.
            if (SystemProperties.isGamingPostureDevice) {
                SystemProperties.recreateNativeWindow()
            }

            window.showNormal()
            // Deferred by one event-loop tick on purpose: applied in the same tick, Qt
            // coalesces the two state changes into one.
            Qt.callLater(function() {
                window.showFullScreen()
            })
        }

        // 8.6.1 (#52): then look that the window really is back as it was, and put it back if
        // not. On a handheld the rebuild above leaves a normal-state rect sized for Windows' own
        // caption, which this app's frameless window turns into a shifted page if the window
        // ever stays there — see WindowChrome::settle. Every mode, not only full screen: the
        // report says maximized too.
        WindowChrome.settle(_preStreamVisibility)
    }

    id: window
    width: 1280
    height: 720
    minimumWidth: 1280
    minimumHeight: 720
    title: "StreamLight"
    font.family: Theme.family

    // ── Embedded UI fonts (matches StreamTweak) ───────────────────────────────
    FontLoader { source: "qrc:/res/fonts/DMSans-Regular.ttf" }
    FontLoader { source: "qrc:/res/fonts/DMSans-Medium.ttf" }
    FontLoader { source: "qrc:/res/fonts/DMSans-SemiBold.ttf" }
    FontLoader { source: "qrc:/res/fonts/JetBrainsMono-Regular.ttf" }
    FontLoader { source: "qrc:/res/fonts/JetBrainsMono-Medium.ttf" }

    /*
     * ── The palette that used to be declared here ─────────────────────────────
     *
     * Twenty tokens — clrBg, clrBg1…clrBg3, clrBorder, clrText, clrTextDim, clrGreen and the
     * rest — plus a monoFont. Every one of them was read ZERO times, in this file and in every
     * other. They were the original design system, and Theme replaced them; what was left was
     * the definition without a single caller.
     *
     * ⚠️ They did real damage while sitting here doing nothing. AppShell carried seven of them
     * copied out by hand, with a comment saying they were "mirrored from main.qml"; Settings
     * carried the same seven again as _bg2/_border/_text/_textDim/_textMut. So the app had
     * three parallel vocabularies for one palette, and only one of them — Theme — was the one
     * a user's accent could reach. This block was the thing they were all mirroring, and it
     * had already stopped being used.
     *
     * The palette is theme.h. There is no second copy of it anywhere now; keep it that way.
     */

    /*
     * Material's accent, pushed onto the WINDOW.
     *
     * ⚠️ This function has to live here, on the root, and every caller has to go through it.
     * `Material.accent` is an attached property, and which object it attaches to is decided
     * by the *scope* of the code doing the assignment — so the same line written inside a
     * `Connections` block attaches to the Connections object, which is not in the item tree
     * and propagates to nothing. It fails completely silently: the assignment succeeds, the
     * theme never hears about it.
     *
     * That is exactly what happened. Everything the app paints itself followed the new accent
     * while everything the Material style paints — the switches, the TabBar indicator, the
     * sliders — kept the colour the app had started with. Note the TabBar case in particular:
     * the underline under the current tab is drawn by Material's own contentItem
     * (`color: control.Material.accentColor`), not by the per-tab background this app
     * overrides, which is why overriding the backgrounds did not cover it.
     */
    function applyAccentToMaterial() {
        // ink, not accent (7.0.0): what Material paints with it — the tab underline, switches,
        // sliders — are lines on a card, and in Light the raw accent can vanish on white.
        Material.accent = Theme.ink
        Material.primary = Theme.ink
        Material.theme = Theme.light ? Material.Light : Material.Dark
        Material.background = Theme.ground
        // 8.3.0 (#48): what Windows still draws of the frame — the border, the window menu —
        // follows the app's theme instead of Windows'.
        Qt.styleHints.colorScheme = Theme.light ? Qt.ColorScheme.Light : Qt.ColorScheme.Dark
    }

    // This function runs prior to creation of the initial StackView item
    function doEarlyInit() {
        // Background and Dark/Light are set with the accent now (7.0.0), so that a theme
        // change reaches Material through the same one place.
        window.applyAccentToMaterial()

        SdlGamepadKeyNavigation.enable()
    }

    // Re-assigned rather than bound: attached properties set from a function are a one-time
    // copy that never hears about a later change.
    Connections {
        target: Theme
        function onChanged() { window.applyAccentToMaterial() }
    }

    // Minimize, maximize and close on the app's floor, with no title bar under them (8.3.0, #48).
    CaptionButtons {
        // The page behind them: AppShell's own flag at the base of the stack; above it only the
        // curtains, dark — except the PIN pad on the pale Nebbia of Light (StreamSegue.captionOnDark).
        onDark: {
            if (stackView.depth > 1) {
                var top = stackView.currentItem
                return !(top && top.captionOnDark === false)
            }
            var shell = stackView.depth > 0 ? stackView.get(0) : null
            return !shell || shell._onStage !== false
        }
    }

    Component.onCompleted: {
        // Before the window is shown: from here on Windows' caption belongs to the page.
        WindowChrome.attach(window)

        // Honor the GUI mode preference (default on first launch: maximised).
        if (SystemProperties.hasDesktopEnvironment) {
            if (StreamingPreferences.uiDisplayMode === StreamingPreferences.UI_MAXIMIZED) {
                window.showMaximized()
            } else if (StreamingPreferences.uiDisplayMode === StreamingPreferences.UI_FULLSCREEN) {
                window.showFullScreen()
            } else {
                window.show()
            }
        } else {
            window.showFullScreen()
        }

        // Display any modal dialogs for configuration warnings
        if (runConfigChecks) {
            // (The "wrong architecture" prompt that opened here on an ARM64 machine was removed
            //  in 6.3.1. It told the user to download the ARM64 build and opened Moonlight's
            //  release page: StreamLight publishes an x64 installer only, so the build it named
            //  does not exist and the page it opened was another product's.)

            // Hardware acceleration and unmapped gamepads are checked asynchronously
            SystemProperties.hasHardwareAccelerationChanged.connect(hasHardwareAccelerationChanged)
            SystemProperties.unmappedGamepadsChanged.connect(hasUnmappedGamepadsChanged)
            SystemProperties.startAsyncLoad()
        }

        // Drive the activeFocus chain all the way down to the gamepad-driven
        // grid AFTER the window is shown and the StackView has its initial
        // item. Using Qt.callLater avoids a race with Loader instantiation.
        Qt.callLater(function() {
            stackView.forceActiveFocus()
            var top = stackView.currentItem
            if (top && top.forceActiveFocus) top.forceActiveFocus()
        })
    }

    function hasHardwareAccelerationChanged() {
        if (!SystemProperties.hasHardwareAcceleration && StreamingPreferences.videoDecoderSelection !== StreamingPreferences.VDS_FORCE_SOFTWARE) {
            // (S53: the XWayland dialog went — StreamLight ships for Windows only.)
            noHwDecoderDialog.open()
        }
    }

    function hasUnmappedGamepadsChanged() {
        if (SystemProperties.unmappedGamepads) {
            unmappedGamepadDialog.unmappedGamepads = SystemProperties.unmappedGamepads
            unmappedGamepadDialog.open()
        }
    }

    function goBack() {
        stackView.pop()
    }

    StackView {
        id: stackView
        // Found by name at exit, to take its pages down while the window is whole (main.cpp, S54).
        objectName: "pageStack"
        anchors.fill: parent
        focus: true

        // ── Transitions (7.0.0) ──────────────────────────────────────────────
        // Above AppShell this stack only ever holds the curtains — launch, quit, the CLI ones —
        // and they make their own entrance: the page underneath fades to black, then the curtain
        // rises out of it. A push therefore only keeps that page up for as long as the curtain
        // asks. ⚠️ Read from this property and not from currentItem: the curtain sets it when it
        // is CREATED, i.e. before the push, so nothing depends on whether the StackView has
        // switched currentItem by the time the transition starts.
        property int entranceHoldMs: 0

        pushEnter: Transition {}
        pushExit: Transition {
            PauseAnimation { duration: stackView.entranceHoldMs }
        }
        // Leaving a curtain fades it away over the page it returns to.
        popEnter: Transition {}
        popExit: Transition {
            NumberAnimation {
                property: "opacity"; from: 1; to: 0
                duration: Theme.reduceAnimations ? 0 : 450
                easing.type: Easing.OutCubic
            }
        }
        // One curtain replacing another — a retry, new settings, the next game after a quit —
        // cross-fades in place.
        replaceEnter: Transition {
            NumberAnimation {
                property: "opacity"; from: 0; to: 1
                duration: Theme.reduceAnimations ? 0 : 350
                easing.type: Easing.OutCubic
            }
        }
        replaceExit: Transition {
            NumberAnimation {
                property: "opacity"; from: 1; to: 0
                duration: Theme.reduceAnimations ? 0 : 350
                easing.type: Easing.OutCubic
            }
        }

        Component.onCompleted: {
            // Perform our early initialization before constructing the
            // initial view and pushing it to the StackView.
            doEarlyInit()

            // AppShell is always the base; CLI modes layer their segue on top.
            push("qrc:/gui/AppShell.qml")
            if (initialView && initialView.length > 0) {
                push(initialView)
            }
        }

        onCurrentItemChanged: {
            // The interface is silent while a curtain is on top (G2 D8). ⚠️ Asked of the screen that is
            // on top, not set and cleared by the curtains: a curtain is pushed as an object, which the
            // stack does not destroy when it is popped, and the silence it was to lift as it went away
            // stayed on after every stream until 9.5.0.
            UiSound.hushed = !!currentItem && currentItem.hushesSounds === true

            // Ensure focus travels to the next view when going back
            if (currentItem) {
                currentItem.forceActiveFocus()
            }
        }

        Keys.onEscapePressed: {
            if (depth > 1) {
                goBack()
            }
            else {
                quitConfirmationDialog.open()
            }
        }

        Keys.onBackPressed: {
            if (depth > 1) {
                goBack()
            }
            else {
                quitConfirmationDialog.open()
            }
        }

        // ⚠️ No Keys.onMenuPressed (8.0.0). Moonlight opened Settings on an X nobody took, so X
        // opened Settings wherever a page has no use for it (the StreamTweak section) and no
        // prompt said so. Settings is Y, below — the one the status bar prints.

        // This is a keypress we've reserved for letting the
        // SdlGamepadKeyNavigation object tell us to show settings
        // when Menu is consumed by a focused control.
        Keys.onHangupPressed: {
            var item = stackView.currentItem
            if (item && item.openSettings) item.openSettings()
        }
    }

    // This timer keeps us polling for 5 minutes of inactivity
    // to allow the user to work with Moonlight on a second display
    // while dealing with configuration issues. This will ensure
    // machines come online even if the input focus isn't on Moonlight.
    Timer {
        id: inactivityTimer
        interval: 5 * 60000
        onTriggered: {
            if (!active && pollingActive) {
                ComputerManager.stopPollingAsync()
                pollingActive = false
            }
        }
    }

    onVisibleChanged: {
        // When we become invisible while streaming is going on,
        // stop polling immediately.
        if (!visible) {
            inactivityTimer.stop()

            if (pollingActive) {
                ComputerManager.stopPollingAsync()
                pollingActive = false
            }
        }
        else if (active) {
            // When we become visible and active again, start polling
            inactivityTimer.stop()

            // Restart polling if it was stopped
            if (!pollingActive && !SignInLaunch.holding) {
                ComputerManager.startPolling()
                pollingActive = true
            }
        }

        // Poll for gamepad input only when the window is in focus
        SdlGamepadKeyNavigation.notifyWindowFocus(visible && active)
    }

    // 8.2.0: started at sign-in, polling waits for the user to pick StreamLight — a host whose
    // NIC wakes on any directed packet would otherwise be woken for someone going to the desktop.
    Connections {
        target: SignInLaunch
        function onHoldingChanged() {
            if (!SignInLaunch.holding && window.visible && window.active && !window.pollingActive) {
                ComputerManager.startPolling()
                window.pollingActive = true
            }
        }
    }

    onActiveChanged: {
        if (active) {
            // Stop the inactivity timer
            inactivityTimer.stop()

            // Restart polling if it was stopped
            if (!pollingActive && !SignInLaunch.holding) {
                ComputerManager.startPolling()
                pollingActive = true
            }
        }
        else {
            // Start the inactivity timer to stop polling
            // if focus does not return within a few minutes.
            inactivityTimer.restart()
        }

        // Poll for gamepad input only when the window is in focus
        SdlGamepadKeyNavigation.notifyWindowFocus(visible && active)
    }

    // Keyboard shortcuts preserved from the old toolbar
    Shortcut {
        sequence: StandardKey.Preferences
        onActivated: {
            var item = stackView.currentItem
            if (item && item.openSettings) item.openSettings()
        }
    }

    // sequences, not sequence: since Qt 6.12 New and HelpContents carry a second binding (the
    // dedicated New and Help keys), and sequence binds only the first and warns about the rest.
    Shortcut {
        sequences: [ StandardKey.New ]
        onActivated: {
            var item = stackView.currentItem
            if (item && item.openAddPc) item.openAddPc()
        }
    }

    Shortcut {
        sequences: [ StandardKey.HelpContents ]
        enabled: SystemProperties.hasBrowser
        onActivated: Qt.openUrlExternally("https://github.com/moonlight-stream/moonlight-docs/wiki/Setup-Guide")
    }

    // S53 (Marcello, 09/12/2026): the two start-up warnings as the app's error (S20) — what did not
    // work as the title, what happened in red, what to do in grey; Moonlight's Help links gone.
    ErrorMessageDialog {
        id: noHwDecoderDialog
        headerText: qsTr("No hardware video decoder")
        resultText: qsTr("This device decodes video in software")
        text: qsTr("Streams may stutter · update the graphics driver")
    }

    ErrorMessageDialog {
        id: unmappedGamepadDialog
        headerText: qsTr("Controller not recognised")
        property string unmappedGamepads : ""
        resultText: qsTr("No button mapping for %1").arg(unmappedGamepads.trim().split("\n").join(", "))
        text: qsTr("Its buttons may be wrong while streaming")
    }

    // This dialog appears when quitting via keyboard or gamepad button. The title and the verb
    // say it all (S53): no sentence under them.
    NavigableMessageDialog {
        id: quitConfirmationDialog
        headerText: qsTr("Quit StreamLight")
        standardButtons: Dialog.Ok | Dialog.Cancel
        acceptText: qsTr("Quit")
        // For keyboard/gamepad navigation
        onAccepted: quitApp()
    }

    // HACK: This belongs in StreamSegue but keeping a dialog around after the parent
    // dies can trigger bugs in Qt 5.12 that cause the app to crash. For now, we will
    // host this dialog in a QML component that is never destroyed.
    //
    // To repro: Start a stream, cut the network connection to trigger the "Connection
    // terminated" dialog, wait until the app grid times out back to the PC grid, then
    // try to dismiss the dialog.
    ErrorMessageDialog {
        id: streamSegueErrorDialog
        // S49: StreamSegue sets the title for each case (_setError); this one is only a fallback.
        headerText: qsTr("The stream stopped")

        property bool quitAfter: false

        onClosed: {
            if (quitAfter) {
                quitApp()
            }

            // StreamSegue assumes its dialog will be re-created each time we
            // start streaming, so fake it by wiping out the text each time.
            text = ""
            resultText = ""
            headerText = qsTr("The stream stopped")
        }
    }

}
