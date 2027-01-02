#pragma once

#include "settings/streamingpreferences.h"
#include "SDL_compat.h"

/*
 * The Quick menu (9.2.0, issue #58, §122.3): a wheel of eight Windows commands sent to the host as
 * keys, for a player with only a pad. Opened by LB+RB and the D-pad away from the Card's corner;
 * while it is open the RIGHT STICK chooses — leaning it towards a tile picks that tile, letting it
 * go keeps the choice — and A sends the keys and closes, B closes. The D-pad points too, at the
 * four tiles straight up, right, down and left.
 *
 * Driven by SdlInputHandler like the Stream Settings panel: while open, the pad's buttons and its
 * right stick drive this and do not reach the host. Painted by OverlayManager::buildWheelSurface.
 *
 * ⚠️ Windows only, by decision (Marcello, 12/12/2026): no StreamLight actions, no keys of the
 * user's own. Ctrl+Alt+Del cannot be sent at all — Windows ignores it from simulated input.
 */
class QuickMenuOverlay
{
public:
    QuickMenuOverlay() = default;
    // A stream that ends with the menu open must not leave the next one's pointer held.
    ~QuickMenuOverlay();

    bool isActive() const { return m_Active; }

    // Whether a Quick menu is open, for the mouse emulation timer (its own SDL thread): while it
    // is, the sticks belong to the wheel and the host's pointer must not move.
    static bool anyOpen();

    // `pad` is the controller that opened it: with the glyph set on Auto, the prompts are drawn
    // for its family. Null = Xbox.
    void open(SDL_GameController* pad);
    void close();

    // The right stick, as SDL reports it (y grows downwards). Past the dead zone it picks the
    // tile it leans towards; back inside it, nothing changes.
    void pointStick(int x, int y);
    // The D-pad: 0 up, 1 right, 2 down, 3 left.
    void pointDpad(int direction);
    // Moves the selection around the wheel by delta steps (all 8 items).
    void step(int delta);
    // A: the chosen command's keys to the host, then closed.
    void send();

    // Win + Ctrl + O, Windows' classic On-Screen Keyboard on and off: mouse control's View button
    // on a host that cannot open the touch one (Session::toggleHostKeyboard, 9.3.0). Not on the
    // wheel: without mouse control nothing could press its keys.
    static void sendKeyboardToggle();

private:
    void pick(int index);
    void render();

    bool m_Active = false;
    int m_Selected = 0;
    StreamingPreferences::GlyphSet m_Glyphs = StreamingPreferences::GS_XBOX;
};
