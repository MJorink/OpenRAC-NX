// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// What a custom online map borrows from the disc's other online maps. The map file only names the
// types of object and their maps; everything else is read here, from the player's own disc.

#pragma once

#include <vector>

#include "assets/online_map/map_file.h"
#include "assets/online_map/map_gameplay.h"
#include "common/result.h"

namespace openrac::game::rac3 {

// A borrowed type's data, as the game registers it.
struct BorrowedClass {
    int id = 0;
    int map = 0;                   // The map it is from.
    std::vector<assets::u8> data;  // Its model and animations; empty when it has none.
};

// Everything a map borrows, each list in the map's order of types.
struct BorrowedData {
    std::vector<assets::online_map::Donor> donors;
    std::vector<BorrowedClass> classes;
};

// Reads the types of `borrowed`, for a map on the disc's map `base`. An error when the disc cannot
// be read, when `base` has one of the types itself, or when the game has no room for them.
[[nodiscard]] Result<BorrowedData> read_borrowed(
    const assets::online_map::Borrowed& borrowed, int base
);

}  // namespace openrac::game::rac3
