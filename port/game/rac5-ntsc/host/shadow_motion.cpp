// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// See shadow_motion.h.

#include "shadow_motion.h"

#include <cstddef>
#include <utility>

namespace openrac::game::rac5 {

namespace {

using Matrix = ShadowMotion::Matrix;
using assets::rac5::Vector4;

// Returns what undoes `m`, whose last row is 0, 0, 0, 1 as a world matrix's is; nothing when it
// makes all flat.
std::optional<Matrix> inverse(const Matrix& m) {
    // The part that two columns and two rows make, in the order that has the sign right.
    const auto part = [&m](std::size_t column, std::size_t row) {
        const std::size_t c1 = (column + 1) % 3;
        const std::size_t c2 = (column + 2) % 3;
        const std::size_t r1 = (row + 1) % 3;
        const std::size_t r2 = (row + 2) % 3;

        return m[c1][r1] * m[c2][r2] - m[c2][r1] * m[c1][r2];
    };
    const float whole = m[0][0] * part(0, 0) + m[0][1] * part(0, 1) + m[0][2] * part(0, 2);

    // Neither nothing nor a number that is none.
    if (!(whole > 0.0f || whole < 0.0f)) {
        return std::nullopt;
    }

    Matrix out{};

    out[3][3] = 1.0f;

    for (std::size_t c = 0; c < 3; ++c) {
        for (std::size_t r = 0; r < 3; ++r) {
            out[c][r] = part(r, c) / whole;
        }
    }

    for (std::size_t r = 0; r < 3; ++r) {
        out[3][r] = -(out[0][r] * m[3][0] + out[1][r] * m[3][1] + out[2][r] * m[3][2]);
    }

    return out;
}

// Returns `a` after `b`.
Matrix product(const Matrix& a, const Matrix& b) {
    Matrix out{};

    for (std::size_t c = 0; c < 4; ++c) {
        for (std::size_t r = 0; r < 4; ++r) {
            for (std::size_t n = 0; n < 4; ++n) {
                out[c][r] += a[n][r] * b[c][n];
            }
        }
    }

    return out;
}

}  // namespace

ShadowMotion::Shadow* ShadowMotion::nearest(std::uint64_t group, const Matrix& cast) {
    float best = kFarthestStep * kFarthestStep;
    Shadow* found = nullptr;

    // The light goes along with what casts the shadow, so the last column has its place.
    for (Shadow& shadow : m_before) {
        float distance = 0.0f;

        for (std::size_t r = 0; r < 3; ++r) {
            const float step = cast[3][r] - shadow.cast[3][r];

            distance += step * step;
        }

        if (!shadow.taken && shadow.group == group && distance <= best) {
            best = distance;
            found = &shadow;
        }
    }

    return found;
}

std::optional<ShadowMotion::Cast> ShadowMotion::follow(
    std::uint32_t image, std::uint64_t group, const Matrix& texture, const Matrix& world
) {
    const auto with_before = [](const Shadow& shadow) -> std::optional<Cast> {
        if (!shadow.before) {
            return std::nullopt;
        }

        return Cast{shadow.cast, *shadow.before};
    };

    // One shadow falls on many meshes.
    for (const Shadow& shadow : m_now) {
        if (shadow.image == image && shadow.group == group) {
            return with_before(shadow);
        }
    }

    const std::optional<Matrix> to_mesh = inverse(world);

    if (!to_mesh) {
        return std::nullopt;
    }

    Shadow& shadow = m_now.emplace_back();

    shadow.image = image;
    shadow.group = group;
    shadow.cast = product(texture, *to_mesh);

    if (Shadow* const last = nearest(group, shadow.cast); last != nullptr) {
        last->taken = true;
        shadow.before = last->cast;
    }

    return with_before(shadow);
}

void ShadowMotion::begin_picture() {
    std::swap(m_now, m_before);
    begin_again();
}

void ShadowMotion::begin_again() {
    m_now.clear();

    for (Shadow& shadow : m_before) {
        shadow.taken = false;
    }
}

void ShadowMotion::forget() {
    m_now.clear();
    m_before.clear();
}

}  // namespace openrac::game::rac5
