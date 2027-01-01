// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Taunter's playback device on the Switch (taunter/output/device.h): SDL2's, as miniaudio has no
// backend for the console. SDL asks on a thread of its own; the device is never taken away, and says
// no position, so it is counted from the buffers.

#include <SDL2/SDL.h>

#include <chrono>
#include <cstdint>
#include <memory>
#include <span>
#include <string>

#include "taunter/output/device.h"

namespace openrac::taunter {
namespace {

constexpr int kRate = 48'000;
constexpr int kPeriod = 1024;  // What SDL's driver for the console is opened with: 21 ms.

class SwitchDevice final : public Device {
public:
    explicit SwitchDevice(bool silent) : m_silent(silent) {}

    ~SwitchDevice() override { shut(); }

    SwitchDevice(const SwitchDevice&) = delete;
    SwitchDevice& operator=(const SwitchDevice&) = delete;

    Result<DeviceInfo> open(const DeviceRequest& request, FrameSource& source) override;

    void close() override { shut(); }

    [[nodiscard]] bool lost() const noexcept override { return false; }

    [[nodiscard]] DevicePosition position() const noexcept override { return m_position.get(); }

private:
    // Closes it, if it is open. SDL asks no more when this returns.
    void shut();
    // SDL's call for `count` bytes.
    static void feed(void* self, Uint8* bytes, int count);

    const bool m_silent;              // Nothing is heard; the sound is taken all the same.
    SDL_AudioDeviceID m_device = 0;   // 0 while closed.
    FrameSource* m_source = nullptr;  // Who gives the sound.
    std::int64_t m_handed = 0;        // The frames given. SDL's thread's.
    std::int64_t m_buffered = 0;      // What the device holds, about.
    PositionSlot m_position;          // position()'s.
};

Result<DeviceInfo> SwitchDevice::open(const DeviceRequest& request, FrameSource& source) {
    shut();

    if (!request.name.empty()) {
        return unexpected(Error{"the Switch plays on its default device only"});
    }

    // Counted by SDL: once more than the last time does nothing.
    if ((SDL_WasInit(SDL_INIT_AUDIO) & SDL_INIT_AUDIO) == 0
        && SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) {
        return unexpected(Error{std::string("could not start the sound: ") + SDL_GetError()});
    }

    SDL_AudioSpec wanted{};
    SDL_AudioSpec got{};

    wanted.freq = kRate;
    wanted.channels = 2;
    wanted.format = AUDIO_F32SYS;  // SDL turns it into what the console plays.
    wanted.samples = kPeriod;
    wanted.callback = &SwitchDevice::feed;
    wanted.userdata = this;
    m_source = &source;
    m_handed = 0;
    m_position.put({});
    m_device = SDL_OpenAudioDevice(nullptr, 0, &wanted, &got, 0);

    if (m_device == 0) {
        return unexpected(Error{std::string("could not open the audio device: ") + SDL_GetError()});
    }

    const std::int64_t period = got.samples > 0 ? got.samples : kPeriod;

    // Twice: one that plays and one that waits, which is how SDL's driver for the console works.
    m_buffered = period * 2;
    SDL_PauseAudioDevice(m_device, 0);

    return DeviceInfo{
        .name = "Nintendo Switch",
        .period = period,
        .buffered = m_buffered,
        .rate = kRate,
    };
}

void SwitchDevice::shut() {
    // After SDL_Quit the device went with it.
    if (m_device != 0 && (SDL_WasInit(SDL_INIT_AUDIO) & SDL_INIT_AUDIO) != 0) {
        SDL_CloseAudioDevice(m_device);
    }

    m_device = 0;
}

void SwitchDevice::feed(void* self, Uint8* bytes, int count) {
    auto* const device = static_cast<SwitchDevice*>(self);
    const std::span<float> out(
        reinterpret_cast<float*>(bytes), static_cast<std::size_t>(count) / sizeof(float)
    );

    device->m_source->take(out, 2);

    if (device->m_silent) {
        SDL_memset(bytes, 0, static_cast<std::size_t>(count));
    }

    device->m_handed += static_cast<std::int64_t>(out.size() / 2);
    const auto now = std::chrono::steady_clock::now().time_since_epoch();
    const std::int64_t heard = device->m_handed - device->m_buffered;

    device->m_position.put(
        {heard > 0 ? heard : 0,
         std::chrono::duration_cast<std::chrono::nanoseconds>(now).count(),
         Trust::BufferOnly}
    );
}

}  // namespace

std::unique_ptr<Device> make_miniaudio_device(bool silent) {
    return std::make_unique<SwitchDevice>(silent);
}

}  // namespace openrac::taunter
