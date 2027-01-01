// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Size Matters' values that are kept while they are asked for (repeats.h): made twice at most while
// nothing changes, and forgotten when nobody asks any more.

#include <cstdint>

#include "game/rac5-ntsc/host/repeats.h"
#include "tests/check.h"

namespace {

using openrac::game::rac5::Repeats;

// Asks `kept` for `key`, whose value is ten times it, and counts in `made` how often it is made.
int ask(Repeats<int>& kept, std::uint64_t key, int& made) {
    return kept.get(key, [&](int& value) {
        value = static_cast<int>(key) * 10;
        ++made;
    });
}

// A value is made the first time and the second, and then no more.
void test_a_value_is_kept_from_the_second_time() {
    Repeats<int> kept;
    int made = 0;

    for (int n = 0; n < 5; ++n) {
        CHECK(ask(kept, 3, made) == 30);
        CHECK(ask(kept, 4, made) == 40);
        kept.end_picture();
    }

    CHECK(made == 4);
}

// What is asked for in every picture stays; what is not is forgotten, and made again when it is
// asked for later.
void test_what_nobody_asks_for_is_forgotten() {
    Repeats<int> kept;
    int seldom = 0;
    int always = 0;

    // Kept by now.
    ask(kept, 1, seldom);
    ask(kept, 1, seldom);

    for (int n = 0; n < 64; ++n) {
        ask(kept, 2, always);
        kept.end_picture();
    }

    CHECK(ask(kept, 1, seldom) == 10);
    CHECK(seldom == 3);
    CHECK(always == 2);
    kept.clear();
    CHECK(ask(kept, 2, always) == 20);
    CHECK(always == 3);
}

}  // namespace

int main() {
    test_a_value_is_kept_from_the_second_time();
    test_what_nobody_asks_for_is_forgotten();

    return openrac::test::result();
}
