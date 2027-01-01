// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Taunter's engine behind the games' contract, for the tests of the contract (contract.cpp,
// sound_engine_test.cpp): a program that links this has it in place of the engine that
// taunter/control/engine.cpp picks, with the guard on its mixer thread's part (realtime_guard.h).

#include <memory>
#include <span>

#include "taunter/api/engine.h"
#include "taunter/control/playing_engine.h"
#include "tests/taunter/realtime_guard.h"

namespace openrac::taunter {
namespace {

// The engine, watched.
class WatchedEngine final : public PlayingEngine {
public:
    using PlayingEngine::PlayingEngine;

private:
    void play_core(
        std::span<float> out, bool held, Layout layout, std::span<float> around
    ) noexcept override {
        const test::RealtimeGuard guard;

        PlayingEngine::play_core(out, held, layout, around);
    }
};

}  // namespace

std::unique_ptr<Engine> make_engine(const Host& host) {
    return std::make_unique<WatchedEngine>(host);
}

}  // namespace openrac::taunter
