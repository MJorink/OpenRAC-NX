// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The mixer's half of the voice chat (api/voice_source.h): each voice from its place, on a mix of their own, so
// that the dump file can be written before they are added.

#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <span>

#include "taunter/api/voice_source.h"
#include "taunter/control/spsc_queue.h"
#include "taunter/dsp/ramp.h"
#include "taunter/effects/effect_rack.h"
#include "taunter/spatial/field.h"
#include "taunter/spatial/layout.h"
#include "taunter/spatial/panner.h"

namespace openrac::taunter {

// The voices. ChatSound's calls are the chat's thread's, add_to() is the mixer's.
//
// Neither copyable nor movable; large, so on the heap.
class ChatPlayer final : public ChatSound {
public:
    // The frames a voice has at the start of its thread's turn's end: what is mixed until the next, 10 ms later,
    // and 3 ms in which that may be late. It grows by a step with every gap, to 42 ms, and goes back by one after ten seconds without.
    static constexpr std::int32_t kLeastReserve = 624;
    static constexpr std::int32_t kReserveStep = 240;
    static constexpr std::int32_t kMostReserve = 2'016;
    static constexpr std::int32_t kCalm = 480'000;

    [[nodiscard]] std::size_t wanted(std::size_t voice) const noexcept override;
    [[nodiscard]] std::size_t queued(std::size_t voice) const noexcept override;
    bool push(std::size_t voice, const ChatPart& part) noexcept override;
    void cut(std::size_t voice) noexcept override;

    void set_volume(float volume) noexcept override {
        m_wanted.store(volume, std::memory_order_relaxed);
    }

    // Returns the effects on them.
    [[nodiscard]] EffectRack& effects() noexcept { return m_effects; }

    // Adds the next frames of all voices to `out`, a frame of `layout` after the other, at `volume`.
    void add_to(std::span<float> out, Layout layout, float volume) noexcept;

private:
    // The frames there is room for: the most in reserve, and a little.
    static constexpr std::size_t kRoom = 2'048;

    // A part on its way, whose samples are the next of its voice's.
    struct Part {
        std::uint32_t count;  // How many.
        SoundSpot place;      // ChatPart's.
        float volume;         // The same.
        bool first;           // The same.
    };

    // One voice.
    struct Voice {
        SpscQueue<Part, 32> parts;                  // To the mixer.
        std::array<std::int16_t, kRoom> samples{};  // Theirs, used in turn.
        std::atomic<std::int64_t> pushed{0};        // All frames ever pushed. The chat's, atomic.
        std::atomic<std::uint64_t> cut_parts{
            0
        };  // The parts before which nothing is played. The same.
        std::atomic<std::int64_t> cut_frames{0};  // The frames in them.
        std::atomic<std::int64_t> taken{0};  // The frames played or left out. The mixer's, atomic.
        std::atomic<std::int32_t> reserve{kLeastReserve};  // What wanted() fills up to. The same.

        // The mixer's own.
        std::size_t at = 0;     // The frames taken of the oldest part.
        std::int32_t calm = 0;  // Frames played since the last gap.
        bool plays = false;     // Whether the last quantum had it.
        PlacedSound sound;      // On its way through the panner.
        SoundSpot spot;         // Where it was said to be last.
        Ramp level{0.0f};       // Up when it begins.
        float last = 0.0f;      // Its last frame.
        Ramp left{0.0f};        // How much of that there still is, once it has stopped.
    };

    // Mixes the next `frames` frames of all voices into the field. Returns whether there is anything.
    bool mix(std::size_t frames, Layout layout) noexcept;
    // Leaves out what cut() says.
    static void leave_out(Voice& voice) noexcept;
    // Has `voice` begin at `there`; after a `gap` it goes on there.
    static void begin(Voice& voice, const Pan& there, bool gap) noexcept;
    // Writes the next frames of `voice` to `mono`, on their way to each part's place in `layout`. Returns how
    // many there were.
    static std::size_t read(Voice& voice, std::span<float> mono, Layout layout) noexcept;
    // Has the effects change the next frames of voice `voice`.
    void change(std::size_t voice, std::span<float> mono) noexcept;
    // Adds what the effects have of their own to the field.
    void add_own() noexcept;
    // Notes that `voice` has no more frames.
    static void stop(Voice& voice) noexcept;
    // Notes that it played `frames` frames without one.
    static void count(Voice& voice, std::int32_t frames) noexcept;

    std::array<Voice, kChatVoices + 1> m_voices;  // The last is the player's own.
    Field m_field;                                // Where they come together.
    std::array<float, kMostFrames> m_mono{};      // add_to()'s, as the next two: a voice,
    std::array<float, kMostFrames * kFrontFeeds> m_front{};  // the front sides, and the others.
    std::array<float, kMostFrames*(kMostChannels - kFrontFeeds)> m_around{};
    EffectRack m_effects{effect_rows(), kChatVoices + 1, true};  // A channel a voice.
    std::atomic<float> m_wanted{1.0f};                           // set_volume()'s. Atomic.
    Ramp m_volume;                                               // Both volumes, on their way.
};

}  // namespace openrac::taunter
