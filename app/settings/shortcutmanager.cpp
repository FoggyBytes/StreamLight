#include "shortcutmanager.h"

#include "SDL_compat.h"
#include <Limelight.h>

#include "streamingpreferences.h"

#include <QSettings>
#include <QReadWriteLock>
#include <QChar>
#include <QMutex>

#define SHORTCUTS_GROUP "shortcuts"

static ShortcutManager* s_GlobalShortcuts;
Q_GLOBAL_STATIC(QReadWriteLock, s_GlobalShortcutsLock)

// Default keyboard bindings — these mirror the historical hardcoded combos
// (Ctrl+Alt+Shift+<key>). Order MUST match ShortcutManager::KbAction and
// SdlInputHandler::KeyCombo.
struct KbDefault {
    const char* name;
    int modifiers;
    SDL_Keycode keyCode;
    SDL_Scancode scanCode;
    const char* label;
};

static const int DEF_MODS =
        ShortcutManager::SMOD_CTRL | ShortcutManager::SMOD_ALT | ShortcutManager::SMOD_SHIFT;

static const KbDefault s_KbDefaults[ShortcutManager::KB_COUNT] = {
    { "Quit session",                     DEF_MODS, SDLK_q, SDL_SCANCODE_Q, "Q" },
    { "Ungrab keyboard / mouse",          DEF_MODS, SDLK_z, SDL_SCANCODE_Z, "Z" },
    { "Toggle fullscreen",                DEF_MODS, SDLK_x, SDL_SCANCODE_X, "X" },
    { "Show / hide the Card",             DEF_MODS, SDLK_s, SDL_SCANCODE_S, "S" },
    { "Toggle mouse mode",                DEF_MODS, SDLK_m, SDL_SCANCODE_M, "M" },
    { "Show / hide cursor",               DEF_MODS, SDLK_c, SDL_SCANCODE_C, "C" },
    { "Minimize window",                  DEF_MODS, SDLK_d, SDL_SCANCODE_D, "D" },
    { "Paste clipboard text to host",     DEF_MODS, SDLK_v, SDL_SCANCODE_V, "V" },
    { "Lock pointer to window region",    DEF_MODS, SDLK_l, SDL_SCANCODE_L, "L" },
    { "Open stream settings",             DEF_MODS, SDLK_o, SDL_SCANCODE_O, "O" },
    { "Pause session",                    DEF_MODS, SDLK_p, SDL_SCANCODE_P, "P" },
    { "Show / hide the Bar",              DEF_MODS, SDLK_b, SDL_SCANCODE_B, "B" },
    { "Mute / unmute the microphone",     DEF_MODS, SDLK_n, SDL_SCANCODE_N, "N" },
};

// The order the Settings list shows them in: Pause right under Quit, since the two are the
// two ways out of a stream. The ids themselves cannot move (they key the stored bindings).
static const int s_KbOrder[ShortcutManager::KB_COUNT] = {
    ShortcutManager::KB_QUIT,
    ShortcutManager::KB_PAUSE,
    ShortcutManager::KB_UNGRAB,
    ShortcutManager::KB_FULLSCREEN,
    ShortcutManager::KB_BAR,
    ShortcutManager::KB_STATS,
    ShortcutManager::KB_MIC,
    ShortcutManager::KB_MOUSEMODE,
    ShortcutManager::KB_CURSORHIDE,
    ShortcutManager::KB_MINIMIZE,
    ShortcutManager::KB_PASTE,
    ShortcutManager::KB_POINTERLOCK,
    ShortcutManager::KB_STREAM_SETTINGS,
};

struct PadDefault {
    const char* name;
    int mask;
};

// Defaults deliberately avoid Select and Start: Steam's own overlay binds combos
// on those, and a client shortcut that fights the overlay is one the user cannot
// win. LB + RB + a face button clears them while still satisfying the "three
// buttons, at least one system button" rule that keeps a combo from firing during
// play (gamepadMaskIsSafe) — LB and RB both count as system buttons.
//
// The trade is real and was made knowingly: LB + RB + A is easier to hit by
// accident mid-game than the old Select + LB + RB + X. Rebindable in
// Settings -> Shortcuts, and an existing custom binding is never touched — these
// are only the values a fresh install starts from.
//
// 9.2.0 (§122): the four surfaces of the stream on LB + RB and the D-pad, each the way it sits on
// the screen — up the Bar, down Stream settings, towards the Card's corner the Card and the other
// way the Quick menu. The Card's and the Quick menu's masks here are only their place in the
// table: while they follow the Card (PadBinding::follows) the side comes from followMask().
static const PadDefault s_PadDefaults[ShortcutManager::PAD_COUNT] = {
    { "Quit session",              LB_FLAG | RB_FLAG | A_FLAG },
    { "Show / hide the Card",      LB_FLAG | RB_FLAG | LEFT_FLAG },
    { "Open stream settings",      LB_FLAG | RB_FLAG | DOWN_FLAG },
    { "Pause session",             LB_FLAG | RB_FLAG | Y_FLAG },
    { "Show / hide the Bar",       LB_FLAG | RB_FLAG | UP_FLAG },
    { "Open the Quick menu",       LB_FLAG | RB_FLAG | RIGHT_FLAG },
    { "Mute / unmute the microphone", LB_FLAG | RB_FLAG | X_FLAG },
};

// Until 9.1.x: the overlay on X, stream settings on B (migrateOnce()).
static const int s_OldStatsMask = LB_FLAG | RB_FLAG | X_FLAG;
static const int s_OldStreamSettingsMask = LB_FLAG | RB_FLAG | B_FLAG;

// The display order: the two ways out, then the four surfaces from the top of the screen down.
static const int s_PadOrder[ShortcutManager::PAD_COUNT] = {
    ShortcutManager::PAD_QUIT,
    ShortcutManager::PAD_PAUSE,
    ShortcutManager::PAD_BAR,
    ShortcutManager::PAD_STATS,
    ShortcutManager::PAD_QUICK_MENU,
    ShortcutManager::PAD_STREAM_SETTINGS,
    ShortcutManager::PAD_MIC,
};

// Digital buttons that can take part in a pad combo (analog triggers L2/R2 are
// excluded — they are not part of the Limelight button mask). "key" drives
// glyph resolution in QML; "label" is the text fallback.
struct PadButton {
    int flag;
    const char* key;
    const char* label;
    bool system; // counts toward the "must hold a system button" safety rule
};

// Essential combo buttons only — every one has a proper vendor glyph. The
// Guide/PS/Xbox button, touchpad, Share/Capture and stick clicks were
// intentionally excluded to keep the picker clean (and Guide is often grabbed
// by the OS/Steam anyway). The D-pad joined in 9.2.0, when the defaults moved onto it:
// one drawing for every vendor, an arm lit per direction (res/pad_dpad_*.svg).
static const PadButton s_PadButtons[] = {
    { PLAY_FLAG, "START",  "Start",  true  },
    { BACK_FLAG, "SELECT", "Select", true  },
    { LB_FLAG,   "LB",     "LB",     true  },
    { RB_FLAG,   "RB",     "RB",     true  },
    { A_FLAG,    "A",      "A",      false },
    { B_FLAG,    "B",      "B",      false },
    { X_FLAG,    "X",      "X",      false },
    { Y_FLAG,    "Y",      "Y",      false },
    { UP_FLAG,    "DPAD_UP",    "Up",    false },
    { DOWN_FLAG,  "DPAD_DOWN",  "Down",  false },
    { LEFT_FLAG,  "DPAD_LEFT",  "Left",  false },
    { RIGHT_FLAG, "DPAD_RIGHT", "Right", false },
};
static const int s_PadButtonCount = (int)(sizeof(s_PadButtons) / sizeof(s_PadButtons[0]));

ShortcutManager::ShortcutManager(QQmlEngine* qmlEngine)
    : m_QmlEngine(qmlEngine)
{
    // Every new set of combinations bumps the revision the QML bindings read (padShortcut).
    connect(this, &ShortcutManager::shortcutsChanged, this, [this] { m_Revision++; },
            Qt::DirectConnection);
    // The Card and the Quick menu follow the Card's corner: moving it in Settings → Overlay
    // changes their combinations, so the rows and the chips are rebuilt.
    if (StreamingPreferences* prefs = StreamingPreferences::get()) {
        connect(prefs, &StreamingPreferences::overlayChanged, this, &ShortcutManager::shortcutsChanged);
    }
}

void ShortcutManager::migrateOnce()
{
    static QMutex s_Lock;
    static bool s_Done = false;
    QMutexLocker lock(&s_Lock);
    if (s_Done) {
        return;
    }
    s_Done = true;

    QSettings settings;
    settings.beginGroup(SHORTCUTS_GROUP);
    if (settings.value(QStringLiteral("padLayout"), 1).toInt() < 2) {
        /*
         * ⚠️ Reset wrote the default into the registry (resetGamepad), so a 9.1.x install that
         * ever pressed it has LB+RB+X saved as if chosen. Exactly the old default goes back to
         * the new one; anything else was chosen by hand and stays — the Card then stops
         * following (§122.2).
         */
        const QString cardKey = QStringLiteral("pad%1_mask").arg(PAD_STATS);
        if (settings.contains(cardKey)) {
            if (settings.value(cardKey).toInt() == s_OldStatsMask) {
                settings.remove(cardKey);
            }
            else {
                settings.setValue(QStringLiteral("pad%1_follows").arg(PAD_STATS), false);
            }
        }
        const QString settingsKey = QStringLiteral("pad%1_mask").arg(PAD_STREAM_SETTINGS);
        if (settings.contains(settingsKey) && settings.value(settingsKey).toInt() == s_OldStreamSettingsMask) {
            settings.remove(settingsKey);
        }
        settings.setValue(QStringLiteral("padLayout"), 2);
    }
    if (settings.value(QStringLiteral("padLayout")).toInt() < 3) {
        giveMicrophoneAPlace(settings);
        settings.setValue(QStringLiteral("padLayout"), 3);
    }
    settings.endGroup();
}

/*
 * 9.5.0: the microphone's shortcut is new, and its default may already be something else's by the
 * user's own choice — LB+RB+X was the Card's until 9.1.x. Theirs stays, and the microphone takes
 * the first combination that is free. Nothing is written when its default is, as for any shortcut
 * nobody touched.
 */
void ShortcutManager::giveMicrophoneAPlace(QSettings& settings)
{
    const auto padTaken = [&settings](int mask) {
        for (int i = 0; i < PAD_COUNT; i++) {
            if (i != PAD_MIC && settings.value(QStringLiteral("pad%1_mask").arg(i), s_PadDefaults[i].mask).toInt() == mask)
                return true;
        }
        return false;
    };
    const int padChoices[] = { s_PadDefaults[PAD_MIC].mask, LB_FLAG | RB_FLAG | B_FLAG,
                               LB_FLAG | RB_FLAG | BACK_FLAG, LB_FLAG | RB_FLAG | PLAY_FLAG };
    for (int mask : padChoices) {
        if (padTaken(mask))
            continue;
        if (mask != padChoices[0])
            settings.setValue(QStringLiteral("pad%1_mask").arg(PAD_MIC), mask);
        break;
    }

    const auto keyTaken = [&settings](const KbDefault& k) {
        for (int i = 0; i < KB_COUNT; i++) {
            const QString p = QStringLiteral("kb%1_").arg(i);
            if (i != KB_MIC && settings.value(p + "mods", s_KbDefaults[i].modifiers).toInt() == k.modifiers
                    && (settings.value(p + "key", (int)s_KbDefaults[i].keyCode).toInt() == (int)k.keyCode
                        || settings.value(p + "scan", (int)s_KbDefaults[i].scanCode).toInt() == (int)k.scanCode))
                return true;
        }
        return false;
    };
    const KbDefault keyChoices[] = { s_KbDefaults[KB_MIC],
                                     { "", DEF_MODS, SDLK_k, SDL_SCANCODE_K, "K" },
                                     { "", DEF_MODS, SDLK_j, SDL_SCANCODE_J, "J" },
                                     { "", DEF_MODS, SDLK_h, SDL_SCANCODE_H, "H" } };
    for (const KbDefault& k : keyChoices) {
        if (keyTaken(k))
            continue;
        if (k.keyCode != keyChoices[0].keyCode) {
            const QString p = QStringLiteral("kb%1_").arg(KB_MIC);
            settings.setValue(p + "mods", k.modifiers);
            settings.setValue(p + "key", (int)k.keyCode);
            settings.setValue(p + "scan", (int)k.scanCode);
            settings.setValue(p + "label", QString::fromLatin1(k.label));
        }
        break;
    }
}

int ShortcutManager::followMask(int action)
{
    const StreamingPreferences* prefs = StreamingPreferences::get();
    const bool cardRight = prefs != nullptr && prefs->overlayPosition == StreamingPreferences::OVP_TOP_RIGHT;
    const bool towardsCard = action == PAD_STATS;
    return LB_FLAG | RB_FLAG | ((towardsCard == cardRight) ? RIGHT_FLAG : LEFT_FLAG);
}

ShortcutManager* ShortcutManager::get(QQmlEngine* qmlEngine)
{
    {
        QReadLocker readGuard(s_GlobalShortcutsLock);
        if (s_GlobalShortcuts && (s_GlobalShortcuts->m_QmlEngine || !qmlEngine)) {
            return s_GlobalShortcuts;
        }
    }

    {
        QWriteLocker writeGuard(s_GlobalShortcutsLock);
        if (s_GlobalShortcuts) {
            if (!s_GlobalShortcuts->m_QmlEngine) {
                s_GlobalShortcuts->m_QmlEngine = qmlEngine;
            }
        }
        else {
            s_GlobalShortcuts = new ShortcutManager(qmlEngine);
        }
        return s_GlobalShortcuts;
    }
}

ShortcutManager::KbBinding ShortcutManager::loadKb(int action)
{
    KbBinding b{};
    if (action < 0 || action >= KB_COUNT) {
        return b;
    }

    migrateOnce();

    const KbDefault& d = s_KbDefaults[action];
    QSettings settings;
    settings.beginGroup(SHORTCUTS_GROUP);
    const QString p = QStringLiteral("kb%1_").arg(action);
    b.modifiers   = settings.value(p + "mods", d.modifiers).toInt();
    b.sdlKeycode  = settings.value(p + "key", (int)d.keyCode).toInt();
    b.sdlScancode = settings.value(p + "scan", (int)d.scanCode).toInt();
    b.enabled     = settings.value(p + "enabled", true).toBool();
    settings.endGroup();
    return b;
}

ShortcutManager::PadBinding ShortcutManager::loadPad(int action)
{
    PadBinding b{};
    if (action < 0 || action >= PAD_COUNT) {
        return b;
    }

    migrateOnce();

    QSettings settings;
    settings.beginGroup(SHORTCUTS_GROUP);
    b.follows    = canFollow(action)
                   && settings.value(QStringLiteral("pad%1_follows").arg(action), true).toBool();
    b.buttonMask = b.follows ? followMask(action)
                             : settings.value(QStringLiteral("pad%1_mask").arg(action),
                                              s_PadDefaults[action].mask).toInt();
    b.enabled    = settings.value(QStringLiteral("pad%1_enabled").arg(action), true).toBool();
    settings.endGroup();
    return b;
}

QString ShortcutManager::keyboardText(int action)
{
    const KbBinding b = loadKb(action);
    if (!b.enabled) {
        return QString();
    }
    QSettings settings;
    settings.beginGroup(SHORTCUTS_GROUP);
    const QString key = settings.value(QStringLiteral("kb%1_label").arg(action),
                                       QString::fromLatin1(s_KbDefaults[action].label)).toString();
    settings.endGroup();
    const QString mods = modifierLabel(b.modifiers);
    return mods.isEmpty() ? key : mods + QStringLiteral(" + ") + key;
}

QList<int> ShortcutManager::gamepadButtons(int action)
{
    const PadBinding b = loadPad(action);
    QList<int> flags;
    for (int i = 0; b.enabled && i < s_PadButtonCount; i++) {
        if (b.buttonMask & s_PadButtons[i].flag) {
            flags << s_PadButtons[i].flag;
        }
    }
    return flags;
}

QString ShortcutManager::modifierLabel(int modifiers)
{
    QStringList parts;
    if (modifiers & SMOD_CTRL)  parts << QStringLiteral("Ctrl");
    if (modifiers & SMOD_ALT)   parts << QStringLiteral("Alt");
    if (modifiers & SMOD_SHIFT) parts << QStringLiteral("Shift");
    if (modifiers & SMOD_GUI)   parts << QStringLiteral("Win");
    return parts.join(QStringLiteral(" + "));
}

QVariantList ShortcutManager::keyboardModel()
{
    // Rows in display order (s_KbOrder), each carrying its own id in "action": a row's
    // position in this list is NOT its action id — look rows up by "action".
    QVariantList list;
    for (int k = 0; k < KB_COUNT; k++) {
        const int i = s_KbOrder[k];
        KbBinding b = loadKb(i);
        // Recover a display label for the key. Stored bindings keep the label;
        // fall back to the default's label if absent (older builds).
        QSettings settings;
        settings.beginGroup(SHORTCUTS_GROUP);
        QString label = settings.value(QStringLiteral("kb%1_label").arg(i),
                                       QString::fromLatin1(s_KbDefaults[i].label)).toString();
        settings.endGroup();

        QVariantMap row;
        row["action"]    = i;
        row["name"]      = QString::fromLatin1(s_KbDefaults[i].name);
        row["modifiers"] = b.modifiers;
        row["key"]       = b.sdlKeycode;
        row["scan"]      = b.sdlScancode;
        row["label"]     = label;
        row["enabled"]   = b.enabled;
        list.append(row);
    }
    return list;
}

QVariantList ShortcutManager::gamepadModel()
{
    QVariantList list;
    for (int k = 0; k < PAD_COUNT; k++) {
        const int i = s_PadOrder[k];
        PadBinding b = loadPad(i);
        QVariantMap row;
        row["action"]  = i;
        row["name"]    = QString::fromLatin1(s_PadDefaults[i].name);
        row["mask"]    = b.buttonMask;
        row["buttons"] = describeGamepadMask(b.buttonMask);
        row["enabled"] = b.enabled;
        row["follows"] = b.follows;
        list.append(row);
    }
    return list;
}

QVariantList ShortcutManager::describeGamepadMask(int mask)
{
    QVariantList buttons;
    for (int i = 0; i < s_PadButtonCount; i++) {
        if (mask & s_PadButtons[i].flag) {
            QVariantMap btn;
            btn["key"]   = QString::fromLatin1(s_PadButtons[i].key);
            btn["label"] = QString::fromLatin1(s_PadButtons[i].label);
            buttons.append(btn);
        }
    }
    return buttons;
}

QVariantList ShortcutManager::gamepadButtonCatalog()
{
    QVariantList list;
    for (int i = 0; i < s_PadButtonCount; i++) {
        QVariantMap btn;
        btn["flag"]   = s_PadButtons[i].flag;
        btn["key"]    = QString::fromLatin1(s_PadButtons[i].key);
        btn["label"]  = QString::fromLatin1(s_PadButtons[i].label);
        btn["system"] = s_PadButtons[i].system;
        list.append(btn);
    }
    return list;
}

bool ShortcutManager::gamepadMaskIsSafe(int mask)
{
    // A combo must hold at least 3 buttons, with at least one "system" button
    // (Start/Select/LB/RB). Fewer buttons risk being pressed during normal play.
    int count = 0;
    bool hasSystem = false;
    for (int i = 0; i < s_PadButtonCount; i++) {
        if (mask & s_PadButtons[i].flag) {
            count++;
            if (s_PadButtons[i].system) {
                hasSystem = true;
            }
        }
    }
    return count >= 3 && hasSystem;
}

QVariantMap ShortcutManager::translateQtKey(int qtKey, int nativeScanCode)
{
    QVariantMap r;
    r["ok"] = false;

    int sdlKey = 0;
    SDL_Scancode scan = SDL_SCANCODE_UNKNOWN;
    QString label;

    if (qtKey >= Qt::Key_A && qtKey <= Qt::Key_Z) {
        int off = qtKey - Qt::Key_A;
        sdlKey = SDLK_a + off;
        scan = (SDL_Scancode)(SDL_SCANCODE_A + off);
        label = QChar('A' + off);
    }
    else if (qtKey >= Qt::Key_0 && qtKey <= Qt::Key_9) {
        int d = qtKey - Qt::Key_0;
        sdlKey = SDLK_0 + d;
        scan = (d == 0) ? SDL_SCANCODE_0 : (SDL_Scancode)(SDL_SCANCODE_1 + (d - 1));
        label = QChar('0' + d);
    }
    else if (qtKey >= Qt::Key_F1 && qtKey <= Qt::Key_F12) {
        int n = qtKey - Qt::Key_F1; // 0-based
        scan = (SDL_Scancode)(SDL_SCANCODE_F1 + n);
        sdlKey = SDL_SCANCODE_TO_KEYCODE(scan);
        label = QStringLiteral("F%1").arg(n + 1);
    }
    else if (qtKey >= Qt::Key_F13 && qtKey <= Qt::Key_F24) {
        int n = qtKey - Qt::Key_F13;
        scan = (SDL_Scancode)(SDL_SCANCODE_F13 + n);
        sdlKey = SDL_SCANCODE_TO_KEYCODE(scan);
        label = QStringLiteral("F%1").arg(n + 13);
    }
    else {
        switch (qtKey) {
        case Qt::Key_Space:  sdlKey = SDLK_SPACE;  scan = SDL_SCANCODE_SPACE;  label = QStringLiteral("Space"); break;
        case Qt::Key_Home:   sdlKey = SDLK_HOME;   scan = SDL_SCANCODE_HOME;   label = QStringLiteral("Home"); break;
        case Qt::Key_End:    sdlKey = SDLK_END;    scan = SDL_SCANCODE_END;    label = QStringLiteral("End"); break;
        case Qt::Key_Insert: sdlKey = SDLK_INSERT; scan = SDL_SCANCODE_INSERT; label = QStringLiteral("Insert"); break;
        case Qt::Key_Delete: sdlKey = SDLK_DELETE; scan = SDL_SCANCODE_DELETE; label = QStringLiteral("Delete"); break;
        case Qt::Key_PageUp:   sdlKey = SDLK_PAGEUP;   scan = SDL_SCANCODE_PAGEUP;   label = QStringLiteral("PgUp"); break;
        case Qt::Key_PageDown: sdlKey = SDLK_PAGEDOWN; scan = SDL_SCANCODE_PAGEDOWN; label = QStringLiteral("PgDn"); break;
        case Qt::Key_Left:  sdlKey = SDLK_LEFT;  scan = SDL_SCANCODE_LEFT;  label = QStringLiteral("←"); break;
        case Qt::Key_Right: sdlKey = SDLK_RIGHT; scan = SDL_SCANCODE_RIGHT; label = QStringLiteral("→"); break;
        case Qt::Key_Up:    sdlKey = SDLK_UP;    scan = SDL_SCANCODE_UP;    label = QStringLiteral("↑"); break;
        case Qt::Key_Down:  sdlKey = SDLK_DOWN;  scan = SDL_SCANCODE_DOWN;  label = QStringLiteral("↓"); break;
        // Punctuation — bound by physical key (scancode). Shifted variants map to
        // the same physical key so e.g. "~" records as the grave/backtick key.
        case Qt::Key_Minus:        sdlKey = SDLK_MINUS;        scan = SDL_SCANCODE_MINUS;        label = QStringLiteral("-"); break;
        case Qt::Key_Equal:        sdlKey = SDLK_EQUALS;       scan = SDL_SCANCODE_EQUALS;       label = QStringLiteral("="); break;
        case Qt::Key_BracketLeft:  sdlKey = SDLK_LEFTBRACKET;  scan = SDL_SCANCODE_LEFTBRACKET;  label = QStringLiteral("["); break;
        case Qt::Key_BracketRight: sdlKey = SDLK_RIGHTBRACKET; scan = SDL_SCANCODE_RIGHTBRACKET; label = QStringLiteral("]"); break;
        case Qt::Key_Backslash:    sdlKey = SDLK_BACKSLASH;    scan = SDL_SCANCODE_BACKSLASH;    label = QStringLiteral("\\"); break;
        case Qt::Key_Semicolon:    sdlKey = SDLK_SEMICOLON;    scan = SDL_SCANCODE_SEMICOLON;    label = QStringLiteral(";"); break;
        case Qt::Key_Apostrophe:   sdlKey = SDLK_QUOTE;        scan = SDL_SCANCODE_APOSTROPHE;   label = QStringLiteral("'"); break;
        case Qt::Key_Comma:        sdlKey = SDLK_COMMA;        scan = SDL_SCANCODE_COMMA;        label = QStringLiteral(","); break;
        case Qt::Key_Period:       sdlKey = SDLK_PERIOD;       scan = SDL_SCANCODE_PERIOD;       label = QStringLiteral("."); break;
        case Qt::Key_Slash:        sdlKey = SDLK_SLASH;        scan = SDL_SCANCODE_SLASH;        label = QStringLiteral("/"); break;
        case Qt::Key_QuoteLeft:
        case Qt::Key_AsciiTilde:   sdlKey = SDLK_BACKQUOTE;    scan = SDL_SCANCODE_GRAVE;        label = QStringLiteral("`"); break;
        default:
            // Holding Shift turns digits/punctuation into symbol Qt keys
            // (Shift+1 -> Key_Exclam, Shift+, -> Key_Less, …) and that symbol↔key
            // mapping is keyboard-layout dependent, so Qt::Key can't resolve them.
            // Fall back to the Windows hardware scan code, which is the same
            // regardless of Shift or layout. The runtime combo match compares
            // scancodes too, so this binds correctly on any layout (the printed
            // label uses the US legend for punctuation, but the key is right).
            switch (nativeScanCode & 0xFF) {
            case 0x02: sdlKey = SDLK_1; scan = SDL_SCANCODE_1; label = QStringLiteral("1"); break;
            case 0x03: sdlKey = SDLK_2; scan = SDL_SCANCODE_2; label = QStringLiteral("2"); break;
            case 0x04: sdlKey = SDLK_3; scan = SDL_SCANCODE_3; label = QStringLiteral("3"); break;
            case 0x05: sdlKey = SDLK_4; scan = SDL_SCANCODE_4; label = QStringLiteral("4"); break;
            case 0x06: sdlKey = SDLK_5; scan = SDL_SCANCODE_5; label = QStringLiteral("5"); break;
            case 0x07: sdlKey = SDLK_6; scan = SDL_SCANCODE_6; label = QStringLiteral("6"); break;
            case 0x08: sdlKey = SDLK_7; scan = SDL_SCANCODE_7; label = QStringLiteral("7"); break;
            case 0x09: sdlKey = SDLK_8; scan = SDL_SCANCODE_8; label = QStringLiteral("8"); break;
            case 0x0A: sdlKey = SDLK_9; scan = SDL_SCANCODE_9; label = QStringLiteral("9"); break;
            case 0x0B: sdlKey = SDLK_0; scan = SDL_SCANCODE_0; label = QStringLiteral("0"); break;
            case 0x0C: sdlKey = SDLK_MINUS;        scan = SDL_SCANCODE_MINUS;        label = QStringLiteral("-"); break;
            case 0x0D: sdlKey = SDLK_EQUALS;       scan = SDL_SCANCODE_EQUALS;       label = QStringLiteral("="); break;
            case 0x1A: sdlKey = SDLK_LEFTBRACKET;  scan = SDL_SCANCODE_LEFTBRACKET;  label = QStringLiteral("["); break;
            case 0x1B: sdlKey = SDLK_RIGHTBRACKET; scan = SDL_SCANCODE_RIGHTBRACKET; label = QStringLiteral("]"); break;
            case 0x27: sdlKey = SDLK_SEMICOLON;    scan = SDL_SCANCODE_SEMICOLON;    label = QStringLiteral(";"); break;
            case 0x28: sdlKey = SDLK_QUOTE;        scan = SDL_SCANCODE_APOSTROPHE;   label = QStringLiteral("'"); break;
            case 0x29: sdlKey = SDLK_BACKQUOTE;    scan = SDL_SCANCODE_GRAVE;        label = QStringLiteral("`"); break;
            case 0x2B: sdlKey = SDLK_BACKSLASH;    scan = SDL_SCANCODE_BACKSLASH;    label = QStringLiteral("\\"); break;
            case 0x33: sdlKey = SDLK_COMMA;        scan = SDL_SCANCODE_COMMA;        label = QStringLiteral(","); break;
            case 0x34: sdlKey = SDLK_PERIOD;       scan = SDL_SCANCODE_PERIOD;       label = QStringLiteral("."); break;
            case 0x35: sdlKey = SDLK_SLASH;        scan = SDL_SCANCODE_SLASH;        label = QStringLiteral("/"); break;
            default:
                return r; // genuinely unsupported
            }
            break;
        }
    }

    r["ok"] = true;
    r["sdlKey"] = sdlKey;
    r["sdlScan"] = (int)scan;
    r["label"] = label;
    return r;
}

int ShortcutManager::keyboardConflict(int action, int modifiers, int sdlKey, int sdlScan)
{
    for (int i = 0; i < KB_COUNT; i++) {
        if (i == action) {
            continue;
        }
        // An Off shortcut still owns its combination (9.1.0): it comes back with On, and
        // handing it to another action now would make two actions share it then.
        KbBinding b = loadKb(i);
        if (b.modifiers == modifiers &&
                (b.sdlKeycode == sdlKey || b.sdlScancode == sdlScan)) {
            return i;
        }
    }
    return -1;
}

int ShortcutManager::gamepadConflict(int action, int buttonMask)
{
    // Its own place: the Card or the Quick menu given back the side it follows to (the capture
    // dialog opens on it). setGamepadBinding then leaves it following.
    if (canFollow(action) && buttonMask == followMask(action) && loadPad(action).follows) {
        return -1;
    }
    for (int i = 0; i < PAD_COUNT; i++) {
        if (i == action) {
            continue;
        }
        const PadBinding b = loadPad(i);
        if (b.buttonMask == buttonMask) {
            return i;
        }
        // A shortcut that follows the Card owns both sides: moving the Card would otherwise
        // hand it a combination another action had taken in the meantime.
        if (b.follows && (buttonMask == (LB_FLAG | RB_FLAG | LEFT_FLAG)
                          || buttonMask == (LB_FLAG | RB_FLAG | RIGHT_FLAG))) {
            return i;
        }
    }
    return -1;
}

QVariantMap ShortcutManager::padShortcut(int action)
{
    QVariantMap r;
    if (action < 0 || action >= PAD_COUNT) {
        return r;
    }
    const PadBinding b = loadPad(action);
    r["enabled"] = b.enabled;
    r["buttons"] = describeGamepadMask(b.buttonMask);
    return r;
}

void ShortcutManager::setKeyboardBinding(int action, int modifiers, int sdlKey, int sdlScan, const QString& label)
{
    if (action < 0 || action >= KB_COUNT) {
        return;
    }
    QSettings settings;
    settings.beginGroup(SHORTCUTS_GROUP);
    const QString p = QStringLiteral("kb%1_").arg(action);
    settings.setValue(p + "mods", modifiers);
    settings.setValue(p + "key", sdlKey);
    settings.setValue(p + "scan", sdlScan);
    settings.setValue(p + "label", label);
    // Not "enabled" (9.1.0): Rebind on an Off shortcut changes the combination it will have
    // when it is turned back on, and leaves it off.
    settings.endGroup();
    emit shortcutsChanged();
}

void ShortcutManager::resetKeyboard(int action)
{
    if (action < 0 || action >= KB_COUNT) {
        return;
    }
    const KbDefault& d = s_KbDefaults[action];
    QSettings settings;
    settings.beginGroup(SHORTCUTS_GROUP);
    const QString p = QStringLiteral("kb%1_").arg(action);
    settings.setValue(p + "mods", d.modifiers);
    settings.setValue(p + "key", (int)d.keyCode);
    settings.setValue(p + "scan", (int)d.scanCode);
    settings.setValue(p + "label", QString::fromLatin1(d.label));
    settings.setValue(p + "enabled", true);
    settings.endGroup();
    emit shortcutsChanged();
}

void ShortcutManager::setGamepadBinding(int action, int buttonMask)
{
    if (action < 0 || action >= PAD_COUNT) {
        return;
    }
    // Saved on the side it already follows to: nothing was chosen, it keeps following.
    if (canFollow(action) && buttonMask == followMask(action) && loadPad(action).follows) {
        emit shortcutsChanged();
        return;
    }
    QSettings settings;
    settings.beginGroup(SHORTCUTS_GROUP);
    settings.setValue(QStringLiteral("pad%1_mask").arg(action), buttonMask);
    // A combination chosen by hand stays where it is when the Card moves (§122.5).
    if (canFollow(action)) {
        settings.setValue(QStringLiteral("pad%1_follows").arg(action), false);
    }
    settings.endGroup();
    emit shortcutsChanged();
}

void ShortcutManager::resetGamepad(int action)
{
    if (action < 0 || action >= PAD_COUNT) {
        return;
    }
    QSettings settings;
    settings.beginGroup(SHORTCUTS_GROUP);
    if (canFollow(action)) {
        // Back to following the Card: no combination of its own.
        settings.remove(QStringLiteral("pad%1_mask").arg(action));
        settings.setValue(QStringLiteral("pad%1_follows").arg(action), true);
    }
    else {
        settings.setValue(QStringLiteral("pad%1_mask").arg(action), s_PadDefaults[action].mask);
    }
    settings.setValue(QStringLiteral("pad%1_enabled").arg(action), true);
    settings.endGroup();
    emit shortcutsChanged();
}

bool ShortcutManager::setKeyboardEnabled(int action, bool enabled)
{
    if (action < 0 || action >= KB_COUNT) {
        return false;
    }
    bool ok = true;
    if (!enabled && (action == KB_QUIT || action == KB_PAUSE)) {
        ok = loadKb(action == KB_QUIT ? KB_PAUSE : KB_QUIT).enabled;
    }
    if (ok) {
        QSettings settings;
        settings.beginGroup(SHORTCUTS_GROUP);
        settings.setValue(QStringLiteral("kb%1_enabled").arg(action), enabled);
        settings.endGroup();
    }
    // Also when refused: the row's Off/On has already moved under the user's press, and
    // rebuilding the rows is what puts it back on the stored value.
    emit shortcutsChanged();
    return ok;
}

bool ShortcutManager::setGamepadEnabled(int action, bool enabled)
{
    if (action < 0 || action >= PAD_COUNT) {
        return false;
    }
    bool ok = true;
    if (!enabled && (action == PAD_QUIT || action == PAD_PAUSE)) {
        ok = loadPad(action == PAD_QUIT ? PAD_PAUSE : PAD_QUIT).enabled;
    }
    if (ok) {
        QSettings settings;
        settings.beginGroup(SHORTCUTS_GROUP);
        settings.setValue(QStringLiteral("pad%1_enabled").arg(action), enabled);
        settings.endGroup();
    }
    emit shortcutsChanged();   // see setKeyboardEnabled
    return ok;
}

void ShortcutManager::resetAll()
{
    for (int i = 0; i < KB_COUNT; i++) {
        resetKeyboard(i);
    }
    for (int i = 0; i < PAD_COUNT; i++) {
        resetGamepad(i);
    }
}
