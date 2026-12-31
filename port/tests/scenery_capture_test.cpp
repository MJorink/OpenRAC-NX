// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Synthetic scenery records prove camera-independent caster residency, persistent hiding,
// distance limits and owned matrix capture. No retail data or renderer is needed.

#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <span>
#include <vector>

#include "game/common/frontend/scenery_capture.h"
#include "openrac/guest.h"
#include "polaris/features/scene/level_lods.h"
#include "tests/check.h"

// Synthetic pointer globals use identity relocation and never access a guest runtime.
extern "C" gaddr openrac_relocate_data(gaddr address) {
    return address;
}

// A level's program (kLevel) keeps each global 0x20 past where the words name it; any other's
// where they name it.
constexpr int kLevel = 7;
constexpr std::uint32_t kLevelShift = 0x20;

// Returns `address` moved by kLevelShift when it is named by the level's program `from`.
extern "C" gaddr openrac_relocate_level_data(int from, gaddr address) {
    return from == kLevel ? address + kLevelShift : address;
}

namespace {

// Synthetic globals and aligned tables, deliberately unrelated to any game's addresses.
constexpr std::array<std::uint32_t, 4> kWords{0x40, 0x44, 0x100, 0x200};
constexpr std::array<std::size_t, 2> kCounts{3, 3};
constexpr std::uint32_t kTieRecords = 0x800;
constexpr std::uint32_t kShrubRecords = 0x900;

// One owned memory image with visible, explicitly hidden and distant instances in both layers.
struct Fixture {
    std::vector<std::uint8_t> ram = std::vector<std::uint8_t>(4096);  // Synthetic guest memory.
    openrac::host::GameState state;  // Camera used by the far cull.

    // Writes a synthetic field without aliasing the byte buffer.
    template <typename T>
    void put(std::size_t offset, const T& value) {
        std::memcpy(ram.data() + offset, &value, sizeof(value));
    }

    // Populates the existing capture layout with arithmetic values and no game bytes.
    Fixture() {
        put(kWords[0], std::uint32_t{0x400});
        put(kWords[1], std::uint32_t{0x500});
        put(kWords[2], kTieRecords);
        put(kWords[3], kShrubRecords);
        put(kWords[2] + 0x48, std::uint32_t{96});  // Six 16-unit distance steps.
        put(kWords[3] + 0x10, 96.0f);
        state.moby_view.emplace(openrac::host::GameState::MobyView{});
        state.moby_view->depth_axis = {1, 0, 0};
        state.moby_view->near_plane = 1024;  // One world unit in the game's view units.
        constexpr std::array<float, 3> kDepths{-10, 20, 200};

        // A shared synthetic layout exercises both ties and shrubs with the same camera.
        for (std::size_t i = 0; i < kDepths.size(); ++i) {
            const std::array<float, 4> sphere{kDepths[i], 0, 0, 1};
            const std::size_t tie = kTieRecords + i * 0x20;
            const std::size_t shrub = kShrubRecords + i * 0x20;

            put(tie, sphere);
            put(shrub, sphere);
            ram[tie + 0x1C] = 6;  // Six 16-unit distance steps.
            put(shrub + 0x10, 96.0f);
        }

        ram[kTieRecords + 0x20 + 0x1E] = 4;    // Persistent tie hiding bit.
        ram[kShrubRecords + 0x20 + 0x16] = 1;  // Persistent shrub hiding bit.
    }

    // Captures owned records using a selectable draw-distance multiplier.
    [[nodiscard]] openrac::frontend::CapturedScenery capture(float scale = 1.0f) const {
        return openrac::frontend::capture_scenery(ram, kWords, state, scale, kCounts);
    }
};

// Turning or translating the camera never removes nearby offscreen shadow casters.
void test_camera_independent_residency() {
    Fixture fixture;
    const auto forward = fixture.capture();

    CHECK(forward.scenery.tie_hidden == std::vector<std::uint8_t>({0, 1, 1}));
    CHECK(forward.scenery.shrub_hidden == std::vector<std::uint8_t>({0, 1, 1}));
    auto& view = fixture.state.moby_view.emplace(openrac::host::GameState::MobyView{});

    view.depth_axis = {-1, 0, 0};
    view.near_plane = 100 * 1024;  // Must not affect caster residency.
    fixture.state.camera_position = {1, 0, 0};
    const auto backward = fixture.capture();

    CHECK(backward.scenery.tie_hidden == std::vector<std::uint8_t>({0, 1, 0}));
    CHECK(backward.scenery.shrub_hidden == std::vector<std::uint8_t>({0, 1, 0}));
}

// Scaled and unlimited distance keep explicit game hiding while changing only the far limit.
void test_draw_distance_and_persistent_hiding() {
    const Fixture fixture;
    const auto scaled = fixture.capture(4.0f);
    const auto unlimited = fixture.capture(0.0f);

    CHECK(scaled.tie_cap == 96);
    CHECK(scaled.shrub_cap == 96.0f);
    CHECK(scaled.scenery.tie_hidden == std::vector<std::uint8_t>({0, 1, 0}));
    CHECK(scaled.scenery.shrub_hidden == std::vector<std::uint8_t>({0, 1, 0}));
    CHECK(unlimited.scenery.tie_hidden == scaled.scenery.tie_hidden);
    CHECK(unlimited.scenery.shrub_hidden == scaled.scenery.shrub_hidden);
}

// A tie of a listed class keeps the game's own distance at every scale; the others follow it.
void test_listed_ties_keep_the_games_distance() {
    Fixture fixture;
    const openrac::host::DrawDistanceList listed{"5\tany\tname\treason\n"};
    constexpr std::array<int, 3> kFarListed{5, 4, 5};
    constexpr std::array<int, 3> kFarOther{5, 4, 4};

    // Returns the hidden ties at `scale` with the ties of `classes`.
    const auto hidden = [&](float scale, std::span<const int> classes) {
        return openrac::frontend::capture_scenery(
                   fixture.ram, kWords, fixture.state, scale, kCounts, -1, {}, {classes, &listed}
        )
            .scenery.tie_hidden;
    };

    // The far tie (200 of 96 units) is listed: hidden at 4 times and at no limit.
    CHECK(hidden(4.0f, kFarListed) == std::vector<std::uint8_t>({0, 1, 1}));
    CHECK(hidden(0.0f, kFarListed) == std::vector<std::uint8_t>({0, 1, 1}));
    CHECK(hidden(4.0f, kFarOther) == std::vector<std::uint8_t>({0, 1, 0}));
    // Ties past the class list follow the scale.
    CHECK(hidden(4.0f, {}) == std::vector<std::uint8_t>({0, 1, 0}));
}

// Affine rows are copied out of guest records and survive later guest-memory changes.
void test_matrix_ownership_and_invalid_tables() {
    Fixture fixture;
    constexpr std::array<float, 4> kRow{2, 3, 4, 99};  // Fourth lane is not part of the affine row.

    fixture.put(0x400, kRow);
    const auto captured = fixture.capture();

    fixture.put(0x400, std::array<float, 4>{});
    CHECK(captured.scenery.matrices[0][0][0] == 2);
    CHECK(captured.scenery.matrices[0][0][1] == 3);
    CHECK(captured.scenery.matrices[0][0][2] == 4);
    fixture.put(kWords[0], std::uint32_t{4090});  // Unaligned and outside the available extent.
    CHECK(fixture.capture().scenery.matrices[0].empty());
}

// Terrain keeps its occlusion words while far rejection converts the stored 1/1024-unit spheres.
void test_terrain_capture_and_distance_units() {
    Fixture fixture;
    constexpr std::uint32_t kTerrain = 0xB00;  // Synthetic aligned fragment table.

    fixture.put(kWords[2] - 0x44, kTerrain);
    fixture.put(kWords[2] - 0x40, std::uint32_t{2});
    fixture.put(kWords[2] - 0x14, 96.0f * 1024.0f);  // Same world-space cap as the other layers.
    fixture.put(kTerrain, std::array<float, 4>{-10 * 1024, 0, 0, 1024});
    fixture.put(kTerrain + 0x40, std::array<float, 4>{200 * 1024, 0, 0, 1024});
    fixture.ram[kTerrain + 0x3A] = 0x12;  // Occlusion bit byte.
    fixture.ram[kTerrain + 0x3B] = 0x34;  // Occlusion mask-byte index.
    fixture.ram[kTerrain + 0x40 + 0x3A] = 0x56;
    fixture.ram[kTerrain + 0x40 + 0x3B] = 0x78;
    const auto captured = fixture.capture();

    CHECK(captured.scenery.terrain_occlusion == std::vector<std::uint16_t>({0x3412, 0x7856}));
    CHECK(captured.scenery.terrain_far == std::vector<std::uint8_t>({0, 1}));
    const std::array<float, 4> second{200, 0, 0, 1};  // The stored sphere in world units.

    CHECK(captured.scenery.terrain_spheres[1] == second);
    CHECK(fixture.capture(0.0f).scenery.terrain_far == std::vector<std::uint8_t>({0, 0}));
}

// The ties' occlusion words and near faces are read only with the table of their classes.
void test_tie_classes() {
    Fixture fixture;
    constexpr std::uint32_t kTable = 0xC00;  // Synthetic class table, header and packets.
    constexpr std::uint32_t kHeader = 0xC40;
    constexpr std::uint32_t kPackets = 0xC80;

    const auto captured = [&] {
        return openrac::frontend::capture_scenery(
            fixture.ram, kWords, fixture.state, 1.0f, kCounts, -1, {.tie_classes = kTable}
        );
    };

    fixture.ram[kTieRecords + 0x10] = 0x12;  // Occlusion bit byte.
    fixture.ram[kTieRecords + 0x11] = 0x34;  // Occlusion mask-byte index.
    fixture.ram[kTieRecords + 0x1D] = 2;     // Its class's slot.
    fixture.put(kTable + 8, kHeader);
    fixture.put(kHeader, kPackets);
    fixture.ram[kHeader + 0xC] = 2;
    fixture.ram[kPackets + 5] = 9;
    fixture.ram[kPackets + 0x15] = 5;  // The smaller of its packets' distances counts.
    CHECK(captured().scenery.tie_occlusion == std::vector<std::uint16_t>({0x3412, 0, 0}));
    CHECK(captured().scenery.tie_near_faces == std::vector<std::uint8_t>({5, 0, 0}));
    CHECK(fixture.capture().scenery.tie_occlusion.empty());
    CHECK(fixture.capture().scenery.tie_near_faces.empty());
}

// The terrain's words stand where the layout says: Deadlocked's one word further from the ties'.
void test_terrain_place() {
    Fixture fixture;
    constexpr std::uint32_t kRecords = 0xA00;

    fixture.put(kWords[2] - 0x48, kRecords);
    fixture.put(kWords[2] - 0x44, std::uint32_t{1});
    fixture.ram[kRecords + 0x3A] = 0x12;
    fixture.ram[kRecords + 0x3B] = 0x34;
    const auto captured = openrac::frontend::capture_scenery(
        fixture.ram, kWords, fixture.state, 1.0f, kCounts, -1, {.terrain_before = 0x48}
    );

    CHECK(captured.scenery.terrain_occlusion == std::vector<std::uint16_t>({0x3412}));
}

// Terrain in a level's box is far beyond its reach at every draw distance, and only that terrain.
void test_near_terrain_hides_from_afar() {
    constexpr int kBoxLevel = 3;  // A made-up level's number.

    constexpr std::array<openrac::host::NearTerrain, 1> kNear{
        openrac::host::NearTerrain{kBoxLevel, {90, -10, -10}, {110, 10, 10}, 50}
    };
    openrac::scene::GameScenery scenery;

    scenery.terrain_spheres = {{100, 0, 0, 1}, {120, 0, 0, 1}};  // In the box, and past it.
    scenery.terrain_far = {0, 0};
    openrac::frontend::hide_near_terrain(scenery, kNear, kBoxLevel + 1, {0, 0, 0});
    CHECK(scenery.terrain_far == std::vector<std::uint8_t>({0, 0}));
    openrac::frontend::hide_near_terrain(scenery, kNear, kBoxLevel, {60, 0, 0});
    CHECK(scenery.terrain_far == std::vector<std::uint8_t>({0, 0}));
    openrac::frontend::hide_near_terrain(scenery, kNear, kBoxLevel, {0, 0, 0});
    CHECK(scenery.terrain_far == std::vector<std::uint8_t>({1, 0}));
}

// Words named in a level's program (Up Your Arsenal's) are read at the loaded level's copy, and
// the ties' cap at the offset the profile gives past the records' word.
void test_level_words_and_tie_cap_offset() {
    Fixture fixture;

    // Each word moves to the level's copy, and its old place is cleared.
    for (const std::uint32_t word : kWords) {
        std::uint32_t value = 0;

        std::memcpy(&value, fixture.ram.data() + word, 4);
        fixture.put(word + kLevelShift, value);
        fixture.put(word, std::uint32_t{0});
    }

    fixture.put(kWords[2] + 0x48, std::uint32_t{0});
    fixture.put(kWords[2] + kLevelShift + 0x40, std::uint32_t{96});
    fixture.put(kWords[3] + kLevelShift + 0x10, 96.0f);
    CHECK(fixture.capture().scenery.tie_hidden.empty());
    const auto captured = openrac::frontend::capture_scenery(
        fixture.ram, kWords, fixture.state, 1.0f, kCounts, kLevel, {.tie_cap_after = 0x40}
    );
    CHECK(captured.tie_cap == 96);
    CHECK(captured.shrub_cap == 96.0f);
    CHECK(captured.scenery.tie_hidden == std::vector<std::uint8_t>({0, 1, 1}));
    CHECK(captured.scenery.shrub_hidden == std::vector<std::uint8_t>({0, 1, 1}));
    CHECK(captured.scenery.matrices[0].size() == kCounts[0]);
}

// Checks that only the named records show again, and that one past the captured records is left out.
void test_show_hidden() {
    Fixture fixture;
    auto scenery = fixture.capture().scenery;

    CHECK(scenery.tie_hidden == std::vector<std::uint8_t>({0, 1, 1}));
    openrac::frontend::show_hidden(scenery, {.ties = {1, 3}, .shrubs = {2, 0x7FFF}});
    CHECK(scenery.tie_hidden == std::vector<std::uint8_t>({0, 0, 1}));
    CHECK(scenery.shrub_hidden == std::vector<std::uint8_t>({0, 1, 0}));
}

// Checks that edits keep each original instance's lighting, colour, movement and visibility,
// leaving added instances as loaded.
void test_edited_list_follows_its_own_records() {
    constexpr std::uint16_t kLights = 0xFF21;  // Two point lights.
    constexpr std::array<float, 2> kLean{0.5f, 0.25f};
    Fixture fixture;

    // Each record's matrix has its number as its place.
    for (std::size_t i = 0; i < kCounts[0]; ++i) {
        fixture.put(0x400 + i * 0x40 + 0x30, static_cast<float>(i));
        fixture.put(kTieRecords + i * 0x20 + 0x1A, kLights);
    }

    // The disc's first was removed, and one was added between the other two.
    constexpr std::array<int, 3> kRecords{1, -1, 2};
    std::array<openrac::scene::Instance, 3> loaded;

    loaded[1].matrix = {1, 2, 3, 0, 4, 5, 6, 0, 7, 8, 9, 0, 10, 11, 12, 1};
    auto scenery = fixture.capture().scenery;

    // The second tie has a red vertex which must move with its record.
    constexpr std::uint32_t kRed = 0x80000080u;

    scenery.tie_colours.vertices = {{0}};
    scenery.tie_colours.ties = {{}, {kRed, 0}, {}};
    scenery.sway[0] = {kLean, {}, kLean};
    openrac::frontend::order_as_loaded(scenery, 0, kRecords, loaded);
    CHECK(scenery.matrices[0].size() == loaded.size());
    CHECK(scenery.matrices[0][0][9] == 1.0f);
    CHECK(scenery.matrices[0][2][9] == 2.0f);
    const std::array<float, 12> added{1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12};

    CHECK(scenery.matrices[0][1] == added);
    CHECK(scenery.tie_hidden == std::vector<std::uint8_t>({1, 0, 1}));
    CHECK(scenery.tie_lights == std::vector<std::uint16_t>({kLights, 0xFFFF, kLights}));
    CHECK(scenery.tie_colours.colour(0) == kRed);
    CHECK(scenery.tie_colours.colour(1) == 0);
    const std::vector<std::array<float, 2>> leans{{}, {}, kLean};

    CHECK(scenery.sway[0] == leans);
    // The other layer is not touched.
    CHECK(scenery.shrub_hidden == std::vector<std::uint8_t>({0, 1, 1}));
}

// Checks that a repeated layer still responds to hiding and expands moved columns in capture order.
void test_repeated_scenery_matrices() {
    // One full group of sixteen and one instance in the last group.
    constexpr std::size_t kInstances = 17;
    constexpr std::size_t kZeroBasis = kInstances - 1;
    // Both a hidden instance and a zero basis have state two.
    constexpr std::uint8_t kRemoved = 2;
    std::array<openrac::scene::Instance, kInstances> loaded{};
    openrac::scene::SceneryMatrices matrices;

    // Every placement starts at the origin.
    for (auto& instance : loaded) {
        instance.matrix = openrac::renderer::identity();
    }

    std::vector<openrac::scene::SceneryMatrices::Placement> now(kInstances);

    // An identity, a translation and a zero basis with a nonzero translation.
    now.front() = {1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0};
    now[1] = now.front();
    now[1].back() = 1.0f;
    now.back().back() = 1.0f;
    matrices.update(loaded, now);
    CHECK(matrices.state(0, false) == 0);
    CHECK(matrices.state(1, false) == 1);
    CHECK(matrices.state(kZeroBasis, false) == kRemoved);
    CHECK(matrices.expanded(1) == openrac::renderer::translation({0, 0, 1}));

    matrices.update(loaded, now);
    CHECK(matrices.state(0, true) == kRemoved);
    CHECK(matrices.state(1, true) == kRemoved);
    CHECK(matrices.state(1, false) == 1);

    // A sign change on zero affects the moved matrix even when the placement state stays put.
    now[1][1] = -0.0f;
    matrices.update(loaded, now);
    CHECK(std::signbit(matrices.expanded(1)[1]));

    // Change only the last group and keep the earlier move.
    now.back() = now.front();
    matrices.update(loaded, now);
    CHECK(matrices.state(kZeroBasis, false) == 0);
    CHECK(std::signbit(matrices.expanded(1)[1]));

    // The placement comparison uses a strict tolerance of one thousandth.
    constexpr float kTolerance = 1.0e-3f;

    now.front().back() = std::nextafter(kTolerance, 0.0f);
    now[1].back() = kTolerance;
    matrices.update(loaded, now);
    CHECK(matrices.state(0, false) == 0);
    CHECK(matrices.state(1, false) == 1);
}

}  // namespace

// Runs CPU-only capture regressions independently of any region, backend or optional lighting.
int main() {
    // Allocation or capture exceptions fail the test instead of escaping the program entry point.
    try {
        test_camera_independent_residency();
        test_draw_distance_and_persistent_hiding();
        test_listed_ties_keep_the_games_distance();
        test_matrix_ownership_and_invalid_tables();
        test_terrain_capture_and_distance_units();
        test_tie_classes();
        test_terrain_place();
        test_level_words_and_tie_cap_offset();
        test_near_terrain_hides_from_afar();
        test_show_hidden();
        test_edited_list_follows_its_own_records();
        test_repeated_scenery_matrices();
    } catch (...) {
        CHECK(false);
    }

    return openrac::test::result();
}
