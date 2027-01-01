// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Which held keys of an OPENRAC_KEYS script a pause takes (game/common/debug/script_pause.h).

#include "game/common/debug/script_pause.h"
#include "tests/check.h"

namespace {

namespace script_pause = openrac::frontend::script_pause;

// What the header reads of a scripted action.
struct Action {
    std::uint64_t frame = 0;  // the window frame it names
    int held = 0;             // the held pictures it waits for
    bool done = false;        // sent already
};

// A pause at the frame the script names takes that frame's keys.
void test_a_pause_takes_its_own_frame() {
    const std::vector<Action> script{{1150, 0, true}, {1150, 20}, {1151, 20}};

    CHECK(script_pause::frame_of(script, 1150) == 1150);
}

// A pause that came later than the script says still takes its keys.
void test_a_late_pause_takes_the_earlier_frame() {
    const std::vector<Action> script{{1150, 0, true}, {1150, 20}, {1150, 40}};

    CHECK(script_pause::frame_of(script, 1152) == 1150);
}

// Late pauses take the script's frames in order, and a frame once begun is not taken again.
void test_late_pauses_go_in_order() {
    std::vector<Action> script{{1161, 20}, {1161, 90}, {1162, 20}};

    // One frame late, on the very frame the script names next.
    CHECK(script_pause::frame_of(script, 1162) == 1161);
    script[0].done = true;
    CHECK(script_pause::frame_of(script, 1163) == 1162);
    script[2].done = true;
    CHECK(script_pause::frame_of(script, 1165) == 1165);
}

// A pause before the script's frame takes nothing of it.
void test_an_early_pause_takes_nothing() {
    const std::vector<Action> script{{1200, 20}};

    CHECK(script_pause::frame_of(script, 1150) == 1150);
}

// Only a key without HELD, with no held key left before it, waits for the game.
void test_a_key_without_held_waits_for_the_game() {
    std::vector<Action> script{{1150, 0, true}, {1150, 200}, {1200, 0}};

    CHECK(!script_pause::waits_for_the_game(script, 1152, 1150));
    script[1].done = true;
    CHECK(script_pause::waits_for_the_game(script, 1152, 1150));
    script[2].done = true;
    CHECK(!script_pause::waits_for_the_game(script, 1152, 1150));
}

}  // namespace

int main() {
    test_a_pause_takes_its_own_frame();
    test_a_late_pause_takes_the_earlier_frame();
    test_late_pauses_go_in_order();
    test_an_early_pause_takes_nothing();
    test_a_key_without_held_waits_for_the_game();

    return openrac::test::result();
}
