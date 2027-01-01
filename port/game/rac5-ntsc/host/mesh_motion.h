// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Where each mesh of Size Matters' picture was in the picture before, so that the window can draw the
// frames between the two (openrac_frame_strip_desc::previous). The game shows 30 pictures a second.
//
// The host C sees meshes and no objects, so a mesh is known again by its data, and of several copies
// of one mesh the nearest is taken for the same thing.

#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <unordered_map>
#include <vector>

namespace openrac::game::rac5 {

// The places of a picture's meshes, and of the picture's before it. Not copied; the game draws from
// one thread, which alone uses it.
class MeshMotion {
public:
    // How far a mesh may move from one picture to the next and still be the same one, in the game's
    // units. The hero runs about a quarter of a unit in that time (assumed).
    static constexpr float kFarthestStep = 4.0f;

    // Keeps the places of a mesh's vertices, `places` (three numbers each), for the next picture.
    // `mesh` names its data and the view it is drawn in, `origin` is where it stands. Returns where
    // the same vertices were in the last picture, valid until the next call of begin_picture; empty
    // for a mesh that was not there, or changed its shape.
    std::span<const float> follow(
        std::uint64_t mesh, const std::array<float, 3>& origin, std::span<const float> places
    );

    // Starts the next picture: what was kept is the last one's from here on.
    void begin_picture();

    // Starts the picture that is being drawn over: the game left it unfinished.
    void begin_again();

    // Forgets both pictures: what comes next has nothing to move from.
    void forget();

private:
    // One mesh as it was drawn.
    struct Piece {
        std::array<float, 3> origin{};  // Where it stood.
        std::uint32_t first = 0;        // Its first number in Picture::places.
        std::uint32_t count = 0;        // How many numbers it has there.
        std::uint32_t next = 0;         // The next piece of the same data plus one; 0 for none.
        bool taken = false;             // A mesh of the new picture has moved from it already.
    };

    // One picture's meshes.
    struct Picture {
        std::vector<float> places;                              // Every vertex's, mesh by mesh.
        std::vector<Piece> pieces;                              // In the order they were drawn.
        std::unordered_map<std::uint64_t, std::uint32_t> last;  // By data: its last piece plus one.
    };

    // Returns the piece of the last picture that the mesh moved from, or null.
    Piece* piece_before(std::uint64_t mesh, const std::array<float, 3>& origin, std::size_t count);

    Picture m_now;     // The picture being drawn.
    Picture m_before;  // The last one.
};

}  // namespace openrac::game::rac5
