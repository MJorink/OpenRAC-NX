// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// From the game's batches to single particles, and back into the strips (particle_batches.h).

#include "particle_batches.h"

#include <algorithm>
#include <cmath>

namespace openrac::game::rac5 {
namespace {

using assets::f32;

// A rectangle in a strip of many: its first and its last corner are there twice, so that nothing is
// drawn on the way to the next.
constexpr std::size_t kJoined = 6;
// The most vertices of one thing that is known again as a whole.
constexpr std::size_t kMostCorners = 64;

// Whether vertices `a` and `b` of `places` are at the same place.
bool same_place(std::span<const f32> places, std::size_t a, std::size_t b) {
    return std::ranges::equal(places.subspan(a * 3, 3), places.subspan(b * 3, 3));
}

}  // namespace

void ParticleBatches::add(const ParticlePiece& piece, std::span<const Vertex> vertices) {
    if (m_batches.empty() || m_batches.back().number != piece.batch) {
        Batch next;

        next.number = piece.batch;
        next.effect = piece.effect;
        next.corners = piece.corners;
        next.view = piece.view;
        next.first = m_colours.size();
        m_batches.push_back(next);
    }

    Batch& batch = m_batches.back();

    // One that was left out, as it has no place in the world.
    if (piece.first > batch.count || piece.view != batch.view) {
        batch.whole = false;
        return;
    }

    m_pieces.push_back({piece, m_batches.size() - 1, vertices.size()});

    // A piece can start with the last vertices of the one before.
    for (std::size_t n = batch.count - piece.first; n < vertices.size(); ++n) {
        const Vertex& vertex = vertices[n];

        m_places.insert(m_places.end(), vertex.position.begin(), vertex.position.end());
        m_colours.push_back(vertex.colour);
        ++batch.count;
    }
}

std::size_t ParticleBatches::corners_of(const Batch& batch) const {
    // The game drew them one by one.
    if (batch.corners != 0) {
        return batch.count % batch.corners == 0 ? batch.corners : 0;
    }

    const auto places = std::span(m_places).subspan(batch.first * 3, batch.count * 3);
    bool joined = batch.count % kJoined == 0;

    for (std::size_t n = 0; joined && n < batch.count; n += kJoined) {
        joined = same_place(places, n, n + 1) && same_place(places, n + 4, n + 5);
    }

    if (joined) {
        return kJoined;
    }

    return batch.count <= kMostCorners ? batch.count : 0;
}

void ParticleBatches::split(Batch& batch, const ParticleView& view) {
    batch.corners = batch.whole ? corners_of(batch) : 0;

    const std::uint64_t effect = std::uint64_t{batch.view} << 32 | batch.effect;

    for (std::size_t n = 0; batch.corners != 0 && n < batch.count; n += batch.corners) {
        const std::size_t at = batch.first + n;
        const auto corners = std::span(m_places).subspan(at * 3, batch.corners * 3);

        const f32 distance = std::hypot(
            corners[0] - view.eye[0], corners[1] - view.eye[1], corners[2] - view.eye[2]
        );

        // The first corner of a joined one has no colour.
        m_motion.add(effect, corners, m_colours[at + 1], distance * view.pixel);
    }
}

bool ParticleBatches::find_places(const Batch& batch) {
    const auto places = std::span(m_before).subspan(batch.first * 3, batch.count * 3);
    std::size_t particle = batch.particle;
    bool found = false;

    // One that is new stays where it is.
    for (std::size_t n = 0; n < batch.count; n += batch.corners) {
        const auto corners = places.subspan(n * 3, batch.corners * 3);

        found = m_motion.corners_before(particle++, corners) || found;
    }

    return found;
}

void ParticleBatches::move(std::span<const ParticleView> views) {
    std::size_t particles = 0;

    for (Batch& batch : m_batches) {
        batch.particle = particles;
        split(batch, views[batch.view]);
        particles += batch.corners != 0 ? batch.count / batch.corners : 0;
    }

    m_motion.follow();
    m_before = m_places;

    // Whether a batch moves is known before its first piece is written.
    for (Batch& batch : m_batches) {
        batch.whole = batch.corners != 0 && find_places(batch);
    }

    for (const Piece& piece : m_pieces) {
        const Batch& batch = m_batches[piece.batch];

        if (batch.whole) {
            set_previous(
                (*views[piece.at.view].strips)[piece.at.strip],
                piece.at.place,
                std::span(m_before).subspan((batch.first + piece.at.first) * 3, piece.count * 3)
            );
        }
    }
}

void ParticleBatches::begin_picture() {
    m_motion.begin_picture();
    begin_again();
}

void ParticleBatches::begin_again() {
    m_motion.begin_again();
    m_batches.clear();
    m_pieces.clear();
    m_places.clear();
    m_colours.clear();
}

void ParticleBatches::forget() {
    begin_again();
    m_motion.forget();
}

}  // namespace openrac::game::rac5
