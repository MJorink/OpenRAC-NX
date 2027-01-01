// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors

// Single producer, single consumer. Publish only after copying a complete callback buffer.
#pragma once

#include <array>
#include <atomic>
#include <cstddef>

#include "taunter/api/capture.h"

namespace openrac::voice {

template <std::size_t Capacity>
using Samples = taunter::SampleRing<Capacity>;

// Two snapshots and a single reader pin. The game skips an update if the previous read
// is still in progress. Neither thread writes a buffer the other is copying.
template <class T>
class Snapshots {
public:
    void publish(const T& value) {
        const auto next = 1 - published_.load();
        if (reading_.load() != next) {
            values_[next] = value;
            published_.store(next);
        }
    }

    T copy() {
        std::size_t slot;
        do {
            slot = published_.load();
            reading_.store(slot);
        } while (published_.load() != slot);
        T result = values_[slot];
        reading_.store(2);
        return result;
    }

private:
    std::array<T, 2> values_{};
    std::atomic<std::size_t> published_{0}, reading_{2};
};

}  // namespace openrac::voice
