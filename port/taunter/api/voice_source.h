// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Other players' voices as the engine takes them: each a sound of its own, with a place. Who speaks, who may be
// heard and what a packet holds is the voice chat's (port/voice).

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>

#include "taunter/api/types.h"

namespace openrac::taunter {

// The voices the engine plays at once, and the one after them for the player's own microphone test.
constexpr std::size_t kChatVoices = 8;
constexpr std::size_t kOwnVoice = kChatVoices;
// The most frames of one part, at 48 kHz: 10 ms.
constexpr std::size_t kChatPart = 480;

// Some of what a player says.
struct ChatPart {
    std::span<const float> samples;  // Mono at 48 kHz, kChatPart at most, 1 being full scale.
    SoundSpot place;                 // Where the player is.
    float volume = 1.0f;             // The listener's for this player; 2 at most.
    bool first = false;              // The player was silent before: nothing is missing in between.
};

// The voices. All calls are one thread's, the voice chat's own, but for the mixer's side behind it. Nothing here
// locks, waits, allocates or frees. `voice` is below kChatVoices, or kOwnVoice.
class ChatSound {
public:
    virtual ~ChatSound() = default;

    // Returns how many frames `voice` needs now to last until the thread's next turn, 10 ms from now.
    [[nodiscard]] virtual std::size_t wanted(std::size_t voice) const noexcept = 0;
    // Returns how many wait that are not mixed yet.
    [[nodiscard]] virtual std::size_t queued(std::size_t voice) const noexcept = 0;
    // Adds `part` to `voice`. Returns false, adding nothing, when there is no room.
    virtual bool push(std::size_t voice, const ChatPart& part) noexcept = 0;
    // Ends `voice`: nothing that was pushed is heard any more, from the next quantum on.
    virtual void cut(std::size_t voice) noexcept = 0;
    // Sets the listener's volume for all of them, 0 to 1.
    virtual void set_volume(float volume) noexcept = 0;
};

}  // namespace openrac::taunter
