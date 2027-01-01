// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Which device the player uses now (platform/active_device.h): the game starts on the gamepad; a
// key that plays, a click, the wheel or a real push of the mouse switches to the keyboard and
// mouse; a gamepad or a finger switches back; system keys, a nudge and SDL's own motion do not.
// The key numbers are SDL scancodes, and the times and distances are picked on either side of the
// switch's own thresholds.
#include <cstdint>

#include "platform/active_device.h"
#include "tests/check.h"

namespace {

using openrac::platform::ActiveDevice;
using openrac::platform::DeviceSwitch;
using openrac::platform::plays_with_key;

// One millisecond in the nanoseconds the switch is given.
constexpr std::uint64_t kMs = 1'000'000;

// Checks that keys that play the game count as the keyboard, and system and port keys do not.
void test_keys() {
    CHECK(plays_with_key(4));     // A
    CHECK(plays_with_key(26));    // W
    CHECK(plays_with_key(44));    // Space
    CHECK(plays_with_key(41));    // Escape
    CHECK(plays_with_key(82));    // Up
    CHECK(plays_with_key(225));   // Left Shift
    CHECK(!plays_with_key(58));   // F1
    CHECK(!plays_with_key(69));   // F12
    CHECK(!plays_with_key(227));  // Left Windows / Cmd
    CHECK(!plays_with_key(226));  // Left Alt (Alt+Tab)
    CHECK(!plays_with_key(230));  // Right Alt
    CHECK(!plays_with_key(128));  // Volume Up
    CHECK(!plays_with_key(270));  // AC Back (a phone's Back)
}

// Checks that a new switch starts on the gamepad with no change to report.
void test_starts_on_gamepad() {
    DeviceSwitch d;

    CHECK(d.active() == ActiveDevice::Gamepad);
    CHECK(!d.take_changed());
}

// Checks that a playing key, a click or the wheel picks the keyboard, and a pad or a touch the pad.
void test_keyboard_and_back() {
    DeviceSwitch d;

    d.key(58, 10 * kMs);  // F1: the port's key
    CHECK(d.active() == ActiveDevice::Gamepad);
    d.key(26, 20 * kMs);  // W
    CHECK(d.active() == ActiveDevice::KeyboardMouse);
    CHECK(d.take_changed());
    CHECK(!d.take_changed());
    d.gamepad(30 * kMs);
    CHECK(d.active() == ActiveDevice::Gamepad);
    CHECK(d.take_changed());
    d.mouse_button(40 * kMs);
    CHECK(d.active() == ActiveDevice::KeyboardMouse);
    d.touch(50 * kMs);
    CHECK(d.active() == ActiveDevice::Gamepad);
    d.wheel(60 * kMs);
    CHECK(d.active() == ActiveDevice::KeyboardMouse);
}

// Checks that only a real push of the mouse picks the keyboard, not a nudge or SDL's own motion.
void test_motion() {
    DeviceSwitch d;

    // A nudge: three pixels, then three more long after.
    d.mouse_motion(3.0f, 0.0f, 100 * kMs);
    d.mouse_motion(0.0f, 3.0f, 600 * kMs);
    CHECK(d.active() == ActiveDevice::Gamepad);
    CHECK(d.last_motion() == 600 * kMs);
    // A push: six pixels within a quarter of a second.
    d.mouse_motion(2.0f, 2.0f, 700 * kMs);
    d.mouse_motion(3.0f, 0.0f, 750 * kMs);
    CHECK(d.active() == ActiveDevice::KeyboardMouse);
    // SDL's motion as the cursor is let go does not count, nor move the last motion.
    d.gamepad(800 * kMs);
    d.settle(800 * kMs);
    d.mouse_motion(400.0f, 300.0f, 850 * kMs);
    CHECK(d.active() == ActiveDevice::Gamepad);
    CHECK(d.last_motion() == 750 * kMs);
    d.mouse_motion(10.0f, 0.0f, 950 * kMs);
    CHECK(d.active() == ActiveDevice::KeyboardMouse);
}

// Checks that a mouse and a stick used at the same time switch a few times, not at every
// event (each switch repaints the button icons), and that the pad takes over once the mouse rests.
void test_both_at_once() {
    DeviceSwitch d;
    int changes = 0;

    // Three seconds of aiming with the mouse while a stick moves the hero.
    for (std::uint64_t ms = 1000; ms < 4000; ms += 8) {
        d.mouse_motion(8.0f, 0.0f, ms * kMs);
        changes += d.take_changed() ? 1 : 0;
        d.gamepad((ms + 4) * kMs);
        changes += d.take_changed() ? 1 : 0;
    }

    CHECK(changes == 1 + 2 * DeviceSwitch::kBackAndForth);
    CHECK(d.active() == ActiveDevice::KeyboardMouse);
    d.gamepad(4900 * kMs);
    CHECK(d.active() == ActiveDevice::KeyboardMouse);
    d.gamepad(5100 * kMs);
    CHECK(d.active() == ActiveDevice::Gamepad);
    // No keyboard left for this player: at once.
    d.key(26, 5200 * kMs);
    d.keyboard_gone();
    CHECK(d.active() == ActiveDevice::Gamepad);
}

}  // namespace

int main() {
    test_keys();
    test_starts_on_gamepad();
    test_keyboard_and_back();
    test_motion();
    test_both_at_once();

    return openrac::test::result();
}
