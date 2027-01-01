// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The whole core for its tests: bank sounds and recordings with their answers, a mixer thread that is
// watched, and the recordings from the disc in memory (made_up_disc.h). It is what PlayingEngine puts
// together, with everything in reach.

#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <random>
#include <span>
#include <vector>

#include "taunter/control/bank_loader.h"
#include "taunter/control/events.h"
#include "taunter/control/game_calls.h"
#include "taunter/control/lanes.h"
#include "taunter/control/recordings.h"
#include "taunter/control/registry.h"
#include "taunter/streams/decode_worker.h"
#include "tests/taunter/fake_device.h"
#include "tests/taunter/made_up_disc.h"
#include "tests/taunter/stand_in_mixer.h"

namespace openrac::test {

// The core. Large, so on the heap; one thread's at a time but for the worker's own.
class WholeCore {
public:
    // Reads samples with `filter`; `buses` is where each volume group goes. With `at_once` recordings are
    // read by the thread that asks, as in a run that repeats, else by the worker. `game` is the game.
    explicit WholeCore(
        taunter::Filter filter,
        bool at_once = true,
        const std::array<taunter::Bus, taunter::kVolumeGroups>& buses = taunter::kUsualBuses,
        taunter::Timeline::Clock clock = &made_up_time,
        const taunter::GameSound& game = {}
    )
        : m_lanes(clock),
          mixer(m_lanes, m_events, buses, filter, game),
          registry(m_lanes, m_events) {
        recordings.read_at_once(at_once);
    }

    // Reads on in the recordings, as their worker does.
    void fill() { m_worker.fill_here(); }

    // Returns the line its commands go by, for an output.
    [[nodiscard]] taunter::Timeline& timeline() { return m_lanes.timeline(); }

    // Mixes the next `frames` frames onto the end of `mix`, in blocks of any length up to 10 ms.
    void run(std::size_t frames) {
        // At least one frame each.
        for (std::size_t done = 0; done < frames;) {
            const std::size_t count = std::min<std::size_t>(1 + m_random() % 480, frames - done);

            block(count);
            done += count;
        }
    }

    // Mixes a block of `frames` frames, as an engine does: the ring, the mix, the game's tick.
    void block(std::size_t frames) {
        const std::size_t at = mix.size();

        m_worker.fill_here();
        mix.resize(at + frames * 2);
        mixer.render(std::span(mix).subspan(at), held);
        registry.tick();
        recordings.tick();
    }

    std::vector<float> mix;  // All that was mixed.
    bool held = false;       // As the port's menu holds it.

private:
    taunter::CommandLanes m_lanes;
    taunter::EventQueue m_events;
    std::mt19937 m_random{1};

public:
    StandInMixer mixer;          // The mixer thread's side.
    taunter::Registry registry;  // The bank sounds' answers.

private:
    taunter::BankLoader m_loader{disc_host()};
    taunter::DecodeWorker m_worker{disc_host()};
    taunter::GameCalls m_calls;

public:
    // The recordings' answers.
    taunter::Recordings recordings{
        {.registry = registry,
         .positions = m_events.positions(),
         .player = mixer.streams(),
         .loader = m_loader,
         .worker = m_worker,
         .calls = m_calls}
    };
};

}  // namespace openrac::test
