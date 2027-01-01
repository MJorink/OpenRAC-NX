// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The game's reads of the depth around the sun (polaris/features/effects/sky_reads.h): which
// measured area answers which read. No GPU is needed.

#include <vector>

#include "check.h"
#include "polaris/features/effects/sky_reads.h"

namespace {

using openrac::renderer::SkyArea;
using openrac::renderer::SkyReads;

// Returns an area of the size the games read, at (x, y).
SkyArea at(float x, float y) {
    return {.x = x, .y = y, .width = 0.03f, .height = 0.02f};
}

// Nothing measured hides the flare; the answer comes with the frame.
void test_an_answer_follows_its_question() {
    SkyReads reads;

    CHECK(reads.ask(at(0.5f, 0.5f)) == 0.0f);
    CHECK(reads.ask(at(0.5f, 0.5f)) == 0.0f);

    const std::vector<SkyArea> asked = reads.take_asked();

    CHECK(asked.size() == 1);
    reads.answer(asked[0], 0.75f);
    CHECK(reads.ask(at(0.5f, 0.5f)) == 0.75f);
    // A later frame of the same tick.
    reads.answer(asked[0], 0.25f);
    CHECK(reads.ask(at(0.51f, 0.5f)) == 0.25f);
}

// A newer answer beats one nearer the place, and a far one is another sun's.
void test_the_newest_answer_near_the_sun_counts() {
    SkyReads reads;

    static_cast<void>(reads.ask(at(0.5f, 0.5f)));
    reads.answer(reads.take_asked().at(0), 1.0f);
    static_cast<void>(reads.ask(at(0.6f, 0.5f)));
    reads.answer(reads.take_asked().at(0), 0.5f);
    CHECK(reads.ask(at(0.5f, 0.5f)) == 0.5f);
    CHECK(reads.ask(at(0.95f, 0.5f)) == 0.0f);
}

// Two players' suns in one tick keep their own answers.
void test_two_suns_in_one_tick() {
    SkyReads reads;

    static_cast<void>(reads.ask(at(0.5f, 0.4f)));
    static_cast<void>(reads.ask(at(0.5f, 0.6f)));

    const std::vector<SkyArea> asked = reads.take_asked();

    CHECK(asked.size() == 2);
    reads.answer(asked[0], 1.0f);
    reads.answer(asked[1], 0.0f);
    CHECK(reads.ask(at(0.5f, 0.41f)) == 1.0f);
    CHECK(reads.ask(at(0.5f, 0.59f)) == 0.0f);
}

// An answer is forgotten once the game stopped asking for a while.
void test_an_old_answer_is_dropped() {
    SkyReads reads;

    static_cast<void>(reads.ask(at(0.5f, 0.5f)));
    reads.answer(reads.take_asked().at(0), 1.0f);

    // A second and more without a frame measured.
    for (int tick = 0; tick < 100; ++tick) {
        static_cast<void>(reads.take_asked());
    }

    CHECK(reads.ask(at(0.5f, 0.5f)) == 0.0f);
}

}  // namespace

int main() {
    test_an_answer_follows_its_question();
    test_the_newest_answer_near_the_sun_counts();
    test_two_suns_in_one_tick();
    test_an_old_answer_is_dropped();

    return openrac::test::result();
}
