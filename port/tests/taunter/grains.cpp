// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Each grain of a sound's script by itself (taunter/sequencer/): short made-up scripts on voices that
// only note what they are told, and what they must have been told, tick by tick. Then the waves, which
// voice a tone gets, and the pool's limits. sequencer.cpp holds whole scripts.

#include "taunter/sequencer/grains.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <set>
#include <utility>
#include <vector>

#include "taunter/control/loaded_bank.h"
#include "taunter/dsp/noise.h"
#include "taunter/sequencer/duckers.h"
#include "taunter/sequencer/sequencer.h"
#include "taunter/sequencer/volume.h"
#include "tests/check.h"
#include "tests/taunter/made_up_sounds.h"

using namespace openrac;
using namespace openrac::taunter;
using assets::Grain;
using assets::GrainType;
using test::sounds::child_grain;
using test::sounds::control_grain;
using test::sounds::ScriptSound;
using test::sounds::tone_grain;
using test::sounds::wave_grain;

namespace {

// ---- Voices that take notes ----

// A tone that was started: at which tick, and its priority, which tells the tones of a test apart.
using Started = std::pair<int, int>;

// Voices that sound until the test ends them.
class NotingVoices final : public Voices {
public:
    // What one voice was told last.
    struct Voice {
        bool active = false;          // Between its start and its end.
        bool released = false;        // True once it was released.
        bool paused = false;          // True while it holds its place.
        float speed = 0.0f;           // Its speed.
        std::array<float, 2> gain{};  // Its gains.
        int tone = 0;                 // The priority of its tone.
    };

    [[nodiscard]] bool active(std::size_t voice) const noexcept override {
        return voices[voice].active;
    }

    void start(std::size_t voice, const ToneStart& start) noexcept override {
        voices[voice] = {true, false, false, start.speed, {}, start.tone.priority};
        started.emplace_back(tick, start.tone.priority);
    }

    void release(std::size_t voice) noexcept override { voices[voice].released = true; }

    void cut(std::size_t voice) noexcept override { voices[voice].active = false; }

    void set_gain(std::size_t voice, std::array<float, 2> gain) noexcept override {
        voices[voice].gain = gain;
    }

    void set_speed(std::size_t voice, float speed) noexcept override {
        voices[voice].speed = speed;
    }

    void pause(std::size_t voice) noexcept override { voices[voice].paused = true; }

    void resume(std::size_t voice, std::array<float, 2> gain, float speed) noexcept override {
        voices[voice].paused = false;
        voices[voice].gain = gain;
        voices[voice].speed = speed;
    }

    // Ends every voice, as when its sample is over.
    void end_all() {
        for (Voice& voice : voices) {
            voice.active = false;
        }
    }

    std::array<Voice, kGameVoices> voices{};  // By voice.
    std::vector<Started> started;             // Every tone started, in order.
    int tick = 0;                             // The ticks so far.
};

// A sequencer on such voices, with one bank of scripts.
class Rig {
public:
    // Loads a bank of the scripts of `sounds`.
    explicit Rig(const std::vector<ScriptSound>& sounds, LibraryRules rules = {})
        : m_bank(test::sounds::make_script_bank(sounds)),
          m_sequencer(std::make_unique<Sequencer>(voices, events, rules)) {
        CHECK(m_sequencer->act(PutBank{0, &m_bank}, 0));
    }

    // Loads a bank of the one script `grains`.
    explicit Rig(std::vector<Grain> grains)
        : Rig(std::vector<ScriptSound>{{.grains = std::move(grains)}}) {}

    // Plays sound `sound` at full volume from its own place. Returns its handle.
    std::uint32_t play(std::uint32_t sound = 0) {
        act(PlaySound{++m_handle, 0, sound, {kFull, -1, 0, 0}});

        return m_handle;
    }

    // Sends one command.
    void act(const Action& action) { CHECK(m_sequencer->act(action, voices.tick)); }

    // Applies one step of the duckers with the groups in `sounding` playing.
    void duck(Duckers& duckers, std::uint32_t sounding) {
        m_sequencer->duck(duckers.step(sounding), duckers);
    }

    // Runs `count` script ticks.
    void run(int count) {
        // A tick's frames each.
        for (int i = 0; i < count; ++i) {
            ++voices.tick;
            CHECK(m_sequencer->advance(kFramesPerTick, voices.tick) == kFramesPerTick);
        }
    }

    // Plays the bank's first sound and runs it for `count` ticks. Returns the tones it started.
    std::vector<Started> tones(int count) {
        play();
        run(count);

        return voices.started;
    }

    // Returns how many sounds are there.
    [[nodiscard]] std::size_t sounds() const { return m_sequencer->sounds(); }

    // Returns how often `what` was left out.
    [[nodiscard]] std::uint32_t left_out(Unsupported what) const {
        return m_sequencer->library().unsupported_counts()[static_cast<std::size_t>(what)];
    }

    // Full volume.
    static constexpr std::int32_t kFull = 0x400;

    NotingVoices voices;  // What was told.
    EventQueue events;    // What the sequencer says.

private:
    LoadedBank m_bank;           // The bank.
    std::uint32_t m_handle = 0;  // The last sound's handle.
    std::unique_ptr<Sequencer> m_sequencer;
};

// A loud tone at the console's own speed that is told apart by `number`, `delay` ticks after the grain
// before it.
Grain tone(int number, std::int32_t delay = 0) {
    return tone_grain(
        {.priority = static_cast<std::int8_t>(number), .volume = 127, .center_note = -60}, delay
    );
}

// ---- The grains ----

// Checks that a grain waits its delay, and that those with none run together.
void grains_wait_their_delay() {
    CHECK((
        Rig({tone(1), tone(2, 3), tone(3)}).tones(5) == std::vector<Started>{{0, 1}, {3, 2}, {3, 3}}
    ));
}

// Checks the loop, and the way out of it.
void loops() {
    Rig loop(
        {control_grain(GrainType::LoopStart), tone(1), control_grain(GrainType::LoopEnd, {}, 2)}
    );

    CHECK((loop.tones(5) == std::vector<Started>{{0, 1}, {2, 1}, {4, 1}}));
    Rig left(
        {control_grain(GrainType::LoopStart),
         tone(1),
         control_grain(GrainType::LoopContinue),
         tone(2),
         control_grain(GrainType::LoopEnd),
         tone(3)}
    );

    CHECK((left.tones(3) == std::vector<Started>{{0, 1}, {0, 3}}));
    // An end without a start, and a way out without an end: the script goes on.
    Rig stray({control_grain(GrainType::LoopEnd), control_grain(GrainType::LoopContinue), tone(1)});

    CHECK((stray.tones(1) == std::vector<Started>{{0, 1}}));
}

// Checks the jumps to a marker: by number, to one there is not, and to a random one of a range.
void markers() {
    Rig there(
        {tone(1),
         control_grain(GrainType::GotoMarker, {7}),
         tone(2),
         control_grain(GrainType::Marker, {6}),
         control_grain(GrainType::Marker, {7}),
         tone(3)}
    );

    CHECK((there.tones(1) == std::vector<Started>{{0, 1}, {0, 3}}));
    Rig nowhere({control_grain(GrainType::GotoMarker, {7}), tone(1)});

    CHECK((nowhere.tones(1) == std::vector<Started>{{0, 1}}));
    Rig random(
        {control_grain(GrainType::GotoRandomMarker, {1, 3}),
         control_grain(GrainType::Marker, {1}),
         tone(1),
         control_grain(GrainType::Stop),
         control_grain(GrainType::Marker, {2}),
         tone(2),
         control_grain(GrainType::Stop),
         control_grain(GrainType::Marker, {3}),
         tone(3)}
    );
    std::set<int> seen;

    // Often enough for each of the three.
    for (int i = 0; i < 40; ++i) {
        random.play();
        random.voices.end_all();
    }

    for (const auto& [tick, number] : random.voices.started) {
        seen.insert(number);
    }

    CHECK(random.voices.started.size() == 40);
    CHECK((seen == std::set<int>{1, 2, 3}));
}

// Checks the ends: Stop releases the voices, OnStopMarker does not, and what follows neither runs.
void ends() {
    Rig stop({tone(1), control_grain(GrainType::Stop), tone(2)});

    CHECK((stop.tones(1) == std::vector<Started>{{0, 1}}));
    CHECK(stop.voices.voices[0].released);
    // It is there until its voice is over, and says so then.
    CHECK(stop.sounds() == 1);
    stop.voices.end_all();
    stop.run(1);
    Event event;

    CHECK(stop.sounds() == 0);
    CHECK(stop.events.read(event) && event.kind == EventKind::Ended && event.handle == 1);
    CHECK(event.frame == 2);
    Rig marker({tone(1), control_grain(GrainType::OnStopMarker), tone(2)});

    CHECK((marker.tones(3) == std::vector<Started>{{0, 1}}));
    CHECK(!marker.voices.voices[0].released);
}

// Checks the two ways to run one of several options: at random but never the last one again, and in
// turn; both go on past the others, and the bank remembers for the next play.
void one_of_several() {
    Rig random({control_grain(GrainType::RandPlay, {3, 1}), tone(1), tone(2), tone(3), tone(4)});
    int last = 0;
    std::set<int> seen;

    // One of the first three, then the fourth.
    for (int i = 0; i < 40; ++i) {
        random.voices.started.clear();
        random.play();
        random.voices.end_all();
        CHECK(random.voices.started.size() == 2);
        const int pick = random.voices.started[0].second;

        CHECK(pick != last && pick >= 1 && pick <= 3);
        CHECK(random.voices.started[1].second == 4);
        seen.insert(pick);
        last = pick;
    }

    CHECK(seen.size() == 3);
    Rig cycle(
        {control_grain(GrainType::PlayCycle, {2, 2}), tone(1), tone(2), tone(3), tone(4), tone(5)}
    );

    cycle.play();
    cycle.play();
    cycle.play();
    CHECK(
        (cycle.voices.started
         == std::vector<Started>{
             {0, 1}, {0, 2}, {0, 5}, {0, 3}, {0, 4}, {0, 5}, {0, 1}, {0, 2}, {0, 5}
         })
    );
}

// Checks the waits: for a random time, and for the script's own voices.
void waits() {
    Rig random({tone(1), control_grain(GrainType::RandDelay, {10}), tone(2)});
    const int expected = Random().next() % 10;

    CHECK((random.tones(12) == std::vector<Started>{{0, 1}, {expected, 2}}));
    Rig voices({tone(1), control_grain(GrainType::WaitForAllVoices), tone(2)});

    CHECK((voices.tones(4) == std::vector<Started>{{0, 1}}));
    voices.voices.end_all();
    voices.run(2);
    CHECK((voices.voices.started == std::vector<Started>{{0, 1}, {5, 2}}));
}

// Checks that KeyOffVoices lets the first tone release at its own volume.
void voices_let_go() {
    Rig release({tone(1), control_grain(GrainType::KeyOffVoices, {}, 2), tone(2, 1)});

    CHECK((release.tones(3) == std::vector<Started>{{0, 1}, {3, 2}}));
    CHECK(release.voices.voices[0].released && release.voices.voices[0].gain[0] > 0.0f);
    CHECK(!release.voices.voices[1].released);
}

// Checks that only the later tone follows volume changes while the killed one releases.
void test_killed_voice_stays_muted() {
    Rig rig({tone(1), control_grain(GrainType::KillVoices), tone(2, 5)});
    const std::uint32_t sound = rig.play();
    const NotingVoices::Voice& killed = rig.voices.voices[0];
    const NotingVoices::Voice& later = rig.voices.voices[1];
    const std::array<float, 2> silence{};

    CHECK(killed.active && killed.released && killed.gain == silence);
    rig.run(5);
    const float full = later.gain[0];

    rig.act(SetGroupVolume{0, Rig::kFull / 2});
    CHECK(killed.gain == silence && later.gain[0] < full);
    const float before = later.gain[0];
    Duckers duckers;

    // Group 1 turns group 0 down to half in one step, before squaring.
    duckers.set(0, {.source = 1, .targets = 1, .level = 0x8000});
    rig.duck(duckers, 1u << 1);
    CHECK(killed.gain == silence && later.gain[0] == before * 0.25f);
    rig.act(PauseGroups{.pause = 1});
    CHECK(killed.paused && killed.gain == silence);
    rig.act(SetSound{sound, 1, {Rig::kFull / 2, 0, 0, 0}});
    rig.act(PauseGroups{.resume = 1});
    CHECK(!killed.paused && killed.gain == silence);
    CHECK(later.gain[0] > 0.0f && later.gain[0] < before * 0.25f);
    rig.act(SetSound{sound, 1, {Rig::kFull, 0, 0, 0}});
    CHECK(killed.gain == silence && later.gain[0] == before * 0.25f);
}

// Returns the gain of a tone whose volume register 0 of the script, or global register 0, rules after
// `grains` have run.
float gain_after(std::vector<Grain> grains, std::int8_t selector = -1) {
    grains.push_back(tone_grain({.volume = selector, .center_note = -60}));
    Rig rig(std::move(grains));

    rig.play();

    return rig.voices.voices[0].gain[0];
}

// Returns the gain of a tone of `volume`.
float gain_at(std::int8_t volume) {
    return gain_after({}, volume);
}

// Checks the registers' grains by the volume of a tone that reads them.
void registers() {
    const auto set = [](std::int16_t which, std::int16_t value) {
        return control_grain(GrainType::SetRegister, {which, value});
    };

    CHECK(gain_at(50) > 0.0f && gain_at(50) < gain_at(100));
    CHECK(gain_after({set(0, 50)}) == gain_at(50));
    // Global ones are named from -1 on by the grains, and from -6 on by a tone.
    CHECK(gain_after({set(-1, 60)}, -6) == gain_at(60));
    CHECK(gain_after({set(0, 50), control_grain(GrainType::IncRegister, {0})}) == gain_at(51));
    CHECK(gain_after({set(0, 50), control_grain(GrainType::DecRegister, {0})}) == gain_at(49));
    // Held at the top, not wrapped.
    CHECK(gain_after({set(0, 127), control_grain(GrainType::IncRegister, {0})}) == gain_at(127));
    CHECK(gain_after({set(0, 50), control_grain(GrainType::AddRegister, {20, 0})}) == gain_at(70));
    CHECK(gain_after({set(0, 50), control_grain(GrainType::AddRegister, {-20, 0})}) == gain_at(30));
    CHECK(gain_after({set(2, 33), control_grain(GrainType::CopyRegister, {2, 0})}) == gain_at(33));
    // The only number from 40 to 40.
    CHECK(gain_after({control_grain(GrainType::SetRegisterRand, {0, 40, 40})}) == gain_at(40));
}

// Checks the three tests of a register: whether the next grain is skipped.
void register_tests() {
    // Returns whether the grain after a test of `value` with `mode` against 5 ran.
    const auto runs = [](std::int16_t value, std::int16_t mode) {
        Rig rig(
            {control_grain(GrainType::SetRegister, {0, value}),
             control_grain(GrainType::TestRegister, {0, mode, 5}),
             tone(1),
             tone(2)}
        );

        return rig.tones(1).size() == 2;
    };

    // Skipped when at least 5; when not 5; when at most 5.
    CHECK(runs(4, 0) && !runs(5, 0) && !runs(6, 0));
    CHECK(!runs(4, 1) && runs(5, 1) && !runs(6, 1));
    CHECK(!runs(4, 2) && !runs(5, 2) && runs(6, 2));
}

// Checks the pitch grains, by the speed of a tone that bends an octave either way.
void pitch_grains() {
    const Grain bent =
        tone_grain({.volume = 127, .center_note = -60, .bend_down = 12, .bend_up = 12});
    // Returns the speed of that tone after `grains`.
    const auto speed = [&](std::vector<Grain> grains) {
        grains.push_back(bent);
        Rig rig(std::move(grains));

        rig.play();

        return rig.voices.voices[0].speed;
    };

    CHECK(speed({}) == 1.0f);
    CHECK(speed({control_grain(GrainType::PitchBend, {127})}) == 2.0f);
    CHECK(speed({control_grain(GrainType::PitchBend, {-128})}) == 0.5f);
    // Two halves of the way are the whole, but for what is cut off.
    const float added = speed(
        {control_grain(GrainType::PitchBend, {64}), control_grain(GrainType::AddPitchBend, {63})}
    );

    CHECK(added > 1.99f && added <= 2.0f);
    // At 100 % it is anywhere, at 0 % nowhere.
    const float random = speed({control_grain(GrainType::RandPitchBend, {100})});

    CHECK(random >= 0.5f && random <= 2.0f && random != 1.0f);
    CHECK(speed({control_grain(GrainType::RandPitchBend, {0})}) == 1.0f);
}

// Checks what no disc has: counted, told once, and the script goes on.
void what_was_left_out() {
    Rig rig({
        control_grain(GrainType::XrefId),
        control_grain(GrainType::XrefNum),
        control_grain(GrainType::PluginMessage),
        control_grain(GrainType::Null),
        control_grain(GrainType::ControlNull),
        tone(1),
    });
    std::multiset<std::uint32_t> told;
    Event event;

    CHECK((rig.tones(1) == std::vector<Started>{{0, 1}}));
    rig.play();
    CHECK(rig.left_out(Unsupported::BankReference) == 4);
    CHECK(rig.left_out(Unsupported::PluginMessage) == 2);

    // Nothing else has happened that the game thread is told.
    while (rig.events.read(event)) {
        CHECK(event.kind == EventKind::Unsupported && event.handle == 1);
        told.insert(event.amount);
    }

    CHECK(
        (told
         == std::multiset<std::uint32_t>{
             static_cast<std::uint32_t>(Unsupported::BankReference),
             static_cast<std::uint32_t>(Unsupported::PluginMessage)
         })
    );
}

// ---- Sounds that start others, and what a stop does ----

// Returns the numbers of the tones started, in order.
std::vector<int> numbers(const Rig& rig) {
    std::vector<int> result;

    for (const Started& one : rig.voices.started) {
        result.push_back(one.second);
    }

    return result;
}

// Returns the voice that plays the tone `number`; there is one.
const NotingVoices::Voice& voice_of(const Rig& rig, int number) {
    const auto found = std::ranges::find_if(rig.voices.voices, [&](const auto& voice) {
        return voice.active && voice.tone == number;
    });

    CHECK(found != rig.voices.voices.end());

    return *found;
}

// Returns the grain that starts sound `sound` at `volume`.
Grain starts(std::int32_t sound, std::int32_t volume = 127) {
    return child_grain(GrainType::StartChildSound, {.volume = volume, .sound_id = sound});
}

// Checks that a child sounds at once, follows what the game asks of its parent, and keeps it there.
void a_child_goes_with_its_parent() {
    Rig rig(
        std::vector<ScriptSound>{
            {.grains = {tone(1), starts(1)}},
            {.grains = {tone(2)}, .volume = 5, .group = 3},
        }
    );
    const std::uint32_t sound = rig.play();

    CHECK((numbers(rig) == std::vector<int>{1, 2}));
    // As loud as its parent says, and not as its own record does.
    CHECK(voice_of(rig, 2).gain == voice_of(rig, 1).gain);
    const float loud = voice_of(rig, 2).gain[0];

    rig.act(SetSound{.handle = sound, .mask = 0x19, .params = {Rig::kFull / 2, 0, 12 * 128, 0}});
    CHECK(voice_of(rig, 1).gain[0] < loud && voice_of(rig, 2).gain[0] < loud);
    CHECK(voice_of(rig, 2).speed == 2.0f);
    // It pauses with its parent, whose group is 0, and not with its own.
    rig.act(PauseGroups{.pause = 1u << 3, .resume = 0});
    CHECK(!voice_of(rig, 2).paused);
    rig.act(PauseGroups{.pause = 1u, .resume = 0});
    CHECK(voice_of(rig, 1).paused && voice_of(rig, 2).paused);
    rig.act(PauseGroups{.pause = 0, .resume = 1u});
    CHECK(!voice_of(rig, 1).paused && !voice_of(rig, 2).paused);
    rig.act(StopSound{.handle = sound});
    CHECK(voice_of(rig, 1).released && voice_of(rig, 2).released);
    CHECK(rig.sounds() == 2);
    // The game hears of one end.
    rig.voices.end_all();
    rig.run(2);
    Event event;

    CHECK(rig.sounds() == 0);
    CHECK(rig.events.read(event) && event.kind == EventKind::Ended && event.handle == sound);
    CHECK(!rig.events.read(event));
}

// Checks the volumes that name a register, a child that is stopped by its parent, and one that is
// nowhere.
void children_by_name() {
    Rig rig(
        std::vector<ScriptSound>{
            {.grains =
                 {control_grain(GrainType::SetRegister, {0, 0}),
                  starts(1, -1),
                  starts(2),
                  starts(77),
                  child_grain(GrainType::StopChildSound, {.sound_id = 2})}},
            {.grains = {tone(1)}},
            {.grains = {tone(2), control_grain(GrainType::OnStopMarker), tone(3)}},
        }
    );

    rig.play();
    CHECK((numbers(rig) == std::vector<int>{1, 2}));
    CHECK(voice_of(rig, 1).gain[0] == 0.0f && !voice_of(rig, 1).released);
    // It is stopped until it is gone: what it has for a stop does not play.
    CHECK(voice_of(rig, 2).released);
    // A sound of no volume starts none.
    Rig silent(
        std::vector<ScriptSound>{{.grains = {starts(1)}, .volume = 0}, {.grains = {tone(1)}}}
    );

    silent.play();
    CHECK(silent.voices.started.empty());
}

// Checks that sounds which start themselves for ever end somewhere, and go with their bank.
void children_without_end() {
    Rig rig({tone(1), starts(0)});

    rig.play();
    CHECK(rig.sounds() == kMostChildren + 1);
    CHECK(rig.left_out(Unsupported::ChildSound) == 1);
    rig.run(1);
    rig.act(PutBank{0, nullptr});
    CHECK(rig.sounds() == 0);
    CHECK(std::ranges::none_of(rig.voices.voices, [](const auto& voice) { return voice.active; }));
}

// Checks a sound that goes on as another: its tones end, the new ones play, and it is still the
// same to the game.
void one_goes_on_as_another() {
    Rig rig(
        std::vector<ScriptSound>{
            {.grains = {tone(1), child_grain(GrainType::Branch, {.sound_id = 1}), tone(2)}},
            {.grains = {tone(3), tone(4, 2)}},
        }
    );
    const std::uint32_t sound = rig.play();

    rig.run(3);
    CHECK((rig.voices.started == std::vector<Started>{{0, 1}, {0, 3}, {2, 4}}));
    CHECK(rig.sounds() == 1);
    rig.act(StopSound{.handle = sound});
    CHECK(voice_of(rig, 3).released && voice_of(rig, 4).released);
}

// Checks what follows an OnStopMarker: all at once when the sound is stopped, once, and never for a
// limit's sake.
void what_is_for_a_stop() {
    const std::vector<Grain> script{
        tone(1), control_grain(GrainType::OnStopMarker), tone(2), tone(3, 50)
    };
    Rig rig(script);
    std::uint32_t sound = rig.play();

    rig.run(2);
    CHECK((numbers(rig) == std::vector<int>{1}));
    rig.act(StopSound{.handle = sound});
    CHECK((numbers(rig) == std::vector<int>{1, 2, 3}));
    CHECK(voice_of(rig, 1).released && !voice_of(rig, 2).released && rig.sounds() == 1);
    rig.act(StopSound{.handle = sound});
    CHECK((numbers(rig) == std::vector<int>{1, 2, 3}));
    CHECK(voice_of(rig, 2).released);

    // To make room.
    Rig quiet(script);

    sound = quiet.play();
    quiet.act(StopSound{.handle = sound, .quiet = true});
    CHECK((numbers(quiet) == std::vector<int>{1}));

    // By a grain, or by an end in silence. An end that comes later, with the last voice, is none.
    Rig stops(
        {tone(1), control_grain(GrainType::Stop), control_grain(GrainType::OnStopMarker), tone(2)}
    );

    stops.play();
    CHECK((numbers(stops) == std::vector<int>{1, 2}));
    Rig silence({control_grain(GrainType::OnStopMarker), tone(2)});

    silence.play();
    CHECK((numbers(silence) == std::vector<int>{2}));
    Rig later(script);

    later.play();
    later.voices.end_all();
    later.run(2);
    CHECK((numbers(later) == std::vector<int>{1}) && later.sounds() == 0);
}

// Checks the two flags of a sound: that it plays alone, and that its tones close in as it gets
// quieter.
void sounds_with_flags() {
    const std::vector<ScriptSound> solo{{.grains = {tone(1)}, .flags = assets::kSoundSolo}};
    Rig alone(solo);

    alone.play();
    alone.play();
    CHECK(alone.voices.voices[0].released && !alone.voices.voices[1].released);

    // All the way round, near and far.
    CHECK(narrowed(90, 0x400) == 90 && narrowed(90, 854) == 90);
    CHECK(narrowed(90, 170) == 0 && narrowed(270, 0) == 0);
    CHECK(narrowed(90, 512) == 45 && narrowed(270, 512) == 315);
}

// Checks noise: how fast it changes by its note, its bend, and that it is noise.
void noise() {
    CHECK(noise_speed(0) == 4.0f / 0x20000 && noise_speed(4) == 2 * noise_speed(0));
    CHECK(noise_speed(63) == 1.0f && noise_speed(99) == 1.0f && noise_speed(-5) == noise_speed(0));
    Rig rig(
        {tone_grain({.volume = 127, .center_note = 40, .flags = assets::kToneNoise}),
         tone_grain({.volume = 127, .flags = assets::kToneReverbOnly})}
    );
    const std::uint32_t sound = rig.play();

    // Both hold a voice.
    CHECK(rig.voices.started.size() == 2);
    CHECK(rig.voices.voices[0].speed == noise_speed(40));
    rig.act(SetSound{.handle = sound, .mask = 0x10, .params = {0, 0, 0, 0x4000}});
    CHECK(rig.voices.voices[0].speed == noise_speed(56));

    // Loud, without a mean, and hardly ever the same twice.
    Noise made;
    double sum = 0.0;
    double power = 0.0;
    std::set<float> seen;

    for (int n = 0; n < 48'000; ++n) {
        const float sample = made.next(1.0f);

        sum += static_cast<double>(sample);
        power += static_cast<double>(sample) * static_cast<double>(sample);
        seen.insert(sample);
    }

    CHECK(std::abs(sum / 48'000) < 0.02);
    CHECK(power / 48'000 > 0.25);
    CHECK(seen.size() > 10'000);
}

// Checks a script that would run for ever at one moment: it is ended, and the others play.
void an_endless_script() {
    Rig rig(
        std::vector<ScriptSound>{
            {.grains = {control_grain(GrainType::LoopStart), control_grain(GrainType::LoopEnd)}},
            {.grains = {tone(1, 2)}},
        }
    );

    rig.play(1);
    rig.play(0);
    CHECK(rig.left_out(Unsupported::EndlessGrains) == 1);
    rig.run(3);
    CHECK((rig.voices.started == std::vector<Started>{{2, 1}}));
    CHECK(rig.sounds() == 1);
}

// ---- The waves ----

// Returns what a wave of `settings` adds on each of its moves, `count` of them; one move is an eighth
// of a cycle.
std::vector<std::int32_t> moves(assets::LfoSettings settings, int count) {
    Random random;
    std::vector<std::int32_t> values;

    // The library moves two of its steps at once: 128 steps of 65,536 each.
    settings.step_size = 128u << 16;
    Lfo lfo(settings, 127, random);

    // Two ticks a move.
    for (int i = 0; i < count; ++i) {
        const auto moved = lfo.tick(random);

        CHECK(moved.has_value() && !lfo.tick(random).has_value());
        values.push_back(moved.value_or(0));
    }

    return values;
}

// Checks every shape over a cycle, on a pan of 180 degrees to either side, then what each target gets.
void waves() {
    using Values = std::vector<std::int32_t>;
    // Pan, at full depth.
    const auto pan = [](std::uint8_t shape) {
        return assets::LfoSettings{.target = 2, .shape = shape, .duty_cycle = 512, .depth = 1024};
    };

    CHECK((moves(pan(1), 8) == Values{179, 127, 0, -128, -180, -128, 0, 127}));
    CHECK((moves(pan(2), 8) == Values{179, 179, -180, -180, -180, -180, -180, -180}));
    CHECK((moves(pan(3), 8) == Values{0, 89, 179, 90, 0, -90, -180, -90}));
    CHECK((moves(pan(4), 8) == Values{0, 45, 90, 135, -180, -135, -90, -45}));
    CHECK((moves(pan(9), 2) == Values{0, 0}));  // no such shape

    // Upside down, and from the middle of the cycle.
    assets::LfoSettings settings = pan(4);

    settings.flags = 1;
    CHECK((moves(settings, 3) == Values{0, -46, -91}));
    settings.flags = 0;
    settings.start_offset = 1024;
    CHECK((moves(settings, 2) == Values{-180, -135}));

    // A volume only goes down; a pitch by 6,096 steps, a bend by all of it.
    settings = pan(2);
    settings.target = 1;
    CHECK((moves(settings, 3) == Values{0, 0, -127}));
    settings.target = 3;
    CHECK((moves(settings, 3) == Values{6095, 6095, -6096}));
    settings.target = 4;
    CHECK((moves(settings, 3) == Values{32'766, 32'766, -32'767}));

    // One so fast that its step runs over 32 bits wraps: from 0 by 0x90000000 a move, which is below 0
    // and stays there, then by as much again to 0x20000000, past the cycle's end, less one cycle.
    Random unused;

    settings = pan(4);
    settings.step_size = 0x4800'0000;
    Lfo fast(settings, 127, unused);

    CHECK(fast.tick(unused) == 0 && !fast.tick(unused));
    // The saw at step -28,672, then at 6,144.
    CHECK(fast.tick(unused) == -5045 && !fast.tick(unused));
    CHECK(fast.tick(unused) == 719);

    // A random one holds each value for half a cycle.
    const Values random = moves(pan(5), 16);

    CHECK(random[0] == random[3] && random[4] == random[7] && random[8] == random[11]);
    CHECK(random[3] != random[4]);
}

// Checks that a script's wave moves its voices, and that one switched off does not.
void a_wave_moves_the_voices() {
    const assets::LfoSettings settings{
        .target = 1, .shape = 2, .duty_cycle = 1024, .depth = 1024, .step_size = 256u << 16
    };
    Rig rig({wave_grain(settings), tone(1), control_grain(GrainType::Null, {}, 100)});

    rig.play();
    const float loud = rig.voices.voices[0].gain[0];

    // High for the first half of the cycle: two moves of four ticks. Then silent.
    rig.run(4);
    CHECK(rig.voices.voices[0].gain[0] == loud && loud > 0.0f);
    rig.run(1);
    CHECK(rig.voices.voices[0].gain[0] == 0.0f);
    Rig off(
        {wave_grain(settings), wave_grain({}), tone(1), control_grain(GrainType::Null, {}, 100)}
    );

    off.play();
    off.run(20);
    CHECK(off.voices.voices[0].gain[0] == loud);
}

// ---- Voices and scripts ----

// Deadlocked squares each library volume separately. Only the local listener hears the override.
void separate_volumes() {
    const auto full = separate_sides(1024, 127, 0, {127, 90}, false);

    CHECK(full[0] == 0 && full[1] > 32700);
    CHECK(separate_sides(2048, 127, 0, {127, 90}, false) == full);
    CHECK(std::abs(separate_sides(1024, 64, 0, {127, 90}, false)[1] * 4 - full[1]) < 1200);
    CHECK(std::abs(separate_sides(1024, 127, 0, {64, 90}, false)[1] * 4 - full[1]) < 1200);
    CHECK(pan_gains(90)[0] == 0.0f && pan_gains(-90)[1] == 0.0f && pan_gains(270)[0] == 1.0f);
    // The volume asked for and the waves' are not squared, but where a game's library squares every one.
    CHECK(std::abs(separate_sides(512, 127, 0, {127, 90}, false)[1] * 2 - full[1]) < 600);
    CHECK(std::abs(separate_sides(512, 127, 0, {127, 90}, false, true)[1] * 4 - full[1]) < 1200);
    CHECK(std::abs(separate_sides(1024, 127, -63, {127, 90}, false, true)[1] * 4 - full[1]) < 1200);
    CHECK(separate_sides(1024, 127, 0, {127, 90}, false, true) == full);
    CHECK(!rules_of(GameSound{.library = LibraryVersion::Third}).squares_every_volume);

    Rig rig(
        std::vector<ScriptSound>{{.grains = {tone(1)}, .group = 3}}, rules_of(LibraryVersion::Third)
    );
    const auto sound = rig.play();
    const auto& voice = rig.voices.voices[0];
    const float loud = voice.gain[0];

    CHECK(std::abs(loud - 0.7071f) < 0.001f);
    rig.act(SetHeard{sound, 512});
    CHECK(std::abs(voice.gain[0] - loud / 2) < 0.01f);
    rig.act(SetSound{sound, 1, {0}});
    CHECK(std::abs(voice.gain[0] - loud / 2) < 0.01f);
    rig.act(SetHeard{sound, -1});
    CHECK(voice.gain[0] == 0.0f);
    rig.act(SetSound{sound, 1, {1024}});
    rig.act(SetGroupVolume{3, 512});
    CHECK(std::abs(voice.gain[0] - loud / 4) < 0.001f);
    rig.act(SetGroupVolume{3, 1024});
    Duckers duckers;

    duckers.set(0, {.source = 6, .targets = 1u << 3, .level = 0x8000});
    rig.duck(duckers, 1u << 6);
    CHECK(std::abs(voice.gain[0] - loud / 4) < 0.001f);
    rig.duck(duckers, 0);
    CHECK(voice.gain[0] == loud);
    rig.act(SetMono{true});
    rig.act(SetSound{sound, 2, {1024, 90}});
    CHECK(voice.gain[0] == voice.gain[1] && voice.gain[0] > 0.99f);
    rig.act(PauseGroups{.stop = 1});
    CHECK(!voice.released);
    rig.act(PauseGroups{.stop = 1u << 3});
    CHECK(voice.released);
}

// Checks that a paused sound's voices hold their place, silent, whatever is set meanwhile, and that they
// have all of it when they go on.
void a_paused_sound() {
    Rig rig({tone(1), tone(2, 3)});
    const std::uint32_t sound = rig.play();
    const NotingVoices::Voice& voice = rig.voices.voices[0];
    const float full = voice.gain[0];

    rig.act(PauseGroups{.pause = 1});
    CHECK(voice.paused && voice.active && !voice.released);
    // Half the volume, another pan, an octave up, and half the group's volume.
    rig.act(SetSound{sound, 0xB, {Rig::kFull / 2, 90, 12 * 128, 0}});
    rig.act(SetGroupVolume{0, Rig::kFull / 2});
    rig.run(10);
    CHECK(voice.paused && voice.gain[0] == full && voice.speed == 1.0f);
    CHECK(rig.voices.started.size() == 1);
    rig.act(PauseGroups{.resume = 1});
    CHECK(!voice.paused);
    // All on the right; the second tone comes three ticks after the first, the pause not counted.
    CHECK(voice.gain[0] == 0.0f && voice.gain[1] > 0.0f && voice.gain[1] < full);
    CHECK(voice.speed == 2.0f);
    rig.run(3);
    CHECK((rig.voices.started == std::vector<Started>{{0, 1}, {13, 2}}));
}

// Checks which voice a tone gets when all are taken: the lowest priority's, then the oldest; and that
// one of a lower priority than all gets none.
void a_taken_voice() {
    std::vector<ScriptSound> sounds;

    // Tones of priority 1 to 10, each a sound.
    for (int number = 1; number <= 10; ++number) {
        sounds.push_back({.grains = {tone(number)}});
    }

    Rig rig(sounds);

    // All 48 voices at priority 5, but for two at 3, the later one started a tick after the other.
    for (std::size_t voice = 0; voice < kGameVoices; ++voice) {
        rig.run(voice == 30 ? 1 : 0);
        rig.play(voice == 20 || voice == 40 ? 2 : 4);
    }

    rig.run(1);
    rig.play(1);
    CHECK(rig.left_out(Unsupported::NoVoice) == 1);
    rig.play(4);
    CHECK(rig.voices.voices[20].tone == 5 && rig.voices.voices[40].tone == 3);
    rig.play(4);
    CHECK(rig.voices.voices[40].tone == 5);
    // Of the same priority, the first of those that have played longest.
    rig.play(7);
    CHECK(rig.voices.voices[0].tone == 8 && rig.voices.voices[1].tone == 5);
}

// Checks the pool: in order of handles however they come, places used again, and what happens to a
// sound there is no place for.
void the_pool() {
    const auto pool = std::make_unique<ScriptPool>();

    // Every second handle, then the ones between them.
    for (std::uint32_t handle = 2; handle <= kScripts; handle += 2) {
        CHECK(pool->add(handle) != nullptr);
    }

    for (std::uint32_t handle = 1; handle <= kScripts; handle += 2) {
        CHECK(pool->add(handle) != nullptr);
    }

    CHECK(pool->size() == kScripts && pool->add(kScripts + 1) == nullptr);
    bool in_order = true;

    for (std::size_t n = 0; n < kScripts; ++n) {
        in_order = in_order && (*pool)[n].handle == n + 1;
    }

    CHECK(in_order);
    (*pool)[9].done = true;
    pool->remove(9);
    CHECK(pool->find(10) == nullptr && pool->find(11) == &(*pool)[9]);
    // The place comes back as new.
    const Script* const again = pool->add(5000);

    CHECK(again != nullptr && !again->done && pool->find(5000) == again);
    pool->clear();
    CHECK(pool->size() == 0 && pool->find(11) == nullptr);

    // The registry starts no more than there are places; one more ends at once, and no voice plays it.
    Rig rig({control_grain(GrainType::Null, {}, 1000), control_grain(GrainType::Null)});

    for (std::size_t n = 0; n < kScripts; ++n) {
        rig.play();
    }

    Event event;

    CHECK(rig.sounds() == kScripts && !rig.events.read(event));
    const std::uint32_t over = rig.play();

    CHECK(rig.sounds() == kScripts);
    CHECK(rig.events.read(event) && event.kind == EventKind::Ended && event.handle == over);
}

}  // namespace

// NOLINTNEXTLINE(bugprone-exception-escape): a test; an exception ends it, and ctest counts a failure
int main() {
    grains_wait_their_delay();
    loops();
    markers();
    ends();
    one_of_several();
    waits();
    voices_let_go();
    test_killed_voice_stays_muted();
    registers();
    register_tests();
    pitch_grains();
    what_was_left_out();
    a_child_goes_with_its_parent();
    children_by_name();
    children_without_end();
    one_goes_on_as_another();
    what_is_for_a_stop();
    sounds_with_flags();
    noise();
    an_endless_script();
    waves();
    a_wave_moves_the_voices();
    separate_volumes();
    a_paused_sound();
    a_taken_voice();
    the_pool();

    return test::result();
}
