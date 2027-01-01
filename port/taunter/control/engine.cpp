// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Which engine is behind api/engine.h.

#include "taunter/api/engine.h"

#include <memory>

#include "taunter/control/playing_engine.h"
#include "taunter/control/silent_engine.h"

namespace openrac::taunter {

std::unique_ptr<Engine> make_engine(const Host& host) {
    // Nobody hears it.
    if (host.silent) {
        return std::make_unique<SilentEngine>(host);
    }

    return std::make_unique<PlayingEngine>(host);
}

}  // namespace openrac::taunter
