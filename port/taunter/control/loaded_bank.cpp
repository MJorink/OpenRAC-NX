// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Reads a bank file and decodes its samples (loaded_bank.h).

#include "taunter/control/loaded_bank.h"

#include <cstddef>
#include <exception>
#include <optional>
#include <utility>

#include "assets/bytes.h"
#include "common/log.h"
#include "taunter/formats/adpcm.h"
#include "taunter/library/bank_replacements.h"
#include "taunter/library/sound_replacements.h"

namespace openrac::taunter {
namespace {

// Returns a tone's two envelope fields as one number.
std::uint32_t envelope_key(const assets::Tone& tone) noexcept {
    return static_cast<std::uint32_t>(tone.adsr2) << 16 | tone.adsr1;
}

// Decodes the sample at byte `at` of the bank's ADPCM. Returns nothing when there is none.
std::optional<Sample> decode(std::span<const std::uint8_t> adpcm, std::size_t at) {
    // A tone may point nowhere: it is silent then, and the bank's others play.
    try {
        const assets::SampleExtent extent = assets::sample_extent(adpcm, at);
        const std::vector<std::int16_t> frames = assets::decode_extent(adpcm, extent);

        // A loop with no start marked begins at the first frame.
        return extent.looped
                   ? Sample(frames, 1, extent.loop_start.value_or(0) * assets::kAdpcmFrameSamples)
                   : Sample(frames);
    } catch (const assets::AssetError&) {
        return std::nullopt;
    }
}

// Puts the sounds `packs` has for `bank` in place of its own.
void put_in(assets::SoundBank& bank, const audio::SoundReplacements& packs) {
    audio::BankReplacements sounds;

    // A bank whose sounds cannot be told apart keeps its own.
    try {
        sounds = packs.bank(bank);
    } catch (const std::exception& e) {
        log::warn("audio mods: a bank left as it is: {}", e.what());
        return;
    }

    // One after the other, as they are in the bank: each appends its sample.
    for (const auto& [sound, sample] : sounds) {
        audio::replace_sound_sample(bank, sound, *sample);
    }

    // Said once a bank, for whoever wonders whether a pack reached this disc's sounds.
    if (!sounds.empty()) {
        log::info("audio mods: {} sounds of this bank replaced", sounds.size());
    }
}

}  // namespace

LoadedBank::LoadedBank(std::span<const std::uint8_t> file, const audio::SoundReplacements* packs)
    : m_contents(assets::parse_sound_bank(file)),
      m_file(file.begin(), file.end()),
      m_picks(m_contents.grains.size(), 0) {
    // The new samples go in before any is decoded.
    if (packs != nullptr) {
        put_in(m_contents, *packs);
    }

    // Every tone's sample and envelope; what several tones share is there once.
    for (const assets::Grain& grain : m_contents.grains) {
        // The others have neither.
        if (!grain.is_tone()) {
            continue;
        }

        const assets::Tone tone = grain.tone();

        // The first tone with it.
        if (!m_samples.contains(tone.sample_offset)) {
            // One that is not there has no entry, and is looked for again: it costs next to nothing.
            if (std::optional<Sample> sample = decode(m_contents.samples, tone.sample_offset)) {
                m_samples.emplace(tone.sample_offset, *std::move(sample));
            }
        }

        m_envelopes.try_emplace(envelope_key(tone), read_envelope(tone.adsr1, tone.adsr2));
    }

    // Decoded, and in the file as well.
    m_contents.samples = {};
}

const Sample* LoadedBank::sample(const assets::Tone& tone) const noexcept {
    const auto it = m_samples.find(tone.sample_offset);

    return it != m_samples.end() ? &it->second : nullptr;
}

const EnvelopeShape& LoadedBank::envelope(const assets::Tone& tone) const noexcept {
    // Every tone of the bank has its entry.
    return m_envelopes.find(envelope_key(tone))->second;
}

}  // namespace openrac::taunter
