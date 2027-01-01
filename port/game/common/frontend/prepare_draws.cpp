// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The driver's work on shaders, done before the player sees a level (docs/port/RENDER_PERF.md).
//
// A first run makes the programs of the whole game (polaris/enhanced/renderer/programs_ahead.h) on
// the driver's workers. OpenRAC's logo stays, with a bar under it, until those a draw cannot do without
// are made (logo_intro.cpp), and the workers make the rest behind the game. With Enhanced graphics each level then makes what its load linked (prepare_draws), and what
// its first picture draws with, by drawing it unseen (prepare_picture), which is little or nothing
// by then. Later runs read what the first one made. All of it is behind the picture of the level's
// load: the logo and its bar come back only for a wait too long for that. Without Enhanced a load waits for the few parts its draws are linked from, or for whole pipelines where the driver
// links none.

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

#include <SDL3/SDL.h>

#include "common/log.h"
#include "common/stats.h"
#include "frontend.h"
#include "game/common/debug_overlay.h"
#include "game/common/frontend/scene_frame_internal.h"
#include "game/common/frontend/state.h"
#include "platform/pump.h"
#include "platform/window.h"
#include "polaris/core/settings/enhanced_rendering.h"
#include "polaris/gpu/submit.h"
#include "settings.h"

namespace openrac::frontend {
namespace {

using Clock = std::chrono::steady_clock;

// How long a wait keeps the window from answering, in seconds: a frame of the screen.
constexpr double kStep = 1.0 / 60.0;
// How long the picture before may stand still until the screen takes its place, in seconds.
constexpr double kStill = 3.0;
// The times the first picture is drawn unseen: the later ones have the last one's history to read,
// which some passes draw with.
constexpr int kUnseenPictures = 3;

// Returns the seconds since `start`.
double since(Clock::time_point start) {
    return std::chrono::duration<double>(Clock::now() - start).count();
}

// Returns whether the player's next picture is drawn with Enhanced graphics.
bool enhanced() {
    return enhanced_graphics_available() && settings::get().enhanced_graphics;
}

// The logo over the window while the work goes on (LogoScreen), with a bar that never goes back, out
// of black at first and into it at the end.
class WaitScreen {
public:
    // Shows one frame of it, the bar on its way to the share `done`. False once the window is
    // closed.
    bool show(float done) {
        constexpr float kFade = 1.0f / 15.0f;  // Of the way out of black, a frame.

        m_black = std::max(0.0f, m_black - kFade);

        return m_logo.show(m_black, done);
    }

    // Fills the bar and lets the screen go dark. False once the window is closed.
    bool finish() {
        constexpr float kFade = 1.0f / 15.0f;

        // The bar's last way.
        do {
            // Closed.
            if (!show(1.0f)) {
                return false;
            }
        } while (!m_logo.filled());

        // The fade.
        while (m_black < 1.0f) {
            m_black = std::min(1.0f, m_black + kFade);

            // Closed.
            if (!m_logo.show(m_black, 1.0f)) {
                return false;
            }
        }

        return true;
    }

private:
    LogoScreen m_logo{true};
    float m_black = 1.0f;  // How far to black it is.
};

// What a wait is for: with Enhanced all of a level's, but never all of the whole game's.
renderer::gpu::Prepare wanted_now() {
    return enhanced() && !g->programs_ahead ? renderer::gpu::Prepare::Everything
                                            : renderer::gpu::Prepare::Drawable;
}

// Lets the whole game's programs go, if they were asked for. The levels take them from there.
// `whole`: all of them are made.
void release_programs(bool whole) {
    // Asked for in this run.
    if (g->programs_ahead) {
        run_graphics([whole] { g->programs_ahead->release(whole); });
        g->programs_ahead.reset();
    }
}

// One wait for the driver's work, with the screen over it if it is a long one.
class Wait {
public:
    // Asks for the programs of the whole game, if this machine never made them, which takes the
    // wait to the share `to`.
    void link_programs(float to) {
        // Earlier runs made them.
        if (!g->programs_ahead && !start_programs_ahead()) {
            return;
        }

        // Each step, until all are linked, or the window is closed.
        for (float done = 0.0f; done < 1.0f && !m_closed;) {
            step(to * done);
            run_graphics([&] { done = g->programs_ahead->link(kStep); });
        }
    }

    // Waits for the work asked of the driver, which takes the wait from the share `from` to `to`.
    void finish_draws(float from, float to) {
        const auto wanted = wanted_now();

        // Each step, until all is made or the window is closed.
        while (!m_closed) {
            float done = 1.0f;

            run_graphics([&] { done = renderer::gpu::prepare_draws(kStep, wanted); });

            // All made.
            if (done >= 1.0f) {
                break;
            }

            step(from + (to - from) * done);
        }
    }

    // Waits for it no longer than the picture before may stand still, without the screen.
    void start_draws() {
        const auto wanted = wanted_now();

        // Each step, for that long.
        while (since(m_started) < kStill) {
            float done = 1.0f;

            run_graphics([&] { done = renderer::gpu::prepare_draws(kStep, wanted); });

            // All made.
            if (done >= 1.0f) {
                return;
            }

            stay_awake();
        }
    }

    // Ends it, the screen going dark.
    void finish() {
        // No screen: nothing to end.
        if (!m_screen) {
            return;
        }

        m_closed = m_closed || !m_screen->finish();

        // The game's own loop reads the quit and ends the run.
        if (m_closed) {
            SDL_Event quit;

            SDL_zero(quit);
            quit.type = SDL_EVENT_QUIT;
            SDL_PushEvent(&quit);
        }

        log::info("shaders made in {:.1f} s behind their screen", since(m_started));
    }

private:
    // Reads the window's events, which only the main thread may ask for.
    static void stay_awake() {
        // Not a worker's wait.
        if (SDL_IsMainThread()) {
            platform::pump_events();
        }
    }

    // Shows the wait's state, the share `done` made; the caller works on in between.
    void step(float done) {
        // A run without a window, one that ends, or a short wait, which keeps the picture the
        // player sees: only the events are read.
        if (!covers() || (!m_screen && since(m_started) <= kStill)) {
            stay_awake();
            return;
        }

        // The first frame of the screen.
        if (!m_screen) {
            m_screen.emplace();
        }

        m_closed = !m_screen->show(done);
    }

    // Whether the wait may have the screen over it.
    [[nodiscard]] bool covers() const { return g->window && !m_closed; }

    Clock::time_point m_started = Clock::now();
    std::optional<WaitScreen> m_screen;
    bool m_closed = false;  // The window was closed meanwhile.
};

}  // namespace

void prepare_programs() {
    run_graphics([on = enhanced(), msaa = settings::get().msaa] {
        renderer::gpu::prepare_enhanced(on);

        // Enhanced reads the world's depth, so its target has no multisampling.
        renderer::gpu::expect_frame(on ? 0 : world_samples(msaa), hdr_frame());
    });
}

bool start_programs_ahead() {
    const bool on = renderer::enhanced_rendering_available();

    // Earlier runs made them.
    if (!renderer::gpu::wants_programs(on)) {
        return false;
    }

    prepare_programs();
    run_graphics([on] { g->programs_ahead.emplace(on); });

    return true;
}

float go_on_with_programs_ahead() {
    constexpr float kLinked = 0.05f;  // The share of the wait that linking takes.
    float done = 0.0f;

    run_graphics([&done] {
        const float linked = g->programs_ahead->link(kStep / 2.0);

        done = linked < 1.0f
                   ? linked * kLinked
                   : std::lerp(
                         kLinked,
                         1.0f,
                         renderer::gpu::prepare_draws(0.0, renderer::gpu::Prepare::Drawable)
                     );
    });

    return done;
}

void finish_programs_ahead() {
    // Made already.
    if (!g->programs_ahead) {
        return;
    }

    // A place that is not played in goes on without them.
    if (g->playable) {
        Wait wait;

        wait.finish_draws(0.0f, 1.0f);
        wait.finish();
    }

    bool all = false;

    run_graphics([&all] {
        all = g->programs_ahead->linked()
              && renderer::gpu::prepare_draws(0.0, renderer::gpu::Prepare::Everything) >= 1.0f;
    });
    // The level takes them from here with what is made, and prepare_draws asks for a rest again.
    release_programs(all);
}

void prepare_draws() {
    constexpr float kLinked = 0.05f;  // The share of the wait that linking takes.
    const bool menus = g->backdrop.drawing || g->render.profile->level_is_menus(g->loaded);
    Wait wait;

    wait.link_programs(kLinked);

    // A playable world covers its first draws with the loading screen. The title takes a moment, and
    // the menus keep taking input while the driver works.
    if (g->playable) {
        wait.finish_draws(kLinked, 1.0f);
    } else if (!menus) {
        wait.start_draws();
    }

    g->making_draws = menus || g->programs_ahead.has_value();
    wait.finish();
    g->pictures_ready.reset();

    // The visible menu frames exercise first draws without rendering three extra copies.
    if (g->making_draws && !g->playable && enhanced()) {
        g->pictures_ready = g->loaded;
    }
}

void prepare_picture() {
    // Vulkan polls its workers at zero budget. OpenGL rehearses at most one draw.
    if (g->making_draws) {
        // The whole game's are made once, so at their best.
        const auto wanted = enhanced() || g->programs_ahead ? renderer::gpu::Prepare::Everything
                                                            : renderer::gpu::Prepare::Drawable;

        run_graphics([wanted] {
            g->making_draws = renderer::gpu::prepare_draws(0.0, wanted) < 1.0f;
        });

        // The last of it is made.
        if (!g->making_draws) {
            release_programs(true);
        }
    }

    // Classic needs no unseen pictures. Enhanced turned on later has its work to do.
    if (!settings::get().enhanced_graphics) {
        // Turned off just now.
        if (g->pictures_ready) {
            prepare_programs();
        }

        g->pictures_ready.reset();
        return;
    }

    // 0x1F is the world layers (kWorldLayers).
    const bool world = enhanced() && g->kept->has_camera && (g->kept->draws & 0x1Fu) != 0;

    // Done for this level, no world to draw yet, or a mod whose views want each frame drawn once.
    if (g->pictures_ready == g->loaded || !world || views_wanted()) {
        return;
    }

    const stats::Scope scope("unseen pictures");
    Wait wait;

    prepare_programs();

    // The most of the work: the programs that Enhanced turned on in play has only now.
    constexpr float kLinked = 0.05f;
    constexpr float kPrograms = 0.7f;

    wait.link_programs(kLinked);
    wait.finish_draws(kLinked, kPrograms);

    // Each picture makes the programs and pipelines it is the first to use.
    for (int i = 0; i < kUnseenPictures; ++i) {
        const auto share = [](int pictures) {
            return std::lerp(
                kPrograms, 1.0f, static_cast<float>(pictures) / static_cast<float>(kUnseenPictures)
            );
        };

        draw_unseen();
        wait.finish_draws(share(i), share(i + 1));
    }

    wait.finish();
    g->making_draws = g->programs_ahead.has_value();
    g->pictures_ready = g->loaded;
}

}  // namespace openrac::frontend
