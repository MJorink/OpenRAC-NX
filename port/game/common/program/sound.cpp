// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The game's sounds on the player's device (program.h): the output opened at the start and closed before the program's
// globals go. It looks after its device itself (taunter/output/output.h). With OPENRAC_AUDIO_TICKED there is no
// device, and each tick renders its own samples. So it does in games that are played in step with another computer
// (openrac/in_step.h, openrac_game_sound_by_ticks), with a device that plays them.
//
// The output mixes ahead of the device on a thread of its own (OPENRAC_AUDIO_BUFFER_MS), but on Android: Windows'
// device asks every 10 ms, and a mix that waited for the processor longer than that was a gap in the sound. The
// engine is told which frames are not heard yet, so what the game reads back from it is what is heard. Each frame the
// output's health goes to the performance capture, and gaps to the log.

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "common/env.h"
#include "common/log.h"
#include "common/stats.h"
#include "game/common/sound_host.h"
#include "openrac/sound_engine.h"
#include "program/delay_test.h"
#include "program/program.h"
#include "program/scene_report.h"
#include "taunter/api/engine.h"

#ifdef OPENRAC_FRONTEND
#include <SDL3/SDL_events.h>
#include <SDL3/SDL_hints.h>
#include <SDL3/SDL_thread.h>
#include <SDL3/SDL_timer.h>

#include "taunter/library/ui_sounds.h"
#include "taunter/mix/limiter.h"
#include "taunter/mix/master.h"
#ifdef OPENRAC_VOICE
#include "debug/voice.h"
#endif
#include "frontend.h"
#include "settings.h"
#include "taunter/api/effects.h"
#include "taunter/control/timeline.h"
#include "taunter/output/device.h"
#include "taunter/output/output.h"
#include "taunter/output/tick_feed.h"
#include "taunter/spatial/layout.h"
#include "taunter/streams/scene_sync.h"
#endif

namespace openrac::program {

#ifdef OPENRAC_FRONTEND
namespace {

// The output's health over a stretch of play, said in the log once the stretch is over if the
// device got silence: at most one line every kHealthSeconds.
constexpr std::uint64_t kHealthSeconds = 10;

// The output's health added up over one stretch of play.
struct HealthWindow {
    std::uint64_t since_ms = 0;      // When the stretch began, in SDL ticks; 0 before the first.
    std::uint64_t short_frames = 0;  // Frames the device got silence for.
    double worst_gap_ms = 0.0;       // The longest wait between the device's requests.
    double worst_render_ms = 0.0;    // The longest mix.
};

// The program's sound: the output, the dump of what it plays and its health.
struct SoundState {
    // The game's sounds (openrac/sound_engine.h), rendered on the output's thread.
    std::unique_ptr<taunter::Output> output;
    // Whether it played when it was last looked at.
    bool plays = false;
    // What it plays on, for the settings and the menu; empty while there is nothing.
    std::string device;
    // The light and the click of the menu's delay test.
    DelayTest delay_test;
    // The field that determines the next tick's sample count.
    std::int64_t field = 0;
    // Whether each tick mixes its own sound for the output, all that the output does with it included (mix_by_ticks).
    bool by_ticks = false;
    // True while the game says when a tick went by, whose sound the output takes and does the rest with
    // (sound_in_step).
    bool in_step = false;
    // In both cases the output takes what the ticks mixed from `feed` and keeps time by `feed_time`: the engine has no
    // clock then, or the game's answers would go by the time.
    std::unique_ptr<taunter::TickFeed> feed;
    taunter::Timeline feed_time;

    // OPENRAC_AUDIO_DUMP=FILE: the game and UI mix without chat, as a WAV file. The header's sizes
    // are written when the output closes; a run killed before that leaves them 0, with the samples
    // there.
    std::FILE* dump = nullptr;
    // The sample bytes written to the dump so far; written by the output's thread, read at close.
    std::uint64_t dump_bytes = 0;

    // The stretch being added up; only the main thread touches it.
    HealthWindow health;

    // True while the output is to go silent, before it is closed (play_out).
    std::atomic<bool> quiet = false;

    // Returns whether the ticks mix and the output plays that. It changes only while there is no output.
    [[nodiscard]] bool is_fed() const { return by_ticks || in_step; }
};

// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables): program.h's sound functions, which carry no state; the output's thread reaches the dump through it
SoundState g_sound;

// The canonical 44-byte header of 16-bit PCM at the output's rate, little-endian.
std::array<std::uint8_t, 44> wav_header(std::uint32_t data_bytes) {
    std::array<std::uint8_t, 44> h{};

    // Writes `value` at `at` as `bytes` little-endian bytes.
    const auto put = [&h](std::size_t at, std::uint32_t value, int bytes) {
        // One byte a pass, the lowest first; a byte is 8 bits.
        for (int i = 0; i < bytes; ++i) {
            h[at + static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(value >> (i * 8));
        }
    };
    // Writes a chunk's four-letter name at `at`.
    const auto tag = [&h](std::size_t at, const char* text) {
        std::copy_n(text, 4, h.begin() + static_cast<std::ptrdiff_t>(at));
    };
    constexpr std::uint16_t kChannels = 2;
    const std::uint32_t frame = kChannels * sizeof(std::int16_t);

    // The RIFF header's fields at their offsets: the sizes after the first 8 bytes, the 16-byte fmt
    // chunk (format 1 is PCM, 16 bits a sample), then the data chunk (documented).
    tag(0, "RIFF");
    put(4, data_bytes + 36, 4);
    tag(8, "WAVE");
    tag(12, "fmt ");
    put(16, 16, 4);
    put(20, 1, 2);
    put(22, kChannels, 2);
    put(24, taunter::kOutputRate, 4);
    put(28, taunter::kOutputRate * frame, 4);
    put(32, frame, 2);
    put(34, 16, 2);
    tag(36, "data");
    put(40, data_bytes, 4);

    return h;
}

// Opens the OPENRAC_AUDIO_DUMP file and writes a header with sizes of 0, once a run.
void open_dump() {
    const std::optional<std::string_view> path = env::value(env::Var::AudioDump);

    // No dump was asked for, or it is already open.
    if (!path || g_sound.dump != nullptr) {
        return;
    }

    // NOLINTNEXTLINE(cppcoreguidelines-owning-memory): close_dump closes it, after the output's thread is gone
    g_sound.dump = std::fopen(std::string(*path).c_str(), "wb");

    // A path that cannot be written leaves the run without a dump.
    if (g_sound.dump == nullptr) {
        log::warn("OPENRAC_AUDIO_DUMP: {} cannot be written", *path);
        return;
    }

    const auto header = wav_header(0);

    std::fwrite(header.data(), 1, header.size(), g_sound.dump);
}

// Adds `samples` to the dump when one is open. Called by the output's thread, or each tick.
void write_dump(std::span<const std::int16_t> samples) {
    // Without a dump the samples go only to the device.
    if (g_sound.dump != nullptr) {
        g_sound.dump_bytes +=
            std::fwrite(samples.data(), sizeof(std::int16_t), samples.size(), g_sound.dump)
            * sizeof(std::int16_t);
    }
}

// After the output has closed: no thread is writing.
void close_dump() {
    // There is no dump to finish.
    if (g_sound.dump == nullptr) {
        return;
    }

    const auto header = wav_header(static_cast<std::uint32_t>(g_sound.dump_bytes));

    std::fseek(g_sound.dump, 0, SEEK_SET);
    std::fwrite(header.data(), 1, header.size(), g_sound.dump);
    std::fclose(g_sound.dump);  // NOLINT(cppcoreguidelines-owning-memory): opened by open_dump
    g_sound.dump = nullptr;
}

// The milliseconds mixed ahead of the device: OPENRAC_AUDIO_BUFFER_MS, by default 20 ms on a desktop.
// Android's devices take bigger blocks and have never had gaps, so it mixes on request.
int ahead_ms() {
#if defined(__ANDROID__)
    constexpr std::int64_t kDefaultMs = 0;
#else
    constexpr std::int64_t kDefaultMs = 20;
#endif
    // The setting is held between 0 and 200 ms; more would be heard as lag.
    return static_cast<int>(
        std::clamp<std::int64_t>(env::integer(env::Var::AudioBufferMs, kDefaultMs), 0, 200)
    );
}

// How far the limiter looks ahead: not at all where each request is mixed as it comes, so that
// nothing is later there.
std::size_t look_ahead() {
    return ahead_ms() > 0 ? taunter::kLookAhead : 0;
}

// Returns the frames `output` (a taunter::Output) has mixed and the device not yet taken, with those the limiter
// holds. The sound engine calls it through openrac_sound_set_unheard.
std::size_t unheard(void* output) {
    return static_cast<taunter::Output*>(output)->core().unheard_frames() + look_ahead();
}

// Hands the output's health to the performance capture, and says in the log, once a stretch, how
// much silence the device got. Needs an open output.
void report_health() {
    const taunter::OutputHealth h = g_sound.output->core().take_health();

    // The capture takes this frame's numbers only when one is running.
    if (stats::enabled()) {
        stats::gauge("audio short frames", h.short_frames);
        stats::gauge("audio request gap ms", h.worst_gap_ms);
        stats::gauge("audio mix ms", h.worst_render_ms);
    }

    g_sound.health.short_frames += h.short_frames;
    g_sound.health.worst_gap_ms = std::max(g_sound.health.worst_gap_ms, h.worst_gap_ms);
    g_sound.health.worst_render_ms = std::max(g_sound.health.worst_render_ms, h.worst_render_ms);
    const std::uint64_t now = SDL_GetTicks();

    // The first frame starts the first stretch.
    if (g_sound.health.since_ms == 0) {
        g_sound.health.since_ms = now;
    }

    // The stretch is not over yet; 1000 ms a second.
    if (now - g_sound.health.since_ms < kHealthSeconds * 1000) {
        return;
    }

    // A stretch with no silence says nothing.
    if (g_sound.health.short_frames > 0) {
        log::warn(
            "audio: {:.1f} ms of silence in the last {} s, the mixer fell behind (longest mix "
            "{:.2f} ms, longest wait between the device's requests {:.1f} ms)",
            static_cast<double>(g_sound.health.short_frames) * 1000.0 / taunter::kOutputRate,
            kHealthSeconds,
            g_sound.health.worst_render_ms,
            g_sound.health.worst_gap_ms
        );
    }

    g_sound.health = {now, 0, 0.0, 0.0};
}

// Fills `mix` with the game's sound: on the output's thread, or on the game's while its ticks mix.
void take_game_sound(std::span<float> mix, taunter::Layout layout) {
    // The ticks have made it already.
    if (g_sound.in_step) {
        g_sound.feed->pull(mix, layout);
        return;
    }

    sound_engine().render(mix, layout);
}

// Mixes the output's next frames into `mix`: the engine's, and what comes after it.
void mix_output(std::span<float> mix, taunter::Layout layout) {
    // Kept between calls: the output's thread is the only caller, or the game's while its ticks mix.
    static taunter::Master master(look_ahead());
    static std::vector<float> dumped;

    // Without a dump nothing is kept for it.
    dumped.resize(g_sound.dump != nullptr ? mix.size() / taunter::channels_of(layout) * 2 : 0);
    take_game_sound(mix, layout);
    const float volume = g_sound.quiet ? 0.0f : settings::output_gain();

    master.finish(sound_engine(), mix, volume, dumped, layout);

    // Everything but the chat.
    if (!dumped.empty()) {
        static std::vector<std::int16_t> samples;

        samples.resize(dumped.size());
        taunter::to_int16(dumped, samples);
        write_dump(samples);
    }

    const taunter::Limiter::Taken taken = master.heard().take();

    openrac_sound_limited(taken.limited, taken.lowest);
}

// Returns what the player wants the sound made for. With two on the screen, who look in different directions, that is
// stereo, as the game pans it for both; and so it is in a game in step, whose ticks do not know the output.
taunter::Layout wanted_layout() {
    return frontend::split_screen() || g_sound.in_step
               ? taunter::Layout::Stereo
               : static_cast<taunter::Layout>(settings::get().audio_output);
}

// Returns the effects that are to be on: what the player chose, or OPENRAC_AUDIO_EFFECTS names. In a match one that
// could give an advantage has to be the same for every player, and as long as nothing says so to all of them, it is
// off for each.
taunter::EffectSet wanted_effects() {
    const std::optional<std::string>& chosen = settings::get().sound_effects;
    taunter::EffectSet wanted = chosen ? taunter::effects_named(*chosen) : taunter::usual_effects();

    // A developer's word goes over the player's.
    if (const auto asked = env::value(env::Var::AudioEffects)) {
        wanted = taunter::effects_named(*asked);
    }

    return openrac_online.match != 0 ? wanted & ~taunter::fair_effects() : wanted;
}

}  // namespace
#endif

SoundClock sound_clock() {
    SoundClock clock;

#ifdef OPENRAC_FRONTEND
    // Without an output there is none, and one that plays what the ticks mixed knows nothing of the engine's frames.
    if (!g_sound.output || g_sound.is_fed()) {
        return clock;
    }

    const taunter::OutputCore& core = g_sound.output->core();

    clock.there = true;
    clock.trust = core.heard().trust();
    clock.device_ms = core.heard().device_seconds() * 1000.0;
    clock.ring_ms = static_cast<double>(core.ring_frames()) * 1000.0 / taunter::kOutputRate;
    clock.drift_ppm = core.heard().drift() * 1e6;
    clock.underruns = core.underruns();
    clock.opens = core.opens();
#endif

    return clock;
}

bool audio_ticked() {
    return env::flag(env::Var::AudioTicked);
}

void apply_sound_settings() {
#ifdef OPENRAC_FRONTEND
    const settings::Settings& set = settings::get();
    const auto volume = [](int percent) {
        return static_cast<float>(percent) / 100.0f;
    };
    const openrac_sound_settings wanted{
        .effects = volume(set.volume_effects),
        .music = volume(set.volume_music),
        .speech = volume(set.volume_speech),
        .original_filter = set.original_sound_filter ? 1 : 0,
        .movies = volume(set.volume_movies),
        .menu = volume(set.volume_menu),
        .chat = volume(set.volume_chat),
        .output = static_cast<int>(set.audio_output),
        .effects_on = wanted_effects(),
    };

    openrac_sound_apply_settings(&wanted);

    // The device may have to be opened again for it.
    if (g_sound.output) {
        g_sound.output->core().set_layout(wanted_layout());
    }

    // The player's own delay for what plays now.
    if (taunter::HeardLink* const link = sound_engine().heard_link()) {
        const auto found = set.audio_delays.find(g_sound.device);

        link->extra_ns =
            found != set.audio_delays.end() ? std::int64_t{found->second} * 1'000'000 : 0;
    }
#endif
}

bool sound_in_stereo() {
#ifdef OPENRAC_FRONTEND
    const taunter::Layout asked = static_cast<taunter::Layout>(settings::get().audio_output);

    return asked != taunter::Layout::Stereo && g_sound.output
           && g_sound.output->core().layout() == taunter::Layout::Stereo;
#else
    return false;
#endif
}

const char* sound_device() {
#ifdef OPENRAC_FRONTEND
    return g_sound.device.c_str();
#else
    return "";
#endif
}

bool delay_test(bool on) {
#ifdef OPENRAC_FRONTEND
    // The next time it begins with a click. In a game in step the click goes through the feed, and nobody
    // knows when it is heard.
    if (!on || !g_sound.output || g_sound.is_fed()) {
        g_sound.delay_test = {};
        return false;
    }

    const taunter::HeardClock& clock = g_sound.output->core().heard();
    const std::int64_t now = sound_engine().timeline()->time_ns();

    // The click is in the next quantum that is mixed.
    if (g_sound.delay_test.due(now)) {
        g_sound.delay_test.clicked(now, sound_engine().next_frame());
        audio::ui_sounds::play(audio::ui_sounds::Sound::Click);
    }

    // No light without a clock.
    if (clock.trust() == taunter::Trust::None) {
        return false;
    }

    const taunter::HeardLink& link = *sound_engine().heard_link();
    // When this picture is on the screen, and what is heard then.
    const std::int64_t shown = now + frontend::picture_delay().count();
    const double late = static_cast<double>(link.extra_ns.load()) * taunter::kOutputRate / 1e9
                        + static_cast<double>(link.limiter.load());

    return g_sound.delay_test.lit(clock.frame_at(shown) - late);
#else
    (void)on;
    return false;
#endif
}

void audio_tick() {
#ifdef OPENRAC_FRONTEND
    const bool feeds = g_sound.by_ticks && g_sound.output;

    // Only by its ticks a game with a window renders its sound here; a device pulls it otherwise, and a game in step
    // may say itself when a tick went by (sound_tick_in_step).
    if ((!audio_ticked() && !feeds) || !g_window || g_sound.in_step || g_sound.field < 0) {
        return;
    }

    // One tick's frames.
    const auto frames =
        static_cast<std::size_t>(field_rate().samples(g_sound.field++, taunter::kOutputRate));

    if (feeds) {
        static std::vector<float> mix;
        const taunter::Layout layout = g_sound.output->core().layout();

        mix.assign(frames * taunter::channels_of(layout), 0.0f);
        mix_output(mix, layout);
        g_sound.feed->push(mix, layout);
        return;
    }

    static std::vector<std::int16_t> samples;

    samples.resize(frames * 2);
    openrac_sound_render(samples.data(), samples.size() / 2);
    // OPENRAC_AUDIO_DUMP works here too: the tick's samples, as a device would have had them.
    open_dump();
    write_dump(samples);
#endif
}

#ifdef OPENRAC_FRONTEND
namespace {

// Tells the engine what is heard, or, for null, that there is no word of it any more.
void link_clock(const taunter::HeardClock* clock) {
    taunter::HeardLink* const link = sound_engine().heard_link();

    // Nobody hears this program.
    if (link == nullptr) {
        return;
    }

    link->limiter = static_cast<std::int64_t>(look_ahead());
    link->clock.store(clock, std::memory_order_release);
}

#if !defined(OPENRAC_IOS)
// Returns whether the run is to play to nobody: OPENRAC_AUDIO_OUTPUT=none, or a script's word for it to SDL.
bool plays_to_nobody() {
    // SDL_AUDIO_DRIVER, or SDL_AUDIODRIVER, its name before.
    const char* const driver = SDL_GetHint(SDL_HINT_AUDIO_DRIVER);

    return env::value(env::Var::AudioOutput) == "none"
           || (driver != nullptr && std::string_view(driver) == "dummy");
}
#endif

// Called by SDL as each event is queued: the sound rests while a phone's app is in the background. Android holds the
// game's thread there, so that would read it too late.
bool SDLCALL on_app_event(void* /*user*/, SDL_Event* event) {
    if (event->type == SDL_EVENT_WILL_ENTER_BACKGROUND) {
        g_sound.output->rest(true);
    } else if (event->type == SDL_EVENT_DID_ENTER_FOREGROUND) {
        g_sound.output->rest(false);
    }

    return true;
}

// Opens the output, which mixes by the engine's `timeline`, or goes by its own and plays what the ticks mixed. It opens
// its device by itself, and again when that is lost.
void open_output(taunter::Timeline& timeline) {
    const int ahead = ahead_ms();
    taunter::OutputParts parts;

#if defined(OPENRAC_IOS)
    parts.device = taunter::make_sdl_device();
#else
    parts.device = taunter::make_miniaudio_device(plays_to_nobody());
#endif
    parts.layout = wanted_layout();
    parts.render_for = &mix_output;

    if (g_sound.is_fed()) {
        g_sound.feed = std::make_unique<taunter::TickFeed>();
        parts.timeline = &g_sound.feed_time;
    } else {
        parts.timeline = &timeline;
        parts.begin = sound_engine().next_frame();
    }

    // The ticks did all of it.
    if (g_sound.by_ticks) {
        parts.render_for = [](std::span<float> out, taunter::Layout layout) {
            g_sound.feed->pull(out, layout);
        };
    }

    // On a Linux desktop SDL knows whom to ask: RealtimeKit.
    parts.ask_priority = [] {
        SDL_SetCurrentThreadPriority(SDL_THREAD_PRIORITY_TIME_CRITICAL);
    };

    // Asked for: a ring of that much less what a command and the limiter take. Else as much as it needs.
    if (ahead == 0) {
        parts.ring = 0;
    } else if (env::value(env::Var::AudioBufferMs)) {
        parts.ring = std::max<std::int64_t>(
            std::int64_t{ahead} * taunter::kOutputRate / 1000 - taunter::kQuantumFrames
                - static_cast<std::int64_t>(taunter::kLookAhead),
            taunter::kQuantumFrames
        );
    }

    g_sound.output = std::make_unique<taunter::Output>(std::move(parts));

    // What a tick has made counts as heard then: when a device plays it is another time on each computer.
    if (!g_sound.is_fed()) {
        openrac_sound_set_unheard(&unheard, g_sound.output.get());
        link_clock(&g_sound.output->core().heard());
    }

    SDL_AddEventWatch(&on_app_event, nullptr);
}

// Has the output play down to silence, so that nothing is cut off when it is closed. The next one
// comes up from there. It takes a few hundredths of a second.
void play_out() {
    // Nobody hears it.
    if (!g_sound.output || !g_sound.output->core().playing()) {
        return;
    }

    // For the quantum in work, the fade and the device's own buffer.
    constexpr std::int64_t kRestNs = 30'000'000;

    g_sound.quiet = true;
    SDL_DelayNS(
        static_cast<Uint64>(
            g_sound.output->core().ring_frames() * 1'000'000'000 / taunter::kOutputRate + kRestNs
        )
    );
}

// Closes the output, and waits for its threads. The engine has no clock from then on: commands act at the next mix, not
// at a time of day.
void close_output() {
    SDL_RemoveEventWatch(&on_app_event, nullptr);
    // The engine stops asking the output before the output goes.
    openrac_sound_set_unheard(nullptr, nullptr);
    link_clock(nullptr);
    g_sound.output.reset();

    // Those that the output went by.
    if (taunter::Timeline* const timeline = sound_engine().timeline()) {
        timeline->stop();
    }

    g_sound.feed_time.stop();
}

// Says once when the output's device went, and once when there is one.
void watch_output() {
    taunter::OutputCore& core = g_sound.output->core();
    const bool plays = core.playing();

    static std::uint32_t opens = 0;

    // Another one, maybe.
    if (std::exchange(opens, core.opens()) != core.opens() || plays != g_sound.plays) {
        g_sound.device = plays ? core.device().name : std::string();
    }

    // It does, and did not.
    if (std::exchange(g_sound.plays, plays) != plays && plays) {
        const taunter::DeviceInfo device = core.device();

        log::info(
            "sound: plays on \"{}\", {} Hz, {} frames at a time",
            device.name,
            device.rate,
            device.period
        );
    }

    static bool narrow = false;
    const bool in_stereo = plays && sound_in_stereo() && !frontend::split_screen();

    // Once each time.
    if (std::exchange(narrow, in_stereo) != in_stereo && in_stereo) {
        log::warn("sound: \"{}\" has too few speakers for surround sound: stereo", g_sound.device);
    }

    static std::string said;
    const std::string why = core.why_not();

    // A reason that was not said yet.
    if (std::exchange(said, why) != why && !why.empty()) {
        log::warn("no sound: {}; tried again", why);
    }
}

// Has each tick mix its own sound, or the output again. The output opens anew: it counts other frames.
void mix_by_ticks(bool on) {
    taunter::Timeline* const timeline = sound_engine().timeline();

    // A ticked run does so anyway, and nobody hears a program without an output.
    if (on == g_sound.by_ticks || !g_sound.output || timeline == nullptr) {
        return;
    }

    close_output();
    g_sound.by_ticks = on;
    openrac_stream_read_at_once(on ? 1 : 0);
    open_output(*timeline);
}

}  // namespace

void close_sound() {
    close_output();
    close_dump();
}

void open_sound() {
    open_dump();

    // Nobody hears a program without one.
    if (taunter::Timeline* const timeline = sound_engine().timeline()) {
        open_output(*timeline);
    }
}

void watch_sound() {
    // Without a window, or in a ticked run, there is no device to watch.
    if (g_sound.output) {
        watch_output();
        report_health();
    }
}
#endif

// ---- A game in step with another computer ----

void sound_in_step(bool on) {
#ifdef OPENRAC_FRONTEND
    const bool had_output = g_sound.output != nullptr;

    play_out();
    // From here on to the end nobody renders but this thread.
    close_output();
    g_sound.quiet = false;
    g_sound.in_step = on;
    // What is left in it is from a game before. The next output has a new one.
    g_sound.feed.reset();
#endif
    openrac_sound_in_step(on ? 1 : 0);

#ifdef OPENRAC_FRONTEND
    taunter::Timeline* const timeline = sound_engine().timeline();

    // A ticked run has none, nor one without a window.
    if (had_output && timeline != nullptr) {
        open_output(*timeline);
    }
#endif
}

void sound_tick_in_step() {
    // One tick's frames, two samples a frame: as many in each, whichever it is, since the other computer may count
    // its ticks from another one. The feed makes up for what that is off.
    static std::vector<float> samples(
        static_cast<std::size_t>(std::lround(taunter::kOutputRate / field_rate().hz())) * 2
    );

    openrac_sound_render_float(samples.data(), samples.size() / 2);

#ifdef OPENRAC_FRONTEND
    // Without an output nobody takes them.
    if (g_sound.feed != nullptr) {
        g_sound.feed->push(samples, taunter::Layout::Stereo);
    }
#endif
}

}  // namespace openrac::program

extern "C" void openrac_game_sound_by_ticks(int on) {
#ifdef OPENRAC_FRONTEND
    openrac::program::mix_by_ticks(on != 0);
#else
    (void)on;
#endif
}

extern "C" std::int64_t openrac_game_swap_audio_field(std::int64_t field) {
#ifdef OPENRAC_FRONTEND
    return std::exchange(openrac::program::g_sound.field, field);
#else
    (void)field;
    return 0;
#endif
}

extern "C" void openrac_game_infobot_sound(int opening) {
#ifdef OPENRAC_FRONTEND
    using namespace openrac::audio::ui_sounds;
    play(opening ? Sound::InfobotOpen : Sound::InfobotClose);
#else
    (void)opening;
#endif
}

extern "C" void openrac_game_special_sound(int item) {
#ifdef OPENRAC_FRONTEND
    // An item with no pickup sound of its own is said in the log.
    if (!openrac::audio::ui_sounds::play_pickup_audio(item)) {
        openrac::log::warn("Receiving audio unavailable for item {}", item);
    }
#else
    (void)item;
#endif
}

#ifndef OPENRAC_FRONTEND
extern "C" int openrac_game_special_available(int item) {
    (void)item;
    return 0;
}
#endif
