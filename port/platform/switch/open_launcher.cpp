// SPDX-License-Identifier: GPL-3.0-or-later
#include "platform/switch/paths.h"

#include <filesystem>
#include <switch.h>

namespace openrac::platform::switch_paths {
void open_launcher() {
    std::error_code missing;
    if (std::filesystem::is_regular_file(kLauncher, missing) && envHasNextLoad()
        && R_SUCCEEDED(envSetNextLoad(kLauncher, kLauncher))) {
        return;
    }
    ErrorApplicationConfig dialog;
    if (R_SUCCEEDED(errorApplicationCreate(&dialog, "Start this game from the OpenRAC-NX launcher.",
                                           "Put OpenRAC-NX.nro in /switch/openrac/ and open it."))) {
        errorApplicationShow(&dialog);
    }
}
}
