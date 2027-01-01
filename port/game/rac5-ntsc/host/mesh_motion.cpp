// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Which mesh of the last picture each mesh is (mesh_motion.h).

#include "mesh_motion.h"

#include <cstddef>
#include <utility>

namespace openrac::game::rac5 {
namespace {

// Returns the square of the distance from `a` to `b`.
float distance_squared(const std::array<float, 3>& a, const std::array<float, 3>& b) {
    float sum = 0.0f;

    // The three axes.
    for (std::size_t n = 0; n < a.size(); ++n) {
        sum += (a[n] - b[n]) * (a[n] - b[n]);
    }

    return sum;
}

}  // namespace

MeshMotion::Piece* MeshMotion::piece_before(
    std::uint64_t mesh, const std::array<float, 3>& origin, std::size_t count
) {
    const auto found = m_before.last.find(mesh);

    // The last picture had no such mesh.
    if (found == m_before.last.end()) {
        return nullptr;
    }

    Piece* nearest = nullptr;
    float least = kFarthestStep * kFarthestStep;

    // Its copies there, the last drawn first; each is one mesh's of this picture at most.
    for (std::uint32_t at = found->second; at != 0; at = m_before.pieces[at - 1].next) {
        Piece& piece = m_before.pieces[at - 1];
        const float step = distance_squared(piece.origin, origin);

        // The nearest that is still free and has as many vertices.
        if (!piece.taken && piece.count == count && step <= least) {
            nearest = &piece;
            least = step;
        }
    }

    return nearest;
}

std::span<const float> MeshMotion::follow(
    std::uint64_t mesh, const std::array<float, 3>& origin, std::span<const float> places
) {
    std::uint32_t& last = m_now.last[mesh];

    m_now.pieces.push_back(
        {origin,
         static_cast<std::uint32_t>(m_now.places.size()),
         static_cast<std::uint32_t>(places.size()),
         last,
         false}
    );
    last = static_cast<std::uint32_t>(m_now.pieces.size());
    m_now.places.insert(m_now.places.end(), places.begin(), places.end());

    Piece* before = piece_before(mesh, origin, places.size());

    // New in this picture.
    if (before == nullptr) {
        return {};
    }

    before->taken = true;

    return std::span(m_before.places).subspan(before->first, before->count);
}

void MeshMotion::begin_picture() {
    std::swap(m_now, m_before);
    begin_again();
}

void MeshMotion::begin_again() {
    // Emptied, not freed: the next picture is about as large.
    m_now.places.clear();
    m_now.pieces.clear();
    m_now.last.clear();

    // What moved from the last picture is drawn anew.
    for (Piece& piece : m_before.pieces) {
        piece.taken = false;
    }
}

void MeshMotion::forget() {
    begin_picture();
    begin_picture();
}

}  // namespace openrac::game::rac5
