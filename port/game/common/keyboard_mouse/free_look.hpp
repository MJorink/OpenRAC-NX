// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The follow camera and the free-look camera (first person and lock-strafe) that Up Your Arsenal and
// Deadlocked share, turned by the mouse itself: each game's host C calls its keyboard and mouse right
// before the game turns the camera by the stick (rac3-pal/host/mouse_cameras.h,
// rac4-ntsc/host/mouse_cameras.h). The addresses in the comments are Up Your Arsenal's; Deadlocked's
// twins are func_L00_0058E6A8 and func_L00_0058E940 (the follow camera) and func_L00_005C2100.

#pragma once

#include <array>
#include <cmath>
#include <cstdint>

#include "game/common/keyboard_mouse/core.hpp"
#include "game/common/keyboard_mouse/direct.hpp"
#include "openrac/mod.hpp"

namespace kbm {

// The follow camera's data (its +0x70): the arm it wants from the point it orbits and the arm it
// eases towards that, then the stick state: the tilt target and its spring's speed, and the flags
// that lock the stick's x (bit 0) and y (bit 1) (seen in game code: func_L01_003E9500,
// func_L01_003EA190, func_L01_003E8F90).
inline constexpr std::uint32_t kFollowArm = 0x180u;
inline constexpr std::uint32_t kFollowEasedArm = 0x190u;
inline constexpr std::uint32_t kFollowTiltTarget = 0x1E8u;
inline constexpr std::uint32_t kFollowTiltSpeed = 0x1ECu;
inline constexpr std::uint32_t kFollowFlags = 0x1F0u;
// The free-look camera's state (FpsCamVars, seen in game code: func_L01_00413138): its yaw and
// pitch (radians, > 0 looks down), the pitch's limits, its flags, the frame it is held in and the
// look it keeps in that frame's place.
inline constexpr std::uint32_t kFpsYaw = 0x40u;
inline constexpr std::uint32_t kFpsPitch = 0x60u;
inline constexpr std::uint32_t kFpsPitchMax = 0xB4u;
inline constexpr std::uint32_t kFpsPitchMin = 0xB8u;
inline constexpr std::uint32_t kFpsFlags = 0xE0u;
inline constexpr std::uint32_t kFpsFrame = 0xE8u;
inline constexpr std::uint32_t kFpsLook = 0xF0u;
// The flag that makes the camera ignore its frame (seen in game code: func_L01_00413138).
inline constexpr std::uint16_t kFpsFrameIgnored = 2;
// The size of the free-look camera's state the hook reads.
inline constexpr std::uint32_t kFpsBytes = 0x100u;
// The size of the follow camera's data the hook reads.
inline constexpr std::uint32_t kFollowBytes = 0x200u;
// One whole turn, in radians.
inline constexpr float kTurn = 6.2831855f;

// The follow camera, before it turns by the stick (mouse_cameras.h): the arm it wants and the arm
// it eases towards turned and tilted alike by the mouse's motion (turn_orbit) about the
// camera's axis (`up`), so the view turns at once; the tilt held through the game's own target
// (the stick state and the value it tilts by, `tilt`). The camera's locks stop the mouse as they
// stop the stick. `f` is the motion this tick (DirectCameras::take_follow); `stick_mark` says the stick only counts
// as moved; `turn` and `tilt` are the addresses of the values the camera turns and tilts by.
inline void follow_camera_mouse(
    const openrac::Memory& m,
    DirectCameras& cams,
    const DirectCameras::Taken& f,
    const LookTuning& look,
    bool stick_mark,
    std::uint32_t camera,
    std::uint32_t turn,
    std::uint32_t tilt,
    Vec3 up
) {
    // The stick only counts as moved: the mouse turns the camera itself.
    if (stick_mark && turn != 0) {
        m.write<float>(turn, 0.0f);
    }

    const std::uint32_t data = moby_vars(m, camera);

    // Camera data outside RAM, or no stick value: no turn, and no tilt held. The stick values sit
    // on the game's stack, the port's own region and not RAM, where the game's read puts them.
    if (!in_ram(data, kFollowBytes) || tilt == 0) {
        cams.tilt.held = false;
        return;
    }

    const auto flags = m.read<std::uint32_t>(data + kFollowFlags);

    cams.follow_up = unit_or(up, kWorldUp);
    cams.follow_locks.turn = (flags & 1u) != 0;
    cams.follow_locks.tilt = (flags & 2u) != 0;

    // The mouse does not turn the camera now: it holds no tilt.
    if (!f.turns) {
        cams.tilt.held = false;
        return;
    }

    std::array<Vec3, 2> arms =
        {read_vec(m, data + kFollowArm), read_vec(m, data + kFollowEasedArm)};
    const bool moved = cams.turn_follow(arms, kFollowTiltRange, f.dx, f.dy, look);

    write_arms(m, data + kFollowArm, data + kFollowEasedArm, arms, moved);
    hold_tilt(
        m, cams.tilt, kFollowTiltRange, data + kFollowTiltTarget, data + kFollowTiltSpeed, tilt
    );
}

// Returns `a` brought into -pi..pi.
inline float wrapped_angle(float a) {
    return std::remainder(a, kTurn);
}

// Turns the free-look camera's look (`look`, a unit vector) by `yaw` about the world's up and down
// by `down`; the game takes its angles from it while it is held in a frame.
inline Vec3 turned_look(Vec3 look, float yaw, float down) {
    look = rotate(unit_or(look, {1.0f, 0.0f, 0.0f}), kWorldUp, yaw);
    const Vec3 side = unit_or(cross(look, kWorldUp), {0.0f, -1.0f, 0.0f});

    // A turn about the view's side looks up, so looking down turns the other way.
    return rotate(look, side, -down);
}

// The free-look camera, before it turns by the stick (mouse_cameras.h): its yaw and pitch turned
// by the mouse's motion, the pitch within the game's limits, so the game builds the view from them
// this tick. Held in a frame (a moving platform's), the game takes its angles from the look it
// kept, so the look is turned instead. `a` is the motion this tick; `limit` gets the camera's own tilt limit.
inline void free_look_mouse(
    const openrac::Memory& m,
    DirectCameras& cams,
    const DirectCameras::Taken& a,
    const LookTuning& look,
    float& limit,
    std::uint32_t fps
) {
    // The state outside RAM: the game's own view stands.
    if (!in_ram(fps, kFpsBytes)) {
        return;
    }

    const auto pitch_max = m.read<float>(fps + kFpsPitchMax);
    const auto pitch_min = m.read<float>(fps + kFpsPitchMin);

    // The game's limits, when they are numbers in order, are the frames' limits too.
    if (std::isfinite(pitch_max) && std::isfinite(pitch_min) && pitch_min < pitch_max) {
        limit = std::fmin(std::fabs(pitch_max), std::fabs(pitch_min));
    }

    // Not aiming, or no motion: the game's view stands.
    if (!a.turns || (a.dx == 0.0f && a.dy == 0.0f)) {
        return;
    }

    const float yaw = DirectLook::yaw(a.dx, a.dy, look);
    const float down = DirectLook::pitch(a.dx, a.dy, look);
    const auto flags = m.read<std::uint16_t>(fps + kFpsFlags);
    const auto frame = m.read<std::uint32_t>(fps + kFpsFrame);

    cams.tick_yaw += yaw;

    // Held in a frame: the look the game takes its angles from is turned.
    if (frame != 0 && (flags & kFpsFrameIgnored) == 0) {
        const Vec3 held = turned_look(read_vec(m, fps + kFpsLook), yaw, down);

        // A look gone NaN or infinite is not written: the game's own view stands.
        if (finite(held)) {
            write_vec(m, fps + kFpsLook, held);
        }

        return;
    }

    const auto now_yaw = m.read<float>(fps + kFpsYaw);
    const auto now_pitch = m.read<float>(fps + kFpsPitch);

    // Angles that are no numbers are left to the game.
    if (!std::isfinite(now_yaw) || !std::isfinite(now_pitch)) {
        return;
    }

    m.write<float>(fps + kFpsYaw, wrapped_angle(now_yaw + yaw));
    m.write<float>(fps + kFpsPitch, clamp(now_pitch + down, pitch_min, pitch_max));
}

}  // namespace kbm
