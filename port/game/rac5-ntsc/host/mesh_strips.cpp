// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Size Matters' frame for the window (openrac/frame.h): its meshes as world strips, and its 2D around them. A mesh is
// read once, kept as long as its bytes stay the same, and lit and placed in the world for every frame. What is drawn
// one after the other with the same material becomes one strip. All goes to the window together, when the game has
// drawn everything: a frame of the game can take more than one of the window's ticks to build.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <exception>
#include <iterator>
#include <span>
#include <unordered_map>
#include <vector>

#include "assets/geometry/rac5_mesh.h"
#include "assets/geometry/rac5_shading.h"
#include "common/log.h"
#include "coop_view.h"
#include "draw.h"
#include "layer.h"
#include "mesh_motion.h"
#include "mesh_state.h"
#include "openrac/frame.h"
#include "openrac/game_host.h"
#include "particle_batches.h"
#include "repeats.h"
#include "shadow_motion.h"
#include "shot.h"
#include "strips.h"

namespace {

using openrac::assets::ByteView;
using openrac::assets::f32;
using openrac::assets::u32;
using openrac::assets::u64;
using openrac::assets::u8;
using openrac::assets::rac5::LitVertex;
using openrac::assets::rac5::MeshKind;
using openrac::assets::rac5::MeshPacket;
using openrac::assets::rac5::MeshState;
using openrac::assets::rac5::ShadedVertex;
using openrac::assets::rac5::Vector4;

// The layers of a world that the window knows; the game's meshes stand for all of them.
constexpr unsigned kAllLayers = 0x3F;

// The camera of a frame.
struct Camera {
    f32 view[4][4];
    f32 projection[4][4];
};

// What one player sees: the camera, the part of the screen (in the game's pixels, from the top left), and the world.
struct View {
    Camera camera{};
    openrac_frame_viewport place{};
    std::vector<Strip> strips;
};

// A block of geometry that was read, and the bytes it was read from.
struct Block {
    u64 content = 0;
    std::vector<MeshPacket> packets;
};

// The vertices of each of a mesh's packets, lit and in the world.
using LitMesh = std::vector<std::vector<Vertex>>;

// What glows in a frame.
enum class Glow {
    None,
    Marked,  // the strips whose look says so
    Whole
};

// The game draws from one thread; nothing here is shared with the window's.
struct Frames {
    // One but in the levels for two players.
    std::vector<View> views;
    std::size_t view = 0;  // the one that is drawn now
    // The world is one layer for the window: the rest goes under all of it or over it.
    Layer under;
    Layer over;
    // What is drawn now goes over the world, not into it (place_now).
    bool in_layer = false;
    std::unordered_map<u64, Block> blocks;
    openrac::game::rac5::Repeats<LitMesh> lit;
    std::vector<LitVertex> vertices;  // the packet that is lit now
    LitMesh character;                // the last one that was drawn
    std::vector<Vertex> moving;       // the packet that is drawn now, with its last place
    std::vector<Strip> last;          // the last frame's strips, for their memory
    std::size_t reused = 0;           // how many of them are in use again
    openrac::game::rac5::MeshMotion motion;
    openrac::game::rac5::ParticleBatches particles;
    openrac::game::rac5::ShadowMotion shadows;
    openrac::game::rac5::ShotWatch shots;
    bool new_shot = true;     // the last frame's camera cut to another shot
    std::vector<f32> places;  // of the packet that is drawn now
    Glow glow = Glow::None;
    // The camera that the window asks for: of the view that is handed over, and after that of the last frame.
    Camera shown{};
    bool has_shown = false;
    int said = 0;  // how many faults were reported
};

Frames& frames() {
    static Frames all;

    return all;
}

// Reports a mesh that is left out, a few times a run.
void report(const char* why, gaddr at) {
    constexpr int kMostReports = 8;

    if (frames().said++ < kMostReports) {
        openrac::log::warn("rac5: the mesh at {:#x} is not drawn: {}", at, why);
    }
}

// The hash of nothing.
constexpr u64 kFirstHash = 0xCBF29CE484222325ull;

// The hash of `word` after what `hash` stands for.
u64 hash_after(u64 hash, u64 word) {
    hash = (hash ^ word) * 0x100000001B3ull;

    return hash ^ hash >> 29;
}

// A number for the bytes at `data`, a word of eight at a time, after what `hash` stands for.
u64 content_of(ByteView data, u64 hash = kFirstHash) {
    std::array<u64, 4> words{};
    std::size_t at = 0;

    // Every mesh is read whole for every picture. Four hashes side by side take the time of one.
    if (data.size() >= sizeof(words)) {
        std::array<u64, 4> hashes{hash, hash + 1, hash + 2, hash + 3};

        for (; at + sizeof(words) <= data.size(); at += sizeof(words)) {
            std::memcpy(words.data(), data.data() + at, sizeof(words));

            for (std::size_t n = 0; n < hashes.size(); n++) {
                hashes[n] = hash_after(hashes[n], words[n]);
            }
        }

        for (const u64 one : hashes) {
            hash = hash_after(hash, one);
        }
    }

    for (; at + sizeof(u64) <= data.size(); at += sizeof(u64)) {
        std::memcpy(words.data(), data.data() + at, sizeof(u64));
        hash = hash_after(hash, words[0]);
    }

    return hash;
}

// The mesh of `kind` in the `bytes` at `data`. A level's data stays where it is, but another level's can come to
// the same place, and some meshes change shape.
const Block& mesh_at(MeshKind kind, gaddr data, u32 bytes) {
    const ByteView view(static_cast<const u8*>(G(data)), bytes);
    const u64 content = content_of(view);
    Block& block = frames().blocks[u64{data} << 32 | u64{bytes} << 2 | static_cast<u64>(kind)];

    // Read the first time, and when it is not the same any more.
    if (block.packets.empty() || block.content != content) {
        block.packets = openrac::assets::rac5::read_mesh(kind, view);
        block.content = content;
    }

    return block;
}

// Whether the memory of `strip` is about what it needs. A small strip that got the memory of a large
// one gives it back, or in time every strip would have as much as the largest.
bool worth_keeping(const Strip& strip) {
    constexpr std::size_t kSpare = 4;
    const std::size_t used = strip.positions.size() + strip.coordinates.size()
                             + strip.divisors.size() + strip.colours.size() + strip.previous.size()
                             + strip.slid.size();
    const std::size_t room = strip.positions.capacity() + strip.coordinates.capacity()
                             + strip.divisors.capacity() + strip.colours.capacity()
                             + strip.previous.capacity() + strip.slid.capacity();

    return room <= used * kSpare;
}

// An empty strip with `look`. The last frame had about the same strips in the same order: it has the
// memory of the one in its place, so that the system need not find megabytes for every picture.
Strip new_strip(const Look& look) {
    Frames& all = frames();
    Strip strip;

    if (all.reused < all.last.size()) {
        strip = std::move(all.last[all.reused++]);
        clear_strip(strip);
    }

    strip.look = look;

    return strip;
}

// Puts `vertices`, a strip in the world, where `draw` has it seen: into the view that is drawn
// now, or over the world when that has another camera (place_now), or when it shows the picture
// itself. Returns whether they are in the world.
bool put(const rac5_draw_state& draw, const Look& look, const std::vector<Vertex>& vertices) {
    Frames& all = frames();
    const bool of_frame = look.image.pixels == RAC5_FRAME_COPY;

    if (all.in_layer || of_frame) {
        // The game's own projection is opened with the window's picture; a menu's is not.
        const bool whole = std::ranges::any_of(all.views, [&draw](const View& view) {
            return std::memcmp(view.camera.projection, draw.projection, sizeof(draw.projection))
                   == 0;
        });

        Look shown = look;

        // The game does not read the alpha of its copy of the frame.
        if (of_frame) {
            shown.material.flags &= ~OPENRAC_MATERIAL_TEXTURE_ALPHA;
        }

        all.over.add_seen(draw, shown, vertices, whole);
        return false;
    }

    std::vector<Strip>& strips = all.views[all.view].strips;

    if (strips.empty() || !takes(strips.back(), look, vertices.size())) {
        strips.push_back(new_strip(look));
    }

    append_strip(strips.back(), vertices);

    return true;
}

// The part of the screen that the matrix to the chip's pixels fills: its middle and half its size.
openrac_frame_viewport place_of(const f32 (*screen)[4]) {
    // The chip's drawing area is around its own middle.
    constexpr f32 kMiddle = 2048.0f;
    const f32 x = screen[3][0] - kMiddle + RAC5_SCREEN_WIDTH / 2.0f;
    const f32 y = screen[3][1] - kMiddle + RAC5_SCREEN_HEIGHT / 2.0f;
    const f32 half_width = std::abs(screen[0][0]);
    const f32 half_height = std::abs(screen[1][1]);

    return {x - half_width, y - half_height, x + half_width, y + half_height};
}

bool same_place(const openrac_frame_viewport& a, const openrac_frame_viewport& b) {
    return a.x0 == b.x0 && a.y0 == b.y0 && a.x1 == b.x1 && a.y1 == b.y1;
}

bool whole_screen(const openrac_frame_viewport& place) {
    return same_place(place, {0.0f, 0.0f, RAC5_SCREEN_WIDTH, RAC5_SCREEN_HEIGHT});
}

// Whether a player's view can be at `place`: it goes from side to side. The boxes of the two characters in
// the menu before a match do not.
bool side_to_side(const openrac_frame_viewport& place) {
    return place.x0 <= 0.0f && place.x1 >= RAC5_SCREEN_WIDTH;
}

// Whether `view` is seen with the camera of `draw`.
bool same_camera(const View& view, const rac5_draw_state& draw) {
    return std::memcmp(view.camera.view, draw.view, sizeof(draw.view)) == 0
           && std::memcmp(view.camera.projection, draw.projection, sizeof(draw.projection)) == 0;
}

// Whether the camera of `draw` makes what it sees larger or smaller, as the one of a page without a
// world does with its model (the skins). The window takes no such camera for the world's.
bool scales(const rac5_draw_state& draw) {
    const f32(&axis)[4] = draw.view[0];
    const f32 length = std::hypot(axis[0], axis[1], axis[2]);

    return length < 0.5f || length > 2.0f;
}

// Whether what is drawn now is for the players' picture, and where it goes: into the world of a
// view (frames().view), or over the worlds (frames().in_layer). The first mesh in a part of the
// screen gives that view its camera; what is drawn there with another one, such as a weapon in a
// menu, goes over it.
bool place_now(const rac5_draw_state& draw) {
    Frames& all = frames();

    all.in_layer = false;

    if (draw.target_width != RAC5_SCREEN_WIDTH) {
        return false;
    }

    const openrac_frame_viewport place = place_of(draw.screen);

    for (all.view = 0; all.view < all.views.size(); all.view++) {
        const View& view = all.views[all.view];

        if (same_place(view.place, place)) {
            all.in_layer = !same_camera(view, draw);
            return true;
        }
    }

    // A menu's model where there is no world, or a second view, which has its place beside the first,
    // not over it.
    if (scales(draw) || !side_to_side(place) || all.views.size() == OPENRAC_FRAME_VIEWS
        || (!all.views.empty() && (whole_screen(place) || whole_screen(all.views.front().place)))) {
        all.in_layer = true;
        return true;
    }

    View& view = all.views.emplace_back();

    std::memcpy(view.camera.view, draw.view, sizeof(draw.view));
    std::memcpy(view.camera.projection, draw.projection, sizeof(draw.projection));
    view.place = place;

    return true;
}

// Sets the colour that a mesh of `kind` has under a shadow: white, as strong as the shadow. The
// game writes it into its list by itself.
void take_shadow_strength(rac5_draw_state& draw, MeshKind kind) {
    const f32 strength = rac5_float(RAC5_LEVEL_DATA(0x001F629Cu));
    // Static meshes have it as a tint, the others as a light, whose full colour is 0x80.
    const f32 full = kind == MeshKind::Static ? 1.0f : 128.0f;

    rac5_set_row(draw.light[RAC5_LIGHT_AMBIENT], full, full, full, strength * full);
}

// Whether a mesh of `kind` drawn with `draw` can be elsewhere in the next picture. Plants stand,
// and the level's own parts are in the world's coordinates.
bool can_move(const rac5_draw_state& draw, MeshKind kind) {
    constexpr f32 kUnit[4][4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}};

    return kind == MeshKind::Skinned
           || (kind != MeshKind::Shrub && std::memcmp(draw.world, kUnit, sizeof(kUnit)) != 0);
}

// Gives each of `vertices`, packet `packet` of the mesh at `data`, its place in the last picture.
// The mesh stands at `origin`.
void follow(
    std::vector<Vertex>& vertices, gaddr data, std::size_t packet, const std::array<f32, 3>& origin
) {
    Frames& all = frames();
    // The data's place, its packet, and the view, of which there are no more than sixteen.
    const u64 mesh = u64{data} << 32 | static_cast<u64>(packet) << 4 | static_cast<u64>(all.view);

    all.places.clear();

    for (const Vertex& vertex : vertices) {
        all.places.insert(all.places.end(), vertex.position.begin(), vertex.position.end());
    }

    const auto before = all.motion.follow(mesh, origin, all.places);

    // One that was not there stays where it is.
    for (std::size_t n = 0; n < before.size(); n++) {
        vertices[n / 3].previous[n % 3] = before[n];
        vertices[n / 3].followed = true;
    }
}

// Says where the shadow that `draw` casts on `vertices`, the last that were put into the world, was on
// them in the last picture.
void follow_shadow(const rac5_draw_state& draw, std::span<const Vertex> vertices) {
    Frames& all = frames();

    if (draw.projected == 0) {
        return;
    }

    const auto cast = all.shadows.follow(
        draw.image.pixels,
        u64{draw.drawn} << 32 | static_cast<u64>(all.view),
        matrix_of(draw.texture),
        matrix_of(draw.world)
    );

    if (!cast) {
        return;
    }

    bool moved = false;

    all.places.clear();

    for (const Vertex& vertex : vertices) {
        const std::array<f32, 3>& before = vertex.followed ? vertex.previous : vertex.position;
        const std::array<f32, 3> now{vertex.coordinates[0], vertex.coordinates[1], vertex.divisor};

        // As far from its place now as the shadow and the vertex came since. What lifts the ground a
        // little under a shadow is the same in both.
        for (std::size_t r = 0; r < now.size(); r++) {
            f32 step = cast->now[3][r] - cast->before[3][r];

            for (std::size_t c = 0; c < before.size(); c++) {
                step += cast->now[c][r] * vertex.position[c] - cast->before[c][r] * before[c];
            }

            moved = moved || step != 0.0f;
            all.places.push_back(now[r] - step);
        }

        // Behind the light, as assets/geometry/rac5_shading.cpp has it.
        all.places.back() = std::max(all.places.back(), 0.0f);
    }

    if (moved) {
        Strip& strip = all.views[all.view].strips.back();

        set_slid(strip, strip.colours.size() - vertices.size(), all.places);
    }
}

// A number for all that light_mesh makes of `block` drawn with `draw` as a mesh of `kind`: the fields
// that shading_of takes.
u64 lighting_of(const rac5_draw_state& draw, MeshKind kind, gaddr data, const Block& block) {
    const auto add = [](u64 hash, const auto& field) {
        return content_of({reinterpret_cast<const u8*>(&field), sizeof(field)}, hash);
    };
    const std::array<u64, 2> mesh{
        block.content, u64{data} << 32 | static_cast<u64>(kind) << 1 | u64{draw.projected != 0}
    };

    u64 hash = add(add(add(kFirstHash, mesh), draw.world), draw.uv);

    if (draw.projected != 0) {
        hash = add(hash, draw.texture);
    }

    // A static mesh has none of the others, and mostly no point light either: one without a colour,
    // which stands where the last thing that shone left it.
    if (kind == MeshKind::Static) {
        const f32(&colour)[4] = draw.light[RAC5_LIGHT_POINT_COLOUR];

        hash = add(hash, draw.light[RAC5_LIGHT_AMBIENT]);

        if (colour[0] == 0.0f && colour[1] == 0.0f && colour[2] == 0.0f) {
            return hash;
        }
    }

    return add(add(add(add(hash, draw.light), draw.added), draw.tint), draw.normal_scale);
}

// Lights and places the packets of a mesh of `kind` drawn with `draw`: `lit` gets the vertices of
// each, none for one without a triangle.
void light_mesh(
    const rac5_draw_state& draw, MeshKind kind, const std::vector<MeshPacket>& packets, LitMesh& lit
) {
    const MeshState state = shading_of(draw, kind);
    std::vector<LitVertex>& vertices = frames().vertices;

    lit.resize(packets.size());

    for (std::size_t number = 0; number < packets.size(); number++) {
        const MeshPacket& packet = packets[number];

        lit[number].clear();

        // Two make no triangle.
        if (packet.vertices.size() < 3) {
            continue;
        }

        lit[number].reserve(packet.vertices.size());

        // Under a projected texture a vertex has another place on it, and a third number there.
        if (state.projected) {
            for (const auto& from : packet.vertices) {
                const ShadedVertex shaded =
                    openrac::assets::rac5::shade_mesh_vertex(kind, state, from);

                lit[number].push_back(
                    {{shaded.position[0], shaded.position[1], shaded.position[2]},
                     {shaded.uv[0], shaded.uv[1]},
                     packed(shaded.colour),
                     shaded.uv[2]}
                );
            }

            continue;
        }

        openrac::assets::rac5::light_mesh_vertices(kind, state, packet.vertices, vertices);

        for (const LitVertex& vertex : vertices) {
            lit[number].push_back({vertex.position, vertex.uv, packed(vertex.colour)});
        }
    }
}

// Puts the block at `data`, lit and placed, into the frame.
void draw_packets(const rac5_draw_state& draw, MeshKind kind, gaddr data, const Block& block) {
    Frames& all = frames();
    const bool moves = can_move(draw, kind);
    const bool even_fog = kind == MeshKind::Skinned || kind == MeshKind::Shrub;

    const auto light = [&](LitMesh& lit) {
        light_mesh(draw, kind, block.packets, lit);
    };
    std::array<f32, 3> origin{};
    bool placed = false;  // `origin` is known

    // A character's bones are elsewhere in every picture.
    if (kind == MeshKind::Skinned) {
        light(all.character);
    }

    const LitMesh& lit = kind == MeshKind::Skinned
                             ? all.character
                             : all.lit.get(lighting_of(draw, kind, data, block), light);

    for (std::size_t number = 0; number < lit.size(); number++) {
        if (lit[number].empty()) {
            continue;
        }

        const MeshPacket& packet = block.packets[number];
        const Look look = look_of(draw, packet.textured, packet.blended, packet.fogged, even_fog);

        if (!moves) {
            if (put(draw, look, lit[number])) {
                follow_shadow(draw, lit[number]);
            }

            continue;
        }

        // The whole mesh stands where its first vertex is.
        if (!placed) {
            origin = lit[number].front().position;
            placed = true;
        }

        all.moving = lit[number];
        follow(all.moving, data, number, origin);

        if (put(draw, look, all.moving)) {
            follow_shadow(draw, all.moving);
        }
    }
}

// Makes the picture's alpha, which only the glow reads here, `alpha` everywhere.
void clear_marks(u32 alpha) {
    (void)openrac_frame_fill_depth(
        nullptr,
        alpha << 24,
        OPENRAC_BLEND_OPAQUE | OPENRAC_PICTURE_WHOLE,
        0,
        24,
        OPENRAC_DEPTH_ALWAYS,
        OPENRAC_WRITE_ALPHA
    );
}

// Marks in the picture's alpha what is seen of a strip that glows.
void mark_glow(const Strip& strip) {
    Strip mark = strip;

    mark.look.material.flags &= ~(OPENRAC_MATERIAL_BLEND | OPENRAC_MATERIAL_DEPTH_WRITE);
    mark.look.material.writes = OPENRAC_MATERIAL_WRITE_ALPHA;
    mark.look.fog = Fog::None;
    std::ranges::fill(mark.colours, 0xFFFFFFFFu);
    hand_over(mark);
}

// The glow of what is marked: the window's effect with the game's numbers.
void add_glow() {
    openrac_screen_effect effect{};

    effect.kind = OPENRAC_SCREEN_GLOW;
    effect.tint = 0x80808080u;
    effect.threshold = 0x20;
    effect.strength = 0x80;
    openrac_frame_screen_effect(&effect);
}

// In a game for two players at two computers, leaves the player's own view of the two, on the whole
// screen: it has the angle of such a view from top to bottom, and twice that from side to side.
void keep_own_view(std::vector<View>& views) {
    const int player = rac5_coop_view_player();

    // Both players are here, or the game shows one view already.
    if (player < 0 || views.empty() || whole_screen(views.front().place)) {
        return;
    }

    // The first player's is the upper one.
    std::erase_if(views, [player](const View& view) {
        return (view.place.y0 > 0.0f) != (player == 1);
    });

    // The one that is left.
    for (View& view : views) {
        view.camera.projection[0][0] *= 2.0f;
        view.place = {0.0f, 0.0f, RAC5_SCREEN_WIDTH, RAC5_SCREEN_HEIGHT};
    }
}

// Hands the world of `view` to the window: player `player`'s part of a split screen, or the whole when it is less than 0.
void hand_over(const View& view, int player) {
    // What rac5_draw_camera answers when the window asks for the view's.
    frames().shown = view.camera;

    if (player >= 0) {
        openrac_frame_view_begin(player, &view.place);
    }

    const Glow glow = frames().glow;

    if (glow != Glow::None) {
        clear_marks(glow == Glow::Whole ? 0x80 : 0);
    }

    openrac_frame_world(kAllLayers);

    for (const Strip& strip : view.strips) {
        hand_over(strip);
    }

    if (glow == Glow::Marked) {
        for (const Strip& strip : view.strips) {
            if (strip.look.glows) {
                mark_glow(strip);
            }
        }
    }

    if (glow != Glow::None) {
        add_glow();
    }

    if (player >= 0) {
        openrac_frame_view_end();
    }
}

// Notes that `vertices`, of the batch that `draw` says, are the last ones that were put into the
// world.
void note_batch(const rac5_draw_state& draw, std::span<const Vertex> vertices) {
    Frames& all = frames();
    const std::vector<Strip>& strips = all.views[all.view].strips;

    all.particles.add(
        {.batch = draw.batch,
         .effect = draw.batch_state,
         .corners = static_cast<std::size_t>(draw.batch_corners),
         .first = static_cast<std::size_t>(draw.batch_first),
         .view = all.view,
         .strip = strips.size() - 1,
         .place = strips.back().colours.size() - vertices.size()},
        vertices
    );
}

// Has the particles of the frame move from where they were in the last one.
void move_particles() {
    Frames& all = frames();
    std::vector<openrac::game::rac5::ParticleView> seen;

    for (View& view : all.views) {
        seen.push_back(
            {&view.strips,
             openrac::game::rac5::eye_of(view.camera.view).place,
             2.0f / (RAC5_SCREEN_HEIGHT * std::abs(view.camera.projection[1][1]))}
        );
    }

    all.particles.move(seen);
}

// Whether something of the frame's world was drawn.
bool world_begun() {
    return std::ranges::any_of(frames().views, [](const View& view) {
        return !view.strips.empty();
    });
}

// Whether what is drawn in 2D now goes over the world, or over a model where there is no world.
bool over_begun() {
    return world_begun() || !frames().over.empty();
}

}  // namespace

void rac5_draw_mesh(gaddr data, uint32_t bytes) {
    if (rac5_draw.mesh == RAC5_MESH_NONE || bytes == 0 || !rac5_draw_native()) {
        return;
    }

    const auto kind = static_cast<MeshKind>(rac5_draw.mesh);
    const bool shadow = in_shadow_square(rac5_draw);

    if (!shadow && !place_now(rac5_draw)) {
        return;
    }

    rac5_draw_state draw = rac5_draw;

    if (!shadow && draw.projected != 0) {
        // What is projected on the ground is a shadow, or nothing that is known here.
        if (rac5_shadow_image(draw.drawn, &draw.image) == 0) {
            return;
        }

        take_shadow_strength(draw, kind);
    }

    // Host C called this: no exception may leave it.
    try {
        const Block& block = mesh_at(kind, data, bytes);

        if (shadow) {
            draw_silhouette(draw, kind, block.packets);
        } else {
            draw_packets(draw, kind, data, block);
        }
    } catch (const std::exception& fault) {
        report(fault.what(), data);
    }
}

int rac5_draw_in_view(float screen[4][4]) {
    if (rac5_draw.target_width != RAC5_SCREEN_WIDTH) {
        return 0;
    }

    const openrac_frame_viewport place = place_of(screen);

    const bool found = std::ranges::any_of(frames().views, [&place](const View& view) {
        return same_place(view.place, place) && same_camera(view, rac5_draw);
    });

    return found ? 1 : 0;
}

void rac5_draw_particles(
    const rac5_particle_vertex* vertices, int count, int shape, const float colour[4], unsigned how
) {
    // An upright rectangle has no meaning in the world.
    if (count < 3 || shape == RAC5_SPRITES || !place_now(rac5_draw)) {
        return;
    }

    const bool smooth = (how & RAC5_SMOOTH) != 0;

    const f32(&world)[4][4] = rac5_draw.world;
    std::vector<Vertex> placed;

    for (int i = 0; i < count; i++) {
        const rac5_particle_vertex& from = vertices[i];
        Vertex to;
        Vector4 lit{};

        for (std::size_t r = 0; r < 3; r++) {
            to.position[r] = world[0][r] * from.position[0] + world[1][r] * from.position[1]
                             + world[2][r] * from.position[2] + world[3][r] * from.position[3];
        }

        for (std::size_t c = 0; c < 2; c++) {
            to.coordinates[c] = from.uv[c] * rac5_draw.uv[c] + rac5_draw.uv[c + 2];
        }

        for (std::size_t c = 0; c < 4; c++) {
            lit[c] = from.colour[c] * colour[c];
        }

        to.colour = packed(lit);
        placed.push_back(to);
    }

    const Look look = look_of(
        rac5_draw,
        (how & RAC5_TEXTURED) != 0,
        (how & RAC5_BLENDED) != 0,
        (how & RAC5_FOGGED) != 0,
        false
    );

    if (rac5_draw.particle_data != 0) {
        follow(placed, rac5_draw.particle_data, rac5_draw.particle_part, placed.front().position);
    }

    // A smooth strip goes as it is.
    if (shape == RAC5_STRIP && smooth) {
        if (put(rac5_draw, look, placed) && rac5_draw.batch != 0) {
            note_batch(rac5_draw, placed);
        }

        return;
    }

    const int triangles = shape == RAC5_TRIANGLES ? count / 3 : count - 2;

    // The rest, triangle by triangle: a flat one has the colour of its last vertex.
    for (int i = 0; i < triangles; i++) {
        const int first = shape == RAC5_TRIANGLES ? i * 3 : shape == RAC5_FAN ? 0 : i;
        const int second = shape == RAC5_TRIANGLES ? first + 1 : i + 1;

        std::vector<Vertex> triangle{
            placed[static_cast<std::size_t>(first)],
            placed[static_cast<std::size_t>(second)],
            placed[static_cast<std::size_t>(second) + 1]
        };

        if (!smooth) {
            triangle[0].colour = triangle[1].colour = triangle[2].colour;
        }

        (void)put(rac5_draw, look, triangle);
    }
}

void rac5_draw_item(const openrac_game_ui_item* item, int behind) {
    Frames& all = frames();

    openrac_game_ui_item placed = *item;

    // The other player's part of the HUD is for his own computer.
    if (rac5_coop_view_item(&placed) == 0) {
        return;
    }

    // TODO: 2D between two parts of the world goes over both.
    (behind != 0 || !over_begun() ? all.under : all.over).add(placed);
}

void rac5_draw_depth(const float rect[4], uint32_t depth) {
    // Before the world there is no depth to change.
    if (over_begun()) {
        frames().over.add_depth({rect[0], rect[1], rect[2], rect[3]}, depth);
    }
}

void rac5_draw_fill(uint32_t colour, int blend) {
    frames().over.add_fill(colour, blend);
}

void rac5_draw_copy_frame(void) {
    frames().over.add_snapshot(RAC5_FRAME_COPY);
}

void rac5_draw_previous(uint32_t picture, uint32_t run) {
    frames().over.add_previous(picture, run);
}

void rac5_draw_picture_strip(const rac5_particle_vertex* vertices, int count, uint32_t picture) {
    std::vector<Vertex> strip;
    Look look = look_of(rac5_draw, true, true, false, false);

    look.image = {};
    look.image.pixels = picture;
    // The game does not read a frame's alpha.
    look.material.flags &= ~OPENRAC_MATERIAL_TEXTURE_ALPHA;

    for (int i = 0; i < count; i++) {
        const rac5_particle_vertex& from = vertices[i];

        strip.push_back(
            {{from.position[0], from.position[1], 1.0f},
             {from.uv[0], from.uv[1]},
             packed({from.colour[0], from.colour[1], from.colour[2], from.colour[3]})}
        );
    }

    frames().over.add_strip(look, strip, true);
}

void rac5_draw_glow(int whole) {
    frames().glow = whole != 0 ? Glow::Whole : Glow::Marked;
}

void rac5_draw_frame_done(void) {
    Frames& all = frames();

    move_particles();
    std::erase_if(all.views, [](const View& view) { return view.strips.empty(); });
    keep_own_view(all.views);
    all.has_shown = !all.views.empty();
    openrac_frame_screen(RAC5_SCREEN_WIDTH, RAC5_SCREEN_HEIGHT);

    // A film's frame has its picture and 2D, no world.
    const bool in_film = rac5_film_begin() != 0;

    all.under.hand_over(in_film);

    if (!all.views.empty()) {
        const bool split = !whole_screen(all.views.front().place);

        // The window takes the frame's camera here, and each view's of a split screen with its world.
        all.shown = all.views.front().camera;
        all.new_shot = all.shots.cut_to(openrac::game::rac5::eye_of(all.shown.view));
        openrac_game_draw(kAllLayers);

        for (std::size_t player = 0; player < all.views.size(); player++) {
            hand_over(all.views[player], split ? static_cast<int>(player) : -1);
        }

        // Who asks after the frame gets the first player's.
        all.shown = all.views.front().camera;
    }

    all.over.hand_over(in_film);

    if (in_film) {
        rac5_film_end();
    }

    rac5_mix_frame();

    rac5_shadow_frame_done();
    all.motion.begin_picture();
    all.particles.begin_picture();
    all.shadows.begin_picture();
    all.lit.end_picture();

    // The next world's camera moves from nothing.
    if (!all.has_shown) {
        all.shots.forget();
    }

    rac5_draw_frame_dropped();
}

void rac5_draw_frame_dropped(void) {
    Frames& all = frames();

    all.under.clear();
    all.over.clear();

    // The game drops the frame that was handed over as well: that leaves the memory where it is.
    if (!all.views.empty()) {
        all.last.clear();
        all.reused = 0;
    }

    for (View& view : all.views) {
        for (Strip& strip : view.strips) {
            all.last.push_back(worth_keeping(strip) ? std::move(strip) : Strip{});
        }
    }

    all.views.clear();
    all.motion.begin_again();
    all.particles.begin_again();
    all.shadows.begin_again();
    all.glow = Glow::None;
}

void rac5_draw_forget_meshes(void) {
    rac5_draw_frame_dropped();
    frames().last.clear();
    frames().blocks.clear();
    frames().motion.forget();
    frames().particles.forget();
    frames().shadows.forget();
    frames().lit.clear();
}

int rac5_draw_camera(float view[4][4], float projection[4][4]) {
    const Frames& all = frames();

    if (!all.has_shown) {
        return 0;
    }

    std::memcpy(view, all.shown.view, sizeof(all.shown.view));
    std::memcpy(projection, all.shown.projection, sizeof(all.shown.projection));

    return 1;
}

int rac5_draw_new_shot(void) {
    return frames().new_shot ? 1 : 0;
}
