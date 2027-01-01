// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The menu's sounds on the board (menu_sounds.h).

#include "taunter/control/menu_sounds.h"

#include <optional>
#include <utility>

namespace openrac::taunter {

void MenuSounds::stop(int kind) {
    // Its samples stay until the mixer is done with them.
    for (const Playing& playing : m_playing) {
        if (playing.kind == kind) {
            m_board.stop(playing.sound);
        }
    }

    std::erase_if(m_playing, [this](const Playing& p) { return !m_board.playing(p.sound); });
}

void MenuSounds::play(int kind, std::shared_ptr<const Sample> sample) {
    stop(kind);

    // Made at the output's rate. Without a place it is left out: no mixer has run for long.
    if (const std::optional<PortSound> sound = m_board.play(PortUser::Menu, *sample, {})) {
        m_playing.push_back({kind, *sound, std::move(sample)});
    }
}

}  // namespace openrac::taunter
