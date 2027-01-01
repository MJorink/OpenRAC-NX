// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// openrac/sound_engine.h, the games' door to the sound: each call checks its arguments and goes to
// the one engine (taunter/api/engine.h). No exception passes it: the call then gives its failure
// value, with the reason in the log. There is no sound code here.

#include "openrac/sound_engine.h"

#include <cmath>
#include <cstring>
#include <limits>
#include <span>
#include <vector>

#include "common/c_boundary.h"
#include "common/env.h"
#include "common/log.h"
#include "game/common/sound_host.h"
#include "openrac/game_host.h"
#include "taunter/api/engine.h"
#include "taunter/streams/scene_sync.h"

namespace {

using openrac::c_boundary::call;
using openrac::taunter::Engine;
using openrac::taunter::SoundParams;
using openrac::taunter::StreamRequest;
using openrac::taunter::StreamState;

static_assert(OPENRAC_SOUND_SNAPSHOT_SIZE == openrac::taunter::kSnapshotBytes);
static_assert(OPENRAC_STREAM_TAG == openrac::taunter::kStreamTag);

// What is said of the program before its engine is made.
struct Asked {
    openrac::taunter::GameSound game;  // Which game it is.
    bool silent = false;               // Nobody hears it.
    bool made = false;                 // The engine is made, and takes no more of this.
};

// Returns it. The game's thread's.
Asked& asked() {
    static Asked all;

    return all;
}

// This program as the engine asks for it: the disc and the mods folder of game_host.h.
openrac::taunter::Host game_host() {
    return {
        .disc_available = [] { return openrac_disc_available() != 0; },
        .read_disc = [](std::uint64_t at,
                        void* dst,
                        std::size_t size) { return openrac_disc_read(at, dst, size) != 0; },
        .read_disc_some =
            [](std::uint64_t at, void* dst, std::size_t size) {
                return static_cast<std::size_t>(openrac_disc_read_some(at, dst, size));
            },
        .mods_dir = [] { return openrac_game_mods_dir; },
        .mods_generation = [] { return openrac_game_mods_generation; },
        .game = asked().game,
        .silent = asked().silent,
    };
}

// The program's engine.
Engine& engine() {
    return openrac::sound_engine();
}

// Whether a movie's picture can follow its sound: something mixes it, at the game's own pace.
bool movie_can_be_followed() {
    const openrac::taunter::HeardLink* const link = engine().heard_link();

    // The ticks, however fast they are.
    if (engine().streams().reads_at_once()) {
        return true;
    }

    // An output; a game that is run faster than its pace would only wait for it.
    return link != nullptr && link->clock.load(std::memory_order_acquire) != nullptr
           && !openrac::env::flag(openrac::env::Var::Uncapped);
}

// Whether `group` is one of the library's volume groups.
bool is_group(std::int32_t group) {
    return group >= 0 && static_cast<std::size_t>(group) < openrac::taunter::kVolumeGroups;
}

// Returns the 32-bit word `i` of `data`, in the host's byte order.
std::int32_t word(const std::uint8_t* data, std::uint32_t i) {
    std::int32_t v;

    std::memcpy(&v, data + i * 4, 4);
    return v;
}

}  // namespace

// Never destroyed: the output's thread may still render while the program exits.
Engine& openrac::sound_engine() {
    static Engine* const made = [] {
        asked().made = true;

        return taunter::make_engine(game_host()).release();
    }();

    return *made;
}

void openrac::set_game_sound(const taunter::GameSound& game) {
    asked().game = game;
}

extern "C" {

void openrac_sound_silent(void) {
    // It goes on as it is then, which costs time and memory alone.
    if (asked().made) {
        openrac::log::warn("sound: a program nobody hears has its engine already");
    }

    asked().silent = true;
}

uint32_t openrac_sound_load_bank(const void* bytes, size_t size) {
    return call("openrac_sound_load_bank", 0u, [&] {
        return engine().sounds().load_bank({static_cast<const std::uint8_t*>(bytes), size});
    });
}

uint32_t openrac_sound_load_bank_from_disc(uint32_t sector, uint32_t offset) {
    return call("openrac_sound_load_bank_from_disc", 0u, [&] {
        return engine().sounds().load_bank_from_disc(sector, offset);
    });
}

void openrac_sound_unload_bank(uint32_t bank) {
    call("openrac_sound_unload_bank", [&] { engine().sounds().unload_bank(bank); });
}

size_t openrac_sound_snapshot_size(void) {
    return OPENRAC_SOUND_SNAPSHOT_SIZE;
}

int openrac_sound_snapshot_save(void* output, size_t capacity) {
    return call("openrac_sound_snapshot_save", -1, [&] {
        return engine().save_snapshot({static_cast<std::uint8_t*>(output), capacity}) ? 0 : -1;
    });
}

int openrac_sound_snapshot_load(const void* input, size_t size) {
    return call("openrac_sound_snapshot_load", -1, [&] {
        return engine().load_snapshot({static_cast<const std::uint8_t*>(input), size}) ? 0 : -1;
    });
}

void openrac_sound_in_step(int in_step) {
    call("openrac_sound_in_step", [&] { engine().go_in_step(in_step != 0); });
}

size_t openrac_sound_handles_save(void* output, size_t capacity) {
    if (output == nullptr) {
        return 0;
    }

    return call("openrac_sound_handles_save", std::size_t{0}, [&] {
        return engine().save_handles({static_cast<std::uint8_t*>(output), capacity});
    });
}

int openrac_sound_handles_load(const void* input, size_t size) {
    if (input == nullptr) {
        return -1;
    }

    return call("openrac_sound_handles_load", -1, [&] {
        return engine().load_handles({static_cast<const std::uint8_t*>(input), size}) ? 0 : -1;
    });
}

void openrac_sound_heard(uint32_t sound, int32_t volume) {
    call("openrac_sound_heard", [&] { engine().sounds().set_heard(sound, volume); });
}

void openrac_sound_set_playback_mode(int32_t mode) {
    // The first two libraries leave both tones and recordings as they are. In the third the modes but mono are placed
    // alike here: how a surround decoder hears them is the only difference.
    if (asked().game.library == openrac::taunter::LibraryVersion::Third) {
        call("openrac_sound_set_playback_mode", [&] { engine().sounds().set_mono(mode == 1); });
    }
}

void openrac_sound_stop_groups(uint32_t mask) {
    call("openrac_sound_stop_groups", [&] { engine().sounds().stop_groups(mask); });
}

uint32_t openrac_sound_play(
    uint32_t bank, int32_t sound, int32_t volume, int32_t pan, int32_t pitch_mod, int32_t pitch_bend
) {
    return call("openrac_sound_play", 0u, [&] {
        return engine().sounds().play(bank, sound, SoundParams{volume, pan, pitch_mod, pitch_bend});
    });
}

uint32_t openrac_sound_set_params(
    uint32_t sound, int32_t mask, int32_t volume, int32_t pan, int32_t pitch_mod, int32_t pitch_bend
) {
    return call("openrac_sound_set_params", 0u, [&] {
        return engine().sounds().set_params(
            sound, mask, SoundParams{volume, pan, pitch_mod, pitch_bend}
        );
    });
}

void openrac_sound_set_reverb(
    int32_t core, int32_t type, int32_t depth, int32_t delay, int32_t feedback
) {
    (void)core;
    call("openrac_sound_set_reverb", [&] {
        engine().sounds().set_reverb(type, depth, delay, feedback);
    });
}

void openrac_sound_auto_reverb(int32_t core, int32_t depth, int32_t delta) {
    (void)core;
    call("openrac_sound_auto_reverb", [&] { engine().sounds().glide_reverb(depth, delta); });
}

void openrac_sound_set_ducker(
    uint32_t index, int32_t source, uint32_t targets, int32_t level, int32_t down, int32_t up
) {
    // The library has four, and passes over any other.
    if (index >= openrac::taunter::kDuckers) {
        return;
    }

    call("openrac_sound_set_ducker", [&] {
        engine().sounds().set_ducker(
            index, {.source = source, .targets = targets, .level = level, .down = down, .up = up}
        );
    });
}

int openrac_sound_playing(uint32_t sound) {
    return call("openrac_sound_playing", 0, [&] {
        return engine().sounds().playing(sound) ? 1 : 0;
    });
}

void openrac_sound_stop(uint32_t sound) {
    call("openrac_sound_stop", [&] { engine().sounds().stop(sound); });
}

void openrac_sound_stop_all(void) {
    call("openrac_sound_stop_all", [] { engine().sounds().stop_all(); });
}

void openrac_sound_set_master_volume(int32_t group, int32_t volume) {
    // A group the library has not got is ignored.
    if (!is_group(group)) {
        return;
    }

    call("openrac_sound_set_master_volume", [&] {
        engine().sounds().set_group_volume(group, volume);
    });
}

void openrac_sound_set_stream_gain(int32_t group, float gain) {
    // A group the library has not got, or a gain that is not a number, is ignored.
    if (!is_group(group) || !std::isfinite(gain)) {
        return;
    }

    call("openrac_sound_set_stream_gain", [&] { engine().streams().set_group_gain(group, gain); });
}

void openrac_sound_pause_groups(uint32_t mask) {
    call("openrac_sound_pause_groups", [&] { engine().sounds().pause_groups(mask); });
}

void openrac_sound_continue_groups(uint32_t mask) {
    call("openrac_sound_continue_groups", [&] { engine().sounds().continue_groups(mask); });
}

void openrac_sound_pause(uint32_t sound, int paused) {
    call("openrac_sound_pause", [&] { engine().sounds().pause(sound, paused != 0); });
}

void openrac_sound_set_global_register(int32_t number, int32_t value) {
    call("openrac_sound_set_global_register", [&] {
        engine().sounds().set_register(number, static_cast<std::int8_t>(value));
    });
}

uint32_t openrac_sound_command(uint32_t command, const void* data, uint32_t size) {
    const auto* d = static_cast<const std::uint8_t*>(data);

    // The commands the game batches; each reads its arguments as 32-bit words.
    switch (command) {
        case OPENRAC_SND_PLAY_VOL_PAN_PMPB:  // bank, sound, volume, pan, pitch mod, pitch bend
            // Six words, or the request is not whole and plays nothing.
            if (size >= 24) {
                return openrac_sound_play(
                    static_cast<uint32_t>(word(d, 0)),
                    word(d, 1),
                    word(d, 2),
                    word(d, 3),
                    word(d, 4),
                    word(d, 5)
                );
            }

            return 0;
        case OPENRAC_SND_SET_SOUND_PARAMS:  // handle, mask, volume, pan, pitch mod, pitch bend
            // Six words, or the request is not whole and changes nothing.
            if (size >= 24) {
                return openrac_sound_set_params(
                    static_cast<uint32_t>(word(d, 0)),
                    word(d, 1),
                    word(d, 2),
                    word(d, 3),
                    word(d, 4),
                    word(d, 5)
                );
            }

            return 0;
        // snd_SetReverbEx: the reverb a level, a reverb box or a cutscene asks for (RAC1 sends it
        // only through the batch).
        case OPENRAC_SND_SET_REVERB_EX:  // core, type, depth, delay, feedback
            // Five words, or the request is not whole and sets nothing.
            if (size >= 20) {
                openrac_sound_set_reverb(
                    word(d, 0), word(d, 1), word(d, 2), word(d, 3), word(d, 4)
                );
            }

            return 0;
        // A command the port does not take answers 0.
        default:
            return 0;
    }
}

uint32_t openrac_stream_play_stereo(
    uint32_t sector,
    uint32_t left_sector,
    int32_t volume,
    int32_t group,
    uint32_t queue_on,
    uint32_t flags
) {
    return call("openrac_stream_play_stereo", 0u, [&] {
        return engine().streams().play(
            StreamRequest{
                .sector = sector,
                .left_sector = left_sector,
                .volume = volume,
                .group = group,
                .queue_on = queue_on,
                .paused = (flags & 1) != 0,
                .loop = (flags & 4) != 0,
                // The library doubles a mono recording's voice when it is told to.
                .one_voice = left_sector == 0 && (flags & 0x20) == 0,
            }
        );
    });
}

uint32_t openrac_stream_play(
    uint32_t sector, int32_t volume, int32_t group, uint32_t queue_on, uint32_t flags
) {
    return openrac_stream_play_stereo(sector, 0, volume, group, queue_on, flags);
}

void openrac_sound_stop_readers() {
    call("openrac_sound_stop_readers", [] { engine().streams().stop_readers(); });
}

void openrac_stream_read_at_once(int at_once) {
    call("openrac_stream_read_at_once", [&] { engine().streams().read_at_once(at_once != 0); });
}

int openrac_stream_live(uint32_t stream) {
    return call("openrac_stream_live", 0, [&] { return engine().streams().live(stream) ? 1 : 0; });
}

int openrac_stream_buffered(uint32_t stream) {
    return call("openrac_stream_buffered", 0, [&] {
        return engine().streams().buffered(stream) ? 1 : 0;
    });
}

int32_t openrac_stream_remaining_ms(uint32_t stream) {
    return call("openrac_stream_remaining_ms", 0, [&] {
        return engine().streams().remaining_ms(stream);
    });
}

int32_t openrac_stream_track_count(uint32_t stream) {
    return call("openrac_stream_track_count", 0, [&] {
        return engine().streams().track_count(stream);
    });
}

void openrac_stream_stop(uint32_t stream) {
    call("openrac_stream_stop", [&] { engine().streams().stop(stream); });
}

void openrac_music_hold(int held) {
    call("openrac_music_hold", [&] { engine().streams().hold_music(held != 0); });
}

void openrac_stream_pause(uint32_t stream, int paused) {
    call("openrac_stream_pause", [&] { engine().streams().pause(stream, paused != 0); });
}

void openrac_stream_set_volume(uint32_t stream, int32_t volume) {
    call("openrac_stream_set_volume", [&] { engine().streams().set_volume(stream, volume); });
}

int openrac_stream_states(openrac_stream_state* states, int max) {
    // No room: nothing to ask for.
    if (max <= 0) {
        return 0;
    }

    return call("openrac_stream_states", 0, [&] {
        std::vector<StreamState> found(static_cast<std::size_t>(max));

        found.resize(engine().streams().states(found));

        // Each as the contract's struct has it.
        for (const StreamState& s : found) {
            *states++ = {s.handle, s.newest, s.group, s.rate, s.paused ? 1 : 0, s.heard};
        }

        return static_cast<int>(found.size());
    });
}

void openrac_sound_hold(int held) {
    call("openrac_sound_hold", [&] { engine().hold(held != 0); });
}

void openrac_sound_ticked(void) {
    call("openrac_sound_ticked", [] { engine().ticked(); });
}

int64_t openrac_sound_stall_ns(void) {
    return call("openrac_sound_stall_ns", 0, [] { return engine().stall_ns(); });
}

int64_t openrac_sound_take_held_ns(void) {
    return call("openrac_sound_take_held_ns", 0, [] { return engine().take_held_ns(); });
}

void openrac_sound_render_float(float* interleaved, size_t frames) {
    call("openrac_sound_render_float", [&] { engine().render({interleaved, frames * 2}); });
}

void openrac_sound_render(int16_t* interleaved, size_t frames) {
    call("openrac_sound_render", [&] { engine().render_limited({interleaved, frames * 2}); });
}

void openrac_sound_limited(size_t limited, float lowest) {
    call("openrac_sound_limited", [&] { engine().count_limited(limited, lowest); });
}

void openrac_sound_set_unheard(size_t (*unheard)(void* user), void* user) {
    call("openrac_sound_set_unheard", [&] { engine().set_unheard(unheard, user); });
}

void openrac_sound_apply_settings(const openrac_sound_settings* settings) {
    // The player's volumes, held to what they can be.
    const auto volume = [](float value) {
        return std::isfinite(value) ? std::clamp(value, 0.0f, 1.0f) : 1.0f;
    };

    call("openrac_sound_apply_settings", [&] {
        engine().apply({
            .effects = volume(settings->effects),
            .music = volume(settings->music),
            .speech = volume(settings->speech),
            .movies = volume(settings->movies),
            .menu = volume(settings->menu),
            .chat = volume(settings->chat),
            .original_filter = settings->original_filter != 0,
            .effects_on = settings->effects_on,
        });
    });
}

int openrac_sound_mod_add(const int16_t* samples, size_t frames, int channels, uint32_t rate) {
    // Nothing to keep, or a shape the mixer cannot play: refused.
    if (samples == nullptr || frames == 0 || (channels != 1 && channels != 2) || rate == 0) {
        return -1;
    }

    return call("openrac_sound_mod_add", -1, [&] {
        return engine().mods().add(
            {samples, frames * static_cast<std::size_t>(channels)}, channels, rate
        );
    });
}

uint32_t openrac_sound_mod_play(int sound, float volume, float pitch, int loop) {
    return call("openrac_sound_mod_play", 0u, [&] {
        return engine().mods().play(sound, volume, pitch, loop != 0);
    });
}

int openrac_sound_mod_set(uint32_t voice, float volume, float pitch) {
    return call("openrac_sound_mod_set", 0, [&] {
        return engine().mods().set(voice, volume, pitch) ? 1 : 0;
    });
}

void openrac_sound_mod_stop(uint32_t voice) {
    call("openrac_sound_mod_stop", [&] { engine().mods().stop(voice); });
}

void openrac_movie_sound_begin(void) {
    call("openrac_movie_sound_begin", [] {
        // Nobody hears a program without one, as in the calls below.
        if (openrac::taunter::MovieSound* const movie = engine().movie()) {
            movie->begin();
        }
    });
}

size_t openrac_movie_sound_push(const int16_t* interleaved, size_t frames) {
    return call("openrac_movie_sound_push", std::size_t{0}, [&] {
        openrac::taunter::MovieSound* const movie = engine().movie();

        return movie != nullptr ? movie->push({interleaved, frames * 2}) : 0;
    });
}

size_t openrac_movie_sound_queued(void) {
    // Without an answer the player must not push for ever.
    constexpr std::size_t kNoRoom = std::numeric_limits<std::size_t>::max();

    return call("openrac_movie_sound_queued", kNoRoom, [] {
        const openrac::taunter::MovieSound* const movie = engine().movie();

        return movie != nullptr ? movie->queued() : kNoRoom;
    });
}

double openrac_movie_sound_heard(int64_t ahead_ns) {
    return call("openrac_movie_sound_heard", -1.0, [&] {
        openrac::taunter::MovieSound* const movie = engine().movie();

        return movie != nullptr && movie_can_be_followed() ? movie->heard(ahead_ns) : -1.0;
    });
}

void openrac_movie_sound_stop(void) {
    call("openrac_movie_sound_stop", [] {
        if (openrac::taunter::MovieSound* const movie = engine().movie()) {
            movie->stop();
        }
    });
}

}  // extern "C"
