// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The colours the game writes to its ties while it runs, which Going Commando (Aranos' lamps) and Up
// Your Arsenal (Siege's node posts) keep the same way.

#pragma once

#include <cstdint>
#include <span>

#include "polaris/features/scene/game_scenery.h"

namespace openrac::host {

// Returns the colours in the tie `records` (0x20 bytes each), in record order, and the vertices each
// class takes them on, or empty for none. `classes` is the table of class pointers the records' slots
// index, in `ram`.
scene::TieColours read_tie_colours(
    std::span<const std::uint8_t> ram, std::span<const std::uint8_t> records, std::uint32_t classes
);

}  // namespace openrac::host
