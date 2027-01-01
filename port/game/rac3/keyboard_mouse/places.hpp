// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Where Up Your Arsenal is, as its keyboard and mouse sees it: the on-screen pad's context
// (game/rac3-pal/host/touch.c) as one of the keyboard and mouse's contexts (kbm.hpp), and where
// the weapon keys count. Pure, for the tests.

#pragma once

#include <cstdint>
#include <string_view>

#include "game/common/keyboard_mouse/kbm.hpp"
#include "game/common/keyboard_mouse/strafe_buttons.hpp"

namespace kbm3 {

// On foot, and strafing there: as every game with "foot_strafe" (strafe_buttons.hpp).
using kbm::foot_strafe_buttons;
using kbm::on_foot;
using kbm::strafes;

// The touch context's name ("foot", "menu", ...; null for none) as a context: everything that
// moves the hero, a vehicle or the view is Play (the Hacker's puzzle too: the left stick turns it
// and Cross shoots), the title and the pause menu Menu, a vendor Vendor, a dialog Dialog, anything
// else (a scene, a movie, a load) Cutscene.
inline kbm::Context context_of(const char* touch) {
    return kbm::touch_context(
        touch,
        {"foot",
         "foot_strafe",
         "swim",
         "grind",
         "default",
         "clank",
         "giant_clank",
         "disguise",
         "vidcomic",
         "turboslider",
         "hovership",
         "gunner",
         "turret",
         "look_around",
         "hacker"},
        {"front_end", "menu", "map"}
    );
}

// Whether the player is in a vehicle or at a turret, whose gun the right stick turns.
inline bool in_vehicle(const char* touch) {
    const std::string_view c = touch != nullptr ? touch : "";

    return c == "hovership" || c == "gunner" || c == "turret" || c == "turboslider";
}

// Vehicles and the turret have jobs of their own for the buttons. The pad's buttons for the actions
// `held` there (`touch`): the Turboslider drives by the movement keys (Cross and Square) and slides
// with Jump (L1), the Hovership goes down with Crouch (Square), and Crouch never fires (R1).
inline std::uint16_t vehicle_buttons(const char* touch, kbm::ActionSet held) {
    using kbm::Action;
    const std::string_view c = touch != nullptr ? touch : "";
    const bool crouch = kbm::holds(held, Action::Crouch);
    const bool jump = kbm::holds(held, Action::Jump);

    held &= ~kbm::bit(Action::Crouch);

    // Every pedal has its key, and Space is the slide.
    if (c == "turboslider") {
        return static_cast<std::uint16_t>(
            kbm::play_buttons(held & ~kbm::bit(Action::Jump), false)
            | kbm::press_if(kbm::holds(held, Action::MoveForward), kbm::kCross)
            | kbm::press_if(kbm::holds(held, Action::MoveBack), kbm::kSquare)
            | kbm::press_if(jump, kbm::kL1)
        );
    }

    return static_cast<std::uint16_t>(
        kbm::play_buttons(held, false) | kbm::press_if(crouch && c == "hovership", kbm::kSquare)
    );
}

// The button that Fire presses in `touch` (with its hint `hint`), where the Circle of a gun does
// nothing: Clank and Qwark without a gun strike (Square), and the Hacker's puzzle shoots by Cross.
// 0 where Fire stays Circle.
inline std::uint16_t fire_button(const char* touch, const char* hint) {
    const std::string_view c = touch != nullptr ? touch : "";
    const bool gun = hint != nullptr && std::string_view(hint) == "blaster";

    // No gun to fire.
    if (c == "clank" || (c == "vidcomic" && !gun)) {
        return kbm::kSquare;
    }

    return c == "hacker" ? kbm::kCross : std::uint16_t{0};
}

}  // namespace kbm3
