// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Going Commando's ties: the class header keeps its counts and offsets elsewhere than RAC1's
// (geometry/tie.h), a packet has a colour per vertex instead of a light slot, and the class carries
// a remap that spreads up to 512 lit slots over those vertices. The C++ form of extractor/ties.py
// (GC_TIE) and extractor/gc_tie_colours.py, which say where each fact comes from.

#pragma once

#include <map>
#include <optional>
#include <vector>

#include "assets/bytes.h"
#include "assets/geometry/mesh.h"

namespace openrac::assets::gc {

// A material of a tie class, by its place in the class (what the mesh's triangles name).
struct TieMaterial {
    int clamp = 0;        // the axes the game clamps the texture on: bit 0 S, bit 1 T
    bool opaque = false;  // blended to the source colour whatever its texels' alpha
};

struct TieClass {
    f32 scale = 0;
    Mesh mesh;  // LOD 0, in class units; triangles name a material
    // Per mesh vertex, its place in the class's run of vertex colours.
    std::vector<u32> colour;
    std::vector<TieMaterial> materials;
};

// What lights a class's vertices: scene/tie_relight.h's TieRelightClass, which says what each is.
struct TieLighting {
    std::vector<u16> normals;
    std::vector<u16> vertices;
    std::optional<u32> flat;
    std::vector<s16> positions;
};

TieClass parse_tie_class(ByteView blob);
TieLighting parse_tie_lighting(ByteView blob);

// A tie instance of the gameplay file (0x60 bytes).
struct TieInstance {
    s32 o_class = 0;
    s32 draw_distance = 0;
    s32 unknown_8 = 0;
    s32 occlusion_index = 0;
    std::array<f32, 16> matrix{};  // column-major; [15] is not 1
    s32 directional_lights = 0;
    s32 uid = 0;
    std::array<s32, 2> unknown_58{};
};

static_assert(sizeof(TieInstance) == 0x60);

std::vector<TieInstance> parse_tie_instances(ByteView gameplay);

// Each instance's colour slots before lighting (RGBA words, 0x80 = 1.0), by its index; as many as
// its entry holds.
std::map<int, std::vector<u32>> parse_tie_slots(ByteView gameplay);

}  // namespace openrac::assets::gc
