// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The output's threads (output.h).

#include "taunter/output/output.h"

#include <chrono>
#include <utility>

#include "common/precise_wait.h"
#include "taunter/mix/float_mode.h"
#include "taunter/output/thread_priority.h"

namespace openrac::taunter {
namespace {

// How often the worker looks after the device.
constexpr std::chrono::milliseconds kTend{100};

// Returns the steady clock's time.
std::int64_t now_ns() {
    const auto now = std::chrono::steady_clock::now().time_since_epoch();

    return std::chrono::duration_cast<std::chrono::nanoseconds>(now).count();
}

}  // namespace

Output::Output(OutputParts parts)
    : m_ask_priority(std::move(parts.ask_priority)),
      m_core(std::make_unique<OutputCore>(std::move(parts))),
      m_worker([this] { tend(); }),
      m_mixer([this] { mix(); }) {}

Output::~Output() {
    {
        const std::lock_guard lock(m_mutex);
        m_stop.store(true, std::memory_order_release);
    }
    m_wake.notify_all();
    m_worker.join();
    m_mixer.join();
}

void Output::rest(bool resting) {
    {
        const std::lock_guard lock(m_mutex);
        m_core->rest(resting);
    }
    m_wake.notify_all();
}

void Output::mix() {
    const AudioFloatMode mode;
    const AudioPriority priority(m_ask_priority);

    // From quantum to quantum.
    while (!m_stop.load(std::memory_order_acquire)) {
        const std::int64_t next = m_core->mix(now_ns());

        // Nothing to do for as long as that lasts.
        if (m_core->rests()) {
            std::unique_lock lock(m_mutex);

            m_wake.wait(lock, [this] {
                return !m_core->resting() || m_stop.load(std::memory_order_relaxed);
            });
            continue;
        }

#ifdef __SWITCH__
        // Slept to the end: the last stretch spun here would hold a core from the game's own threads.
        precise_wait::nap_until(
#else
        precise_wait::until(
#endif
            std::chrono::steady_clock::time_point(
                std::chrono::duration_cast<std::chrono::steady_clock::duration>(
                    std::chrono::nanoseconds(next)
                )
            )
        );
    }
}

void Output::tend() {
    std::unique_lock lock(m_mutex);

    // Until the program ends.
    while (!m_stop.load(std::memory_order_acquire)) {
        // Whoever ends it does not wait for a device longer than for the one being opened.
        const bool rested = m_core->resting();

        lock.unlock();
        m_core->tend(now_ns());
        lock.lock();
        const auto called = [this, rested] {
            return m_stop.load(std::memory_order_relaxed) || m_core->resting() != rested;
        };

        // While it all rests there is nothing to look after.
        if (rested) {
            m_wake.wait(lock, called);
        } else {
            m_wake.wait_for(lock, kTend, called);
        }
    }
}

}  // namespace openrac::taunter
