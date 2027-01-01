// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The voice chat's devices: the microphone, and the output the player may choose for the voices alone. That
// one, and the engine's own (output/output.h), are the only playback devices the port opens.

#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <memory>
#include <span>

namespace openrac::taunter {

// Samples from one thread to another, which never wait for each other. `Capacity` is how many there is room
// for. Neither copyable nor movable. Nothing here locks, waits, allocates or frees.
template <std::size_t Capacity>
class SampleRing {
public:
    // Returns how many there are to read. Either thread.
    [[nodiscard]] std::size_t available() const {
        return m_written.load(std::memory_order_acquire) - m_read.load(std::memory_order_acquire);
    }

    // The writer's: adds `input`. Returns false, adding nothing, when it does not fit.
    bool push(std::span<const float> input) {
        const std::size_t at = m_written.load(std::memory_order_relaxed);

        // The reader may free room meanwhile.
        if (input.size() > Capacity - (at - m_read.load(std::memory_order_acquire))) {
            return false;
        }

        // One by one, from the ring's end on at its start.
        for (const float sample : input) {
            m_samples[m_tail] = sample;
            m_tail = (m_tail + 1) % Capacity;
        }

        m_written.store(at + input.size(), std::memory_order_release);

        return true;
    }

    // The reader's: takes as many as there are and `output` has room for. With `add` they are added to it, times
    // `gain`. Returns how many.
    std::size_t pop(std::span<float> output, bool add = false, float gain = 1.0f) {
        const std::size_t at = m_read.load(std::memory_order_relaxed);
        const std::size_t count =
            std::min(output.size(), m_written.load(std::memory_order_acquire) - at);

        // One by one, as above.
        for (float& sample : output.first(count)) {
            sample = (add ? sample : 0.0f) + gain * m_samples[m_head];
            m_head = (m_head + 1) % Capacity;
        }

        m_read.store(at + count, std::memory_order_release);

        return count;
    }

    // The reader's: drops all there are.
    void discard() {
        const std::size_t count = available();

        m_head = (m_head + count) % Capacity;
        m_read.fetch_add(count, std::memory_order_release);
    }

private:
    std::array<float, Capacity> m_samples{};  // Used in turn.
    std::atomic<std::size_t> m_written{0};    // Stored by the writer.
    std::atomic<std::size_t> m_read{0};       // Stored by the reader.
    std::size_t m_tail = 0;                   // Where the next is written. The writer's.
    std::size_t m_head = 0;                   // Where the next is read. The reader's.
};

// One device, as the menu shows it.
struct ChatDevice {
    int key = 0;  // Made of its name, which outlives its place in the list; 0 is none.
    std::array<char, 128> label{};  // Its name.
};

// The devices of one kind; those without a key are none.
using ChatDeviceNames = std::array<ChatDevice, 16>;

// All there are.
struct ChatDeviceList {
    ChatDeviceNames inputs{};   // Microphones.
    ChatDeviceNames outputs{};  // Outputs.
};

// The two devices, at 48 kHz: a microphone, mono, and an output, stereo. Every call is one thread's, the voice
// chat's own; the devices' threads read and fill the rings.
class ChatDevices {
public:
    virtual ~ChatDevices() = default;

    // Returns the devices there are now.
    virtual ChatDeviceList scan() = 0;
    // Opens the microphone, for `input`, or the output `key`; 0 is the system's microphone. One of the kind that
    // is open is closed. Returns whether it is open.
    virtual bool open(bool input, int key) = 0;
    // Closes the microphone, or the output, and drops what its ring has.
    virtual void close(bool input) = 0;
    // Returns, once, whether a device went or became another.
    virtual bool changed() = 0;
    // Has the output drop what it was given and has not played.
    virtual void flush_playback() = 0;

    // What the microphone heard, for the caller to read: a fifth of a second at most.
    SampleRing<9'600> capture;
    // What the output is to play, for the caller to write, interleaved.
    SampleRing<3'840> playback;
};

// Makes the system's devices, closed. With `silent` they are miniaudio's stand-ins, which hear and play nothing.
std::unique_ptr<ChatDevices> make_chat_devices(bool silent);

// The bytes those take, for the voice chat's budget (tests/voice_test.cpp).
extern const std::size_t kChatDevicesBytes;

}  // namespace openrac::taunter
