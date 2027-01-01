// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// What each system knows about the time from a frame's being given to the device to its being heard.
// miniaudio does not ask it, but gives access to the system's own stream. For device_miniaudio.cpp alone:
// this and that file include miniaudio, and nothing else of Taunter does.

#pragma once

#include <cstdint>
#include <memory>
#include <optional>

#include "taunter/output/device.h"

struct ma_device;

namespace openrac::taunter {

// Asks one device. Made and destroyed while the device is open and nobody else uses it.
class DelayReader {
public:
    virtual ~DelayReader() = default;

    // Waits until the device has room for what it is about to ask for, where the system would have it ask
    // before that and keep the sound meanwhile. The device's own thread's.
    virtual void wait_for_room() noexcept {}

    // Returns which frame is heard when, of the `handed` frames of 48 kHz the device was given so far; or
    // nothing when the system does not say. The device's own thread's, after each request: it may ask the
    // system, and never waits.
    virtual std::optional<DevicePosition> read(std::int64_t handed) noexcept = 0;
};

// Returns the reader for `device`, which is open; or null where there is none.
std::unique_ptr<DelayReader> make_delay_reader(ma_device& device);

// Returns the steady clock's time in nanoseconds.
std::int64_t steady_time_ns() noexcept;

}  // namespace openrac::taunter
