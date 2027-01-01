// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors

// Packet time is in milliseconds, independent of the game's frame rate and simulation speed.
#pragma once
#include <algorithm>

#include "codec.h"

namespace openrac::voice {

class Jitter {
public:
    enum class Recovery {
        None,
        Fec,
        Conceal
    };
    bool add(std::uint32_t sequence, Bytes packet, std::int64_t now);
    int pull(std::int64_t now, Decoder& decoder, Decoded& output);

    int delay() const { return delay_; }

    Recovery recovery() const { return recovery_; }

    bool empty() const { return queued_ == 0; }

    // Which stretch of speech this is, counted from 1, and whether it plays.
    unsigned turn() const { return turn_; }

    bool playing() const { return playing_; }

    // Whether what is to be played next is still on its way.
    bool awaits() const {
        return playing_ && !hold_ && std::ranges::none_of(frames_, [this](const Frame& frame) {
                   return frame.bytes && frame.sequence == expected_;
               });
    }

    // The delay this stretch is played with, in milliseconds.
    int active_delay() const { return active_delay_; }

    // The milliseconds that are played before the packet `sequence` is, of those not pulled yet.
    int before(std::uint32_t sequence) const {
        return static_cast<std::int32_t>(sequence - expected_) * duration_ * 1000 / kRate;
    }

private:
    struct Frame {
        std::uint32_t sequence = 0;
        Encoded data{};
        std::size_t bytes = 0;
        int frames = 0;

        Bytes view() const { return Bytes(data).first(bytes); }
    };

    std::array<Frame, 6> frames_{};
    std::uint32_t expected_ = 0;
    std::int64_t start_ = 0;
    std::int64_t arrival_ = 0;
    int queued_ = 0;
    unsigned turn_ = 0;
    int duration_ = kNormal;
    int delay_ = 80;
    int active_delay_ = 80;
    int hold_ = 0;
    int stable_ = 0;
    int missing_ = 0;
    bool playing_ = false;
    bool initialized_ = false;
    Recovery recovery_ = Recovery::None;
    void late();
};

}  // namespace openrac::voice
