// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Deadlocked's profile (game/rac4-ntsc/profile.cpp): the camera, view and fog, and the moby records
// with their looks, bangles, palettes and mission models, at the places its own MobyProc reads.
#include <array>
#include <cstdint>
#include <cstring>
#include <vector>

#include "game/common/profile.h"
#include "game/rac4-ntsc/host/loading_scene.h"
#include "game/rac4-ntsc/host/render.h"
#include "openrac/guest.h"
#include "polaris/features/scene/level.h"
#include "tests/check.h"

namespace {
// The loading pack returned to the profile by the test thread.
int g_loading_scene = 1;
// The look each seat of a campaign online chose, -1 outside one.
std::array<int, 4> g_chosen_looks{-1, -1, -1, -1};
}  // namespace

// The main program is loaded, whose addresses are its own.
extern "C" {
gaddr openrac_relocate_low = 0, openrac_relocate_high = 0;

// Returns `address` as it is: nothing is relocated here.
gaddr openrac_relocate_data(gaddr address) {
    return address;
}

// Returns level 0's `address` in the program loaded, 0x100 further here.
gaddr openrac_relocate_level_data(int /*from*/, gaddr address) {
    return address + 0x100;
}

int rac4_loading_scene(void) {
    return g_loading_scene;
}

int rac4_coop_skin(int seat) {
    return g_chosen_looks[static_cast<std::size_t>(seat)];
}

// No vehicle comes in.
int rac4_arrival_fade(const std::uint8_t* /*record*/) {
    return 0x80;
}
}

namespace {
using namespace openrac;

using Ram = std::vector<std::uint8_t>;

// Writes `value` into `ram` at `address`.
template <typename T>
void put(Ram& ram, std::uint32_t address, T value) {
    std::memcpy(ram.data() + address, &value, sizeof(value));
}

constexpr std::uint32_t kTable = 0x00800000;
constexpr std::uint32_t kRows = 0x00229BE0;
constexpr std::uint32_t kContext = 0x00237240;

// Memory with a camera at (100, 200, 300) and a table of four mobys, two of them spawned.
Ram memory() {
    Ram ram(32u << 20);

    put(ram, kRows - 0x20, std::array{100.0f, 200.0f, 300.0f});
    put(ram, kRows, 1.0f);
    put(ram, kRows + 0x14, 1.0f);
    put(ram, kRows + 0x28, 1.0f);
    put(ram, kRows - 0x160 + 0x08, 1.0f);
    put(ram, kContext + 0xA0, 102.4f);
    put(ram, kContext + 0xB0, std::array{0.62f, 0.48f});
    put(ram, kContext + 0xC0, 13.0f);
    put(ram, kContext + 0xD4, 14.0f);
    put(ram, kContext + 0x228, std::array{1000.0f, 5000.0f});
    put(ram, kContext + 0x238, std::array{250.0f, 40.0f});
    put(ram, kContext + 0x250, std::array{0x33, 0x66, 0x99});
    put(ram, 0x00221434, 960);
    put(ram, 0x002213F4, kTable);
    put(ram, 0x0022140C, kTable + 0x200);
    put(ram, 0x00221410, kTable + 0x400);
    put(ram, 0x001711A8, -1);

    // Empty records until a test fills them.
    for (std::uint32_t m = kTable; m < kTable + 0x400; m += 0x100) {
        ram[m + 0x20] = 0xFF;
    }

    return ram;
}

// A moby of class `number` at (`x`, 5, 6), twice its class's size.
void put_moby(Ram& ram, std::uint32_t m, std::int16_t number, float x) {
    put(ram, m, std::array{x * 1024.0f, 0.0f, 0.0f, 2048.0f});
    put(ram, m + 0x10, std::array{x, 5.0f, 6.0f});
    ram[m + 0x20] = 1;
    put(ram, m + 0x2E, std::uint16_t{0x1234});
    put(ram, m + 0x70, 2.0f);
    put(ram, m + 0xBC, number);
    put(ram, m + 0xC0, 1.0f);
    put(ram, m + 0xD4, 1.0f);
    put(ram, m + 0xE8, 1.0f);
}

const host::GameProfile& profile() {
    return host::game_profile("rac4-ntsc");
}

// The camera, the view and the fog come from the main program's blocks.
void reads_the_camera_and_view() {
    const host::GameState s = profile().read_state(memory(), 1);

    CHECK(s.camera_position == (renderer::Vec3{100.0f, 200.0f, 300.0f}));
    CHECK(s.forward == (renderer::Vec3{1.0f, 0.0f, 0.0f}));
    CHECK(s.left == (renderer::Vec3{0.0f, 1.0f, 0.0f}));
    CHECK(s.up == (renderer::Vec3{0.0f, 0.0f, 1.0f}));
    CHECK(s.tan_half_fov_x == 0.62f && s.tan_half_fov_y == 0.48f);
    CHECK(s.focal_x == 416.0f && s.focal_y == 448.0f);
    CHECK(s.fog_near == 1000.0f && s.fog_far == 5000.0f);
    CHECK(s.fog_near_f == 250.0f && s.fog_far_f == 40.0f);
    CHECK(s.fog_colour[0] == 0x33 / 255.0f && s.fog_colour[2] == 0x99 / 255.0f);
    CHECK(s.moby_view && s.moby_view->draw_cap == 960);
    CHECK(s.moby_view && s.moby_view->depth_axis == (std::array<float, 3>{1.0f, 0.0f, 0.0f}));
    CHECK(s.mobys.empty());
}

// Live records are read at this game's own places; a deleted one and one with no scale are not.
void reads_the_mobys() {
    Ram ram = memory();

    put_moby(ram, kTable, 500, 10.0f);
    put_moby(ram, kTable + 0x100, 7, 20.0f);
    ram[kTable + 0x120] = 0xFD;
    put_moby(ram, kTable + 0x200, 4321, 30.0f);
    put(ram, kTable + 0x236, std::uint16_t{0x8000u | 3u << 11});
    put_moby(ram, kTable + 0x300, 99, 40.0f);
    put(ram, kTable + 0x370, 0.0f);
    const auto mobys = profile().read_state(ram, 1).mobys;

    CHECK(mobys.size() == 2);

    // The checks below need both.
    if (mobys.size() != 2) {
        return;
    }

    const host::LiveMoby& m = mobys[1];

    CHECK(mobys[0].class_id == 500 && mobys[0].palette == 0);
    CHECK(m.address == kTable + 0x200 && m.class_id == 4321 && m.model_class == -1);
    CHECK(m.occlusion == 0x1234 && m.palette == 3);
    CHECK(m.world_sphere == (std::array<float, 4>{30.0f, 0.0f, 0.0f, 2.0f}));
    CHECK(m.matrix[0] == 2.0f && m.matrix[5] == 2.0f && m.matrix[10] == 2.0f);
    CHECK(m.matrix[12] == 30.0f && m.matrix[13] == 5.0f && m.matrix[14] == 6.0f);
}

// Each player here is drawn as the skin loaded for him.
void draws_each_player_in_his_skin() {
    Ram ram = memory();

    put_moby(ram, kTable, 9207, 10.0f);
    put_moby(ram, kTable + 0x200, 9207, 20.0f);
    put(ram, kTable + 0x224, 0x00900000u);
    put(ram, 0x001DFC60, 0);
    put(ram, 0x001DFC80, 5);
    put(ram, 0x001DFC84, 0x00900000u);
    auto mobys = profile().read_state(ram, 1).mobys;

    CHECK(mobys.size() == 2 && mobys[0].model_class == -1 && mobys[1].model_class == 6005);
    put(ram, 0x001DFC60, 16);
    mobys = profile().read_state(ram, 1).mobys;
    CHECK(mobys.size() == 2 && mobys[0].model_class == 6016 && mobys[1].model_class == 6005);
}

// The third and fourth hero of the campaign wear the second armour, green and yellow, or the third while
// it is worn; not in a match. A look chosen online comes first.
void gives_the_added_heroes_suits() {
    Ram ram = memory();

    put(ram, 0x0022140C, kTable + 0x800);
    put(ram, 0x00221410, kTable + 0x800);

    for (std::uint32_t i = 0; i < 4; ++i) {
        const std::uint32_t hero = 0x00A00000u + 0x4000 * i, moby = kTable + 0x200 * i;

        put_moby(ram, moby, 9207, 10.0f * static_cast<float>(i + 1));
        put(ram, moby + 0x36, static_cast<std::int16_t>(i == 0 ? 0x8810 : 0x8010));
        put(ram, 0x003367B8 + 4 * i, hero);
        put(ram, hero + 0x2EF0, moby);
    }

    const auto suits = [&](int slot, int model_class, int palette) {
        const auto mobys = profile().read_state(ram, 1).mobys;
        const auto at = static_cast<std::size_t>(slot);

        return mobys.size() == 4 && mobys[at].model_class == model_class
               && mobys[at].palette == palette;
    };

    CHECK(suits(0, -1, 1) && suits(1, -1, 0) && suits(2, 6001, 1) && suits(3, 6001, 0));
    put(ram, 0x001DFC80, 1);
    CHECK(suits(2, 6002, 1) && suits(3, 6002, 0));
    put(ram, 0x001DFC60, 16);
    CHECK(suits(2, 6016, 0));
    put(ram, 0x001DFC60, 0);
    g_chosen_looks = {0, 0, 7, 0};
    CHECK(suits(2, 6007, 0) && suits(3, 6002, 0));
    g_chosen_looks = {-1, -1, -1, -1};
    put(ram, 0x0021EDD4, 1);
    CHECK(suits(2, -1, 0));
}

// The class whose data a moby is drawn with, its bangles, and a mission's own models before the
// level's.
void names_the_models_drawn() {
    Ram ram = memory();
    std::vector<host::LiveMoby> parts;

    put_moby(ram, kTable, 42, 10.0f);
    ram[kTable + 0x22] = 9;
    put(ram, kTable + 0x24, 0x00901000u);
    put(ram, 0x00242C00 + 4 * 9, 0x00901000u);
    put(ram, 0x00243470 + 2 * 9, std::int16_t{77});
    put(ram, kTable + 0x74, std::int16_t{0x5});
    profile().add_moby(ram, kTable, parts);
    CHECK(parts.size() == 3);
    CHECK(parts[0].model_class == 77 && !parts[0].model_only);
    CHECK(parts[1].model_class == 100'000 + 77 * 16 && parts[1].model_only);
    CHECK(parts[2].model_class == 100'000 + 77 * 16 + 2 && parts[2].fallback_class == -1);

    // Mission 8, and its bangles alone.
    parts.clear();
    put(ram, 0x001711A8, 8);
    put(ram, 0x00243470 + 2 * 9, std::int16_t{42});
    put(ram, kTable + 0x74, std::int16_t(-0x8000));
    profile().add_moby(ram, kTable, parts);
    CHECK(parts.size() == 1 && parts[0].model_class == 9'000'000 + 100'000 + 42 * 16);
    CHECK(parts.size() == 1 && parts[0].fallback_class == 100'000 + 42 * 16);
    parts.clear();
    put(ram, kTable + 0x74, std::int16_t{0});
    profile().add_moby(ram, kTable, parts);
    CHECK(parts.size() == 1 && parts[0].model_class == 9'000'042 && parts[0].fallback_class == 42);
}

// The three packs a trip shows are the exported levels 95 to 97; any other number stays in them.
void shows_the_loading_screens_world() {
    CHECK(profile().loading_world() == 95);
    g_loading_scene = 3;
    CHECK(profile().loading_world() == 97);
    g_loading_scene = -1;
    CHECK(profile().loading_world() == 95);
}

// The mode bit of the holograms (MobyProc, 0x004719D0), and the fields its glow and shine come from.
void knows_the_mode_of_the_holograms() {
    CHECK(profile().moby_whole_mode() == 0x2000);
    CHECK(profile().moby_glow_word() == 0x60 && profile().moby_shine() == 0x66);
}

// The paint job loaded, one of twelve, picks the player's pictures.
void binds_the_paint_job() {
    Ram ram = memory();

    put(ram, 0x001DFCA0, 11);
    CHECK((profile().texture_variants(ram) == scene::TextureVariants{-1, -1, 11}));
    put(ram, 0x001DFCA0, 12);
    CHECK((profile().texture_variants(ram) == scene::TextureVariants{-1, -1, -1}));
}

// The skin in EDIT PROFILE stands in a window right of and below the screen's centre; any other moby,
// and every moby while the menu shows no model, has no window.
void places_a_menus_model() {
    constexpr std::uint32_t kModels = 0x00266A88;
    Ram ram = memory();

    put(ram, 0x001D3F40, std::array{512, 416});
    put(ram, kModels + 4, kTable + 0x100);
    put(ram, kModels + 0x24, std::array{0x7C0, 0x160, 0x120, 0x1FF, 0x34, 0x19F});
    CHECK(!profile().model_window(ram, kTable + 0x100));
    put(ram, kModels + 0x20, 1);
    CHECK(!profile().model_window(ram, kTable));
    CHECK(!profile().model_window(ram, 0));
    const auto window = profile().model_window(ram, kTable + 0x100);

    CHECK(window && window->centre == (std::array{124.0f / 256.0f, 22.0f / 208.0f}));
    CHECK(window && window->cut == (std::array{288.0f / 512.0f, 52.0f / 416.0f, 1.0f, 1.0f}));
    put(ram, 0x001D3F40, 0);
    CHECK(!profile().model_window(ram, kTable + 0x100));
}

// The weapon upgrade's frame: its corner pieces get joints of their own and go to a wider picture's
// sides; a model of another shape stays as it is.
void widens_the_upgrades_frame() {
    CHECK(profile().prepares_every_renderer());
    scene::LevelData level;

    for (const float x : {-24.0f, 0.0f, 15.6f}) {
        scene::Vertex vertex{};

        vertex.position[0] = x;
        level.vertices.push_back(vertex);
    }

    scene::Primitive part;

    level.indices = {0, 1, 2};
    part.index_count = 3;
    level.models.emplace_back().primitives.push_back(part);
    level.moby_classes[0x2715] = {0u, false};
    profile().level_geometry_preparer()(level);
    CHECK(level.vertices[0].joints[0] == 1 && level.vertices[0].weights[0] == 1.0f);
    CHECK(level.vertices[1].joints[0] == 0 && level.vertices[2].joints[0] == 2);
    CHECK(profile().parts_in_wide_picture(0x2715, 1.0f).empty());
    CHECK(profile().parts_in_wide_picture(1, 2.0f).empty());
    const auto parts = profile().parts_in_wide_picture(0x2715, 2.0f);

    CHECK(parts.size() == 3 && parts[0][12] == 0.0f && parts[1][12] == -parts[2][12]);
    CHECK(parts.size() == 3 && parts[2][12] > 21.0f && parts[2][0] == 1.0f);

    level.vertices[0] = level.vertices[1] = level.vertices[2] = {};
    level.vertices[2].position[0] = 5.0f;
    profile().level_geometry_preparer()(level);
    CHECK(level.vertices[1].weights[0] == 0.0f);
}
}  // namespace

// Runs the checks; the exit status is how many failed.
int main() {
    CHECK(profile().interpolates_split_screen());
    CHECK(profile().sound().library == openrac::taunter::LibraryVersion::Third);
    reads_the_camera_and_view();
    reads_the_mobys();
    draws_each_player_in_his_skin();
    gives_the_added_heroes_suits();
    names_the_models_drawn();
    shows_the_loading_screens_world();
    knows_the_mode_of_the_holograms();
    binds_the_paint_job();
    places_a_menus_model();
    widens_the_upgrades_frame();

    return openrac::test::result();
}
