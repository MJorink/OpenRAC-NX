// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The engine that plays everything that is heard.
//
// It plays through output/output.h, whose clock has each command act at its frame of the timeline, and a
// scene's recordings follow their picture. Without one, in a run that repeats, a command acts at the next
// quantum.

#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

#include "taunter/api/effects.h"
#include "taunter/api/engine.h"
#include "taunter/control/bank_loader.h"
#include "taunter/control/events.h"
#include "taunter/control/game_calls.h"
#include "taunter/control/hold.h"
#include "taunter/control/lanes.h"
#include "taunter/control/menu_sounds.h"
#include "taunter/control/mod_sounds.h"
#include "taunter/control/movie_feed.h"
#include "taunter/control/recordings.h"
#include "taunter/control/registry.h"
#include "taunter/mix/limiter.h"
#include "taunter/mix/mix_report.h"
#include "taunter/mix/renderer.h"
#include "taunter/spatial/layout.h"
#include "taunter/streams/chat_player.h"
#include "taunter/streams/decode_worker.h"

namespace openrac::taunter {

// 989snd's calls: the registry's for a sound, the recordings' for a stream. The game's thread's alone, as
// both are: a call from another does nothing, answers 0, and is said once in the log.
class EngineSounds final : public Sounds {
public:
    // Answers from `registry` and `recordings`, and loads with `loader`. All are the engine's.
    EngineSounds(Registry& registry, Recordings& recordings, BankLoader& loader, GameCalls& calls)
        : m_registry(registry),
          m_recordings(recordings),
          m_loader(loader),
          m_calls(calls) {}

    std::uint32_t load_bank(std::span<const std::uint8_t> bytes) override;
    std::uint32_t load_bank_from_disc(std::uint32_t sector, std::uint32_t offset) override;
    void unload_bank(std::uint32_t bank) override;
    std::uint32_t play(std::uint32_t bank, std::int32_t sound, const SoundParams& params) override;
    std::uint32_t set_params(
        std::uint32_t sound, std::int32_t mask, const SoundParams& params
    ) override;
    bool playing(std::uint32_t sound) override;
    void stop(std::uint32_t sound) override;
    void stop_all() override;
    void stop_groups(std::uint32_t mask) override;
    void set_heard(std::uint32_t sound, std::int32_t volume) override;
    void set_group_volume(std::int32_t group, std::int32_t volume) override;
    void pause_groups(std::uint32_t mask) override;
    void continue_groups(std::uint32_t mask) override;
    void pause(std::uint32_t sound, bool paused) override;
    void set_register(std::int32_t number, std::int8_t value) override;
    void set_mono(bool mono) override;
    void set_reverb(
        std::int32_t type, std::int32_t depth, std::int32_t delay, std::int32_t feedback
    ) override;
    void glide_reverb(std::int32_t depth, std::int32_t delta) override;
    void set_ducker(std::size_t index, const DuckerSetting& setting) override;

    // Asks `place_of` where each sound is that starts (Engine::ask_places).
    void ask_places(PlaceOfStart place_of) { m_place_of = place_of; }

private:
    // Hands a loaded bank on. Returns its handle; 0 for none.
    std::uint32_t add(std::unique_ptr<LoadedBank> bank);

    Registry& m_registry;               // The engine's.
    Recordings& m_recordings;           // The engine's.
    BankLoader& m_loader;               // The engine's.
    GameCalls& m_calls;                 // The engine's.
    PlaceOfStart m_place_of = nullptr;  // ask_places()'s.
};

// The engine. Large, so on the heap. Each call is for the thread api/engine.h gives it.
class PlayingEngine : public Engine {
public:
    // Loads for the program `host` describes.
    explicit PlayingEngine(const Host& host);

    Sounds& sounds() override { return m_sounds; }

    Streams& streams() override { return m_recordings; }

    ModSounds& mods() override { return m_mods; }

    [[nodiscard]] MovieSound* movie() override { return &m_movie; }

    [[nodiscard]] ChatSound* chat() override { return &m_chat; }

    void add_chat(std::span<float> out, float volume, Layout layout) override;

    void render(std::span<float> out, Layout layout) override;

    [[nodiscard]] bool wants_places() const override {
        return m_layout.load(std::memory_order_relaxed) != Layout::Stereo;
    }

    void place_sounds(std::span<const SoundPlace> places) override;
    [[nodiscard]] std::uint8_t effects_need() const override;
    void set_world(const SoundWorld& world) override;

    void render(std::span<float> out) override;
    void render_limited(std::span<std::int16_t> out) override;
    void count_limited(std::size_t limited, float lowest) override;
    void set_unheard(UnheardFrames unheard, void* user) override;

    void apply(const PlayerSettings& settings) override;

    [[nodiscard]] Timeline* timeline() override { return &m_lanes.timeline(); }

    void scene_tick(const TickInfo& tick) override;

    [[nodiscard]] HeardLink* heard_link() override { return &m_renderer.streams().heard(); }

    [[nodiscard]] SceneSync* scenes() override { return &m_renderer.streams().sync(); }

    void ask_places(PlaceOfStart place_of) override { m_sounds.ask_places(place_of); }

    [[nodiscard]] std::int64_t next_frame() const override { return m_lanes.mixed_to(); }

    void hold(bool held) override { m_hold.set(held); }

    void ticked() override;

    std::int64_t stall_ns() override { return m_hold.stall_ns(); }

    std::int64_t take_held_ns() override { return m_hold.take_held_ns(); }

    void go_in_step(bool on) override;
    std::size_t save_handles(std::span<std::uint8_t> output) override;
    bool load_handles(std::span<const std::uint8_t> input) override;

    bool save_snapshot(std::span<std::uint8_t> output) override;
    bool load_snapshot(std::span<const std::uint8_t> input) override;

protected:
    // The mixer thread's part: the next frames of everything, into `out` and `around` (Renderer::render). The tests put
    // their guard around it.
    virtual void play_core(
        std::span<float> out, bool held, Layout layout, std::span<float> around
    ) noexcept {
        m_renderer.render(out, held, layout, around);
    }

private:
    // Makes a bank from its file, for the registry; null when it is none.
    [[nodiscard]] Registry::MakeBank bank_maker();

    // The most frames mixed at once for more than two loudspeakers: a quantum's.
    static constexpr std::size_t kPiece = 480;

    // Mixes everything, on an audio thread or on the game's; `around` as in Renderer::render.
    void mix(
        std::span<float> out, bool as_audio_thread, Layout layout, std::span<float> around = {}
    );

    CommandLanes m_lanes;        // To m_renderer.
    EventQueue m_events;         // From m_renderer.
    Renderer m_renderer;         // Plays. The rendering thread's.
    Hold m_hold;                 // When it all stands still.
    MixReport m_report;          // What the log says of the mix.
    GameCalls m_calls;           // Knows the game's thread.
    Registry m_registry;         // Answers for the bank sounds, and owns what the mixer has.
    BankLoader m_loader;         // Loads banks, and finds recordings.
    DecodeWorker m_worker;       // Reads the recordings, which m_registry owns.
    Recordings m_recordings;     // Answers for them.
    EngineSounds m_sounds;       // 989snd's calls.
    MovieFeed m_movie;           // The movies' sound.
    EngineModSounds m_mods;      // The mods'.
    MenuSounds m_menu;           // The menu's.
    ChatPlayer m_chat;           // The other players' voices.
    EffectSet m_effects_on = 0;  // apply()'s. The game's thread's.
    std::atomic<bool> m_in_step{false};      // go_in_step()'s. Atomic.
    bool m_repeats = false;                  // Whether recordings were read at once before it.
    std::atomic<float> m_chat_volume{1.0f};  // The player's for them. Atomic.
    std::atomic<Layout> m_layout{Layout::Stereo};  // What is mixed for. Atomic.
    std::array<float, kPiece * 2> m_front{};       // render()'s: the front sides, and the others.
    std::array<float, kPiece*(kMostChannels - kFrontFeeds)> m_around{};
    const bool m_filter_asked;  // OPENRAC_AUDIO_FILTER names one, over the player's.
    std::vector<float> m_mix;   // render_limited's.
    Limiter m_limiter;          // render_limited's.
};

}  // namespace openrac::taunter
