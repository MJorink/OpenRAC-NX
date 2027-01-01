// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// One bank played as games do it, each sound alone and in crowds, by the core's registry and sequencer: what came of it
// in counts, and every answer and the mix for a record to hold.

#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <random>
#include <set>
#include <span>
#include <string>
#include <vector>

#include "taunter/control/registry.h"
#include "taunter/formats/sound_bank.h"
#include "tests/taunter/record.h"
#include "tests/taunter/stand_in_mixer.h"

namespace openrac::test {

// What playing a bank, or a disc, came to.
struct Tally {
    std::size_t sounds = 0;       // The sounds in the banks.
    std::size_t played = 0;       // The plays that started a sound.
    std::size_t blocks = 0;       // The blocks mixed.
    std::size_t silent = 0;       // The sounds that made no sound at all when played alone.
    std::size_t most_voices = 0;  // The most voices at once.
    std::map<std::string, std::size_t> left_out;  // What was left out, by kind.
    std::map<int, std::size_t> grains;            // The grains in the banks, by type.
    std::set<int> groups;                         // The volume groups they name.

    // Adds another's numbers.
    void add(const Tally& other);
};

// One bank, and what plays it.
class BankPlayer {
public:
    // Loads the bank file at `file`. What it plays goes into `record`, which outlives it.
    BankPlayer(std::span<const std::uint8_t> file, Record& record);

    // Plays every sound alone, as it is and as a game changes it.
    void play_each_alone();
    // Plays many at once, so that they take each other's voices.
    void play_crowds();
    // Returns what it came to.
    Tally tally();

private:
    // Returns a number from 0 to below `end`.
    std::int32_t below(std::uint32_t end) { return static_cast<std::int32_t>(m_random() % end); }

    // Returns made-up numbers as a game sends them, its words for keeping included.
    taunter::SoundParams some_params();
    // Plays sound `sound` with `params`. Returns its handle, or 0.
    std::uint32_t play(std::int32_t sound, const taunter::SoundParams& params);
    // Changes, releases, pauses or lets go on, at random; `handle` is the sound.
    void change(std::uint32_t handle);
    // Releases a sound.
    void stop(std::uint32_t handle);
    // Returns how many voices play.
    std::size_t active_voices();
    // Mixes up to `frames` frames in blocks of any length; less when nothing plays any more. Returns whether anything was heard.
    bool mix(int frames);

    taunter::CommandLanes m_lanes;                    // To m_mixer.
    taunter::EventQueue m_events;                     // From m_mixer.
    StandInMixer m_mixer{m_lanes, m_events};          // What plays.
    taunter::Registry m_registry{m_lanes, m_events};  // Its answers.
    Record& m_record;                                 // Whoever made this has it.
    std::uint32_t m_bank = 0;                         // The bank.
    std::vector<assets::SfxSound> m_sounds;           // Its sounds.
    std::mt19937 m_random{1};                         // The same numbers every run.
    Tally m_tally;                                    // What it came to.
};

}  // namespace openrac::test
