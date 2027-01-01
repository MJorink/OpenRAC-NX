// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Size Matters' shadows. The game draws a body from above in one shade into a small square of the
// chip's memory (the hero's in one, every enemy's in another, one after the other), and then draws
// the ground again with that square as a texture. The squares are pictures here
// (assets/geometry/rac5_silhouette.h), which go to the window as port pictures (openrac/frame.h).

#include <array>
#include <cstddef>
#include <vector>

#include "assets/geometry/rac5_mesh.h"
#include "assets/geometry/rac5_shading.h"
#include "assets/geometry/rac5_silhouette.h"
#include "draw.h"
#include "mesh_state.h"
#include "openrac/frame.h"

namespace {

using openrac::assets::f32;
using openrac::assets::u32;
using openrac::assets::u8;
using openrac::assets::rac5::MeshKind;
using openrac::assets::rac5::MeshPacket;
using openrac::assets::rac5::MeshState;
using openrac::assets::rac5::Silhouette;
using openrac::assets::rac5::Vector4;

// The game's two squares (gRT_ShadowBuffer and gRT_AuxBuffer), and the bits they keep of each part of
// a colour: the second one has 16 bits a pixel.
constexpr std::array<gaddr, 2> kTargets{0x01FD30C0u, 0x01FD30D8u};
constexpr std::array<int, 2> kBits{8, 5};

// The first port picture of a frame's shadows, and how many a frame can have.
constexpr u32 kFirstPicture = 0x53484144u;
constexpr u32 kMostPictures = 64;

// One of the game's squares.
struct Square {
    Silhouette picture;
    // The port picture that has it as it is now, 0 for none yet.
    u32 given = 0;
};

// The squares, and how many pictures the frame has. Only the game's thread draws.
struct Shadows {
    std::array<Square, kTargets.size()> squares{
        Square{Silhouette(kBits[0])}, Square{Silhouette(kBits[1])}
    };
    u32 pictures = 0;
};

Shadows& shadows() {
    static Shadows all;

    return all;
}

// The square at `target`, or none.
Square* square_at(gaddr target) {
    for (std::size_t n = 0; n < kTargets.size(); n++) {
        if (kTargets[n] == target) {
            return &shadows().squares[n];
        }
    }

    return nullptr;
}

// Where `position` is in the square, in its pixels from the top left. The chip has that where it
// has the top left of the players' picture, whose middle is at 2048, 2048.
std::array<f32, 2> in_square(const Vector4& position) {
    constexpr f32 kLeft = 2048.0f - RAC5_SCREEN_WIDTH / 2.0f;
    constexpr f32 kTop = 2048.0f - RAC5_SCREEN_HEIGHT / 2.0f;

    return {position[0] / position[3] - kLeft, position[1] / position[3] - kTop};
}

// The colour that a body has in the square, in the chip's whole numbers: the light's 0x80 times
// what the game asks for, on its plain grey texture. The square's camera has no perspective, so
// everything is as near as can be and has no fog.
Silhouette::Colour colour_of(const rac5_draw_state& draw) {
    constexpr f32 kLight = 128.0f;
    constexpr int kGrey = 0x7F;
    Silhouette::Colour out{};

    for (std::size_t part = 0; part < out.size(); part++) {
        const auto asked = static_cast<f32>(draw.silhouette >> (8 * part) & 0xFF);
        const int lit = static_cast<int>(kLight * asked / 255.0f);

        out[part] = static_cast<u8>(kGrey * lit / 128);
    }

    return out;
}

}  // namespace

bool in_shadow_square(const rac5_draw_state& draw) {
    // The second square is larger when the game makes its glow there.
    return draw.target_width == Silhouette::kGameSide && square_at(draw.target) != nullptr;
}

void draw_silhouette(
    const rac5_draw_state& draw, MeshKind kind, const std::vector<MeshPacket>& packets
) {
    Square* const square = square_at(draw.target);

    if (square == nullptr) {
        return;
    }

    MeshState state = shading_of(draw, kind);

    state.view = matrix_of(draw.view);
    state.projection = matrix_of(draw.projection);
    state.screen = matrix_of(draw.screen);
    square->given = 0;
    const Silhouette::Colour colour = colour_of(draw);

    for (const MeshPacket& packet : packets) {
        std::array<std::array<f32, 2>, 3> corners{};

        // Every vertex makes a triangle with the two before it.
        for (std::size_t n = 0; n < packet.vertices.size(); n++) {
            const auto shaded =
                openrac::assets::rac5::shade_mesh_vertex(kind, state, packet.vertices[n]);

            corners = {corners[1], corners[2], in_square(shaded.position)};

            if (n >= 2) {
                square->picture.fill(corners, colour);
            }
        }
    }
}

void rac5_shadow_begin(gaddr target) {
    // The game clears the square, and draws one body into it.
    if (Square* const square = square_at(target); square != nullptr) {
        square->picture.clear();
        square->given = 0;
    }
}

void rac5_shadow_spread(gaddr target, int pixels) {
    Square* const square = square_at(target);

    if (square != nullptr && !square->picture.empty()) {
        square->picture.spread(pixels);
        square->given = 0;
    }
}

int rac5_shadow_image(gaddr target, openrac_game_ui_image* image) {
    Square* const square = square_at(target);
    Shadows& all = shadows();

    // Not one of them, or without a body: what else the game draws there is not a shadow.
    if (square == nullptr || square->picture.empty()) {
        return 0;
    }

    // Given once, however many meshes it falls on.
    if (square->given == 0) {
        if (all.pictures == kMostPictures) {
            return 0;
        }

        square->given = kFirstPicture + all.pictures++;
        openrac_frame_picture_set(
            square->given, square->picture.rgba().data(), Silhouette::kSide, Silhouette::kSide
        );
    }

    *image = {};
    image->pixels = square->given;
    image->width = Silhouette::kSide;
    image->height = Silhouette::kSide;

    return 1;
}

void rac5_shadow_frame_done(void) {
    Shadows& all = shadows();

    all.pictures = 0;

    for (Square& square : all.squares) {
        square.given = 0;
    }
}
