// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The platform layer without a window: the DualShock 2 state and its read
// buffer, the keyboard table, the conversions from SDL's ranges, and the
// frame pacer on a fake clock.

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <memory>
#include <tuple>
#include <utility>
#include <vector>

#include <SDL3/SDL.h>

#include "check.h"
#include "platform/clock.h"
#include "platform/input.h"
#include "platform/pad.h"
#include "platform/window.h"

namespace {

using namespace openrac::platform;

// Pins the buttons' bits in the console's order and the pad's held buttons and pressures.
void pad_bits() {
    // The console's order: Select is bit 0, Left bit 7, L2 bit 8, Square bit 15.
    CHECK(static_cast<std::uint16_t>(Button::Select) == 0x0001);
    CHECK(static_cast<std::uint16_t>(Button::Start) == 0x0008);
    CHECK(static_cast<std::uint16_t>(Button::Up) == 0x0010);
    CHECK(static_cast<std::uint16_t>(Button::Left) == 0x0080);
    CHECK(static_cast<std::uint16_t>(Button::L2) == 0x0100);
    CHECK(static_cast<std::uint16_t>(Button::R1) == 0x0800);
    CHECK(static_cast<std::uint16_t>(Button::Triangle) == 0x1000);
    CHECK(static_cast<std::uint16_t>(Button::Cross) == 0x4000);
    CHECK(static_cast<std::uint16_t>(Button::Square) == 0x8000);

    Pad pad;

    CHECK(pad.buttons == 0xFFFF);  // active low: nothing held
    pad.set(Button::Cross, true, 0xC0);
    pad.set(Button::Start, true);
    CHECK(pad.held(Button::Cross));
    CHECK(pad.held(Button::Start));
    CHECK(!pad.held(Button::Circle));
    CHECK(pad.buttons == static_cast<std::uint16_t>(0xFFFF & ~0x4000 & ~0x0008));
    CHECK(pad.pressure[static_cast<std::size_t>(Pressure::Cross)] == 0xC0);
    pad.set(Button::Cross, false);
    CHECK(!pad.held(Button::Cross));
    CHECK(pad.pressure[static_cast<std::size_t>(Pressure::Cross)] == 0);
    CHECK(pressure_of(Button::Select) == Pressure::Count);
    CHECK(pressure_of(Button::R2) == Pressure::R2);
}

// Pins the bytes of the pad's read buffer, disconnected and with buttons, sticks and pressures.
void read_buffer() {
    Pad pad;
    std::array<std::uint8_t, kPadBufferSize> out{};

    pad.write_read_buffer(out);
    CHECK(out[0] == 0xFF);  // disconnected: a failed read

    pad.connected = true;
    pad.set(Button::Left, true, 0x55);
    pad.set(Button::R2, true, 0x99);
    pad.left_x = 0x00;
    pad.right_y = 0xFF;
    pad.write_read_buffer(out);
    CHECK(out[0] == 0x00);
    CHECK(out[1] == kModePressure);
    CHECK(out[2] == static_cast<std::uint8_t>(~0x80));  // Left, low byte
    CHECK(out[3] == static_cast<std::uint8_t>(~0x02));  // R2, high byte
    CHECK(out[4] == 0x80);                              // right stick X
    CHECK(out[5] == 0xFF);                              // right stick Y
    CHECK(out[6] == 0x00);                              // left stick X
    CHECK(out[7] == 0x80);                              // left stick Y
    CHECK(out[9] == 0x55);                              // pressure: left
    CHECK(out[19] == 0x99);                             // pressure: R2
}

// Pins the conversions from SDL's stick and trigger ranges and from keys to the pad's bytes.
void conversions() {
    CHECK(stick_byte(0) == 0x80);
    CHECK(stick_byte(-32768) == 0x00);
    CHECK(stick_byte(32767) == 0xFF);
    CHECK(stick_byte(-128) == 0x7F);
    CHECK(trigger_byte(0) == 0);
    CHECK(trigger_byte(32767) == 0xFF);
    CHECK(trigger_byte(-5) == 0);
    CHECK(key_stick_byte(-1) == 0x00);
    CHECK(key_stick_byte(0) == 0x80);
    CHECK(key_stick_byte(1) == 0xFF);
}

// A round stick's diagonal reaches the square's corner, as a DualShock 2's does; along an axis,
// partly pushed, or already square, it stays where it was.
void squared_sticks() {
    const auto near = [](float a, float b) {
        return std::abs(a - b) < 1e-4f;
    };
    const auto squared = [](float x, float y) {
        square_stick(x, y);
        return std::pair(x, y);
    };
    auto [x, y] = squared(0.7071f, -0.7071f);
    CHECK(near(x, 1.0f) && near(y, -1.0f));
    std::tie(x, y) = squared(0.5f, 0.0f);
    CHECK(near(x, 0.5f) && near(y, 0.0f));
    // Inside 0.8 of the rim, a push and a drift are left as they are.
    std::tie(x, y) = squared(0.25f, 0.25f);
    CHECK(near(x, 0.25f) && near(y, 0.25f));
    std::tie(x, y) = squared(0.55f, 0.55f);
    CHECK(near(x, 0.55f) && near(y, 0.55f));
    std::tie(x, y) = squared(0.03f, -0.04f);
    CHECK(near(x, 0.03f) && near(y, -0.04f));
    // Between, it eases out towards the corner, the direction kept.
    std::tie(x, y) = squared(0.6364f, 0.6364f);
    CHECK(x > 0.6364f && x < 0.9f && near(x, y));
    std::tie(x, y) = squared(1.0f, 0.5f);
    CHECK(near(x, 1.0f) && near(y, 0.5f));
    std::tie(x, y) = squared(0.0f, 0.0f);
    CHECK(x == 0.0f && y == 0.0f);

    // A gamepad's stick that reports a square (a handheld's) is left as it is once its corner
    // has shown it so; a round one keeps being stretched; a new gamepad starts afresh.
    StickGate round;
    float rx = 0.7071f;
    float ry = 0.7071f;

    shape_stick(rx, ry, round);
    CHECK(!round.square && near(rx, 1.0f) && near(ry, 1.0f));
    StickGate square;
    float sx = 1.0f;
    float sy = 1.0f;

    shape_stick(sx, sy, square);
    CHECK(square.square && near(sx, 1.0f) && near(sy, 1.0f));
    sx = 0.7f;
    sy = 0.7f;
    shape_stick(sx, sy, square);
    CHECK(near(sx, 0.7f) && near(sy, 0.7f));

    StickGate gate;
    std::uint8_t bx = 0;
    std::uint8_t by = 0;

    stick_bytes(0, 0, gate, bx, by);
    CHECK(bx == 0x80 && by == 0x80);
    stick_bytes(23170, 23170, gate, bx, by);  // a round stick at 45 degrees, down and right
    CHECK(bx == 0xFF && by == 0xFF);
    stick_bytes(-23170, -23170, gate, bx, by);
    CHECK(bx == 0x00 && by == 0x00);
    stick_bytes(32767, 0, gate, bx, by);
    CHECK(bx == 0xFF && by == 0x80);
    stick_bytes(11585, 11585, gate, bx, by);  // half way: as before the stretch
    CHECK(bx == 0xAD && by == 0xAD);
}

// Pins the keyboard table: Space, Enter, W and L held make Cross, Start, left up and right right.
void keyboard() {
    const std::unique_ptr<bool[]> keys = std::make_unique<bool[]>(SDL_SCANCODE_COUNT);

    keys[SDL_SCANCODE_SPACE] = true;
    keys[SDL_SCANCODE_W] = true;
    keys[SDL_SCANCODE_L] = true;
    keys[SDL_SCANCODE_RETURN] = true;
    Pad pad;

    pad.connected = true;
    apply_keyboard(pad, std::span<const bool>(keys.get(), SDL_SCANCODE_COUNT));
    CHECK(pad.held(Button::Cross));
    CHECK(pad.held(Button::Start));
    CHECK(!pad.held(Button::Square));
    CHECK(pad.left_y == 0x00);  // W: up
    CHECK(pad.left_x == 0x80);
    CHECK(pad.right_x == 0xFF);  // L: right
    CHECK(pad.right_y == 0x80);
}

// Pins the frame pacer on a fake clock: its sleeps, late and long frames, and NTSC's exact rate.
void pacer() {
    // A fake clock that sleeps exactly as asked.
    Nanoseconds now = 1'000'000;
    std::vector<Nanoseconds> sleeps;

    const FramePacer::Clock clock{
        [&] { return now; },
        [&](Nanoseconds d) {
            sleeps.push_back(d);
            now += d;
        }
    };
    CHECK(field_rate(VideoStandard::Pal).hz() == 50.0);
    CHECK(field_rate(VideoStandard::Ntsc).numerator == 60000);

    FramePacer pal(field_rate(VideoStandard::Pal), clock);

    CHECK(pal.wait() == 1);
    CHECK(sleeps.size() == 1 && sleeps[0] == 20'000'000);  // a 50 Hz field
    now += 5'000'000;                                      // a short frame
    CHECK(pal.wait() == 1);
    CHECK(sleeps.back() == 15'000'000);
    now += 50'000'000;  // a long frame: two and a half fields
    CHECK(pal.wait() == 2);
    CHECK(sleeps.size() == 2);  // late: no sleep
    CHECK(pal.wait() == 1);     // back on the schedule
    CHECK(now == pal.deadline(5));
    now += 1'000'000'000;  // a breakpoint: start again
    CHECK(pal.wait() > static_cast<int>(FramePacer::kResyncFields));
    CHECK(pal.wait() == 1);

    // NTSC stays exact over a long run: 60000 fields are 1001 seconds.
    const FramePacer ntsc(field_rate(VideoStandard::Ntsc), clock);

    CHECK(ntsc.deadline(60000) - ntsc.deadline(0) == 1001ull * 1'000'000'000ull);
    CHECK(ntsc.deadline(1) - ntsc.deadline(0) == 16'683'333ull);
}

// Returns rac1's dead zone (process_pad_input: |byte - 0x7F| from 0x30, over 0x4C, per axis).
StickDeadZone rac1_dead_zone() {
    return StickDeadZone{0x30, 0x4C};
}

// Returns the axis value rac1's process_pad_input reads from a stick byte, -1 to 1.
float game_axis(std::uint8_t byte) {
    const int d = std::abs(static_cast<int>(byte) - 0x7F);
    const float f = d >= 0x30 ? std::min(static_cast<float>(d - 0x30) / 76.0f, 1.0f) : 0.0f;

    return byte < 0x7F ? -f : f;
}

// Returns what the game reads for a stick at `x`, `y` turned into bytes through `zone`.
std::pair<float, float> game_read(float x, float y, const StickDeadZone& zone) {
    std::uint8_t bx = 0;
    std::uint8_t by = 0;

    stick_pair_bytes(x, y, zone, bx, by);

    return std::pair(game_axis(bx), game_axis(by));
}

// Checks a push of `length` at several angles against a straight push of that length.
void check_a_push_at_angles(float length) {
    const auto [ax, ay] = game_read(length, 0.0f, rac1_dead_zone());
    const float straight = std::hypot(ax, ay);

    // Angles in radians, a diagonal among them, in all four quarters.
    for (const float angle : {0.3f, 0.7854f, 1.2f, 2.5f, -2.0f}) {
        const float x = length * std::cos(angle);
        const float y = length * std::sin(angle);

        const auto [gx, gy] = game_read(x, y, rac1_dead_zone());
        CHECK(std::abs(std::hypot(gx, gy) - straight) < 0.03f);
        // The direction within the game's steps of 1/76 an axis.
        CHECK(std::abs(std::atan2(gy, gx) - std::atan2(y, x)) < 0.6f / (76.0f * straight));
        // Before, the cross-shaped dead zone took most of a diagonal.
        const auto [ox, oy] = game_read(x, y, StickDeadZone{});
        CHECK(std::hypot(gx, gy) + 1e-4f >= std::hypot(ox, oy));
    }
}

// Returns how far from the centre a stick byte is.
int from_centre(std::uint8_t v) {
    return std::abs(static_cast<int>(v) - 0x7F);
}

// Returns whether a stick at `x`, `y` gives rac1's dead zone the bytes it gives none, or bytes at
// most `further` steps further out.
bool same_bytes(float x, float y, int further = 0) {
    std::uint8_t a = 0;
    std::uint8_t b = 0;
    std::uint8_t c = 0;
    std::uint8_t d = 0;

    stick_pair_bytes(x, y, rac1_dead_zone(), a, b);
    stick_pair_bytes(x, y, StickDeadZone{}, c, d);

    return from_centre(a) - from_centre(c) >= 0 && from_centre(a) - from_centre(c) <= further
           && from_centre(b) - from_centre(d) >= 0 && from_centre(b) - from_centre(d) <= further;
}

// Through rac1's dead zone (process_pad_input: |byte - 0x7F| from 0x30, over 0x4C, per axis) a
// diagonal reads as long as a straight push of the same length, in the stick's own direction;
// without a dead zone, and where the game reads nothing, the bytes are stick_byte()'s.
void sticks_past_the_dead_zone() {
    // Pushes from 0.45 to the rim, each at several angles, against a straight push of that length.
    for (float length = 0.45f; length <= 1.0f; length += 0.05f) {
        check_a_push_at_angles(length);
    }

    // A diagonal at 0.7: was a crawl (each axis 0.49, a little past the dead zone), now a walk.
    const auto [ox, oy] = game_read(0.495f, 0.495f, StickDeadZone{});
    const auto [nx, ny] = game_read(0.495f, 0.495f, rac1_dead_zone());
    CHECK(std::hypot(ox, oy) < 0.3f && std::hypot(nx, ny) > 0.5f);
    // A full push up that leans 10 degrees: straight up through no dead zone, as the console's (what
    // the menus are given), and with its lean through the game's (play).
    const auto [mx, my] = game_read(0.17f, -0.98f, StickDeadZone{});
    const auto [px, py] = game_read(0.17f, -0.98f, rac1_dead_zone());
    CHECK(mx == 0.0f && my < -0.9f);
    CHECK(px > 0.1f && py < -0.9f);
    // The same bytes as before along an axis, inside the dead zone, and in the corner; left and
    // up a step or two further out, as far as right and down are.
    CHECK(same_bytes(0.8f, 0.0f));
    CHECK(same_bytes(0.0f, -0.6f, 2));
    CHECK(same_bytes(-1.0f, 0.0f));
    CHECK(same_bytes(0.2f, 0.2f));
    CHECK(same_bytes(1.0f, -1.0f));
    CHECK(same_bytes(0.0f, 0.0f));
}

}  // namespace

// Runs each check of the platform layer in turn.
int main() {
    pad_bits();
    read_buffer();
    conversions();
    squared_sticks();
    sticks_past_the_dead_zone();
    keyboard();
    pacer();

    return openrac::test::result();
}
