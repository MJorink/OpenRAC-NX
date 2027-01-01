// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// OPENRAC_TICK_PHASES=N (30..3600; off by default): where the game thread's time goes, tick by
// tick, logged every N ticks as a mean and a 95th percentile per phase. Diagnostic only: it reads
// the steady clock a few times a tick and changes nothing about what is drawn or when.
//
// A tick on the game thread is the game's own code (game: from vsync's return to its next call)
// and then vsync, which is split into:
//   prepare      frontend::prepare_frame, the next frame's CPU work while a render job is out
//   capture      frontend::frame less what is nested in it: reading the tick from the game's memory
//   render       drawing the frame on this thread (render_scene), or with the render worker only
//                handing it the snapshot
//   worker wait  waiting for the render worker to finish the frame before (finish_render)
//   present      present_frame: the frame to the screen, with the UI over it, and the swap
//   between      frames between ticks less what is nested in them, and pacing's own waits there
//   sleep        vsync's sleep until the next tick is due
//   other        the rest of vsync (sound, mods, counters)
// The phases add up to the whole tick. Only the game thread records: render_scene on the render
// worker is not timed here (OPENRAC_CPU_TIMING has it), and the GPU's time is not CPU time.
//
// Parts: narrower probes inside the phases (tick_phases::Part, named "phase: what"), each a tick's
// sum, logged on a second line after each report. They overlap the phases and each other as their
// code nests, so they need not add up to anything; a part that did not run in a tick counts 0.
//
// Long ticks: a tick with 4 ms more work (the whole less sleep and between) than usual has a line of its
// own, with the phases and parts that took 0.5 ms more than usual (the usual: a running average).

#pragma once

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <format>
#include <string>
#include <thread>

#include "common/log.h"
#include "common/sampler.h"
#include "common/timing_samples.h"

namespace openrac::frontend::tick_phases {

enum Phase : int {
    Game,
    Prepare,
    Capture,
    Render,
    WorkerWait,
    Present,
    Between,
    Sleep,
    Other,
    kPhases
};

inline constexpr std::array<const char*, kPhases> kNames = {
    "game", "prepare", "capture", "render", "worker wait", "present", "between", "sleep", "other"
};

using Clock = std::chrono::steady_clock;

// Ticks a report covers, or 0 when OPENRAC_TICK_PHASES is not set.
inline int every() {
    static const int n = [] {
        const char* v = std::getenv("OPENRAC_TICK_PHASES");
        const int asked = v != nullptr ? std::atoi(v) : 0;
        const int set = asked > 0 ? std::clamp(asked, 30, 3600) : 0;
        if (set != 0) {
            log::info(
                "frontend: tick phases every {} ticks (OPENRAC_TICK_PHASES; game-thread wall time "
                "per phase, diagnostic only)",
                set
            );
        }
        return set;
    }();
    return n;
}

// The most parts a run names; any after these are not timed.
inline constexpr int kMostParts = 40;

struct Tally {
    std::array<double, kPhases> tick{};  // this tick's milliseconds, by phase
    std::array<TimingSamples, kPhases> samples;
    TimingSamples whole;     // game + vsync: one tick's whole time
    TimingSamples presents;  // presents a tick
    unsigned tick_presents = 0;
    Clock::time_point entered{};  // vsync's start this tick
    Clock::time_point left{};     // vsync's return last tick
    std::thread::id game{};       // the thread that runs vsync: the only one that records
    // Parts, in the order first timed: name (a string literal), this tick's sum, the samples.
    std::array<const char*, kMostParts> part_names{};
    std::array<double, kMostParts> part_tick{};
    std::array<TimingSamples, kMostParts> part_samples;
    int parts = 0;
    unsigned ticks = 0;                   // since the start, as vsync counts them
    std::array<double, kPhases> usual{};  // running averages, for the long ticks
    std::array<double, kMostParts> usual_parts{};
};

// Game thread only.
inline Tally& tally() {
    static Tally t;
    return t;
}

inline double ms(Clock::duration d) {
    return std::chrono::duration<double, std::milli>(d).count();
}

inline void add(Phase phase, double milliseconds) {
    if (every() != 0) {
        tally().tick[phase] += milliseconds;
    }
}

// What the nested phases took so far this tick: an enclosing span counts only its own time.
inline double nested() {
    const auto& t = tally().tick;
    return t[Render] + t[WorkerWait] + t[Present];
}

inline void count_present() {
    if (every() != 0) {
        ++tally().tick_presents;
    }
}

// Times one phase.
class Timer {
public:
    explicit Timer(Phase phase) : m_phase(phase), m_on(every() != 0) {
        if (m_on) {
            m_start = Clock::now();
        }
    }
    ~Timer() {
        if (m_on) {
            add(m_phase, ms(Clock::now() - m_start));
        }
    }
    Timer(const Timer&) = delete;
    Timer& operator=(const Timer&) = delete;

private:
    Phase m_phase;
    bool m_on;
    Clock::time_point m_start{};
};

// Times a span that holds nested phases (render, worker wait, present), less those.
class Span {
public:
    explicit Span(Phase phase) : m_phase(phase), m_on(every() != 0) {
        if (m_on) {
            m_nested = nested();
            m_start = Clock::now();
        }
    }
    ~Span() {
        if (m_on) {
            const double inside = ms(Clock::now() - m_start) - (nested() - m_nested);
            add(m_phase, std::max(0.0, inside));
        }
    }
    Span(const Span&) = delete;
    Span& operator=(const Span&) = delete;

private:
    Phase m_phase;
    bool m_on;
    double m_nested = 0.0;
    Clock::time_point m_start{};
};

// A part's slot, found by its name's address (a string literal: one address a name), or -1 when
// the run already named kMostParts. Game thread only.
inline int part_slot(const char* name) {
    Tally& t = tally();
    for (int i = 0; i < t.parts; ++i) {
        if (t.part_names[static_cast<std::size_t>(i)] == name) {
            return i;
        }
    }
    if (t.parts == kMostParts) {
        return -1;
    }
    t.part_names[static_cast<std::size_t>(t.parts)] = name;
    return t.parts++;
}

// Times one part (see the top of this file) on the game thread; on another thread, nothing.
// `name` must be a string literal.
class Part {
public:
    explicit Part(const char* name)
        : m_slot(every() != 0 && std::this_thread::get_id() == tally().game ? part_slot(name) : -1) {
        if (m_slot >= 0) {
            m_start = Clock::now();
        }
    }
    ~Part() {
        if (m_slot >= 0) {
            tally().part_tick[static_cast<std::size_t>(m_slot)] += ms(Clock::now() - m_start);
        }
    }
    Part(const Part&) = delete;
    Part& operator=(const Part&) = delete;

private:
    int m_slot;
    Clock::time_point m_start{};
};

// The parts' report line for the ticks tallied so far, then cleared; empty without parts.
inline std::string parts_line(Tally& t) {
    if (t.parts == 0) {
        return {};
    }
    std::string line = "tick parts (game thread, ms a tick mean/p95; they nest, see tick_phases.h)";
    for (int i = 0; i < t.parts; ++i) {
        auto& s = t.part_samples[static_cast<std::size_t>(i)];
        line += std::format(
            "; {} {:.3f}/{:.3f}", t.part_names[static_cast<std::size_t>(i)], s.mean(), s.p95()
        );
        s.clear();
    }
    return line;
}

// The report line for the ticks tallied so far, then cleared.
inline std::string report_line(Tally& t) {
    const double whole = t.whole.mean();
    std::string line = std::format(
        "tick phases over {} ticks (game thread, ms mean/p95): whole tick {:.3f}/{:.3f} "
        "({:.1f} ticks a second)",
        t.whole.values.size(),
        whole,
        t.whole.p95(),
        whole > 0.0 ? 1000.0 / whole : 0.0
    );
    for (int p = 0; p < kPhases; ++p) {
        line += std::format(
            "; {} {:.3f}/{:.3f}", kNames[static_cast<std::size_t>(p)], t.samples[p].mean(),
            t.samples[p].p95()
        );
    }
    line += std::format(
        "; presents a tick {:.2f} (render is this thread's drawing, or only the handoff with the "
        "render worker; phases overlap nothing on this thread and add up to the whole tick)",
        t.presents.mean()
    );
    for (auto& s : t.samples) {
        s.clear();
    }
    t.whole.clear();
    t.presents.clear();
    return line;
}

// A line for a tick with much more work than usual, empty for the others; then the averages go on.
inline std::string long_tick_line(Tally& t) {
    double more = 0.0;
    for (int p = 0; p < kPhases; ++p) {
        if (p != Sleep && p != Between) {
            more += t.tick[p] - t.usual[p];
        }
    }
    std::string line;
    const auto note = [&line](const char* name, double now, double usual) {
        if (now - usual > 0.5) {
            line += std::format("; {} {:.2f} (usually {:.2f})", name, now, usual);
        }
    };
    if (more > 4.0 && t.ticks > 60) {
        line = std::format("long tick {}: {:.2f} ms more work than usual", t.ticks, more);
        for (int p = 0; p < kPhases; ++p) {
            note(kNames[static_cast<std::size_t>(p)], t.tick[p], t.usual[p]);
        }
        for (int i = 0; i < t.parts; ++i) {
            const auto at = static_cast<std::size_t>(i);
            note(t.part_names[at], t.part_tick[at], t.usual_parts[at]);
        }
    }
    for (int p = 0; p < kPhases; ++p) {
        t.usual[p] += (t.tick[p] - t.usual[p]) / 16.0;
    }
    for (std::size_t i = 0; i < kMostParts; ++i) {
        t.usual_parts[i] += (t.part_tick[i] - t.usual_parts[i]) / 16.0;
    }
    return line;
}

// vsync's start: the game's own code ran since vsync last returned.
inline void enter() {
    if (every() == 0) {
        return;
    }
    Tally& t = tally();
    const auto now = Clock::now();
    if (t.left.time_since_epoch().count() != 0) {
        t.tick[Game] += ms(now - t.left);
    }
    t.entered = now;
    t.game = std::this_thread::get_id();
}

// vsync's return: the tick is complete. What vsync spent outside the measured phases is "other".
inline void leave() {
    if (every() == 0) {
        return;
    }
    Tally& t = tally();
    const auto now = Clock::now();
    if (t.entered.time_since_epoch().count() != 0) {
        const double inside = ms(now - t.entered);
        double measured = 0.0;
        for (int p = 0; p < kPhases; ++p) {
            if (p != Game && p != Other) {
                measured += t.tick[p];
            }
        }
        t.tick[Other] += std::max(0.0, inside - measured);
        // The first tick has no game time before it: left out rather than counted short.
        if (t.left.time_since_epoch().count() != 0) {
            for (int p = 0; p < kPhases; ++p) {
                t.samples[p].add(t.tick[p]);
            }
            t.whole.add(t.tick[Game] + inside);
            t.presents.add(static_cast<double>(t.tick_presents));
            for (int i = 0; i < t.parts; ++i) {
                t.part_samples[static_cast<std::size_t>(i)].add(
                    t.part_tick[static_cast<std::size_t>(i)]
                );
            }
            if (const std::string line = long_tick_line(t); !line.empty()) {
                log::info("{}", line);
                if (const std::string stacks = sampler::recent_stacks(t.tick[Game] + inside); !stacks.empty()) {
                    log::info("long tick {} stacks:{}", t.ticks, stacks);
                }
            }
        }
    }
    ++t.ticks;
    t.tick.fill(0.0);
    t.tick_presents = 0;
    t.part_tick.fill(0.0);
    t.left = now;
    if (t.whole.values.size() >= static_cast<std::size_t>(every())) {
        log::info("{}", report_line(t));
        if (const std::string parts = parts_line(t); !parts.empty()) {
            log::info("{}", parts);
        }
    }
}

// vsync's whole body, from its first line to its return.
class Vsync {
public:
    Vsync() { enter(); }
    ~Vsync() { leave(); }
    Vsync(const Vsync&) = delete;
    Vsync& operator=(const Vsync&) = delete;
};

}  // namespace openrac::frontend::tick_phases
