// SPDX-License-Identifier: GPL-3.0-or-later
#include "check.h"
#include "platform/switch/camera_options.h"
#include <cmath>
int main() {
    using namespace openrac::platform;
    CHECK(switch_camera::fov_scale(120, false) == 1.0f);
    CHECK(switch_camera::fov_scale(100, true) == 1.0f);
    CHECK(std::abs(switch_camera::fov_scale(999, true) - 1.2f) < .0001f);
    CHECK(std::abs(switch_camera::fov_scale(0, true) - .85f) < .0001f);
    return openrac::test::result();
}
