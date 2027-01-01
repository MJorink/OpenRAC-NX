// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Loads the game's banks: from its memory or from the disc, with the sounds of the packs
// in the mods folder in place of their own. All of it is done on the thread that asks, the game's: the
// bank is whole and decoded when it is handed on.

#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <vector>

#include "taunter/api/types.h"
#include "taunter/control/loaded_bank.h"
#include "taunter/library/sound_replacements.h"
#include "taunter/streams/track.h"

namespace openrac::taunter {

// Loads banks. The game thread's alone.
//
// It reads the mods folder at its first bank, and again when that has changed (Host::mods_generation): a
// pack switched on or off counts from the next bank on, and a bank that is loaded stays as it is.
class BankLoader {
public:
    // Loads for the program `host` describes.
    explicit BankLoader(const Host& host) : m_host(host) {}

    // Loads the bank file at the start of `bytes`, which may go on after it. Returns null, with a warning
    // in the log, when there is none.
    std::unique_ptr<LoadedBank> load(std::span<const std::uint8_t> bytes);
    // Loads the bank file `offset` bytes past `sector` of the disc. Returns null as load() does, and
    // without a word when there is no disc.
    std::unique_ptr<LoadedBank> load_from_disc(std::uint32_t sector, std::uint32_t offset);
    // Returns whether load(), and load_from_disc(), would find a bank: it is read, and neither decoded nor kept.
    [[nodiscard]] static bool has_bank(std::span<const std::uint8_t> bytes);
    [[nodiscard]] bool has_bank_on_disc(std::uint32_t sector, std::uint32_t offset) const;
    // Returns what the recording at `sector` of the disc is: its own header's numbers, or, with a line in
    // the log, those of the file a pack has in its place.
    TrackFile find_recording(std::uint32_t sector);

private:
    // Returns the bank file `offset` bytes past `sector` of the disc, or nothing, with a warning when there is a disc.
    [[nodiscard]] std::vector<std::uint8_t> read_file(
        std::uint32_t sector, std::uint32_t offset
    ) const;
    // Returns the packs' sounds in the mods folder as it is now.
    const audio::SoundReplacements& packs();

    Host m_host;                       // The disc and the mods folder.
    audio::SoundReplacements m_packs;  // The packs' sounds, as last read.
    // The generation of the mods folder they were read for; none before the first time.
    std::optional<unsigned> m_packs_generation;
};

}  // namespace openrac::taunter
