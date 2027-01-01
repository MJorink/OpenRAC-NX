// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The graphics device of this run: whether it is open, what it can do, and waiting for it.

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

namespace openrac::renderer::gpu {

enum class Format : std::uint8_t;

// The device's limits. All are 0 or false before a device is open.
struct Limits {
    std::size_t buffer_texels = 0;  // The most texels a TexelBuffer shows.
    int texture_side = 0;           // The widest and highest texture.
    unsigned storage_slots = 0;     // The storage places a shader can use (use_storage).
    float anisotropy = 1.0f;        // The highest TextureDesc::anisotropy.
    int samples = 1;                // The most samples a pixel of a framebuffer has.
    bool compute = false;           // Whether compute programs run.
    bool depth_clamp = false;       // Whether set_depth_clamp() works.
    bool precise_depth = false;     // Whether set_precise_depth() and float depth work.
    bool ordered_passes = false;    // Whether passes are ordered by what they read and write
                                    // (polaris/core/frame); else each runs as it is recorded.
    bool any_thread = false;        // Whether another thread than the window's may draw.
};

// Returns the limits of the open device.
[[nodiscard]] Limits limits();

// Whether an immediate draw can read the named buffer.
[[nodiscard]] bool buffer_filled(unsigned name);

// Makes limits() give `limits`, so that a test can try a smaller device; without any, the device's
// again.
void set_test_limits(const std::optional<Limits>& limits);

// Returns whether a device is open. Without one nothing can be made or freed.
[[nodiscard]] bool ready();

// What the device says of itself.
struct DeviceInfo {
    std::string name;       // The graphics processor's.
    std::string api;        // The graphics API and its version.
    std::string driver;     // The driver and its version.
    bool software = false;  // Whether the CPU draws, for want of a graphics processor.
};

// Returns what the open device says; nothing without one.
[[nodiscard]] DeviceInfo device_info();

// Returns whether the open device takes textures of `format`.
[[nodiscard]] bool takes(Format format);

// Returns how many samples a pixel a framebuffer gets when `wanted` are asked for: that many, or
// the nearest lower number that the device has.
[[nodiscard]] int samples_for(int wanted);

// The device's own memory.
struct Memory {
    std::uint64_t budget = 0;  // The bytes this program can take; 0 when the device does not say.
    std::uint64_t used = 0;    // The bytes it has taken.
};

// Returns the memory of the open device; nothing without one.
[[nodiscard]] Memory memory();

// Makes memory() give `memory`, so that a test can try a full device; without any, the device's
// again.
void set_test_memory(const std::optional<Memory>& memory);

// Sends what was recorded and waits until the device has done it.
void finish();

}  // namespace openrac::renderer::gpu
