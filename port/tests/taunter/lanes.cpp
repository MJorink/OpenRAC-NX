// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The command lanes to the mixer thread (taunter/control/lanes.h): the order commands act in, within
// a lane and across them, a full lane, the queue's wrap-around, and three senders against a mixer
// thread that never touches the heap.

#include "taunter/control/lanes.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <limits>
#include <memory>
#include <thread>
#include <variant>
#include <vector>

#include "common/joining_thread.h"
#include "tests/check.h"
#include "tests/taunter/realtime_guard.h"

using namespace openrac::taunter;

namespace {

// After every frame a test uses: a quantum that ends here takes all there is. The lanes count from
// here on, so it is a lane's last quantum or one of many such.
constexpr std::int64_t kNever = std::numeric_limits<std::int64_t>::max() / 2;

// A command that is told apart by its number alone: a stop of the sound of that number.
Command numbered(std::int64_t frame, std::uint32_t number) {
    return {.frame = frame, .action = StopSound{number}};
}

// Returns the number of a command that numbered() made.
std::uint32_t number_of(const Command& command) {
    const auto* stop = std::get_if<StopSound>(&command.action);

    return stop != nullptr ? stop->handle : 0;
}

// Returns the numbers of the commands of a quantum that ends before `end`, in the order they act.
std::vector<std::uint32_t> quantum(CommandLanes& lanes, std::int64_t end) {
    std::vector<std::uint32_t> numbers;
    Command command;

    lanes.begin(end);

    // Ends when the quantum has no command left.
    while (lanes.next(command)) {
        numbers.push_back(number_of(command));
    }

    return numbers;
}

using Numbers = std::vector<std::uint32_t>;

// Checks that a lane keeps its sending order, a frame that goes back included.
void order_in_a_lane() {
    const auto lanes = std::make_unique<CommandLanes>();
    CommandLane& game = lanes->lane(LaneId::Game);

    CHECK(quantum(*lanes, 1).empty());
    game.send(numbered(10, 1));
    game.send(numbered(10, 2));
    game.send(numbered(5, 3));  // Before the last one's: it counts as frame 10.
    game.send(numbered(11, 4));
    CHECK(quantum(*lanes, 10).empty());
    CHECK((quantum(*lanes, 11) == Numbers{1, 2, 3}));
    CHECK((quantum(*lanes, 12) == Numbers{4}));
}

// Checks the order across lanes: by frame, and by lane where frames are equal, however they came.
void order_across_lanes() {
    const auto lanes = std::make_unique<CommandLanes>();

    lanes->lane(LaneId::Voice).send(numbered(1, 31));
    lanes->lane(LaneId::Voice).send(numbered(7, 32));
    lanes->lane(LaneId::Menu).send(numbered(3, 21));
    lanes->lane(LaneId::Menu).send(numbered(7, 22));
    lanes->lane(LaneId::Game).send(numbered(3, 11));
    lanes->lane(LaneId::Game).send(numbered(3, 12));
    lanes->lane(LaneId::Game).send(numbered(7, 13));
    CHECK((quantum(*lanes, 7) == Numbers{31, 11, 12, 21}));
    CHECK((quantum(*lanes, 8) == Numbers{13, 22, 32}));
}

// Checks that a command sent while a quantum acts waits for the next, though its frame is earlier.
void sent_during_a_quantum() {
    const auto lanes = std::make_unique<CommandLanes>();
    Command command;

    lanes->lane(LaneId::Menu).send(numbered(5, 1));
    lanes->begin(10);
    lanes->lane(LaneId::Game).send(numbered(2, 2));
    CHECK(lanes->next(command) && number_of(command) == 1);
    CHECK(!lanes->next(command));
    // Late now, and not lost.
    CHECK((quantum(*lanes, 20) == Numbers{2}));
}

// Checks that a full lane keeps every command, in order, and counts those that waited.
void a_full_lane() {
    constexpr std::uint32_t kExtra = 1000;
    const auto lanes = std::make_unique<CommandLanes>();
    CommandLane& game = lanes->lane(LaneId::Game);

    // More than the lane holds, with no mixer to take any.
    for (std::uint32_t i = 0; i < kLaneSlots + kExtra; ++i) {
        game.send(numbered(i, i));
    }

    CHECK(!game.flush());
    CHECK(game.take_delayed() == kExtra);
    CHECK(game.take_delayed() == 0);
    // Another lane is not held up by it.
    lanes->lane(LaneId::Menu).send(numbered(0, 0));
    CHECK(lanes->lane(LaneId::Menu).flush());

    Numbers all = quantum(*lanes, kNever);

    CHECK(all.size() == kLaneSlots + 1);
    // There is room now: what waited goes first, the new one behind it.
    game.send(numbered(0, kLaneSlots + kExtra));
    CHECK(game.flush());
    CHECK(game.take_delayed() == 0);

    const Numbers rest = quantum(*lanes, kNever);

    CHECK(rest.size() == kExtra + 1);
    all.erase(all.begin() + 1);  // The menu's, which acts after the game's of the same frame.
    all.insert(all.end(), rest.begin(), rest.end());
    bool in_order = true;

    // Every command, once, in the order it was sent.
    for (std::uint32_t i = 0; i < all.size(); ++i) {
        in_order = in_order && all[i] == i;
    }

    CHECK(in_order);
}

// Checks that the slots are used again, at every place in the ring.
void wrap_around() {
    const auto lanes = std::make_unique<CommandLanes>();
    std::uint32_t sent = 0;
    std::uint32_t taken = 0;
    bool in_order = true;

    // 3,000 at a time in 4,096 slots: each round starts at another place.
    for (int round = 0; round < 50; ++round) {
        // One round's commands.
        for (int i = 0; i < 3000; ++i) {
            lanes->lane(LaneId::Game).send(numbered(round, sent++));
        }

        // They come back in order.
        for (const std::uint32_t number : quantum(*lanes, kNever)) {
            in_order = in_order && number == taken++;
        }
    }

    CHECK(in_order && taken == sent);
    CHECK(lanes->lane(LaneId::Game).take_delayed() == 0);
}

// Checks that a command with a frame far off, as from a clock set wrong, holds nothing back for long:
// not itself, not what follows it in its lane, and nothing in another.
void a_wrong_frame_holds_nothing_back() {
    constexpr std::int64_t kQuantum = 240;
    const auto lanes = std::make_unique<CommandLanes>();
    CommandLane& game = lanes->lane(LaneId::Game);
    std::int64_t mixed = 100 * kQuantum;

    CHECK(quantum(*lanes, mixed).empty());
    CHECK(lanes->mixed_to() == mixed);
    game.send(numbered(kNever, 1));
    game.send(numbered(mixed, 2));
    lanes->lane(LaneId::Menu).send(numbered(mixed, 3));
    mixed += kQuantum;
    CHECK((quantum(*lanes, mixed) == Numbers{3}));
    std::int64_t waited = kQuantum;
    Numbers late;

    // Ends when they come, or after a second.
    while (late.empty() && waited < 48'000) {
        mixed += kQuantum;
        waited += kQuantum;
        late = quantum(*lanes, mixed);
    }

    CHECK((late == Numbers{1, 2}));
    CHECK(waited <= kMostAhead + kQuantum);
    // From then on the lane goes by right frames again.
    game.send(numbered(mixed, 4));
    CHECK((quantum(*lanes, mixed + kQuantum) == Numbers{4}));
}

// Checks that the count of what is mixed never goes back, so that no lane's order can break.
void the_count_never_goes_back() {
    const auto lanes = std::make_unique<CommandLanes>();
    CommandLane& game = lanes->lane(LaneId::Game);

    lanes->begin(48'000);
    game.send(numbered(48'100, 1));
    // As if it had started again from 0.
    CHECK(quantum(*lanes, 240).empty());
    CHECK(lanes->mixed_to() == 48'000);
    game.send(numbered(0, 2));
    CHECK((quantum(*lanes, 48'240) == Numbers{1, 2}));
}

// What the mixer thread found wrong in the run of threads_at_once.
struct Faults {
    int late_or_early = 0;  // Commands of a frame past the quantum, or out of order in it.
    int in_lane = 0;        // Commands out of their lane's sending order.
};

// The commands each sender sends in threads_at_once.
constexpr std::uint32_t kEach = 60'000;

// Sends kEach commands on `id`'s lane, each for a quantum after what `clock` says, and waits until
// the lane has them all.
void send_all(CommandLanes& lanes, LaneId id, const std::atomic<std::int64_t>& clock) {
    CommandLane& lane = lanes.lane(id);
    // The lane is in the top byte, the sending order below it.
    const std::uint32_t tag = static_cast<std::uint32_t>(id) << 24;

    // As fast as it goes, so that the lane fills up now and then.
    for (std::uint32_t i = 0; i < kEach; ++i) {
        lane.send(numbered(clock.load() + 240, tag | i));
    }

    // Ends when the mixer has made room for the last one.
    while (!lane.flush()) {
        std::this_thread::yield();
    }
}

// The mixer thread of threads_at_once: quantum after quantum until it has every command.
Faults mix_all(CommandLanes& lanes, std::atomic<std::int64_t>& clock) {
    const openrac::test::RealtimeGuard guard;
    Faults faults;
    std::array<std::uint32_t, kLanes> expected{};
    std::uint32_t taken = 0;

    // Ends when all three senders' commands have come; a lost one would hang it, and CTest's limit
    // ends the test.
    while (taken < kEach * kLanes) {
        const std::int64_t end = clock.fetch_add(240) + 240;
        std::int64_t last_frame = 0;
        std::uint32_t last_lane = 0;
        Command command;

        lanes.begin(end);

        // Ends with the quantum's commands.
        while (lanes.next(command)) {
            const std::uint32_t number = number_of(command);
            const std::uint32_t lane = number >> 24;

            // By frame, then by lane.
            if (command.frame >= end || command.frame < last_frame
                || (command.frame == last_frame && lane < last_lane)) {
                ++faults.late_or_early;
            }

            // The next of its lane.
            if ((number & 0xFFFFFFu) != expected[lane]++) {
                ++faults.in_lane;
            }

            last_frame = command.frame;
            last_lane = lane;
            ++taken;
        }
    }

    return faults;
}

// Checks three senders and the mixer at the same time: nothing lost, nothing out of order, and no
// use of the heap by the mixer.
void threads_at_once() {
    const auto lanes = std::make_unique<CommandLanes>();
    std::atomic<std::int64_t> clock{0};  // The output frames mixed.
    Faults faults;

    {
        const openrac::JoiningThread mixer([&] { faults = mix_all(*lanes, clock); });
        const openrac::JoiningThread game([&] { send_all(*lanes, LaneId::Game, clock); });
        const openrac::JoiningThread menu([&] { send_all(*lanes, LaneId::Menu, clock); });
        const openrac::JoiningThread voice([&] { send_all(*lanes, LaneId::Voice, clock); });
    }

    CHECK(faults.late_or_early == 0);
    CHECK(faults.in_lane == 0);
    CHECK(quantum(*lanes, kNever).empty());
}

}  // namespace

int main() {
    order_in_a_lane();
    order_across_lanes();
    sent_during_a_quantum();
    a_full_lane();
    wrap_around();
    a_wrong_frame_holds_nothing_back();
    the_count_never_goes_back();
    threads_at_once();

    return openrac::test::result();
}
