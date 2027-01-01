// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Other samples for a bank's sounds, as packs bring them, and how one takes a sound's place.

#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <vector>

#include "taunter/formats/sound_bank.h"

namespace openrac::audio {

// A bank's ADPCM sample chunk, or a replacement sample encoded the same way.
using SampleData = std::shared_ptr<const std::vector<std::uint8_t>>;

// New samples for a bank's sounds, by the sound's number, at the console's rate; their loop flags
// are the encoder's (taunter/formats/adpcm.h). sound_replacements.h finds them.
using BankReplacements = std::map<std::size_t, SampleData>;

// Plays SAMPLE in place of the sound's tones' own, at the console's rate and the tones' other
// settings: every tone where the script picks one or plays them in turn, the first of those that
// start together otherwise, the others silent so that the new sound does not play over itself. A
// tone that loops where SAMPLE does not, or the reverse, stays silent on its own sample.
void replace_sound_sample(
    assets::SoundBank& bank, std::size_t sound, const std::vector<std::uint8_t>& sample
);

}  // namespace openrac::audio
