// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Whether Size Matters' camera cut to another shot from one picture to the next. The frames drawn
// between two pictures move the camera from the one to the other, which must not happen across a cut.
// The window's own limits (game/common/frontend/geometry.h) are for games whose world is larger and
// whose pictures come twice as often.

#pragma once

#include <array>

namespace openrac::game::rac5 {

// A camera's place and the way it looks (a unit axis), in the world.
struct Eye {
    std::array<float, 3> place{};
    std::array<float, 3> forward{};
};

// Returns the eye of a camera with the view matrix `view`, by columns.
Eye eye_of(const float (&view)[4][4]);

// Watches the camera, picture by picture.
class ShotWatch {
public:
    // Takes the camera of the next picture. Returns whether it cut to another shot. The first camera
    // did.
    bool cut_to(const Eye& eye);

    // Forgets the camera: the picture shows none.
    void forget() { m_known = false; }

private:
    bool m_known = false;           // There was a camera in the last picture.
    Eye m_last{};                   // That one.
    std::array<float, 3> m_pace{};  // Its move into that picture.
};

}  // namespace openrac::game::rac5
