// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The console's reverb (reverb_network.h).

#include "taunter/effects/reverb_network.h"

#include <algorithm>

namespace openrac::taunter {
namespace {

// libsd counts places in steps of 8 bytes, which are four frames.
constexpr std::size_t kStep = 4;

// A side's places, in those steps, under psx-spx's names. The two d_diff are the table's own order, the left side's
// first.
struct Places {
    std::uint16_t m_same, d_same, m_diff, d_diff;
    std::array<std::uint16_t, 4> m_comb;
    std::array<std::uint16_t, 2> m_apf;
};

// What libsd's table has for a type; the volumes are 32,768ths.
struct Type {
    std::uint16_t size;                  // The ring.
    std::array<std::uint16_t, 2> d_apf;  // The all-passes' lengths.
    std::array<std::int16_t, 2> v_apf;   // And gains.
    std::int16_t v_iir, v_wall;
    std::array<std::int16_t, 4> v_comb;
    Places left, right;
};

// Room, studio A, B and C, hall, space, echo, delay, pipe.
constexpr std::array<Type, 9> kTypes{{
#include "taunter/effects/reverb_types.inc"
}};

// libsd's types whose lines have a length of their own.
constexpr std::int32_t kEcho = 7;
constexpr std::int32_t kDelay = 8;

// The outer weights of the console's filter, from the outside in, in 32,768ths.
constexpr std::array<float, 10> kWeights{
    -1.0f / 32768.0f,
    2.0f / 32768.0f,
    -10.0f / 32768.0f,
    35.0f / 32768.0f,
    -103.0f / 32768.0f,
    266.0f / 32768.0f,
    -616.0f / 32768.0f,
    1332.0f / 32768.0f,
    -2960.0f / 32768.0f,
    10246.0f / 32768.0f
};

// Returns a volume of the table.
constexpr float share(std::int16_t volume) noexcept {
    return static_cast<float>(volume) / 32768.0f;
}

// Returns `x` within what sixteen bits hold: the pipe type gets that loud.
constexpr float limited(float x) noexcept {
    return std::clamp(x, -1.0f, 1.0f);
}

// Returns the places of `type` with lines for `delay`, as libsd moves them.
Type with_delay(Type type, std::int32_t delay) noexcept {
    const auto length = static_cast<std::uint16_t>((std::clamp(delay, 0, 127) + 1) * 32);
    const auto moved = [length](int by) {
        return static_cast<std::uint16_t>(length + by);
    };

    type.left.m_same = static_cast<std::uint16_t>(moved(-3) + length);
    type.right.m_same = moved(-3);
    type.left.d_same = moved(9);
    type.left.m_comb[0] = moved(9);
    type.left.m_apf[0] = moved(8);
    type.right.m_apf[0] = moved(4);

    return type;
}

}  // namespace

// ---- From one rate to the other ----

void ReverbNetwork::HalfBand::put(const std::array<float, 2>& frame) noexcept {
    m_frames[m_at] = frame;
    m_frames[m_at + kFrames] = frame;
    m_at = m_at + 1 == kFrames ? 0 : m_at + 1;
}

std::array<float, 2> ReverbNetwork::HalfBand::outer() const noexcept {
    std::array<float, 2> sum{};

    // The same weight for the two that are as far from the middle.
    for (std::size_t n = 0; n < kPairs; ++n) {
        const std::array<float, 2>& early = m_frames[m_at + n * 2];
        const std::array<float, 2>& late = m_frames[m_at + kFrames - 1 - n * 2];

        sum[0] += (early[0] + late[0]) * kWeights[n];
        sum[1] += (early[1] + late[1]) * kWeights[n];
    }

    return sum;
}

std::array<float, 2> ReverbNetwork::HalfBand::middle() const noexcept {
    return m_frames[m_at + kFrames / 2];
}

// ---- The network ----

ReverbNetwork::ReverbNetwork(std::int32_t type, std::int32_t delay) {
    const Type& table = kTypes[static_cast<std::size_t>(type - 1)];
    const Type numbers = type == kEcho || type == kDelay ? with_delay(table, delay) : table;

    m_ring.assign(numbers.size * kStep, 0.0f);
    m_soften = share(numbers.v_iir);
    m_wall = share(numbers.v_wall);

    // Its volumes and its all-passes.
    for (std::size_t n = 0; n < 4; ++n) {
        m_tap_gains[n] = share(numbers.v_comb[n]);
    }

    for (std::size_t n = 0; n < 2; ++n) {
        m_blurs[n] = numbers.d_apf[n] * kStep;
        m_blur_gains[n] = share(numbers.v_apf[n]);
    }

    // Left, then right.
    for (std::size_t s = 0; s < 2; ++s) {
        const Places& places = s == 0 ? numbers.left : numbers.right;

        m_sides[s] = {
            .first_in = places.m_same * kStep,
            .first_out = places.d_same * kStep,
            .second_in = places.m_diff * kStep,
            .second_out = places.d_diff * kStep,
        };
        std::ranges::transform(places.m_comb, m_sides[s].taps.begin(), [](std::uint16_t at) {
            return at * kStep;
        });
        std::ranges::transform(places.m_apf, m_sides[s].blurs.begin(), [](std::uint16_t at) {
            return at * kStep;
        });
    }
}

void ReverbNetwork::set_feedback(std::int32_t feedback) noexcept {
    // As libsd turns seven bits into sixteen.
    m_wall = share(static_cast<std::int16_t>(std::clamp(feedback, 0, 127) * 258));
}

void ReverbNetwork::feed(float x, std::size_t in, std::size_t out) noexcept {
    // What was written a frame ago.
    const float last = at(in - 1);

    at(in) = limited((x + at(out) * m_wall - last) * m_soften + last);
}

std::array<float, 2> ReverbNetwork::step(const std::array<float, 2>& sent) noexcept {
    std::array<float, 2> heard{};

    // The console takes it upside down: its input volumes are -1.
    for (std::size_t s = 0; s < 2; ++s) {
        feed(-sent[s], m_sides[s].first_in, m_sides[s].first_out);
        feed(-sent[s], m_sides[s].second_in, m_sides[s].second_out);
    }

    // What is heard of the lines, blurred twice.
    for (std::size_t s = 0; s < 2; ++s) {
        float x = 0.0f;

        for (std::size_t n = 0; n < 4; ++n) {
            x += at(m_sides[s].taps[n]) * m_tap_gains[n];
        }

        for (std::size_t n = 0; n < 2; ++n) {
            const std::size_t in = m_sides[s].blurs[n];
            const float before = at(in - m_blurs[n]);

            x = limited(x - before * m_blur_gains[n]);
            at(in) = x;
            x = x * m_blur_gains[n] + before;
        }

        heard[s] = limited(x);
    }

    m_base = m_base + 1 == m_ring.size() ? 0 : m_base + 1;

    return heard;
}

std::array<float, 2> ReverbNetwork::run(const std::array<float, 2>& sent) noexcept {
    m_down.put(sent);
    m_second = !m_second;

    // Every other frame there is nothing to do but to give what is ready.
    if (!m_second) {
        return m_later;
    }

    const std::array<float, 2> outer = m_down.outer();
    const std::array<float, 2> middle = m_down.middle();

    // On the way back every other frame is 0. Now the middle weight, twice a half, is on one that is not;
    m_up.put({});
    const std::array<float, 2> now = m_up.middle();

    // and then the outer ones are, twice as much for the half that is missing.
    m_up.put(step({outer[0] + middle[0] * 0.5f, outer[1] + middle[1] * 0.5f}));
    const std::array<float, 2> between = m_up.outer();

    m_later = {between[0] * 2.0f, between[1] * 2.0f};

    return now;
}

}  // namespace openrac::taunter
