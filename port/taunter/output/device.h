// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// One playback device, as the rest of the output sees it: something that asks for sound on a thread of its
// own, may vanish at any time, and says, as well as its system can, which frame leaves the speaker when.
// miniaudio, SDL3 on iOS and the tests' made-up device are behind it, and nothing else knows them.

#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "common/result.h"

namespace openrac::taunter {

// How far a device's word about its position goes.
enum class Trust : std::uint8_t {
    None,        // It says nothing.
    BufferOnly,  // Counted from the sizes of the buffers there are known to be.
    Reported,    // The system says it.
};

// Which frame leaves the speaker at what time. Frames are counted from the device's opening, 48,000 a
// second whatever it runs at.
struct DevicePosition {
    std::int64_t frame = 0;     // The frame.
    std::int64_t time_ns = 0;   // By the steady clock.
    Trust trust = Trust::None;  // How far to believe it.
};

// What was opened.
struct DeviceInfo {
    std::string name;           // As the system calls it; the player's delay is kept by it.
    std::int64_t period = 0;    // The frames it asks for at a time, in frames of 48 kHz.
    std::int64_t buffered = 0;  // The frames that are in its own buffers, about.
    std::uint32_t rate = 0;     // What it runs at, in hertz.
    std::size_t channels = 2;   // The samples of a frame it asks for.
};

// What to open.
struct DeviceRequest {
    std::string name;  // DeviceInfo::name of the one wanted; empty for the system's default.
    std::size_t channels =
        2;  // The samples of a frame, in the order of taunter/spatial/layout.h; one that has
            // fewer loudspeakers is opened in stereo.
};

// Who gives the sound.
class FrameSource {
public:
    virtual ~FrameSource() = default;

    // Fills `out`, interleaved, `channels` samples a frame. The device's thread's: it neither locks, waits, allocates nor frees.
    virtual void take(std::span<float> out, std::size_t channels) noexcept = 0;
};

// The device. Opened and closed by one thread, the output's worker, which may be blocked by it.
class Device {
public:
    virtual ~Device() = default;

    // Opens and starts it. It then asks `source`, which outlives it or its close(). An earlier one is
    // closed.
    virtual Result<DeviceInfo> open(const DeviceRequest& request, FrameSource& source) = 0;
    // Closes it; `source` is not asked any more when this returns.
    virtual void close() = 0;

    // Returns whether it has vanished, stopped or become another. Any thread.
    [[nodiscard]] virtual bool lost() const noexcept = 0;
    // Returns the newest position there is. Any thread; neither locks nor waits.
    [[nodiscard]] virtual DevicePosition position() const noexcept = 0;

    // Returns the names of the devices there are.
    [[nodiscard]] virtual std::vector<std::string> names() { return {}; }
};

// Where one thread leaves a position and others read the newest: no lock, and never half of one.
class PositionSlot {
public:
    // Leaves `position`. One thread's.
    void put(const DevicePosition& position) noexcept {
        const std::uint32_t version = m_version.load(std::memory_order_relaxed);

        // Odd while it is written; what follows is stored after that.
        m_version.store(version + 1, std::memory_order_relaxed);
        m_frame.store(position.frame, std::memory_order_release);
        m_time.store(position.time_ns, std::memory_order_release);
        m_trust.store(position.trust, std::memory_order_release);
        m_version.store(version + 2, std::memory_order_release);
    }

    // Returns the newest. Any thread.
    [[nodiscard]] DevicePosition get() const noexcept {
        // Again when it was written meanwhile, which takes a few nanoseconds.
        while (true) {
            const std::uint32_t version = m_version.load(std::memory_order_acquire);
            const DevicePosition position{
                m_frame.load(std::memory_order_acquire),
                m_time.load(std::memory_order_acquire),
                m_trust.load(std::memory_order_acquire),
            };

            // Whole.
            if ((version & 1) == 0 && m_version.load(std::memory_order_relaxed) == version) {
                return position;
            }
        }
    }

private:
    std::atomic<std::uint32_t> m_version{0};  // Counts the writes, two each.
    std::atomic<std::int64_t> m_frame{0};     // The position's parts.
    std::atomic<std::int64_t> m_time{0};
    std::atomic<Trust> m_trust{Trust::None};
};

// Makes a closed device on miniaudio, on every system but iOS. With `silent` nothing is heard, and the sound is taken at
// its own pace all the same: for a run by a script.
std::unique_ptr<Device> make_miniaudio_device(bool silent = false);
// Makes one on SDL3, for iOS. SDL knows no position.
std::unique_ptr<Device> make_sdl_device();

}  // namespace openrac::taunter
