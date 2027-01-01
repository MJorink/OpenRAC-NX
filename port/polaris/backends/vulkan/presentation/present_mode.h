// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Present-mode selection for Vulkan swapchains (vk_present.cpp) and the interval reported back
// (vk.cpp): pure functions over the modes a surface offers so tests/present_mode_test.cpp can
// check every combination without a Vulkan device.

#pragma once

namespace openrac::vk {

// The surface's offered present modes (beyond FIFO, which every Vulkan surface offers).
struct OfferedPresentModes {
    bool immediate = false;
    bool mailbox = false;
    bool fifo_relaxed = false;
    bool fifo_latest_ready = false;
};

// The present mode chosen for a swap interval (mapped to VkPresentModeKHR in vk_present.cpp).
enum class ChosenPresentMode {
    Immediate,
    Mailbox,
    Fifo,
    FifoRelaxed,
    FifoLatestReady,
};

// Chooses the present mode for `interval` (-1 adaptive, 0 immediate, 1 vsync, 2 mailbox) from
// `offered`. `latest_ready_allowed`: present timing is on and the device enabled the mode.
inline ChosenPresentMode choose_present_mode(
    int interval, bool latest_ready_allowed, const OfferedPresentModes& offered
) {
    // A swap interval of 0 asks for frames shown as soon as they are done.
    if (interval == 0) {
        // Immediate shows the frame at once, tearing allowed.
        if (offered.immediate) {
            return ChosenPresentMode::Immediate;
        }

        // Uncapped without tearing: the latest frame at each refresh, as mailbox, where offered.
        if (latest_ready_allowed && offered.fifo_latest_ready) {
            return ChosenPresentMode::FifoLatestReady;
        }

        // Mailbox replaces a waiting frame with the newer one and does not tear.
        if (offered.mailbox) {
            return ChosenPresentMode::Mailbox;
        }
    }

    // A swap interval of 2 asks for no wait and no tearing: the latest frame at each refresh,
    // falling back to immediate rather than blocking a one-frame-a-tick game on FIFO.
    if (interval == 2) {
        // Latest-ready shows the newest frame at each refresh without tearing or waiting.
        if (latest_ready_allowed && offered.fifo_latest_ready) {
            return ChosenPresentMode::FifoLatestReady;
        }

        // Mailbox replaces a waiting frame with the newer one and does not tear.
        if (offered.mailbox) {
            return ChosenPresentMode::Mailbox;
        }

        // Neither tear-free non-blocking mode is offered: immediate keeps the tick unblocked.
        if (offered.immediate) {
            return ChosenPresentMode::Immediate;
        }
    }

    // A negative interval asks for adaptive sync: late frames shown at once, the rest at a refresh.
    if (interval < 0 && offered.fifo_relaxed) {
        return ChosenPresentMode::FifoRelaxed;
    }

    return ChosenPresentMode::Fifo;
}

// The swap interval reported back for `requested` when the surface got `mode`: -1 adaptive,
// 0 immediate/uncapped, 1 vsync, 2 mailbox. An uncapped request (0) that fell back to mailbox
// still reports 0 so pacing does not cap it to the display's refresh.
inline int reported_swap_interval(int requested, ChosenPresentMode mode) {
    // Adaptive sync reads as -1.
    if (mode == ChosenPresentMode::FifoRelaxed) {
        return -1;
    }

    // A refresh per frame reads as 1.
    if (mode == ChosenPresentMode::Fifo) {
        return 1;
    }

    // A mailbox request that got a tear-free non-blocking mode reports 2.
    if (requested == 2
        && (mode == ChosenPresentMode::Mailbox || mode == ChosenPresentMode::FifoLatestReady)) {
        return 2;
    }

    return 0;
}

}  // namespace openrac::vk
