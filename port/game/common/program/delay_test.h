// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The test of the audio delay (the menu's Game page): every second and a half a click is played, and a light
// goes on when it is reckoned to be heard. The player moves the delay until both come together.

#pragma once

#include <cstdint>

namespace openrac::program {

// When it clicks and when the light is on. A value type; the window's thread's.
class DelayTest {
public:
    // Returns whether a click is to be played at `now_ns`; if so clicked() follows.
    [[nodiscard]] bool due(std::int64_t now_ns) const {
        return m_clicked_ns == 0 || now_ns - m_clicked_ns >= kEveryNs;
    }

    // A click was played at `now_ns`, and is in the mix from its frame `frame` on.
    void clicked(std::int64_t now_ns, std::int64_t frame) {
        m_clicked_ns = now_ns;
        m_frame = frame;
    }

    // Returns whether the light is on while the mix's frame `heard` is heard.
    [[nodiscard]] bool lit(double heard) const {
        const double since = heard - static_cast<double>(m_frame);

        return m_clicked_ns != 0 && since >= 0.0 && since < kLitFrames;
    }

private:
    // More than any delay there is, so that no light is taken for the click before it.
    static constexpr std::int64_t kEveryNs = 1'500'000'000;
    // 80 ms: a few pictures.
    static constexpr double kLitFrames = 3'840.0;

    std::int64_t m_clicked_ns = 0;  // When it last clicked; 0 for never.
    std::int64_t m_frame = 0;       // The click's frame in the mix.
};

// Does the test for this picture, or, with `on` false, ends it. Returns whether the light is on. The new
// sound engine's alone; the window's thread's.
bool delay_test(bool on);

// Returns whether the sound is in stereo though the player asked for more (Settings::audio_output): the device has too
// few speakers, or two players share the screen.
bool sound_in_stereo();

// Returns the name of the device the sound plays on, by which its delay is kept (Settings::audio_delays);
// empty while there is none.
const char* sound_device();

}  // namespace openrac::program
