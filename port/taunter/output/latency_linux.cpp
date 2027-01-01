// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Linux: PulseAudio, which PipeWire speaks too, and ALSA say how long a frame given now still takes
// (latency.h). miniaudio loads both at run time, so their functions are looked up here in what it loaded.

#if defined(__linux__) && !defined(__ANDROID__)

#include <algorithm>
#include <cstdint>
#include <dlfcn.h>
#include <miniaudio.h>

#include "taunter/output/latency.h"

namespace openrac::taunter {
namespace {

// The functions as their headers declare them, on types that are never looked into.
using PulseLatency = int (*)(void* stream, std::uint64_t* microseconds, int* negative);
using PulseUpdate = void* (*)(void* stream, void* callback, void* user);
using PulseForget = void (*)(void* operation);
using AlsaDelay = int (*)(void* pcm, long* frames);

// Finds the function `name` in `library`.
template <typename Function>
Function find(ma_handle library, const char* name) {
    return reinterpret_cast<Function>(dlsym(library, name));
}

// Asks PulseAudio's stream. miniaudio calls back on the thread that runs PulseAudio's loop, which is the
// one that may ask.
class PulseReader final : public DelayReader {
public:
    PulseReader(void* stream, ma_handle library)
        : m_stream(stream),
          m_latency(find<PulseLatency>(library, "pa_stream_get_latency")),
          m_update(find<PulseUpdate>(library, "pa_stream_update_timing_info")),
          m_forget(find<PulseForget>(library, "pa_operation_unref")) {}

    // Returns whether everything was found.
    [[nodiscard]] bool usable() const {
        return m_stream != nullptr && m_latency != nullptr && m_update != nullptr
               && m_forget != nullptr;
    }

    std::optional<DevicePosition> read(std::int64_t handed) noexcept override {
        std::uint64_t microseconds = 0;
        int negative = 0;
        const bool known = m_latency(m_stream, &microseconds, &negative) == 0 && negative == 0;

        // The server's answer to this is what the next call reads; miniaudio does not ask for it.
        if (void* const operation = m_update(m_stream, nullptr, nullptr)) {
            m_forget(operation);
        }

        if (!known) {
            return std::nullopt;
        }

        // 48 frames are a millisecond.
        return DevicePosition{
            handed - static_cast<std::int64_t>(microseconds) * 48 / 1000,
            steady_time_ns(),
            Trust::Reported
        };
    }

private:
    void* m_stream;          // miniaudio's.
    PulseLatency m_latency;  // The three functions.
    PulseUpdate m_update;
    PulseForget m_forget;
};

// Asks ALSA's device.
class AlsaReader final : public DelayReader {
public:
    AlsaReader(void* pcm, AlsaDelay delay, std::uint32_t rate)
        : m_pcm(pcm),
          m_delay(delay),
          m_rate(rate) {}

    std::optional<DevicePosition> read(std::int64_t handed) noexcept override {
        long frames = 0;

        // It fails while the device recovers.
        if (m_delay(m_pcm, &frames) != 0 || frames < 0) {
            return std::nullopt;
        }

        return DevicePosition{
            handed - std::int64_t{frames} * 48'000 / m_rate, steady_time_ns(), Trust::Reported
        };
    }

private:
    void* m_pcm;           // miniaudio's.
    AlsaDelay m_delay;     // The function.
    std::uint32_t m_rate;  // What the device runs at.
};

}  // namespace

std::unique_ptr<DelayReader> make_delay_reader(ma_device& device) {
    // The one that plays.
    if (device.pContext->backend == ma_backend_pulseaudio) {
        auto reader = std::make_unique<PulseReader>(
            device.pulse.pStreamPlayback, device.pContext->pulse.pulseSO
        );

        return reader->usable() ? std::move(reader) : nullptr;
    }

    if (device.pContext->backend == ma_backend_alsa && device.playback.internalSampleRate != 0) {
        const auto delay = find<AlsaDelay>(device.pContext->alsa.asoundSO, "snd_pcm_delay");

        return delay != nullptr
                   ? std::make_unique<AlsaReader>(
                         device.alsa.pPCMPlayback, delay, device.playback.internalSampleRate
                     )
                   : nullptr;
    }

    return nullptr;
}

}  // namespace openrac::taunter

#endif
