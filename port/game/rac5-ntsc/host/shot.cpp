// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Tells a camera's cut from its movement (shot.h).

#include "shot.h"

#include <cmath>
#include <cstddef>

namespace openrac::game::rac5 {
namespace {

// Half of what the hero runs in a second is far more than a camera changes its move by in a 30th of
// one. A picture wrongly taken for a cut only stays without frames between it and the last.
constexpr float kFarthestJump = 1.0f;
// A smaller jump is a cut when the camera turned as well: these are cosines, of 10 and 30 degrees.
constexpr float kSmallJump = 0.4f;
constexpr float kSmallTurn = 0.985f;
constexpr float kLargestTurn = 0.866f;

// Returns how long `v` is.
float length(const std::array<float, 3>& v) {
    return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
}

}  // namespace

Eye eye_of(const float (&view)[4][4]) {
    Eye eye;

    // The rows are the camera's axes, right, up and back, and the last column is the world's origin
    // along them.
    for (std::size_t c = 0; c < 3; c++) {
        eye.place[c] =
            -(view[3][0] * view[c][0] + view[3][1] * view[c][1] + view[3][2] * view[c][2]);
        eye.forward[c] = -view[c][2];
    }

    return eye;
}

bool ShotWatch::cut_to(const Eye& eye) {
    std::array<float, 3> move{};
    std::array<float, 3> change{};
    float turn = 0.0f;

    // By axis: the move, how it differs from the one before, and the cosine of the turn.
    for (std::size_t c = 0; c < 3; c++) {
        move[c] = eye.place[c] - m_last.place[c];
        change[c] = move[c] - m_pace[c];
        turn += eye.forward[c] * m_last.forward[c];
    }

    // A camera that stops has not cut, however fast it was.
    const float jump = std::fmin(length(move), length(change));
    const bool cut = !m_known || jump > kFarthestJump || turn < kLargestTurn
                     || (jump > kSmallJump && turn < kSmallTurn);

    // A new shot has no pace yet.
    m_pace = cut ? std::array<float, 3>{} : move;
    m_last = eye;
    m_known = true;

    return cut;
}

}  // namespace openrac::game::rac5
