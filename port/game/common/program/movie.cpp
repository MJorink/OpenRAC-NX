// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The game's movies in the window (program::play_movie, openrac_game_play_movie's body in
// program/game_host.cpp): a PSS movie read by sector from the disc's files, its picture shown and
// its sound played, blocking as the game's own player does. Without a window or without the movie
// support (OPENRAC_MOVIES) there is none, and the game goes on as if it had played.
// The player follows ReRAC's movie mode (ISC License): the comment above play_movie credits it.

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "common/breadcrumbs.h"
#include "common/log.h"
#include "common/precise_wait.h"
#include "openrac/frame.h"
#include "openrac/game_host.h"
#include "openrac/sound_engine.h"
#include "program/movie_clock.h"
#include "program/program.h"

#if defined(OPENRAC_FRONTEND) && defined(OPENRAC_MOVIES)
#include "frontend.h"
#include "game/common/frontend/touch_controls.h"
#include "game/common/sound_host.h"
#include "media/movie.h"
#include "settings.h"
#include "taunter/api/engine.h"
#include "taunter/streams/scene_sync.h"
#endif

namespace openrac::program {

namespace {

// Whether the movie at sector `lsn` is left out, logged: a custom map or --skip-movies asks for
// no movies.
bool left_out(std::uint32_t lsn) {
    // A custom map that asks for no movies goes on as if this one had been skipped.
    if (openrac_game_map != nullptr && openrac_game_map->skip_movies) {
        log::info("map {}: disc movie at sector {} omitted", openrac_game_map->name, lsn);
        return true;
    }

    // A development run with --skip-movies plays none.
    if (g_options.skip_movies) {
        log::info("movie at sector {}: skipped by --skip-movies (development probe)", lsn);
        return true;  // the same result as the movie player's Start-skip path
    }

    return false;
}

}  // namespace

#if defined(OPENRAC_FRONTEND) && defined(OPENRAC_MOVIES)
namespace {

// Reads the PSS movie of `bytes` bytes at sector `lsn` from the disc's files into `player`, with
// the ADPCM channel `channel`. False, with a warning logged, when it cannot be read or opened.
bool open_movie(
    std::optional<media::MoviePlayer>& player, std::uint32_t lsn, std::uint32_t bytes, int channel
) {
    // The PSS file, by sector from the disc's files (its lump, through the sector map).
    std::vector<std::uint8_t> file(bytes);

    // A movie that runs past the end of the disc's files (2048-byte sectors) is not played.
    if (!openrac_disc_read(static_cast<std::uint64_t>(lsn) * 2048, file.data(), file.size())) {
        log::warn("movie at sector {}: the disc's files end before it does", lsn);
        return false;
    }

    // A file the movie reader cannot open is warned about and not played.
    try {
        player.emplace(media::Movie::open(file, static_cast<std::uint8_t>(channel)));
    } catch (const std::exception& e) {
        log::warn("movie at sector {}: {}", lsn, e.what());
        return false;
    }

    return true;
}

// Logs the movie at sector `lsn` that is about to play: its size, rate and audio channel.
void log_movie(std::uint32_t lsn, const media::MoviePlayer& player) {
    const media::VideoSequence& sequence = player.movie().sequence();

    log::info(
        "movie at sector {}: {}x{}, {}/{} fps, audio channel {}",
        lsn,
        sequence.width,
        sequence.height,
        sequence.fps_num,
        sequence.fps_den,
        player.movie().audio_channel() ? int(*player.movie().audio_channel()) : -1
    );
}

// Returns where the sound engine takes a movie's sound; null in a run whose sound follows the game's ticks, which
// has no clock.
taunter::MovieSound* engine_sound() {
    const taunter::HeardLink* const link = sound_engine().heard_link();

    // Without an output nobody would hear it.
    if (link == nullptr || link->clock.load() == nullptr) {
        return nullptr;
    }

    return sound_engine().movie();
}

// Waits for the next blank at the console's field rate `rate`; the movie's loop calls it on the main
// thread.
void pace(FieldRate rate) {
    using namespace std::chrono;
    const auto now = steady_clock::now();

    // On the first blank, or more than 100 ms behind, the clock starts again from now.
    if (g_next_frame.time_since_epoch().count() == 0 || now > g_next_frame + milliseconds(100)) {
        g_next_frame = now;
    }

    g_next_frame += duration_cast<steady_clock::duration>(rate.period());
    precise_wait::until(g_next_frame);
    g_frame++;
}

// The touch pad shows its skip button while Start skips the movie.
struct TouchSkip {
    // Shows the skip button when `on`.
    explicit TouchSkip(bool on) { frontend::touch_controls::set_movie(on); }

    TouchSkip(const TouchSkip&) = delete;
    TouchSkip& operator=(const TouchSkip&) = delete;

    // Hides the skip button.
    ~TouchSkip() { frontend::touch_controls::set_movie(false); }
};

// The picture and everything recorded over it share the movie's shape.
struct MoviePlaying {
    MoviePlaying(bool on, bool anamorphic) : on(on) { frontend::set_movie_playing(on, anamorphic); }

    MoviePlaying(const MoviePlaying&) = delete;
    MoviePlaying& operator=(const MoviePlaying&) = delete;

    // Sets the window back.
    ~MoviePlaying() {
        // Only a movie this set to playing is set back.
        if (on) {
            frontend::set_movie_playing(false);
        }
    }

    bool on;  // True for a recorded movie.
};

// A movie as it plays: what it reads, where its sound goes, and what it has shown.
struct MovieRun {
    media::MoviePlayer& player;  // The movie; play_movie owns it.
    taunter::MovieSound* sound;  // Where its sound goes; null for a silent movie.
    std::uint32_t lsn;           // The movie's sector, for the log.
    int start_skips;             // Non-zero when Start skips the movie.
    FieldRate rate;              // The console's blanks a second.
    MovieClock clock;            // The sound handed over and heard.
    double audio_end;            // Seconds of the movie's sound; 0 for a silent movie.

    // A game that builds its own list draws the picture and text together.
    void (*overlay)(const std::uint8_t* rgba, int width, int height, int blanks);
    // For a recorded 4:3 picture the game supplies just the text.
    void (*captions)(int blanks);

    std::vector<std::int16_t> samples;               // Sound to hand over, two channels a frame.
    std::vector<std::uint8_t> rgba;                  // The picture shown, as RGBA.
    std::shared_ptr<const media::VideoFrame> shown;  // The picture shown; null before the first.
    double heard = 0.0;                              // Seconds of the movie's sound heard so far.
    std::uint16_t previous = 0xFFFF;  // no button held; the pad's bits are 0 when pressed

    [[nodiscard]] bool recorded() const { return overlay != nullptr || captions != nullptr; }
};

// Fills the engine's reserve of sound up again, and counts what of it is heard when a picture chosen now is on
// the screen.
void feed_engine(MovieRun& run) {
    const std::span<std::int16_t> samples(
        run.samples.data(), run.clock.wanted(run.sound->queued()) * 2
    );

    // Past the end of the audio stream this is silence, which keeps the clock going while the
    // video plays on.
    run.player.read_audio(samples);
    run.sound->push(samples);
    run.clock.heard_to(
        static_cast<std::uint64_t>(
            run.sound->heard(frontend::picture_delay().count()) * taunter::kOutputRate
        )
    );
}

// Hands the engine the sound it lacks, and moves `run.shown` on to the picture whose time is the
// one heard now.
void hear_and_pick(MovieRun& run) {
    // Without anything that takes the sound, each pass is one blank of the movie.
    if (run.sound != nullptr) {
        feed_engine(run);
    } else {
        run.clock.silent_blank();
    }

    run.heard = static_cast<double>(run.clock.heard()) / taunter::kOutputRate;
    auto frame = run.player.frame_at(run.heard);

    // No new picture yet keeps the last one up.
    if (frame) {
        run.shown = frame;
    }
}

// Like the games' list overlays, record the movie first, then the game font at the window's
// resolution. Over the last picture the closing fade covers both, with time held still.
void record_picture(const MovieRun& run, int blanks, std::uint32_t black) {
    constexpr std::uint32_t kMoviePicture = 0x4D4F5649u;

    openrac_frame_begin();
    openrac_frame_picture_set(
        kMoviePicture, run.rgba.data(), int(run.shown->width), int(run.shown->height)
    );
    openrac_frame_picture(kMoviePicture, nullptr, 0x80808080u, OPENRAC_BLEND_OPAQUE);
    run.captions(blanks);
    if (black != 0) {
        openrac_frame_fill(nullptr, black << 24, OPENRAC_BLEND_MIX);
    }
    openrac_frame_end();
    end_game_tick(true);  // Captures the recording, ticks the sound and paces the blank.
}

// Draws the picture shown, by the game or in the window, and runs or paces the blank of a game
// that draws it. Leaves the program when the window was closed.
void draw_blank(MovieRun& run) {
    // Nothing is drawn before the first picture is decoded.
    if (run.shown) {
        media::frame_to_rgba(*run.shown, run.rgba);

        // The game draws the picture itself, or the window shows it; a closed window leaves.
        if (run.overlay != nullptr) {
            run.overlay(
                run.rgba.data(),
                int(run.shown->width),
                int(run.shown->height),
                run.clock.take_blanks()
            );
        } else if (run.captions != nullptr) {
            record_picture(run, run.clock.take_blanks(), 0);
            return;
        } else if (!frontend::show_picture(
                       run.rgba.data(), int(run.shown->width), int(run.shown->height), 0.0f
                   )) {
            leave();
        }
    }

    // The game is not stalled while its movie plays, so its own sound plays on under the movie.
    openrac_sound_ticked();

    // The list the game's player sends each blank, as a tick of the game.
    if (run.overlay != nullptr && run.shown) {
        end_game_tick();
    } else if (run.recorded()) {
        // With no picture yet there is no tick to draw, so the blank is only paced.
        pace(run.rate);
    }
}

// Reads the pad on blank `blank` (from 0). True, logged, when Start is freshly pressed on a movie
// Start may skip.
bool start_skipped(MovieRun& run, std::uint64_t blank) {
    // Start skips when pressed during the movie: what is held as it starts is not a press.
    std::uint16_t buttons = 0xFFFF;  // no button held until the pad is read
    std::uint8_t analog[4];

    openrac_game_pad_through_mods(0, &buttons, analog);  // a mod's key bound to Start skips too

    // What is held on the first blank counts as held before, so it does not skip.
    if (blank == 0) {
        run.previous = buttons;
    }

    // Start is bit 0x0008 of the pad, 0 while pressed (documented).
    const bool start_now = (buttons & 0x0008) == 0;
    const bool start_before = (run.previous & 0x0008) == 0;

    run.previous = buttons;

    // Only a movie the game lets Start skip ends on a fresh press.
    if (run.start_skips && start_now && !start_before) {
        crash::breadcrumb(crash::BreadcrumbThread::Main, "movie skip requested");
        log::info("movie at sector {}: Start pressed (pad {:#06x})", run.lsn, buttons);
        return true;
    }

    return false;
}

// Whether the movie is over: its last picture shown and its sound heard to the end. The sound can
// run past the last picture by up to two seconds, and the last picture stays up meanwhile
// (measured: rac2 NTSC movies).
bool movie_over(const MovieRun& run) {
    return run.player.video_finished() && run.heard >= run.audio_end;
}

// Plays the movie a blank at a time until it is over or Start skips it. Returns 1 when skipped, 0
// when played to the end.
int run_blanks(MovieRun& run) {
    // One pass a vertical blank; it ends when the movie is over or Start skips it.
    for (std::uint64_t blank = 0;; ++blank) {
        hear_and_pick(run);

        // The movie is over: the fade below follows.
        if (movie_over(run)) {
            return 0;
        }

        draw_blank(run);

        // A fresh press of Start ends the movie here.
        if (start_skipped(run, blank)) {
            return 1;
        }

        // A movie the window shows itself is paced here, once a blank.
        if (!run.recorded()) {
            pace(run.rate);  // The overlay path already paced the blank above.
        }
    }
}

// FadeToBlack(4) over the last picture, then its closing black blank. A game that draws the
// picture itself is left on its last frame, which the game's own transition then follows.
void fade_out(MovieRun& run) {
    // Only a movie that showed a picture has one to fade.
    if (run.shown) {
        crash::breadcrumb(crash::BreadcrumbThread::Main, "movie fade-out started");
    }

    // Four fade steps and the black blank. A game with its own list handles its own transition.
    for (unsigned step = 0; step <= 4 && run.shown && run.overlay == nullptr; ++step) {
        const unsigned black = step >= 4 ? 128 : 32 * (step + 1);

        if (run.captions != nullptr) {
            record_picture(run, 0, black);
            continue;
        }

        frontend::show_picture(
            run.rgba.data(), int(run.shown->width), int(run.shown->height), float(black) / 128.0f
        );
        pace(run.rate);
    }
}

}  // namespace
#endif

/*
 * The movie player, after ReRAC's movie mode (crates/rc-game/src/movie_player.rs,
 * crates/rc-engine/src/movie_render.rs; ISC License, Copyright (c) 2026 ReRAC contributors):
 * the audio is the clock. Each vertical blank fills the device's reserve of the movie's 48 kHz
 * audio up again (program/movie_clock.h), and the picture shown is the one whose time holds the
 * sample being heard (what leaves the speaker, control/movie_feed.h), so picture and
 * sound cannot drift apart, nor slow down when the window draws fewer frames than the game has
 * blanks.
 * When the video ends, the last picture stays up until the sound has played out. Then, or when
 * skipped, it stays up for the console's FadeToBlack(4).
 */
int play_movie(
    uint32_t lsn,
    uint32_t bytes,
    int channel,
    int start_skips,
    void (*overlay)(const std::uint8_t* rgba, int width, int height, int blanks),
    void (*captions)(int blanks)
) {
    // A movie left out goes on as if it had been skipped: the movie player's Start-skip result.
    if (left_out(lsn)) {
        return 1;
    }
#if defined(OPENRAC_FRONTEND) && defined(OPENRAC_MOVIES)
    // With no window, no disc files or an empty movie there is nothing to show: the game goes on.
    if (!g_window || !openrac_disc_available() || bytes == 0) {
        return 0;
    }

    std::optional<media::MoviePlayer> player;

    // A movie that cannot be read or opened is not played; open_movie said why.
    if (!open_movie(player, lsn, bytes, channel) || !player) {
        return 0;
    }

    log_movie(lsn, *player);
    taunter::MovieSound* const sound = engine_sound();
    const FieldRate rate = field_rate();
    const MovieClock clock(taunter::kOutputRate, rate);

    // The sound is two channels a frame at the output rate.
    const double audio_end =
        static_cast<double>(player->movie().audio().size() / 2) / taunter::kOutputRate;

    MovieRun run{
        *player,
        sound,
        lsn,
        start_skips,
        rate,
        clock,
        audio_end,
        overlay,
        captions,
        std::vector<std::int16_t>(clock.reserve() * 2),
        {},
        {}
    };
    const TouchSkip touch_skip(start_skips != 0);
    const MoviePlaying movie_playing(run.recorded(), overlay != nullptr);

    if (sound != nullptr) {
        sound->begin();
    }

    const int skipped = run_blanks(run);

    // It stops at once: what is left of the reserve is not heard over the fade.
    if (sound != nullptr) {
        sound->stop();
    }

    fade_out(run);

    crash::breadcrumb(crash::BreadcrumbThread::Main, "movie returning to game");
    log::info("movie at sector {}: {}", lsn, skipped ? "skipped" : "played");
    return skipped;
#else
    (void)lsn;
    (void)bytes;
    (void)channel;
    (void)start_skips;
    (void)overlay;
    (void)captions;
    return 0;
#endif
}

}  // namespace openrac::program
