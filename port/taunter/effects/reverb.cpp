// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The reverb's depth, and its way into the mix (reverb.h).

#include "taunter/effects/reverb.h"

#include <algorithm>
#include <array>

namespace openrac::taunter {
namespace {

// libsd's types, 0 of which is off.
constexpr std::int32_t kTypes = 10;
// Its two types with one line a side.
constexpr std::int32_t kEcho = 7;
constexpr std::int32_t kDelay = 8;
// Full depth.
constexpr std::int32_t kFullDepth = 0x7FFF;
// The frames of one of the library's ticks.
constexpr std::uint32_t kTickFrames = 200;

// Returns `depth` within what there is.
float held(std::int32_t depth) noexcept {
    return static_cast<float>(std::clamp(depth, 0, kFullDepth));
}

}  // namespace

bool Reverb::has_delay(std::int32_t type) noexcept {
    return type == kEcho || type == kDelay;
}

std::unique_ptr<Reverb> Reverb::make(std::int32_t type, std::int32_t delay) {
    // Off, or no type of libsd's.
    if (type <= 0 || type >= kTypes) {
        return nullptr;
    }

    return std::make_unique<Reverb>(type, delay);
}

Reverb::Reverb(std::int32_t type, std::int32_t delay) : m_type(type), m_network(type, delay) {}

void Reverb::set(std::int32_t depth, std::int32_t feedback) noexcept {
    if (has_delay(m_type)) {
        m_network.set_feedback(feedback);
    }

    m_depth = held(depth);
    m_target = m_depth;
    m_gliding = 0;
}

void Reverb::glide(std::int32_t depth, std::int32_t delta) noexcept {
    m_target = held(depth);
    m_gliding =
        std::max<std::uint32_t>(static_cast<std::uint32_t>(std::max(delta, 0)) * kTickFrames, 1);
    m_step = (m_target - m_depth) / static_cast<float>(m_gliding);
}

void Reverb::move_depth() noexcept {
    // The glide's last step lands on its end.
    if (m_gliding > 0) {
        --m_gliding;
        m_depth = m_gliding == 0 ? m_target : m_depth + m_step;
    }
}

void Reverb::add_to(std::span<const float> send, std::span<float> out) noexcept {
    // Frame by frame.
    for (std::size_t n = 0; n < out.size(); n += 2) {
        move_depth();

        const float share = m_depth / 32768.0f;
        const std::array<float, 2> heard = m_network.run(
            send.empty() ? std::array<float, 2>{} : std::array<float, 2>{send[n], send[n + 1]}
        );

        out[n] += heard[0] * share;
        out[n + 1] += heard[1] * share;
    }
}

}  // namespace openrac::taunter
