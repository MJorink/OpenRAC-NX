// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// common/refill_map.h against clear() and operator[]: the same entries after every refill, with
// repeated keys, growing and shrinking, and the entries' storage reused.

#include <cstdint>
#include <set>
#include <unordered_map>

#include "check.h"
#include "common/refill_map.h"

int main() {
    using Map = std::unordered_map<std::uint32_t, std::uint64_t>;
    Map plain, refilled;
    openrac::RefillMap<Map> refill;
    std::uint32_t random = 1;
    const auto next = [&random] {
        random = random * 1664525u + 1013904223u;
        return random >> 8;
    };
    bool same = true;
    for (int tick = 0; tick < 2000; ++tick) {
        plain.clear();
        refill.clear(refilled);
        same = same && refilled.empty();
        for (std::uint32_t n = next() % 200; n > 0; --n) {
            const std::uint32_t key = next() % 150;  // some keys twice: the last value stays
            const std::uint64_t value = next();
            plain[key] = value;
            refill.put(refilled, key, value);
        }
        same = same && plain == refilled;
    }
    CHECK(same);

    // The same number of entries again: the same nodes.
    refill.clear(refilled);
    for (std::uint32_t key = 0; key < 150; ++key) {
        refill.put(refilled, key, key);
    }
    std::set<const void*> before, after;
    for (const auto& entry : refilled) {
        before.insert(&entry);
    }
    refill.clear(refilled);
    for (std::uint32_t key = 1000; key < 1150; ++key) {
        refill.put(refilled, key, key);
    }
    for (const auto& entry : refilled) {
        after.insert(&entry);
    }
    CHECK(refilled.size() == 150);
    CHECK(before == after);
    return openrac::test::result();
}
