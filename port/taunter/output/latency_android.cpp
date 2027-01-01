// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Android: AAudio says which frame was heard when (latency.h). OpenSL ES, on old systems, says nothing.

#if defined(__ANDROID__)

#include <cstdint>
#include <ctime>
#include <dlfcn.h>
#include <miniaudio.h>

#include "taunter/output/latency.h"

namespace openrac::taunter {
namespace {

// AAudioStream_getTimestamp, which miniaudio's library handle has.
using Timestamp =
    std::int32_t (*)(void* stream, clockid_t clock, std::int64_t* frame, std::int64_t* time_ns);

// Asks AAudio's stream.
class AAudioReader final : public DelayReader {
public:
    AAudioReader(void* stream, Timestamp timestamp, std::uint32_t rate)
        : m_stream(stream),
          m_timestamp(timestamp),
          m_rate(rate) {}

    std::optional<DevicePosition> read(std::int64_t /*handed*/) noexcept override {
        std::int64_t frame = 0;
        std::int64_t time_ns = 0;

        // The steady clock is this one on Android. It fails until the stream is under way.
        if (m_timestamp(m_stream, CLOCK_MONOTONIC, &frame, &time_ns) != 0) {
            return std::nullopt;
        }

        return DevicePosition{frame * 48'000 / m_rate, time_ns, Trust::Reported};
    }

private:
    void* m_stream;         // miniaudio's.
    Timestamp m_timestamp;  // The function.
    std::uint32_t m_rate;   // What the device runs at.
};

}  // namespace

std::unique_ptr<DelayReader> make_delay_reader(ma_device& device) {
    // The other one it has knows no time.
    if (device.pContext->backend != ma_backend_aaudio || device.playback.internalSampleRate == 0) {
        return nullptr;
    }

    const auto timestamp = reinterpret_cast<Timestamp>(
        dlsym(device.pContext->aaudio.hAAudio, "AAudioStream_getTimestamp")
    );

    return timestamp != nullptr
               ? std::make_unique<AAudioReader>(
                     device.aaudio.pStreamPlayback, timestamp, device.playback.internalSampleRate
                 )
               : nullptr;
}

}  // namespace openrac::taunter

#endif
