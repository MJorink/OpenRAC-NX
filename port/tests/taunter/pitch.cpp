// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Notes and bends as speeds (taunter/sequencer/pitch.h).

#include "taunter/sequencer/pitch.h"

#include <cmath>

#include "taunter/formats/sound_bank.h"
#include "tests/check.h"

namespace {

using namespace openrac::audio;

// Returns whether `a` is within `tolerance` of `b`.
bool near(double a, double b, double tolerance) {
    return std::abs(a - b) <= tolerance;
}

// Checks note speeds at the console's rate and the PS1's, and the pitch bend's reach.
void speeds() {
    // A sample at the console's rate (negative centre note) an octave up plays twice as fast.
    CHECK(near(ps1_note_speed(-60, 0, 72, 0), 2.0, 1e-9));
    CHECK(near(ps1_note_speed(-60, 0, 60, 0), 1.0, 1e-9));
    CHECK(near(ps1_note_speed(-60, 0, 59, 64), std::exp2(-0.5 / 12.0), 1e-9));
    // A PS1-style sample (non-negative centre note) is 44.1 kHz.
    CHECK(near(ps1_note_speed(60, 0, 60, 0), 44100.0 / 48000.0, 1e-9));
    openrac::assets::Tone tone;

    tone.center_note = -60;
    tone.bend_up = 2;
    tone.bend_down = 2;
    CHECK(near(tone_speed(tone, 0, 0), 1.0, 1e-6));
    CHECK(tone_speed(tone, 0x7FFF, 0) > 1.12f && tone_speed(tone, -0x8000, 0) < 0.9f);
}

}  // namespace

int main() {
    speeds();

    return openrac::test::result();
}
