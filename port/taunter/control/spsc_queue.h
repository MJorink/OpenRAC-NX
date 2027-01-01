// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// A queue between two threads that never waits: the commands to the mixer (lanes.h) and its events
// back (events.h) go through one each.
//
// Two counters say everything, the items written and the items read since the start. Each is stored
// by one thread alone, after the item it stands for, so a thread that sees the other's counter also
// sees the item, or may use its slot again. They have 64 bits and do not run out.

#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace openrac::taunter {

// The bytes two threads' data are kept apart by, so that neither slows the other's cache down.
constexpr std::size_t kCacheLine = 64;

// A queue of `kSlots` items, one thread writing and one reading.
//
// Neither copyable nor movable (it holds atomics). It holds its slots itself: nothing here locks,
// waits, allocates or frees.
template <typename T, std::size_t kSlots>
    requires std::is_trivially_copyable_v<T>
class SpscQueue {
public:
    // The writer: adds `item`. Returns false, adding nothing, when every slot is taken.
    [[nodiscard]] bool push(const T& item) noexcept {
        // Only this thread stores the counter, so it needs no order here.
        const std::uint64_t written = m_written.load(std::memory_order_relaxed);

        // The reader may free a slot meanwhile; this sees at least the slots that are free.
        if (written - m_read.load(std::memory_order_acquire) == kSlots) {
            return false;
        }

        m_items[written % kSlots] = item;
        // After the item: the reader that sees the count sees the item.
        m_written.store(written + 1, std::memory_order_release);

        return true;
    }

    // The reader: the oldest item, or null when there is none. It stays until pop().
    [[nodiscard]] const T* front() const noexcept {
        const std::uint64_t read = m_read.load(std::memory_order_relaxed);

        return read == written() ? nullptr : &m_items[read % kSlots];
    }

    // The reader: lets the oldest item go. There must be one.
    void pop() noexcept {
        // After the item was read: the writer that sees the count may write over it.
        m_read.store(m_read.load(std::memory_order_relaxed) + 1, std::memory_order_release);
    }

    // The items written since the start. Either thread.
    [[nodiscard]] std::uint64_t written() const noexcept {
        return m_written.load(std::memory_order_acquire);
    }

    // The items read since the start. Either thread.
    [[nodiscard]] std::uint64_t read() const noexcept {
        return m_read.load(std::memory_order_acquire);
    }

private:
    static_assert(std::atomic<std::uint64_t>::is_always_lock_free);

    std::array<T, kSlots> m_items{};                              // The slots, used in turn.
    alignas(kCacheLine) std::atomic<std::uint64_t> m_written{0};  // Stored by the writer only.
    alignas(kCacheLine) std::atomic<std::uint64_t> m_read{0};     // Stored by the reader only.
};

}  // namespace openrac::taunter
