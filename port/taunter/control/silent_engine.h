// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The engine of a program nobody hears: a copy of the game that plays a bot (openrac/game_copy.h). It has no mix,
// no thread, no device and none of a bank's samples.

#pragma once

#include <memory>
#include <span>

#include "taunter/api/engine.h"
#include "taunter/control/hold.h"

namespace openrac::taunter {

// It answers the game as an engine does that has no voice free: a bank loads, or does not, as anywhere else, and
// every sound and recording asked for is 0, which the games take for one that did not start. The game's thread's.
class SilentEngine final : public Engine {
public:
    // Reads its banks from the disc of `host`.
    explicit SilentEngine(const Host& host);
    ~SilentEngine() override;
    SilentEngine(const SilentEngine&) = delete;
    SilentEngine& operator=(const SilentEngine&) = delete;

    Sounds& sounds() override;
    Streams& streams() override;
    ModSounds& mods() override;

    [[nodiscard]] MovieSound* movie() override { return nullptr; }

    [[nodiscard]] ChatSound* chat() override { return nullptr; }

    void add_chat(std::span<float> /*out*/, float /*volume*/, Layout /*layout*/) override {}

    void render(std::span<float> out) override;
    void render(std::span<float> out, Layout layout) override;

    [[nodiscard]] bool wants_places() const override { return false; }

    [[nodiscard]] std::uint8_t effects_need() const override { return 0; }

    void set_world(const SoundWorld& /*world*/) override {}

    void ask_places(PlaceOfStart /*place_of*/) override {}

    void place_sounds(std::span<const SoundPlace> /*places*/) override {}

    void render_limited(std::span<std::int16_t> out) override;

    void count_limited(std::size_t /*limited*/, float /*lowest*/) override {}

    void set_unheard(UnheardFrames /*unheard*/, void* /*user*/) override {}

    void apply(const PlayerSettings& /*settings*/) override {}

    [[nodiscard]] Timeline* timeline() override { return nullptr; }

    void scene_tick(const TickInfo& /*tick*/) override {}

    [[nodiscard]] HeardLink* heard_link() override { return nullptr; }

    [[nodiscard]] SceneSync* scenes() override { return nullptr; }

    [[nodiscard]] std::int64_t next_frame() const override { return 0; }

    void hold(bool /*held*/) override {}

    void ticked() override { m_hold.ticked(); }

    std::int64_t stall_ns() override { return m_hold.stall_ns(); }

    std::int64_t take_held_ns() override { return 0; }

    void go_in_step(bool /*on*/) override {}

    // A silent copy keeps no banks to share.
    std::size_t save_handles(std::span<std::uint8_t> /*output*/) override { return 0; }

    bool load_handles(std::span<const std::uint8_t> /*input*/) override { return false; }

    // Writes and reads the volumes and the banks' next handle alone: the copy that reads it has no banks.
    bool save_snapshot(std::span<std::uint8_t> output) override;
    bool load_snapshot(std::span<const std::uint8_t> input) override;

private:
    // What answers the game's calls.
    struct Answers;

    std::unique_ptr<Answers> m_answers;
    // The frame limiter needs the same catch-up time even when there is no mix.
    Hold m_hold;
};

}  // namespace openrac::taunter
