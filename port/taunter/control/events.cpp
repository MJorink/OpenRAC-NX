// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The event queue that events.h declares.

#include "taunter/control/events.h"

namespace openrac::taunter {
namespace {

// Whether an event of `kind` is for the log alone, and may be lost.
constexpr bool is_news(EventKind kind) {
    return kind == EventKind::Unsupported || kind == EventKind::Underrun;
}

}  // namespace

void EventQueue::send(const Event& event) noexcept {
    const std::uint64_t taken = m_queue.written() - m_queue.read();

    // News leaves the slots free that the events that must arrive may need.
    if ((is_news(event.kind) && kEventSlots - taken <= kEventsKept) || !m_queue.push(event)) {
        m_lost.fetch_add(1, std::memory_order_relaxed);
    }
}

bool EventQueue::read(Event& event) noexcept {
    const Event* oldest = m_queue.front();

    // The mixer has said nothing new.
    if (oldest == nullptr) {
        return false;
    }

    event = *oldest;
    m_queue.pop();

    return true;
}

}  // namespace openrac::taunter
