// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "polaris/features/scene/level.h"
namespace openrac::scene {
// Private, versioned renderer cache, generated from the player's disc on device.
// 3: materials field by field (name, optionals); 4: launcher v1.3.0 (Polaris): the materials' added
// blend, every swapped texture, the vertices' and primitives' new layout.
inline constexpr unsigned kDiscCacheVersion = 4;
bool read_disc_cache(const std::filesystem::path& file, LevelData& level, std::string& error);
void write_disc_cache(const std::filesystem::path& file, const LevelData& level);
}
