#include "streaming/session.h"

#include <Limelight.h>
#include <ControllerHaptics.h>
#include "SDL_compat.h"
#include "streaming/input/dualsensehaptics.h"
#include "backend/uisound.h"
#include "settings/mappingmanager.h"
#include "utils.h"
#include "streaming/video/streamsettingsoverlay.h"
#include "streaming/video/quickmenuoverlay.h"

#include <atomic>
#include <cmath>
#include <cstdint>
#include <mutex>
#include <QCoreApplication>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QWindow>

// How long the Start button must be pressed to toggle mouse emulation
#define MOUSE_EMULATION_LONG_PRESS_TIME 750

// What mouse control holds down on the host for the two triggers, beside the k_ButtonMap flags.
#define PAD_MOUSE_LT (1 << 30)
#define PAD_MOUSE_RT (1 << 29)

// Haptic capabilities (in addition to those from SDL_HapticQuery())
#define ML_HAPTIC_GC_RUMBLE         (1U << 16)
#define ML_HAPTIC_SIMPLE_RUMBLE     (1U << 17)
#define ML_HAPTIC_GC_TRIGGER_RUMBLE (1U << 18)

const int SdlInputHandler::k_ButtonMap[] = {
    A_FLAG, B_FLAG, X_FLAG, Y_FLAG,
    BACK_FLAG, SPECIAL_FLAG, PLAY_FLAG,
    LS_CLK_FLAG, RS_CLK_FLAG,
    LB_FLAG, RB_FLAG,
    UP_FLAG, DOWN_FLAG, LEFT_FLAG, RIGHT_FLAG,
    MISC_FLAG,
    PADDLE1_FLAG, PADDLE2_FLAG, PADDLE3_FLAG, PADDLE4_FLAG,
    TOUCHPAD_FLAG,
};

GamepadState*
SdlInputHandler::findStateForGamepad(SDL_JoystickID id)
{
    int i;

    for (i = 0; i < MAX_GAMEPADS; i++) {
        if (m_GamepadState[i].jsId == id) {
            SDL_assert(!m_MultiController || m_GamepadState[i].index == i);
            return &m_GamepadState[i];
        }
    }

    // We can get a spurious removal event if the device is removed
    // before or during SDL_GameControllerOpen(). This is fine to ignore.
    return nullptr;
}

void SdlInputHandler::sendGamepadState(GamepadState* state)
{
    // Nothing reaches the host while the stream window is hidden behind the launch curtain.
    // The game is still loading and a launcher may be sitting on a dialog, so a press landing
    // over there is at best wasted and at worst answers a question the user never saw. One
    // guard here rather than at each call site: buttons, axes and sensors all end up through
    // this function.
    if (m_StreamWindowHidden) {
        return;
    }

    SDL_assert(m_GamepadMask == 0x1 || m_MultiController);

    // Handle Select+PS as the clickpad button on PS4/5 controllers without a clickpad mapping
    int buttons = state->buttons;
    if (state->clickpadButtonEmulationEnabled) {
        if (state->buttons == (BACK_FLAG | SPECIAL_FLAG)) {
            buttons = MISC_FLAG;
            state->emulatedClickpadButtonDown = true;
        }
        else if (state->emulatedClickpadButtonDown) {
            buttons &= ~MISC_FLAG;
            state->emulatedClickpadButtonDown = false;
        }
    }

    unsigned char lt = state->lt;
    unsigned char rt = state->rt;
    short lsX = state->lsX;
    short lsY = state->lsY;
    short rsX = state->rsX;
    short rsY = state->rsY;

    // When in single controller mode, merge all gamepad state together
    if (!m_MultiController) {
        for (int i = 0; i < MAX_GAMEPADS; i++) {
            if (m_GamepadState[i].index == state->index) {
                buttons |= m_GamepadState[i].buttons;
                if (lt < m_GamepadState[i].lt) {
                    lt = m_GamepadState[i].lt;
                }
                if (rt < m_GamepadState[i].rt) {
                    rt = m_GamepadState[i].rt;
                }

                // We use abs() here instead of qAbs() for get proper integer promotion to
                // correctly handle abs(-32768), which is not representable in a short.
                if (abs(lsX) < abs(m_GamepadState[i].lsX) || abs(lsY) < abs(m_GamepadState[i].lsY)) {
                    lsX = m_GamepadState[i].lsX;
                    lsY = m_GamepadState[i].lsY;
                }
                if (abs(rsX) < abs(m_GamepadState[i].rsX) || abs(rsY) < abs(m_GamepadState[i].rsY)) {
                    rsX = m_GamepadState[i].rsX;
                    rsY = m_GamepadState[i].rsY;
                }
            }
        }
    }

    LiSendMultiControllerEvent(state->index,
                               m_GamepadMask,
                               buttons,
                               lt,
                               rt,
                               lsX,
                               lsY,
                               rsX,
                               rsY);
}

void SdlInputHandler::sendGamepadBatteryState(GamepadState* state, SDL_JoystickPowerLevel level)
{
    uint8_t batteryPercentage;
    uint8_t batteryState;

    // SDL's battery reporting capabilities are quite limited. Notably, we cannot
    // tell the battery level while charging (or even if a battery is present).
    // We also cannot tell the percentage of charge exactly in any case.
    switch (level)
    {
    case SDL_JOYSTICK_POWER_UNKNOWN:
        batteryState = LI_BATTERY_STATE_UNKNOWN;
        batteryPercentage = LI_BATTERY_PERCENTAGE_UNKNOWN;
        break;
    case SDL_JOYSTICK_POWER_WIRED:
        batteryState = LI_BATTERY_STATE_CHARGING;
        batteryPercentage = LI_BATTERY_PERCENTAGE_UNKNOWN;
        break;
    case SDL_JOYSTICK_POWER_EMPTY:
        batteryState = LI_BATTERY_STATE_DISCHARGING;
        batteryPercentage = 5;
        break;
    case SDL_JOYSTICK_POWER_LOW:
        batteryState = LI_BATTERY_STATE_DISCHARGING;
        batteryPercentage = 20;
        break;
    case SDL_JOYSTICK_POWER_MEDIUM:
        batteryState = LI_BATTERY_STATE_DISCHARGING;
        batteryPercentage = 50;
        break;
    case SDL_JOYSTICK_POWER_FULL:
        batteryState = LI_BATTERY_STATE_DISCHARGING;
        batteryPercentage = 90;
        break;
    default:
        return;
    }

    LiSendControllerBatteryEvent(state->index, batteryState, batteryPercentage);
}

namespace {
// Guard slot lookup against concurrent stopPadMouse()/teardown/unplug on SDL's timer thread.
// Never hold this lock across SDL_AddTimer() or SDL_RemoveTimer().
std::mutex s_PadMouseTimerLock;
GamepadState* s_PadMouseSlots[MAX_GAMEPADS] = {};
uint32_t s_PadMouseGen[MAX_GAMEPADS] = {};
std::atomic<bool> s_PadMouseWindowHidden{false};
}

void SdlInputHandler::setPadMouseWindowHidden(bool hidden)
{
    s_PadMouseWindowHidden.store(hidden, std::memory_order_relaxed);
}

Uint32 SdlInputHandler::mouseEmulationTimerCallback(Uint32 interval, void *param)
{
    const uintptr_t token = reinterpret_cast<uintptr_t>(param);
    const int slot = static_cast<int>(token & 0xFFU);
    const uint32_t gen = static_cast<uint32_t>((token >> 8) & 0xFFFFFFU);
    std::lock_guard<std::mutex> lock(s_PadMouseTimerLock);
    GamepadState* gamepad = (slot >= 0 && slot < MAX_GAMEPADS && s_PadMouseGen[slot] == gen)
            ? s_PadMouseSlots[slot] : nullptr;
    if (gamepad == nullptr) {
        return 0;
    }
    PadMouse::State& pm = gamepad->padMouse;

    // The time that really passed, not the interval asked for: a late wake-up moves the pointer
    // further instead of slowing it down. Capped, so a pause (the PC busy) is not one jump.
    const uint64_t now = SDL_GetPerformanceCounter();
    const float elapsed = (float)((now - pm.lastCounter) / (double)SDL_GetPerformanceFrequency());
    pm.lastCounter = now;

    // 9.2.0: pause stick mouse/scroll while an overlay owns input or the stream window is hidden.
    if (QuickMenuOverlay::anyOpen() || StreamSettingsOverlay::anyOpen()
            || s_PadMouseWindowHidden.load(std::memory_order_relaxed)) {
        return interval;
    }

    pm.updates++;
    pm.activeMs += elapsed * 1000.0f;
    const float dt = qMin(elapsed, 0.03f);

    // The right stick moves the pointer. Let go, the fraction goes too: the next nudge starts clean.
    float x, y;
    PadMouse::stick(gamepad->rsX, -gamepad->rsY, x, y);
    const float tilt = std::sqrt(x * x + y * y);
    if (tilt > 0) {
        const float distance = PadMouse::curve(tilt) / tilt * pm.speed * dt;
        const int moveX = PadMouse::take(pm.carryX, x * distance);
        const int moveY = PadMouse::take(pm.carryY, y * distance);
        if (moveX != 0 || moveY != 0) {
            LiSendMouseMoveEvent((short)moveX, (short)moveY);
        }
    }
    else {
        pm.carryX = pm.carryY = 0;
    }

    // The left stick scrolls, one way at a time: the way it leans the most.
    PadMouse::stick(gamepad->lsX, gamepad->lsY, x, y);
    if (qAbs(x) > qAbs(y)) {
        pm.carryScrollY = 0;
        const float amount = PadMouse::curve(qAbs(x)) * PadMouse::ScrollPerSecond * dt;
        const int units = PadMouse::take(pm.carryScrollX, x < 0 ? -amount : amount, PadMouse::ScrollStep);
        if (units != 0) {
            LiSendHighResHScrollEvent((short)units);
        }
    }
    else if (y != 0) {
        pm.carryScrollX = 0;
        const float amount = PadMouse::curve(qAbs(y)) * PadMouse::ScrollPerSecond * dt;
        const int units = PadMouse::take(pm.carryScrollY, y < 0 ? -amount : amount, PadMouse::ScrollStep);
        if (units != 0) {
            LiSendHighResScrollEvent((short)units);
        }
    }
    else {
        pm.carryScrollX = pm.carryScrollY = 0;
    }

    return interval;
}

/*
 * Mouse control's buttons (9.3.0): the ROG Ally's desktop mode, Marcello's reference —
 *
 *   RB, right stick click   left button          LB   Tab
 *   RT                      right button         LT   Shift + Tab
 *   A   Enter      B   Esc                       left stick click   Shift, held
 *   X   Page down  Y   Page up                   D-pad   arrow keys
 *   View  Windows' keyboard on the screen, on and off (the Ally: M1 + D-pad up, which no other pad has)
 *
 * Until 9.2.1: A left, B right, X middle, LB / RB the side buttons, the D-pad the wheel — which
 * is on the left stick now, and that one moved the pointer like the right.
 */
void SdlInputHandler::padMouseKey(GamepadState* state, short vk, bool down)
{
    // Page up, Page down and the arrows are extended keys, as keyboard.cpp sends them.
    char modifiers = vk >= 0x21 && vk <= 0x28 ? MODIFIER_EXTENDED : 0;
    if (state->padMouse.held & (LS_CLK_FLAG | PAD_MOUSE_LT)) {
        modifiers |= MODIFIER_SHIFT;
    }
    LiSendKeyboardEvent2((short)(0x8000 | vk), down ? KEY_ACTION_DOWN : KEY_ACTION_UP, modifiers, 0);
}

void SdlInputHandler::padMouseButton(GamepadState* state, int source, bool down)
{
    const short k_Shift = 0xA0;
    const short k_Tab = 0x09;
    const int before = state->padMouse.held;

    // Only what this pad pressed is ever let go, and only once.
    if (down == ((before & source) != 0)) {
        return;
    }

    switch (source) {
    case RB_FLAG:
    case RS_CLK_FLAG:
        // Two buttons, one mouse button: the first presses it, the last lets it go.
        if (!(before & (RB_FLAG | RS_CLK_FLAG) & ~source)) {
            LiSendMouseButtonEvent(down ? BUTTON_ACTION_PRESS : BUTTON_ACTION_RELEASE, BUTTON_LEFT);
        }
        break;
    case PAD_MOUSE_RT:
        LiSendMouseButtonEvent(down ? BUTTON_ACTION_PRESS : BUTTON_ACTION_RELEASE, BUTTON_RIGHT);
        break;
    case PAD_MOUSE_LT:
        if (down) {
            state->padMouse.held |= source;
            if (!(before & LS_CLK_FLAG)) padMouseKey(state, k_Shift, true);
            padMouseKey(state, k_Tab, true);
        }
        else {
            padMouseKey(state, k_Tab, false);
            state->padMouse.held &= ~source;
            if (!(before & LS_CLK_FLAG)) padMouseKey(state, k_Shift, false);
        }
        return;
    case LS_CLK_FLAG:
        if (!(before & PAD_MOUSE_LT)) {
            state->padMouse.held = down ? before | source : before & ~source;
            padMouseKey(state, k_Shift, down);
        }
        break;
    case A_FLAG:     padMouseKey(state, 0x0D, down); break;  // Enter
    case B_FLAG:     padMouseKey(state, 0x1B, down); break;  // Esc
    case X_FLAG:     padMouseKey(state, 0x22, down); break;  // Page down
    case Y_FLAG:     padMouseKey(state, 0x21, down); break;  // Page up
    case UP_FLAG:    padMouseKey(state, 0x26, down); break;
    case DOWN_FLAG:  padMouseKey(state, 0x28, down); break;
    case LEFT_FLAG:  padMouseKey(state, 0x25, down); break;
    case RIGHT_FLAG: padMouseKey(state, 0x27, down); break;
    default:
        return;
    }
    state->padMouse.held = down ? before | source : before & ~source;
}

// Everything mouse control holds on the host is let go: it is ending, or a panel takes the pad
// and will swallow the release.
void SdlInputHandler::releasePadMouse(GamepadState* state)
{
    static const int k_Sources[] = {
        RB_FLAG, RS_CLK_FLAG, PAD_MOUSE_RT, A_FLAG, B_FLAG, X_FLAG, Y_FLAG,
        UP_FLAG, DOWN_FLAG, LEFT_FLAG, RIGHT_FLAG, PAD_MOUSE_LT, LS_CLK_FLAG,
    };
    for (int source : k_Sources) {
        padMouseButton(state, source, false);
    }
    state->padMouse.tap = 0;
}

// A button of the pad while mouse control is on; state->buttons already has it.
void SdlInputHandler::handlePadMouseButton(GamepadState* state, int flag, bool down)
{
    PadMouse::State& pm = state->padMouse;
    const int k_Shoulders = LB_FLAG | RB_FLAG;

    if (!down) {
        if (flag == pm.tap) {
            pm.tap = 0;
            if (flag == LB_FLAG) {
                padMouseKey(state, 0x09, true);
                padMouseKey(state, 0x09, false);
            }
            else {
                Session::get()->toggleHostKeyboard();
            }
        }
        padMouseButton(state, flag, false);
        return;
    }

    // LB + RB begins StreamLight's own combinations (the panels, Quit, Pause): from there until
    // both are up nothing reaches the host. It is why LB sends its Tab when it is let go.
    if (!((state->buttons & ~flag) & k_Shoulders)) {
        pm.chord = false;
    }
    if ((state->buttons & k_Shoulders) == k_Shoulders) {
        pm.chord = true;
        releasePadMouse(state);
    }
    if (pm.chord || m_StreamWindowHidden) {
        return;
    }

    if (flag == LB_FLAG) {
        pm.tap = flag;
        return;
    }
    if (flag == BACK_FLAG) {
        // Alone: it may be the start of a combination of the user's, or come with Shift held.
        pm.tap = state->buttons == flag && pm.held == 0 ? flag : 0;
        return;
    }
    pm.tap = 0;
    padMouseButton(state, flag, true);
}

// The triggers, which are axes: a button from TriggerDown to TriggerUp. `blocked` = the press
// is seen but not sent, so a trigger held through a panel does not click when it closes.
void SdlInputHandler::handlePadMouseTriggers(GamepadState* state, bool blocked)
{
    PadMouse::State& pm = state->padMouse;
    // Read here too: a panel opened by LB + RB swallows their release, and a click may be next.
    if (!(state->buttons & (LB_FLAG | RB_FLAG))) {
        pm.chord = false;
    }
    const auto trigger = [&](bool& pressed, int value, int source) {
        const bool now = value >= (pressed ? PadMouse::TriggerUp : PadMouse::TriggerDown);
        if (now == pressed) {
            return;
        }
        pressed = now;
        if (!now || !(blocked || pm.chord)) {
            // As for the buttons: LB or View held under another press sends nothing of its own.
            if (now) pm.tap = 0;
            padMouseButton(state, source, now);
        }
    };
    trigger(pm.leftTrigger, state->lt, PAD_MOUSE_LT);
    trigger(pm.rightTrigger, state->rt, PAD_MOUSE_RT);
}

void SdlInputHandler::startPadMouse(GamepadState* state)
{
    SDL_zero(state->padMouse);
    state->padMouse.lastCounter = SDL_GetPerformanceCounter();
    state->padMouse.speed = m_StreamHeight * PadMouse::HeightsPerSecond;
    // A trigger already down is not a click.
    state->padMouse.leftTrigger = state->lt >= PadMouse::TriggerDown;
    state->padMouse.rightTrigger = state->rt >= PadMouse::TriggerDown;

    if (state->index < 0 || state->index >= MAX_GAMEPADS) {
        return;
    }
    uint32_t gen = 0;
    {
        std::lock_guard<std::mutex> lock(s_PadMouseTimerLock);
        uint32_t nextGen = (s_PadMouseGen[state->index] + 1U) & 0xFFFFFFU;
        gen = nextGen == 0 ? 1U : nextGen;
        s_PadMouseGen[state->index] = gen;
        s_PadMouseSlots[state->index] = state;
    }
    const uintptr_t token = (static_cast<uintptr_t>(gen) << 8) | static_cast<uintptr_t>(state->index);
    state->mouseEmulationTimer = SDL_AddTimer(PadMouse::IntervalMs,
                                              SdlInputHandler::mouseEmulationTimerCallback,
                                              reinterpret_cast<void*>(token));
    if (state->mouseEmulationTimer == 0) {
        std::lock_guard<std::mutex> lock(s_PadMouseTimerLock);
        if (s_PadMouseSlots[state->index] == state && s_PadMouseGen[state->index] == gen) {
            s_PadMouseSlots[state->index] = nullptr;
            uint32_t nextGen = (s_PadMouseGen[state->index] + 1U) & 0xFFFFFFU;
            s_PadMouseGen[state->index] = nextGen == 0 ? 1U : nextGen;
        }
        return;
    }

    SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                "Mouse emulation active (%.0f px/s at full tilt)",
                state->padMouse.speed);
}

void SdlInputHandler::stopPadMouse(GamepadState* state)
{
    const SDL_TimerID timerId = state->mouseEmulationTimer;
    state->mouseEmulationTimer = 0;
    if (timerId != 0) {
        SDL_RemoveTimer(timerId);
    }
    {
        std::lock_guard<std::mutex> lock(s_PadMouseTimerLock);
        if (state->index >= 0 && state->index < MAX_GAMEPADS && s_PadMouseSlots[state->index] == state) {
            s_PadMouseSlots[state->index] = nullptr;
            uint32_t nextGen = (s_PadMouseGen[state->index] + 1U) & 0xFFFFFFU;
            s_PadMouseGen[state->index] = nextGen == 0 ? 1U : nextGen;
        }
    }
    releasePadMouse(state);

    SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                "Mouse emulation deactivated (%u updates, one every %.2f ms)",
                state->padMouse.updates,
                state->padMouse.updates > 0 ? state->padMouse.activeMs / state->padMouse.updates : 0.0f);
}

static void updateAnalogStickAxis(short& value, short newValue, bool& dirty)
{
#ifdef STEAM_LINK
    // Use a deadzone on Steam Link to reduce CPU usage from idle joysticks
    newValue = abs(newValue) < 1500 ? 0 : newValue;
#endif
    dirty |= (newValue != value);
    value = newValue;
}

static void updateTriggerAxis(unsigned char& value, unsigned char newValue, bool& dirty)
{
#ifdef STEAM_LINK
    // Use a deadzone on Steam Link to reduce CPU usage from idle joysticks
    newValue = newValue < 10 ? 0 : newValue;
#endif
    dirty |= (newValue != value);
    value = newValue;
}

void SdlInputHandler::handleControllerAxisEvent(SDL_ControllerAxisEvent* event)
{
    SDL_JoystickID gameControllerId = event->which;
    GamepadState* state = findStateForGamepad(gameControllerId);
    if (state == NULL) {
        return;
    }

    // Batch all pending axis motion events for this gamepad to save CPU time
    SDL_Event nextEvent;
    bool dirty = false;
    for (;;) {
        switch (event->axis)
        {
            case SDL_CONTROLLER_AXIS_LEFTX:
                updateAnalogStickAxis(state->lsX, event->value, dirty);
                break;
            case SDL_CONTROLLER_AXIS_LEFTY:
                // Signed values have one more negative value than
                // positive value, so inverting the sign on -32768
                // could actually cause the value to overflow and
                // wrap around to be negative again. Avoid that by
                // capping the value at 32767.
                updateAnalogStickAxis(state->lsY, -qMax(event->value, (short)-32767), dirty);
                break;
            case SDL_CONTROLLER_AXIS_RIGHTX:
                updateAnalogStickAxis(state->rsX, event->value, dirty);
                break;
            case SDL_CONTROLLER_AXIS_RIGHTY:
                updateAnalogStickAxis(state->rsY, -qMax(event->value, (short)-32767), dirty);
                break;
            case SDL_CONTROLLER_AXIS_TRIGGERLEFT:
                updateTriggerAxis(state->lt, (unsigned char)(event->value * 255UL / 32767), dirty);
                break;
            case SDL_CONTROLLER_AXIS_TRIGGERRIGHT:
                updateTriggerAxis(state->rt, (unsigned char)(event->value * 255UL / 32767), dirty);
                break;
            default:
                SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                            "Unhandled controller axis: %d",
                            event->axis);
                return;
        }

        // Check for another event to batch with
        if (SDL_PeepEvents(&nextEvent, 1, SDL_PEEKEVENT, SDL_CONTROLLERAXISMOTION, SDL_CONTROLLERAXISMOTION) <= 0) {
            break;
        }

        event = &nextEvent.caxis;
        if (event->which != gameControllerId) {
            // Stop batching if a different gamepad interrupts us
            break;
        }

        // Remove the next event to batch
        SDL_PeepEvents(&nextEvent, 1, SDL_GETEVENT, SDL_CONTROLLERAXISMOTION, SDL_CONTROLLERAXISMOTION);
    }

    // The Quick menu (9.2.0): while it is open the right stick chooses on the wheel, and the pad
    // stays where the opening combination left it on the host — neutral — until it closes.
    if (m_QuickMenu != nullptr && m_QuickMenu->isActive()) {
        if (state->mouseEmulationTimer != 0) {
            handlePadMouseTriggers(state, true);
        }
        // rsY is stored with up positive; the menu takes SDL's, down positive.
        m_QuickMenu->pointStick(state->rsX, -state->rsY);
        return;
    }

    if (state->mouseEmulationTimer != 0) {
        handlePadMouseTriggers(state, m_StreamWindowHidden ||
                                      (m_StreamSettings != nullptr && m_StreamSettings->isActive()));
        return;
    }

    if (dirty) {
        sendGamepadState(state);
    }
}

void SdlInputHandler::handleControllerButtonEvent(SDL_ControllerButtonEvent* event)
{
    if (event->button >= SDL_arraysize(k_ButtonMap)) {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                    "No mapping for gamepad button: %u",
                    event->button);
        return;
    }

    GamepadState* state = findStateForGamepad(event->which);
    if (state == NULL) {
        return;
    }

    // The Quick menu (9.2.0, issue #58): while open, the D-pad points, A sends, B closes, and
    // nothing reaches the host. Raw (pre-swap) buttons, as for the panel below. The combination
    // that opened it closes it too, counting only the buttons pressed since.
    if (m_QuickMenu != nullptr && m_QuickMenu->isActive()) {
        releasePadMouse(state);
        if (event->state == SDL_PRESSED) {
            m_QuickMenuHeld |= k_ButtonMap[event->button];
            switch (event->button) {
            case SDL_CONTROLLER_BUTTON_DPAD_UP:    m_QuickMenu->pointDpad(0); break;
            case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: m_QuickMenu->pointDpad(1); break;
            case SDL_CONTROLLER_BUTTON_DPAD_DOWN:  m_QuickMenu->pointDpad(2); break;
            case SDL_CONTROLLER_BUTTON_DPAD_LEFT:  m_QuickMenu->pointDpad(3); break;
            case SDL_CONTROLLER_BUTTON_A:          m_QuickMenu->send();       break;
            case SDL_CONTROLLER_BUTTON_B:          m_QuickMenu->close();      break;
            default: break;
            }
            if (m_PadQuickMenuMask != 0 && m_QuickMenuHeld == m_PadQuickMenuMask) {
                m_QuickMenu->close();
            }
        }
        else {
            m_QuickMenuHeld &= ~k_ButtonMap[event->button];
        }
        state->buttons &= ~k_ButtonMap[event->button];
        return;
    }

    // Live "Stream Settings" overlay: while open, the D-pad / A / B drive the
    // panel and are NOT forwarded to the host. Use the raw (pre-swap) buttons so
    // the south button is always Apply regardless of the swap-face-buttons pref.
    if (m_StreamSettings != nullptr && m_StreamSettings->isActive()) {
        releasePadMouse(state);
        if (event->state == SDL_PRESSED) {
            switch (event->button) {
            case SDL_CONTROLLER_BUTTON_DPAD_UP:    m_StreamSettings->navUp();    break;
            case SDL_CONTROLLER_BUTTON_DPAD_DOWN:  m_StreamSettings->navDown();  break;
            case SDL_CONTROLLER_BUTTON_DPAD_LEFT:  m_StreamSettings->navLeft();  break;
            case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: m_StreamSettings->navRight(); break;
            case SDL_CONTROLLER_BUTTON_A:          m_StreamSettings->apply();    break;
            case SDL_CONTROLLER_BUTTON_B:          m_StreamSettings->cancel();   break;
            case SDL_CONTROLLER_BUTTON_Y:          m_StreamSettings->save();     break;
            default: break;
            }
        }
        // Don't leave this button set in the state we forward to the host.
        state->buttons &= ~k_ButtonMap[event->button];
        return;
    }

    if (m_SwapFaceButtons) {
        switch (event->button) {
        case SDL_CONTROLLER_BUTTON_A:
            event->button = SDL_CONTROLLER_BUTTON_B;
            break;
        case SDL_CONTROLLER_BUTTON_B:
            event->button = SDL_CONTROLLER_BUTTON_A;
            break;
        case SDL_CONTROLLER_BUTTON_X:
            event->button = SDL_CONTROLLER_BUTTON_Y;
            break;
        case SDL_CONTROLLER_BUTTON_Y:
            event->button = SDL_CONTROLLER_BUTTON_X;
            break;
        }
    }

    if (event->state == SDL_PRESSED) {
        state->buttons |= k_ButtonMap[event->button];

        if (event->button == SDL_CONTROLLER_BUTTON_START) {
            state->lastStartDownTime = SDL_GetTicks();
            state->padMouse.tap = 0;
        }
        else if (state->mouseEmulationTimer != 0) {
            handlePadMouseButton(state, k_ButtonMap[event->button], true);
        }
    }
    else {
        state->buttons &= ~k_ButtonMap[event->button];

        if (event->button == SDL_CONTROLLER_BUTTON_START) {
            if (SDL_GetTicks() - state->lastStartDownTime > MOUSE_EMULATION_LONG_PRESS_TIME) {
                if (state->mouseEmulationTimer != 0) {
                    stopPadMouse(state);
                    Session::get()->notifyMouseEmulationMode(false);
                }
                else if (m_GamepadMouse && !m_StreamWindowHidden) {
                    // Send the start button up event to the host, since we won't do it below
                    sendGamepadState(state);

                    startPadMouse(state);
                    Session::get()->notifyMouseEmulationMode(true, state->controller);
                }
            }
        }
        else if (state->mouseEmulationTimer != 0) {
            handlePadMouseButton(state, k_ButtonMap[event->button], false);
        }
    }

    // Handle the configurable quit combo (default Start+Select+L1+R1)
    if (m_PadQuitMask != 0 && state->buttons == m_PadQuitMask && qgetenv("NO_GAMEPAD_QUIT") != "1") {
        SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                    "Detected quit gamepad button combo");

        // Ends the stream and closes the app on the host
        Session::get()->requestEnd(true);

        // Clear buttons down on this gamepad
        LiSendMultiControllerEvent(state->index, m_GamepadMask,
                                   0, 0, 0, 0, 0, 0, 0);
        return;
    }

    // Handle the configurable pause combo (default LB+RB+Y): same way out, app left running.
    // NO_GAMEPAD_QUIT silences it too — it exists to keep the pad from ending a stream at all.
    if (m_PadPauseMask != 0 && state->buttons == m_PadPauseMask && qgetenv("NO_GAMEPAD_QUIT") != "1") {
        SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                    "Detected pause gamepad button combo");

        Session::get()->requestEnd(false);

        // Clear buttons down on this gamepad
        LiSendMultiControllerEvent(state->index, m_GamepadMask,
                                   0, 0, 0, 0, 0, 0, 0);
        return;
    }

    // 9.2.0 (§122.2): the Bar (default LB+RB+Up) and the Card (LB+RB towards its corner), one at
    // a time — the one asked for takes the other's place.
    if (m_PadBarMask != 0 && state->buttons == m_PadBarMask) {
        SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                    "Detected bar toggle gamepad combo");
        Session::get()->togglePerfOverlay(StreamingPreferences::OVL_BAR);
        LiSendMultiControllerEvent(state->index, m_GamepadMask,
                                   0, 0, 0, 0, 0, 0, 0);
        return;
    }
    if (m_PadStatsMask != 0 && state->buttons == m_PadStatsMask) {
        SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                    "Detected card toggle gamepad combo");
        Session::get()->togglePerfOverlay(StreamingPreferences::OVL_CARD);
        LiSendMultiControllerEvent(state->index, m_GamepadMask,
                                   0, 0, 0, 0, 0, 0, 0);
        return;
    }

    // The Quick menu (default LB+RB away from the Card's corner). It and the panel each take the
    // pad while open, so neither can open over the other from the pad.
    if (m_PadQuickMenuMask != 0 && state->buttons == m_PadQuickMenuMask &&
            m_QuickMenu != nullptr && !m_QuickMenu->isActive() &&
            (m_StreamSettings == nullptr || !m_StreamSettings->isActive())) {
        SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                    "Detected quick menu gamepad combo");
        raiseAllKeys();
        if (state->mouseEmulationTimer != 0) {
            releasePadMouse(state);
        }
        m_QuickMenuHeld = 0;
        m_QuickMenu->open(state->controller);

        // Clear buttons down on this gamepad: the host keeps a neutral pad while the menu is open.
        LiSendMultiControllerEvent(state->index, m_GamepadMask,
                                   0, 0, 0, 0, 0, 0, 0);
        return;
    }

    // Handle the configurable stream-settings combo (default LB+RB+Down since 9.2.0)
    if (m_PadStreamSettingsMask != 0 && state->buttons == m_PadStreamSettingsMask &&
            m_StreamSettings != nullptr && !m_StreamSettings->isActive()) {
        SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                    "Detected stream settings gamepad combo");
        raiseAllKeys();
        if (state->mouseEmulationTimer != 0) {
            releasePadMouse(state);
        }

        // Open the live Stream Settings overlay (input is captured while open), its prompts
        // drawn for this pad.
        m_StreamSettings->open(state->controller);

        // Clear buttons down on this gamepad
        LiSendMultiControllerEvent(state->index, m_GamepadMask,
                                   0, 0, 0, 0, 0, 0, 0);
        return;
    }

    // Launch curtain: B ends the wait and shows the host, whatever the host says it is
    // doing. It is the answer to a launch that stalls on something we cannot see — a game's
    // own launcher asking to update, a dialog behind the splash — where the alternative is
    // staring at the curtain until the 90-second cap runs out.
    //
    // Read after the face-button swap on purpose: the swap exists so that the button the
    // user's controller calls B is the one the app calls B, on every vendor.
    if (m_StreamWindowHidden) {
        // Remote unlock: the hidden window is behind a QML PIN pad, and the pad is the whole
        // point — so the controller drives it rather than being dropped. Translated to the
        // same Qt keys a keyboard would send, so the pad needs no separate controller path.
        if (m_UnlockMode) {
            if (event->state == SDL_PRESSED) {
                int key = 0;
                switch (event->button) {
                case SDL_CONTROLLER_BUTTON_DPAD_UP:    key = Qt::Key_Up;     break;
                case SDL_CONTROLLER_BUTTON_DPAD_DOWN:  key = Qt::Key_Down;   break;
                case SDL_CONTROLLER_BUTTON_DPAD_LEFT:  key = Qt::Key_Left;   break;
                case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: key = Qt::Key_Right;  break;
                // Space, not Return (7.0.0, #35): A presses the key under the cursor, while
                // Return from a real keyboard submits the PIN. Sent as Return they could not
                // be told apart, and Enter typed the focused digit instead of signing in.
                case SDL_CONTROLLER_BUTTON_A:          key = Qt::Key_Space;  break;
                case SDL_CONTROLLER_BUTTON_B:          key = Qt::Key_Escape; break;
                default: break;
                }
                if (key != 0) {
                    /*
                     * The Qt window is the one on screen — the stream window is hidden and has
                     * no focus. We are on SDL's pump, so the delivery is queued to the GUI
                     * thread, and there it is SENT rather than posted (05/11/2026): only a sent
                     * event says afterwards whether a control took it, which is what the
                     * navigation sound needs — the same rule as SdlGamepadKeyNavigation::sendKey,
                     * which this path never went through, so the PIN pad had no sounds at all.
                     * UiSound's own filter only hears the real keyboard, so this is one sound.
                     */
                    QMetaObject::invokeMethod(qApp, [key]() {
                        QWindow* w = QGuiApplication::focusWindow();
                        if (w == nullptr && !QGuiApplication::topLevelWindows().isEmpty()) {
                            w = QGuiApplication::topLevelWindows().first();
                        }
                        if (w == nullptr) {
                            return;
                        }
                        const bool wasText = UiSound::focusIsText(w);
                        QKeyEvent press(QEvent::KeyPress, key, Qt::NoModifier);
                        QCoreApplication::sendEvent(w, &press);
                        UiSound::get()->noteKey(w, key, Qt::NoModifier, false,
                                                press.isAccepted(), wasText);
                        QKeyEvent release(QEvent::KeyRelease, key, Qt::NoModifier);
                        QCoreApplication::sendEvent(w, &release);
                    }, Qt::QueuedConnection);
                }
            }
            return;
        }

        if (event->state == SDL_PRESSED && event->button == SDL_CONTROLLER_BUTTON_B) {
            SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                        "B pressed behind the launch curtain: showing the host now");
            Session::get()->revealStreamWindow(true);
        }
        // X is the other half of the answer: B is "let me look at it", X is "I don't want it".
        // A launch can wedge somewhere neither side can see — the host accepting /launch and
        // never answering, a game whose window never comes — and looking at it does not help.
        else if (event->state == SDL_PRESSED && event->button == SDL_CONTROLLER_BUTTON_X) {
            SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                        "X pressed behind the launch curtain: cancelling the launch");
            Session::get()->cancelLaunch();
        }
        return;
    }

    // Only send the gamepad state to the host if it's not in mouse emulation mode
    if (state->mouseEmulationTimer == 0) {
        sendGamepadState(state);
    }
}

#if SDL_VERSION_ATLEAST(2, 0, 14)

void SdlInputHandler::handleControllerSensorEvent(SDL_ControllerSensorEvent* event)
{
    GamepadState* state = findStateForGamepad(event->which);
    if (state == NULL) {
        return;
    }

    switch (event->sensor) {
    case SDL_SENSOR_ACCEL:
        if (state->accelReportPeriodMs &&
                SDL_TICKS_PASSED(event->timestamp, state->lastAccelEventTime + state->accelReportPeriodMs) &&
                memcmp(event->data, state->lastAccelEventData, sizeof(event->data)) != 0) {
            memcpy(state->lastAccelEventData, event->data, sizeof(event->data));
            state->lastAccelEventTime = event->timestamp;

            LiSendControllerMotionEvent((uint8_t)state->index, LI_MOTION_TYPE_ACCEL, event->data[0], event->data[1], event->data[2]);
        }
        break;
    case SDL_SENSOR_GYRO:
        if (state->gyroReportPeriodMs &&
                SDL_TICKS_PASSED(event->timestamp, state->lastGyroEventTime + state->gyroReportPeriodMs) &&
                memcmp(event->data, state->lastGyroEventData, sizeof(event->data)) != 0) {
            memcpy(state->lastGyroEventData, event->data, sizeof(event->data));
            state->lastGyroEventTime = event->timestamp;

            // Convert rad/s to deg/s
            LiSendControllerMotionEvent((uint8_t)state->index, LI_MOTION_TYPE_GYRO,
                                        event->data[0] * 57.2957795f,
                                        event->data[1] * 57.2957795f,
                                        event->data[2] * 57.2957795f);
        }
        break;
    }
}

void SdlInputHandler::handleControllerTouchpadEvent(SDL_ControllerTouchpadEvent* event)
{
    GamepadState* state = findStateForGamepad(event->which);
    if (state == NULL) {
        return;
    }

    uint8_t eventType;
    switch (event->type) {
    case SDL_CONTROLLERTOUCHPADDOWN:
        eventType = LI_TOUCH_EVENT_DOWN;
        break;
    case SDL_CONTROLLERTOUCHPADUP:
        eventType = LI_TOUCH_EVENT_UP;
        break;
    case SDL_CONTROLLERTOUCHPADMOTION:
        eventType = LI_TOUCH_EVENT_MOVE;
        break;
    default:
        return;
    }

    LiSendControllerTouchEvent2((uint8_t)state->index, eventType,
                                (uint8_t)event->touchpad, event->finger,
                                event->x, event->y, event->pressure);
}

#endif

#if SDL_VERSION_ATLEAST(2, 24, 0)

void SdlInputHandler::handleJoystickBatteryEvent(SDL_JoyBatteryEvent* event)
{
    GamepadState* state = findStateForGamepad(event->which);
    if (state == NULL) {
        return;
    }

    sendGamepadBatteryState(state, event->level);
}

#endif

void SdlInputHandler::handleControllerDeviceEvent(SDL_ControllerDeviceEvent* event)
{
    GamepadState* state;

    if (event->type == SDL_CONTROLLERDEVICEADDED) {
        int i;
        const char* name;
        SDL_GameController* controller;
        const char* mapping;
        char guidStr[33];
        uint32_t hapticCaps;

        controller = SDL_GameControllerOpen(event->which);
        if (controller == NULL) {
            SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                         "Failed to open gamepad: %s",
                         SDL_GetError());
            return;
        }

        // SDL_CONTROLLERDEVICEADDED can be reported multiple times for the same
        // gamepad in rare cases, because SDL doesn't fixup the device index in
        // the SDL_CONTROLLERDEVICEADDED event if an unopened gamepad disappears
        // before we've processed the add event.
        for (int i = 0; i < MAX_GAMEPADS; i++) {
            if (m_GamepadState[i].controller == controller) {
                SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                            "Received duplicate add event for controller index: %d",
                            event->which);
                SDL_GameControllerClose(controller);
                return;
            }
        }

        // We used to use SDL_GameControllerGetPlayerIndex() here but that
        // can lead to strange issues due to bugs in Windows where an Xbox
        // controller will join as player 2, even though no player 1 controller
        // is connected at all. This pretty much screws any attempt to use
        // the gamepad in single player games, so just assign them in order from 0.
        i = 0;

        for (; i < MAX_GAMEPADS; i++) {
            SDL_assert(m_GamepadState[i].controller != controller);
            if (m_GamepadState[i].controller == NULL) {
                // Found an empty slot
                break;
            }
        }

        if (i == MAX_GAMEPADS) {
            SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                         "No open gamepad slots found!");
            SDL_GameControllerClose(controller);
            return;
        }

        SDL_JoystickGetGUIDString(SDL_JoystickGetGUID(SDL_GameControllerGetJoystick(controller)),
                                  guidStr, sizeof(guidStr));
        if (m_IgnoreDeviceGuids.contains(guidStr, Qt::CaseInsensitive))
        {
            SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                        "Skipping ignored device with GUID: %s",
                        guidStr);
            SDL_GameControllerClose(controller);
            return;
        }

        state = &m_GamepadState[i];
        if (m_MultiController) {
            state->index = i;

#if SDL_VERSION_ATLEAST(2, 0, 12)
            // This will change indicators on the controller to show the assigned
            // player index. For Xbox 360 controllers, that means updating the LED
            // ring to light up the corresponding quadrant for this player.
            SDL_GameControllerSetPlayerIndex(controller, state->index);
#endif
        }
        else {
            // Always player 1 in single controller mode
            state->index = 0;
        }

        state->controller = controller;
        state->jsId = SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(state->controller));

        hapticCaps = 0;
#if SDL_VERSION_ATLEAST(2, 0, 18)
        hapticCaps |= SDL_GameControllerHasRumble(controller) ? ML_HAPTIC_GC_RUMBLE : 0;
        hapticCaps |= SDL_GameControllerHasRumbleTriggers(controller) ? ML_HAPTIC_GC_TRIGGER_RUMBLE : 0;
#elif SDL_VERSION_ATLEAST(2, 0, 9)
        // Perform a tiny rumbles to see if haptics are supported.
        // NB: We cannot use zeros for rumble intensity or SDL will not actually call the JS driver
        // and we'll get a (potentially false) success value returned.
        hapticCaps |= SDL_GameControllerRumble(controller, 1, 1, 1) == 0 ? ML_HAPTIC_GC_RUMBLE : 0;
#if SDL_VERSION_ATLEAST(2, 0, 14)
        hapticCaps |= SDL_GameControllerRumbleTriggers(controller, 1, 1, 1) == 0 ? ML_HAPTIC_GC_TRIGGER_RUMBLE : 0;
#endif
#else
        state->haptic = SDL_HapticOpenFromJoystick(SDL_GameControllerGetJoystick(state->controller));
        state->hapticEffectId = -1;
        state->hapticMethod = GAMEPAD_HAPTIC_METHOD_NONE;
        if (state->haptic != nullptr) {
            // Query for supported haptic effects
            hapticCaps = SDL_HapticQuery(state->haptic);
            hapticCaps |= SDL_HapticRumbleSupported(state->haptic) ?
                            ML_HAPTIC_SIMPLE_RUMBLE : 0;

            if ((SDL_HapticQuery(state->haptic) & SDL_HAPTIC_LEFTRIGHT) == 0) {
                if (SDL_HapticRumbleSupported(state->haptic)) {
                    if (SDL_HapticRumbleInit(state->haptic) == 0) {
                        state->hapticMethod = GAMEPAD_HAPTIC_METHOD_SIMPLERUMBLE;
                    }
                }
                if (state->hapticMethod == GAMEPAD_HAPTIC_METHOD_NONE) {
                    SDL_HapticClose(state->haptic);
                    state->haptic = nullptr;
                }
            } else {
                state->hapticMethod = GAMEPAD_HAPTIC_METHOD_LEFTRIGHT;
            }
        }
        else {
            hapticCaps = 0;
        }
#endif

        mapping = SDL_GameControllerMapping(state->controller);
        name = SDL_GameControllerName(state->controller);

        uint16_t vendorId = SDL_GameControllerGetVendor(state->controller);
        uint16_t productId = SDL_GameControllerGetProduct(state->controller);
        SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                    "Gamepad %d (player %d) is: %s (VID/PID: 0x%.4x/0x%.4x) (haptic capabilities: 0x%x) (mapping: %s -> %s)",
                    i,
                    state->index,
                    name != nullptr ? name : "<null>",
                    vendorId,
                    productId,
                    hapticCaps,
                    guidStr,
                    mapping != nullptr ? mapping : "<null>");
        if (mapping != nullptr) {
            SDL_free((void*)mapping);
        }

        // DualSense waveform haptics (7.0.0, from Nonary): Bluetooth through SAxense
        // reports on SDL's own HID path, USB through the pad's 4-channel audio endpoint.
        // Before the arrival event, which advertises LI_CCAP_HAPTICS_PCM.
        state->hapticsAttached = DualSenseHaptics::attach(state->index, state->controller);

        // Add this gamepad to the gamepad mask
        if (m_MultiController) {
            // NB: Don't assert that it's unset here because we will already
            // have the mask set for initially attached gamepads to avoid confusing
            // apps running on the host.
            m_GamepadMask |= (1 << state->index);
        }
        else {
            SDL_assert(m_GamepadMask == 0x1);
        }

        SDL_JoystickPowerLevel powerLevel = SDL_JoystickCurrentPowerLevel(SDL_GameControllerGetJoystick(state->controller));

#if SDL_VERSION_ATLEAST(2, 0, 14)
        // On SDL 2.0.14 and later, we can provide enhanced controller information to the host PC
        // for it to use as a hint for the type of controller to emulate.
        uint32_t supportedButtonFlags = 0;
        for (int i = 0; i < (int)SDL_arraysize(k_ButtonMap); i++) {
            if (SDL_GameControllerHasButton(state->controller, (SDL_GameControllerButton)i)) {
                supportedButtonFlags |= k_ButtonMap[i];
            }
        }

        uint32_t capabilities = 0;
        if (SDL_GameControllerGetBindForAxis(state->controller, SDL_CONTROLLER_AXIS_TRIGGERLEFT).bindType == SDL_CONTROLLER_BINDTYPE_AXIS ||
            SDL_GameControllerGetBindForAxis(state->controller, SDL_CONTROLLER_AXIS_TRIGGERRIGHT).bindType == SDL_CONTROLLER_BINDTYPE_AXIS) {
            // We assume these are analog triggers if the binding is to an axis rather than a button
            capabilities |= LI_CCAP_ANALOG_TRIGGERS;
        }
        if (hapticCaps & ML_HAPTIC_GC_RUMBLE) {
            capabilities |= LI_CCAP_RUMBLE;
        }
        if (hapticCaps & ML_HAPTIC_GC_TRIGGER_RUMBLE) {
            capabilities |= LI_CCAP_TRIGGER_RUMBLE;
        }
        if (SDL_GameControllerGetNumTouchpads(state->controller) > 0) {
            capabilities |= LI_CCAP_TOUCHPAD;
            if (SDL_GameControllerGetNumTouchpads(state->controller) > 1) {
                capabilities |= LI_CCAP_DUAL_TOUCHPAD;
            }
        }
        if (SDL_GameControllerHasSensor(state->controller, SDL_SENSOR_ACCEL)) {
            capabilities |= LI_CCAP_ACCEL;
        }
        if (SDL_GameControllerHasSensor(state->controller, SDL_SENSOR_GYRO)) {
            capabilities |= LI_CCAP_GYRO;
        }
        if (powerLevel != SDL_JOYSTICK_POWER_UNKNOWN || SDL_VERSION_ATLEAST(2, 24, 0)) {
            capabilities |= LI_CCAP_BATTERY_STATE;
        }
        if (SDL_GameControllerHasLED(state->controller)) {
            capabilities |= LI_CCAP_RGB_LED;
        }
        if (state->hapticsAttached) {
            capabilities |= LI_CCAP_HAPTICS_PCM;
        }

        uint8_t type;
        switch (SDL_GameControllerGetType(state->controller)) {
        case SDL_CONTROLLER_TYPE_XBOX360:
        case SDL_CONTROLLER_TYPE_XBOXONE:
            type = LI_CTYPE_XBOX;
            break;
        case SDL_CONTROLLER_TYPE_PS3:
        case SDL_CONTROLLER_TYPE_PS4:
        case SDL_CONTROLLER_TYPE_PS5:
            type = LI_CTYPE_PS;
            break;
        case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_PRO:
#if SDL_VERSION_ATLEAST(2, 24, 0)
        case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
        case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT:
        case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_PAIR:
#endif
            type = LI_CTYPE_NINTENDO;
            break;
        default:
            // These Steam Controller VID/PID combos come from SDL's controller_list.h
            // TODO: Use SDL_GAMEPAD_TYPE_STEAM on SDL 3.6+
            if (vendorId == 0x28de) {
                switch (productId) {
                case 0x1101:
                case 0x1102:
                case 0x1105:
                case 0x1106:
                case 0x1142:
                case 0x1201:
                case 0x1202:
                case 0x1205:
                case 0x1302:
                case 0x1303:
                case 0x1304:
                case 0x1305:
                    type = LI_CTYPE_STEAM;
                    break;
                default:
                    type = LI_CTYPE_UNKNOWN;
                    break;
                }
            }
            else {
                type = LI_CTYPE_UNKNOWN;
            }
            break;
        }

        // If this is a PlayStation controller that doesn't have a touchpad button mapped,
        // we'll allow the Select+PS button combo to act as the touchpad.
        state->clickpadButtonEmulationEnabled =
#if SDL_VERSION_ATLEAST(2, 0, 14)
            SDL_GameControllerGetBindForButton(state->controller, SDL_CONTROLLER_BUTTON_TOUCHPAD).bindType == SDL_CONTROLLER_BINDTYPE_NONE &&
#endif
            type == LI_CTYPE_PS;

        LiSendControllerArrivalEvent(state->index, m_GamepadMask, type, supportedButtonFlags, capabilities);
#else

        // Send an empty event to tell the PC we've arrived
        sendGamepadState(state);
#endif

        // Send a power level if it's known at this time
        if (powerLevel != SDL_JOYSTICK_POWER_UNKNOWN) {
            sendGamepadBatteryState(state, powerLevel);
        }
    }
    else if (event->type == SDL_CONTROLLERDEVICEREMOVED) {
        state = findStateForGamepad(event->which);
        if (state != NULL) {
            if (state->mouseEmulationTimer != 0) {
                Session::get()->notifyMouseEmulationMode(false);
                stopPadMouse(state);
            }

            // The waveform worker may still touch the controller: join it first.
            if (state->hapticsAttached) DualSenseHaptics::detach(state->index);
            SDL_GameControllerClose(state->controller);

#if !SDL_VERSION_ATLEAST(2, 0, 9)
            if (state->haptic != nullptr) {
                SDL_HapticClose(state->haptic);
            }
#endif

            // Remove this from the gamepad mask in MC-mode
            if (m_MultiController) {
                SDL_assert(m_GamepadMask & (1 << state->index));
                m_GamepadMask &= ~(1 << state->index);
            }
            else {
                SDL_assert(m_GamepadMask == 0x1);
            }

            SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                        "Gamepad %d is gone",
                        state->index);

            // Send a final event to let the PC know this gamepad is gone
            LiSendMultiControllerEvent(state->index, m_GamepadMask,
                                       0, 0, 0, 0, 0, 0, 0);

            // Clear all remaining state from this slot
            SDL_memset(state, 0, sizeof(*state));
        }
    }
}

void SdlInputHandler::handleJoystickArrivalEvent(SDL_JoyDeviceEvent* event)
{
    SDL_assert(event->type == SDL_JOYDEVICEADDED);

    if (!SDL_IsGameController(event->which)) {
        char guidStr[33];
        SDL_JoystickGetGUIDString(SDL_JoystickGetDeviceGUID(event->which),
                                  guidStr, sizeof(guidStr));
        const char* name = SDL_JoystickNameForIndex(event->which);
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                    "Joystick discovered with no mapping: %s %s",
                    name ? name : "<UNKNOWN>",
                    guidStr);
        SDL_Joystick* joy = SDL_JoystickOpen(event->which);
        if (joy != nullptr) {
            SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                        "Number of axes: %d | Number of buttons: %d | Number of hats: %d",
                        SDL_JoystickNumAxes(joy), SDL_JoystickNumButtons(joy),
                        SDL_JoystickNumHats(joy));
            SDL_JoystickClose(joy);
        }
        else {
            SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                        "Unable to open joystick for query: %s",
                        SDL_GetError());
        }
    }
}

void SdlInputHandler::rumble(unsigned short controllerNumber, unsigned short lowFreqMotor, unsigned short highFreqMotor)
{
    // Make sure the controller number is within our supported count
    if (controllerNumber >= MAX_GAMEPADS) {
        return;
    }

    // A waveform being played takes precedence over legacy rumble (7.0.0, from Nonary).
    if (DualSenseHaptics::playing(controllerNumber)) {
        return;
    }

#if SDL_VERSION_ATLEAST(2, 0, 9)
    if (m_GamepadState[controllerNumber].controller != nullptr) {
        SDL_GameControllerRumble(m_GamepadState[controllerNumber].controller, lowFreqMotor, highFreqMotor, 30000);
    }
#else
    // Check if the controller supports haptics (and if the controller exists at all)
    SDL_Haptic* haptic = m_GamepadState[controllerNumber].haptic;
    if (haptic == nullptr) {
        return;
    }

    // Stop the last effect we played
    if (m_GamepadState[controllerNumber].hapticMethod == GAMEPAD_HAPTIC_METHOD_LEFTRIGHT) {
        if (m_GamepadState[controllerNumber].hapticEffectId >= 0) {
            SDL_HapticDestroyEffect(haptic, m_GamepadState[controllerNumber].hapticEffectId);
        }
    } else if (m_GamepadState[controllerNumber].hapticMethod == GAMEPAD_HAPTIC_METHOD_SIMPLERUMBLE) {
        SDL_HapticRumbleStop(haptic);
    }

    // If this callback is telling us to stop both motors, don't bother queuing a new effect
    if (lowFreqMotor == 0 && highFreqMotor == 0) {
        return;
    }

    if (m_GamepadState[controllerNumber].hapticMethod == GAMEPAD_HAPTIC_METHOD_LEFTRIGHT) {
        SDL_HapticEffect effect;
        SDL_memset(&effect, 0, sizeof(effect));
        effect.type = SDL_HAPTIC_LEFTRIGHT;

        // The effect should last until we are instructed to stop or change it
        effect.leftright.length = SDL_HAPTIC_INFINITY;

        // SDL haptics range from 0-32767 but XInput uses 0-65535, so divide by 2 to correct for SDL's scaling
        effect.leftright.large_magnitude = lowFreqMotor / 2;
        effect.leftright.small_magnitude = highFreqMotor / 2;

        // Play the new effect
        m_GamepadState[controllerNumber].hapticEffectId = SDL_HapticNewEffect(haptic, &effect);
        if (m_GamepadState[controllerNumber].hapticEffectId >= 0) {
            SDL_HapticRunEffect(haptic, m_GamepadState[controllerNumber].hapticEffectId, 1);
        }
    } else if (m_GamepadState[controllerNumber].hapticMethod == GAMEPAD_HAPTIC_METHOD_SIMPLERUMBLE) {
        SDL_HapticRumblePlay(haptic,
                             std::min(1.0, (GAMEPAD_HAPTIC_SIMPLE_HIFREQ_MOTOR_WEIGHT*highFreqMotor +
                                            GAMEPAD_HAPTIC_SIMPLE_LOWFREQ_MOTOR_WEIGHT*lowFreqMotor) / 65535.0),
                             SDL_HAPTIC_INFINITY);
    }
#endif
}

void SdlInputHandler::rumbleTriggers(uint16_t controllerNumber, uint16_t leftTrigger, uint16_t rightTrigger)
{
    // Make sure the controller number is within our supported count
    if (controllerNumber >= MAX_GAMEPADS) {
        return;
    }

#if SDL_VERSION_ATLEAST(2, 0, 14)
    if (m_GamepadState[controllerNumber].controller != nullptr) {
        SDL_GameControllerRumbleTriggers(m_GamepadState[controllerNumber].controller, leftTrigger, rightTrigger, 30000);
    }
#endif
}

void SdlInputHandler::setMotionEventState(uint16_t controllerNumber, uint8_t motionType, uint16_t reportRateHz)
{
    // Make sure the controller number is within our supported count
    if (controllerNumber >= MAX_GAMEPADS) {
        return;
    }

    uint16_t reportRateHzLimit;
    if (Utils::getEnvironmentVariableOverride("SENSOR_REPORT_RATE_LIMIT_HZ", &reportRateHzLimit) &&
        reportRateHz > reportRateHzLimit) {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                    "Sensor report rate limited to %u Hz by environment variable",
                    reportRateHzLimit);
        reportRateHz = reportRateHzLimit;
    }

#if SDL_VERSION_ATLEAST(2, 0, 14)
    if (m_GamepadState[controllerNumber].controller != nullptr) {
        uint8_t reportPeriodMs = reportRateHz ? (1000 / reportRateHz) : 0;

        switch (motionType) {
        case LI_MOTION_TYPE_ACCEL:
            m_GamepadState[controllerNumber].accelReportPeriodMs = reportPeriodMs;
            SDL_GameControllerSetSensorEnabled(m_GamepadState[controllerNumber].controller, SDL_SENSOR_ACCEL, reportRateHz ? SDL_TRUE : SDL_FALSE);
            break;

        case LI_MOTION_TYPE_GYRO:
            m_GamepadState[controllerNumber].gyroReportPeriodMs = reportPeriodMs;
            SDL_GameControllerSetSensorEnabled(m_GamepadState[controllerNumber].controller, SDL_SENSOR_GYRO, reportRateHz ? SDL_TRUE : SDL_FALSE);
            break;
        }
    }
#endif
}

void SdlInputHandler::setControllerLED(uint16_t controllerNumber, uint8_t r, uint8_t g, uint8_t b)
{
    // Make sure the controller number is within our supported count
    if (controllerNumber >= MAX_GAMEPADS) {
        return;
    }

#if SDL_VERSION_ATLEAST(2, 0, 14)
    if (m_GamepadState[controllerNumber].controller != nullptr) {
        SDL_GameControllerSetLED(m_GamepadState[controllerNumber].controller, r, g, b);
    }
#endif
}

void SdlInputHandler::setAdaptiveTriggers(uint16_t controllerNumber, DualSenseOutputReport *report){

#if SDL_VERSION_ATLEAST(2, 0, 16)
        // Make sure the controller number is within our supported count
    if (controllerNumber < MAX_GAMEPADS &&
        // and we have a valid controller
        m_GamepadState[controllerNumber].controller != nullptr &&
        // and it's a PS5 controller
        SDL_GameControllerGetType(m_GamepadState[controllerNumber].controller) == SDL_CONTROLLER_TYPE_PS5) {
        SDL_GameControllerSendEffect(m_GamepadState[controllerNumber].controller, report, sizeof(*report));
    }
#endif

    SDL_free(report);
}

QString SdlInputHandler::getUnmappedGamepads()
{
    QString ret;

    if (SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER) != 0) {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                     "SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER) failed: %s",
                     SDL_GetError());
    }

    MappingManager mappingManager;
    mappingManager.applyMappings();

    int numJoysticks = SDL_NumJoysticks();
    for (int i = 0; i < numJoysticks; i++) {
        if (!SDL_IsGameController(i)) {
            char guidStr[33];
            SDL_JoystickGetGUIDString(SDL_JoystickGetDeviceGUID(i),
                                      guidStr, sizeof(guidStr));
            const char* name = SDL_JoystickNameForIndex(i);
            SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                        "Unmapped joystick: %s %s",
                        name ? name : "<UNKNOWN>",
                        guidStr);
            SDL_Joystick* joy = SDL_JoystickOpen(i);
            if (joy != nullptr) {
                int numButtons = SDL_JoystickNumButtons(joy);
                int numHats = SDL_JoystickNumHats(joy);
                int numAxes = SDL_JoystickNumAxes(joy);

                SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                            "Number of axes: %d | Number of buttons: %d | Number of hats: %d",
                            numAxes, numButtons, numHats);

                if ((numAxes >= 4 && numAxes <= 8) && numButtons >= 8 && numHats <= 1) {
                    SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                                "Joystick likely to be an unmapped game controller");
                    if (!ret.isEmpty()) {
                        ret += ", ";
                    }

                    ret += name;
                }

                SDL_JoystickClose(joy);
            }
            else {
                SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                            "Unable to open joystick for query: %s",
                            SDL_GetError());
            }
        }
    }

    SDL_QuitSubSystem(SDL_INIT_GAMECONTROLLER);

    // Flush stale events so they aren't processed by the main session event loop
    SDL_FlushEvents(SDL_JOYDEVICEADDED, SDL_JOYDEVICEREMOVED);
    SDL_FlushEvents(SDL_CONTROLLERDEVICEADDED, SDL_CONTROLLERDEVICEREMAPPED);

    return ret;
}

int SdlInputHandler::getAttachedGamepadMask()
{
    int count;
    int mask;

    if (!m_MultiController) {
        // Player 1 is always present in non-MC mode
        return 0x1;
    }

    count = mask = 0;
    int numJoysticks = SDL_NumJoysticks();
    for (int i = 0; i < numJoysticks; i++) {
        if (SDL_IsGameController(i)) {
            char guidStr[33];
            SDL_JoystickGetGUIDString(SDL_JoystickGetDeviceGUID(i),
                                      guidStr, sizeof(guidStr));

            if (!m_IgnoreDeviceGuids.contains(guidStr, Qt::CaseInsensitive))
            {
                mask |= (1 << count++);
            }
        }
    }

    return mask;
}
