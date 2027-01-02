#pragma once

#include <QList>
#include <QSize>
#include <QString>
#include <QVector>
#include "settings/streamingpreferences.h"
#include "SDL_compat.h"

// In-stream "Stream Settings" overlay (4.4.0): a navigable panel over the live video
// that lets the user change resolution / fps / bitrate / HDR / frame pacing while
// streaming. Changes are applied host-agnostically by a resume reconnect
// (Session::requestReconfigure), so a brief "blip" applies the whole batch. Driven
// entirely by SdlInputHandler (keyboard + controller). Since 8.3.0 it is a row of tiles
// at the bottom centre, painted by OverlayManager::buildPanelSurface from the
// OverlayPanel that render() fills: ◀▶ pick a tile, ▲▼ change its value.
//
// Frame pacing is set at decoder/renderer init, so it rides the same reconnect
// as the other rows rather than changing live. It is shown read-only (greyed, with a
// padlock) when V-Sync is off, since the decoder ignores the mode entirely in that case,
// and while VRR paces the session.
//
// 8.4.0: a sixth tile, Mouse control (Settings → Input → Mouse control with controller), at the
// far right. It is an input setting, so it applies at once through the input handler that owns
// this panel — no reconnect — and Save writes it to the global preference, the only place it lives.
//
// 9.5.0: a seventh, Microphone (issue #68). ▲▼ acts at once, on the Session: a mute cannot wait for
// Apply. So it is never counted as a change, and Cancel does not undo it.
class SdlInputHandler;

class StreamSettingsOverlay
{
public:
    StreamSettingsOverlay(StreamingPreferences* prefs, SdlInputHandler* input);

    bool isActive() const { return m_Active; }

    // The family of a pad's buttons, and the resource of one of its glyphs ('s' south / confirm,
    // 'e' east / cancel, 'n' north / save, 'r' the right stick pushed any way, 'v' View, 'm' Start).
    // 9.2.0: shared with the Quick menu, 9.3.0 with Mouse control's notice, so all prompts match.
    static StreamingPreferences::GlyphSet glyphsFor(SDL_GameController* pad);
    static QString padIcon(StreamingPreferences::GlyphSet gs, char pos);

    // Any button a shortcut can hold, by its Limelight flag (9.5.0).
    static QString buttonIcon(StreamingPreferences::GlyphSet gs, int flag);

    // Seed from current prefs, show the panel. `pad` is the controller that opened it (or the
    // first connected one, from the keyboard): with the glyph set on Auto, the prompts are drawn
    // for that pad's family, as the app does outside the stream. Null = Xbox.
    void open(SDL_GameController* pad = nullptr);
    void close();   // hide the panel
    void refresh() { render(); }    // the microphone changed by itself (9.5.0); nothing while closed

    // Navigation, called by the input handler while active.
    void navUp();
    void navDown();
    void navLeft();
    void navRight();
    void apply();   // A — apply changed params (reconnect) then close
    void save();    // Y — persist to the active profile layer + apply
    void cancel();  // B — close without applying

private:
    // The most-specific active profile layer the Save writes to.
    enum SaveTarget { TARGET_GAME, TARGET_HOST, TARGET_GLOBAL };
    SaveTarget activeTarget(int* hostSlot = nullptr) const;
    QString targetLabel() const;
    void writeCurrentTo(SaveTarget target, int hostSlot);

    enum RowId {
        ROW_RES,
        ROW_CUSTOM_W,   // only present when resolution == Custom
        ROW_CUSTOM_H,
        ROW_FPS,
        ROW_BITRATE,
        ROW_HDR,
        ROW_PACING,
        ROW_PADMOUSE,   // 8.4.0: applied live, never part of a reconnect
        ROW_MIC,        // 9.5.0, always last: acts at once, the Session holds its state
    };

    void rebuildRows();
    bool isRowLocked(int rowId) const;
    void moveFocus(int delta);
    void changeFocused(int delta);
    void render();
    bool isCustom() const;
    int  effectiveWidth() const;
    int  effectiveHeight() const;
    int  changeCount() const;       // every tile that differs from what runs now
    int  reconnectCount() const;    // the ones only a reconnect can apply (all but Mouse control)

    StreamingPreferences* m_Prefs;
    SdlInputHandler* m_Input;
    bool m_Active = false;
    // The prompts' family, resolved at open(): never GS_AUTO.
    StreamingPreferences::GlyphSet m_Glyphs = StreamingPreferences::GS_XBOX;

    // model
    /*
     * The values this panel offers, filled at open() from VideoOptions (5.5.0): our presets
     * plus whatever the client's displays report, exactly the lists Settings and the two
     * override panels show. They were two static tables here — a fourth copy of the same
     * four numbers — and that is what made a 165 Hz setting unreachable in-stream.
     */
    QList<QSize> m_ResValues;
    QList<int>   m_FpsValues;

    // Index of the Custom entry: it always sits one past the real resolutions.
    int resCustomIndex() const { return m_ResValues.count(); }
    int resOptionCount() const { return m_ResValues.count() + 1; }
    int currentFps() const { return m_FpsValues.value(m_FpsIndex, 60); }

    int m_ResIndex = 0;     // index into m_ResValues (one past the end = Custom)
    int m_CustomW = 1920;
    int m_CustomH = 1080;
    int m_FpsIndex = 0;     // index into m_FpsValues
    int m_BitrateKbps = 20000;
    bool m_Hdr = false;
    int m_PacingIndex = 0;  // index into s_PacingValues (FP_OFF / FP_ON)
    bool m_PadMouse = true;

    // committed baseline (seeded values) for change detection
    int m_BaseW = 0, m_BaseH = 0, m_BaseFps = 0, m_BaseKbps = 0;
    bool m_BaseHdr = false;
    int m_BasePacing = 0;
    bool m_BasePadMouse = true;

    int m_Focus = 0;
    QVector<int> m_Rows;    // visible RowId order
};
