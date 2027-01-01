// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Room reverb: a bunker, a cave and open land differ. What is around the listener comes from the game: how much
// there is of walls and a roof, and how far away. Little of it is near: a small room, by the console's Studio A; far
// away: a large one, by its Hall; and open land has none. It is on top of the reverb the game itself sets for some
// of its sounds. A voice has less of it.

#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>

#include "taunter/dsp/ramp.h"
#include "taunter/effects/effect.h"
#include "taunter/effects/reverb_network.h"

namespace openrac::taunter {

// The effect: one send, two rooms. START VALUES, as every number here.
class RoomEffect final : public Effect {
public:
    void prepare(const EffectContext& /*context*/) override {}

    void set(const SoundWorld& world) noexcept override {
        const float large = std::clamp((world.size - kSmall) / (kLarge - kSmall), 0.0f, 1.0f);

        go_to(m_rooms[0], world.closed * (1.0f - large) * 0.35f);
        go_to(m_rooms[1], world.closed * large * 0.45f);
    }

    void start(std::size_t /*channel*/) noexcept override {}

    void process(const EffectBlock& block) noexcept override {
        // The sound itself stays as it is.
        for (std::size_t n = 0; n < block.samples.size(); ++n) {
            m_sent[n] += block.samples[n] * block.amount;
        }

        m_used = m_used || block.amount > 0.0f;
    }

    void finish(std::span<float> out) noexcept override {
        for (Room& room : m_rooms) {
            // Nothing goes into it, and nothing is left in it.
            const bool open = !room.level.still() || room.level.now() > 0.0f;

            room.left = m_used && open ? kRings : room.left;

            if (room.left > 0) {
                run(room, out);
            } else {
                room.level.skip(static_cast<std::int32_t>(out.size() / 2));
            }
        }

        // A longer piece than this may be what was left of a sound: it is gone with the block it was cut in.
        m_sent.fill(0.0f);
        m_used = false;
    }

    [[nodiscard]] bool resting() const noexcept override {
        return m_rooms[0].left <= 0 && m_rooms[1].left <= 0;
    }

private:
    // How far away the walls of a small room and of a large one are, in the game's units.
    static constexpr float kSmall = 7.0f;
    static constexpr float kLarge = 18.0f;
    // How long the way into another room takes, and how long the larger one rings.
    static constexpr std::int32_t kEase = 24'000;
    static constexpr std::int32_t kRings = 144'000;

    // One of the two.
    struct Room {
        ReverbNetwork network;  // How it rings.
        Ramp level{0.0f};       // How much goes into it.
        std::int32_t left = 0;  // The frames it still rings for.
    };

    // Has `room` go for `level`.
    static void go_to(Room& room, float level) noexcept {
        if (room.level.target() != level) {
            room.level.go_to(level, kEase);
        }
    }

    // Adds the next frames of `room` to `out`.
    void run(Room& room, std::span<float> out) noexcept {
        for (std::size_t n = 0; n < out.size(); n += 2) {
            const float level = room.level.next();
            const std::array<float, 2> heard =
                room.network.run({m_sent[n] * level, m_sent[n + 1] * level});

            out[n] += heard[0];
            out[n + 1] += heard[1];
        }

        room.left -= static_cast<std::int32_t>(out.size() / 2);
    }

    std::array<Room, 2> m_rooms{
        Room{ReverbNetwork(2, 0)}, Room{ReverbNetwork(5, 0)}
    };                                                  // Small, large.
    std::array<float, kMostEffectFrames * 2> m_sent{};  // What the sounds send in this block.
    bool m_used = false;                                // Whether that is more than silence.
};

// Its row.
constexpr EffectRow kRoom{
    .info =
        {.name = "room",
         .label = "Rooms",
         .help = "Bunkers and caves ring, open land does not.",
         .needs = kNeedsRoom,
         .mod_number = 3,
         .on_chat = true},
    .make = []() -> std::unique_ptr<Effect> { return std::make_unique<RoomEffect>(); },
    .place = EffectPlace::Sounds,
    .amount = [](
                  const SoundFacts& facts
              ) noexcept { return facts.kind == SoundKind::Voice ? 0.4f : 1.0f; },
};

}  // namespace openrac::taunter
