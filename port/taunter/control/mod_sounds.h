// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The mods' own sounds in the engine: what the mods loaded, and which of it plays.

#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

#include "taunter/api/effects.h"
#include "taunter/api/engine.h"
#include "taunter/control/game_calls.h"
#include "taunter/dsp/sample.h"
#include "taunter/effects/effect_rack.h"
#include "taunter/mix/port_board.h"

namespace openrac::taunter {

// The mods' voices at once: what their interface promises (OPENRAC_SOUND_VOICES_MAX).
constexpr std::size_t kModVoices = 16;

// The sounds. The game's thread's alone, as the mods' interface has it: a call from another does nothing and
// answers as for no sound. What is loaded is kept until the engine goes, after its mixer.
class EngineModSounds final : public ModSounds {
public:
    // Plays on `board`, with `effects` for those that have one; all are the engine's.
    EngineModSounds(PortBoard& board, GameCalls& calls, EffectRack& effects)
        : m_board(board),
          m_calls(calls),
          m_rack(effects) {}

    int add(std::span<const std::int16_t> samples, int channels, std::uint32_t rate) override;
    std::uint32_t play(int sound, float volume, float pitch, bool loop) override;
    std::uint32_t play_at(
        int sound, const SoundParts& parts, const SoundSpot& spot, float gain
    ) override;
    bool place(std::uint32_t voice, const SoundSpot& spot, float gain) override;
    bool set_effect(std::uint32_t voice, int effect, float amount) override;
    bool set(std::uint32_t voice, float volume, float pitch) override;
    void stop(std::uint32_t voice) override;

    // Starts those that play_at() has asked for since the last tick.
    void ticked();
    // Returns the effects their voices have.
    [[nodiscard]] EffectSet effects() const;

private:
    // A sound a mod loaded.
    struct Loaded {
        std::unique_ptr<Sample> once;  // As it plays once.
        std::unique_ptr<Sample>
            looped;          // As it plays again and again; made when that is first asked for.
        float speed = 1.0f;  // Its own speed.
    };

    // One that plays.
    struct Voice {
        std::uint32_t handle = 0;       // The mod's.
        PortSound sound;                // The board's; none for one that waits for the tick.
        const Sample* waits = nullptr;  // What it is to play then; null once it does.
        float own_speed = 1.0f;         // The sound's own speed.
        PortAsk ask;                    // How it plays.
    };

    // Returns sound `sound`, whole or to be looped, if a mod may play it now and there is a voice for it; else null.
    const Sample* wanted(int sound, bool loop);
    // Keeps a new voice that plays by `ask`. Returns its handle.
    std::uint32_t keep(
        const PortSound& sound, const Sample* waits, float own_speed, const PortAsk& ask
    );
    // Tells the board how `voice` plays by now, if it does.
    void tell(const Voice& voice);

    // Returns the voice `handle`, or null; those that are over are forgotten first.
    Voice* find(std::uint32_t handle);

    PortBoard& m_board;            // The engine's.
    GameCalls& m_calls;            // The engine's.
    EffectRack& m_rack;            // The engine's.
    std::vector<Loaded> m_sounds;  // By number.
    std::vector<Voice> m_voices;   // What plays, or is to.
    std::uint32_t m_next = 1;      // The next voice's handle.
};

}  // namespace openrac::taunter
