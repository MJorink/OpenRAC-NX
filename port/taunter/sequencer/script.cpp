// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The pool of scripts (script.h).

#include "taunter/sequencer/script.h"

#include <algorithm>
#include <numeric>

namespace openrac::taunter {

Script* ScriptPool::add(std::uint32_t handle) noexcept {
    // Every place is taken.
    if (m_size == kScripts) {
        return nullptr;
    }

    const auto at = m_order.begin() + static_cast<std::ptrdiff_t>(place_of(handle));
    const auto free = m_order.begin() + static_cast<std::ptrdiff_t>(m_size);

    // The first free place goes in at `at`, and the later handles move down.
    std::rotate(at, free, free + 1);
    ++m_size;
    Script& script = m_scripts[*at];

    script = Script{};
    script.handle = handle;

    return &script;
}

Script* ScriptPool::find(std::uint32_t handle) noexcept {
    const std::size_t n = place_of(handle);

    return n < m_size && (*this)[n].handle == handle ? &(*this)[n] : nullptr;
}

void ScriptPool::remove(std::size_t n) noexcept {
    const auto at = m_order.begin() + static_cast<std::ptrdiff_t>(n);

    // Its place becomes the first free one.
    std::rotate(at, at + 1, m_order.begin() + static_cast<std::ptrdiff_t>(m_size));
    --m_size;
}

void ScriptPool::clear() noexcept {
    std::iota(m_order.begin(), m_order.end(), std::uint16_t{0});
    m_size = 0;
}

std::size_t ScriptPool::place_of(std::uint32_t handle) const noexcept {
    // The first whose handle is not below it.
    const auto at = std::lower_bound(
        m_order.begin(),
        m_order.begin() + static_cast<std::ptrdiff_t>(m_size),
        handle,
        [this](std::uint16_t place, std::uint32_t wanted) {
            return m_scripts[place].handle < wanted;
        }
    );

    return static_cast<std::size_t>(at - m_order.begin());
}

}  // namespace openrac::taunter
