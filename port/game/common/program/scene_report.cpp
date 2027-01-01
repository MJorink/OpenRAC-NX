// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The scenes' numbers and words (scene_report.h).

#include "program/scene_report.h"

#include <array>
#include <cmath>
#include <format>
#include <utility>

namespace openrac::program {
namespace {

// NTSC's pictures a second.
constexpr double kNtsc = 60'000.0 / 1001.0;

// From where on something counts as a cause: ticks 3 % slower than they are meant to be, a clock off by a
// ten-thousandth, and a device that is heard a tenth of a second late.
constexpr double kSlowGame = 0.97;
constexpr double kDriftPpm = 100.0;
constexpr double kLateMs = 100.0;

// Returns how the delay is known, for the log.
std::string_view trust_word(taunter::Trust trust) {
    switch (trust) {
        case taunter::Trust::Reported:
            return "as the system says";
        case taunter::Trust::BufferOnly:
            return "its buffers alone";
        case taunter::Trust::None:
            break;
    }

    return "not known";
}

}  // namespace

double video_rate(std::string_view game, int tick_rate) {
    // Those made for NTSC's pictures. rac1's PAL discs have its recordings too; rac1-pal1, rac1-jp and
    // rac2-ntsc2 are taken to be as their other versions. rac2-pal's and rac3-pal's fit their ticks.
    constexpr std::array<std::string_view, 8> kMadeForNtsc{
        "rac1-ntsc",
        "rac1-pal",
        "rac1-pal1",
        "rac1-jp",
        "rac2-ntsc",
        "rac2-ntsc2",
        "rac3-ntsc",
        "rac5-ntsc",
    };

    for (const std::string_view each : kMadeForNtsc) {
        if (each == game) {
            return kNtsc;
        }
    }

    return tick_rate;
}

std::string scene_causes(const taunter::SceneReport& report, const SceneCauses& causes) {
    const std::array<std::pair<bool, std::string_view>, 6> all{{
        {report.slowest_game < kSlowGame, "S1"},
        {std::abs(causes.tick_rate / causes.video_rate - 1.0) > 1e-4, "S2"},
        {std::abs(causes.now.drift_ppm) > kDriftPpm, "S3"},
        {causes.now.underruns != causes.before.underruns, "S4"},
        {causes.now.opens != causes.before.opens || report.trust == taunter::Trust::None, "S5"},
        {report.delay > kLateMs, "S6"},
    }};
    std::string words;

    for (const auto& [took_part, name] : all) {
        // With a space between two.
        if (took_part) {
            words += words.empty() ? "" : " ";
            words += name;
        }
    }

    return words.empty() ? "none" : words;
}

std::string scene_line(const taunter::SceneReport& report, const SceneCauses& causes, int level) {
    return std::format(
        "scene sync: level {}, {:.1f} s: {:+.0f} ms at the end, {:+.0f} ms at most after 4 s, "
        "{:+.0f} ms "
        "before; tempo {:.3f} to {:.3f}, pitch kept for {:.1f} s, {} jumps; heard {:.0f} ms after "
        "the mix "
        "({}); causes: {}",
        level,
        report.seconds,
        report.error,
        report.largest,
        report.largest_ever,
        report.slowest,
        report.fastest,
        report.stretched,
        report.jumps,
        report.delay,
        trust_word(report.trust),
        scene_causes(report, causes)
    );
}

}  // namespace openrac::program
