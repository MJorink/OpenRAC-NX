// SPDX-License-Identifier: GPL-3.0-or-later
// The game's icon as the launcher's included artwork: compiled into each game's program with that
// game's launcher_art_builtin.h (cmake/Games.cmake).
#include "platform/switch/launcher_artwork.h"
#include "launcher_art_builtin.h"

namespace openrac::platform::artwork {
std::shared_ptr<const Image> bundled() {
    std::string error;
    return decode({kLauncherArt, sizeof(kLauncherArt)}, error);
}
}
