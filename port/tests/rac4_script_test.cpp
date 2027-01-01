// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Deadlocked's script binding (game/rac4/script_binding.c) through the real loader, with no disc:
// hook points written as hostgen's hooks.c writes them, the SDK's example for the game
// (sdk/examples/mission-rules) with settings a player might pick, and a script of the test's own
// that reads and writes the game's fields and is refused a hook point the game has not.

#include <array>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

#include "check.h"
#include "mod_scripts.h"
#include "mods.h"
#include "openrac/game_host.h"
#include "openrac/guest.h"
#include "openrac/memory.h"
#include "openrac/script_binding.h"

// No play host: these scripts ask for none.
extern "C" {
const openrac_game_play* openrac_game_play_host = nullptr;
}

namespace fs = std::filesystem;
using namespace openrac;

namespace {

// The slots a hook of a mod's is put in: the mission's bolts and points, a weapon's XP and ammo.
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables): slots the loader writes
std::array<void*, 4> g_slots{};

// The game's own: 100 bolts a level and 7 a mission; as many points.
int reward_game(int level, int mission) {
    return level * 100 + mission * 7;
}

// The XP last added and the ammo last taken.
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables): what the fakes were told
int g_xp = 0, g_ammo = -1;

int add_xp_game(unsigned inventory, int item, int amount) {
    g_xp = amount;
    return inventory == 0x001D3F90u && item == 4;
}

void take_ammo_game(unsigned /*inventory*/, int /*item*/, int amount) {
    g_ammo = amount;
}

const mods::HookPoint kHooks[] = {
    {"Mission_BoltReward",
     "func_0046B3B8",
     "i32(i32,i32)",
     &g_slots[0],
     reinterpret_cast<void*>(reward_game)},
    {"Mission_PointsReward",
     "func_0046B330",
     "i32(i32,i32)",
     &g_slots[1],
     reinterpret_cast<void*>(reward_game)},
    {"Weapon_AddExperience",
     "func_005481A8",
     "i32(u32,i32,i32)",
     &g_slots[2],
     reinterpret_cast<void*>(add_xp_game)},
    {"Weapon_TakeAmmo",
     "func_00547FF8",
     "void(u32,i32,i32)",
     &g_slots[3],
     reinterpret_cast<void*>(take_ammo_game)},
};

void write(const fs::path& path, const std::string& text) {
    fs::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary) << text;
}

std::string read(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

// The host rac4-ntsc's program gives the loader.
mods::Host host(const fs::path& plugins) {
    mods::Host h;

    h.game = "rac4";
    h.version = "ntsc";
    h.openrac_version = "0.0.0";
    h.hooks = kHooks;
    h.hook_count = static_cast<int>(std::size(kHooks));
    h.list = plugins / "plugins.json";
    h.now = "2026-12-25T00:00:00+00:00";
    h.scripts = openrac_game_script_binding();

    return h;
}

int points(int level, int mission) {
    return reinterpret_cast<int (*)(int, int)>(g_slots[1])(level, mission);
}

// The example as the SDK ships it: rewards three times, weapon XP twice, and no ammo spent.
void the_example(const fs::path& plugins) {
    fs::create_directories(plugins);
    fs::copy(OPENRAC_MISSION_RULES, plugins / "mission-rules", fs::copy_options::recursive);
    write(plugins / "plugins.json", R"({"format": 1, "mods": [{"id": "mission-rules",
        "enabled": true, "settings": {"reward": 3, "endless_ammo": true}}]})");
    CHECK(mods::load(host(plugins)) == "mission-rules 1.0.0");
    CHECK(g_slots[0] != nullptr && g_slots[1] != nullptr);
    CHECK(points(1, 10) == 510);
    CHECK(reinterpret_cast<int (*)(unsigned, int, int)>(g_slots[2])(0x001D3F90u, 4, 25) == 1);
    CHECK(g_xp == 50);
    reinterpret_cast<void (*)(unsigned, int, int)>(g_slots[3])(0x001D3F90u, 4, 1);
    CHECK(g_ammo == 0);
    mods::reset();
    // With endless ammo off the game's own shot is not even hooked.
    write(plugins / "plugins.json", R"({"format": 1, "mods": [{"id": "mission-rules",
        "enabled": true, "settings": {}}]})");
    CHECK(mods::load(host(plugins)) == "mission-rules 1.0.0");
    CHECK(points(1, 10) == 340 && g_slots[3] == nullptr);
    mods::reset();
}

// The fields, at the game's addresses, and a hook point no table has.
void the_fields(const fs::path& plugins) {
    const std::int32_t bolts = 1200, level = 5;
    const std::int16_t spent = 9;
    const std::uint8_t multiplier = 4;

    std::memcpy(G(0x00171B40u), &bolts, 4);
    std::memcpy(G(0x0021DE10u), &level, 4);
    std::memcpy(G(0x00171B5Cu), &spent, 2);
    std::memcpy(G(0x00171B5Eu), &multiplier, 1);
    write(plugins / "fields" / "openrac-mod.json", R"({"format": 2, "id": "fields",
        "name": "Fields", "version": "1.0.0", "type": "script", "api": "1.1",
        "scripts": ["main.luau"], "games": {"rac4": ["ntsc"]}, "hooks": []})");
    write(plugins / "fields" / "main.luau", R"(
local f = openrac.fields
assert(f.progress.bolts == 1200 and f.game.level == 5, "read")
assert(f.progress.skin_points_spent == 9 and f.progress.bolt_multiplier == 4, "side by side")
f.progress.bolts += 34
f.progress.skin_points_spent = 0
assert(not pcall(function() f.game.level = 2 end), "the level is the game's")
assert(not pcall(openrac.hook, "rac4.mission.none", function() end), "no such hook point")
)");
    write(
        plugins / "plugins.json", R"({"format": 1, "mods": [{"id": "fields", "enabled": true}]})"
    );
    CHECK(mods::load(host(plugins)) == "fields 1.0.0");

    std::int32_t after = 0;
    std::uint8_t beside = 0;

    std::memcpy(&after, G(0x00171B40u), 4);
    std::memcpy(&beside, G(0x00171B5Eu), 1);
    CHECK(after == 1234);
    CHECK(beside == 4);  // the byte after the short is the multiplier's
    CHECK(read(plugins / "status.json").find("\"loaded\"") != std::string::npos);
    mods::reset();
}

}  // namespace

int main() {
    runtime::Memory::create();
    mods::scripts::set_budget_ms(1000.0);
    const fs::path dir =
        fs::temp_directory_path() / ("openrac_rac4_script_test_" + std::to_string(std::rand()));

    fs::remove_all(dir);
    the_example(dir / "example");
    the_fields(dir / "fields");
    std::error_code e;

    fs::remove_all(dir, e);

    return test::result();
}
