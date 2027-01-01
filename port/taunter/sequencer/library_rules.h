// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// How loud the console's sound library plays, by its version. Read in the library of each game's disc and measured in
// PCSX2 (docs/taunter/PROGRESS.md, "The console's levels").

#pragma once

#include <numbers>

#include "taunter/api/types.h"

namespace openrac::taunter {

// What an envelope leaves of a recording and of a movie's sound. The library starts their voices with fixed envelope
// fields, 0x000F or 0x080F and 0x1FC0: the decay, at its fastest, takes one step from the full 32,767 before it finds
// that it is at the sustain's level, and the sustain holds what that leaves. So they are 6.02 dB under a tone with the
// same volume.
constexpr float kRecordingEnvelope = 16'383.0f / 32'767.0f;

// What differs. As it stands here it is for a game of which nothing is known.
struct LibraryRules {
    // Whether the pan of a bank's sound is squared as its volumes are (volume.h).
    bool squares_pan = true;
    // Deadlocked squares the tone, sound and master separately. The requested volume is linear.
    bool separate_volumes = false;
    // Besides, whether it squares that one and the waves' too (GameSound::squares_every_volume).
    bool squares_every_volume = false;
    // The gain on every recording, and on a movie's sound.
    float recording = 1.0f;
    float movie = 1.0f;
    // The gain besides on a mono one that the console plays on one voice in the middle (rac2's and rac3's speech): what
    // the pan rule leaves at each side there, for ours goes to both sides whole.
    float one_voice = 1.0f;
};

// Returns the rules of `version`.
constexpr LibraryRules rules_of(LibraryVersion version) noexcept {
    switch (version) {
        case LibraryVersion::First:
            return {
                .recording = kRecordingEnvelope,
                .movie = kRecordingEnvelope,
                .one_voice = 0.5f,
            };
        case LibraryVersion::Second:
            return {
                .squares_pan = false,
                .recording = kRecordingEnvelope,
                .movie = kRecordingEnvelope,
                .one_voice = std::numbers::sqrt2_v<float> / 2.0f,
            };
        case LibraryVersion::Third:
            // Its recordings start with 0x88FF and 0x9FC6, whose first step is too small to hear; its movies as before.
            return {
                .squares_pan = false,
                .separate_volumes = true,
                .movie = kRecordingEnvelope,
                .one_voice = std::numbers::sqrt2_v<float> / 2.0f,
            };
        case LibraryVersion::Unknown:
            break;
    }

    return {};
}

// Returns the rules of `game`: its library's, with what it says of them itself.
constexpr LibraryRules rules_of(const GameSound& game) noexcept {
    LibraryRules rules = rules_of(game.library);

    rules.squares_every_volume = game.squares_every_volume;

    return rules;
}

// Returns the gain on the movies of `game`: the envelope's, and their group's volume, squared as the library does.
constexpr float movie_gain(const GameSound& game) noexcept {
    // It has no part in them.
    if (!game.library_movies) {
        return 1.0f;
    }

    const float volume = static_cast<float>(game.movie_volume) / 0x400;

    return rules_of(game.library).movie * volume * volume;
}

}  // namespace openrac::taunter
