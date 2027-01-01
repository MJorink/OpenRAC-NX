// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Where each shadow that Size Matters projects on its ground was in the picture before, so that the
// window can move it in the frames between the two (openrac_frame_strip_desc::previous_st). The
// ground is drawn again under a shadow, and only the shadow's place on it changes.

#pragma once

#include <cstdint>
#include <optional>
#include <vector>

#include "assets/geometry/rac5_shading.h"

namespace openrac::game::rac5 {

// The shadows of a picture, and of the picture's before it. Not copied; the game draws from one
// thread, which alone uses it.
class ShadowMotion {
public:
    using Matrix = assets::rac5::Matrix;

    // How far what casts a shadow may move from one picture to the next, in the game's units. The
    // hero runs about a quarter of a unit in that time (assumed).
    static constexpr float kFarthestStep = 4.0f;

    // What takes a place in the world to one on a shadow's image: S, T and Q, by columns.
    struct Cast {
        Matrix now{};
        Matrix before{};  // In the last picture.
    };

    // Returns how the shadow `image` is cast, or nothing when it was not there in the last picture.
    // Every shadow of a picture has an image of its own; `group` is the same in all pictures, and
    // names the kind of shadow and the view. `texture` takes the mesh that it falls on now, which
    // `world` puts into the world, to the image.
    std::optional<Cast> follow(
        std::uint32_t image, std::uint64_t group, const Matrix& texture, const Matrix& world
    );

    // Starts the next picture: what was kept is the last one's from here on.
    void begin_picture();

    // Starts the picture that is being drawn over: the game left it unfinished.
    void begin_again();

    // Forgets both pictures: what comes next has nothing to move from.
    void forget();

private:
    // One shadow of a picture.
    struct Shadow {
        std::uint32_t image = 0;
        std::uint64_t group = 0;
        Matrix cast{};                 // From the world to its image.
        std::optional<Matrix> before;  // The same in the last picture.
        bool taken = false;            // A shadow of the new picture has moved from it already.
    };

    // Returns the last picture's shadow of `group` that `cast` is the nearest to, or null.
    Shadow* nearest(std::uint64_t group, const Matrix& cast);

    std::vector<Shadow> m_now;     // The picture being drawn.
    std::vector<Shadow> m_before;  // The last one.
};

}  // namespace openrac::game::rac5
