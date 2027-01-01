// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "polaris/features/scene/level.h"
#include "assets/disc/disc.h"
#include "assets/disc/gc_disc.h"
#include "polaris/features/scene/switch_games.h"
#include "assets/geometry/lighting.h"
#include <functional>
namespace openrac::scene {
using SetupProgress = std::function<bool(const std::string&, unsigned, unsigned)>;
LevelData import_disc_level(const assets::disc::Disc& disc, int id,
    const assets::rac1::NormalTable& normals, const SetupProgress& progress = {});
LevelData import_rac2_level(const assets::disc::GcDisc& disc, int id,
    const assets::rac1::NormalTable& normals, const SetupProgress& progress = {});
// The ISO stays where it is (data/iso_data/<game>/disc-path.txt names it), never duplicated.
// Completed level caches are reused after cancellation; saves and settings are untouched.
void prepare_switch_disc(const SwitchGame& game, const std::filesystem::path& image,
    const std::filesystem::path& data, const SetupProgress& progress = {});
// Whether an ISO's boot files are the game's disc, without reading the rest of it.
bool is_switch_disc(const SwitchGame& game, const std::filesystem::path& image);
}
