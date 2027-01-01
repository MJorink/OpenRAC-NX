// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The mixer thread for the tests (taunter/mix/renderer.h), on one bus.

#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <span>

#include "assets/bytes.h"
#include "taunter/control/loaded_bank.h"
#include "taunter/mix/renderer.h"
#include "tests/taunter/realtime_guard.h"

namespace openrac::test {

// Makes a bank from the bank file `file`, with no pack. Returns null when it is none.
inline std::unique_ptr<taunter::LoadedBank> make_playable_bank(std::span<const std::uint8_t> file) {
    // As the loader does it.
    try {
        return std::make_unique<taunter::LoadedBank>(file);
    } catch (const assets::AssetError&) {
        return nullptr;
    }
}

// Every group on one bus: the sum is then made voice after voice, whatever their groups.
inline constexpr std::array<taunter::Bus, taunter::kVolumeGroups> kOneBus{};

// The mixer thread's side, on one bus unless it is told otherwise.
class StandInMixer : public taunter::Renderer {
public:
    // Both outlive it. `buses` is where each volume group goes, `filter` how samples are read.
    StandInMixer(
        taunter::CommandLanes& lanes,
        taunter::EventQueue& events,
        const std::array<taunter::Bus, taunter::kVolumeGroups>& buses = kOneBus,
        taunter::Filter filter = taunter::Filter::Clean,
        const taunter::GameSound& game = {}
    )
        : Renderer(lanes, events, buses, filter, game) {}

    // As Renderer::render, on a watched thread: a test ends when it does what a mixer may not.
    void render(std::span<float> out, bool held = false) noexcept {
        const RealtimeGuard guard;

        Renderer::render(out, held);
    }
};

}  // namespace openrac::test
