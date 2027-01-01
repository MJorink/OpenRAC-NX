// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The envelope (envelope.h), as the console's sound processor times it (documented: psx-spx, "SPU ADSR").

#include "taunter/dsp/envelope.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace openrac::taunter {
namespace {

// The frames in a second, which the rates are worked out over.
constexpr int kRate = 48'000;

// Returns the motion of a phase with the fields' `shift` and `step`: a frame moves the level by step *
// 2^(11 - shift) of the console's steps; an exponential fall by that much times the level.
EnvelopeMotion motion_of(bool exponential, bool falls, int shift, int step) {
    const double steps = std::min(std::abs(step) * std::exp2(11.0 - shift), 32768.0);

    // What a frame leaves of the level, by way of a rate in a second: both are rounded to a float, and
    // the sound of today has both roundings in it.
    if (exponential && falls) {
        const double kept = 1.0 - std::min(steps / 32768.0, 0.999);
        const auto rate = static_cast<float>(-std::log(kept) * kRate);

        return {.factor = std::exp(-(rate / static_cast<float>(kRate)))};
    }

    const float a_frame =
        static_cast<float>(steps / kFullLevelSteps * kRate) / static_cast<float>(kRate);

    return {.step = falls ? -a_frame : a_frame, .slows = exponential};
}

}  // namespace

EnvelopeShape read_envelope(std::uint16_t adsr1, std::uint16_t adsr2) {
    // The two fields as one number, as the console's processor numbers their bits.
    const std::uint32_t fields = static_cast<std::uint32_t>(adsr2) << 16 | adsr1;
    // Returns `count` bits from bit `first` on.
    const auto bits = [fields](unsigned first, unsigned count) {
        return static_cast<int>((fields >> first) & ((1u << count) - 1));
    };
    const bool falls = bits(30, 1) != 0;
    const int sustain_step = falls ? -8 + bits(22, 2) : 7 - bits(22, 2);

    return {
        .attack = motion_of(bits(15, 1) != 0, false, bits(10, 5), 7 - bits(8, 2)),
        .decay = motion_of(true, true, bits(4, 4), -8),
        .sustain_level =
            std::min(static_cast<float>((bits(0, 4) + 1) << 11) / kFullLevelSteps, 1.0f),
        .sustain = motion_of(bits(31, 1) != 0, falls, bits(24, 5), sustain_step),
        .sustain_rises = !falls,
        .release = motion_of(bits(21, 1) != 0, true, bits(16, 5), -8),
    };
}

void Envelope::start(const EnvelopeShape& shape) noexcept {
    m_shape = shape;
    m_level = 0.0f;
    enter(Phase::Attack, m_shape.attack);
}

void Envelope::hold_full() noexcept {
    m_shape = {};
    m_shape.release.factor = 0.0f;
    m_level = 1.0f;
    enter(Phase::Sustain, m_shape.sustain);
}

void Envelope::release() noexcept {
    // What is over stays over.
    if (m_phase != Phase::Over) {
        enter(Phase::Release, m_shape.release);
    }
}

}  // namespace openrac::taunter
