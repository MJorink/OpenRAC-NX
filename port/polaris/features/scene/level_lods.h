// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The detail levels of a level's scenery and terrain, and the scenery the game moved (LevelScene).

#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <vector>

#include "polaris/core/renderer.h"
#include "polaris/features/scene/level.h"

namespace openrac::scene {

// choose_scenery: per layer (the ties, the shrubs) the instances as loaded, their draw
// distances, their bounds' world centres and whether each is drawn now, 1 or 0 (empty while
// the setting is off). A layer whose export has no distances is never chosen; its source is
// kept for the instances the game moves (move_scenery).
struct Scenery {
    std::vector<Instance> source;
    std::vector<float> distances;
    std::vector<renderer::Vec3> centres;
    std::vector<std::uint8_t> drawn;
    std::vector<std::uint32_t> render_models;
};

// One layer's game matrices, classified against the fixed placements of the loaded level.
// The compact columns and their states take less space than a full matrix per instance.
class SceneryMatrices {
public:
    // The three rows of each of the four columns kept by GameScenery.
    using Placement = std::array<float, 12>;

    // Classifies a layer after the caller has checked its size and order against `loaded`.
    // The caller resets the cache when the level changes.
    void update(std::span<const Instance> loaded, std::span<const Placement> now) {
        // Small groups keep a single move local while comparing stationary neighbours together.
        constexpr std::size_t kGroup = 16;
        const bool previous = m_columns.size() == now.size();

        m_columns.resize(now.size());
        m_states.resize(now.size());

        // A partial group at the end still contributes to the layer.
        for (std::size_t first = 0; first < now.size(); first += kGroup) {
            const std::size_t end = std::min(first + kGroup, now.size());
            const std::size_t bytes = (end - first) * sizeof(Placement);

            // A moved matrix must keep even a change of sign on zero for interpolation.
            if (previous && std::memcmp(&m_columns[first], &now[first], bytes) == 0) {
                continue;
            }

            // Classification follows placement order even when some instances are hidden.
            for (std::size_t n = first; n < end; ++n) {
                m_columns[n] = now[n];
                m_states[n] = classify(loaded[n].matrix, now[n]);
            }
        }
    }

    // Returns 0 for the loaded placement, 1 for a move and 2 for a hidden or zeroed instance.
    [[nodiscard]] std::uint8_t state(std::size_t index, bool hidden) const {
        // Visibility can change independently of the matrices.
        return hidden ? kRemoved : m_states[index];
    }

    // Expands only a moved instance for lighting or drawing, restoring the affine bottom row.
    [[nodiscard]] Mat4 expanded(std::size_t index) const {
        Mat4 matrix = renderer::identity();

        // Each packed column omits the fourth row.
        for (std::size_t column = 0; column < kColumns; ++column) {
            std::memcpy(
                &matrix[column * kColumns], &m_columns[index][column * kRows], kRows * sizeof(float)
            );
        }

        return matrix;
    }

private:
    // The three rows of each of the four columns kept by GameScenery.
    static constexpr std::size_t kRows = 3;
    static constexpr std::size_t kColumns = 4;
    // A removed instance is absent from both the resident and the moving lists.
    static constexpr std::uint8_t kRemoved = 2;

    // Compares the packed columns with the loaded matrix, ignoring translation for the zero test.
    static std::uint8_t classify(const Mat4& loaded, const Placement& now) {
        // How far a matrix entry may be from the loaded one and still be taken for it: the export
        // writes the game's floats, so only a move changes them.
        constexpr float kSame = 1.0e-3f;
        bool zero = true;
        bool same = true;

        // The game's matrix is three rows of four columns; the scene's is 4 by 4.
        for (std::size_t column = 0; column < kColumns; ++column) {
            // Zero unless a column other than the translation has a nonzero entry.
            for (std::size_t row = 0; row < kRows; ++row) {
                const float value = now[column * kRows + row];

                zero &= column == kColumns - 1 || value == 0.0f;
                same &= std::abs(value - loaded[column * kColumns + row]) < kSame;
            }
        }

        // A zero basis removes the instance even if it matches the loaded one.
        if (zero) {
            return kRemoved;
        }

        // Only moved instances join the mobys.
        return same ? 0 : 1;
    }

    // The last capture, independent of the tick that supplied it.
    std::vector<Placement> m_columns;
    // Placement alone, before applying visibility for the current frame.
    std::vector<std::uint8_t> m_states;
};

// move_scenery: per layer, each instance's state (0 as loaded, 1 moved, 2 removed) and its
// matrix now; the instances a layer leaves out for it. `checked`: whether the game's matrices
// were found to be the loaded ones (per layer: -1 not yet, 0 no, 1 yes).
struct MovedScenery {
    std::vector<std::uint8_t> state;
    SceneryMatrices matrices;  // Each instance's last captured placement.
    // A tie's matrix, light set and point lights when it was last lit again.
    // Light set 0xFF uses the loaded colours before applying the game's changes.
    std::vector<Mat4> lit;
    std::vector<std::uint8_t> lit_set;
    std::vector<std::array<float, 32>> lit_points;
    // The last scripted colour uploaded for each tie, zero when it keeps its lighting.
    std::vector<std::uint32_t> lit_colour;
    int checked = -1;
};

struct TieLod {
    float distance;
    std::uint32_t model;
};

struct TerrainLodRange {
    std::uint32_t first = 0;
    std::uint32_t count = 0;
};

struct TerrainLodBinding {
    std::uint32_t model = 0;
    std::uint32_t primitive = 0;
    std::array<TerrainLodRange, 3> ranges{};
};

struct TerrainLodFragment {
    renderer::Vec3 centre{};
    float radius = 0;
    float distance = 0;
    std::array<bool, 3> available{true, false, false};
    unsigned selected = 0;
    bool morph = false;
    std::vector<TerrainLodBinding> bindings;
};

}  // namespace openrac::scene
