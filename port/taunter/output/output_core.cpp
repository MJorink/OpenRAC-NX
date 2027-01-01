// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// What the three threads of the output do (output_core.h).

#include "taunter/output/output_core.h"

#include <algorithm>
#include <chrono>
#include <utility>

#include "common/log.h"

namespace openrac::taunter {
namespace {

// While a device begins it fills its own buffers at once: what the ring does not have then is silence,
// and no underrun.
constexpr std::int64_t kBeginNs = 200'000'000;
// Two calls closer than this are one request: 1 ms.
constexpr std::int64_t kBurstNs = 1'000'000;
// After so long without an underrun the ring gives a step back: 60 s. START VALUE.
constexpr std::int64_t kCalmNs = 60'000'000'000;
// After so long without a request the timer takes over: 250 ms.
constexpr std::int64_t kQuietNs = 250'000'000;
// How often the worker looks whether a device that was asked for by name is there again.
constexpr std::int64_t kLookNs = 5'000'000'000;
// The largest ring that can be asked for: 200 ms.
constexpr std::int64_t kMostFixedRing = 9'600;
// The longest the mixer sleeps, whatever its line says.
constexpr std::int64_t kLongestSleepNs = 20'000'000;

// Keeps the larger of `slot` and `value`.
template <typename Number>
void keep_most(std::atomic<Number>& slot, Number value) noexcept {
    Number seen = slot.load(std::memory_order_relaxed);

    // A failed exchange reads it again.
    while (value > seen && !slot.compare_exchange_weak(seen, value, std::memory_order_relaxed)) {
    }
}

// Returns `ns` in milliseconds.
double milliseconds(std::int64_t ns) noexcept {
    return static_cast<double>(ns) / 1e6;
}

}  // namespace

OutputCore::OutputCore(OutputParts parts)
    : m_parts(std::move(parts)),
      m_wanted(m_parts.layout),
      m_mixed(m_parts.begin) {
    m_ring.begin_at(m_mixed);
    m_reserved.store(m_mixed, std::memory_order_relaxed);
    m_ring_frames.store(
        std::min(m_parts.ring.value_or(kRingFrames), kMostFixedRing), std::memory_order_relaxed
    );
}

// ---- The device's thread ----

void OutputCore::take(std::span<float> out, std::size_t channels) noexcept {
    const std::int64_t now = m_parts.timeline->time_ns();
    const auto frames = static_cast<std::int64_t>(out.size() / channels);
    const std::int64_t before = m_asked_ns.exchange(now, std::memory_order_relaxed);

    // Calls right after one another are one request.
    if (now - before > kBurstNs) {
        m_burst_ns = now;
        m_burst_frames = 0;
        m_requests.fetch_add(1, std::memory_order_relaxed);

        // The first one has none before it.
        if (before != 0) {
            keep_most(m_worst_gap, now - before);
        }
    }

    m_burst_frames += frames;
    // Said before it asks whose turn it is, and the mixer asks the other way round: one of the two sees
    // the other, and the ring has one reader.
    m_taking.store(true, std::memory_order_seq_cst);
    // What a device asks for while it is being opened is for its own buffers.
    const bool live =
        m_live.load(std::memory_order_seq_cst) && m_open.load(std::memory_order_acquire);

    // While it fills its own buffers it asks for more than it does later.
    if (live && now - m_live_since.load(std::memory_order_relaxed) > kBeginNs) {
        keep_most(m_largest, m_burst_frames);
    }

    // What it has got so far, against the engine's count.
    m_silence.store(
        m_handed.load(std::memory_order_relaxed) - m_ring.read_to(), std::memory_order_relaxed
    );

    // The timer has not handed over yet.
    if (!live) {
        std::ranges::fill(out, 0.0f);
        m_silent = true;
    } else if (m_ring_frames.load(std::memory_order_relaxed) == 0) {
        m_request.put({m_ring.read_to(), now, Trust::Reported});
        // Whatever is wanted meanwhile: what fits the device.
        const Layout now_for = layout();

        if (channels_of(now_for) == channels) {
            render(out, now_for);
        } else {
            render_narrow(out, channels, now_for);
        }

        m_ring.begin_at(m_ring.read_to() + frames);
    } else {
        take_from_ring(out, channels, now);
    }

    m_taking.store(false, std::memory_order_release);
    m_handed.fetch_add(frames, std::memory_order_release);
}

void OutputCore::render_narrow(std::span<float> out, std::size_t channels, Layout layout) noexcept {
    const std::size_t made = channels_of(layout);

    // A quantum at a time: the mixer has no use for its buffer meanwhile.
    for (std::size_t done = 0; done < out.size() / channels;) {
        const std::size_t frames =
            std::min(static_cast<std::size_t>(kQuantumFrames), out.size() / channels - done);
        const std::span<float> quantum = std::span(m_quantum).first(frames * made);

        render(quantum, layout);

        for (std::size_t n = 0; n < frames; ++n) {
            const std::span<float> frame = out.subspan((done + n) * channels, channels);

            std::ranges::fill(frame, 0.0f);
            std::ranges::copy(quantum.subspan(n * made, std::min(made, channels)), frame.begin());
        }

        done += frames;
    }
}

void OutputCore::take_from_ring(
    std::span<float> out, std::size_t channels, std::int64_t now_ns
) noexcept {
    const auto frames = static_cast<std::int64_t>(out.size() / channels);
    const auto sides = static_cast<std::int64_t>(channels);
    const std::int64_t have = std::min(m_ring.ready(), frames);
    const std::int64_t first = m_ring.read_to();
    const bool begins = now_ns - m_live_since.load(std::memory_order_relaxed) < kBeginNs;
    const auto fade = static_cast<std::int64_t>(kPauseFade);

    // The device's own buffers, which it fills as it begins.
    if (have < frames && begins) {
        std::ranges::fill(out, 0.0f);
        m_silent = true;
        return;
    }

    // How near that was; a value put back by take_health() meanwhile is lost, no more.
    const std::int64_t left = std::max<std::int64_t>(m_ring.ready() - frames, 0);

    if (left < m_least_left.load(std::memory_order_relaxed)) {
        m_least_left.store(left, std::memory_order_relaxed);
    }

    m_ring.read(out.first(static_cast<std::size_t>(have) * channels), channels);
    std::ranges::fill(out.subspan(static_cast<std::size_t>(have) * channels), 0.0f);

    // Up from silence, over what there is.
    if (std::exchange(m_silent, have < frames)) {
        const std::int64_t up = std::min(fade, have);

        for (std::int64_t n = 0; n < up * sides; ++n) {
            out[static_cast<std::size_t>(n)] *=
                static_cast<float>(n / sides) / static_cast<float>(up);
        }
    }

    // It runs out: down to silence.
    if (have < frames) {
        const std::int64_t down = std::min(fade, have);

        for (std::int64_t n = 0; n < down * sides; ++n) {
            out[static_cast<std::size_t>(have * sides - 1 - n)] *=
                static_cast<float>(n / sides) / static_cast<float>(down);
        }

        m_short.fetch_add(static_cast<std::uint32_t>(frames - have), std::memory_order_relaxed);
        m_underruns.fetch_add(1, std::memory_order_relaxed);
        m_all_underruns.fetch_add(1, std::memory_order_relaxed);
    }

    // Only the first of its calls says which frame left the ring when.
    if (m_burst_frames == frames) {
        m_request.put({first, now_ns, Trust::Reported});
    }
}

// ---- The mixer's thread ----

Layout OutputCore::layout() const noexcept {
    const Layout wanted = m_wanted.load(std::memory_order_relaxed);

    return channels_of(wanted) <= m_channels.load(std::memory_order_acquire) ? wanted
                                                                             : Layout::Stereo;
}

void OutputCore::render(std::span<float> out, Layout layout) {
    const auto frames = static_cast<std::int64_t>(out.size() / channels_of(layout));
    const std::int64_t began = m_parts.timeline->time_ns();

    // Before the mix, so that the game never takes a frame for heard that is not.
    m_reserved.fetch_add(frames, std::memory_order_release);

    // Of who knows stereo alone nothing else is wanted.
    if (m_parts.render_for) {
        m_parts.render_for(out, layout);
    } else {
        m_parts.render(out);
    }

    keep_most(m_worst_render, m_parts.timeline->time_ns() - began);
}

void OutputCore::hand_over(std::int64_t now_ns) noexcept {
    // One that has said nothing for a while plays nothing either: the game's sound goes on without it.
    const bool open = m_open.load(std::memory_order_acquire)
                      && now_ns - m_asked_ns.load(std::memory_order_relaxed) < kQuietNs;

    // As it was.
    if (open == m_live.load(std::memory_order_relaxed)) {
        return;
    }

    // Without a ring the device mixes; what it has mixed is where the timer goes on.
    if (!open) {
        m_mixed = m_reserved.load(std::memory_order_acquire);
        m_heard.restart();

        // With a ring the line goes on as it was, so that no time is lost for the game.
        if (!m_parts.timeline->running()) {
            m_parts.timeline->follow(m_ring.read_to(), now_ns);
        }
    } else if (ring_frames() == 0) {
        m_ring.begin_at(m_mixed);
    }

    m_calm_since = now_ns;
    m_paced = false;
    m_live_since.store(now_ns, std::memory_order_relaxed);
    m_live.store(open, std::memory_order_seq_cst);
}

void OutputCore::follow_device(std::int64_t now_ns) noexcept {
    const std::uint32_t opens = m_opens.load(std::memory_order_acquire);

    // Another one: its frames start again.
    if (std::exchange(m_opens_seen, opens) != opens) {
        m_heard.restart();
    }

    const DevicePosition request = m_request.get();

    // Since the timer handed over.
    if (request.time_ns > m_request_seen
        && request.time_ns >= m_live_since.load(std::memory_order_relaxed)) {
        // The first gives the line, the others bend it.
        if (std::exchange(m_paced, true)) {
            m_pace.observe(request, now_ns);
        } else {
            m_pace.restart(request);
        }

        m_request_seen = request.time_ns;
    }

    DevicePosition heard = m_parts.device->position();
    const std::int64_t silence = m_silence.load(std::memory_order_relaxed);

    // While its first frame is on its way it is at none: that would say how late it is, wrongly.
    if (heard.frame <= 0) {
        return;
    }

    // In the engine's frames.
    heard.frame -= silence;
    m_heard.observe(heard, m_handed.load(std::memory_order_acquire) - silence, now_ns);
}

void OutputCore::fit_ring(std::int64_t now_ns) noexcept {
    // The player, or the platform, has said how large.
    if (m_parts.ring) {
        return;
    }

    const std::int64_t period =
        std::max<std::int64_t>(m_largest.load(std::memory_order_relaxed), 1);
    const std::int64_t least = std::max(kRingFrames, period + kSpare);
    const std::uint32_t underruns = m_all_underruns.load(std::memory_order_relaxed);
    const std::int64_t before = m_ring_frames.load(std::memory_order_relaxed);
    std::int64_t frames = std::max(before, least);

    // One more request ahead for each time it was not enough, and one less after a long calm.
    if (std::exchange(m_underruns_seen, underruns) != underruns) {
        frames = std::max(std::min(frames + period, kMostRing), least);
        m_calm_since = now_ns;
    } else if (frames > least && now_ns - m_calm_since > kCalmNs) {
        frames = std::max(frames - period, least);
        m_calm_since = now_ns;
    }

    if (frames != before) {
        m_ring_frames.store(frames, std::memory_order_relaxed);
    }
}

std::int64_t OutputCore::mix(std::int64_t now_ns) {
    Timeline& timeline = *m_parts.timeline;

    // The line begins with the first call.
    if (!timeline.running() && !(playing() && ring_frames() == 0)) {
        timeline.follow(m_mixed, now_ns);
    }

    hand_over(now_ns);

    // The line ends here, and begins anew with the first call after the rest.
    if (rests()) {
        timeline.stop();
        return now_ns + kLongestSleepNs;
    }

    const bool live = playing();

    // Each request is mixed as it comes, and a command acts at the next.
    if (live && ring_frames() == 0) {
        timeline.stop();
        follow_device(now_ns);

        return now_ns + kLongestSleepNs / 4;
    }

    if (live) {
        follow_device(now_ns);

        // The frame that leaves the ring now, by the device's own pace.
        if (m_paced) {
            timeline.follow(static_cast<std::int64_t>(m_pace.frame_at(now_ns)), now_ns);
        }

        fit_ring(now_ns);
    }

    timeline.set_ring(ring_frames());

    // Whole quanta, one at a time.
    for (std::int64_t due = timeline.quanta_due(m_mixed); due > 0; --due) {
        const Layout now_for = layout();
        const std::span<float> quantum = std::span(m_quantum).first(
            static_cast<std::size_t>(kQuantumFrames) * channels_of(now_for)
        );

        render(quantum, now_for);
        m_ring.write(quantum, channels_of(now_for));
        m_mixed += kQuantumFrames;
    }

    // Nobody else takes them: the timer does, and drops them.
    if (!live && !m_taking.load(std::memory_order_seq_cst)) {
        m_ring.skip_to(timeline.leaving());
    }

    return std::min(timeline.next_due(m_mixed), now_ns + kLongestSleepNs);
}

std::size_t OutputCore::unheard_frames() const noexcept {
    // The read count first: a quantum begun in between makes this a little high, never low.
    const std::int64_t read = m_ring.read_to();

    return static_cast<std::size_t>(
        std::max<std::int64_t>(m_reserved.load(std::memory_order_acquire) - read, 0)
    );
}

OutputHealth OutputCore::take_health() noexcept {
    return {
        .requests = m_requests.exchange(0, std::memory_order_relaxed),
        .reopens = m_reopens.exchange(0, std::memory_order_relaxed),
        .underruns = m_underruns.exchange(0, std::memory_order_relaxed),
        .short_frames = m_short.exchange(0, std::memory_order_relaxed),
        .least_left = m_least_left.exchange(OutputRing::kRoom, std::memory_order_relaxed),
        .worst_gap_ms = milliseconds(m_worst_gap.exchange(0, std::memory_order_relaxed)),
        .worst_render_ms = milliseconds(m_worst_render.exchange(0, std::memory_order_relaxed)),
    };
}

// ---- The worker's thread ----

DeviceInfo OutputCore::device() const {
    const std::lock_guard lock(m_words);

    return m_info;
}

std::string OutputCore::why_not() const {
    const std::lock_guard lock(m_words);

    return m_why_not;
}

void OutputCore::close() noexcept {
    // It asks nothing any more when this returns; then the timer may take over.
    m_parts.device->close();
    m_open.store(false, std::memory_order_release);
}

void OutputCore::open(std::int64_t now_ns) {
    // Counted from the new one's first frame. Nobody asks now.
    m_handed.store(0, std::memory_order_relaxed);
    m_asked_ns.store(0, std::memory_order_relaxed);
    m_largest.store(0, std::memory_order_relaxed);

    m_asked_channels = channels_of(m_wanted.load(std::memory_order_relaxed));
    Result<DeviceInfo> opened =
        m_parts.device->open({m_parts.device_name, m_asked_channels}, *this);

    // The one asked for is gone: the system's own.
    if (!opened && !m_parts.device_name.empty()) {
        opened = m_parts.device->open({{}, m_asked_channels}, *this);
    }

    m_opened_ns = m_parts.timeline->time_ns();
    const std::lock_guard lock(m_words);

    m_channels.store(opened ? opened->channels : 2, std::memory_order_release);

    // None: later again, after twice the time.
    if (!opened) {
        m_why_not = opened.error().message;
        m_try_ns = now_ns + m_wait_ns;
        m_wait_ns = std::min(m_wait_ns * 2, kMostStallNs);
        return;
    }

    m_info = *std::move(opened);
    m_why_not.clear();
    keep_most(m_largest, m_info.period);
    m_opens.fetch_add(1, std::memory_order_release);
    m_open.store(true, std::memory_order_release);
}

bool OutputCore::wants_another(std::int64_t now_ns) {
    // For more loudspeakers; with fewer in use the others are silent.
    if (channels_of(m_wanted.load(std::memory_order_relaxed)) > m_asked_channels) {
        return true;
    }

    // It says so itself.
    if (m_parts.device->lost()) {
        return true;
    }

    const std::int64_t asked = m_asked_ns.load(std::memory_order_relaxed);

    // One that asks well after it was opened plays; one that will not still asks once or twice at first.
    if (asked >= m_opened_ns + kStallNs / 2) {
        m_wait_ns = kStallNs;
    }

    // Silent for too long. Should the next one be too, it gets twice the time.
    if (now_ns - std::max(asked, m_opened_ns) > m_wait_ns) {
        m_wait_ns = std::min(m_wait_ns * 2, kMostStallNs);
        return true;
    }

    // The one asked for by name is there again.
    if (!m_parts.device_name.empty() && m_info.name != m_parts.device_name
        && now_ns - m_looked_ns > kLookNs) {
        m_looked_ns = now_ns;
        const std::vector<std::string> names = m_parts.device->names();

        return std::ranges::find(names, m_parts.device_name) != names.end();
    }

    return false;
}

void OutputCore::tend(std::int64_t now_ns) {
    const bool stood_still = m_tended_ns != 0 && now_ns - m_tended_ns > kStallNs;

    m_tended_ns = now_ns;

    // Nobody is to hear it: a device that is open costs a phone's battery.
    if (resting()) {
        if (m_open.load(std::memory_order_relaxed)) {
            close();
        }

        m_rested = true;
        return;
    }

    // It is wanted again, at once.
    if (std::exchange(m_rested, false)) {
        m_try_ns = now_ns;
        m_wait_ns = kStallNs;
    }

    // The computer slept, or the program was stopped, and the device with it: counted from now.
    if (stood_still) {
        m_opened_ns = now_ns;
        m_try_ns = std::min(m_try_ns, now_ns);
    }

    // It plays, or is about to.
    if (m_open.load(std::memory_order_relaxed)) {
        if (!wants_another(now_ns)) {
            return;
        }

        close();
        m_reopens.fetch_add(1, std::memory_order_relaxed);
    } else if (now_ns < m_try_ns) {
        return;
    }

    open(now_ns);
}

}  // namespace openrac::taunter
