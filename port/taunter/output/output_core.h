// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Everything the output does but its threads: the ring between the mixer and the device, the mixer's pace,
// the ring's size, a device that is late, silent, lost or another, and the clock of what is heard. Each part
// is told the time and called by its own thread (output.h); the tests call them all, in made-up time.

#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>

#include "taunter/control/timeline.h"
#include "taunter/dsp/ramp.h"
#include "taunter/output/clock.h"
#include "taunter/output/device.h"
#include "taunter/output/ring.h"
#include "taunter/spatial/layout.h"

namespace openrac::taunter {

// How long a device may go without asking for sound before it is opened again, and the longest that wait
// grows to, doubled each time: a phone's audio can be busy with a call for minutes.
constexpr std::int64_t kStallNs = 1'500'000'000;
constexpr std::int64_t kMostStallNs = 30'000'000'000;
// The ring at its largest: 60 ms. A START VALUE of the plan.
constexpr std::int64_t kMostRing = 2'880;
// What the ring has beyond one request of the device, for the mixer to be late in: 4 ms.
constexpr std::int64_t kSpare = 192;

// What the output needs.
struct OutputParts {
    std::unique_ptr<Device> device;  // What plays; closed.
    std::function<void(std::span<float>)>
        render;  // Mixes the next frames, any number of them, in stereo.
    // The same for any layout, in place of render(); may be empty.
    std::function<void(std::span<float>, Layout)> render_for;
    Layout layout = Layout::Stereo;  // What the player wants.
    Timeline* timeline = nullptr;    // The engine's, which the mixer goes by.
    std::int64_t begin = 0;          // The engine's frame that is mixed next.
    // The frames ahead in the ring, fixed; none for as many as it takes. 0: no ring, each request of the
    // device is mixed as it comes.
    std::optional<std::int64_t> ring;
    std::string device_name;  // The one to play on; empty for the default.
    // How else to ask for the mixer's thread to go before the others, on that thread, when the system
    // refuses (thread_priority.h); may be empty.
    std::function<void()> ask_priority;
};

// How the device was served, since the last time it was asked.
struct OutputHealth {
    std::uint32_t requests = 0;      // The device's requests.
    std::uint32_t reopens = 0;       // Times it was opened again.
    std::uint32_t underruns = 0;     // Requests the ring had not enough for.
    std::uint32_t short_frames = 0;  // The frames of silence the device got for it.
    std::int64_t least_left =
        0;                      // The fewest frames the ring had left after a request; 0 for a gap.
    double worst_gap_ms = 0.0;  // The longest time between two requests.
    double worst_render_ms = 0.0;  // The longest mix of a quantum.
};

// The output. Neither copyable nor movable; large, so on the heap.
class OutputCore final : public FrameSource {
public:
    explicit OutputCore(OutputParts parts);

    ~OutputCore() override { m_parts.device->close(); }

    OutputCore(const OutputCore&) = delete;
    OutputCore& operator=(const OutputCore&) = delete;

    // ---- The device's thread ----

    void take(std::span<float> out, std::size_t channels) noexcept override;

    // ---- The mixer's thread ----

    // Mixes what is due at `now_ns`, and drops it while there is no device: a timer then stands in for
    // it, so the game's sounds and recordings go on. Returns when to be called next.
    std::int64_t mix(std::int64_t now_ns);

    // ---- The worker's thread, which a device may block ----

    // Opens the device when there is none, and again when it is lost or silent.
    void tend(std::int64_t now_ns);

    // ---- Any thread ----

    // Has it all rest, as for a phone's app in the background, or go on: the device is closed, nothing is mixed, and the
    // time is left out. Output::rest() is for who has its threads.
    void rest(bool resting) noexcept { m_resting.store(resting, std::memory_order_release); }

    // Returns whether it is to rest.
    [[nodiscard]] bool resting() const noexcept {
        return m_resting.load(std::memory_order_acquire);
    }

    // Returns whether it does: there is nothing for the mixer's thread to do until it goes on.
    [[nodiscard]] bool rests() const noexcept {
        return resting() && !m_open.load(std::memory_order_acquire) && !playing();
    }

    // Has the mix made for `layout`, and the device opened again when that needs another number of loudspeakers.
    void set_layout(Layout layout) noexcept { m_wanted.store(layout, std::memory_order_relaxed); }

    // Returns what the mix is made for: stereo in place of what is wanted while the device has too few loudspeakers for
    // it, or there is none.
    [[nodiscard]] Layout layout() const noexcept;

    // Returns the frames mixed, the quantum in work included, that have not left the ring.
    [[nodiscard]] std::size_t unheard_frames() const noexcept;

    // Returns the clock of what is heard, in the engine's frames; and whether it is to be gone by.
    [[nodiscard]] const HeardClock& heard() const noexcept { return m_heard; }

    // Returns the frames the ring holds ahead now.
    [[nodiscard]] std::int64_t ring_frames() const noexcept {
        return m_ring_frames.load(std::memory_order_relaxed);
    }

    // Returns how many gaps there were, and how often a device was opened, since the start.
    [[nodiscard]] std::uint32_t underruns() const noexcept {
        return m_all_underruns.load(std::memory_order_relaxed);
    }

    [[nodiscard]] std::uint32_t opens() const noexcept {
        return m_opens.load(std::memory_order_relaxed);
    }

    // Returns whether a device plays.
    [[nodiscard]] bool playing() const noexcept { return m_live.load(std::memory_order_acquire); }

    // Returns what plays, or played last. It may wait for the worker, but never for a device.
    [[nodiscard]] DeviceInfo device() const;
    // Returns why there is no device, or nothing. As device().
    [[nodiscard]] std::string why_not() const;
    // Returns the health since the last call, and begins anew.
    OutputHealth take_health() noexcept;

private:
    // The mixer's: lets the device take over from the timer, or the timer from it, also when it is there
    // but asks for nothing.
    void hand_over(std::int64_t now_ns) noexcept;
    // The mixer's: reads what the device has asked for and said.
    void follow_device(std::int64_t now_ns) noexcept;
    // The mixer's: has the ring grow after an underrun, and shrink after a long time without one.
    void fit_ring(std::int64_t now_ns) noexcept;
    // Mixes one quantum, or `out`, and measures it.
    void render(std::span<float> out, Layout layout);
    // The device's, without a ring: the same for a device with another number of loudspeakers than `layout`.
    void render_narrow(std::span<float> out, std::size_t channels, Layout layout) noexcept;
    // The device's: fills `out` from the ring, with a fade where it runs out.
    void take_from_ring(std::span<float> out, std::size_t channels, std::int64_t now_ns) noexcept;
    // The worker's: opens and closes.
    void open(std::int64_t now_ns);
    void close() noexcept;
    // The worker's: whether the device is to be opened again at `now_ns`.
    bool wants_another(std::int64_t now_ns);

    OutputParts m_parts;  // As given.
    OutputRing m_ring;    // From the mixer to the device.

    // ---- Between the threads. All atomic ----
    std::atomic<bool> m_open{false};             // The worker's word: a device asks.
    std::atomic<bool> m_live{false};             // The mixer's: it is the device's turn to take.
    std::atomic<bool> m_taking{false};           // The device's: it is taking from the ring.
    std::atomic<std::int64_t> m_live_since{0};   // When that began.
    std::atomic<std::uint32_t> m_opens{0};       // How often a device was opened.
    std::atomic<std::int64_t> m_asked_ns{0};     // The device's last request; 0 for none.
    std::atomic<std::int64_t> m_largest{0};      // Its largest one, in frames.
    std::atomic<std::int64_t> m_handed{0};       // The frames it was given, silence included.
    std::atomic<std::int64_t> m_silence{0};      // By how much that is ahead of the engine's count.
    PositionSlot m_request;                      // Its last request: the first frame, and when.
    std::atomic<std::int64_t> m_reserved{0};     // The frames whose mixing has begun.
    std::atomic<std::int64_t> m_ring_frames{0};  // The ring's size now.
    std::atomic<bool> m_resting{false};          // rest()'s.
    std::atomic<Layout> m_wanted;                // set_layout()'s.
    std::atomic<std::size_t> m_channels{2};      // The samples of a frame the device asks for.
    std::atomic<std::uint32_t> m_all_underruns{0};  // Every underrun so far, for fit_ring().
    HeardClock m_heard;                             // What is heard. The mixer observes.

    // The health's counts. All atomic.
    std::atomic<std::uint32_t> m_requests{0};
    std::atomic<std::uint32_t> m_reopens{0};
    std::atomic<std::uint32_t> m_underruns{0};
    std::atomic<std::uint32_t> m_short{0};
    std::atomic<std::int64_t> m_least_left{OutputRing::kRoom};
    std::atomic<std::int64_t> m_worst_gap{0};
    std::atomic<std::int64_t> m_worst_render{0};

    // ---- The device's thread's ----
    bool m_silent = true;         // The last frame it got was silence: what comes next fades in.
    std::int64_t m_burst_ns = 0;  // When its last request began.
    std::int64_t m_burst_frames =
        0;  // What it has asked for since: a system may ask in several calls.

    // ---- The mixer's ----
    std::int64_t m_mixed = 0;            // The engine's frames mixed.
    std::uint32_t m_opens_seen = 0;      // The m_opens the clocks are for.
    std::int64_t m_request_seen = 0;     // The last request's time.
    bool m_paced = false;                // True once m_pace has a request of this device.
    SmoothClock m_pace;                  // The frame that leaves the ring.
    std::uint32_t m_underruns_seen = 0;  // Those the ring has grown for.
    std::int64_t m_calm_since = 0;       // When it last changed its size.
    std::array<float, static_cast<std::size_t>(kQuantumFrames) * kMostChannels> m_quantum{};

    // ---- The worker's ----
    std::int64_t m_opened_ns = 0;  // When the device was opened.
    bool m_rested = false;         // Whether it rested the last time.
    std::size_t m_asked_channels =
        2;  // The loudspeakers it was opened for, whether it has them or not.
    std::int64_t m_tended_ns = 0;       // When tend() was last called.
    std::int64_t m_try_ns = 0;          // When to try again.
    std::int64_t m_wait_ns = kStallNs;  // How long a device may be silent, or gone, next.
    std::int64_t m_looked_ns = 0;       // When the devices' names were last looked at.

    mutable std::mutex m_words;  // Guards the two below, which are read for the log and the menu.
    DeviceInfo m_info;           // What was opened last.
    std::string m_why_not;       // Why nothing is open.
};

}  // namespace openrac::taunter
