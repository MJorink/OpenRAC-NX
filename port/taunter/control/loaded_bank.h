// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// A sound bank as the game loaded it: its file, for save states, what is in it, and its tones' samples
// and envelopes, decoded on the thread that loads it. The registry reads it to answer the game while the
// mixer plays from it, so nothing that both use changes once it is lent.

#pragma once

#include <cstdint>
#include <map>
#include <span>
#include <vector>

#include "taunter/control/lent_objects.h"
#include "taunter/dsp/envelope.h"
#include "taunter/dsp/sample.h"
#include "taunter/formats/sound_bank.h"

namespace openrac::audio {
class SoundReplacements;
}

namespace openrac::taunter {

// One loaded bank. Owned by LentObjects once the registry has it.
class LoadedBank final : public LentObject {
public:
    // Reads the bank file `file`, puts the sounds `packs` has for it in place of its own, and decodes
    // its samples. Throws assets::AssetError when it is no bank. A pack's file that cannot be used leaves
    // the bank's own sound, with a line in the log.
    explicit LoadedBank(
        std::span<const std::uint8_t> file, const audio::SoundReplacements* packs = nullptr
    );

    // Returns the file's own bytes: a save state has the game's bank, whatever pack is on.
    [[nodiscard]] std::span<const std::uint8_t> file() const { return m_file; }

    // Returns what is in it, but for the ADPCM, which is decoded and gone.
    [[nodiscard]] const assets::SoundBank& contents() const { return m_contents; }

    // Returns a number for each grain, 0 at first: a grain that picks one of several remembers its
    // last pick there, for every play of the sound. The mixer thread's alone.
    [[nodiscard]] std::span<std::int16_t> picks() { return m_picks; }

    // Returns the sample of `tone`, a tone of this bank; null when there is none where it says.
    [[nodiscard]] const Sample* sample(const assets::Tone& tone) const noexcept;
    // Returns the envelope of `tone`, a tone of this bank.
    [[nodiscard]] const EnvelopeShape& envelope(const assets::Tone& tone) const noexcept;

private:
    assets::SoundBank m_contents;                        // The file, read.
    std::vector<std::uint8_t> m_file;                    // The file, for a save state.
    std::vector<std::int16_t> m_picks;                   // By grain; the mixer thread's.
    std::map<std::uint32_t, Sample> m_samples;           // By where they are in the bank's ADPCM.
    std::map<std::uint32_t, EnvelopeShape> m_envelopes;  // By their two fields, the second on top.
};

}  // namespace openrac::taunter
