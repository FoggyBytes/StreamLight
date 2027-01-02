#pragma once

#include <QObject>
#include <QQmlEngine>
#include <QSettings>
#include <QVariantList>
#include <QVariantMap>

// Central store for user-configurable shortcuts (keyboard hotkeys + gamepad
// button combos). Exposed as a QML singleton for the Settings UI and read by
// SdlInputHandler at session start. Bindings persist in QSettings under the
// "shortcuts/" group so they survive across the build-wiped dev deploy dir
// (registry-backed, same as StreamingPreferences).
//
// The keyboard action ids below MUST stay in the same order/count as
// SdlInputHandler::KeyCombo — the handler indexes its combo table by these.
class ShortcutManager : public QObject
{
    Q_OBJECT

public:
    static ShortcutManager* get(QQmlEngine* qmlEngine = nullptr);

    enum KbAction {
        KB_QUIT,
        KB_UNGRAB,
        KB_FULLSCREEN,
        KB_STATS,
        KB_MOUSEMODE,
        KB_CURSORHIDE,
        KB_MINIMIZE,
        KB_PASTE,
        KB_POINTERLOCK,
        KB_STREAM_SETTINGS,
        // Appended, never inserted: stored bindings are keyed by this number ("kb<N>_").
        // The Settings list shows it right under Quit session — see s_KbOrder.
        KB_PAUSE,
        // 9.2.0: the Bar on its own key (Ctrl+Alt+Shift+B). KB_STATS is the Card's since then.
        KB_BAR,
        // 9.5.0: mute and unmute the microphone shared with the host (Ctrl+Alt+Shift+N).
        KB_MIC,
        KB_COUNT
    };
    Q_ENUM(KbAction)

    // Modifier bitmask used in stored bindings and the QML capture dialog. These
    // are translated to SDL KMOD_* presence checks inside SdlInputHandler.
    // NB: the SMOD_ prefix avoids colliding with winuser.h's MOD_ALT / MOD_SHIFT
    // RegisterHotKey macros.
    enum Modifier {
        SMOD_CTRL  = 0x01,
        SMOD_ALT   = 0x02,
        SMOD_SHIFT = 0x04,
        SMOD_GUI   = 0x08
    };
    Q_ENUM(Modifier)

    /*
     * 9.2.0 (§122): the four surfaces of the stream on LB+RB and the D-pad — ↑ the Bar, ↓ Stream
     * settings, and towards the Card's corner the Card, the other way the Quick menu. PAD_STATS is
     * the Card's since then (it used to show whichever of Card and Bar Settings had picked).
     * Appended, never inserted: stored bindings are keyed by this number ("pad<N>_").
     */
    enum PadAction {
        PAD_QUIT,
        PAD_STATS,          // the Card
        PAD_STREAM_SETTINGS,
        PAD_PAUSE,          // appended for the same reason as KB_PAUSE
        PAD_BAR,
        PAD_QUICK_MENU,
        PAD_MIC,            // 9.5.0
        PAD_COUNT
    };
    Q_ENUM(PadAction)

    // --- C++ side (read by SdlInputHandler, no singleton needed) ---
    struct KbBinding {
        int modifiers;   // Modifier bitmask
        int sdlKeycode;  // SDLK_*
        int sdlScancode; // SDL_SCANCODE_*
        bool enabled;
    };
    struct PadBinding {
        // OR of Limelight *_FLAG values — the EFFECTIVE one: for the Card and the Quick menu
        // while they follow the Card's corner, the side worked out from Settings → Overlay.
        int buttonMask;
        // 9.1.0: the Off/On of Settings → Shortcuts. Off keeps buttonMask, so On brings the
        // same combination back; the session reads an Off combo as 0 (SdlInputHandler).
        bool enabled;
        // 9.2.0: the Card and the Quick menu, while on their default, take the D-pad towards the
        // Card's corner and the other way (Marcello, 12/12/2026). A rebound one stops following,
        // Reset makes it follow again.
        bool follows;
    };
    static KbBinding  loadKb(int action);
    static PadBinding loadPad(int action);

    // For the stream's notices: the keys in words ("Ctrl + Alt + Shift + N"), the pad's buttons as
    // their Limelight flags, in the order Settings shows them. Empty when the shortcut is Off.
    static QString keyboardText(int action);
    static QList<int> gamepadButtons(int action);

    // --- QML model accessors (Settings UI) ---
    Q_INVOKABLE QVariantList keyboardModel();
    Q_INVOKABLE QVariantList gamepadModel();

    Q_INVOKABLE static QString modifierLabel(int modifiers);
    // Decompose a button mask into [{ key, label }] for chip rendering.
    Q_INVOKABLE QVariantList describeGamepadMask(int mask);
    // Full catalogue of bindable digital buttons [{ flag, key, label, system }]
    // for the gamepad combo picker.
    Q_INVOKABLE QVariantList gamepadButtonCatalog();
    // Translate a captured key to SDL codes + a display label. qtKey resolves
    // layout-stable keys (letters/F-keys/arrows/nav); nativeScanCode is the
    // fallback for digits/punctuation, which Shift mutates into layout-dependent
    // symbol Qt keys. Returns { ok, sdlKey, sdlScan, label }.
    Q_INVOKABLE QVariantMap translateQtKey(int qtKey, int nativeScanCode);
    // A pad combo must hold at least one "system" button (Start/Select/LB/RB/
    // Guide) so it never collides with ordinary gameplay input.
    Q_INVOKABLE bool gamepadMaskIsSafe(int mask);

    Q_INVOKABLE void setKeyboardBinding(int action, int modifiers, int sdlKey, int sdlScan, const QString& label);
    Q_INVOKABLE void resetKeyboard(int action);
    // Returns the action id this binding would collide with, or -1 if free.
    Q_INVOKABLE int  keyboardConflict(int action, int modifiers, int sdlKey, int sdlScan);

    Q_INVOKABLE void setGamepadBinding(int action, int buttonMask);
    Q_INVOKABLE void resetGamepad(int action);
    Q_INVOKABLE int  gamepadConflict(int action, int buttonMask);

    /*
     * 9.1.0, from PR #61 (@JorgeBoscan) — an Off/On per shortcut instead of its Clear button.
     * Off stops the shortcut and keeps its combination; Rebind leaves the state alone, Reset
     * turns it back on. Returns false, and changes nothing, when the row is Quit or Pause and
     * the other of the two is already off on the same device: they are the way out of a
     * stream, so one of them always stays on. shortcutsChanged is emitted either way, so the
     * Settings rows are rebuilt on the stored state.
     */
    Q_INVOKABLE bool setKeyboardEnabled(int action, bool enabled);
    Q_INVOKABLE bool setGamepadEnabled(int action, bool enabled);

    Q_INVOKABLE void resetAll();

    /*
     * 9.2.0: one pad shortcut as Settings → Overlay shows it beside its surface —
     * { enabled, buttons: [{key, label}] } on the effective combination. Read with
     * `revision` in the binding, so the chips follow a rebind and a move of the Card.
     */
    Q_INVOKABLE QVariantMap padShortcut(int action);
    Q_PROPERTY(int revision READ revision NOTIFY shortcutsChanged)
    int revision() const { return m_Revision; }

signals:
    void shortcutsChanged();

private:
    explicit ShortcutManager(QQmlEngine* qmlEngine);

    // 9.2.0: the stored bindings of 9.1.x carried onto the D-pad combinations once (§122.2).
    static void migrateOnce();
    static void giveMicrophoneAPlace(QSettings& settings);
    // The D-pad side a following Card / Quick menu takes now.
    static int followMask(int action);
    static bool canFollow(int action) { return action == PAD_STATS || action == PAD_QUICK_MENU; }

    QQmlEngine* m_QmlEngine;
    int m_Revision = 0;
};
