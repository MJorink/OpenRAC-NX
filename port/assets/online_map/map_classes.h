// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The types of object a map's level data has, and a type's data in it: its model and animations. A
// map with borrowed objects takes theirs from the maps they are from. As extractor/level.py reads
// them: a type's data ends where the next piece of the level data starts.

#pragma once

#include <vector>

#include "assets/bytes.h"
#include "common/result.h"

namespace openrac::assets::online_map {

// A level's core: its header with the tables, and what the tables point at, both unpacked.
struct LevelCore {
    ByteView index;
    ByteView data;
};

// Returns the numbers of the types the level at `index` has, in its order.
[[nodiscard]] Result<std::vector<int>> read_classes(ByteView index);

// Returns the data of type `class_id` in `core`; empty when the type has none (it draws nothing).
// An error when the level lacks the type.
[[nodiscard]] Result<std::vector<u8>> read_class(const LevelCore& core, int class_id);

}  // namespace openrac::assets::online_map
