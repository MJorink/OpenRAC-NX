// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Reads scenery_capture.h's records from a stable game-memory snapshot.
// Record fields preserve the existing frontend capture layout; camera culling stays in the
// visible renderer so offscreen geometry remains available to the shadow passes.

#include "game/common/frontend/scenery_capture.h"

#include <algorithm>
#include <cstring>
#include <optional>
#include <utility>

#include "openrac/guest.h"

namespace openrac::frontend {
namespace {

// Views valid only for one synchronous capture; all output records are owned by `output`.
struct Capture {
    std::span<const std::uint8_t> ram;          // Stable guest memory owned by the caller.
    const std::array<std::uint32_t, 4>& words;  // Profile-owned pointer-global addresses.
    const host::GameState& state;               // Caller-owned camera snapshot.
    float scale;                                // Draw-distance multiplier; zero is unlimited.
    const std::array<std::size_t, 2>& counts;   // Caller-owned layer instance counts.
    int words_level;                            // The words' program: -1 the executable's.
    const SceneryLayout& layout;                // Where the ties' cap and the terrain are.
    const GameDistanceTies& game_distance;      // The ties kept at the game's own distance.
    CapturedScenery output;                     // Owned result and resolved caps.

    // A word of the game's, in the loaded program: from the executable's addresses, or from the
    // level's whose program the profile names them in.
    [[nodiscard]] gaddr relocate(std::uint32_t address) const {
        return words_level >= 0 ? openrac_relocate_level_data(words_level, address)
                                : openrac_relocate_data(address);
    }

    // Resolves a record table only when its aligned extent fits in the captured RAM.
    [[nodiscard]] gaddr table(std::uint32_t address, std::size_t count, std::size_t size) const {
        // Missing globals and empty layers have no table to capture.
        if (address == 0 || count == 0) {
            return 0;
        }

        const gaddr word = relocate(address);

        // Pointer globals must fit before their table address can be read.
        if (word + 4 > ram.size()) {
            return 0;
        }

        gaddr at = 0;

        std::memcpy(&at, ram.data() + word, 4);

        // A table is 16-byte aligned (a quadword) and wholly inside the captured RAM.
        return at != 0 && at % 16 == 0 && at + count * size <= ram.size() ? at : 0;
    }

    // Reads a relocated pointer or cap from the captured RAM.
    [[nodiscard]] std::optional<std::uint32_t> word_at_address(std::uint32_t address) const {
        const gaddr at = relocate(address);

        // Unavailable or truncated globals leave their optional cap unset.
        if (address == 0 || at + 4 > ram.size()) {
            return std::nullopt;
        }

        std::uint32_t v = 0;

        std::memcpy(&v, ram.data() + at, 4);

        return v;
    }

    // Measures a sphere centre along the captured game view, in world units.
    std::optional<float> depth(const float* centre) const {
        // A missing captured view leaves distance rejection to the renderer.
        if (!state.moby_view) {
            return std::nullopt;
        }

        const auto& a = state.moby_view->depth_axis;
        const auto& eye = state.camera_position;

        return a[0] * (centre[0] - eye[0]) + a[1] * (centre[1] - eye[1])
               + a[2] * (centre[2] - eye[2]);
    }

    // Retains behind-camera casters while applying the far draw distance `times` the game's.
    bool beyond(const float* sphere, float reach, float times) const {
        const auto z = depth(sphere);

        // No view, or no limit (0 times), keeps it.
        return z && times > 0.0f && *z > reach * times;
    }

    // The draw-distance multiplier of tie `i`: 1 for one that keeps the game's own distance.
    [[nodiscard]] float tie_scale(std::size_t i) const {
        const bool kept = game_distance.listed != nullptr && i < game_distance.classes.size()
                          && game_distance.listed->has(game_distance.classes[i]);

        return kept ? 1.0f : scale;
    }

    // Within which depth TieProc leaves out the back faces of a tie of class slot `slot`, in world
    // units, 0 for never: it draws a packet nearer than the packet's distance (+5) with the program
    // that drops the triangles turned away (VU1 0x3BF). The class is one mesh here, so its
    // smallest packet distance counts for all of it.
    [[nodiscard]] std::uint8_t near_faces(std::uint8_t slot) const {
        const auto header = word_at_address(layout.tie_classes + slot * 4u);

        // No class there, or one outside the captured RAM.
        if (!header || *header == 0 || *header + 0x10 > ram.size()) {
            return 0;
        }

        // The nearest detail's packets: their table's address and their number.
        gaddr packets = 0;
        const std::size_t count = ram[*header + 0xC];

        std::memcpy(&packets, ram.data() + *header, 4);

        // A table outside the captured RAM says nothing.
        if (count == 0 || packets == 0 || packets + count * 0x10 > ram.size()) {
            return 0;
        }

        std::uint8_t nearest = 0xFF;

        // Each packet's distance, in world units.
        for (std::size_t i = 0; i < count; ++i) {
            nearest = std::min(nearest, ram[packets + i * 0x10 + 5]);
        }

        return nearest;
    }

    // Copies both layers' affine matrices without retaining live game-memory views.
    void matrices() {
        // A matrix record is 0x40 bytes (assumed).
        // Matrix globals are ordered as ties followed by shrubs.
        for (std::size_t k = 0; k < counts.size(); ++k) {
            const std::size_t count = counts[k];
            const gaddr at = table(words[k], count, 0x40);

            // Missing tables retain the level's exported placement.
            if (at == 0) {
                continue;
            }

            auto& out = output.scenery.matrices[k];

            out.resize(count);

            // Each record stores four padded columns; capture only their three affine lanes.
            for (std::size_t i = 0; i < count; ++i) {
                const std::uint8_t* m = ram.data() + at + i * 0x40;

                // Padding lanes do not form part of the scene's affine matrix.
                // Columns are 0x10 bytes apart; 12 bytes are the three floats kept of each.
                for (std::size_t c = 0; c < 4; ++c) {
                    std::memcpy(&out[i][c * 3], m + c * 0x10, 12);
                }
            }
        }
    }

    // Reads tie lighting, scripted colours and persistent hiding. Camera visibility keeps casters.
    void read_ties() {
        // A tie record is 0x20 bytes: the sphere at 0, the light at +0x1A, the distance at +0x1C,
        // the hidden bit 4 of +0x1E (assumed).
        constexpr std::size_t kRecordBytes = 0x20;

        // A missing record table leaves ties as exported.
        if (const gaddr at = table(words[2], counts[0], kRecordBytes); at != 0) {
            output.scenery.tie_spheres.resize(counts[0]);
            output.scenery.tie_lights.resize(counts[0]);
            output.scenery.tie_hidden.resize(counts[0]);

            // Scripted colours belong to individual ties even when their matrices stay still.
            if (layout.profile) {
                output.scenery.tie_colours =
                    layout.profile->tie_colours(ram, ram.subspan(at, counts[0] * kRecordBytes));
            }

            // The cap, in 16-unit steps (lw s1; srl 4): a tie's own distance is its record's byte at
            // +0x1C in the same steps, and the cull takes the smaller, shifted back (pminw; dsll32 4).
            // No records' word has no cap to read.
            const auto cap =
                words[2] != 0 ? word_at_address(words[2] + layout.tie_cap_after) : std::nullopt;
            const std::uint32_t cap_steps = cap ? *cap >> 4 : 0;

            output.tie_cap = cap_steps << 4;

            // The ties' occlusion words and near faces, for a game whose records are known to say.
            if (layout.tie_classes != 0) {
                output.scenery.tie_occlusion.resize(counts[0]);
                output.scenery.tie_near_faces.resize(counts[0]);
            }

            std::array<std::optional<std::uint8_t>, 256> slots;  // near_faces, by class slot

            // Persistent hiding and far distance apply to both visible geometry and shadow casters.
            for (std::size_t i = 0; i < counts[0]; ++i) {
                const std::uint8_t* r = ram.data() + at + i * kRecordBytes;

                std::memcpy(output.scenery.tie_spheres[i].data(), r, 16);
                std::memcpy(&output.scenery.tie_lights[i], r + 0x1A, 2);

                // The byte's place in the mask is the word's high byte, as the terrain's.
                if (layout.tie_classes != 0) {
                    output.scenery.tie_occlusion[i] =
                        static_cast<std::uint16_t>(r[0x11] << 8 | r[0x10]);
                    auto& near = slots[r[0x1D]];

                    // A class is asked once a capture, whatever the number of its ties.
                    if (!near) {
                        near = near_faces(r[0x1D]);
                    }

                    output.scenery.tie_near_faces[i] = *near;
                }

                const std::uint32_t steps = std::min<std::uint32_t>(r[0x1C], cap_steps);

                const bool far = cap_steps != 0
                                 && beyond(
                                     output.scenery.tie_spheres[i].data(),
                                     static_cast<float>(steps << 4),
                                     tie_scale(i)
                                 );
                output.scenery.tie_hidden[i] = (r[0x1E] & 4) || far;
            }
        }
    }

    // Reads terrain occlusion words and far-distance flags from the captured records.
    void read_terrain() {
        // The terrain's occlusion words: CullAndEmitTfrags (0x2EF480) walks the 0x40-byte tfrag records
        // from the word at gp + 0x3180 (0x44 before the ties' records' word), as many as gp + 0x3184
        // says, and leaves out one whose bit at +0x3A is clear in the mask's byte at +0x3B.
        // Games without tie records expose no associated terrain table.
        if (words[2] == 0) {
            return;
        }

        // The records' word, then the count's, then others up to the cap's.
        const std::uint32_t terrain = words[2] - layout.terrain_before;
        const auto count = word_at_address(terrain + 4);

        // Reject missing or implausibly large fragment counts before resolving the table.
        if (!count || *count == 0 || *count >= 0x10000) {
            return;
        }

        const gaddr at = table(terrain, *count, 0x40);

        // A missing table leaves the exported terrain visibility unchanged.
        if (at == 0) {
            return;
        }

        // The far cap is stored in 1/1024 world units beside the tie-record pointer.
        float far_cull = 0.0f;

        // The cap's word is 0x30 past the records' (Deadlocked's 0x004E3038 too); none leaves it 0.
        if (const auto bits = word_at_address(terrain + 0x30)) {
            std::memcpy(&far_cull, &*bits, 4);
        }

        output.scenery.terrain_occlusion.resize(*count);
        output.scenery.terrain_far.resize(*count);
        output.scenery.terrain_spheres.resize(*count);

        // Copy the occlusion word and compare each sphere's near side with the scaled far cap.
        for (std::size_t i = 0; i < *count; ++i) {
            const std::uint8_t* r = ram.data() + at + i * 0x40;

            output.scenery.terrain_occlusion[i] =
                static_cast<std::uint16_t>(r[0x3B] << 8 | r[0x3A]);
            float sphere_units[4];

            // The record's sphere, in 1/1024 world units, as world units.
            std::memcpy(sphere_units, r, sizeof(sphere_units));
            std::array<float, 4>& sphere = output.scenery.terrain_spheres[i];

            // Each of its four numbers.
            for (std::size_t k = 0; k < 4; ++k) {
                sphere[k] = sphere_units[k] / 1024.0f;
            }

            const auto z = depth(sphere.data());

            // Far only with a cap and a limit, and a view to measure along.
            output.scenery.terrain_far[i] =
                far_cull > 0.0f && scale > 0.0f && z && *z - sphere[3] > far_cull / 1024.0f * scale;
        }
    }

    // Reads shrub lighting and persistent hiding without camera near-plane rejection.
    void read_shrubs() {
        // A shrub record is 0x20 bytes: the sphere at 0, the distance at +0x10, the hidden bit 1
        // of +0x16, the light at +0x1E (assumed).
        // A missing record table leaves shrubs as exported.
        if (const gaddr at = table(words[3], counts[1], 0x20); at != 0) {
            output.scenery.shrub_spheres.resize(counts[1]);
            output.scenery.shrub_lights.resize(counts[1]);
            output.scenery.shrub_hidden.resize(counts[1]);
            // The cap, a float; a shrub's own distance is its record's float at +0x10 as the loader
            // left it, and the cull takes the smaller (pminw on their bits).
            float cap = 0.0f;

            // The cap's word is 0x10 past the records' word; with no records' word there is none.
            if (const auto bits = words[3] != 0 ? word_at_address(words[3] + 0x10) : std::nullopt) {
                std::memcpy(&cap, &*bits, 4);
            }

            output.shrub_cap = cap;

            // Keep offscreen shrubs resident while respecting authored hiding and far distance.
            for (std::size_t i = 0; i < counts[1]; ++i) {
                const std::uint8_t* r = ram.data() + at + i * 0x20;

                std::memcpy(output.scenery.shrub_spheres[i].data(), r, 16);
                std::memcpy(&output.scenery.shrub_lights[i], r + 0x1E, 2);
                float own = 0.0f;

                std::memcpy(&own, r + 0x10, 4);
                const float reach = std::min(own, cap);

                // A cap of 0 is no cap.
                const bool far =
                    cap > 0.0f && beyond(output.scenery.shrub_spheres[i].data(), reach, scale);
                output.scenery.shrub_hidden[i] = (r[0x16] & 1) || far;
            }
        }
    }
};

// `values`, one per record of the game's, as one per number in `records`; `none` where that is -1
// or past the values. An empty list stays empty: nothing was captured.
template <typename T>
void reorder(std::vector<T>& values, std::span<const int> records, const T& none) {
    // Nothing was captured.
    if (values.empty()) {
        return;
    }

    std::vector<T> out(records.size(), none);

    // Each loaded instance's record.
    for (std::size_t i = 0; i < records.size(); ++i) {
        // Only one the game holds has values.
        if (records[i] >= 0 && static_cast<std::size_t>(records[i]) < values.size()) {
            out[i] = values[static_cast<std::size_t>(records[i])];
        }
    }

    values = std::move(out);
}

}  // namespace

void order_as_loaded(
    scene::GameScenery& scenery,
    std::size_t k,
    std::span<const int> records,
    std::span<const scene::Instance> loaded
) {
    constexpr std::uint16_t kNoLights = 0xFFFF;  // A record's light list with no light in it.
    auto& matrices = scenery.matrices[k];

    reorder(matrices, records, {});

    // One the game does not hold stands where it was loaded.
    for (std::size_t i = 0; i < matrices.size() && i < loaded.size(); ++i) {
        // The game's own matrix stays.
        if (records[i] >= 0) {
            continue;
        }

        // The three affine lanes of each column.
        for (std::size_t c = 0; c < 4; ++c) {
            std::copy_n(loaded[i].matrix.data() + c * 4, 3, matrices[i].data() + c * 3);
        }
    }

    reorder(k == 0 ? scenery.tie_spheres : scenery.shrub_spheres, records, {});
    reorder(k == 0 ? scenery.tie_lights : scenery.shrub_lights, records, kNoLights);

    // Only the ties carry scripted vertex colours.
    if (k == 0) {
        reorder(scenery.tie_colours.ties, records, {});
    }

    reorder(k == 0 ? scenery.tie_hidden : scenery.shrub_hidden, records, std::uint8_t{0});
    reorder(scenery.sway[k], records, {});
}

// NOLINTNEXTLINE(readability-function-size): eight parameters, kept for its callers (frame.cpp and its test)
CapturedScenery capture_scenery(
    std::span<const std::uint8_t> ram,
    const std::array<std::uint32_t, 4>& words,
    const host::GameState& state,
    float scale,
    const std::array<std::size_t, 2>& counts,
    int words_level,
    const SceneryLayout& layout,
    const GameDistanceTies& game_distance
) {
    Capture capture{ram, words, state, scale, counts, words_level, layout, game_distance, {}};

    capture.matrices();
    capture.read_ties();
    capture.read_terrain();
    capture.read_shrubs();

    return std::move(capture.output);
}

void show_hidden(scene::GameScenery& scenery, const host::HiddenScenery& hidden) {
    // Clears each number of `numbers` in `flags`; one past the captured records is left out.
    const auto show = [](std::vector<std::uint8_t>& flags, std::span<const std::uint32_t> numbers) {
        // Each record to show.
        for (const std::uint32_t number : numbers) {
            // The capture may hold fewer records, or none.
            if (number < flags.size()) {
                flags[number] = 0;
            }
        }
    };

    show(scenery.tie_hidden, hidden.ties);
    show(scenery.shrub_hidden, hidden.shrubs);
}

void hide_near_terrain(
    scene::GameScenery& scenery,
    std::span<const host::NearTerrain> boxes,
    int level,
    const std::array<float, 3>& eye
) {
    // The boxes of every level come together; only the loaded one's count.
    for (const host::NearTerrain& box : boxes) {
        // Another level's terrain can share the same coordinates.
        if (box.level != level) {
            continue;
        }

        // Each captured fragment, by its sphere's centre.
        for (std::size_t i = 0; i < scenery.terrain_spheres.size(); ++i) {
            const std::array<float, 4>& sphere = scenery.terrain_spheres[i];
            bool inside = true;
            float squared = 0.0f;

            // The box test and the distance to the camera, axis by axis.
            for (std::size_t axis = 0; axis < eye.size(); ++axis) {
                const float away = sphere[axis] - eye[axis];

                inside = inside && sphere[axis] >= box.low[axis] && sphere[axis] <= box.high[axis];
                squared += away * away;
            }

            // Only the box's own terrain goes, and only from afar.
            if (inside && squared > box.reach * box.reach) {
                scenery.terrain_far[i] = 1;
            }
        }
    }
}

}  // namespace openrac::frontend
