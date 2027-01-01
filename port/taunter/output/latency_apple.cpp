// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// macOS: the device says how much each of its stages holds (latency.h).

#if defined(__APPLE__)

#include <algorithm>
#include <array>
#include <miniaudio.h>

#include "taunter/output/latency.h"

#include <CoreAudio/CoreAudio.h>

namespace openrac::taunter {
namespace {

// Returns the 32-bit number `selector` of `object` on its output side, or 0 when it has none.
UInt32 number_of(AudioObjectID object, AudioObjectPropertySelector selector) {
    // Element 0 is the whole device.
    const AudioObjectPropertyAddress address{selector, kAudioObjectPropertyScopeOutput, 0};
    UInt32 value = 0;
    UInt32 size = sizeof value;

    return AudioObjectGetPropertyData(object, &address, 0, nullptr, &size, &value) == noErr ? value
                                                                                            : 0;
}

// Returns the frames the device's first output stream holds.
UInt32 stream_latency(AudioObjectID device) {
    const AudioObjectPropertyAddress address{
        kAudioDevicePropertyStreams, kAudioObjectPropertyScopeOutput, 0
    };
    std::array<AudioStreamID, 16> streams{};
    UInt32 size = sizeof streams;

    // It fills as many as there are.
    if (AudioObjectGetPropertyData(device, &address, 0, nullptr, &size, streams.data()) != noErr
        || size < sizeof(AudioStreamID)) {
        return 0;
    }

    return number_of(streams[0], kAudioStreamPropertyLatency);
}

// Counts what the stages hold. They do not change while the device is open: another rate or another
// output is another device, which is opened again.
class CoreAudioReader final : public DelayReader {
public:
    explicit CoreAudioReader(std::int64_t held) : m_held(held) {}

    std::optional<DevicePosition> read(std::int64_t handed) noexcept override {
        return DevicePosition{
            std::max<std::int64_t>(handed - m_held, 0), steady_time_ns(), Trust::Reported
        };
    }

private:
    std::int64_t m_held;  // In frames of 48 kHz.
};

}  // namespace

std::unique_ptr<DelayReader> make_delay_reader(ma_device& device) {
    const auto id = static_cast<AudioObjectID>(device.coreaudio.deviceObjectIDPlayback);
    const ma_uint32 rate = device.playback.internalSampleRate;

    if (id == kAudioObjectUnknown || rate == 0) {
        return nullptr;
    }

    // What the hardware has after the buffer, what the system reads ahead, the buffer, and the stream's.
    const std::int64_t held = std::int64_t{number_of(id, kAudioDevicePropertyLatency)}
                              + number_of(id, kAudioDevicePropertySafetyOffset)
                              + number_of(id, kAudioDevicePropertyBufferFrameSize)
                              + stream_latency(id);

    return std::make_unique<CoreAudioReader>(held * 48'000 / rate);
}

}  // namespace openrac::taunter

#endif
