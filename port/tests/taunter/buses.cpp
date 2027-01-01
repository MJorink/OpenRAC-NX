// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The mixer's two pools and its buses (taunter/mix/): the port's sounds and the game's never take each
// other's voices, each bus has its own share, a volume group goes on its bus, and the sum is that of all
// buses. None of it uses the heap.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <set>
#include <vector>

#include "taunter/control/registry.h"
#include "taunter/mix/mixer.h"
#include "tests/check.h"
#include "tests/taunter/made_up_sounds.h"
#include "tests/taunter/realtime_guard.h"
#include "tests/taunter/stand_in_mixer.h"

using namespace openrac;
using namespace openrac::taunter;
using test::StandInMixer;
using test::sounds::BankSound;

namespace {

// Every bus.
constexpr std::array kEveryBus{
    Bus::Effects, Bus::Music, Bus::Speech, Bus::Movie, Bus::Menu, Bus::Mods, Bus::Chat
};

// The core with a bank of a looping sound for each volume group.
struct Core {
    // The groups go where `buses` says.
    explicit Core(const std::array<Bus, kVolumeGroups>& buses) : mixer(lanes, events, buses) {
        std::vector<BankSound> sounds;

        // One sound a group.
        for (std::uint8_t group = 0; group < kVolumeGroups; ++group) {
            sounds.push_back({.group = group, .reverb = group == 0});
        }

        bank = registry.add_bank(test::make_playable_bank(test::sounds::make_bank(sounds)));
    }

    // Plays the sound of `group`.
    std::uint32_t play(std::int32_t group) { return registry.play(bank, group, {0x400, -1, 0, 0}); }

    // Returns the next frames of the mix; the mixer may not use the heap for them.
    std::vector<float> render(std::size_t frames) {
        std::vector<float> out(frames * 2);
        const test::RealtimeGuard guard;

        mixer.render(out);

        return out;
    }

    CommandLanes lanes;                // From the registry to the mixer.
    EventQueue events;                 // And back.
    StandInMixer mixer;                // The mixer thread's side.
    Registry registry{lanes, events};  // The game thread's.
    std::uint32_t bank = 0;            // The bank's handle.
};

// Returns whether `a` is `b` but for what the filter leaves of a level tone.
bool near(float a, float b) {
    return std::abs(a - b) < 1e-3f;
}

// A second of a level tone, looped.
Sample level_sample() {
    return Sample(std::vector<std::int16_t>(48'000, 3277), 1, 0);
}

// Returns the voices `bus` gives until it has none left.
std::vector<PortVoice> fill(Mixer& mixer, Bus bus, const Sample& sample) {
    std::vector<PortVoice> voices;

    // Ends when it is told there is none.
    while (const std::optional<PortVoice> voice = mixer.start_port(bus, sample, {})) {
        voices.push_back(*voice);
    }

    return voices;
}

// Checks that every sound the port can play leaves the game its 48 voices, and the other way round.
void neither_takes_the_others_voices() {
    const Sample sample = level_sample();
    const auto core = std::make_unique<Core>(kUsualBuses);
    Mixer& mixer = core->mixer.mixer();
    std::vector<PortVoice> port;

    // Every voice of the port's.
    for (const Bus bus : kEveryBus) {
        const std::vector<PortVoice> voices = fill(mixer, bus, sample);

        port.insert(port.end(), voices.begin(), voices.end());
    }

    CHECK(port.size() == kPortVoices);

    // Every voice of the game's, and more sounds than there are voices.
    for (std::size_t n = 0; n < kGameVoices + 10; ++n) {
        CHECK(core->play(static_cast<std::int32_t>(n % kVolumeGroups)) != 0);
    }

    core->render(400);
    std::size_t game = 0;

    // All of them play, and so do the port's.
    for (std::size_t n = 0; n < kGameVoices; ++n) {
        game += mixer.active(n) ? 1 : 0;
    }

    const auto plays = [&](const PortVoice& voice) {
        return mixer.port_active(voice);
    };

    CHECK(game == kGameVoices && std::ranges::all_of(port, plays));
    // The game cuts its sounds, a save state is loaded: the port's play on.
    core->registry.stop_all();
    core->render(400);
    CHECK(!mixer.active(0) && std::ranges::all_of(port, plays));
}

// Checks each bus's share: as many as it has, none of another's, and one again once one has ended.
void each_bus_has_its_share() {
    const Sample sample = level_sample();
    const Sample short_one(std::vector<std::int16_t>(100, 1000));
    const auto mixer = std::make_unique<Mixer>(kUsualBuses, Resampler(Filter::Clean));
    std::set<std::size_t> all;
    std::vector<PortVoice> menu;

    // Each bus fills its own.
    for (std::size_t bus = 0; bus < kBuses; ++bus) {
        const std::vector<PortVoice> voices = fill(*mixer, kEveryBus[bus], sample);

        CHECK(voices.size() == kPortShares[bus]);

        for (const PortVoice& voice : voices) {
            all.insert(voice.place);
        }

        // The menu's, for below.
        if (kEveryBus[bus] == Bus::Menu) {
            menu = voices;
        }
    }

    // No voice was given twice.
    CHECK(all.size() == kPortVoices && *all.rbegin() == kPortVoices - 1);
    // The mods' interface promises 16.
    CHECK(kPortShares[static_cast<std::size_t>(Bus::Mods)] == 16);

    // The menu's third voice is cut: its place is the menu's next, and still no other bus's.
    mixer->cut_port(menu[2]);
    CHECK(!mixer->port_active(menu[2]));
    CHECK(!mixer->start_port(Bus::Chat, short_one, {}));
    const std::optional<PortVoice> next = mixer->start_port(Bus::Menu, short_one, {});

    CHECK(next && next->place == menu[2].place && !mixer->start_port(Bus::Menu, short_one, {}));
    // It ends by itself.
    mixer->mix(200);
    CHECK(!mixer->port_active(*next) && mixer->port_active(menu[1]));
    const std::optional<PortVoice> after = mixer->start_port(Bus::Menu, short_one, {});

    CHECK(after && after->place == menu[2].place);
}

// Checks an owner that is late: its sound is over, and another's plays in its place. What it does then
// changes nothing of the other's.
void a_late_owner_changes_nothing() {
    const Sample short_one(std::vector<std::int16_t>(100, 16'384));
    const Sample other(std::vector<std::int16_t>(1000, 16'384));
    const auto mixer = std::make_unique<Mixer>(kUsualBuses, Resampler(Filter::Clean));
    std::array<float, 200> out{};
    const PortVoice first = mixer->start_port(Bus::Movie, short_one, {}).value_or(PortVoice{});

    mixer->mix(100);
    const PortVoice second = mixer->start_port(Bus::Movie, other, {}).value_or(PortVoice{});

    CHECK(first.place == second.place && !mixer->port_active(first) && mixer->port_active(second));
    mixer->set_port(first, {.speed = 0.0f, .gain = {0.0f, 0.0f}});
    mixer->cut_port(first);
    CHECK(mixer->port_active(second));
    mixer->mix(100);
    mixer->sum(out);
    CHECK(near(out[60], 0.5f) && near(out[198], 0.5f));
    // Its own owner may still do both.
    mixer->set_port(second, {.speed = 1.0f, .gain = {0.5f, 0.5f}});
    mixer->mix(100);
    mixer->sum(out);
    // Once it is there.
    CHECK(near(out[180], 0.25f));
    mixer->cut_port(second);
    CHECK(!mixer->port_active(second));
    // Nor does one that never had a sound.
    CHECK(!mixer->port_active(PortVoice{}));
    mixer->cut_port(PortVoice{});
}

// Checks a sound of the port: its level from its first frame, its gain and speed as they are changed.
void a_sound_of_the_port() {
    const Sample sample(std::vector<std::int16_t>(400, 16'384));
    const auto mixer = std::make_unique<Mixer>(kUsualBuses, Resampler(Filter::Clean));
    std::array<float, 200> out{};
    const std::optional<PortVoice> voice =
        mixer->start_port(Bus::Menu, sample, {.speed = 1.0f, .gain = {1.0f, 0.5f}});

    CHECK(voice.has_value());
    mixer->mix(100);
    mixer->sum(out);
    CHECK(near(out[60], 0.5f) && near(out[61], 0.25f) && near(out[198], 0.5f));
    // Twice as fast: the 300 frames left take 150.
    mixer->set_port(*voice, {.speed = 2.0f, .gain = {0.25f, 0.25f}});
    mixer->mix(100);
    mixer->sum(out);
    CHECK(near(out[180], 0.125f) && near(out[181], 0.125f) && mixer->port_active(*voice));
    mixer->mix(50);
    CHECK(!mixer->port_active(*voice));
}

// Checks that each group's sound is on its own bus and no other, and that the others are not even
// looked at; and the send to the reverb.
void a_group_goes_on_its_bus() {
    // Each group's sound alone.
    for (std::int32_t group = 0; group < static_cast<std::int32_t>(kVolumeGroups); ++group) {
        const auto core = std::make_unique<Core>(kUsualBuses);

        CHECK(core->play(group) != 0);
        const std::vector<float> out = core->render(200);
        Mixer& mixer = core->mixer.mixer();

        CHECK(std::ranges::any_of(out, [](float sample) { return sample != 0.0f; }));

        // Music is group 1, and speech groups 2 and 6.
        const bool speech = group == 2 || group == 6;
        const Bus expected = group == 1 ? Bus::Music : (speech ? Bus::Speech : Bus::Effects);

        for (const Bus bus : kEveryBus) {
            CHECK(mixer.bus(bus).used() == (bus == expected));
        }

        // What is on the bus is what is heard.
        CHECK(std::ranges::equal(mixer.bus(expected).frames(), out));
        CHECK(mixer.reverb_send().used() == (group == 0));
    }
}

// Checks that sounds on several buses sound as on one, but for the last bit of a float: the order they
// are added in is another.
void the_buses_come_together() {
    const auto apart = std::make_unique<Core>(kUsualBuses);
    const auto together = std::make_unique<Core>(test::kOneBus);

    // One sound a group.
    for (std::int32_t group = 0; group < static_cast<std::int32_t>(kVolumeGroups); ++group) {
        apart->play(group);
        together->play(group);
    }

    const std::vector<float> several = apart->render(4800);
    const std::vector<float> one = together->render(4800);
    float furthest = 0.0f;
    float loudest = 0.0f;

    for (std::size_t n = 0; n < one.size(); ++n) {
        furthest = std::max(furthest, std::abs(several[n] - one[n]));
        loudest = std::max(loudest, std::abs(one[n]));
    }

    // 120 dB below the sound: far below what 16 bits hold.
    CHECK(loudest > 1.0f && furthest < loudest * 1e-6f);
}

}  // namespace

// NOLINTNEXTLINE(bugprone-exception-escape): a test; an exception ends it, and ctest counts a failure
int main() {
    neither_takes_the_others_voices();
    each_bus_has_its_share();
    a_late_owner_changes_nothing();
    a_sound_of_the_port();
    a_group_goes_on_its_bus();
    the_buses_come_together();

    return test::result();
}
