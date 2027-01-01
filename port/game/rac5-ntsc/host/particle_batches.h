// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The batches of particles of one picture, and where in the world's strips they went, so that each
// particle can get its place in the last picture (particle_motion.h) when all of them are drawn.

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "assets/bytes.h"
#include "particle_motion.h"
#include "strips.h"

namespace openrac::game::rac5 {

// What one player sees, for the particles in it.
struct ParticleView {
    std::vector<Strip>* strips = nullptr;
    std::array<assets::f32, 3> eye{};
    assets::f32 pixel = 0.0f;  // How large a pixel of the game's picture is at a distance of 1.
};

// A piece of a batch: what the game draws at a time.
struct ParticlePiece {
    std::uint32_t batch = 0;   // Another number for every batch of the picture.
    std::uint32_t effect = 0;  // The same for all batches drawn alike, in every picture.
    std::size_t corners = 0;   // How many vertices each particle has, 0 when it is not known.
    std::size_t first = 0;     // Which of the batch's vertices it starts with.
    std::size_t view = 0;      // Where it went: the view,
    std::size_t strip = 0;     // its strip,
    std::size_t place = 0;     // and the place there of the piece's first vertex.
};

// A picture's batches. Not copied; for the game's thread alone.
class ParticleBatches {
public:
    // Keeps `vertices`, which are in the world's strips at the place that `piece` says.
    void add(const ParticlePiece& piece, std::span<const Vertex> vertices);

    // Says in the strips of `views` where the particles were in the last picture. Once a picture,
    // when all of it is drawn.
    void move(std::span<const ParticleView> views);

    // Starts the next picture.
    void begin_picture();

    // Starts the picture again: the game left it unfinished.
    void begin_again();

    // Forgets everything.
    void forget();

private:
    // One batch.
    struct Batch {
        std::uint32_t number = 0;
        std::uint32_t effect = 0;
        std::size_t view = 0;
        std::size_t first = 0;     // Its first vertex in m_places and m_colours.
        std::size_t count = 0;     // How many it has there.
        std::size_t particle = 0;  // Its first particle, as m_motion counts them.
        std::size_t corners =
            0;              // How many vertices each of its particles has; 0: none is followed.
        bool whole = true;  // No vertex is missing.
    };

    // A piece that is in the strips.
    struct Piece {
        ParticlePiece at;
        std::size_t batch = 0;  // Its place in m_batches.
        std::size_t count = 0;  // How many vertices it has.
    };

    // Finds out how many vertices each particle of `batch` has: six where the game joins rectangles
    // to one strip, all of them for one that it draws alone, 0 for what is no particle.
    std::size_t corners_of(const Batch& batch) const;

    // Gives the particles of `batch` to m_motion.
    void split(Batch& batch, const ParticleView& view);

    // Finds the last places of the particles of `batch`. False when all are new.
    bool find_places(const Batch& batch);

    ParticleMotion m_motion;
    std::vector<Batch> m_batches;
    std::vector<Piece> m_pieces;
    std::vector<assets::f32> m_places;     // Three numbers for each vertex of all batches.
    std::vector<assets::f32> m_before;     // The same in the last picture.
    std::vector<std::uint32_t> m_colours;  // One for each.
};

}  // namespace openrac::game::rac5
