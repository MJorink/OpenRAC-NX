// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Which GPUs get which driver quirk (polaris/backends/vulkan/context/driver_quirks.h), from the vendor id
// and the name a device reports. No GPU is needed.

#include <algorithm>
#include <cstdint>
#include <string_view>

#include "polaris/backends/vulkan/context/driver_quirks.h"
#include "tests/check.h"

namespace {

using openrac::vk::DriverQuirks;

DriverQuirks quirks(
    std::uint32_t vendor, std::string_view name, std::uint32_t version = VK_API_VERSION_1_3
) {
    VkPhysicalDeviceProperties device{};

    device.apiVersion = version;
    device.vendorID = vendor;
    std::copy(name.begin(), name.end(), device.deviceName);

    return openrac::vk::driver_quirks(device);
}

}  // namespace

int main() {
    // Desktop GPUs draw in no tiles and need nothing.
    for (const std::uint32_t vendor : {0x10DEu, 0x1002u, 0x8086u}) {
        const DriverQuirks desktop = quirks(vendor, "Desktop GPU");

        CHECK(!desktop.tile_based && !desktop.pass_tape);
        CHECK(!desktop.no_clip_distance && !desktop.copy_damages_aspect);
    }

    // Phones' and Apple's GPUs draw in tiles; only Arm's take no clip distance.
    CHECK(quirks(0x13B5, "Mali-G715").tile_based);
    CHECK(quirks(0x13B5, "Mali-G715").no_clip_distance);
    CHECK(quirks(0x106B, "Apple M2").tile_based);
    CHECK(quirks(0x1010, "PowerVR").tile_based);
    CHECK(!quirks(0x5143, "Adreno (TM) 740").no_clip_distance);

    // The pass tape is for Adreno before 650, by Qualcomm's driver or Mesa's.
    CHECK(quirks(0x5143, "Adreno (TM) 610").pass_tape);
    CHECK(quirks(0x5143, "Turnip Adreno (TM) 642L").pass_tape);
    CHECK(!quirks(0x5143, "Adreno (TM) 650").pass_tape);
    CHECK(!quirks(0x5143, "Adreno (TM) 740").pass_tape);
    CHECK(!quirks(0x5143, "Qualcomm GPU").pass_tape);

    // The material pages are left out on Qualcomm's own driver below Vulkan 1.3 only.
    CHECK(quirks(0x5143, "Adreno (TM) 642L", VK_MAKE_API_VERSION(0, 1, 1, 128)).no_material_pages);
    CHECK(!quirks(0x5143, "Adreno (TM) 740").no_material_pages);
    CHECK(!quirks(0x5143, "Turnip Adreno (TM) 642L", VK_API_VERSION_1_1).no_material_pages);
    CHECK(!quirks(0x13B5, "Mali-G715", VK_API_VERSION_1_1).no_material_pages);

    CHECK(quirks(0x10005, "llvmpipe (LLVM 19.1.1, 256 bits)").copy_damages_aspect);

    // Only AMD's own driver resolves after the pass.
    DriverQuirks resolve{};

    openrac::vk::add_driver_id_quirks(resolve, VK_DRIVER_ID_AMD_PROPRIETARY);
    CHECK(resolve.no_pass_resolve);
    openrac::vk::add_driver_id_quirks(resolve, VK_DRIVER_ID_MESA_RADV);
    CHECK(!resolve.no_pass_resolve);

    return openrac::test::result();
}
