// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Moby shadows read from game memory: whether a moby casts its blob shadow this frame, along
// which direction, between which heights and how faded (from the game's MobyProc), and the
// sphere and capsule proxies its class carries, posed by its joints. Drawing them is left to
// polaris/features/effects/shadow_volume.h.

#pragma once
#include <array>
#include <cstdint>
#include <span>
#include <vector>

#include "polaris/features/effects/shadow_volume.h"
#include "polaris/features/scene/moby_pose.h"

namespace openrac::scene {
// One moby's shadow for this frame, as the game's MobyProc decides it.
struct MobyShadowState {
    bool enabled = false;              // True when the moby casts a shadow this frame.
    renderer::Vec3 extrusion{};        // The cast direction, 1000 units long.
    std::array<float, 2> heights{};    // Low and high world z of the ground slab it lands in.
    float scale = 0;                   // Distance fade, 0 to 1, applied to the proxies' size.
    std::uint8_t direction_index = 0;  // Which of the game's shadow directions it uses.
};

// Returns the shadow state of the moby record at `moby` in `ram`, with `directions` the address
// of the game's four shadow direction vectors and `view` the camera's view matrix. Disabled
// when the record or table does not fit in `ram` or the moby casts no shadow.
// MobyProc (NTSC 0x212738..0x2128bc): selected direction, ground slab,
// mode gates and distance fade. The game updates the table and moby fields.
MobyShadowState moby_shadow_state(
    std::span<const std::uint8_t> ram,
    std::uint32_t moby,
    std::uint32_t directions,
    const renderer::Mat4& view
);

// Where a moby keeps its shadow's slab across an axis, and which axis.
struct MobyShadowSlab {
    std::uint32_t offset = 0x70;     // f32: along the axis from the moby's position
    std::uint32_t half = 0x74;       // f32: either side of that, 0 for no shadow
    std::uint32_t direction = 0xBD;  // s8: which of the game's directions
    std::uint32_t fade = 0x6F;       // u8: the distance it fades out at
    // Deadlocked: the axis is the world's up; the moby's own for direction -1, and the cast
    // reversed for another, only with bit 0x40 of the halfword at +0x36.
    bool axis_by_flag = false;
    // The rows of the direction table MobyProc copies to the scratchpad.
    std::uint32_t direction_count = 4;
    // Rows 4 and up, when the port keeps them itself (an online room past eight players): read here
    // in place of the game's table. Empty when it does not.
    std::span<const std::array<float, 4>> player_directions{};
};

// Going Commando's and Up Your Arsenal's, and Deadlocked's (NTSC-U 0x00471E98..0x00472060).
inline constexpr MobyShadowSlab kRac2ShadowSlab{};
inline constexpr MobyShadowSlab kRac4ShadowSlab{
    .offset = 0x78, .half = 0x7C, .direction = 0x77, .fade = 0x76, .axis_by_flag = true
};

// Up Your Arsenal's multiplayer maps: after the four directions, one for each of the eight players
// (level 39's MobyProc, PAL 0x005B26D8, copies 0xC0 bytes; hero_shadow_update_mp gives a hero row
// 4 + its slot).
inline constexpr MobyShadowSlab kRac3MultiplayerShadowSlab{.direction_count = 12};

// Going Commando's MobyProc (0x2A6010..0x2A6188) and shadow list (func_002DFD88): the slab lies
// across the moby's up axis (matrix row +0xE0), +0x70 along it from the moby's position and +0x74
// either side; +0xBD below 0 casts along that axis reversed; the fade distance is byte +0x6F. The
// heights returned are the slab's world z where its centre is cast.
// Takes the same arguments as moby_shadow_state, and where the game keeps the slab.
MobyShadowState moby_shadow_state_on_axis(
    std::span<const std::uint8_t> ram,
    std::uint32_t moby,
    std::uint32_t directions,
    const renderer::Mat4& view,
    const MobyShadowSlab& slab = kRac2ShadowSlab
);

// Returns the shadow proxies of the moby at `moby`, in world space through `model`, shrunk by
// `scale` (0 to 1). Empty when the record, class or pose cannot be read.
// The relocated class block, posed with P_j (not the mesh's P_j S_j); by `keys` when given.
std::vector<renderer::ShadowCapsule> moby_shadows(
    std::span<const std::uint8_t> ram,
    std::uint32_t moby,
    const renderer::Mat4& model,
    float scale = 1.0f,
    const AnimKeys* keys = nullptr
);
}  // namespace openrac::scene
