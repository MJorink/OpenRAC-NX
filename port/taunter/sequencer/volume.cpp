// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The arithmetic volume.h promises. The names of the numbers are the library's scales: 127 is a full
// volume of a sound or a tone, 0x7FFE of a side.

#include "taunter/sequencer/volume.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace openrac::taunter {
namespace {

// The largest value of the pan curve.
constexpr int kCurveTop = 0x3FFF;

// Returns the two sides' share, 0 to kCurveTop, at `angle` from 0, all of the first, to 180, all of
// the second. The library has a table of these; they are worked out here. Without `squares_pan` each is the
// root of that, for gain_of() to square.
std::array<int, 2> curve(int angle, bool squares_pan) noexcept {
    const double radians = angle * 0.5 * std::numbers::pi / 180.0;
    const double first = std::max(std::cos(radians), 0.0);
    const double second = std::max(std::sin(radians), 0.0);

    return {
        static_cast<int>(kCurveTop * (squares_pan ? first : std::sqrt(first))),
        static_cast<int>(kCurveTop * (squares_pan ? second : std::sqrt(second))),
    };
}

// Returns one side's gain in a group at `group`.
float gain_of(std::int16_t side, std::int32_t group) noexcept {
    const std::int32_t volume = std::min<std::int32_t>(side, 0x7FFE) * group / kFullVolume;
    // Squared, with its sign kept.
    const std::int32_t squared = volume * volume / 0x7FFE * (volume < 0 ? -1 : 1);

    return static_cast<float>(static_cast<std::int16_t>(squared)) / 32768.0f;
}

std::array<std::int16_t, 2> scaled_sides(int volume, int pan, bool squares_pan) noexcept {
    if (volume == 0) {
        return {0, 0};
    }

    // The curve begins a quarter turn to the left of straight ahead, and comes back behind.
    const int from_left = wrap_degrees(pan + 90);
    const bool behind = from_left >= 180;
    const std::array<int, 2> share = curve(behind ? from_left - 180 : from_left, squares_pan);
    const auto first = static_cast<std::int16_t>(share[0] * volume / kCurveTop);
    const auto second = static_cast<std::int16_t>(share[1] * volume / kCurveTop);

    return behind ? std::array{second, first} : std::array{first, second};
}

}  // namespace

int wrap_degrees(int pan) noexcept {
    pan %= 360;

    return pan < 0 ? pan + 360 : pan;
}

int narrowed(int pan, std::int32_t volume) noexcept {
    // The library's own numbers, in all three games.
    constexpr std::int32_t kPoint = 170;
    constexpr std::int32_t kWide = 854;

    // All or nothing.
    if (volume >= kWide) {
        return pan;
    }

    if (volume <= kPoint) {
        return 0;
    }

    const std::int32_t share = volume - kPoint;

    // Towards straight ahead, on the side it is on.
    return pan <= 180 ? pan * share / (kWide - kPoint)
                      : 360 - (360 - pan) * share / (kWide - kPoint);
}

std::array<std::int16_t, 2> sides_of(
    const Place& sound, const Place& tone, bool squares_pan
) noexcept {
    // Both volumes of 127 are 0x7FFE, which is 258 * 127; less is cut off to a whole number.
    return scaled_sides(258 * sound.volume * tone.volume / 127, sound.pan + tone.pan, squares_pan);
}

// The third library rounds after each multiplication, before placing the tone on the pan curve.
std::array<std::int16_t, 2> separate_sides(
    int asked, int own, int lfo, const Place& tone, bool mono, bool squares_every
) noexcept {
    int waves = std::clamp(127 + lfo, 0, 127);
    int wanted = std::clamp(asked, 0, kFullVolume) * 127 >> 10;

    if (squares_every) {
        waves = waves * waves / 127;
        wanted = wanted * wanted / 127;
    }

    int volume = own * own / 127 * 258;

    volume = volume * (tone.volume * tone.volume / 127) / 127;
    volume = volume * waves / 127;
    volume = std::min(volume * wanted / 127, 0x7FFE);

    if (mono) {
        const auto whole = static_cast<std::int16_t>(volume);

        return {whole, whole};
    }

    return scaled_sides(volume, tone.pan, true);
}

// Constant-power pan of one recording.
std::array<float, 2> pan_gains(int pan) noexcept {
    // Use the library rule's exact centre gain for an unturned recording.
    if (pan == 0) {
        constexpr float kMiddle = std::numbers::sqrt2_v<float> / 2.0f;

        return {kMiddle, kMiddle};
    }

    const auto sides = scaled_sides(kCurveTop, pan, true);

    return {static_cast<float>(sides[0]) / kCurveTop, static_cast<float>(sides[1]) / kCurveTop};
}

std::array<std::int16_t, 2> both_sides_of(int sound_volume, int tone_volume) noexcept {
    const auto side = static_cast<std::int16_t>(258 * sound_volume * tone_volume / 127);

    return {side, side};
}

std::array<float, 2> gains_of(
    const std::array<std::int16_t, 2>& sides, std::int32_t group
) noexcept {
    return {gain_of(sides[0], group), gain_of(sides[1], group)};
}

}  // namespace openrac::taunter
