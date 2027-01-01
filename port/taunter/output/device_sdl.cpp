// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The device on SDL3 (device.h), for iOS, where miniaudio needs an Objective-C build. SDL converts the rate, asks on
// its own thread and follows the system's default device by itself.

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include <SDL3/SDL_audio.h>
#include <SDL3/SDL_error.h>
#include <SDL3/SDL_init.h>

#include "taunter/output/device.h"

namespace openrac::taunter {
namespace {

// One of SDL's streams. In stereo alone: SDL does not say whether what it is given is mixed down.
class SdlDevice final : public Device {
public:
    SdlDevice() = default;

    ~SdlDevice() override { shut(); }

    SdlDevice(const SdlDevice&) = delete;
    SdlDevice& operator=(const SdlDevice&) = delete;

    Result<DeviceInfo> open(const DeviceRequest& request, FrameSource& source) override;

    void close() override { shut(); }

    // SDL says nothing: a device that is gone is found by its silence.
    [[nodiscard]] bool lost() const noexcept override { return false; }

    [[nodiscard]] DevicePosition position() const noexcept override { return m_position.get(); }

private:
    // Closes it, if it is open.
    void shut();
    // SDL's call for `additional` bytes more.
    static void feed(void* self, SDL_AudioStream* stream, int additional, int total);

    SDL_AudioStream* m_stream = nullptr;  // Null while closed.
    FrameSource* m_source = nullptr;      // Who gives the sound.
    std::vector<float> m_frames;          // Room for a request. SDL's thread's, as the two below.
    std::int64_t m_handed = 0;            // The frames given.
    std::int64_t m_buffered = 0;          // What the device holds, about.
    PositionSlot m_position;              // position()'s.
};

Result<DeviceInfo> SdlDevice::open(const DeviceRequest& request, FrameSource& source) {
    constexpr SDL_AudioSpec kSpec{SDL_AUDIO_F32, 2, 48'000};

    shut();

    // It plays on the system's default alone.
    if (!request.name.empty()) {
        return unexpected(Error{"SDL's output plays on the default device only"});
    }

    m_source = &source;
    m_handed = 0;
    m_position.put({});
    m_stream = SDL_OpenAudioDeviceStream(
        SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &kSpec, &SdlDevice::feed, this
    );

    if (m_stream == nullptr) {
        return unexpected(Error{std::string("could not open the audio device: ") + SDL_GetError()});
    }

    const SDL_AudioDeviceID id = SDL_GetAudioStreamDevice(m_stream);
    SDL_AudioSpec device{};
    int period = 0;

    // SDL's own default when it cannot tell.
    if (!SDL_GetAudioDeviceFormat(id, &device, &period) || period <= 0 || device.freq <= 0) {
        period = 1024;
        device.freq = 48'000;
    }

    const char* const name = SDL_GetAudioDeviceName(id);
    const std::int64_t frames = std::int64_t{period} * 48'000 / device.freq;

    // Twice: one that plays and one that waits (assumed).
    m_buffered = frames * 2;
    // More than any request that was seen; a larger one makes room on its own, once.
    m_frames.resize(static_cast<std::size_t>(frames) * 8);
    SDL_ResumeAudioStreamDevice(m_stream);

    return DeviceInfo{
        .name = name != nullptr ? name : "",
        .period = frames,
        .buffered = m_buffered,
        .rate = static_cast<std::uint32_t>(device.freq),
    };
}

void SdlDevice::shut() {
    // After SDL_Quit the stream went with it.
    if (m_stream != nullptr && (SDL_WasInit(SDL_INIT_AUDIO) & SDL_INIT_AUDIO) != 0) {
        SDL_DestroyAudioStream(m_stream);
    }

    m_stream = nullptr;
}

void SdlDevice::feed(void* self, SDL_AudioStream* stream, int additional, int /*total*/) {
    auto* const device = static_cast<SdlDevice*>(self);
    constexpr int kFrameBytes = 2 * static_cast<int>(sizeof(float));
    const int frames = (additional + kFrameBytes - 1) / kFrameBytes;

    // Nothing is missing.
    if (frames <= 0) {
        return;
    }

    const std::size_t numbers = static_cast<std::size_t>(frames) * 2;

    if (device->m_frames.size() < numbers) {
        device->m_frames.resize(numbers);
    }

    device->m_source->take(std::span(device->m_frames).first(numbers), 2);
    SDL_PutAudioStreamData(stream, device->m_frames.data(), frames * kFrameBytes);
    device->m_handed += frames;
    const auto now = std::chrono::steady_clock::now().time_since_epoch();

    device->m_position.put(
        {std::max<std::int64_t>(device->m_handed - device->m_buffered, 0),
         std::chrono::duration_cast<std::chrono::nanoseconds>(now).count(),
         Trust::BufferOnly}
    );
}

}  // namespace

std::unique_ptr<Device> make_sdl_device() {
    return std::make_unique<SdlDevice>();
}

}  // namespace openrac::taunter
