// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// When a sound begins after the game has asked for it (taunter/control/timeline.h), on a made-up
// device in made-up time: always equally late, not later than before Taunter, and so too when ticks
// come late, the game is held or loads, runs faster than real time, the device changes or goes, the
// computer sleeps, or a save state is loaded. No sound may hang after any of them, nor may sounds
// that were asked for one after the other begin at once.

#include "taunter/control/timeline.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <random>
#include <thread>
#include <variant>
#include <vector>

#include "common/joining_thread.h"
#include "taunter/api/types.h"
#include "taunter/mix/limiter.h"
#include "tests/check.h"
#include "tests/taunter/fake_device.h"
#include "tests/taunter/made_up_sounds.h"

using namespace openrac;
using namespace openrac::taunter;
using test::FakeDevice;
using test::Filled;
using test::g_time_ns;
using test::kMs;
using test::kSecond;
using test::sounds::BankSound;
using test::sounds::Lasts;

namespace {

// The delay the plan gives a call: the ring and a quantum.
constexpr std::int64_t kDelay = kRingFrames + kQuantumFrames;

// The sounds of the bank.
constexpr std::int32_t kOnce = 0;  // Plays for about a tenth of a second.
constexpr std::int32_t kLoop = 1;  // Plays until it is stopped.

// Returns the bank file of them.
std::vector<std::uint8_t> bank_file() {
    constexpr std::array<BankSound, 2> kSounds{BankSound{.lasts = Lasts::Once}, BankSound{}};

    return test::sounds::make_bank(kSounds);
}

// Returns how many frames of 0 the short sound begins with, by one that acts at a known frame.
std::int64_t silent_beginning() {
    const auto lanes = std::make_unique<CommandLanes>();
    const auto events = std::make_unique<EventQueue>();
    const auto mixer = std::make_unique<test::StandInMixer>(*lanes, *events);
    Registry registry(*lanes, *events);
    std::vector<float> out(2000);

    registry
        .play(registry.add_bank(test::make_playable_bank(bank_file())), kOnce, {0x400, -1, 0, 0});
    mixer->render(out);
    const auto first = std::ranges::find_if(out, [](float sample) { return sample != 0.0f; });

    return (first - out.begin()) / 2;
}

// ---- A game on the device ----

// A game that plays on a FakeDevice, and how late its sounds were.
class Game {
public:
    explicit Game(Filled filled = Filled::ByTheTimeline, std::int64_t period = 480)
        : m_device(std::make_unique<FakeDevice>(filled, period)),
          m_bank(registry().add_bank(test::make_playable_bank(bank_file()))) {
        // The device settles.
        m_device->pass(kSecond / 2);
    }

    // Returns what it plays on.
    [[nodiscard]] FakeDevice& device() const { return *m_device; }

    // Returns its sound calls.
    [[nodiscard]] Registry& registry() const { return m_device->registry(); }

    // Returns the sounds there are in the mix.
    [[nodiscard]] std::size_t mixed_sounds() const {
        return m_device->mixer().sequencer().sounds();
    }

    // Plays sound `sound` of the bank. Returns its handle.
    [[nodiscard]] std::uint32_t play(std::int32_t sound) const {
        return registry().play(m_bank, sound, {0x400, -1, 0, 0});
    }

    // Asks for the short sound when nothing plays, and waits for its end. Returns how many frames
    // after the call it began; -1 when it did not begin once.
    [[nodiscard]] std::int64_t delay_of_a_sound() const {
        static const std::int64_t kSilent = silent_beginning();

        m_device->take_starts();
        const std::int64_t called = m_device->playing();
        const std::uint32_t sound = play(kOnce);

        m_device->pass(kSecond / 4);
        const std::vector<std::int64_t> starts = m_device->take_starts();

        CHECK(sound != 0 && !registry().playing(sound));

        return starts.size() == 1 ? starts[0] - called - kSilent : -1;
    }

    // Runs `count` ticks of `ns` each, with nothing in them.
    void ticks(int count, std::int64_t ns) const {
        // One after the other.
        for (int n = 0; n < count; ++n) {
            registry().tick();
            m_device->pass(ns);
        }
    }

    // Stops `sounds`. Returns whether nothing is left then: no sound for the game, none in the mix,
    // and no command on the way.
    [[nodiscard]] bool nothing_hangs(const std::vector<std::uint32_t>& sounds) const {
        // Those that ended by themselves are left alone.
        for (const std::uint32_t sound : sounds) {
            registry().stop(sound);
        }

        ticks(30, 20 * kMs);
        const auto plays = [this](std::uint32_t sound) {
            return registry().playing(sound);
        };

        return mixed_sounds() == 0 && registry().waiting() == 0
               && std::ranges::none_of(sounds, plays);
    }

private:
    std::unique_ptr<FakeDevice> m_device;  // What it plays on.
    std::uint32_t m_bank;                  // Its sounds.
};

// ---- The delay ----

// The delays of many sounds, in frames.
struct Delays {
    std::int64_t least = 1'000'000;  // The shortest.
    std::int64_t most = -1;          // The longest.
    std::int64_t sum = 0;            // All together.
    std::int64_t count = 0;          // The sounds.
};

// Plays 400 sounds in a game of `rate` ticks a second, each 1 to 4 ms after its tick began. Returns
// their delays.
Delays delays(Filled filled, std::int64_t period, std::int64_t rate) {
    const Game game(filled, period);
    std::mt19937 random(1);
    Delays all;

    // The device's requests and the ticks begin at unrelated times.
    game.device().pass(static_cast<std::int64_t>(random() % 10'000'000));
    const std::int64_t began = g_time_ns;

    // A sound every 20 ticks.
    for (std::int64_t n = 0; n < 400; ++n) {
        const std::int64_t work = kMs + static_cast<std::int64_t>(random() % 3'000'000);

        game.device().pass(began + n * 20 * kSecond / rate + work - g_time_ns);
        game.registry().tick();
        const std::int64_t delay = game.delay_of_a_sound();

        all.least = std::min(all.least, delay);
        all.most = std::max(all.most, delay);
        all.sum += delay;
        ++all.count;
    }

    CHECK(game.device().missing() == 0);

    return all;
}

// Checks that a sound begins equally late every time, to the frame, and not later than before
// Taunter. Prints both, for docs/taunter/PROGRESS.md.
void the_delay_is_the_same_each_time() {
    // The limiter looks 1 ms ahead, which this device has not: the new way has to be so much better.
    constexpr auto kLimiter = static_cast<std::int64_t>(kLookAhead);

    // Windows' requests, short ones, and long ones.
    for (const std::int64_t period : {480, 256, 960}) {
        // The two tick rates.
        for (const std::int64_t rate : {60, 50}) {
            const Delays was = delays(Filled::WhenThereIsRoom, period, rate);
            const Delays is = delays(Filled::ByTheTimeline, period, rate);

            std::printf(
                "requests of %lld, %lld ticks: before %.1f to %.1f ms, mean %.1f; now %.1f to %.1f "
                "ms\n",
                static_cast<long long>(period),
                static_cast<long long>(rate),
                static_cast<double>(was.least) / 48.0,
                static_cast<double>(was.most) / 48.0,
                static_cast<double>(was.sum) / static_cast<double>(was.count) / 48.0,
                static_cast<double>(is.least) / 48.0,
                static_cast<double>(is.most) / 48.0
            );
            CHECK(is.least == is.most);
            CHECK(is.most == test::ring_for(period) + kQuantumFrames);
            CHECK((is.most + kLimiter) * was.count <= was.sum);
        }
    }
}

// Checks that it stays so when the mixer's thread wakes late, as far as the ring reaches.
void a_mixer_that_wakes_late() {
    const Game game;
    std::mt19937 random(2);

    // Up to 2 ms late.
    game.device().late = [&] {
        return static_cast<std::int64_t>(random() % 2'000'000);
    };

    // At any time against the requests.
    for (int n = 0; n < 200; ++n) {
        game.device().pass(static_cast<std::int64_t>(random() % 20'000'000));
        CHECK(game.delay_of_a_sound() == kDelay);
    }

    CHECK(game.device().missing() == 0);
}

// Checks that what one tick asks for acts at one frame, though its calls are some time apart: a
// sound that is started and then set silent is not heard.
void one_tick_acts_at_once() {
    const Game game;
    Registry& registry = game.registry();
    std::mt19937 random(3);
    int heard = 0;

    // The calls 0.1 ms apart, at any time against the quanta.
    for (int n = 0; n < 400; ++n) {
        game.device().pass(static_cast<std::int64_t>(random() % 20'000'000));
        registry.tick();
        const std::uint32_t sound = game.play(kLoop);

        game.device().pass(kMs / 10);
        registry.set_params(sound, 1, {0, -1, 0, 0});
        game.device().pass(kSecond / 20);
        heard += game.device().take_starts().empty() ? 0 : 1;
        registry.stop_all();
        game.device().pass(kSecond / 20);
    }

    // Now and then the mixer comes to the frame between the two calls, one time in 50. Before
    // Taunter it could begin a quantum between them as well.
    CHECK(heard < 30);
}

// Checks that the next tick's calls have a frame of their own, also 2 ms after the last tick's, as
// when the game catches up: a sound of the first plays for so long before the second cuts it.
void the_next_tick_has_its_own_frame() {
    const Game game;
    Registry& registry = game.registry();

    // At several times against the quanta.
    for (int n = 0; n < 20; ++n) {
        game.device().pass(kSecond / 20 + n * kMs / 3);
        game.device().take_starts();
        registry.tick();
        const std::uint32_t sound = game.play(kLoop);

        game.device().pass(2 * kMs);
        registry.tick();
        registry.stop_all();
        game.device().pass(kSecond / 20);
        CHECK(sound != 0 && game.device().take_starts().size() == 1);
    }
}

// ---- What can go wrong ----

// Checks ticks that come late, up to a quarter of a second, and are then caught up one right after
// the other: each sound is as late after its call as ever.
void late_ticks() {
    const Game game;
    std::mt19937 random(4);
    std::vector<std::uint32_t> sounds;

    // Each time a wait, then ticks 1 ms apart.
    for (int n = 0; n < 100; ++n) {
        game.device().pass(static_cast<std::int64_t>(random() % 250) * kMs);
        game.ticks(static_cast<int>(random() % 15), kMs);
        sounds.push_back(game.play(kLoop));
        game.ticks(3, kMs);
        game.registry().stop(sounds.back());
        game.device().pass(kSecond / 20);
        CHECK(game.delay_of_a_sound() == kDelay);
    }

    CHECK(game.nothing_hangs(sounds));
}

// Checks a hold, by the menu or because the game loads and runs no tick: the sounds stand where
// they are; one stopped meanwhile is over after it, one started begins with its end, and later ones
// are as late as ever.
void a_hold() {
    const Game game;
    FakeDevice& device = game.device();
    std::vector<std::uint32_t> sounds{game.play(kLoop), game.play(kLoop)};

    device.pass(kSecond / 10);
    device.held = true;
    device.pass(kSecond / 10);
    device.take_starts();
    game.registry().stop(sounds[0]);
    sounds.push_back(game.play(kLoop));

    // Ten seconds, with more commands than a lane holds: all of them are taken.
    for (int n = 0; n < 10'000; ++n) {
        game.registry().set_params(sounds[1], 1, {n % 0x400, 0, 0, 0});
        device.pass(kMs);
    }

    CHECK(game.registry().waiting() == 0 && game.mixed_sounds() == 3);
    CHECK(device.take_starts().empty());
    CHECK(game.registry().playing(sounds[1]));
    device.held = false;
    device.pass(kSecond / 10);
    // The sound goes on.
    CHECK(device.take_starts().size() == 1);
    CHECK(game.mixed_sounds() == 2 && !game.registry().playing(sounds[0]));
    CHECK(game.nothing_hangs(sounds));
    CHECK(game.delay_of_a_sound() == kDelay);
    CHECK(device.missing() == 0);
}

// Checks a game that runs sixteen times as fast as it should: its sounds do not pile up, and each
// is as late as ever.
void faster_than_real_time() {
    const Game game;
    std::vector<std::uint32_t> sounds;
    std::size_t most = 0;

    // Four minutes of a game's ticks, 1 ms each: every tick starts a sound and stops the one of ten
    // ticks before.
    for (std::size_t n = 0; n < 15'000; ++n) {
        sounds.push_back(game.play(kLoop));
        game.registry().stop(sounds[n < 10 ? 0 : n - 10]);
        game.ticks(1, kMs);
        most = std::max(most, game.mixed_sounds());
    }

    // The ten, and those whose release is not over.
    CHECK(most < 60);
    CHECK(std::ranges::count(sounds, 0u) == 0);
    CHECK(game.nothing_hangs({sounds.end() - 100, sounds.end()}));
    CHECK(game.delay_of_a_sound() == kDelay);
}

// Checks devices that change, at once or after a while in which a timer takes the frames in a
// device's place. The mix goes on through it all, so that no sound waits for the device, and after
// it a sound is as late as the new device's ring makes it.
void another_device() {
    const Game game;
    FakeDevice& device = game.device();
    std::mt19937 random(5);

    // Each device's request, and how many milliseconds there is none before it.
    for (const auto& [period, wait] : std::array<std::array<std::int64_t, 2>, 6>{
             {{480, 0}, {480, 2000}, {1024, 300}, {256, 1500}, {960, 3}, {480, 777}}
         }) {
        const std::uint32_t playing = game.play(kLoop);
        const std::uint32_t stopped = game.play(kLoop);

        device.pass(static_cast<std::int64_t>(random() % 10'000'000));
        game.registry().stop(stopped);
        device.replace(period, wait * kMs, true);
        device.pass(kSecond / 10);
        CHECK(!game.registry().playing(stopped) && game.registry().playing(playing));
        CHECK(game.nothing_hangs({playing, stopped}));
        const std::int64_t late = game.delay_of_a_sound() - test::ring_for(period) - kQuantumFrames;

        // Requests of 256 and 1,024 frames are no whole number of nanoseconds: the frame called at
        // can come out as the one before.
        CHECK(late == 0 || late == 1);
    }

    // Never more than a ring's growth at once.
    CHECK(device.most_at_once() <= 8);
}

// Checks an output that is gone with nothing in its place: the line goes on by itself, and so does
// the mixer. Sounds asked for meanwhile are over when it is back, and not begun together then.
void an_output_that_says_nothing() {
    const Game game;
    FakeDevice& device = game.device();
    const std::int64_t mixed = device.mixed();
    const std::uint32_t sound = game.play(kOnce);

    device.replace(480, kSecond, false);
    CHECK(device.mixed() - mixed > 47'000);
    CHECK(game.mixed_sounds() == 0);
    device.pass(2 * kSecond);
    CHECK(!game.registry().playing(sound));
    CHECK(game.nothing_hangs({sound}));
    CHECK(game.delay_of_a_sound() == kDelay);
}

// Checks a computer that sleeps for eight hours in the middle of the game: the mixer does not mix
// them, what played goes on, and then a sound is as late as ever.
void a_sleep() {
    const Game game;
    FakeDevice& device = game.device();
    const std::uint32_t playing = game.play(kLoop);

    device.pass(kSecond / 10);
    const std::int64_t mixed = device.mixed();

    device.sleep(8 * 3600 * kSecond);
    // Asked for in the first moment, by the line from before.
    const std::uint32_t at_once = game.play(kLoop);

    device.pass(kSecond / 5);
    CHECK(device.mixed() - mixed < 24'000 && device.most_at_once() <= 8);
    CHECK(game.mixed_sounds() == 2);
    CHECK(game.registry().playing(playing) && game.registry().playing(at_once));
    CHECK(game.nothing_hangs({playing, at_once}));
    CHECK(game.delay_of_a_sound() == kDelay);
}

// Checks a save state loaded while sounds play and commands are on their way: nothing of before is
// left, and a sound asked for right after it is as late as ever.
void a_save_state() {
    const Game game;
    std::vector<std::uint8_t> state(kSnapshotBytes);
    std::mt19937 random(6);

    CHECK(game.registry().save_snapshot(state));

    // At any time against the quanta.
    for (int n = 0; n < 10; ++n) {
        CHECK(game.play(kLoop) != 0);
        game.device().pass(kSecond / 20 + static_cast<std::int64_t>(random() % 10'000'000));
        game.registry().tick();
        CHECK(game.play(kLoop) != 0);
        CHECK(game.registry().load_snapshot(state, test::make_playable_bank));
        const std::uint32_t sound = game.play(kOnce);

        game.device().pass(kSecond / 4);
        CHECK(!game.registry().playing(sound) && game.mixed_sounds() == 0);
        CHECK(game.nothing_hangs({sound}));
        CHECK(game.registry().load_snapshot(state, test::make_playable_bank));
        CHECK(game.delay_of_a_sound() == kDelay);
    }
}

// ---- The line ----

// Checks its arithmetic: to the frame after years, and at a time before its beginning.
void the_line() {
    constexpr std::int64_t kYears = std::int64_t{20} * 365 * 24 * 3600;
    Timeline line(&test::made_up_time);
    const std::int64_t now = g_time_ns;

    // No clock: the next quantum, and nothing to mix by itself.
    CHECK(line.frame_now(1234) == 1234 && line.quanta_due(1234) == 0);
    line.follow(1000, now);
    CHECK(line.frame_now(0) == 1000 + kDelay);
    CHECK(line.quanta_due(1000 + kRingFrames) == 0);
    CHECK(line.quanta_due(1000 + kRingFrames - 1) == 1);
    CHECK(line.quanta_due(1000 + kRingFrames - 240) == 1);
    CHECK(line.quanta_due(1000 + kRingFrames - 241) == 2);
    CHECK(line.quanta_due(1000 + kRingFrames + 5000) == 0);
    g_time_ns = now + kYears * kSecond;
    CHECK(line.frame_now(0) == 1000 + kDelay + kYears * 48'000);
    g_time_ns = now - kSecond;
    CHECK(line.frame_now(0) == 1000 + kDelay - 48'000);
    g_time_ns = now;

    // Every frame is found again at its own time.
    for (std::int64_t frame = -50; frame < 50; ++frame) {
        line.follow(frame, now);
        CHECK(line.frame_now(0) == frame + kDelay);
    }

    line.stop();
    CHECK(line.frame_now(77) == 77);
}

// The commands each sender of threads_at_once sends.
constexpr std::uint32_t kEach = 2000;

// The mixer thread of threads_at_once: mixes what is due until every command has come. Returns the
// commands of each lane.
std::array<std::uint32_t, kLanes> mix_all(CommandLanes& lanes) {
    std::array<std::uint32_t, kLanes> taken{};

    // A lost one would hang it, and CTest's limit ends the test.
    while (taken[0] + taken[1] + taken[2] < kEach * kLanes) {
        const std::int64_t due = lanes.timeline().quanta_due(lanes.mixed_to());
        Command command;

        // Each quantum that is due.
        for (std::int64_t n = 0; n < due; ++n) {
            lanes.begin(lanes.mixed_to() + kQuantumFrames);

            // Counted by the lane it names.
            while (lanes.next(command)) {
                ++taken[std::get<StopSound>(command.action).handle];
            }
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }

    return taken;
}

// A sender of threads_at_once: sends on the lane `id`, which nobody else does, and ticks it.
void send_all(CommandLanes& lanes, std::uint32_t id) {
    CommandLane& lane = lanes.lane(static_cast<LaneId>(id));

    // Ten a tick.
    for (std::uint32_t n = 0; n < kEach; ++n) {
        lane.send(StopSound{id});

        // The tick's end.
        if (n % 10 == 9) {
            lane.tick();
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }
}

// Checks three senders, the output and the mixer on threads of their own, in real time: every
// command acts.
void threads_at_once() {
    const auto lanes = std::make_unique<CommandLanes>();
    std::array<std::uint32_t, kLanes> taken{};

    {
        const JoiningThread mixer([&] { taken = mix_all(*lanes); });
        const JoiningThread game([&] { send_all(*lanes, 0); });
        const JoiningThread menu([&] { send_all(*lanes, 1); });
        const JoiningThread voice([&] { send_all(*lanes, 2); });

        // The output: a request of 480 frames every 10 ms, for about as long as the senders take.
        for (std::int64_t n = 0; n < 40; ++n) {
            const auto now = std::chrono::steady_clock::now().time_since_epoch();

            lanes->timeline()
                .follow(n * 480, std::chrono::duration_cast<std::chrono::nanoseconds>(now).count());
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
    }

    CHECK((taken == std::array{kEach, kEach, kEach}));
}

}  // namespace

// NOLINTNEXTLINE(bugprone-exception-escape): a test; an exception ends it, and ctest counts a
// failure
int main() {
    the_line();
    the_delay_is_the_same_each_time();
    a_mixer_that_wakes_late();
    one_tick_acts_at_once();
    the_next_tick_has_its_own_frame();
    late_ticks();
    a_hold();
    faster_than_real_time();
    another_device();
    an_output_that_says_nothing();
    a_sleep();
    a_save_state();
    threads_at_once();

    return test::result();
}
