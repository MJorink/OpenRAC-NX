// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors

// Worker-side playout. No guest pointers or settings lookups reach an audio device.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "jitter.h"
#include "spatial.h"
#include "taunter/api/voice_source.h"

namespace openrac::voice {

struct Scene {
    std::uint32_t revision = 0;
    std::uint32_t local = 0;
    int team = -1;
    bool teams = false;
    Listener listener{};
    std::array<Source, 64> sources{};
    float gain = 1;
    const Source* find(std::uint32_t session) const;
};

// The voices there are places for, which is what the sound engine plays, and those of them in use: the server lets no
// more than that many speak at once. Raise the second when it does.
constexpr std::size_t kVoices = taunter::kChatVoices;
constexpr std::size_t kLiveVoices = 4;

// A speaker's clock against ours: how fast to play so that the delay stays what it was. Milliseconds.
class Drift {
public:
    // The most it changes the speed by; nobody hears that.
    static constexpr float kMost = 0.005F;

    // Begins to learn the delay, for a new stretch of speech.
    void begin() { *this = {}; }

    // A packet came `ahead` before it is to be heard.
    void packet(float ahead);

    // The delay was made longer on purpose.
    void longer(float by) { usual_ += by; }

    // Returns how many of the speaker's samples make one of ours.
    float speed() const { return speed_; }

private:
    int packets_ = 0;  // Those seen, to kLearn.
    float usual_ = 0;  // What the first were ahead, on average.
    float ahead_ = 0;  // What they are now, on average.
    float speed_ = 1;
};

class Mixer {
public:
    // One in which `live` can speak at once, kVoices at most.
    explicit Mixer(std::size_t live = kLiveVoices) : speakers_(live) {}

    // Returns the bytes `live` voices take, for the budget (tests/voice_test.cpp).
    static constexpr std::size_t bytes(std::size_t live) { return live * sizeof(Speaker); }

    bool accept(const Scene& scene, Bytes message, std::int64_t now);
    void render(const Scene& scene, std::int64_t now, Stereo& output);
    // In place of render(): gives the sound engine what each voice needs until the next turn, 10 ms from now.
    // Every sample that may not be heard any more is taken back.
    void feed(const Scene& scene, std::int64_t now, taunter::ChatSound& sound);
    std::array<std::uint32_t, kVoices> speaking(std::int64_t now) const;
    // Peaks for the same slots, after decoding and before the listener's gain.
    std::array<float, kVoices> levels() const;

private:
    struct Speaker {
        std::uint32_t session = 0, revision = 0;
        std::int64_t last = 0;
        Jitter jitter;
        Decoder decoder;
        Spatial spatial;
        std::array<std::int16_t, kMaximum>
            decoded{};  // As the engine takes them, in half the room.
        int offset = 0, count = 0;
        float previous = 0;
        float peak = 0;  // Decays between audio blocks so a short sound is visible.
        Source source{};
        bool private_team = false;
        std::uint32_t listener = 0;  // A different local session cannot inherit the tail.
        int fade = 0;

        // feed()'s.
        bool cut = false;               // What the engine still has of it is not for the listener.
        Drift drift;                    // Its clock.
        unsigned turn = 0;              // The stretch of speech `drift` is about.
        int delay = 0;                  // Jitter::active_delay() when it was last looked at.
        double until = 0;               // When what the engine has of it is over, in milliseconds.
        std::int64_t taken = 0;         // When the engine last wanted more.
        std::array<float, 4> points{};  // The samples around the place it is at,
        float place = 0;                // which is so far from the second to the third.

        [[nodiscard]] bool departed(const Scene& scene) const;
        void release();
        // Looks who may hear it. Returns whether it goes on; `current` is null while it fades.
        bool allowed(const Scene& scene, const Source*& current);
        // Has decoded samples ready. Returns false when there are none.
        bool ready(std::int64_t now);
        // True when read() may not wait for the next packet any longer.
        bool pressed = true;
        // True until the first sample of a stretch of speech went to the engine.
        bool silent = true;
        // Returns the next of them, or the last one, once more, while it fades.
        float next();
        void mix(const Scene& scene, std::int64_t now, Stereo& out);
        // Notes how early the packet `sequence` came.
        void arrived(std::uint32_t sequence, std::int64_t now);
        // Writes the next samples at the drift's speed. Returns how many.
        std::size_t read(std::int64_t now, std::span<float> out);
        void feed(
            const Scene& scene, std::int64_t now, taunter::ChatSound& sound, std::size_t slot
        );
    };

    std::vector<Speaker> speakers_;  // One a voice; never more or fewer.
};

}  // namespace openrac::voice
