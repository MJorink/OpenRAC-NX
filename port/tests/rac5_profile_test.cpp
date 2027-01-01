// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Where Size Matters' profile has its sounds and the level around them
// (game/rac5-ntsc/profile.cpp).

#include <cstdint>
#include <cstring>
#include <optional>
#include <vector>

#include "game/common/profile.h"
#include "game/common/sound_slots.h"
#include "host/draw.h"
#include "host/game_state.h"
#include "host/wide_view.h"
#include "tests/check.h"

using namespace openrac;
using namespace openrac::host;

namespace {

// The game's mode, and whether it has one.
std::uint32_t mode_now = 0;
int mode_known = 1;

}  // namespace

// What the game's drawing answers: a camera at (10, 2, 0) that looks along z, its right being along
// negative x.
extern "C" {
int rac5_draw_camera(float view[4][4], float projection[4][4]) {
    const float seen[4][4] = {{-1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, -1, 0}, {10, -2, 0, 1}};

    std::memcpy(view, seen, sizeof seen);
    std::memset(projection, 0, sizeof seen);
    projection[0][0] = projection[1][1] = 1.0f;

    return 1;
}

int rac5_draw_new_shot() {
    return 0;
}

int rac5_mode(std::uint32_t* mode) {
    // As the game's: left as it was between two modules.
    if (mode_known != 0) {
        *mode = mode_now;
    }

    return mode_known;
}

rac5_opened_view rac5_wide_view() {
    return {1.0f, 1.0f};
}

// The loaded level is as far behind the first one as its number says.
std::uint32_t openrac_relocate_level_data(int /*from*/, std::uint32_t address) {
    return address + 0x1000u;
}
}

namespace {

// Puts `value` at `at`.
template <typename T>
void put(std::vector<std::uint8_t>& ram, std::uint32_t at, T value) {
    std::memcpy(ram.data() + at, &value, sizeof value);
}

// The table is the executable's; the level's words go with the module, once the level runs.
void places() {
    const GameProfile& profile = game_profile("rac5-ntsc");

    CHECK(profile.up_is_y());

    for (const int level : {-1, 0, 1, 24}) {
        const SoundSlots slots = profile.sound_slots(level);

        CHECK(slots.address == 0x01FD1988u && slots.count == 64 && slots.stride == 0x58);
        CHECK(profile.sound_world(level).up == 1);
    }

    // The menu, the flight to a level that is loaded, and no module.
    for (const std::uint32_t mode : {RAC5_MODE_MENU, RAC5_MODE_STARTING, RAC5_MODE_PLAY}) {
        mode_now = mode;
        mode_known = mode == RAC5_MODE_PLAY ? 0 : 1;
        const SoundWorldPlaces world = profile.sound_world(1);

        CHECK(world.grid == 0 && world.walls == 0 && world.second_eye == 0 && !world.sea);
    }

    mode_known = 1;
    mode_now = RAC5_MODE_PLAY;
    CHECK(profile.sound_world(5).grid == 0x00F5211Cu + 0x1000u);
    CHECK(profile.sound_world(5).second_eye == 0x00F76C60u + 0x148u + 0x1000u);
    CHECK(!profile.sound_world(5).sea);
    CHECK(profile.sound_world(1).sea == -4.915f && profile.sound_world(16).sea == 0.0f);
}

// A sound to the right of the camera and in front of it is there.
void directions() {
    const GameProfile& profile = game_profile("rac5-ntsc");
    std::vector<std::uint8_t> ram(0x0200'0000);
    const std::uint32_t slot = 0x01FD1988u + 5 * 0x58u;
    std::vector<HeardSound> sounds;

    put(ram, slot, 3);
    put(ram, slot + 0x08, 0x55u);
    put(ram, slot + 0x20, 1u);
    put(ram, slot + 0x24, renderer::Vec3{6.0f, 3.0f, 8.0f});
    read_heard_sounds(ram, profile.sound_slots(1), profile.read_state(ram, 1), sounds);
    CHECK(sounds.size() == 1 && sounds[0].handle == 0x55u);

    const auto [right, up, front] = sounds[0].direction;

    CHECK(right == 4.0f && up == 1.0f && front == 8.0f);
}

}  // namespace

int main() {
    places();
    directions();

    return 0;
}
