#include "quickmenuoverlay.h"

#include "overlaymanager.h"
#include "streamsettingsoverlay.h"
#include "streaming/session.h"

#include <Limelight.h>
#include <QtMath>
#include <atomic>

namespace {

// Windows virtual-key codes, as keyboard.cpp sends them.
const short VK_TAB_   = 0x09;
const short VK_ENTER_ = 0x0D;
const short VK_ESC_   = 0x1B;
const short VK_LSHIFT_ = 0xA0;
const short VK_LCTRL_ = 0xA2;
const short VK_LALT_  = 0xA4;
const short VK_LWIN_  = 0x5B;
const short VK_F4_    = 0x73;

struct Key {
    short vk;
    const char* label;
};

struct Command {
    const char* name;
    Key keys[3];
    int count;
};

/*
 * Clockwise from the top (mockup C, §122.3): the windows at the top and on the right, the
 * fullscreen and the clipboard on the left. Start menu, Enter and Esc were left out on purpose
 * (12/12/2026); Show desktop (it minimises the game) and Cut (nothing to select with a pad) went
 * the same day for Switch window and Fullscreen.
 */
const Command k_Commands[] = {
    { "Task view",     { { VK_LWIN_, "Win" }, { VK_TAB_, "Tab" } }, 2 },
    // One Alt+Tab, let go at once: back to the window before — a game hidden by a launcher.
    { "Switch window", { { VK_LALT_, "Alt" }, { VK_TAB_, "Tab" } }, 2 },
    { "Game Bar",      { { VK_LWIN_, "Win" }, { 'G', "G" } }, 2 },
    { "Task Manager",  { { VK_LCTRL_, "Ctrl" }, { VK_LSHIFT_, "Shift" }, { VK_ESC_, "Esc" } }, 3 },
    { "Close window",  { { VK_LALT_, "Alt" }, { VK_F4_, "F4" } }, 2 },
    // A game started windowed, or left so by a change of resolution.
    { "Fullscreen",    { { VK_LALT_, "Alt" }, { VK_ENTER_, "Enter" } }, 2 },
    { "Copy",          { { VK_LCTRL_, "Ctrl" }, { 'C', "C" } }, 2 },
    { "Paste",         { { VK_LCTRL_, "Ctrl" }, { 'V', "V" } }, 2 },
};
const int k_CommandCount = (int)(sizeof(k_Commands) / sizeof(k_Commands[0]));

// Not on the wheel: see sendKeyboardToggle().
const Command k_Keyboard = { "On-Screen Keyboard", { { VK_LWIN_, "Win" }, { VK_LCTRL_, "Ctrl" }, { 'O', "O" } }, 3 };

// The modifier flag a key is, if it is one.
char modifierOf(short vk)
{
    switch (vk) {
    case VK_LSHIFT_: return MODIFIER_SHIFT;
    case VK_LCTRL_:  return MODIFIER_CTRL;
    case VK_LALT_:   return MODIFIER_ALT;
    case VK_LWIN_:   return MODIFIER_META;
    default:         return 0;
    }
}

void sendKey(short vk, bool down, char modifiers)
{
    // The Windows key is an extended key; keyboard.cpp sends it the same way.
    const char extended = vk == VK_LWIN_ ? MODIFIER_EXTENDED : 0;
    LiSendKeyboardEvent2((short)(0x8000 | vk), down ? KEY_ACTION_DOWN : KEY_ACTION_UP,
                         modifiers | extended, 0);
}

// Pressed in order, each with the modifiers held so far, then let go the other way round —
// the order a person's fingers would take.
void sendCommand(const Command& cmd)
{
    char modifiers = 0;
    for (int i = 0; i < cmd.count; i++) {
        modifiers |= modifierOf(cmd.keys[i].vk);
        sendKey(cmd.keys[i].vk, true, modifiers);
    }
    for (int i = cmd.count - 1; i >= 0; i--) {
        modifiers &= ~modifierOf(cmd.keys[i].vk);
        sendKey(cmd.keys[i].vk, false, modifiers);
    }
}

std::atomic<bool> s_AnyOpen{false};

// How far the stick must lean before it picks, of 32767: past half-way, so a stick resting a
// little off centre never moves the choice.
const int k_DeadZone = 16000;

} // namespace

QuickMenuOverlay::~QuickMenuOverlay()
{
    if (m_Active) {
        s_AnyOpen = false;
    }
}

bool QuickMenuOverlay::anyOpen()
{
    return s_AnyOpen.load();
}

void QuickMenuOverlay::open(SDL_GameController* pad)
{
    const StreamingPreferences* prefs = StreamingPreferences::get();
    m_Glyphs = prefs->glyphSet != StreamingPreferences::GS_AUTO ? prefs->glyphSet
                                                                : StreamSettingsOverlay::glyphsFor(pad);
    m_Active = true;
    s_AnyOpen = true;
    // The wheel first, then switched on: setOverlayState builds the surface at once, and before
    // render() it would build an empty one and throw it away (pre-release check, 13/12/2026).
    render();
    Session::get()->getOverlayManager().setOverlayState(Overlay::OverlayQuickMenu, true);
}

void QuickMenuOverlay::close()
{
    if (!m_Active) {
        return;
    }
    m_Active = false;
    s_AnyOpen = false;
    Session::get()->getOverlayManager().setOverlayState(Overlay::OverlayQuickMenu, false);
}

void QuickMenuOverlay::pointStick(int x, int y)
{
    if (!m_Active || (qint64)x * x + (qint64)y * y < (qint64)k_DeadZone * k_DeadZone) {
        return;
    }
    // Clockwise from the top: atan2 of (right, up).
    double angle = qRadiansToDegrees(qAtan2((double)x, (double)-y));
    if (angle < 0) {
        angle += 360;
    }
    const double sector = 360.0 / k_CommandCount;
    pick(qRound(angle / sector) % k_CommandCount);
}

void QuickMenuOverlay::pointDpad(int direction)
{
    if (!m_Active) {
        return;
    }
    // Up, right, down, left are a quarter of the way round each.
    pick((direction * k_CommandCount / 4) % k_CommandCount);
}

void QuickMenuOverlay::step(int delta)
{
    if (!m_Active) {
        return;
    }
    pick(((m_Selected + delta) % k_CommandCount + k_CommandCount) % k_CommandCount);
}

void QuickMenuOverlay::pick(int index)
{
    if (index != m_Selected) {
        m_Selected = index;
        render();
    }
}

void QuickMenuOverlay::send()
{
    if (!m_Active) {
        return;
    }
    const Command& cmd = k_Commands[m_Selected];
    SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION, "Quick menu: %s", cmd.name);
    sendCommand(cmd);
    close();
}

void QuickMenuOverlay::sendKeyboardToggle()
{
    SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION, "Mouse control: %s", k_Keyboard.name);
    sendCommand(k_Keyboard);
}

void QuickMenuOverlay::render()
{
    Overlay::OverlayWheel wheel;
    for (int i = 0; i < k_CommandCount; i++) {
        Overlay::OverlayWheelItem item;
        item.label = QString::fromLatin1(k_Commands[i].name);
        for (int k = 0; k < k_Commands[i].count; k++) {
            item.keys.append(QString::fromLatin1(k_Commands[i].keys[k].label));
        }
        wheel.items.append(item);
    }
    wheel.selected = m_Selected;

    Overlay::OverlayBadge choose, sendBadge, closeBadge;
    choose.iconPath = StreamSettingsOverlay::padIcon(m_Glyphs, 'r');     choose.label = QStringLiteral("Choose");
    sendBadge.iconPath = StreamSettingsOverlay::padIcon(m_Glyphs, 's');  sendBadge.label = QStringLiteral("Send");
    closeBadge.iconPath = StreamSettingsOverlay::padIcon(m_Glyphs, 'e'); closeBadge.label = QStringLiteral("Close");
    wheel.footerBadges << choose << sendBadge << closeBadge;

    Session::get()->getOverlayManager().updateOverlayWheel(Overlay::OverlayQuickMenu, wheel);
}
