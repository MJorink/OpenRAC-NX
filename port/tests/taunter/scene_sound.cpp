// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The drift of a scene's recordings (game/common/program/scene_sound.h) on made-up ticks and a
// made-up clock. Expected values are arithmetic: a scene of so many ticks lasts so long.

#include "program/scene_sound.h"

#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

#include "program/delay_test.h"
#include "program/scene_report.h"
#include "tests/check.h"

using openrac::program::SceneDrift;
using openrac::program::SceneSound;

namespace {

// A second in nanoseconds, the engine's output frames in one, and the games' ticks in one.
constexpr std::int64_t kSecondNs = 1'000'000'000;
constexpr std::int64_t kOutputRate = 48'000;
constexpr int kTicks = 60;

// Returns a recording of group 2 at 44,100 Hz that has been heard for `heard_ns`.
openrac_stream_state recording(std::int64_t heard_ns) {
    openrac_stream_state state{};

    state.handle = OPENRAC_STREAM_TAG | 1u;
    state.group = 2;
    state.rate = 44'100;
    // One frame more than the time says: a recording not heard yet is not followed.
    state.heard = static_cast<std::uint64_t>(heard_ns * kOutputRate / kSecondNs) + 1;

    return state;
}

// True when `ms` is within a tenth of a millisecond of `expected`.
bool near_ms(double ms, double expected) {
    return std::abs(ms - expected) < 0.1;
}

// Runs `count` ticks at `rate` a second from `from_ns`, the sound `speed` times the clock's.
void run(SceneSound& scene, std::int64_t from_ns, int count, int rate, double speed) {
    // One tick at its time, with the recording as far as the sound's own clock has it.
    for (int n = 0; n <= count; ++n) {
        const std::int64_t passed = n * kSecondNs / rate;

        const std::array state{
            recording(static_cast<std::int64_t>(static_cast<double>(passed) * speed))
        };

        CHECK(scene.tick(from_ns + passed, state).empty());
    }
}

// Checks that a scene on time has no drift, and that its end tells the recording it had.
void test_a_scene_on_time_has_no_drift() {
    SceneSound scene(kTicks);

    run(scene, kSecondNs, 10 * kTicks, kTicks, 1.0);
    const std::vector<SceneDrift> ended = scene.end();

    CHECK(ended.size() == 1);
    CHECK(ended[0].group == 2 && ended[0].rate == 44'100);
    CHECK(near_ms(ended[0].length_ms, 10'000.0));
    CHECK(near_ms(ended[0].largest_ms, 0.0) && near_ms(ended[0].last_ms, 0.0));
    CHECK(scene.end().empty());
}

// Checks a game that runs 50 ticks a second for 60: after 10 s the picture is 500 ticks along,
// 8,333 ms of them, so the sound is 1,667 ms early and the picture's side has all of it.
void test_slow_ticks_leave_the_sound_early() {
    SceneSound scene(kTicks);

    run(scene, 0, 500, 50, 1.0);
    const std::vector<SceneDrift> ended = scene.end();

    CHECK(ended.size() == 1);
    CHECK(near_ms(ended[0].last_ms, 10'000.0 - 500'000.0 / 60.0));
    CHECK(near_ms(ended[0].picture_ms, ended[0].last_ms) && near_ms(ended[0].sound_ms, 0.0));
}

// Checks a sound card 0.1 % slow: 10 ms late after 10 s, all of it the sound's.
void test_a_slow_sound_clock_leaves_the_sound_late() {
    SceneSound scene(kTicks);

    run(scene, 0, 10 * kTicks, kTicks, 0.999);
    const std::vector<SceneDrift> ended = scene.end();

    CHECK(ended.size() == 1);
    CHECK(near_ms(ended[0].last_ms, -10.0) && near_ms(ended[0].largest_ms, -10.0));
    CHECK(near_ms(ended[0].sound_ms, -10.0) && near_ms(ended[0].picture_ms, 0.0));
}

// Checks a stop of 200 ms in which the sound waited with the game: no drift, and told as held.
void test_a_held_stretch_is_no_drift() {
    SceneSound scene(kTicks);
    constexpr std::int64_t kHeldNs = kSecondNs / 5;
    const std::array first{recording(0)};
    // A tick later on both sides, with the stop between.
    const std::array second{recording(kSecondNs / kTicks)};

    scene.tick(0, first);
    scene.add_held(kHeldNs);
    scene.tick(kHeldNs + kSecondNs / kTicks, second);
    const std::vector<SceneDrift> ended = scene.end();

    CHECK(ended.size() == 1);
    CHECK(near_ms(ended[0].last_ms, 0.0) && near_ms(ended[0].held_ms, 200.0));
}

// Checks that a paused recording is told as over and followed anew when it goes on.
void test_a_pause_ends_what_was_followed() {
    SceneSound scene(kTicks);
    std::array state{recording(0)};

    CHECK(scene.tick(0, state).empty());
    state[0].paused = 1;
    CHECK(scene.tick(kSecondNs, state).size() == 1);
    CHECK(scene.tick(2 * kSecondNs, state).empty());
    state[0].paused = 0;
    CHECK(scene.tick(3 * kSecondNs, state).empty());
    CHECK(scene.end().size() == 1);
}

// Checks that a recording waiting for its first sound is not followed.
void test_a_recording_not_heard_yet_is_not_followed() {
    SceneSound scene(kTicks);
    std::array state{recording(0)};

    state[0].heard = 0;
    CHECK(scene.tick(0, state).empty());
    CHECK(scene.end().empty());
}

// Checks the rate each game's recordings were made for.
void test_the_video_rates() {
    using openrac::program::video_rate;

    for (const char* const game : {
             "rac1-ntsc",
             "rac1-pal",
             "rac1-pal1",
             "rac1-jp",
             "rac2-ntsc",
             "rac2-ntsc2",
             "rac3-ntsc",
             "rac5-ntsc",
         }) {
        CHECK(std::abs(video_rate(game, 60) - 59.94) < 0.001);
    }

    CHECK(video_rate("rac2-pal", 50) == 50.0);
    CHECK(video_rate("rac3-pal", 60) == 60.0);
    CHECK(video_rate("another", 60) == 60.0);
}

// Checks which causes the log names, one at a time.
void test_the_causes() {
    using openrac::program::scene_causes;
    const openrac::taunter::SceneReport calm{.trust = openrac::taunter::Trust::Reported};
    const openrac::program::SceneCauses usual{60.0, 60.0, {}, {}};

    CHECK(scene_causes(calm, usual) == "none");

    openrac::taunter::SceneReport report = calm;
    openrac::program::SceneCauses causes = usual;

    report.slowest_game = 0.83f;
    report.delay = 200.0f;
    CHECK(scene_causes(report, usual) == "S1 S6");
    report = calm;
    report.trust = openrac::taunter::Trust::None;
    CHECK(scene_causes(report, usual) == "S5");
    causes.video_rate = 59.94;
    causes.now.drift_ppm = -150.0;
    causes.now.underruns = 1;
    causes.now.opens = 1;
    CHECK(scene_causes(calm, causes) == "S2 S3 S4 S5");
    CHECK(openrac::program::scene_line(calm, causes, 3).starts_with("scene sync: level 3, "));
}

// Checks the test of the audio delay: the light goes on as the click is heard, for a moment, and the next
// click comes a second and a half later.
void test_the_delay_test() {
    openrac::program::DelayTest test;

    CHECK(test.due(kSecondNs) && !test.lit(1e9));
    test.clicked(kSecondNs, 96'000);
    CHECK(!test.due(2 * kSecondNs) && test.due(3 * kSecondNs));
    CHECK(!test.lit(95'999.0) && test.lit(96'000.0) && test.lit(98'000.0) && !test.lit(100'000.0));
}

}  // namespace

// Checks the drift case by case.
int main() {
    test_the_delay_test();
    test_the_video_rates();
    test_the_causes();
    test_a_scene_on_time_has_no_drift();
    test_slow_ticks_leave_the_sound_early();
    test_a_slow_sound_clock_leaves_the_sound_late();
    test_a_held_stretch_is_no_drift();
    test_a_pause_ends_what_was_followed();
    test_a_recording_not_heard_yet_is_not_followed();

    return openrac::test::result();
}
