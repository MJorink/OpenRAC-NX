// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The mixer thread's events and the objects lent to it (taunter/control/events.h, lent_objects.h):
// their order, a queue the game does not read, and that an object is freed on the game thread, and
// only once the mixer can no longer reach it.

#include "taunter/control/events.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <thread>
#include <variant>

#include "common/joining_thread.h"
#include "taunter/control/lanes.h"
#include "taunter/control/lent_objects.h"
#include "tests/check.h"
#include "tests/taunter/realtime_guard.h"

using namespace openrac::taunter;

namespace {

// The objects the test of two threads lends, one after another.
constexpr std::uint32_t kProbes = 30'000;

// Whether each probe is there. Atomic; set by the thread that makes and frees it, read by all.
std::array<std::atomic<bool>, kProbes> g_alive{};
// The probes freed by another thread than the one that made them. Atomic; any thread adds.
std::atomic<int> g_freed_elsewhere{0};

// A lent object that tells whether it is there, and which thread frees it.
class Probe final : public LentObject {
public:
    explicit Probe(std::uint32_t number) : m_number(number) { g_alive[number] = true; }

    ~Probe() override {
        g_alive[m_number] = false;

        // The mixer thread must never be the one that frees.
        if (std::this_thread::get_id() != m_maker) {
            ++g_freed_elsewhere;
        }
    }

    // Returns its number, from its own memory: a sanitizer sees a use after the free.
    [[nodiscard]] std::uint32_t number() const { return m_number; }

private:
    std::uint32_t m_number;                                // Its place in g_alive.
    std::thread::id m_maker = std::this_thread::get_id();  // The thread that made it.
};

// Checks that events come in order, also past the end of the ring, and with all they carry.
void events_in_order() {
    const auto events = std::make_unique<EventQueue>();
    Event event;
    std::uint32_t sent = 0;
    std::uint32_t seen = 0;
    bool in_order = true;

    CHECK(!events->read(event));

    // 3,000 at a time in 4,096 slots: each round starts at another place.
    for (int round = 0; round < 20; ++round) {
        // One round's events.
        for (int i = 0; i < 3000; ++i, ++sent) {
            events->send({.kind = EventKind::Ended, .handle = sent, .frame = sent * 2LL});
        }

        // They come back in order.
        while (events->read(event)) {
            in_order = in_order && event.kind == EventKind::Ended && event.handle == seen
                       && event.frame == seen * 2LL;
            ++seen;
        }
    }

    CHECK(in_order && seen == sent);
    CHECK(events->lost() == 0);
}

// Checks that news for the log never takes the slots of the events that must arrive.
void news_gives_way() {
    constexpr std::size_t kNews = kEventSlots - kEventsKept;
    const auto events = std::make_unique<EventQueue>();
    Event event;

    // A game that does not read, and a mixer that falls behind again and again.
    for (std::size_t i = 0; i < kEventSlots * 2; ++i) {
        events->send({.kind = EventKind::Underrun, .amount = 240});
    }

    CHECK(events->lost() == kEventSlots * 2 - kNews);

    // As many as must arrive at once at most.
    for (std::uint32_t i = 0; i < kEventsKept; ++i) {
        events->send({.kind = EventKind::Ended, .handle = i});
    }

    CHECK(events->lost() == kEventSlots * 2 - kNews);
    std::size_t news = 0;
    std::uint32_t ended = 0;

    // Everything that got in is there, in order.
    while (events->read(event)) {
        // The news came first.
        if (event.kind == EventKind::Underrun) {
            ++news;
        } else {
            CHECK(event.handle == ended);
            ++ended;
        }
    }

    CHECK(news == kNews && ended == kEventsKept);
}

// Checks one object's way: lent, put in place, retired by the next, freed when that is read.
void an_objects_way() {
    const auto events = std::make_unique<EventQueue>();
    LentObjects lent;
    ObjectSlot slot;
    Event event;
    LentObject* const first = lent.lend(std::make_unique<Probe>(0));
    LentObject* const second = lent.lend(std::make_unique<Probe>(1));

    slot.put(first, 10, *events);
    slot.put(first, 11, *events);  // The same again: it stays.
    CHECK(slot.object() == first && !events->read(event));
    slot.put(second, 20, *events);
    // Out of the mixer's reach, and still there until the game thread hears of it.
    CHECK(slot.object() == second && g_alive[0] && lent.size() == 2);
    CHECK(events->read(event) && event.kind == EventKind::Retired);
    CHECK(event.object == first && event.frame == 20);
    lent.take_back(event.object);
    CHECK(!g_alive[0] && g_alive[1] && lent.size() == 1);
    // Nothing in its place retires it too.
    slot.put(nullptr, 30, *events);
    CHECK(slot.object() == nullptr && g_alive[1]);
    CHECK(events->read(event) && event.object == second);
    lent.take_back(event.object);
    CHECK(!g_alive[1] && lent.size() == 0);
}

// Checks that the engine's end frees every object wherever it is, and that lending has its limit.
void freed_at_the_end() {
    const auto events = std::make_unique<EventQueue>();
    const auto lanes = std::make_unique<CommandLanes>();
    ObjectSlot slot;

    {
        LentObjects lent;

        // One in an event nobody reads, one in the slot, one in the lane.
        slot.put(lent.lend(std::make_unique<Probe>(0)), 0, *events);
        slot.put(lent.lend(std::make_unique<Probe>(1)), 0, *events);
        lanes->lane(LaneId::Game)
            .send({.action = PutBank{.bank = lent.lend(std::make_unique<Probe>(2))}});

        // Up to the limit.
        for (std::uint32_t i = 3; i < kMostLent; ++i) {
            CHECK(lent.lend(std::make_unique<Probe>(i)) != nullptr);
        }

        // One more is not lent, and does not stay behind.
        CHECK(lent.lend(std::make_unique<Probe>(kMostLent)) == nullptr);
        CHECK(!g_alive[kMostLent] && lent.size() == kMostLent);
        CHECK(g_alive[0] && g_alive[1] && g_alive[2]);
    }

    // Every one of them is gone.
    for (std::uint32_t i = 0; i < kMostLent; ++i) {
        CHECK(!g_alive[i]);
    }
}

// The mixer thread of threads_at_once: uses the object in its slot all the time, while commands
// change it. Returns how often it met one that was freed, or the wrong one.
int use_objects(CommandLanes& lanes, EventQueue& events) {
    const openrac::test::RealtimeGuard guard;
    ObjectSlot slot;
    int faults = 0;
    bool emptied = false;
    std::uint32_t next = 0;

    // Ends with the command that leaves the slot empty, the game's last.
    for (std::int64_t frame = 240; !emptied; frame += 240) {
        Command command;

        lanes.begin(frame);

        // Ends with the quantum's commands.
        while (lanes.next(command)) {
            LentObject* const object = std::get_if<PutBank>(&command.action)->bank;

            slot.put(object, command.frame, events);
            emptied = object == nullptr;
            const auto* probe = static_cast<const Probe*>(slot.object());

            // In reach, so it must be there: alive, and the one sent next.
            if (probe != nullptr && (!g_alive[probe->number()] || probe->number() != next++)) {
                ++faults;
            }
        }

        // Used once more as the quantum is mixed, while the game thread frees others.
        if (const auto* probe = static_cast<const Probe*>(slot.object());
            probe != nullptr && !g_alive[probe->number()]) {
            ++faults;
        }
    }

    return faults;
}

// Checks lending with both threads at work: the mixer never meets a freed object, every one is freed
// on the game thread, and the mixer uses the heap for none of it.
void threads_at_once() {
    const auto lanes = std::make_unique<CommandLanes>();
    const auto events = std::make_unique<EventQueue>();
    LentObjects lent;
    CommandLane& lane = lanes->lane(LaneId::Game);
    int faults = 0;
    int wrong_events = 0;
    std::uint32_t retired = 0;

    // Frees what the mixer is done with, in the order it was lent.
    const auto read_events = [&] {
        Event event;

        // Ends with the last event there is.
        while (events->read(event)) {
            const auto* probe = static_cast<const Probe*>(event.object);

            // The mixer sends nothing else here, and retires them one after another.
            if (event.kind != EventKind::Retired || probe->number() != retired++) {
                ++wrong_events;
            }

            lent.take_back(event.object);
        }
    };

    {
        const openrac::JoiningThread mixer([&] { faults = use_objects(*lanes, *events); });

        // One after another, as fast as the mixer gives them back.
        for (std::uint32_t i = 0; i < kProbes; ++i) {
            // Ends when there is one fewer out than the most.
            while (lent.size() == kMostLent) {
                read_events();
                std::this_thread::yield();
            }

            lane.send({.action = PutBank{.bank = lent.lend(std::make_unique<Probe>(i))}});
        }

        lane.send({.action = PutBank{.bank = nullptr}});
        lane.flush();
    }

    read_events();
    CHECK(faults == 0);
    CHECK(wrong_events == 0);
    CHECK(retired == kProbes && lent.size() == 0);
    CHECK(events->lost() == 0);
    CHECK(g_freed_elsewhere == 0);
}

}  // namespace

int main() {
    events_in_order();
    news_gives_way();
    an_objects_way();
    freed_at_the_end();
    threads_at_once();

    return openrac::test::result();
}
