#pragma once

#include <cmath>
#include <cstdint>

/*
 * Mouse control with the controller (Start held, Settings → Input) — the arithmetic, 9.3.0.
 *
 * Until 9.2.1 this was Moonlight's: one move every 50 ms (20 a second, against a stream of 60 to
 * 120 frames), each axis through its own cube and its own dead zone, the fraction of a pixel
 * thrown away. So the pointer jumped, diagonals bent towards the axes, and nothing at all moved
 * until a third of the stick's travel. Now the stick is a VELOCITY: read every few milliseconds,
 * multiplied by the time that really passed, one round dead zone, the fraction carried over.
 *
 * The buttons are those of the ROG Ally's desktop mode (Marcello, 22/12/2026), in gamepad.cpp.
 */
namespace PadMouse {

// How often the sticks are read. Well under a frame, so every frame of the stream carries about
// the same number of steps: at 8 ms against 120 FPS one frame in 24 would get two.
constexpr uint32_t IntervalMs = 2;

// The stick's rest: a circle, not a cross. Past Full the stick counts as all the way over —
// few pads reach 1.0 in every direction.
constexpr float DeadZone = 0.15f;
constexpr float Full = 0.95f;

// Full tilt crosses the stream's height this many times a second.
constexpr float HeightsPerSecond = 1.5f;

// Full tilt of the left stick, in wheel units a second (120 = one notch), and the least it sends
// at once: some programs round a smaller step down to nothing.
constexpr float ScrollPerSecond = 1800.0f;
constexpr int ScrollStep = 30;

// A trigger is a button from here, and stops being one from there.
constexpr int TriggerDown = 100;
constexpr int TriggerUp = 60;

// Where the stick points, 0..1 long, the dead zone taken off and the direction untouched.
inline void stick(int rawX, int rawY, float& x, float& y)
{
    const float fx = rawX / 32767.0f;
    const float fy = rawY / 32767.0f;
    const float len = std::sqrt(fx * fx + fy * fy);
    if (len <= DeadZone) {
        x = y = 0.0f;
        return;
    }
    const float tilt = std::fmin(1.0f, (len - DeadZone) / (Full - DeadZone));
    x = fx / len * tilt;
    y = fy / len * tilt;
}

// Tilt → share of the full speed: nearly flat at first, for a close button on a 4K desktop, and
// steep at the end, to cross it. Half the travel is about a fifth of the speed.
inline float curve(float tilt)
{
    return 0.12f * tilt + 0.88f * std::pow(tilt, 2.5f);
}

// Whole units out of `carry` + `amount`; what is left stays in `carry`.
inline int take(float& carry, float amount, int step = 1)
{
    carry += amount;
    const int units = (int)(carry / step) * step;
    carry -= units;
    return units;
}

// Kept inside GamepadState, which SDL_zero()s itself: plain values only.
struct State {
    // The timer's thread, from the moment it starts.
    uint64_t lastCounter;
    float speed;                    // pixels a second, at full tilt
    float carryX, carryY;
    float carryScrollX, carryScrollY;
    uint32_t updates;               // for the log, with activeMs
    float activeMs;

    // The event loop's thread.
    int held;                       // what is down on the host because of this pad
    bool chord;                     // LB + RB: a StreamLight shortcut, nothing goes to the host
    int tap;                        // LB or View, down: what it sends goes out when it is let go
    bool leftTrigger, rightTrigger; // past TriggerDown
};

}
