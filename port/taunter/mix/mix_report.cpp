// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The count and its line (mix_report.h).

#include "taunter/mix/mix_report.h"

#include <algorithm>
#include <cmath>

#include "common/env.h"
#include "common/log.h"

namespace openrac::taunter {
namespace {

constexpr std::uint64_t kRate = 48'000;
// The seconds a line is about.
constexpr std::uint64_t kSeconds = 10;

// Returns `level` (1 is full scale) in decibels; -144, a silence of 24 bits, for none.
double decibels(double level) {
    // The logarithm of 0 has no value.
    return level > 0.0 ? 20.0 * std::log10(level) : -144.0;
}

}  // namespace

MixReport::MixReport() : m_on(env::flag(env::Var::AudioStats)) {}

void MixReport::count(std::span<const float> mix, const Content& content) noexcept {
    // Nobody wants to know.
    if (!m_on) {
        return;
    }

    // Each sample's level.
    for (const float sample : mix) {
        m_now.peak = std::max(m_now.peak, std::abs(sample));
        m_now.squares += static_cast<double>(sample) * sample;
    }

    m_now.frames += mix.size() / 2;
    m_now.most.voices = std::max(m_now.most.voices, content.voices);
    m_now.most.streams = std::max(m_now.most.streams, content.streams);
    m_now.most.sounds = std::max(m_now.most.sounds, content.sounds);

    // Long enough. When the game has not read the last ones, this one is lost.
    if (m_now.frames >= kSeconds * kRate) {
        (void)m_over.push(m_now);
        m_now = {};
    }
}

void MixReport::count_limited(std::size_t frames, float lowest) noexcept {
    m_now.limited += frames;
    m_now.lowest = std::min(m_now.lowest, lowest);
}

void MixReport::write(LaterLog& log, const Stretch& stretch, std::uint32_t calls) {
    const auto frames = static_cast<double>(stretch.frames);

    log.add(
        log::Level::Info,
        "sound mix: {} s, peak {:.1f} dBFS, RMS {:.1f} dBFS, limited {:.2f}% of frames (lowest "
        "gain "
        "{:.2f}), up to {} voices, {} streams, {} sounds and {} commands a tick",
        stretch.frames / kRate,
        decibels(stretch.peak),
        decibels(std::sqrt(stretch.squares / (frames * 2.0))),
        100.0 * static_cast<double>(stretch.limited) / frames,
        stretch.lowest,
        stretch.most.voices,
        stretch.most.streams,
        stretch.most.sounds,
        calls
    );
}

}  // namespace openrac::taunter
