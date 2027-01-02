import QtQuick 2.15
import QtQuick.Controls 2.15
import SdlGamepadKeyNavigation 1.0

/*
 * The bitrate's slider: Settings, the profiles and a game's page (9.5.0). It is ThemedSlider with the
 * keys worked out in one place — each page had its own, and when the profiles and the game's page were
 * rebuilt in 8.8.0 theirs lost the acceleration: crossing PyroWave's scale took half a minute.
 *
 * ◀ ▶ moves by one `step`. Held, it goes on and speeds up to twenty steps at a time, always landing on
 * round figures. The same from the keyboard, the D-pad and the left stick.
 *
 * ⚠️ The value moves through increase() and decrease(), never by writing to it: the pages bind it, and
 * an assignment would cut the binding.
 */
ThemedSlider {
    id: control

    property real step: 500

    // Moved by the keys. Dragging says so through moved(), as in any Slider.
    signal edited()

    property real _jump: 0
    property int _dir: 0
    property int _ticks: 0

    stepSize: _jump > 0 ? _jump : step
    snapMode: Slider.SnapAlways

    // To the next multiple of `size` in the direction held.
    function _go(size) {
        var at = value / size
        var target = _dir > 0 ? (Math.floor(at + 1e-6) + 1) * size : (Math.ceil(at - 1e-6) - 1) * size
        _jump = Math.abs(Math.max(from, Math.min(to, target)) - value)
        if (_jump < 1) { _jump = 0; return }
        if (_dir > 0) increase()
        else decrease()
        _jump = 0
        edited()
    }
    function _stop() { hold.stop(); _dir = 0 }

    Timer {
        id: hold
        interval: 60
        repeat: true
        onTriggered: {
            // The first five pass: a tap is one step, however slow the thumb.
            if (++control._ticks <= 0) return
            var r = 1 + Math.floor(control._ticks / 4)
            control._go(control.step * (r >= 15 ? 20 : r >= 7 ? 10 : r >= 4 ? 4 : r >= 2 ? 2 : 1))
        }
    }

    Keys.onPressed: function(event) {
        if (event.key !== Qt.Key_Left && event.key !== Qt.Key_Right) return
        event.accepted = true
        var dir = event.key === Qt.Key_Left ? -1 : 1
        // The stick sends a press and a release at every step: those after the first are the hold.
        if (event.isAutoRepeat || (hold.running && dir === _dir)) return
        _dir = dir
        _ticks = -5
        _go(step)
        hold.restart()
    }
    Keys.onReleased: function(event) {
        if (event.key !== Qt.Key_Left && event.key !== Qt.Key_Right) return
        event.accepted = true
        if (!event.isAutoRepeat && SdlGamepadKeyNavigation.leftStickX === 0) _stop()
    }
    Connections {
        target: SdlGamepadKeyNavigation
        function onLeftStickXChanged() { if (SdlGamepadKeyNavigation.leftStickX === 0) control._stop() }
    }

    // A release that will not come.
    onActiveFocusChanged: if (!activeFocus) _stop()
    onEnabledChanged: if (!enabled) _stop()
    readonly property bool _windowActive: Window.active
    on_WindowActiveChanged: if (!_windowActive) _stop()
}
