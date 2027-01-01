// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// What all scripts share, as the sound library kept it once for the console: the voices, the random
// numbers, the global registers and the groups' volumes. And what a script does to its own voices.

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "taunter/api/types.h"
#include "taunter/control/events.h"
#include "taunter/control/handles.h"
#include "taunter/formats/sound_bank.h"
#include "taunter/sequencer/library_rules.h"
#include "taunter/sequencer/random.h"
#include "taunter/sequencer/script.h"
#include "taunter/sequencer/voices.h"

namespace openrac::taunter {

// What a script asks for that the engine does not do; an Unsupported event's `amount`.
enum class Unsupported : std::uint8_t {
    NoVoice,        // A tone while every voice plays something of a higher priority.
    BankReference,  // A tone of another bank.
    ChildSound,     // A sound started, stopped or gone on with by another.
    PluginMessage,  // A word to the game's own plug-in.
    EndlessGrains,  // A script that would run grains for ever without time passing.
};

// The kinds there are.
constexpr std::size_t kUnsupportedKinds = 5;

// What a script can do to others: the sounds it starts, and itself. The sequencer's, which has them
// all.
class Family {
public:
    virtual ~Family() = default;

    // Starts a child of `parent` as `params` say, unless its limit refuses it.
    virtual void start_child(Script& parent, const assets::ChildSoundParams& params) noexcept = 0;
    // Ends the children of `parent` that play sound number `sound` of its bank.
    virtual void stop_children(const Script& parent, std::int32_t sound) noexcept = 0;
    // Has `script` go on as sound number `sound` of its bank, from that one's first grain.
    virtual void become(Script& script, std::int32_t sound) noexcept = 0;
    // Stops `script` and its children as the game's call does: their voices release, and what
    // follows an OnStopMarker runs.
    virtual void stop(Script& script) noexcept = 0;
    // Bends `script` and its children, as if the game had asked for it.
    virtual void bend(Script& script, std::int32_t bend) noexcept = 0;
};

// What the scripts share, and what is done to one script's voices. The mixer thread's alone: nothing
// here locks, waits, allocates or frees.
class Library {
public:
    // The library as the console starts it, on `voices`. News goes to `events`; `family` has the
    // scripts. All outlive it. `rules` are its version's.
    Library(Voices& voices, EventQueue& events, Family& family, const LibraryRules& rules) noexcept;

    // Returns the scripts.
    [[nodiscard]] Family& family() noexcept { return m_family; }

    // Starts `tone` on a voice of `script`, or counts why it cannot.
    void start_tone(Script& script, const assets::Tone& tone) noexcept;
    // Lets every voice of `script` release.
    void release_voices(const Script& script) noexcept;
    // The same, and mutes them.
    void mute_voices(const Script& script) noexcept;
    // Ends the script: no grain runs any more, and its voices release.
    void finish(Script& script) noexcept;
    // Holds the script and its voices where they are, silent; or lets them go on.
    void pause(Script& script) noexcept;
    void resume(Script& script) noexcept;

    // Works the script's volume and pan out from what is asked and the waves, and gives them to its
    // voices when they changed. A paused script's voices stay silent.
    void apply_volume(Script& script) noexcept;
    // The same for its pitch and bend, changed or not.
    void apply_pitch(Script& script) noexcept;
    // Gives its voices the volume of its group.
    void apply_group_volume(const Script& script) noexcept;
    // Sets the volume of `group`, below kVolumeGroups; its sounds are the caller's to tell.
    void set_group_volume(std::size_t group, std::int32_t volume) noexcept;

    // Sets what the duckers leave of `group`, 0 to 1, over its volume; its sounds are the caller's to tell.
    void set_duck(std::size_t group, float gain) noexcept { m_ducks[group] = gain; }

    // Has the sides of each sound be alike from its next change on, or as its pan says (Sounds::set_mono).
    void set_mono(bool mono) noexcept { m_mono = mono; }

    // Returns where `script` is heard: nowhere in mono.
    [[nodiscard]] SoundSpot spot_of(const Script& script) const noexcept;

    // Sets the global register `number`, below kGlobalRegisters.
    void set_register(std::size_t number, std::int8_t value) noexcept {
        m_registers[number] = value;
    }

    // Returns the register `which` of a script's grains: 0 to 3 its own, below 0 a global one. One
    // there is not is the last there is.
    [[nodiscard]] std::int8_t& reg(Script& script, std::int32_t which) noexcept;
    // Counts something not done for `script`; the first of a kind is an event.
    void unsupported(Unsupported what, const Script& script) noexcept;

    // Returns the voices, and whose each is.
    [[nodiscard]] VoiceTable& voices() noexcept { return m_voices; }

    // Returns the random numbers.
    [[nodiscard]] Random& random() noexcept { return m_random; }

    // Returns how often each kind of Unsupported was met.
    [[nodiscard]] const std::array<std::uint32_t, kUnsupportedKinds>& unsupported_counts() const {
        return m_unsupported;
    }

    // Counts a script tick: the age of the voices started from now on.
    void count_tick() noexcept { ++m_ticks; }

    // Returns the ticks counted.
    [[nodiscard]] std::uint64_t ticks() const noexcept { return m_ticks; }

    // Returns a child's volume or pan that names a register, as register_value() does a tone's: by
    // its size, 127 at most. `scale` as there.
    std::int32_t child_value(
        const Script& script, std::int32_t selector, std::int32_t scale
    ) noexcept;

    // Adds to `sum` what the grains to come depend on: the random numbers and the global registers; and
    // `script`: how far it is, and which voices it has.
    void add_to(Checksum& sum) const noexcept;
    void add_to(Checksum& sum, const Script& script) const noexcept;

    // Puts everything back as the constructor had it. The voices are cut.
    void reset() noexcept;

private:
    // Returns a tone's volume or pan that names a register: -1 to -4 the script's own, -5 a random
    // number, below that a global one. `scale`, unless it is 0, is what 127 stands for.
    std::int32_t register_value(
        const Script& script, std::int32_t selector, std::int32_t scale
    ) noexcept;
    // Returns the two sides of a tone at `volume` and `pan` in `script` as it is now.
    [[nodiscard]] std::array<std::int16_t, 2> sides(
        const Script& script, std::int32_t volume, std::int32_t pan
    ) const noexcept;
    // Returns the speed of `tone` in `script` now; of noise, how fast it changes.
    [[nodiscard]] static float speed_of(const Script& script, const assets::Tone& tone) noexcept;
    // Returns the gains of `sides` in the script's group: its volume, and what the duckers leave of it.
    [[nodiscard]] std::array<float, 2> gains_in_group(
        const Script& script, const std::array<std::int16_t, 2>& sides
    ) const noexcept;

    VoiceTable m_voices;                                           // Whose each voice is.
    EventQueue& m_events;                                          // The engine's.
    Family& m_family;                                              // The scripts.
    const LibraryRules m_rules;                                    // Its version's.
    Random m_random;                                               // One sequence for all scripts.
    std::array<std::int8_t, kGlobalRegisters> m_registers{};       // The global registers.
    bool m_mono = false;                                           // set_mono()'s.
    std::array<std::int32_t, kVolumeGroups> m_group_volumes{};     // By group.
    std::array<float, kVolumeGroups> m_ducks{};                    // set_duck()'s.
    std::uint64_t m_ticks = 0;                                     // The script ticks so far.
    std::array<std::uint32_t, kUnsupportedKinds> m_unsupported{};  // By kind.
};

}  // namespace openrac::taunter
