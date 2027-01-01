// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The panner (panner.h).

#include "taunter/spatial/panner.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <span>

#include "taunter/spatial/hrtf.h"

namespace openrac::taunter {
namespace {

// The voice chat's distances since it exists (docs/port/MP_VOICE.md): full up to 8 units, and beyond by the
// distance's inverse, down to 0.16.
constexpr float kNear = 8.0f;
constexpr float kLeast = 0.16f;
// The least a loudspeaker has of a sound that is all on the other side.
constexpr float kOtherSide = 0.2f;
// The soft cut behind the listener: a step of one pole at about 3 kHz, all of it straight behind.
constexpr float kCut = 0.32f;
// A whole turn.
constexpr float kTurn = 2.0f * std::numbers::pi_v<float>;

// A loudspeaker: its channel, and where it stands, in turns to the left.
struct Speaker {
    std::size_t channel;
    float turn;
};

// Those of 5.1 and of 7.1 (ITU-R BS.775 and BS.2051), from the centre to the left.
constexpr std::array<Speaker, 5> kSpeakers51{
    {{2, 0.0f},
     {0, 30.0f / 360.0f},
     {4, 110.0f / 360.0f},
     {5, 250.0f / 360.0f},
     {1, 330.0f / 360.0f}}
};
constexpr std::array<Speaker, 7> kSpeakers71{
    {{2, 0.0f},
     {0, 30.0f / 360.0f},
     {6, 90.0f / 360.0f},
     {4, 150.0f / 360.0f},
     {5, 210.0f / 360.0f},
     {7, 270.0f / 360.0f},
     {1, 330.0f / 360.0f}}
};

// Adds `power` to the feeds of `ring`, evenly spaced but for the loudspeakers', between the two that are next to `turn`,
// 0 to 1 to the left. `pan` has powers yet, no gains.
void add_between(std::span<const Speaker> ring, float turn, float power, Pan& pan) noexcept {
    // The last one it is past; before the first that is the last of all.
    std::size_t before = ring.size() - 1;

    for (std::size_t n = 0; n < ring.size() && ring[n].turn <= turn; ++n) {
        before = n;
    }

    const Speaker& from = ring[before];
    const Speaker& to = ring[(before + 1) % ring.size()];
    const float wide = to.turn > from.turn ? to.turn - from.turn : to.turn + 1.0f - from.turn;
    const float past = turn >= from.turn ? turn - from.turn : turn + 1.0f - from.turn;
    const float far = std::clamp(past / wide, 0.0f, 1.0f);
    const float share = std::sin(far * kTurn / 4.0f);

    pan.gain[from.channel] += power * (1.0f - share * share);
    pan.gain[to.channel] += power * share * share;
}

// Makes the powers in `pan` gains.
void to_gains(Pan& pan) noexcept {
    for (float& gain : pan.gain) {
        gain = std::sqrt(gain * kPlacedPower);
    }
}

// Returns the share among loudspeakers. They all stand at the ears' height, so what is above or below comes from all
// of them, the more so the higher it is.
Pan pan_speakers(Layout layout, float turn, float height) noexcept {
    const std::span<const Speaker> ring = layout == Layout::Surround71
                                              ? std::span<const Speaker>(kSpeakers71)
                                              : std::span<const Speaker>(kSpeakers51);
    const float level = std::cos(height * kTurn);
    Pan pan;

    add_between(ring, turn < 0.0f ? turn + 1.0f : turn, level * level, pan);

    for (const Speaker& speaker : ring) {
        pan.gain[speaker.channel] += (1.0f - level * level) / static_cast<float>(ring.size());
    }

    to_gains(pan);

    return pan;
}

// Returns the ring of `Count` directions from feed `first` on, the first of them `turn` to the left.
template <std::size_t Count>
constexpr std::array<Speaker, Count> make_ring(std::size_t first, float turn) {
    std::array<Speaker, Count> ring{};

    for (std::size_t n = 0; n < Count; ++n) {
        ring[n] = {first + n, turn + static_cast<float>(n) / static_cast<float>(Count)};
    }

    return ring;
}

// The filters' directions (hrtf.h).
constexpr auto kLevelRing = make_ring<kHrtfRing>(kFrontFeeds, 0.0f);
constexpr auto kUpperRing = make_ring<kHrtfOthers>(kFrontFeeds + kHrtfRing, 0.125f);
constexpr auto kLowerRing = make_ring<kHrtfOthers>(kFrontFeeds + kHrtfRing + kHrtfOthers, 0.125f);

// Returns the share among the filters' directions: between the level ring and the one 45 degrees above or below, and
// past that from all of that one's, the more so the steeper.
Pan pan_directions(float turn, float height) noexcept {
    const std::span<const Speaker> ring = height > 0.0f ? kUpperRing : kLowerRing;
    const float eighths = std::abs(height) * 8.0f;
    const float share = std::sin(std::min(eighths, 1.0f) * kTurn / 4.0f);
    const float steep = std::clamp(eighths - 1.0f, 0.0f, 1.0f);
    const float above = share * share;
    const float around = turn < 0.0f ? turn + 1.0f : turn;
    Pan pan;

    add_between(kLevelRing, around, 1.0f - above, pan);
    add_between(ring, around, above * (1.0f - steep), pan);

    for (const Speaker& direction : ring) {
        pan.gain[direction.channel] += above * steep / static_cast<float>(ring.size());
    }

    to_gains(pan);

    return pan;
}

}  // namespace

float distance_gain(float distance) noexcept {
    return std::max(kNear / std::max(distance, kNear), kLeast);
}

Pan pan_here(Layout layout, const Direction& direction) noexcept {
    const auto& [right, up, front] = direction;
    const float length = std::sqrt(right * right + up * up + front * front);

    // On top of the listener: from in front.
    if (!(length > 0.0f)) {
        return pan_here(layout, {0.0f, 0.0f, 1.0f});
    }

    if (layout == Layout::Stereo) {
        const float side = right / length;

        return {
            .gain =
                {std::max((1.0f - side) / 2.0f, kOtherSide),
                 std::max((1.0f + side) / 2.0f, kOtherSide)},
            .dull = std::max(-front / length, 0.0f),
        };
    }

    // To the left, as the filters are counted, and how far up.
    const float turn = std::atan2(-right, front) / kTurn;
    const float height = std::asin(std::clamp(up / length, -1.0f, 1.0f)) / kTurn;

    return layout == Layout::Headphones ? pan_directions(turn, height)
                                        : pan_speakers(layout, turn, height);
}

Pan pan(Layout layout, const SoundSpot& place) noexcept {
    // As a radio: in the middle, as it is.
    if (!place.placed) {
        return {.gain = {1.0f, 1.0f}};
    }

    const auto& [right, up, front] = place.direction;
    const float level = distance_gain(std::sqrt(right * right + up * up + front * front));

    // In the middle too, but as loud as from where it is.
    if (place.centred) {
        return {.gain = {0.5f * level, 0.5f * level}};
    }

    Pan pan = pan_here(layout, place.direction);

    for (float& gain : pan.gain) {
        gain *= level * (1.0f - place.radio);
    }

    // The rest of it is a radio.
    for (std::size_t side = 0; side < kFrontFeeds; ++side) {
        pan.gain[side] += place.radio;
    }

    pan.dull *= 1.0f - place.radio;

    return pan;
}

void PlacedSound::begin(const Pan& pan) noexcept {
    go_to(pan, 0);
    m_low = 0.0f;
}

void PlacedSound::go_to(const Pan& pan, std::int32_t frames) noexcept {
    // Each by itself.
    for (std::size_t n = 0; n < kMostFeeds; ++n) {
        m_gains[n].go_to(pan.gain[n], frames);
    }

    m_dull.go_to(pan.dull, frames);
}

void PlacedSound::add_to(std::span<float> mono, Feeds& feeds) noexcept {
    // In front it stays as it is, bit for bit.
    if (m_dull.still() && m_dull.now() == 0.0f) {
        m_low = mono.empty() ? m_low : mono.back();
    } else {
        // Frame by frame, from the sound to what is left of it.
        for (float& sample : mono) {
            m_low += (sample - m_low) * kCut;
            sample += (m_low - sample) * m_dull.next();
        }
    }

    // Those that have some of it.
    for (std::size_t n = 0; n < kMostFeeds; ++n) {
        // Silent, and to stay so.
        if (m_gains[n].still() && m_gains[n].now() == 0.0f) {
            continue;
        }

        const std::span<float> out = feeds.use(n);

        for (std::size_t frame = 0; frame < mono.size(); ++frame) {
            out[frame] += mono[frame] * m_gains[n].next();
        }
    }
}

}  // namespace openrac::taunter
