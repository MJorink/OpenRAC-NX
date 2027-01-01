// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The menu's sounds in the engine: the library makes them (library/ui_sounds.h), here they go to the mixer.

#pragma once

#include <memory>
#include <vector>

#include "taunter/dsp/sample.h"
#include "taunter/library/ui_sounds.h"
#include "taunter/mix/port_board.h"

namespace openrac::taunter {

// What ui_sounds plays through while the engine is there. The window's thread's, which is the game's; made
// and destroyed with the engine.
//
// Neither copyable nor movable.
class MenuSounds final : public audio::ui_sounds::Output {
public:
    // Plays on `board`, the engine's.
    explicit MenuSounds(PortBoard& board) : m_board(board) { audio::ui_sounds::play_through(this); }

    ~MenuSounds() override { audio::ui_sounds::stop_playing_through(this); }

    MenuSounds(const MenuSounds&) = delete;
    MenuSounds& operator=(const MenuSounds&) = delete;

    void play(int kind, std::shared_ptr<const Sample> sample) override;
    void stop(int kind) override;

private:
    // One that plays, or is to.
    struct Playing {
        int kind = 0;                          // Its kind: the next of that kind ends it.
        PortSound sound;                       // The board's.
        std::shared_ptr<const Sample> sample;  // Kept until it is over.
    };

    PortBoard& m_board;              // The engine's.
    std::vector<Playing> m_playing;  // Those there are.
};

}  // namespace openrac::taunter
