// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
#include "scene/vertex_join.h"

#include <algorithm>
#include <cstring>
#include <type_traits>
#include <utility>
#include <vector>

#include "scene/level.h"

namespace openrac::scene {

// Equal bytes mean equal vertices only without padding between the members.
static_assert(std::is_trivially_copyable_v<Vertex>);
static_assert(sizeof(Vertex) == 17 * sizeof(float) + 4 * sizeof(std::uint8_t));

std::size_t join_equal_vertices(std::span<const Vertex> vertices, std::span<std::uint32_t> indices) {
    std::vector<std::uint32_t> used;
    used.reserve(indices.size());
    for (const std::uint32_t i : indices) {
        if (i < vertices.size()) {
            used.push_back(i);
        }
    }
    std::ranges::sort(used);
    used.erase(std::ranges::unique(used).begin(), used.end());

    // Equal vertices side by side, the lowest first.
    std::vector<std::uint32_t> order = used;
    const auto compare = [&](std::uint32_t a, std::uint32_t b) {
        return std::memcmp(&vertices[a], &vertices[b], sizeof(Vertex));
    };
    std::ranges::sort(order, [&](std::uint32_t a, std::uint32_t b) {
        const int c = compare(a, b);
        return c != 0 ? c < 0 : a < b;
    });
    std::vector<std::pair<std::uint32_t, std::uint32_t>> joined;  // a vertex, the one that stands for it
    for (std::size_t i = 1, first = 0; i < order.size(); ++i) {
        if (compare(order[first], order[i]) == 0) {
            joined.emplace_back(order[i], order[first]);
        } else {
            first = i;
        }
    }
    std::ranges::sort(joined);

    std::size_t changed = 0;
    for (std::uint32_t& i : indices) {
        const auto at = std::ranges::lower_bound(joined, i, {}, &std::pair<std::uint32_t, std::uint32_t>::first);
        if (at != joined.end() && at->first == i) {
            i = at->second;
            ++changed;
        }
    }
    return changed;
}

}  // namespace openrac::scene
