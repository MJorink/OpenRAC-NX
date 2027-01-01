// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The effects in their places in the mix. The rack makes an effect on the game's thread when it is first wanted, since
// the mixer thread may not, keeps it, and runs those that are on. One that is off is not called at all, so that the mix is then
// what it would be without it, bit for bit.

#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>

#include "taunter/api/effects.h"
#include "taunter/api/types.h"
#include "taunter/dsp/ramp.h"
#include "taunter/effects/effect.h"

namespace openrac::taunter {

// The channels of a rack. The sounds come first, however many it is for; these follow them.
constexpr std::size_t kMusicChannel = 0;
constexpr std::size_t kWorldChannel = 1;
// The whole as pairs of sides: the front ones, and those of the other loudspeakers.
constexpr std::size_t kWorldPairs = 4;
constexpr std::size_t kSharedChannels = kWorldChannel + kWorldPairs;

// The rack. Making it, make(), set_on() and set_world() are the game thread's; the rest is the mixer's, and neither
// locks, waits, allocates, frees nor throws.
//
// Neither copyable nor movable.
class EffectRack {
public:
    // The most rows.
    static constexpr std::size_t kMostEffects = 32;

    // Has the effects of `rows`, kMostEffects at most, for `sounds` sounds at once; those that are not for the voice
    // chat are left out when it is for that (`chat`). `rows` outlive it.
    EffectRack(std::span<const EffectRow> rows, std::size_t sounds, bool chat);
    EffectRack(const EffectRack&) = delete;
    EffectRack& operator=(const EffectRack&) = delete;

    // Makes those of `effects` that are not there yet.
    void make(EffectSet effects);
    // Has those of `effects` on from now, and the others off. Either is eased.
    void set_on(EffectSet effects);

    // Returns those that are to be on.
    [[nodiscard]] EffectSet on() const noexcept { return m_wanted.load(std::memory_order_relaxed); }

    // Says what the world is like.
    void set_world(const SoundWorld& world) noexcept;

    // Begins the next `frames` frames.
    void begin(std::size_t frames) noexcept;

    // Returns whether any effect does something at `place`. When not, the calls for that place are none.
    [[nodiscard]] bool at(EffectPlace place) const noexcept {
        return m_places[static_cast<std::size_t>(place)] != 0;
    }

    // Notes that another sound is on `sound` from here.
    void start(std::size_t sound) noexcept;
    // Changes the next frames of sound `sound`, interleaved stereo, which is one of `kind` and at `spot`; its `last`
    // ones when it is cut or paused, which the caller fades.
    void sound(
        std::size_t sound,
        SoundKind kind,
        const SoundSpot& spot,
        std::span<float> frames,
        bool last = false
    ) noexcept;
    // Has effect `effect`, one for sounds, change the sound's next frames by `amount`, 0 to 1, whether the player has
    // it on or not; its `last` ones as for sound(). Without frames it only begins.
    void one(
        std::size_t sound, std::size_t effect, float amount, std::span<float> frames, bool last
    ) noexcept;
    // Adds to `out`, interleaved stereo, what the effects on the sounds have of their own. Once for each begin().
    void finish_sounds(std::span<float> out) noexcept;

    // Changes the next frames of the music; `speech` is what is said meanwhile, or empty, and `down` EffectBlock's.
    void music(
        std::span<float> frames, std::span<const float> speech, const std::array<float, 2>& down
    ) noexcept;
    // Changes the next frames of everything: `front`, interleaved stereo, and `around`, a sample for each of the
    // other loudspeakers in every frame.
    void world(std::span<float> front, std::span<float> around) noexcept;

    // Goes on after a hold: what the effects have of their own comes up from silence.
    void go_on() noexcept;

private:
    // An effect, and what became of it.
    struct Slot {
        const EffectRow* row = nullptr;      // Its row.
        std::unique_ptr<Effect> owned;       // It. The game thread's, as long as it is not made(),
        std::atomic<Effect*> made{nullptr};  // from where the mixer has it. Atomic.
        Effect* effect = nullptr;            // The mixer's: the same, null until it saw that.
        std::int32_t left = 0;               // The frames it is run for at least.
        bool on = false;                     // Whether it is to be on.
    };

    // Changes the frames of `block`, one of a shared channel, by every effect at `place`; how much of it is the row's.
    void shared(EffectPlace place, EffectBlock block) noexcept;

    // Returns those there are.
    [[nodiscard]] std::span<Slot> slots() noexcept { return std::span(m_slots).first(m_count); }

    std::array<Slot, kMostEffects> m_slots;  // By row.
    std::size_t m_count;                     // How many rows there are.
    bool m_chat;                             // Whether it is for the voice chat.
    std::size_t m_sounds;                    // The sounds there is room for.
    std::array<EffectSet, 3> m_places{};     // Those that run now, by EffectPlace.
    SoundWorld m_world;                      // What the world is like in these frames.
    Ramp m_level;                            // Up from 0 after a hold.
    std::atomic<EffectSet> m_wanted;         // set_on()'s. Atomic, as those of set_world().
    std::atomic<bool> m_underwater{false};
    std::atomic<float> m_stun{0.0f};
    std::atomic<float> m_closed{0.0f};
    std::atomic<float> m_size{0.0f};
};

}  // namespace openrac::taunter
