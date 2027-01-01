// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The mouse in Deadlocked's campaign online (rac4-ntsc/host/coop_mouse.c): its turns are those of a
// local game's mouse (keyboard_mouse/free_look.hpp) to a ten thousandth, over many ticks with
// random motion; the motion too small for a pad's units is kept; and an item is asked for once.
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <vector>

#include "game/common/keyboard_mouse/free_look.hpp"
#include "game/rac4-ntsc/host/coop.h"
#include "game/rac4-ntsc/host/coop_mouse.h"

namespace {

std::vector<std::uint8_t> g_ram(32u << 20);
int g_owned = 0;

void check(bool ok, int line) {
    if (!ok) {
        std::fprintf(stderr, "co-op mouse: failed at line %d\n", line);
        std::exit(1);
    }
}

#define CHECK(value) check((value), __LINE__)

constexpr std::uint32_t kGame = 0x00200000u;  // the online game's camera, and the local one's
constexpr std::uint32_t kLocal = 0x00300000u;
constexpr std::uint32_t kHero = 0x00400000u;
constexpr std::uint32_t kTilt = 0x00500000u;

template <class T>
T& at(std::uint32_t a) {
    return *reinterpret_cast<T*>(g_ram.data() + a);
}

}  // namespace

extern "C" {
std::uint8_t* openrac_guest_base = g_ram.data();
std::uint32_t openrac_guest_ram_size = 32u << 20;

float func_00453928(float angle) {
    return std::cos(angle);
}

float func_00453940(float angle) {
    return std::sin(angle);
}

int func_00548DA0(gaddr, int) {
    return g_owned;
}

gaddr mp_hero(int slot) {
    return slot == 1 ? kHero : 0;
}

void coop_state_add(void*, std::uint32_t) {}
}

namespace {

// The camera of seat 1, turned by `left` and `down` in both ways, and the largest difference.
void compare_follow(std::mt19937& random) {
    std::uniform_real_distribution<float> unit(-1.0f, 1.0f);
    kbm::DirectCameras cams;
    kbm::LookTuning tuning;
    const openrac::Memory memory(g_ram.data());
    std::array<coop_pad, COOP_SEATS> pads{};
    std::uint32_t tick = 0;

    for (std::uint32_t n = 0; n < 6; ++n) {
        const std::uint32_t arm = n < 3 ? 0x180u + 4u * n : 0x184u + 4u * n;

        at<float>(kGame + arm) = at<float>(kLocal + arm) = 4.0f * unit(random) + 0.5f;
    }

    at<std::uint32_t>(kLocal - 0x1000u + 0x70u) = kLocal;

    for (int n = 0; n < 2000; ++n, ++tick) {
        // Whole units of the pad, so that both turn by the same angle.
        const auto left = static_cast<std::int16_t>(unit(random) * 900.0f);
        const auto down = static_cast<std::int16_t>(n % 3 == 0 ? 0.0f : unit(random) * 500.0f);
        const float px = -static_cast<float>(left) / 8192.0f / kbm::kRadiansPerPixel;
        const float py = static_cast<float>(down) / 8192.0f / kbm::kRadiansPerPixel;
        const std::array<float, 3> up = {0.0f, 0.0f, 1.0f};
        // A camera volume holds the tilt for a while, then the turn.
        const std::uint32_t locks = n / 100 % 7 == 3 ? 2u : n / 100 % 7 == 5 ? 1u : 0u;

        at<std::uint32_t>(kGame + 0x1F0u) = at<std::uint32_t>(kLocal + 0x1F0u) = locks;
        pads[1].flags = 1;
        pads[1].look[0] = left;
        pads[1].look[1] = down;
        rac4_coop_mouse_tick(tick, 0, pads.data());
        rac4_coop_mouse_follow(1, kGame, kTilt, up.data());
        kbm::follow_camera_mouse(
            memory,
            cams,
            {true, px, py},
            tuning,
            false,
            kLocal - 0x1000u,
            kTilt + 8u,
            kTilt + 4u,
            {0.0f, 0.0f, 1.0f}
        );

        for (std::uint32_t a = 0x180u; a < 0x19Cu; a += 4u) {
            CHECK(a == 0x18Cu || std::fabs(at<float>(kGame + a) - at<float>(kLocal + a)) < 4e-3f);
        }

        CHECK(std::fabs(at<float>(kGame + 0x1E8u) - at<float>(kLocal + 0x1E8u)) < 1e-3f);
        CHECK(std::fabs(at<float>(kTilt) - at<float>(kTilt + 4u)) < 1e-3f);

        // The two go their ways by roundings only: they start anew from the same place.
        if (n % 50 == 49) {
            std::memcpy(&at<char>(kLocal + 0x180u), &at<char>(kGame + 0x180u), 0x20);
        }
    }

    // Without the mouse nothing turns, and its tilt is let go.
    pads[1].flags = 0;
    pads[1].look[0] = 0;
    rac4_coop_mouse_tick(tick, 0, pads.data());
    at<float>(kTilt) = 7.0f;
    const std::array<float, 3> up = {0.0f, 0.0f, 1.0f};
    rac4_coop_mouse_follow(1, kGame, kTilt, up.data());
    CHECK(at<float>(kTilt) == 7.0f);
}

void compare_free_look(std::mt19937& random) {
    std::uniform_real_distribution<float> unit(-1.0f, 1.0f);
    kbm::DirectCameras cams;
    kbm::LookTuning tuning;
    const openrac::Memory memory(g_ram.data());
    std::array<coop_pad, COOP_SEATS> pads{};
    float limit = 0.0f;

    for (const std::uint32_t camera : {kGame, kLocal}) {
        std::memset(&at<char>(camera), 0, 0x200);
        at<float>(camera + kbm::kFpsPitchMax) = 1.1f;
        at<float>(camera + kbm::kFpsPitchMin) = -1.1f;
        at<float>(camera + kbm::kFpsLook) = 1.0f;
    }

    for (int n = 0; n < 2000; ++n) {
        const auto left = static_cast<std::int16_t>(unit(random) * 2000.0f);
        const auto down = static_cast<std::int16_t>(unit(random) * 900.0f);
        const float px = -static_cast<float>(left) / 8192.0f / kbm::kRadiansPerPixel;
        const float py = static_cast<float>(down) / 8192.0f / kbm::kRadiansPerPixel;

        // The second half is on a platform that carries the view.
        at<std::uint32_t>(kGame + kbm::kFpsFrame) = at<std::uint32_t>(kLocal + kbm::kFpsFrame) =
            n >= 1000 ? 1u : 0u;
        pads[1].flags = 1;
        pads[1].look[0] = left;
        pads[1].look[1] = down;
        rac4_coop_mouse_tick(static_cast<std::uint32_t>(n), 1, pads.data());
        rac4_coop_mouse_free_look(1, kGame);
        kbm::free_look_mouse(memory, cams, {true, px, py}, tuning, limit, kLocal);

        const float apart = at<float>(kGame + kbm::kFpsYaw) - at<float>(kLocal + kbm::kFpsYaw);

        CHECK(std::fabs(std::remainder(apart, 6.2831853f)) < 2e-3f);
        CHECK(
            std::fabs(at<float>(kGame + kbm::kFpsPitch) - at<float>(kLocal + kbm::kFpsPitch))
            < 1e-3f
        );

        for (std::uint32_t k = 0; k < 12u; k += 4u) {
            CHECK(
                std::fabs(
                    at<float>(kGame + kbm::kFpsLook + k) - at<float>(kLocal + kbm::kFpsLook + k)
                )
                < 5e-3f
            );
        }

        CHECK(rac4_coop_mouse_turns() == 1);
    }

    // The follow camera leaves the mouse to it, and has it again some ticks after it ended.
    const std::array<float, 3> up = {0.0f, 0.0f, 1.0f};

    pads[1].look[0] = 800;
    pads[1].look[1] = 0;
    at<float>(kGame + 0x180u) = 3.0f;
    at<float>(kGame + 0x184u) = at<float>(kGame + 0x188u) = 0.0f;
    rac4_coop_mouse_tick(2000, 1, pads.data());
    rac4_coop_mouse_follow(1, kGame, kTilt, up.data());
    CHECK(at<float>(kGame + 0x180u) == 3.0f);
    rac4_coop_mouse_tick(2010, 1, pads.data());
    rac4_coop_mouse_follow(1, kGame, kTilt, up.data());
    CHECK(at<float>(kGame + 0x180u) != 3.0f);
}

void small_motion_and_items() {
    coop_pad pad{};
    std::array<coop_pad, COOP_SEATS> pads{};
    float sum = 0.0f;

    rac4_coop_mouse_reset();
    CHECK(rac4_coop_mouse_turns() == 0);

    for (int n = 0; n < 1000; ++n) {
        rac4_coop_mouse_look(0.00003f, -0.00001f, 0);
        rac4_coop_mouse_pad(&pad);
        sum += static_cast<float>(pad.look[0]) / 8192.0f;
        CHECK(pad.flags == 1);
    }

    CHECK(std::fabs(sum - 0.03f) < 0.0002f);

    // A bad report turns nothing.
    rac4_coop_mouse_look(NAN, 1.0f, 1);
    rac4_coop_mouse_pad(&pad);
    CHECK(pad.flags == 3 && pad.look[1] == 0);

    // The item goes out once, and only an owned one is asked for, in play.
    rac4_coop_mouse_item(9);
    rac4_coop_mouse_pad(&pad);
    CHECK(pad.flags == 9u << 8);
    pads[1] = pad;
    at<std::uint32_t>(kHero + 0x26E4u) = 0x00600000u;
    rac4_coop_mouse_tick(1, 0, pads.data());
    CHECK(at<std::int32_t>(kHero + 0x26BCu) == 0);
    g_owned = 1;
    rac4_coop_mouse_tick(2, 0, pads.data());
    CHECK(at<std::int32_t>(kHero + 0x26BCu) == 1 && at<std::int32_t>(kHero + 0x26A4u) == 9);
    rac4_coop_mouse_pad(&pad);
    CHECK(pad.flags == 0);
}

}  // namespace

int main() {
    std::mt19937 random(4);

    compare_follow(random);
    compare_free_look(random);
    small_motion_and_items();
    std::puts("the mouse of a campaign online turns the cameras as a local game's");

    return 0;
}
