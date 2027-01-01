// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Windows: IAudioClock says how far the stream has come and at what time, and the sound is fetched when there is
// room for it (latency.h).

#if defined(_WIN32)

#include <windows.h>
#include <miniaudio.h>
// After windows.h, which they need.
#include <audioclient.h>

#include "taunter/output/latency.h"

namespace openrac::taunter {
namespace {

// The clock's id, by hand: the library that has it is not linked.
constexpr GUID kAudioClock{
    0xCD63314F, 0x3FBA, 0x4A1B, {0x81, 0x2C, 0xEF, 0x96, 0x35, 0x87, 0x28, 0xE7}
};
// What the clock's times are counted in: 100 ns.
constexpr std::int64_t kTickNs = 100;
// The longest wait for the device to take a period, in ms.
constexpr DWORD kLongestWaitMs = 100;

// Reads WASAPI's clock.
class WasapiReader final : public DelayReader {
public:
    // Of `device`, whose clock is `clock`. Both outlive this.
    WasapiReader(ma_device& device, IAudioClock* clock) : m_device(device), m_clock(clock) {
        LARGE_INTEGER frequency;

        m_clock->GetFrequency(&m_frequency);
        QueryPerformanceFrequency(&frequency);
        m_counter = frequency.QuadPart;
    }

    ~WasapiReader() override { m_clock->Release(); }

    WasapiReader(const WasapiReader&) = delete;
    WasapiReader& operator=(const WasapiReader&) = delete;

    // miniaudio has its next period filled as soon as it has written one, and only then waits for room: the
    // sound would lie there for a period, 10 ms as a rule.
    void wait_for_room() noexcept override {
        auto* const client = static_cast<IAudioClient*>(m_device.wasapi.pAudioClientPlayback);
        const UINT32 size = m_device.wasapi.actualBufferSizeInFramesPlayback;
        const UINT32 period = m_device.wasapi.periodSizeInFramesPlayback;

        // At most a few times; then the device does not play, which miniaudio finds out itself.
        for (int tries = 0; tries < 4 && ma_device_get_state(&m_device) == ma_device_state_started;
             ++tries) {
            UINT32 filled = 0;

            // There is, or nothing is known.
            if (client->GetCurrentPadding(&filled) != S_OK || filled + period <= size) {
                return;
            }

            // Set each time the system has taken a period; miniaudio looks for the room before it waits.
            WaitForSingleObject(
                static_cast<HANDLE>(m_device.wasapi.hEventPlayback), kLongestWaitMs
            );
        }
    }

    std::optional<DevicePosition> read(std::int64_t /*handed*/) noexcept override {
        UINT64 position = 0;
        UINT64 at = 0;

        // Nothing has been heard yet, or the device is gone.
        if (m_frequency == 0 || m_clock->GetPosition(&position, &at) != S_OK || position == 0) {
            return std::nullopt;
        }

        LARGE_INTEGER counter;

        QueryPerformanceCounter(&counter);
        // How long ago that was, by the counter both clocks come from.
        const auto now = static_cast<std::int64_t>(
            static_cast<double>(counter.QuadPart) * 1e7 / static_cast<double>(m_counter)
        );
        const std::int64_t ago = (now - static_cast<std::int64_t>(at)) * kTickNs;

        return DevicePosition{
            .frame = static_cast<std::int64_t>(
                static_cast<double>(position) * 48'000.0 / static_cast<double>(m_frequency)
            ),
            .time_ns = steady_time_ns() - ago,
            .trust = Trust::Reported,
        };
    }

private:
    ma_device& m_device;         // The device.
    IAudioClock* m_clock;        // Its stream's; released with this.
    UINT64 m_frequency = 0;      // The positions there are in a second.
    std::int64_t m_counter = 1;  // The performance counter's steps in a second.
};

}  // namespace

std::unique_ptr<DelayReader> make_delay_reader(ma_device& device) {
    // Only this one of miniaudio's three for Windows can say it.
    if (device.pContext->backend != ma_backend_wasapi
        || device.wasapi.pAudioClientPlayback == nullptr) {
        return nullptr;
    }

    auto* const client = static_cast<IAudioClient*>(device.wasapi.pAudioClientPlayback);
    void* clock = nullptr;

    if (client->GetService(kAudioClock, &clock) != S_OK) {
        return nullptr;
    }

    return std::make_unique<WasapiReader>(device, static_cast<IAudioClock*>(clock));
}

}  // namespace openrac::taunter

#endif
