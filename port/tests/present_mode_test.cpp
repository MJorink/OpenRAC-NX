// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Vulkan present-mode selection (polaris/backends/vulkan/presentation/present_mode.h): immediate,
// vsync, adaptive and mailbox (tear-free, non-blocking) across the modes a surface may offer, and
// the swap interval reported back to the frontend.

#include "polaris/backends/vulkan/presentation/present_mode.h"
#include "tests/check.h"

namespace {

using openrac::vk::choose_present_mode;
using openrac::vk::ChosenPresentMode;
using openrac::vk::OfferedPresentModes;
using openrac::vk::reported_swap_interval;

// Mailbox (2) prefers latest-ready, then mailbox, then immediate (never stalling on FIFO when
// immediate is available), and FIFO only when nothing else exists.
void test_mailbox_selection() {
    const OfferedPresentModes all{
        .immediate = true, .mailbox = true, .fifo_relaxed = true, .fifo_latest_ready = true
    };
    const OfferedPresentModes mailbox_only{
        .immediate = true, .mailbox = true, .fifo_relaxed = true, .fifo_latest_ready = false
    };
    const OfferedPresentModes immediate_only{
        .immediate = true, .mailbox = false, .fifo_relaxed = true, .fifo_latest_ready = false
    };
    const OfferedPresentModes fifo_only{};

    CHECK(choose_present_mode(2, true, all) == ChosenPresentMode::FifoLatestReady);
    CHECK(choose_present_mode(2, false, all) == ChosenPresentMode::Mailbox);
    CHECK(choose_present_mode(2, true, mailbox_only) == ChosenPresentMode::Mailbox);
    CHECK(choose_present_mode(2, true, immediate_only) == ChosenPresentMode::Immediate);
    CHECK(choose_present_mode(2, true, fifo_only) == ChosenPresentMode::Fifo);
}

// Immediate (0), VSync (1) and Adaptive (-1) keep their existing selection rules.
void test_existing_modes_unchanged() {
    const OfferedPresentModes all{
        .immediate = true, .mailbox = true, .fifo_relaxed = true, .fifo_latest_ready = true
    };
    const OfferedPresentModes no_immediate{
        .immediate = false, .mailbox = true, .fifo_relaxed = false, .fifo_latest_ready = true
    };

    CHECK(choose_present_mode(0, true, all) == ChosenPresentMode::Immediate);
    CHECK(choose_present_mode(0, true, no_immediate) == ChosenPresentMode::FifoLatestReady);
    CHECK(choose_present_mode(0, false, no_immediate) == ChosenPresentMode::Mailbox);
    CHECK(choose_present_mode(1, true, all) == ChosenPresentMode::Fifo);
    CHECK(choose_present_mode(-1, true, all) == ChosenPresentMode::FifoRelaxed);
    CHECK(choose_present_mode(-1, true, no_immediate) == ChosenPresentMode::Fifo);
}

// Reported intervals distinguish mailbox (2) from uncapped immediate fallback (0).
void test_reported_swap_interval() {
    CHECK(reported_swap_interval(2, ChosenPresentMode::FifoLatestReady) == 2);
    CHECK(reported_swap_interval(2, ChosenPresentMode::Mailbox) == 2);
    CHECK(reported_swap_interval(2, ChosenPresentMode::Immediate) == 0);
    CHECK(reported_swap_interval(2, ChosenPresentMode::Fifo) == 1);

    // An uncapped request (0) that fell back to mailbox still reports 0 so pacing does not cap it.
    CHECK(reported_swap_interval(0, ChosenPresentMode::Mailbox) == 0);
    CHECK(reported_swap_interval(0, ChosenPresentMode::FifoLatestReady) == 0);
    CHECK(reported_swap_interval(0, ChosenPresentMode::Immediate) == 0);
    CHECK(reported_swap_interval(-1, ChosenPresentMode::FifoRelaxed) == -1);
    CHECK(reported_swap_interval(1, ChosenPresentMode::Fifo) == 1);
}

}  // namespace

int main() {
    test_mailbox_selection();
    test_existing_modes_unchanged();
    test_reported_swap_interval();

    return openrac::test::result();
}
