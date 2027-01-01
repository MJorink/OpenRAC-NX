// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// A sound that plays: its script, a list of grains that says what happens when, how far it has come,
// and its settings. And the pool they are in, reserved whole when the engine is made.

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

#include "taunter/control/commands.h"
#include "taunter/formats/sound_bank.h"
#include "taunter/sequencer/lfo.h"

namespace openrac::taunter {

class LoadedBank;

// The sounds other sounds start, at once. The most on a disc is one for each, two deep (rac3).
constexpr std::size_t kMostChildren = 64;
// The sounds the mixer can run at once: as many as the registry starts, so that a sound the game was
// given a handle for always has a place.
constexpr std::size_t kScripts = kMostSounds + kMostChildren;

// The settings of a sound that the game and the waves both move.
struct Settings {
    std::int32_t volume = 0;      // 0x400 is full when asked for; 0 to 127 as it comes out.
    std::int32_t pan = 0;         // In degrees.
    std::int32_t pitch_mod = 0;   // In 1/128 of a semitone.
    std::int32_t pitch_bend = 0;  // -0x8000 to 0x7FFF, over a tone's bend range.
};

// One sound that plays.
struct Script {
    std::uint32_t handle = 0;                 // The game's handle for it.
    std::uint32_t slot = 0;                   // Its bank's place.
    LoadedBank* bank = nullptr;               // Its bank, which goes only after its sounds.
    const assets::SfxSound* sound = nullptr;  // Its record in the bank.
    std::span<const assets::Grain> grains;    // Its script, in the bank.
    int group = 0;                            // Its volume group.
    std::int32_t own_volume = 0;  // Its own volume, 0 to 127: its record's, or a child's.
    std::int32_t own_pan = 0;     // The same for its pan.

    // A sound another one started: that one's handle, and the tick it came. Its own is above every
    // sound's.
    std::uint32_t parent = 0;   // 0 for one the game started.
    std::uint64_t born = 0;     // By Library::ticks().
    std::int32_t children = 0;  // How many it has started itself that are not over.

    std::int32_t next = 0;       // The grain that runs next.
    std::int32_t countdown = 0;  // The ticks until it does.
    bool done = false;           // True once it runs no more grains; its voices may still sound.
    bool paused = false;         // True while its group is paused.
    bool stop_due = false;  // A grain has asked for its stop, which comes when that grain is done.
    bool stopping = false;  // It was stopped: the next stop is the last.
    bool quiet = false;     // It starts no tone any more, whatever its grains say.
    SoundSpot place;        // Where it is.
    bool placed = false;    // True once the game's table said so; before, its pan does.

    bool picking = false;       // True while it runs one of several options (RandPlay, PlayCycle).
    std::uint32_t to_run = 0;   // The grains of the option still to run, while picking.
    std::uint32_t to_skip = 0;  // The grains of the other options after it.

    std::int32_t heard = -1;                 // A local volume override. The game's stays in asked.
    Settings asked;                          // What the game, and the pitch grains, ask for.
    Settings waves;                          // What the waves add.
    Settings now;                            // What comes of both: what its voices play at.
    std::array<std::int8_t, 4> registers{};  // Its own registers, for its grains.
    std::array<Lfo, 4> lfos{};               // Its waves.
};

// The scripts there are, by handle, which is the order they started in and the order they run in: the
// random numbers and the voices they get depend on it.
//
// Neither copyable nor movable. It holds its scripts itself and never allocates; the mixer thread's.
class ScriptPool {
public:
    // Makes every place free.
    ScriptPool() noexcept { clear(); }

    ScriptPool(const ScriptPool&) = delete;
    ScriptPool& operator=(const ScriptPool&) = delete;

    // Returns a new script for `handle`, all its fields as declared; null when every place is taken.
    // The later places in the order move down.
    [[nodiscard]] Script* add(std::uint32_t handle) noexcept;
    // Returns the script of `handle`, or null.
    [[nodiscard]] Script* find(std::uint32_t handle) noexcept;
    // Frees the `n`th script in order; the ones after it move up.
    void remove(std::size_t n) noexcept;
    // Frees every place.
    void clear() noexcept;

    // Returns how many there are.
    [[nodiscard]] std::size_t size() const noexcept { return m_size; }

    // Returns the `n`th in order; `n` is below size().
    [[nodiscard]] Script& operator[](std::size_t n) noexcept { return m_scripts[m_order[n]]; }

    [[nodiscard]] const Script& operator[](std::size_t n) const noexcept {
        return m_scripts[m_order[n]];
    }

private:
    // Returns where in the order `handle` is, or would be.
    [[nodiscard]] std::size_t place_of(std::uint32_t handle) const noexcept;

    std::array<Script, kScripts> m_scripts{};  // The places.
    // The numbers of the places: first those in use, in order, then the free ones.
    std::array<std::uint16_t, kScripts> m_order{};
    std::size_t m_size = 0;  // How many are in use.
};

}  // namespace openrac::taunter
