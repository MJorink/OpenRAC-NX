// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Where Deadlocked is, as its keyboard and mouse sees it: the on-screen pad's context
// (game/rac4-ntsc/host/touch.c) as one of the keyboard and mouse's contexts (kbm.hpp). Pure, for
// the tests.

#pragma once

#include <cstdint>
#include <string_view>

#include "game/common/keyboard_mouse/kbm.hpp"
#include "game/common/keyboard_mouse/strafe_buttons.hpp"

namespace kbm4 {

// The touch context's name (null for none) as a context.
inline kbm::Context context_of(const char* touch) {
    return kbm::touch_context(
        touch,
        {"foot", "foot_strafe", "swim", "grind", "default", "vehicle", "hoverbike", "gunner"},
        {"front_end", "menu"}
    );
}

// Whether the player is in a vehicle.
inline bool in_vehicle(const char* touch) {
    const std::string_view c = touch != nullptr ? touch : "";

    return c == "vehicle" || c == "hoverbike" || c == "gunner";
}

// The pad's buttons for the actions `held` in a vehicle: Crouch is Square, which the
// flying one climbs with, and never fires (R1).
inline std::uint16_t vehicle_buttons(kbm::ActionSet held) {
    using kbm::Action;
    const bool crouch = kbm::holds(held, Action::Crouch);

    return static_cast<std::uint16_t>(
        kbm::play_buttons(held & ~kbm::bit(Action::Crouch), false)
        | kbm::press_if(crouch, kbm::kSquare)
    );
}

}  // namespace kbm4
