// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The native 989snd client's pump order, without a game, disc, bank or audio device: engine answers
// are taken when sent, callbacks wait for the next pump, and a program reset drops old callbacks.
// The values are made up; each check follows from the order the pump is documented to keep
// (openrac/game_lib.h).

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "openrac/game_host.h"
#include "openrac/game_lib.h"
#include "tests/check.h"
#include "tests/snd_client_ducking.h"

// Returns 0 when the rac2 movie-audio wrappers keep their integer results (snd_client_rac2.c).
extern "C" int snd_test_rac2_movie_results(void);

// The host globals the game library links against, empty: this fixture has no disc and no mods.
// NOLINTBEGIN(cppcoreguidelines-avoid-non-const-global-variables): game_host.h declares them
// writable for the host.
const char* openrac_game_disc_files = nullptr;
const char* openrac_game_mods_dir = nullptr;
unsigned openrac_game_mods_generation = 0;

// NOLINTEND(cppcoreguidelines-avoid-non-const-global-variables)

// This fixture never uploads a bank; no emulated memory is needed for the unused bank-load entry.
const std::uint8_t* openrac_iop_bytes(std::uint32_t, std::size_t* available) {
    *available = 0;
    return nullptr;
}

namespace {

// The guest address the callback is registered at, and a 64-bit argument that shows any truncation.
constexpr gaddr kCallback = 0x00100000u;
constexpr long long kArgument = 0x123456789abcdefLL;

// One thing the client did, in the order it happened.
struct Event {
    // True for a callback, false for an engine answer.
    bool callback;
    // The answer's value.
    int answer;
    // The callback's argument; 0 for an answer.
    long long argument;

    bool operator==(const Event&) const = default;
};

// What the engine and the callback were asked, in order.
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables): the C callbacks record here.
std::vector<Event> g_events;

// Plays the engine: records and returns the first argument, or 7 when there are none.
int answer(const std::int32_t* args) {
    const int value = args != nullptr ? args[0] : 7;

    g_events.push_back({false, value, 0});
    return value;
}

// Plays the game's callback: records the answer and argument it was given.
void callback(int value, long long argument) {
    g_events.push_back({true, value, argument});
}

// Starts a test with no requests pending and nothing recorded.
void begin() {
    openrac_snd_client_reset();
    g_events.clear();
}

// Checks that the engine answers when asked, and the callback waits for the next pump.
void test_callbacks_wait_one_pump() {
    begin();
    std::int32_t args[] = {17};

    openrac_snd_request(answer, args, 1, kCallback, kArgument);
    args[0] = 99;
    CHECK((g_events == std::vector<Event>{{false, 17, 0}}));
    CHECK(openrac_lib_snd_Pump() == 0);
    CHECK((g_events == std::vector<Event>{{false, 17, 0}, {true, 17, kArgument}}));
    CHECK(openrac_lib_snd_Pump() == 0);
    CHECK(g_events.size() == 2);
}

// Checks that a second request pumps the callback of the first one before its own answer.
void test_taking_a_request_pumps_the_previous_one() {
    begin();
    const std::int32_t first[] = {11};
    const std::int32_t second[] = {22};

    openrac_snd_request(answer, first, 1, kCallback, 1);
    openrac_snd_request(answer, second, 1, kCallback, 2);
    CHECK((g_events == std::vector<Event>{{false, 11, 0}, {true, 11, 1}, {false, 22, 0}}));
    openrac_lib_snd_Pump();
    CHECK((g_events.back() == Event{true, 22, 2}));
    CHECK(g_events.size() == 4);
}

// Checks that a synchronous request runs the pending callbacks before it answers.
void test_synchronous_requests_wait_for_callbacks() {
    begin();
    const std::int32_t args[] = {31};

    openrac_snd_request(answer, args, 1, kCallback, kArgument);
    CHECK(openrac_snd_request_sync(answer, nullptr) == 7);
    CHECK((g_events == std::vector<Event>{{false, 31, 0}, {true, 31, kArgument}, {false, 7, 0}}));
    CHECK(openrac_snd_request_sync(nullptr, nullptr) == 0);
    CHECK(g_events.size() == 3);
}

// Checks that an empty request still answers, and that a reset drops a pending callback.
void test_empty_requests_and_reset() {
    begin();
    openrac_snd_request(answer, nullptr, 0, 0, 0);
    CHECK((g_events == std::vector<Event>{{false, 7, 0}}));
    CHECK(openrac_lib_snd_Pump() == 0);
    openrac_snd_request(nullptr, nullptr, 0, kCallback, kArgument);
    CHECK(g_events.size() == 1);
    openrac_lib_snd_Pump();
    CHECK((g_events.back() == Event{true, 0, kArgument}));
    const std::int32_t args[] = {41};

    openrac_snd_request(answer, args, 1, kCallback, kArgument);
    openrac_snd_client_reset();
    const std::size_t before = g_events.size();

    CHECK(openrac_lib_snd_Pump() == 0);
    CHECK(g_events.size() == before);

    // Invalid argument counts take neither an engine call nor a callback.
    openrac_snd_request(answer, nullptr, -1, kCallback, 0);
    openrac_snd_request(answer, nullptr, OPENRAC_SND_REQUEST_ARGS + 1, kCallback, 0);
    CHECK(openrac_lib_snd_Pump() == 0);
    CHECK(g_events.size() == before);
}

// The six words of the last ducker a game set, and how many were set.
// NOLINTBEGIN(cppcoreguidelines-avoid-non-const-global-variables): the recording fake writes them.
std::array<std::int32_t, 6> g_ducker{};
int g_duckers = 0;

// NOLINTEND(cppcoreguidelines-avoid-non-const-global-variables)

// Both games send a ducker as their libraries' command 0x60 has it, copied from the caller's stack before the request
// goes out; no block takes the ducker away.
void test_duckers(void (*set)(int, std::uint32_t)) {
    std::array<std::int32_t, 6> settings{6, 0x3B, 0x6666, 0x8000, 0x4000, 77};

    openrac_guest_base = reinterpret_cast<std::uint8_t*>(settings.data()) - 0x100;
    g_duckers = 0;
    set(1, 0x100);
    settings.fill(0);
    openrac_lib_snd_Pump();
    openrac_lib_snd_Pump();
    CHECK(g_duckers == 1);
    CHECK((g_ducker == std::array<std::int32_t, 6>{1, 6, 0x3B, 0x6666, 0x8000, 0x4000}));
    set(1, 0);
    openrac_lib_snd_Pump();
    openrac_lib_snd_Pump();
    CHECK(g_duckers == 2 && g_ducker[0] == 1 && g_ducker[1] == -1);
    openrac_guest_base = nullptr;
}

// A savestate keeps the answers whose callbacks are still to run, and a load brings them back.
void test_a_savestate_keeps_the_requests() {
    const std::int32_t args[1] = {9};
    std::vector<std::uint8_t> state(openrac_snd_snapshot(nullptr, nullptr));

    openrac_snd_name_answer("answer", answer);
    openrac_snd_client_reset();
    openrac_snd_request(answer, args, 1, kCallback, kArgument);
    CHECK(openrac_snd_snapshot(state.data(), nullptr) == state.size());

    // The callback runs, and never again.
    g_events.clear();
    openrac_lib_snd_Pump();
    openrac_lib_snd_Pump();
    CHECK(g_events == std::vector<Event>({{true, 9, kArgument}}));

    // Loaded, it is still to run.
    openrac_snd_snapshot(nullptr, state.data());
    openrac_lib_snd_Pump();
    CHECK(g_events == std::vector<Event>({{true, 9, kArgument}, {true, 9, kArgument}}));
    openrac_snd_client_reset();
}

// A bad count, group index or flag must leave a pending callback alone.
void test_bad_request_snapshot_keeps_the_callback() {
    begin();
    const std::size_t size = openrac_snd_snapshot(nullptr, nullptr);
    std::vector<int> state(size / sizeof(int));
    const std::int32_t zero = 0;

    // Each request sends a different group. Before the last four words only its count is set.
    for (int group = 0; group < 2; ++group) {
        openrac_snd_request(nullptr, &zero, 1, 0, 0);
        CHECK(openrac_snd_snapshot(state.data(), nullptr) == size);
        const auto count = std::find(state.begin(), state.end() - 4, 1);

        CHECK(count != state.end() - 4);
        *count = 256;
        CHECK(openrac_snd_snapshot_valid(state.data()));
        *count = 257;
        CHECK(!openrac_snd_snapshot_valid(state.data()));
        *count = -1;
        CHECK(openrac_snd_snapshot(nullptr, state.data()) == 0);
    }

    std::fill(state.begin(), state.end(), 0);
    openrac_snd_request(nullptr, nullptr, 0, kCallback, kArgument);

    // The last four words are filling, answers_out, the disc callback and its pending flag.
    for (unsigned offset : {4u, 3u, 1u}) {
        int& field = state[state.size() - offset];

        field = 2;
        CHECK(!openrac_snd_snapshot_valid(state.data()));
        field = -1;
        CHECK(openrac_snd_snapshot(nullptr, state.data()) == 0);
        field = 0;
    }

    CHECK(openrac_lib_snd_Pump() == 0);
    CHECK(g_events == std::vector<Event>({{true, 0, kArgument}}));
}

}  // namespace

// Keeps what a game asked for.
void snd_test_record_ducker(
    uint32_t index, int32_t source, uint32_t targets, int32_t level, int32_t down, int32_t up
) {
    const auto word = [](std::uint32_t value) {
        return static_cast<std::int32_t>(value);
    };

    g_ducker = {word(index), source, word(targets), level, down, up};
    ++g_duckers;
}

// Registers the callback at its guest address, runs the tests, then unregisters it.
int main() {
    const openrac_fn_entry entry{
        kCallback, reinterpret_cast<openrac_host_fn>(callback), "snd_test_callback"
    };
    openrac_guest_register(OPENRAC_OVERLAY_EXE, &entry, 1);
    test_callbacks_wait_one_pump();
    test_taking_a_request_pumps_the_previous_one();
    test_synchronous_requests_wait_for_callbacks();
    test_empty_requests_and_reset();
    test_a_savestate_keeps_the_requests();
    test_bad_request_snapshot_keeps_the_callback();
    CHECK(snd_test_rac2_movie_results() == 0);
    test_duckers(snd_test_rac2_ducker);
    test_duckers(snd_test_rac3_ducker);
    openrac_snd_client_reset();
    openrac_guest_unregister_all();

    return openrac::test::result();
}
