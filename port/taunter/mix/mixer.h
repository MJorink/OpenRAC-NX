// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The one mixer: the library's 48 voices for the game's bank sounds, a pool of the port's own for all
// else, and the buses they are summed on. A sound of the port can never take a voice from the game, since
// the two pools have nothing in common.
//
// The port's voices are shared out among the buses, each its own: so chat cannot leave a movie without a
// voice either. A sound for which its bus has none left is not started, and whoever asks is told; none
// that plays gives way by itself.
//
// Nothing ends or changes with a click: what is cut or paused is still heard for a moment, and a gain gets
// where it goes in a line (dsp/ramp.h).

#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>

#include "taunter/dsp/sample.h"
#include "taunter/dsp/voice.h"
#include "taunter/effects/effect_rack.h"
#include "taunter/mix/bus.h"
#include "taunter/mix/tail_buffer.h"
#include "taunter/sequencer/voices.h"
#include "taunter/spatial/field.h"
#include "taunter/spatial/panner.h"

namespace openrac::taunter {

// The port's voices for each bus, by Bus. START VALUES: the mods' 16 is what the mod interface promises;
// the rest is a guess at twice what is needed. The most recordings at once in the three games is 2
// (docs/taunter/GATE.md, Peaks), a stereo pair being one voice.
constexpr std::array<std::size_t, kBuses> kPortShares{
    2,   // effects: none yet
    4,   // music
    6,   // speech
    2,   // a movie
    8,   // the menu
    16,  // the mods
    10,  // chat
};

// The port's voices: all shares together.
constexpr std::size_t kPortVoices = 48;

// What a sound of the port plays at.
struct PortSettings {
    float speed = 1.0f;                     // Its frames for one of the output's.
    std::array<float, 2> gain{1.0f, 1.0f};  // Left and right, 0 to 1.
    bool placed = false;                    // Whether it is somewhere; if so,
    Direction direction{};                  // where from the listener,
    float reach = 1.0f;                     // and what is left of it at its distance, 0 to 1.
    int effect = -1;                        // A row of the effects for it alone; -1 for none.
    float amount = 0.0f;                    // How much of that, 0 to 1.

    // Whether nothing of it differs.
    bool operator==(const PortSettings&) const = default;
};

// A voice of the port, for whoever started a sound on it: the sound as well as the place. Once that sound
// is over the voice may play another's, and this stands for nothing any more: what is done with it then
// does nothing.
struct PortVoice {
    std::uint32_t place = 0;  // The voice, below kPortVoices.
    std::uint32_t use = 0;    // Which sound on it, counted from 1.
};

// The voices and the buses. The mixer thread's alone: nothing here locks, waits, allocates or frees.
//
// Neither copyable nor movable. It owns no sample: whoever starts one keeps it until its voice has ended.
class Mixer final : public Voices {
public:
    // A mixer whose bank sounds go on the bus `buses` has for their volume group, and that reads every
    // sample with `resampler`.
    explicit Mixer(
        const std::array<Bus, kVolumeGroups>& buses = kUsualBuses,
        const Resampler& resampler = Resampler(Filter::Clean)
    );
    Mixer(const Mixer&) = delete;
    Mixer& operator=(const Mixer&) = delete;

    // ---- The game's voices, for the sequencer ----

    [[nodiscard]] bool active(std::size_t voice) const noexcept override;
    void start(std::size_t voice, const ToneStart& start) noexcept override;
    void release(std::size_t voice) noexcept override;
    void cut(std::size_t voice) noexcept override;
    void set_gain(std::size_t voice, std::array<float, 2> gain) noexcept override;
    void set_speed(std::size_t voice, float speed) noexcept override;
    void set_place(std::size_t voice, const SoundSpot& place) noexcept override;
    void pause(std::size_t voice) noexcept override;
    void resume(std::size_t voice, std::array<float, 2> gain, float speed) noexcept override;

    // ---- The port's ----

    // Starts `sample` on one of the voices of `bus`, at full level from its first frame. Returns the
    // voice; nothing when all of the bus's play.
    std::optional<PortVoice> start_port(
        Bus bus, const Sample& sample, const PortSettings& settings
    ) noexcept;
    // Changes the sound on `voice`; one that is over is left alone, and so is another's in its place.
    void set_port(const PortVoice& voice, const PortSettings& settings) noexcept;
    // Ends it at once, with the same care.
    void cut_port(const PortVoice& voice) noexcept;
    // Returns whether it still plays.
    [[nodiscard]] bool port_active(const PortVoice& voice) const noexcept;

    // ---- The mix ----

    // Returns how many of the game's voices play.
    [[nodiscard]] std::size_t game_voices() const noexcept;

    // Makes the mix for `layout`. In stereo the game's sounds are as the game pans them; else each is as loud as the
    // game has it, and comes from its place.
    void set_layout(Layout layout) noexcept;

    // Returns the layout.
    [[nodiscard]] Layout layout() const noexcept { return m_field->layout(); }

    // Mixes the next `frames` frames, kMostFrames at most, onto the buses and the reverb's send.
    void mix(std::size_t frames) noexcept;
    // The same while the game stands still: only what is left of the sounds before hold(), and the menu's.
    void mix_held(std::size_t frames) noexcept;
    // Has everything that plays fade out from here, and in again when it goes on. The voices stay where
    // they are as long as mix() is not called.
    void hold() noexcept;

    // Ends the hold: mix() is called next.
    void go_on() noexcept {
        m_held = false;
        m_effects.go_on();
    }

    // Returns whether what is cut now is heard for a moment more: not in a hold, which is silent.
    [[nodiscard]] bool leaves() const noexcept { return !m_held; }

    // Adds `frames`, kPauseFade at most, to what is still to come on `bus`, in a line down to silence.
    void leave(Bus bus, std::span<const float> frames) noexcept {
        m_tails[static_cast<std::size_t>(bus)].add(frames);
    }

    // Returns the frames mix() put on `bus`, for its volume and effects.
    [[nodiscard]] BusBuffer& bus(Bus bus) noexcept {
        return m_buses[static_cast<std::size_t>(bus)];
    }

    // Returns the bus of the volume group `group`; the effects' for one there is not.
    [[nodiscard]] Bus group_bus(int group) const noexcept {
        return group >= 0 && group < static_cast<int>(kVolumeGroups)
                   ? m_group_buses[static_cast<std::size_t>(group)]
                   : Bus::Effects;
    }

    // ---- The player's settings. Any thread ----

    // Sets the volume of `bus`, 0 to 1. The reverb gets as much less of it.
    void set_volume(Bus bus, float volume) noexcept {
        // A number by itself.
        m_wanted[static_cast<std::size_t>(bus)].store(volume, std::memory_order_relaxed);
    }

    // Returns it.
    [[nodiscard]] float volume(Bus bus) const noexcept {
        return m_wanted[static_cast<std::size_t>(bus)].load(std::memory_order_relaxed);
    }

    // Reads samples with `filter` from the next frames on, Clean or Original.
    void set_filter(Filter filter) noexcept { set_filters(filter, filter); }

    // The same with `game` for the sounds of the game's banks, and `rest` for recordings and the port's sounds.
    void set_filters(Filter game, Filter rest) noexcept {
        m_wanted_game_filter.store(game, std::memory_order_relaxed);
        m_wanted_filter.store(rest, std::memory_order_relaxed);
    }

    // Returns how recordings and the port's sounds are read.
    [[nodiscard]] const Resampler& resampler() const noexcept { return m_resampler; }

    // Returns the effects.
    [[nodiscard]] EffectRack& effects() noexcept { return m_effects; }

    // Returns the frames for the reverb, once sum() was called: those of the tones flagged for it, which are
    // on their bus too.
    [[nodiscard]] BusBuffer& reverb_send() noexcept { return m_reverb_send; }

    // Writes the sum of all buses at their volumes to `out`, as many frames as were mixed, and that of what
    // they send to the reverb. `around` gets what is for the other loudspeakers, added to it (Field::finish). With an
    // effect on everything the menu is left out, for finish().
    void sum(std::span<float> out, std::span<float> around = {}) noexcept;

    // Says how far down the console's library has the music that is on its bus now, 1 for not at all: from `from` in a
    // line to `to`. An effect that turns the music down too does not add to it.
    void music_is_down(float from, float to) noexcept { m_music_down = {from, to}; }

    // Does the rest once the reverb is in `out`: the effects on everything, and the menu, which has none.
    void finish(std::span<float> out, std::span<float> around = {}) noexcept;

private:
    // Where a voice of the game goes, beside what it plays.
    struct Route {
        Bus bus = Bus::Effects;  // Its volume group's.
        bool reverb = false;     // True when its tone feeds the reverb.
        bool dry = true;         // False when it is heard there alone, or nowhere.
        SoundSpot place;         // Where its sound is.
    };

    // Begins the next `frames` frames of every bus, silent.
    void clear(std::size_t frames) noexcept;
    // Has `resampler` read with the filter `wanted` names.
    void follow(Resampler& resampler, const std::atomic<Filter>& wanted) noexcept;
    // Adds what is still to come of the sounds that were cut.
    void add_tails() noexcept;
    // Leaves the next `frames` frames of `voice` where `route` has them go. The voice does not
    // move.
    void leave_voice(const Voice& voice, const Route& route, std::int32_t frames) noexcept;
    // Returns whether the game's voice `voice` is heard from its place, and not on its bus.
    [[nodiscard]] bool has_place(std::size_t voice) const noexcept;
    // Runs `source`, the game's voice `voice` or a copy, for the next frames, through the effects on sounds, and
    // writes them to `out`, interleaved stereo; the `last` ones of a sound that is cut.
    void run_with_effects(
        Voice& source, std::size_t voice, std::span<float> out, bool last
    ) noexcept;
    // Adds the next frames of the game's voice `voice`, which is not heard from its place, to its bus and its send.
    void mix_game(std::size_t voice, std::size_t frames) noexcept;
    // Adds bus `bus` to `out` at its volume, and what it sends to the reverb's; `around` as in sum().
    void sum_bus(std::size_t bus, std::span<float> out, std::span<float> around) noexcept;
    // Adds the next frames of the port's voice `voice` where it goes, bus `bus` or its place.
    void mix_port(std::size_t voice, std::size_t bus, std::size_t frames) noexcept;
    // Runs `source`, the port's voice `voice` or a copy, for the next frames, through the effect it has, and writes
    // them to `out`, interleaved stereo; the `last` ones of a sound that is cut.
    void run_port(Voice& source, std::size_t voice, std::span<float> out, bool last) noexcept;
    // Leaves the next `frames` frames of the port's voice `voice`, one of `bus`.
    void leave_port(std::size_t voice, Bus bus, std::int32_t frames) noexcept;
    // Has the port's voice `voice` go to its place, within `frames` frames.
    void aim_port(std::size_t voice, std::int32_t frames) noexcept;
    // Has the effects on the music change what is on its bus.
    void change_music() noexcept;
    // Has it go to its place, within `frames` frames.
    void aim(std::size_t voice, std::int32_t frames) noexcept;
    // Runs `source`, the game's voice `voice` or a copy, for as many frames as `mono` has. Adds them to `send`, if it has any, and
    // writes them to `mono` with both sides' power.
    void run_placed(
        Voice& source,
        std::size_t voice,
        std::span<float> mono,
        std::span<float> send,
        bool last = false
    ) noexcept;
    // The same for the game's voice `voice`, on its way.
    void leave_game(std::size_t voice, std::int32_t frames) noexcept;
    // The same for one that has a place.
    void leave_placed(std::size_t voice, std::int32_t frames) noexcept;

    // Adds `frames` to `out`, times `volume` on its way.
    static void add(std::span<const float> frames, Ramp volume, std::span<float> out) noexcept;

    Resampler m_resampler;       // How recordings and the port's sounds are read.
    Resampler m_game_resampler;  // How the sounds of the game's banks are.
    std::array<Resampler, 2> m_filters{
        Resampler(Filter::Clean), Resampler(Filter::Original)
    };  // What it may become: made here, since the mixer thread may not.
    std::atomic<Filter> m_wanted_filter;            // set_filters()'s for the rest. Atomic.
    std::atomic<Filter> m_wanted_game_filter;       // And for the game's sounds. Atomic.
    std::array<Bus, kVolumeGroups> m_group_buses;   // By volume group.
    std::array<Voice, kGameVoices> m_game;          // The library's voices.
    std::array<Route, kGameVoices> m_routes{};      // By voice of m_game.
    std::array<PlacedSound, kGameVoices> m_placed;  // The same: its way to its place.
    std::unique_ptr<Field> m_field =
        std::make_unique<Field>();                         // Where those with one come together.
    std::array<std::uint32_t, kPortVoices> m_port_uses{};  // How many sounds each has played.
    std::array<Voice, kPortVoices> m_port;  // The port's, each bus's share after the last's.
    std::array<PortSettings, kPortVoices> m_port_settings;  // What they were told last.
    std::array<PlacedSound, kPortVoices> m_port_placed;     // Their way to their places.
    std::array<BusBuffer, kBuses> m_buses;                  // By Bus.
    std::array<BusBuffer, kBuses> m_sends;                  // What the reverb gets of each.
    BusBuffer m_reverb_send;                                // And of all together.
    std::array<std::atomic<float>, kBuses> m_wanted;        // Their volumes, as set. Atomic.
    std::array<Ramp, kBuses> m_volumes;                     // As they are, on their way there.
    std::array<TailBuffer, kBuses> m_tails;                 // What is left of cut sounds, by Bus.
    std::array<TailBuffer, kBuses> m_send_tails;            // The same of what the reverb gets.
    bool m_held = false;                                    // From hold() to go_on().
    EffectRack m_effects;                           // The game's voices' channels, then the port's.
    std::array<float, 2> m_music_down{1.0f, 1.0f};  // music_is_down()'s.
    bool m_menu_left = false;                       // Whether sum() left the menu out.
};

}  // namespace openrac::taunter
