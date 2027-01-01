// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Where Size Matters is, as its keyboard and mouse sees it: the on-screen pad's context
// (rac5-ntsc/host/touch.c) as one of the keyboard and mouse's contexts (kbm.hpp). Pure, for the
// tests.

#pragma once

#include <cstdint>
#include <string_view>

#include "game/common/keyboard_mouse/kbm.hpp"
#include "game/common/keyboard_mouse/strafe_buttons.hpp"

namespace kbm5 {

// The touch context's name ("foot", "menu", ...; null for none) as a context: everything that
// moves the hero or the view is Play, the front end and the pause menu Menu, a vendor Vendor,
// anything else (a film, a load) Cutscene.
inline kbm::Context context_of(const char* touch) {
    return kbm::touch_context(
        touch,
        {"foot", "foot_strafe", "default", "giant_clank", "hoverboard"},
        {"front_end", "menu"}
    );
}

// The pad's buttons for the actions `held` in play at the place `touch`.
inline std::uint16_t play_buttons(const char* touch, kbm::ActionSet held) {
    return kbm::strafes(touch) ? kbm::foot_strafe_buttons(held) : kbm::play_buttons(held, true);
}

// The button that brings the camera behind Ratchet when it is tapped, not held: the one that he
// looks around with.
inline std::uint16_t camera_behind(const char* touch) {
    return kbm::strafes(touch) ? kbm::kL2 : kbm::kL1;
}

}  // namespace kbm5
