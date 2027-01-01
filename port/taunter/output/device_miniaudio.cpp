// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The device on miniaudio (device.h): WASAPI, CoreAudio, PulseAudio or ALSA, AAudio or OpenSL ES.

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <miniaudio.h>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "taunter/output/device.h"
#include "taunter/output/latency.h"
#include "taunter/spatial/layout.h"

namespace openrac::taunter {

std::int64_t steady_time_ns() noexcept {
    const auto now = std::chrono::steady_clock::now().time_since_epoch();

    return std::chrono::duration_cast<std::chrono::nanoseconds>(now).count();
}

namespace {

// The engine's rate.
constexpr ma_uint32 kRate = 48'000;

// One of miniaudio's devices.
class MiniaudioDevice final : public Device {
public:
    explicit MiniaudioDevice(bool silent) : m_silent(silent) {}

    ~MiniaudioDevice() override { shut(); }

    MiniaudioDevice(const MiniaudioDevice&) = delete;
    MiniaudioDevice& operator=(const MiniaudioDevice&) = delete;

    Result<DeviceInfo> open(const DeviceRequest& request, FrameSource& source) override;

    void close() override { shut(); }

    [[nodiscard]] bool lost() const noexcept override {
        return m_lost.load(std::memory_order_acquire);
    }

    [[nodiscard]] DevicePosition position() const noexcept override { return m_position.get(); }

    [[nodiscard]] std::vector<std::string> names() override;

private:
    // Closes it, if it is open.
    void shut();
    // Opens the device of `config`; `channels` 0 is as many as it has, in its own order. Returns whether it did.
    ma_result init(ma_device_config config, ma_uint32 channels);
    // Finds which of its loudspeakers gets which sample of a frame of `wanted`. Returns whether there is one for each.
    bool find_speakers(std::size_t wanted);
    // Fills `out` for loudspeakers in the device's own order.
    void take_wide(std::span<float> out) noexcept;
    // Makes miniaudio's context when there is none. Returns whether there is one.
    bool ready();
    // Looks for the device called `name`. Returns whether it is there, with its id in `id`.
    bool find(const std::string& name, ma_device_id& id);

    // miniaudio's calls: for sound, on the device's thread; and when something happened to it.
    static void data(ma_device* device, void* out, const void* in, ma_uint32 frames);
    static void notify(const ma_device_notification* notification);

    const bool m_silent;                    // Plays to nobody.
    std::unique_ptr<ma_context> m_context;  // The system's sound; null until the first use.
    std::unique_ptr<ma_device> m_device;    // Null while closed. Large, and it may not move.
    std::unique_ptr<DelayReader> m_reader;  // Asks the system; null where it says nothing.
    FrameSource* m_source = nullptr;        // Who gives the sound. Set before the device starts.
    std::int64_t m_buffered = 0;            // What the device holds, about. The same.
    std::int64_t m_handed = 0;              // The frames given. The device's thread's.
    std::atomic<bool> m_started{false};  // True once its start is over. Atomic, as the two after.
    std::atomic<bool> m_lost{false};     // lost()'s.
    PositionSlot m_position;             // position()'s.
    std::size_t m_channels =
        2;  // The samples of a frame of the source's. Set before the device starts.
    // By loudspeaker of the device: which sample of the source's it gets; kSilent for none. The same.
    std::array<std::size_t, MA_MAX_CHANNELS> m_speakers{};
    static constexpr std::size_t kSilent = ~std::size_t{0};
    // The most frames taken at once for more than two loudspeakers, and those.
    static constexpr std::size_t kPiece = 256;
    std::array<float, kPiece * kMostChannels> m_frames{};
};

bool MiniaudioDevice::ready() {
    // One for the program's life: a system's sound that is not there now may be later.
    if (m_context != nullptr) {
        return true;
    }

    auto context = std::make_unique<ma_context>();
    ma_context_config config = ma_context_config_init();

    config.threadPriority = ma_thread_priority_realtime;
    config.pulse.pApplicationName = "OpenRAC";

    const ma_backend nobody = ma_backend_null;
    const bool made =
        ma_context_init(m_silent ? &nobody : nullptr, m_silent ? 1 : 0, &config, context.get())
        == MA_SUCCESS;

    if (!made) {
        return false;
    }

    m_context = std::move(context);

    return true;
}

std::vector<std::string> MiniaudioDevice::names() {
    ma_device_info* infos = nullptr;
    ma_uint32 count = 0;
    std::vector<std::string> names;

    if (!ready()
        || ma_context_get_devices(m_context.get(), &infos, &count, nullptr, nullptr)
               != MA_SUCCESS) {
        return names;
    }

    // As the system lists them.
    for (ma_uint32 n = 0; n < count; ++n) {
        names.emplace_back(infos[n].name);
    }

    return names;
}

bool MiniaudioDevice::find(const std::string& name, ma_device_id& id) {
    ma_device_info* infos = nullptr;
    ma_uint32 count = 0;

    if (ma_context_get_devices(m_context.get(), &infos, &count, nullptr, nullptr) != MA_SUCCESS) {
        return false;
    }

    // The first of that name.
    for (ma_uint32 n = 0; n < count; ++n) {
        if (name == infos[n].name) {
            id = infos[n].id;
            return true;
        }
    }

    return false;
}

ma_result MiniaudioDevice::init(ma_device_config config, ma_uint32 channels) {
    auto device = std::make_unique<ma_device>();

    config.playback.channels = channels;
    const ma_result result = ma_device_init(m_context.get(), &config, device.get());

    if (result == MA_SUCCESS) {
        m_device = std::move(device);
    }

    return result;
}

bool MiniaudioDevice::find_speakers(std::size_t wanted) {
    const ma_uint32 count = m_device->playback.channels;
    const std::span<const ma_channel> places(m_device->playback.channelMap, count);
    const bool has_back = std::ranges::count(places, MA_CHANNEL_BACK_LEFT) != 0;
    const bool has_side = std::ranges::count(places, MA_CHANNEL_SIDE_LEFT) != 0;
    std::array<bool, kMostChannels> found{};

    // Six samples want the loudspeakers beside the listener; many a system calls those the back ones.
    const auto sample_of = [wanted, has_side](ma_channel place) {
        switch (place) {
            case MA_CHANNEL_FRONT_LEFT:
                return std::size_t{0};
            case MA_CHANNEL_FRONT_RIGHT:
                return std::size_t{1};
            case MA_CHANNEL_FRONT_CENTER:
                return std::size_t{2};
            case MA_CHANNEL_LFE:
                return std::size_t{3};
            case MA_CHANNEL_BACK_LEFT:
                return wanted == 8 || !has_side ? std::size_t{4} : kSilent;
            case MA_CHANNEL_BACK_RIGHT:
                return wanted == 8 || !has_side ? std::size_t{5} : kSilent;
            case MA_CHANNEL_SIDE_LEFT:
                return wanted == 8 ? std::size_t{6} : std::size_t{4};
            case MA_CHANNEL_SIDE_RIGHT:
                return wanted == 8 ? std::size_t{7} : std::size_t{5};
            default:
                return kSilent;
        }
    };

    // Loudspeaker by loudspeaker.
    for (std::size_t n = 0; n < count; ++n) {
        m_speakers[n] = sample_of(places[n]);

        if (m_speakers[n] != kSilent) {
            found[m_speakers[n]] = true;
        }
    }

    // Eight want both pairs.
    return (wanted != 8 || (has_back && has_side))
           && std::ranges::all_of(std::span(found).first(wanted), std::identity{});
}

void MiniaudioDevice::take_wide(std::span<float> out) noexcept {
    const std::size_t speakers = m_device->playback.channels;

    // Piece by piece.
    for (std::size_t done = 0; done < out.size() / speakers;) {
        const std::size_t frames = std::min(kPiece, out.size() / speakers - done);
        const std::span<float> piece = std::span(m_frames).first(frames * m_channels);

        m_source->take(piece, m_channels);

        for (std::size_t n = 0; n < frames * speakers; ++n) {
            const std::size_t sample = m_speakers[n % speakers];

            out[done * speakers + n] =
                sample != kSilent ? piece[n / speakers * m_channels + sample] : 0.0f;
        }

        done += frames;
    }
}

Result<DeviceInfo> MiniaudioDevice::open(const DeviceRequest& request, FrameSource& source) {
    shut();

    if (!ready()) {
        return unexpected(Error{"no sound system found"});
    }

    ma_device_id id{};

    if (!request.name.empty() && !find(request.name, id)) {
        return unexpected(Error{"no sound device is called \"" + request.name + "\""});
    }

    ma_device_config config = ma_device_config_init(ma_device_type_playback);

    config.playback.pDeviceID = request.name.empty() ? nullptr : &id;
    config.playback.format = ma_format_f32;
    config.sampleRate = kRate;
    config.dataCallback = &MiniaudioDevice::data;
    config.notificationCallback = &MiniaudioDevice::notify;
    config.pUserData = this;
    // The source fills every frame, however many are asked for, and the limiter keeps it under full scale.
    config.noPreSilencedOutputBuffer = MA_TRUE;
    config.noClip = MA_TRUE;
    config.noFixedSizedCallback = MA_TRUE;
    // Its thread as SDL's: in Windows' real-time range (thread_priority.cpp).
    config.wasapi.usage = ma_wasapi_usage_pro_audio;
    config.aaudio.usage = ma_aaudio_usage_game;
    config.aaudio.contentType = ma_aaudio_content_type_music;
    config.aaudio.noAutoStartAfterReroute = MA_TRUE;

    m_source = &source;
    m_handed = 0;
    m_position.put({});
    m_started.store(false, std::memory_order_relaxed);
    m_lost.store(false, std::memory_order_relaxed);

    m_channels = request.channels;
    ma_result result = MA_ERROR;

    // All its loudspeakers, as they are: a system that has fewer than wanted would mix them down by itself.
    if (m_channels > 2) {
        result = init(config, 0);

        if (result == MA_SUCCESS && !find_speakers(m_channels)) {
            ma_device_uninit(m_device.get());
            m_device.reset();
            result = MA_ERROR;
        }
    }

    // Stereo was asked for, or is all there is.
    if (result != MA_SUCCESS) {
        m_channels = 2;
        result = init(config, 2);
    }

    if (result != MA_SUCCESS) {
        return unexpected(
            Error{std::string("could not open the sound device: ") + ma_result_description(result)}
        );
    }

    // In frames of 48 kHz.
    const auto scaled =
        [rate = std::max<ma_uint32>(m_device->playback.internalSampleRate, 1)](ma_uint64 frames) {
            return static_cast<std::int64_t>(frames * kRate / rate);
        };

    m_buffered = scaled(
        ma_uint64{m_device->playback.internalPeriodSizeInFrames}
        * m_device->playback.internalPeriods
    );
    m_reader = make_delay_reader(*m_device);

    if (result = ma_device_start(m_device.get()); result != MA_SUCCESS) {
        shut();
        return unexpected(
            Error{std::string("could not start the sound device: ") + ma_result_description(result)}
        );
    }

    m_started.store(true, std::memory_order_release);

    return DeviceInfo{
        .name = m_device->playback.name,
        .period = scaled(m_device->playback.internalPeriodSizeInFrames),
        .buffered = m_buffered,
        .rate = m_device->playback.internalSampleRate,
        .channels = m_channels,
    };
}

void MiniaudioDevice::shut() {
    m_started.store(false, std::memory_order_relaxed);

    // Its thread has ended when this returns, so the reader is nobody's.
    if (m_device != nullptr) {
        ma_device_stop(m_device.get());
        m_reader.reset();
        ma_device_uninit(m_device.get());
        m_device.reset();
    }
}

void MiniaudioDevice::data(ma_device* device, void* out, const void* /*in*/, ma_uint32 frames) {
    auto* const self = static_cast<MiniaudioDevice*>(device->pUserData);

    // As late as it can be.
    if (self->m_reader != nullptr) {
        self->m_reader->wait_for_room();
    }

    const std::span<float> samples(
        static_cast<float*>(out), std::size_t{frames} * device->playback.channels
    );

    if (self->m_channels == 2) {
        self->m_source->take(samples, 2);
    } else {
        self->take_wide(samples);
    }

    self->m_handed += frames;

    std::optional<DevicePosition> position;

    if (self->m_reader != nullptr) {
        position = self->m_reader->read(self->m_handed);
    }

    // What the system does not say is counted.
    self->m_position.put(position.value_or(
        DevicePosition{
            std::max<std::int64_t>(self->m_handed - self->m_buffered, 0),
            steady_time_ns(),
            Trust::BufferOnly
        }
    ));
}

void MiniaudioDevice::notify(const ma_device_notification* notification) {
    auto* const self = static_cast<MiniaudioDevice*>(notification->pDevice->pUserData);

    // Another default device, an unplugged one, a call: opened again by the output's worker, never here.
    // A stop while it starts or is closed is its own.
    if (self->m_started.load(std::memory_order_acquire)
        && (notification->type == ma_device_notification_type_stopped
            || notification->type == ma_device_notification_type_rerouted
            || notification->type == ma_device_notification_type_interruption_ended)) {
        self->m_lost.store(true, std::memory_order_release);
    }
}

}  // namespace

std::unique_ptr<Device> make_miniaudio_device(bool silent) {
    return std::make_unique<MiniaudioDevice>(silent);
}

}  // namespace openrac::taunter
