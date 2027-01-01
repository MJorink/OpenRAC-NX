// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The library's 48 voices as the sequencer sees them: what they can be told, and which tone each one
// plays. Whoever makes the sound implements Voices; the sequencer alone starts and stops them, so
// VoiceTable knows whose each is.

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

#include "taunter/api/types.h"
#include "taunter/formats/sound_bank.h"

namespace openrac::taunter {

class LoadedBank;

// The voices of 989snd. Bank sounds alone play on them.
constexpr std::size_t kGameVoices = 48;

// A tone to start.
struct ToneStart {
    const LoadedBank& bank;    // The bank it is of.
    const assets::Tone& tone;  // The tone, which has its sample and envelope there.
    int group = 0;             // Its sound's volume group; a bank may name one there is not.
    float speed =
        1.0f;         // 1 plays its sample at the console's rate; for noise, its changes a frame.
    SoundSpot place;  // Where its sound is.
};

// The voices, told what to do. The mixer thread's alone; nothing here may lock, wait, allocate or
// free. `voice` is below kGameVoices everywhere.
//
// A voice may look at its bank while it is active, and never after: once it has ended, by itself or
// not, the bank may be freed. The sequencer cuts the active ones before a bank goes, and does not know
// of the others.
class Voices {
public:
    virtual ~Voices() = default;

    // Returns whether the voice still sounds, or holds its place: false once its release or its
    // sample is over.
    [[nodiscard]] virtual bool active(std::size_t voice) const noexcept = 0;
    // Starts a tone from its sample's beginning, silent until it has a gain, in place of what the voice
    // played. One without a sample has ended at once.
    virtual void start(std::size_t voice, const ToneStart& start) noexcept = 0;
    // Lets the tone's release begin.
    virtual void release(std::size_t voice) noexcept = 0;
    // Ends the voice at once.
    virtual void cut(std::size_t voice) noexcept = 0;
    // Sets the left and right gain, 0 to 1.
    virtual void set_gain(std::size_t voice, std::array<float, 2> gain) noexcept = 0;
    // Sets the speed, above 0.
    virtual void set_speed(std::size_t voice, float speed) noexcept = 0;

    // Says where its sound is by now, which is heard only where the mix is for more than two loudspeakers.
    virtual void set_place(std::size_t /*voice*/, const SoundSpot& /*place*/) noexcept {}

    // Has the voice hold its place and its envelope, silent, until resume().
    virtual void pause(std::size_t voice) noexcept = 0;
    // Has it go on at `speed` with the gains `gain`.
    virtual void resume(std::size_t voice, std::array<float, 2> gain, float speed) noexcept = 0;
};

// Some of the voices: bit n is voice n.
using VoiceSet = std::uint64_t;

// Calls `body` with the number of each voice in `voices`, the lowest first.
template <typename Body>
void for_each_voice(VoiceSet voices, const Body& body) {
    // Ends when no bit is left.
    for (std::size_t voice = 0; voices != 0; ++voice, voices >>= 1) {
        // The lowest bit is this voice's.
        if ((voices & 1) != 0) {
            body(voice);
        }
    }
}

// What a voice plays: the sound it belongs to and the tone's settings, to work its volume and speed
// out again when the sound's change.
struct VoiceUse {
    std::uint32_t sound = 0;              // The sound's handle; 0 for none.
    std::uint64_t started = 0;            // The script tick it was started at.
    int priority = 0;                     // The tone's: a voice is taken from the lowest first.
    assets::Tone tone;                    // The tone.
    int volume = 0;                       // The tone's volume, a register's value put in.
    int pan = 0;                          // The tone's pan, the same.
    std::array<std::int16_t, 2> sides{};  // Its two volumes, before the group's.
};

// Which sound has which voice. The voices it is about outlive it; the mixer thread's alone.
class VoiceTable {
public:
    // A table of `voices`, none in use.
    explicit VoiceTable(Voices& voices) noexcept : m_voices(voices) {}

    // Returns the voices.
    [[nodiscard]] Voices& voices() const noexcept { return m_voices; }

    // Returns the voices that still sound for `sound`; not one that another has taken over.
    [[nodiscard]] VoiceSet of(std::uint32_t sound) const noexcept;
    // Returns the voice a new tone of `priority` gets: a free one, else the one of the lowest
    // priority not above it, the oldest first. None when every voice plays something higher.
    [[nodiscard]] std::optional<std::size_t> choose(int priority) const noexcept;

    // Returns what `voice` plays, or played last.
    [[nodiscard]] VoiceUse& use(std::size_t voice) noexcept { return m_uses[voice]; }

    // Ends every voice of `sound` at once, and frees them.
    void cut(std::uint32_t sound) noexcept;
    // Ends every voice there is.
    void cut_all() noexcept;

private:
    Voices& m_voices;                            // The mixer's; they outlive this.
    std::array<VoiceUse, kGameVoices> m_uses{};  // By voice.
};

}  // namespace openrac::taunter
