// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The parts of the engine, put together (playing_engine.h).

#include "taunter/control/playing_engine.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string_view>
#include <utility>

#include "common/env.h"
#include "common/log.h"
#include "taunter/control/handles.h"
#include "taunter/mix/float_mode.h"

namespace openrac::taunter {
namespace {

// Returns the filter OPENRAC_AUDIO_FILTER names, a switch for developers; Clean without it,
// until the player's settings come (apply).
Filter asked_filter() {
    const std::string_view asked = env::value(env::Var::AudioFilter).value_or("clean");

    // The console's.
    if (asked == "original") {
        return Filter::Original;
    }

    // A name there is not.
    if (asked != "clean") {
        log::warn("OPENRAC_AUDIO_FILTER: no filter is called \"{}\", clean is used", asked);
    }

    return Filter::Clean;
}

// Whether `handle` is a recording's.
bool is_recording(std::uint32_t handle) {
    return (handle & kStreamTag) != 0;
}

}  // namespace

// ---- The calls ----

std::uint32_t EngineSounds::add(std::unique_ptr<LoadedBank> bank) {
    return bank != nullptr ? m_registry.add_bank(std::move(bank)) : 0;
}

std::uint32_t EngineSounds::load_bank(std::span<const std::uint8_t> bytes) {
    return m_calls.on_game_thread() ? add(m_loader.load(bytes)) : 0;
}

std::uint32_t EngineSounds::load_bank_from_disc(std::uint32_t sector, std::uint32_t offset) {
    return m_calls.on_game_thread() ? add(m_loader.load_from_disc(sector, offset)) : 0;
}

void EngineSounds::unload_bank(std::uint32_t bank) {
    if (m_calls.on_game_thread()) {
        m_registry.unload_bank(bank);
    }
}

std::uint32_t EngineSounds::play(
    std::uint32_t bank, std::int32_t sound, const SoundParams& params
) {
    // Another thread's call.
    if (!m_calls.counted()) {
        return 0;
    }

    SoundPlace place;

    // Nobody knows, as nearly always.
    if (m_place_of == nullptr || !m_place_of(sound, place)) {
        place = {};
    }

    return m_registry.play(bank, sound, params, place);
}

std::uint32_t EngineSounds::set_params(
    std::uint32_t sound, std::int32_t mask, const SoundParams& params
) {
    // Another thread's call.
    if (!m_calls.counted()) {
        return 0;
    }

    return is_recording(sound) ? m_recordings.set_params(sound, mask, params)
                               : m_registry.set_params(sound, mask, params);
}

bool EngineSounds::playing(std::uint32_t sound) {
    // Another thread's call.
    if (!m_calls.on_game_thread()) {
        return false;
    }

    return is_recording(sound) ? m_recordings.only_heard(sound) : m_registry.playing(sound);
}

void EngineSounds::stop(std::uint32_t sound) {
    // As above.
    if (!m_calls.counted()) {
        return;
    }

    // A recording is stopped by the streams' own call alone.
    if (is_recording(sound)) {
        m_recordings.forget_heard(sound);
    } else {
        m_registry.stop(sound);
    }
}

void EngineSounds::stop_all() {
    if (m_calls.on_game_thread()) {
        m_registry.stop_all();
    }
}

void EngineSounds::stop_groups(std::uint32_t mask) {
    if (m_calls.on_game_thread()) {
        m_registry.send(PauseGroups{.stop = mask});
        m_recordings.stop_groups(mask);
    }
}

void EngineSounds::set_heard(std::uint32_t sound, std::int32_t volume) {
    if (m_calls.counted() && m_registry.playing(sound)) {
        m_registry.send(SetHeard{sound, volume});
    }
}

void EngineSounds::set_group_volume(std::int32_t group, std::int32_t volume) {
    if (m_calls.on_game_thread()) {
        m_registry.set_group_volume(static_cast<std::size_t>(group), volume);
    }
}

void EngineSounds::pause_groups(std::uint32_t mask) {
    if (m_calls.on_game_thread()) {
        m_registry.pause_groups(mask);
        m_recordings.note_pause(mask, true);
    }
}

void EngineSounds::continue_groups(std::uint32_t mask) {
    if (m_calls.on_game_thread()) {
        m_registry.continue_groups(mask);
        m_recordings.note_pause(mask, false);
    }
}

void EngineSounds::pause(std::uint32_t sound, bool paused) {
    // Another thread's call.
    if (!m_calls.counted()) {
        return;
    }

    if (is_recording(sound)) {
        m_recordings.pause_whole(sound, paused);
    } else {
        m_registry.pause(sound, paused);
    }
}

void EngineSounds::set_register(std::int32_t number, std::int8_t value) {
    if (m_calls.on_game_thread()) {
        m_registry.set_register(number, value);
    }
}

void EngineSounds::set_mono(bool mono) {
    if (m_calls.on_game_thread()) {
        m_registry.set_mono(mono);
    }
}

void EngineSounds::set_reverb(
    std::int32_t type, std::int32_t depth, std::int32_t delay, std::int32_t feedback
) {
    if (m_calls.on_game_thread()) {
        m_registry.set_reverb(type, depth, delay, feedback);
    }
}

void EngineSounds::glide_reverb(std::int32_t depth, std::int32_t delta) {
    if (m_calls.on_game_thread()) {
        m_registry.glide_reverb(depth, delta);
    }
}

void EngineSounds::set_ducker(std::size_t index, const DuckerSetting& setting) {
    if (m_calls.on_game_thread()) {
        m_registry.set_ducker(index, setting);
    }
}

// ---- The engine ----

PlayingEngine::PlayingEngine(const Host& host)
    : m_renderer(m_lanes, m_events, kUsualBuses, asked_filter(), host.game),
      m_registry(m_lanes, m_events),
      m_loader(host),
      m_worker(host, &m_registry.later_log()),
      m_recordings(
          {.registry = m_registry,
           .positions = m_events.positions(),
           .player = m_renderer.streams(),
           .loader = m_loader,
           .worker = m_worker,
           .calls = m_calls}
      ),
      m_sounds(m_registry, m_recordings, m_loader, m_calls),
      m_movie(m_renderer.movie(), m_lanes.timeline(), m_renderer.streams().heard()),
      m_mods(m_renderer.board(), m_calls, m_renderer.mixer().effects()),
      m_menu(m_renderer.board()),
      m_filter_asked(env::value(env::Var::AudioFilter).has_value()) {}

void PlayingEngine::apply(const PlayerSettings& settings) {
    Mixer& mixer = m_renderer.mixer();

    mixer.set_volume(Bus::Effects, settings.effects);
    mixer.set_volume(Bus::Mods, settings.effects);
    mixer.set_volume(Bus::Music, settings.music);
    mixer.set_volume(Bus::Speech, settings.speech);
    mixer.set_volume(Bus::Movie, settings.movies);
    mixer.set_volume(Bus::Menu, settings.menu);
    m_chat_volume.store(settings.chat, std::memory_order_relaxed);

    m_effects_on = settings.effects_on;
    mixer.effects().set_on(m_effects_on);
    m_chat.effects().set_on(m_effects_on);

    // A developer's word goes over the player's.
    if (!m_filter_asked) {
        // The game's sounds are as on the console either way. Many have a rate of 8 to 16 kHz, and Clean leaves
        // nothing above half of it, which sounds muffled; the console's filter adds treble there (measured).
        mixer.set_filters(
            Filter::Original, settings.original_filter ? Filter::Original : Filter::Clean
        );
    }
}

void PlayingEngine::mix(
    std::span<float> out, bool as_audio_thread, Layout layout, std::span<float> around
) {
    const bool repeats = m_recordings.reads_at_once();

    // Asked once, so that all of it is held or nothing. In step nothing ever is: a slow tick, or the port's menu, is
    // this computer's alone.
    const bool held =
        !m_in_step.load(std::memory_order_relaxed) && m_hold.holds(out.size() / 2, repeats);

    // There is no thread that reads ahead in such a run.
    if (repeats) {
        m_worker.fill_here();
    }

    {
        std::optional<AudioFloatMode> mode;

        // The game's thread keeps the game's mode.
        if (as_audio_thread) {
            mode.emplace();
        }

        play_core(out, held, layout, around);
    }

    // The log does not count silence.
    if (held) {
        return;
    }

    m_report.count(
        out,
        {.voices = m_renderer.mixer().game_voices(),
         .streams = m_renderer.streams().streams(),
         .sounds = m_renderer.sequencer().sounds()}
    );
}

void PlayingEngine::render(std::span<float> out) {
    render(out, Layout::Stereo);
}

void PlayingEngine::render(std::span<float> out, Layout layout) {
    const std::size_t channels = channels_of(layout);

    m_layout.store(layout, std::memory_order_relaxed);

    // As the mixer has it.
    if (channels == kFrontFeeds) {
        mix(out, true, layout);
        return;
    }

    const std::size_t others = channels - kFrontFeeds;

    // Piece by piece, the sides put together after each.
    for (std::size_t done = 0; done < out.size() / channels;) {
        const std::size_t frames = std::min(kPiece, out.size() / channels - done);
        const std::span<float> front = std::span(m_front).first(frames * kFrontFeeds);
        const std::span<float> around = std::span(m_around).first(frames * others);

        mix(front, true, layout, around);

        for (std::size_t n = 0; n < frames; ++n) {
            const std::span<float> frame = out.subspan((done + n) * channels, channels);

            std::ranges::copy(front.subspan(n * kFrontFeeds, kFrontFeeds), frame.begin());
            std::ranges::copy(around.subspan(n * others, others), frame.begin() + kFrontFeeds);
        }

        done += frames;
    }
}

void PlayingEngine::place_sounds(std::span<const SoundPlace> places) {
    // Another thread's.
    if (!m_calls.on_game_thread()) {
        return;
    }

    for (const SoundPlace& place : places) {
        m_registry.place(place);
    }
}

std::uint8_t PlayingEngine::effects_need() const {
    std::uint8_t needs = 0;
    // The mods' sounds may have some although the player has not.
    const EffectSet used = m_effects_on | m_mods.effects();

    for (std::size_t n = 0; n < effect_count(); ++n) {
        needs |= (used >> n & 1) != 0 ? effect_info(n).needs : 0;
    }

    return needs;
}

void PlayingEngine::set_world(const SoundWorld& world) {
    m_renderer.mixer().effects().set_world(world);
    m_chat.effects().set_world(world);
}

void PlayingEngine::add_chat(std::span<float> out, float volume, Layout layout) {
    const AudioFloatMode mode;

    m_chat.add_to(out, layout, volume * m_chat_volume.load(std::memory_order_relaxed));
}

void PlayingEngine::render_limited(std::span<std::int16_t> out) {
    m_mix.resize(out.size());
    // Without a device this is the game's own thread.
    mix(m_mix, false, Layout::Stereo);
    m_limiter.process(m_mix);
    to_int16(m_mix, out);
    const Limiter::Taken taken = m_limiter.take();

    count_limited(taken.limited, taken.lowest);
}

void PlayingEngine::count_limited(std::size_t limited, float lowest) {
    m_report.count_limited(limited, lowest);
}

void PlayingEngine::set_unheard(UnheardFrames unheard, void* user) {
    m_registry.set_unheard(unheard, user);
}

void PlayingEngine::ticked() {
    m_hold.ticked();

    // The rest is the game's thread's.
    if (!m_calls.on_game_thread()) {
        return;
    }

    m_calls.ticked();
    m_mods.ticked();
    m_registry.tick();
    m_recordings.tick();
    m_report.write(m_registry.later_log(), [this] { return m_calls.take_most(); });
    m_worker.look_at_log();
}

void PlayingEngine::scene_tick(const TickInfo& tick) {
    // A run that repeats has no time, and its recordings none to be out of.
    if (heard_link()->clock.load(std::memory_order_acquire) == nullptr
        || !m_calls.on_game_thread()) {
        return;
    }

    m_registry.send(
        SceneTick{
            .index = tick.index,
            .time_ns = m_lanes.timeline().time_ns() - tick.late_ns,
            .show_ns = static_cast<std::int32_t>(tick.show_delay_ns),
            .tick_rate = static_cast<float>(tick.tick_rate),
            .video_rate = static_cast<float>(tick.video_rate),
        }
    );
    m_recordings.lock_scene(tick.scene);
}

void PlayingEngine::go_in_step(bool on) {
    // A run that repeats goes on as one afterwards.
    if (!m_in_step.exchange(on, std::memory_order_relaxed)) {
        m_repeats = m_recordings.reads_at_once();
    }

    m_recordings.read_at_once(on || m_repeats);

    // Alone again.
    if (!on) {
        return;
    }

    std::array<float, kPiece * kFrontFeeds> unheard{};

    // What was asked for until now is for frames of the output that has gone, none further ahead than this: it is
    // done here, so that what comes next acts with the first tick.
    for (std::size_t frames = 0; frames <= static_cast<std::size_t>(kMostAhead); frames += kPiece) {
        mix(unheard, true, Layout::Stereo);
    }

    // The game has sounds, and the other program is told of them (save_handles).
    if (m_registry.has_banks()) {
        return;
    }

    // The output has mixed since it was opened, for longer at one computer than at the other: what the scripts share
    // is as far on. It all begins anew, and that is a command too, which acts here.
    m_registry.start_afresh();
    m_recordings.start_afresh();
    mix(unheard, true, Layout::Stereo);
}

Registry::MakeBank PlayingEngine::bank_maker() {
    return [this](std::span<const std::uint8_t> file) {
        return m_loader.load(file);
    };
}

std::size_t PlayingEngine::save_handles(std::span<std::uint8_t> output) {
    // Another thread's call.
    if (!m_calls.on_game_thread()) {
        return 0;
    }

    Handles handles = m_registry.handles();

    handles.next_stream = m_recordings.next_handle();

    // While an output renders, what plays is its thread's, and another thing at each look.
    if (m_recordings.reads_at_once()) {
        Checksum playing;

        m_renderer.sequencer().add_to(playing);
        m_recordings.add_to(playing);
        handles.playing = playing.value();
    }

    return write_handles(handles, output);
}

bool PlayingEngine::load_handles(std::span<const std::uint8_t> input) {
    const std::optional<Handles> handles = read_handles(input);

    // A damaged one leaves the recordings alone too.
    if (!m_calls.on_game_thread() || !handles || !m_registry.take_handles(*handles, bank_maker())) {
        return false;
    }

    m_recordings.start_afresh();
    m_recordings.set_next_handle(handles->next_stream);

    return true;
}

bool PlayingEngine::save_snapshot(std::span<std::uint8_t> output) {
    return m_calls.on_game_thread() && m_registry.save_snapshot(output);
}

bool PlayingEngine::load_snapshot(std::span<const std::uint8_t> input) {
    // The same.
    if (!m_calls.on_game_thread() || !m_registry.load_snapshot(input, bank_maker())) {
        return false;
    }

    // Those that play are cut, held music included.
    m_recordings.start_afresh();

    return true;
}

}  // namespace openrac::taunter
