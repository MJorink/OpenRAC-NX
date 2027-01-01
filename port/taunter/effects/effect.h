// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// An effect: a block that changes some of what is heard, by what the game says of the world. A new one is a file
// next to this one, a row in effect_table.cpp and a test in tests/taunter/effect_table.cpp; its settings, its place in
// the menu and its way into the mix come from the row (effect_rack.h).

#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>

#include "taunter/api/effects.h"
#include "taunter/api/types.h"
#include "taunter/dsp/ramp.h"
#include "taunter/mix/bus.h"

namespace openrac::taunter {

// The most frames an effect is given at once: a mix, or what is left of a sound that is cut.
constexpr std::size_t kMostEffectFrames =
    std::max(kMostFrames, static_cast<std::size_t>(kPauseFade));

// Where in the mix an effect is.
enum class EffectPlace : std::uint8_t {
    Sounds,  // On each sound by itself: the game's, a mod's, another player's voice.
    Music,   // On the music's bus.
    World,   // On all together but the port's menu and the voice chat.
};

// Whose sound it is.
enum class SoundKind : std::uint8_t {
    Game,   // The game's.
    Voice,  // Another player's voice.
};

// What is known of one sound, for an effect to say how much of it that gets.
struct SoundFacts {
    SoundKind kind = SoundKind::Game;  // Whose it is.
    const SoundSpot& spot;             // Where it is.
    const SoundWorld& world;           // What the game says of the world.
};

// Some frames of one channel, which is one sound, or one of the two sides of the whole.
struct EffectBlock {
    std::span<float> samples;  // Interleaved stereo; the effect changes them in place.
    std::size_t channel = 0;   // Which channel, below EffectContext::channels.
    float amount = 0.0f;       // How much of the effect it is to have, 0 to 1. The effect eases it.
    // For the music: what is said meanwhile, as long; empty for silence.
    std::span<const float> speech{};
    // For the music: how far down the console's library has it already, 1 for not at all, from the first frame in a line
    // to the last.
    std::array<float, 2> down{1.0f, 1.0f};
    // The channel ends with them: the caller fades them, and what an effect keeps of them has to fade as well.
    bool last = false;
};

// What an effect is made for.
struct EffectContext {
    std::size_t channels = 0;  // It keeps its state by channel, below this.
};

// One effect. prepare() is the game thread's and may allocate; the rest is the mixer thread's, and neither locks,
// waits, allocates, frees nor throws.
class Effect {
public:
    virtual ~Effect() = default;

    // Makes room for `context`. Called once, before anything else.
    virtual void prepare(const EffectContext& context) = 0;

    // Says what the world is like by now. An effect that takes something from it eases it.
    virtual void set(const SoundWorld& /*world*/) noexcept {}

    // Notes that something else is on `channel` from here: what it remembers of it is gone, and the next
    // process() has its amount at once.
    virtual void start(std::size_t channel) noexcept = 0;
    // Changes the next frames of a channel. At an amount of 0, once it is there, they stay as they are, bit for bit.
    virtual void process(const EffectBlock& block) noexcept = 0;

    // Adds the next frames of what it has of its own, as an echo that is still to come, to `out`, interleaved
    // stereo, once for all channels.
    virtual void finish(std::span<float> /*out*/) noexcept {}

    // Returns whether finish() has nothing more to add until something new comes.
    [[nodiscard]] virtual bool resting() const noexcept { return true; }
};

// An effect in the table.
struct EffectRow {
    EffectInfo info;                    // What others know of it.
    std::unique_ptr<Effect> (*make)();  // Makes it.
    EffectPlace place;                  // Where it is.
    float (*amount)(
        const SoundFacts&
    ) noexcept;  // How much of it a sound, or the whole, is to have, 0 to 1.
};

// Returns the rows.
[[nodiscard]] std::span<const EffectRow> effect_rows() noexcept;

}  // namespace openrac::taunter
