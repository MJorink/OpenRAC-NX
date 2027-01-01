// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The waves lfo.h declares, in the library's whole numbers.

#include "taunter/sequencer/lfo.h"

#include <cmath>
#include <numbers>

namespace openrac::taunter {
namespace {

// A wave's highest value.
constexpr std::int32_t kTop = 0x7FFF;
// The steps of a cycle, and of its half and quarter.
constexpr std::int32_t kCycle = 2048;
constexpr std::int32_t kHalf = 1024;
constexpr std::int32_t kQuarter = 512;

// The LFO grain's flags: the wave is upside down; it starts anywhere in its cycle.
constexpr std::uint16_t kInvert = 1;
constexpr std::uint16_t kRandomStart = 2;

// Returns a new value of the random shape for its first half: 0 or below. The two numbers are drawn
// in this order.
std::int32_t draw_low(Random& random) noexcept {
    const std::int32_t size = random.next();
    const std::int32_t used = random.next() & 1;

    return -size * used;
}

// Returns how far `depth`, of 1,024, moves `target` in the target's unit.
std::int32_t range_of(LfoTarget target, std::int32_t depth, std::int32_t own_volume) noexcept {
    // The most each target moves: all of the sound's volume, half a turn, 6,096 steps of 1/128
    // semitone, a whole bend.
    switch (target) {
        case LfoTarget::Volume:
            return (own_volume * depth) >> 10;
        case LfoTarget::Pan:
            return (180 * depth) >> 10;
        case LfoTarget::PitchMod:
            return (6096 * depth) >> 10;
        case LfoTarget::PitchBend:
            return (kTop * depth) >> 10;
        case LfoTarget::None:
            return 0;
    }

    return 0;
}

// Returns the triangle at `step`: up from 0, down through 0 to the bottom, and up to 0 again.
std::int32_t triangle(std::int32_t step) noexcept {
    // The first quarter.
    if (step < kQuarter) {
        return kTop * step / kQuarter;
    }

    // The last quarter.
    if (step >= kHalf + kQuarter) {
        return kTop * (step - kHalf - kQuarter) / kQuarter - kTop;
    }

    return kTop - 2 * kTop * (step - kQuarter) / kHalf;
}

// Returns the saw at `step`: up from 0 to the top in one half, from the bottom to 0 in the other. The
// first half has one step fewer, as the library has it.
std::int32_t saw(std::int32_t step) noexcept {
    return step >= kHalf ? kTop * (step - kHalf) / kHalf - kTop : kTop * step / (kHalf - 1);
}

}  // namespace

Lfo::Lfo(const assets::LfoSettings& settings, std::int32_t own_volume, Random& random) noexcept
    : m_target(static_cast<LfoTarget>(settings.target)) {
    // A grain with no target switches the wave off, and draws nothing.
    if (m_target == LfoTarget::None) {
        return;
    }

    m_shape = static_cast<LfoShape>(settings.shape);
    m_inverted = (settings.flags & kInvert) != 0;
    m_range = range_of(m_target, settings.depth, own_volume);
    m_square_end = settings.duty_cycle;
    m_speed = settings.step_size;
    // The start is drawn before the random shape's first value.
    const std::int32_t start =
        (settings.flags & kRandomStart) != 0 ? random.next() & (kCycle - 1) : settings.start_offset;

    m_step = start << 16;

    // The library has the first value drawn as if for the first half, wherever it starts.
    if (m_shape == LfoShape::Random) {
        m_value = draw_low(random);
    }
}

std::optional<std::int32_t> Lfo::tick(Random& random) noexcept {
    ++m_ticks;

    // The library moves its waves at half the scripts' rate, first on the first tick.
    if (m_target == LfoTarget::None || (m_ticks & 1) == 0) {
        return std::nullopt;
    }

    const std::int32_t step = m_step >> 16;

    // The two ticks' steps at once. A bank of Up Your Arsenal has a wave so fast that the sum runs over:
    // it wraps, as the console's 32-bit numbers do.
    m_step = static_cast<std::int32_t>(static_cast<std::uint32_t>(m_step) + 2 * m_speed);

    // The end of the cycle: 2,048 steps of 65,536.
    if (m_step > 0x7FF'FFFF) {
        m_step -= 0x800'0000;
    }

    const std::int32_t value = m_inverted ? -wave(step, random) : wave(step, random);

    // A volume only goes down from the sound's own; the others go both ways.
    return m_target == LfoTarget::Volume ? (m_range * (value - kTop)) >> 16
                                         : (m_range * value) >> 15;
}

std::int32_t Lfo::wave(std::int32_t step, Random& random) noexcept {
    // The library's shapes; the random one is below.
    switch (m_shape) {
        case LfoShape::Sine:
            return static_cast<std::int32_t>(
                32767.0 * std::cos(2.0 * std::numbers::pi * step / kCycle)
            );
        case LfoShape::Square:
            return step >= m_square_end ? -kTop : kTop;
        case LfoShape::Triangle:
            return triangle(step);
        case LfoShape::Saw:
            return saw(step);
        case LfoShape::Random:
            break;
        default:
            return 0;
    }

    // The second half begins with any value, high or low; the first with a new low one.
    if (step >= kHalf && m_first_half) {
        m_first_half = false;
        m_value = 2 * (random.next() - 0x3FFF);
    } else if (step < kHalf && !m_first_half) {
        m_first_half = true;
        m_value = draw_low(random);
    }

    return m_value;
}

}  // namespace openrac::taunter
