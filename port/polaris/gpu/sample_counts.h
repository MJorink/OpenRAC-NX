// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// How many samples a draw passed (Draw::counted_as), known a frame or two after it was drawn.

#pragma once

#include <cstdint>
#include <vector>

namespace openrac::renderer::gpu {

struct SampleCount {
    std::uint32_t number = 0;   // The draw's Draw::counted_as.
    std::uint64_t samples = 0;  // The samples that passed.
    bool exact = true;          // False where the device only tells none (0) from some.
};

// Returns the counts that came back since the last call, in the order of their draws. Never waits
// for the graphics card.
[[nodiscard]] std::vector<SampleCount> take_sample_counts();

}  // namespace openrac::renderer::gpu
