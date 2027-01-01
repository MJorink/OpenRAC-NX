// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The buttons of Up Your Arsenal, Deadlocked and Size Matters on foot: their camera settings other
// than third person move the shoulder buttons' jobs. The games' on-screen pads name the place
// "foot_strafe" (rac3-pal/host/touch.c, rac4-ntsc/host/touch.c, rac5-ntsc/host/touch.c). Pure, for
// the tests.

#pragma once

#include <cstdint>
#include <string_view>

#include "game/common/keyboard_mouse/kbm.hpp"

namespace kbm {

// Whether Ratchet is on foot (third person, lock-strafe or first person): where the weapon keys
// take an item.
inline bool on_foot(const char* touch) {
    const std::string_view c = touch != nullptr ? touch : "";

    return c == "foot" || c == "foot_strafe";
}

// Whether Ratchet strafes: on foot in lock-strafe or first person.
inline bool strafes(const char* touch) {
    return touch != nullptr && std::string_view(touch) == "foot_strafe";
}

// Lock-strafe and first person ("foot_strafe") move the shoulder buttons' jobs: L1 jumps and R1
// fires there, L2 looks and R2 crouches, and the hero always strafes. The pad's buttons for the
// actions `held`, so that each key keeps its job.
inline std::uint16_t foot_strafe_buttons(ActionSet held) {
    const ActionSet moved =
        bit(Action::Crouch) | bit(Action::FirstPerson) | bit(Action::Aim) | bit(Action::Strafe);
    const std::uint16_t rest = play_buttons(held & ~moved, false);

    return static_cast<std::uint16_t>(
        rest | press_if(holds(held, Action::Crouch), kR2)
        | press_if(holds(held, Action::FirstPerson) || holds(held, Action::Aim), kL2)
    );
}

}  // namespace kbm
