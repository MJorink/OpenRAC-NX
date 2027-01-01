// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The lanes that lanes.h declares: a sender's list of what did not fit, and the mixer's merge.

#include "taunter/control/lanes.h"

#include <algorithm>
#include <utility>

namespace openrac::taunter {

void CommandLane::send(Command command) {
    // The limit never falls, and no frame sent before is past it: so this keeps the lane in order.
    const std::int64_t limit = m_mixed_to.load(std::memory_order_relaxed) + kMostAhead;

    command.frame = std::min(std::max(command.frame, m_last_frame), limit);
    m_last_frame = command.frame;

    // What waits goes first; while any of it does, this one waits behind it.
    if (!flush() || !m_queue.push(command)) {
        m_waiting.add(command);
        ++m_delayed;
    }
}

void CommandLane::send(const Action& action) {
    const std::int64_t mixed_to = m_mixed_to.load(std::memory_order_relaxed);

    // The first since tick(), or too late for that one's frame.
    if (!m_together || *m_together < mixed_to) {
        m_together = m_timeline.frame_now(mixed_to);
    }

    send(Command{*m_together, action});
}

void CommandLane::tick() {
    flush();
    m_together.reset();
}

bool CommandLane::flush() {
    // Ends when nothing waits, or when the lane is full again.
    while (!m_waiting.empty() && m_queue.push(m_waiting.front())) {
        m_waiting.pop();
    }

    return m_waiting.empty();
}

std::uint64_t CommandLane::take_delayed() {
    return std::exchange(m_delayed, 0);
}

void CommandLanes::begin(std::int64_t end) noexcept {
    m_end = std::max(m_end, end);
    // After all this thread did before: see mixed_to().
    m_mixed_to.store(m_end, std::memory_order_release);

    // Counted once, here: a command sent while the quantum's act cannot get in between them.
    for (std::size_t i = 0; i < kLanes; ++i) {
        m_written[i] = m_lanes[i].m_queue.written();
    }
}

bool CommandLanes::next(Command& command) noexcept {
    CommandLane* first = nullptr;
    std::int64_t frame = m_end;

    // The lane whose oldest command acts first. Only an earlier frame takes over, so of equal ones
    // the first lane's stays.
    for (std::size_t i = 0; i < kLanes; ++i) {
        const auto& queue = m_lanes[i].m_queue;

        // Nothing of this quantum is left in the lane.
        if (queue.read() == m_written[i]) {
            continue;
        }

        const Command* oldest = queue.front();

        // A lane's frames never fall, so its oldest command is its earliest.
        if (oldest->frame < frame) {
            first = &m_lanes[i];
            frame = oldest->frame;
        }
    }

    // Every lane is empty, or goes on after the quantum.
    if (first == nullptr) {
        return false;
    }

    command = *first->m_queue.front();
    first->m_queue.pop();

    return true;
}

}  // namespace openrac::taunter
