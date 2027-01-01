// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Size Matters (NTSC-U) for the window (game/common/profile.h): the camera that the frame's meshes
// were drawn with, and where its sounds are and the level around them. The game has no extracted
// levels and none of the first games' moving objects: its meshes come as strips
// (host/mesh_strips.cpp).

#include "game/common/profile.h"

#include <array>
#include <cmath>
#include <cstdint>
#include <optional>

#include "host/draw.h"
#include "host/game_state.h"
#include "host/wide_view.h"

namespace openrac::host {
namespace {

// Its sounds with a place (seen in game code: SND_CreatePositionalSound, 0x01E92AB0, 0x01E92FC0),
// the executable's, so the same in every module. The word at +0x20 is three bytes: whether it has a
// place, whether its pitch follows its speed, and whether it is as loud at any distance. No sound
// is known to go through walls.
constexpr SoundSlots kSounds{
    .address = 0x01FD1988,
    .count = 64,
    .stride = 0x58,
    .flags = 0x20,
    .state = 0x00,
    .definition = 0x04,
    .handle = 0x08,
    .position = 0x24,
    .starting = 2,
    .from_middle = 0,
    .placed = 0x01,
    .full_volume = 0x01'0000,
    .number = 0x2C,
    .through_walls = 0,
};

// The word with the level's collision, and the cameras' records, one for each player, with the
// camera's matrix first (seen in game code: LEVEL_01 0x12A6E0, 0x1161A0, CAMERA_SetCurrentCamera).
constexpr std::uint32_t kLevelGrid = RAC5_AT(01, 0x00206D9Cu);
constexpr std::uint32_t kCameras = RAC5_AT(01, 0x0022B8E0u);
constexpr std::uint32_t kCameraBytes = 0x118;
constexpr std::uint32_t kCameraPlace = 0x30;

// Returns how high the water is that is everywhere in the module `level`, in which the hero swims
// or falls where the ground is lower (seen in game code: LEVEL_01 0x015E80). The others have a
// water's face where one is.
constexpr std::optional<float> sea_of(int level) {
    return level == RAC5_MODULE_FIRST       ? std::optional(-4.915f)
           : level == RAC5_MODULE_TWO_FIRST ? std::optional(0.0f)
                                            : std::nullopt;
}

class Rac5Profile final : public GameProfile {
public:
    // Returns the camera of the last frame; one that looks nowhere while the game draws no world.
    [[nodiscard]] GameState
    read_state(std::span<const std::uint8_t> /*ram*/, int /*level*/) const override {
        GameState state;

        float view[4][4];
        float projection[4][4];

        state.forward = {0.0f, 0.0f, 0.0f};

        if (rac5_draw_camera(view, projection) == 0) {
            return state;
        }

        // The rows of the view matrix are the camera's axes: right, up and back.
        const auto axis = [&view](std::size_t r) {
            return renderer::Vec3{view[0][r], view[1][r], view[2][r]};
        };
        const renderer::Vec3 right = axis(0);
        const renderer::Vec3 up = axis(1);
        const renderer::Vec3 back = axis(2);

        // The eye is what the matrix takes to the origin.
        for (std::size_t c = 0; c < 3; c++) {
            state.forward[c] = -back[c];
            state.up[c] = up[c];
            state.left[c] = -right[c];
            state.camera_position[c] =
                -(view[3][0] * right[c] + view[3][1] * up[c] + view[3][2] * back[c]);
        }

        // The window opens the game's own angles to its picture; the matrix has them opened already.
        const rac5_opened_view opened = rac5_wide_view();

        state.new_shot = rac5_draw_new_shot() != 0;

        state.tan_half_fov_x = 1.0f / (std::abs(projection[0][0]) * opened.across);
        state.tan_half_fov_y = 1.0f / (std::abs(projection[1][1]) * opened.down);

        return state;
    }

    // The game waits for two vertical blanks (seen in game code: LEVEL_01 0x0A58A0): 30 pictures a
    // second.
    [[nodiscard]] bool pictures_may_last_ticks() const override { return true; }

    // Its meshes are strips that the host C records; it sends no list that the window reads.
    [[nodiscard]] bool world_in_commands() const override { return true; }

    // Its follow camera sees 31.5 degrees from top to bottom, from farther away than the first four
    // games' cameras, which see about 52: 165 % is as wide as theirs.
    [[nodiscard]] int widest_field_of_view() const override { return 165; }

    // host/camera_distance.c.
    [[nodiscard]] bool has_camera_distance() const override { return true; }

    // The pause menu lies over the level as it was (host/tools.c).
    [[nodiscard]] std::optional<std::uint32_t> pause_mode() const override {
        return RAC5_MODE_PAUSE;
    }

    // The hero's stick (seen in game code: LEVEL_01 0x037488): nothing up to 0x24 of 0x80, then
    // the rest of the way.
    [[nodiscard]] std::array<int, 2> stick_dead_zone() const override { return {0x24, 0x5C}; }

    // Its sound library is of rac4's kind (989SND.IRX of January 2005: recordings start with 0x88FF
    // and 0x9FC6, at full level). Its start sets the switch with which it squares every volume
    // (0x819C). Its films are Bink's, whose own driver plays their sound (host/rad.c).
    [[nodiscard]] taunter::GameSound sound() const override {
        return {
            .library = taunter::LibraryVersion::Third,
            .library_movies = false,
            .squares_every_volume = true,
        };
    }

    [[nodiscard]] SoundSlots sound_slots(int /*level*/) const override { return kSounds; }

    // The game's rays go through the same grid (seen in game code: LEVEL_01 0x1161A0).
    [[nodiscard]] SoundWorldPlaces sound_world(int level) const override {
        std::uint32_t mode = RAC5_MODE_MENU;

        // The front end has no level around its models. Nor has the flight to a level, which is
        // loaded by then: it is in space, with a camera of its own.
        if (rac5_mode(&mode) == 0 || mode == RAC5_MODE_MENU || mode == RAC5_MODE_STARTING) {
            return {.up = 1};
        }

        return {
            .second_eye = RAC5_LEVEL_DATA_AT(kCameras) + kCameraBytes + kCameraPlace,
            .grid = RAC5_LEVEL_DATA_AT(kLevelGrid),
            .sea = sea_of(level),
            .up = 1,
        };
    }

    // Size Matters' worlds have Y up.
    [[nodiscard]] bool up_is_y() const override { return true; }

    // The camera reads the pad's own axes, whose dead zone is half the way (seen in game code:
    // LEVEL_01 0x0880D0).
    [[nodiscard]] std::array<int, 2> camera_stick_dead_zone() const override {
        return {0x40, 0x40};
    }
};

}  // namespace

const GameProfile& game_profile(std::string_view /*game*/) {
    static const Rac5Profile profile;

    return profile;
}

}  // namespace openrac::host
