// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// frontend::play_intro (frontend.h): OpenRAC's logo on black at the start of a play the launcher
// started, and the same logo over a long wait later (LogoScreen). On a first run a bar under the logo
// shows how far the shaders are (prepare_draws.cpp), and the logo stays until the game can draw with
// them. The logo is docs/assets/openrac-logo-dark.svg, embedded by cmake/Games.cmake. The frames go
// through show_picture, as a boot still does, so the game's own frames are untouched.

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <SDL3/SDL.h>

#include "common/log.h"
#include "frontend.h"
#include "game/common/frontend/state.h"
#include "game/common/intro.h"
#include "platform/launcher_session.h"
#include "platform/window.h"

// The logo's bytes (cmake/Games.cmake, openrac_intro_logo).
// NOLINTBEGIN(readability-identifier-naming): CMake-generated symbols, frozen names (Games.cmake)
extern const unsigned char openrac_intro_logo_svg[];
extern const unsigned int openrac_intro_logo_svg_size;

// NOLINTEND(readability-identifier-naming)

namespace openrac::frontend {
namespace {

// One intro frame each 60th of a second, whatever the swap waits for.
constexpr std::chrono::microseconds kFrameTime{16'667};

// Set by the event watch when the player presses something; read by the intro's loop.
std::atomic_bool g_skipped = false;

// SDL's event watch while the intro plays, on the thread that queues the event: a press ends it.
bool SDLCALL skip_on_press(void* /*user*/, SDL_Event* event) {
    // Any key, pad button, mouse button or finger counts; motion does not.
    switch (event->type) {
        case SDL_EVENT_KEY_DOWN:
        case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
        case SDL_EVENT_FINGER_DOWN:
            g_skipped = true;
            break;
        default:  // everything else leaves the intro playing
            break;
    }

    return true;
}

// The intro's picture, or nothing when the logo cannot be drawn.
std::vector<std::uint8_t> logo_picture(bool with_bar) {
    std::string why;

    std::vector<std::uint8_t> picture = intro::picture(
        std::string(
            reinterpret_cast<const char*>(openrac_intro_logo_svg), openrac_intro_logo_svg_size
        ),
        with_bar,
        why
    );

    // A logo that cannot be drawn leaves the start as it was before the intro.
    if (picture.empty()) {
        log::warn("intro: cannot draw the logo ({}); no intro", why);
    }

    return picture;
}

}  // namespace

LogoScreen::LogoScreen(bool with_bar) : m_picture(logo_picture(with_bar)) {}

bool LogoScreen::show(float black, std::optional<float> done) {
    constexpr float kStep = 0.1f;    // The share of its way that the bar covers in a frame.
    constexpr float kLast = 0.002f;  // Its last bit is covered at once.

    // No logo: only the window's events are read.
    if (!ok()) {
        m_shown = m_target;
        return picture_events();
    }

    // Something is made: the bar, on its way.
    if (done) {
        m_target = std::max(m_target, *done);
        const float way = m_target - m_shown;

        m_shown = way < kLast ? m_target : m_shown + way * kStep;
        intro::draw_bar(m_picture, m_shown);
    }

    // No touch pad or overlay over the logo.
    const bool before = std::exchange(g->intro_playing, true);
    const bool open = show_picture(m_picture.data(), intro::kWidth, intro::kHeight, black);

    g->intro_playing = before;

    return open;
}

void play_intro() {
    // Only a play the launcher started has an intro.
    if (!platform::launcher_session::active()) {
        return;
    }

    // No window to show it in.
    if (!g) {
        take_screen();
        return;
    }

    // The share made of a first run's shaders; none to make, no bar.
    std::optional<float> done;

    // A first run.
    if (start_programs_ahead()) {
        done = 0.0f;
    }

    LogoScreen screen(done.has_value());

    // Nothing to show: the game starts as it did.
    if (!screen.ok()) {
        take_screen();
        return;
    }

    const double fade_out_at = intro::kFadeIn + intro::kHold;
    const double length = fade_out_at + intro::kFadeOut;
    auto started = std::chrono::steady_clock::now();
    auto next = started;
    bool closed = false;
    bool skipping = false;

    g_skipped = false;
    SDL_AddEventWatch(skip_on_press, nullptr);

    // One picture a 60th of a second until the intro's time is up or the window closes.
    for (;;) {
        double seconds =
            std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();

        // Shaders are still made, or the bar is on its way: the logo stays.
        if (done && !skipping && !g_skipped) {
            // Not asked again once all is made.
            if (*done < 1.0f) {
                done = go_on_with_programs_ahead();
            }

            // The time stands still at the end of the hold.
            if (seconds > fade_out_at && (*done < 1.0f || !screen.filled())) {
                started += std::chrono::duration_cast<std::chrono::steady_clock::duration>(
                    std::chrono::duration<double>(seconds - fade_out_at)
                );
                seconds = fade_out_at;
            }
        }

        // A press goes straight to the fade out, from as bright as the picture is now.
        if (g_skipped && !skipping && seconds <= fade_out_at) {
            const double into_fade = intro::fade_out_time(intro::black_at(seconds));

            skipping = true;
            started -= std::chrono::duration_cast<std::chrono::steady_clock::duration>(
                std::chrono::duration<double>(fade_out_at + into_fade - seconds)
            );
            seconds = fade_out_at + into_fade;
        }

        // Past the fade out the picture is black, and the game's own start follows.
        if (seconds >= length) {
            break;
        }

        // A closed window ends the intro; the quit is pushed again for the game's loop below.
        if (!screen.show(intro::black_at(seconds), done)) {
            closed = true;
            break;
        }

        // A frame that took longer is not caught up with.
        next = std::max(next + kFrameTime, std::chrono::steady_clock::now());
        std::this_thread::sleep_until(next);
    }

    SDL_RemoveEventWatch(skip_on_press, nullptr);

    // The picture is black now: the window takes the screen, and a monitor that goes dark for a
    // moment hides nothing.
    take_screen();

    // The last picture is all black: it stays while the game loads, and the game starts from it.
    if (!closed && !screen.show(1.0f, std::nullopt)) {
        closed = true;
    }

    // The window was closed during the intro: the game's own loop reads the quit and ends.
    if (closed) {
        SDL_Event quit;

        SDL_zero(quit);
        quit.type = SDL_EVENT_QUIT;
        SDL_PushEvent(&quit);
    }
}

}  // namespace openrac::frontend
