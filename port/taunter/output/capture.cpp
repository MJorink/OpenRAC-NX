// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The voice chat's devices on miniaudio (api/capture.h).

#include "taunter/api/capture.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <memory>
#include <miniaudio.h>
#include <span>
#include <string_view>

#ifdef __ANDROID__
#include <charconv>
#include <jni.h>
#include <string>

#include <SDL3/SDL_system.h>
#endif

namespace openrac::taunter {
namespace {

// The rate of both devices, and the frames each is asked to hand over at a time: 10 ms.
constexpr ma_uint32 kRate = 48'000;
constexpr ma_uint32 kPeriod = 480;

// Returns the key of the device called `name`: a choice is kept by name, since the order of a list changes when
// something is plugged in.
int key_of(std::string_view name) {
    std::uint32_t hash = 0;

    // A usual hash of a string, 31 being its usual factor.
    for (const char c : name) {
        hash = hash * 31 + static_cast<unsigned char>(c);
    }

    // 1 to 999,999: the settings keep it as a number of up to a million, and 0 is none.
    return 1 + static_cast<int>(hash % 999'999);
}

// Has `device` be the one called `name`.
void describe(ChatDevice& device, std::string_view name) {
    device = {.key = key_of(name)};
    // Its last character stays the 0 at the end.
    std::copy_n(name.begin(), std::min(device.label.size() - 1, name.size()), device.label.begin());
}

// miniaudio's devices.
class MiniaudioChatDevices final : public ChatDevices {
public:
    // With `silent`, on miniaudio's stand-in for a system without sound.
    explicit MiniaudioChatDevices(bool silent);
    ~MiniaudioChatDevices() override;
    MiniaudioChatDevices(const MiniaudioChatDevices&) = delete;
    MiniaudioChatDevices& operator=(const MiniaudioChatDevices&) = delete;

    ChatDeviceList scan() override;
    bool open(bool input, int key) override;
    void close(bool input) override;

    bool changed() override { return m_changed.exchange(false); }

    void flush_playback() override { m_flush.store(true); }

private:
    // One of the two.
    struct Stream {
        ma_device device{};                  // Open while `active`.
        std::array<ma_device_id, 16> ids{};  // The system's names of those in `names`.
        ChatDeviceNames names{};             // What scan() found.
        bool active = false;                 // True while it is open.
    };

    // Keeps the `count` devices of `infos` as those `stream` may be.
    static void collect(Stream& stream, const ma_device_info* infos, ma_uint32 count);
    // Returns how to open the device `id`, null for the system's.
    ma_device_config config(bool input, const ma_device_id* id);
#ifdef __ANDROID__
    // The same as collect(), by the system's own numbers, which AAudio needs.
    void ask_android(Stream& stream, bool input);
#endif

    // miniaudio's calls: for samples, on a device's thread; and when something happened to one.
    static void transfer(ma_device* device, void* output, const void* input, ma_uint32 frames);
    static void notify(const ma_device_notification* notice);

    ma_context m_context{};  // The system's sound.
    Stream m_microphone;     // The microphone.
    Stream m_output;         // The output.
#ifdef __ANDROID__
    ma_device_id m_built_in{};  // The phone's own microphone; 0 while it is not known.
#endif
    bool m_ready = false;                // True when there is a context.
    std::atomic<bool> m_changed{false};  // changed()'s. Atomic, as the next two.
    std::atomic<bool> m_closing{false};  // True while a device is closed on purpose.
    std::atomic<bool> m_flush{false};    // flush_playback()'s, for the output's thread.
};

MiniaudioChatDevices::MiniaudioChatDevices(bool silent) {
    const ma_backend none = ma_backend_null;

    m_ready = ma_context_init(silent ? &none : nullptr, silent ? 1 : 0, nullptr, &m_context)
              == MA_SUCCESS;
}

MiniaudioChatDevices::~MiniaudioChatDevices() {
    MiniaudioChatDevices::close(true);
    MiniaudioChatDevices::close(false);

    if (m_ready) {
        ma_context_uninit(&m_context);
    }
}

void MiniaudioChatDevices::collect(Stream& stream, const ma_device_info* infos, ma_uint32 count) {
    stream.names = {};

    // As many as a list has room for.
    for (std::size_t n = 0; n < std::min<std::size_t>(count, stream.names.size()); ++n) {
        stream.ids[n] = infos[n].id;
        describe(stream.names[n], infos[n].name);
    }
}

#ifdef __ANDROID__
// GameActivity has the numbers AAudio wants. The devices known before stay when Android has none for a moment,
// as while a headset connects again.
void MiniaudioChatDevices::ask_android(Stream& stream, bool input) {
    auto* const env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());

    // The most references to Java's objects this makes.
    if (env == nullptr || env->PushLocalFrame(48) < 0) {
        return;
    }

    auto* const activity = static_cast<jobject>(SDL_GetAndroidActivity());
    auto* const type = activity != nullptr ? env->GetObjectClass(activity) : nullptr;
    auto* const method = type != nullptr
                             ? env->GetMethodID(type, "voiceDevices", "(Z)[Ljava/lang/String;")
                             : nullptr;
    // The built-in microphone's number, then each device's number and its name, as texts.
    auto* list = method != nullptr
                     ? static_cast<jobjectArray>(
                           env->CallObjectMethod(activity, method, input ? JNI_TRUE : JNI_FALSE)
                       )
                     : nullptr;

    // Java threw: there is no list.
    if (env->ExceptionCheck() != 0) {
        env->ExceptionClear();
        list = nullptr;
    }

    // At least one device.
    if (list != nullptr && env->GetArrayLength(list) >= 3) {
        const auto text = [env, list](jsize index) {
            auto* const value = static_cast<jstring>(env->GetObjectArrayElement(list, index));
            const char* const chars = env->GetStringUTFChars(value, nullptr);
            std::string result = chars != nullptr ? chars : "";

            if (chars != nullptr) {
                env->ReleaseStringUTFChars(value, chars);
            }

            return result;
        };
        const auto number = [&text](jsize index) {
            const std::string digits = text(index);
            int value = 0;

            std::from_chars(digits.data(), digits.data() + digits.size(), value);

            return value;
        };

        if (input) {
            m_built_in.aaudio = number(0);
        }

        stream.names = {};
        const jsize count =
            std::min<jsize>(env->GetArrayLength(list) / 2, static_cast<jsize>(stream.names.size()));

        // Two texts each, after the first.
        for (jsize n = 0; n < count; ++n) {
            stream.ids[static_cast<std::size_t>(n)].aaudio = number(1 + 2 * n);
            describe(stream.names[static_cast<std::size_t>(n)], text(2 + 2 * n));
        }
    }

    env->PopLocalFrame(nullptr);
}
#endif

ChatDeviceList MiniaudioChatDevices::scan() {
    ma_device_info* inputs = nullptr;
    ma_device_info* outputs = nullptr;
    ma_uint32 input_count = 0;
    ma_uint32 output_count = 0;

    // No sound in this system, for now.
    if (!m_ready
        || ma_context_get_devices(&m_context, &outputs, &output_count, &inputs, &input_count)
               != MA_SUCCESS) {
        return {};
    }

    collect(m_microphone, inputs, input_count);
    collect(m_output, outputs, output_count);
#ifdef __ANDROID__
    // AAudio lists none but its default.
    if (m_context.backend == ma_backend_aaudio) {
        ask_android(m_microphone, true);
        ask_android(m_output, false);
    }
#endif

    return {m_microphone.names, m_output.names};
}

void MiniaudioChatDevices::transfer(
    ma_device* device, void* output, const void* input, ma_uint32 frames
) {
    auto& devices = *static_cast<MiniaudioChatDevices*>(device->pUserData);

    // The microphone's; what there is no room for is lost.
    if (input != nullptr) {
        devices.capture.push({static_cast<const float*>(input), frames});
    }

    // The output's, stereo.
    if (output != nullptr) {
        const std::span<float> samples(
            static_cast<float*>(output), static_cast<std::size_t>(frames) * 2
        );

        // Only the reader may drop them.
        if (devices.m_flush.exchange(false)) {
            devices.playback.discard();
        }

        const std::size_t taken = devices.playback.pop(samples);

        std::ranges::fill(samples.subspan(taken), 0.0f);
    }
}

void MiniaudioChatDevices::notify(const ma_device_notification* notice) {
    auto& devices = *static_cast<MiniaudioChatDevices*>(notice->pDevice->pUserData);
    const bool other = notice->type == ma_device_notification_type_rerouted
                       || notice->type == ma_device_notification_type_interruption_ended
                       || notice->type == ma_device_notification_type_stopped;

    // Not by close().
    if (other && !devices.m_closing.load()) {
        devices.m_changed.store(true);
    }
}

void MiniaudioChatDevices::close(bool input) {
    Stream& stream = input ? m_microphone : m_output;

    // It stops, which is no news.
    if (stream.active) {
        m_closing.store(true);
        ma_device_uninit(&stream.device);
        m_closing.store(false);
        stream.active = false;
    }

    // The other end of its ring is gone, or was never there.
    if (input) {
        capture.discard();
    } else {
        playback.discard();
    }
}

ma_device_config MiniaudioChatDevices::config(bool input, const ma_device_id* id) {
    ma_device_config config =
        ma_device_config_init(input ? ma_device_type_capture : ma_device_type_playback);

    config.sampleRate = kRate;
    config.periodSizeInFrames = kPeriod;
    config.capture.format = ma_format_f32;
    config.playback.format = ma_format_f32;
    config.capture.channels = 1;
    config.playback.channels = 2;
    config.capture.pDeviceID = input ? id : nullptr;
    config.playback.pDeviceID = input ? nullptr : id;
    config.pUserData = this;
    config.dataCallback = transfer;
    config.notificationCallback = notify;
#ifdef __ANDROID__
    // The phone's own, so that Bluetooth headphones stay in stereo.
    if (input && id == nullptr && m_built_in.aaudio != 0
        && m_context.backend == ma_backend_aaudio) {
        config.capture.pDeviceID = &m_built_in;
    }

    // Has the system take the echo out where it can.
    config.aaudio.inputPreset = ma_aaudio_input_preset_voice_communication;
    config.opensl.recordingPreset = ma_opensl_recording_preset_voice_communication;
#endif

    return config;
}

bool MiniaudioChatDevices::open(bool input, int key) {
    close(input);

    // There is no output without a choice: the game's own is the engine's.
    if (!m_ready || (!input && key == 0)) {
        return false;
    }

    Stream& stream = input ? m_microphone : m_output;
    const ma_device_id* id = nullptr;

    // The one that was chosen, if it is there.
    if (key != 0) {
        const auto found = std::ranges::find(stream.names, key, &ChatDevice::key);

        if (found == stream.names.end()) {
            return false;
        }

        id = &stream.ids[static_cast<std::size_t>(found - stream.names.begin())];
    }

    const ma_device_config wanted = config(input, id);

    if (ma_device_init(&m_context, &wanted, &stream.device) != MA_SUCCESS) {
        return false;
    }

    stream.active = true;

    // It is there and does not run.
    if (ma_device_start(&stream.device) != MA_SUCCESS) {
        close(input);
        return false;
    }

    return true;
}

}  // namespace

const std::size_t kChatDevicesBytes = sizeof(MiniaudioChatDevices);

std::unique_ptr<ChatDevices> make_chat_devices(bool silent) {
    return std::make_unique<MiniaudioChatDevices>(silent);
}

}  // namespace openrac::taunter
