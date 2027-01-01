// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// How much of a small part of the screen shows the sky. The games read the depth around the sun back
// and count its empty pixels: that is how strong the sun's flare is, so a wall hides it. Reading
// the graphics card's depth back would hold the game up, so the reads are answered from the last
// frame measured (sky_meter.h), a few ticks old.

#pragma once

#include <cstdint>
#include <mutex>
#include <span>
#include <vector>

namespace openrac::renderer {

// A part of the game's screen, in fractions of it from its top left.
struct SkyArea {
    float x = 0.0f;
    float y = 0.0f;
    float width = 0.0f;
    float height = 0.0f;
    std::uint32_t tick = 0;  // The tick that asked, counted by SkyReads::take_asked().
};

// What the game asks and the frames answer. Safe to use from the game's and the graphics thread.
class SkyReads {
public:
    // Returns how much of `area` was sky, 0 to 1, in the last frame measured near there, and has
    // the next frames measure it. 0 where none was yet: a flare fades in late rather than flash
    // through a wall.
    [[nodiscard]] float ask(SkyArea area);

    // Returns the areas asked for since the last call, and starts the next tick.
    [[nodiscard]] std::vector<SkyArea> take_asked();

    // Notes that `share` of `area`, one that take_asked() gave, was sky.
    void answer(const SkyArea& area, float share);

private:
    // An area measured.
    struct Answer {
        SkyArea area;
        float share = 0.0f;
    };

    std::mutex m_mutex;  // Guards all below.
    std::uint32_t m_tick = 0;
    std::vector<SkyArea> m_asked;
    std::vector<Answer> m_answers;
};

// What a frame measures of the sky.
struct SkyQuestions {
    std::span<const SkyArea> areas{};  // Must live until the frame is drawn.
    SkyReads* reads = nullptr;         // Takes the answers; null measures nothing.
    // The part of the game's screen the target shows, all of it but in split screen.
    SkyArea view{.width = 1.0f, .height = 1.0f};
};

}  // namespace openrac::renderer
