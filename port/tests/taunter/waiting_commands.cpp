// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// What a full lane keeps (taunter/control/waiting_commands.h): each rule by which a command makes
// others needless, and that however many are asked for, those kept leave a mixer in the same state.

#include "taunter/control/waiting_commands.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <map>
#include <random>
#include <utility>
#include <variant>
#include <vector>

#include "taunter/control/lent_objects.h"
#include "tests/check.h"

using namespace openrac::taunter;

namespace {

// A sound in the model of a mixer: what the commands set.
struct ModelSound {
    std::uint32_t slot = 0;                       // Its bank's place.
    std::array<std::int32_t, 4> set{0, 0, 0, 0};  // Volume, pan, pitch modifier, bend.
    bool stopped = false;                         // True once released.
    bool paused = false;                          // True while it is paused, or its group.

    bool operator==(const ModelSound&) const = default;
};

// A stream in it.
struct ModelStream {
    std::uint32_t stream = 0;               // Its number.
    std::vector<const LentObject*> tracks;  // What it plays.
    std::int32_t volume = 0;                // Its volume.
    bool paused = false;                    // By the game.
    bool group_paused = false;              // With its group.

    bool operator==(const ModelStream&) const = default;
};

// A mixer reduced to the state the commands leave behind.
struct Model {
    std::map<std::uint32_t, ModelSound> sounds;      // By handle.
    std::map<std::uint32_t, LentObject*> banks;      // By place; never null.
    std::map<std::uint32_t, std::int32_t> volumes;   // By group.
    const LentObject* effect = nullptr;              // The reverb.
    std::array<std::int32_t, 3> reverb{};            // Its depth, feedback and glide.
    std::map<std::uint32_t, ModelStream> streams;    // By place.
    bool held = false;                               // True while the music is held.
    std::map<std::uint32_t, std::int8_t> registers;  // By number.
    bool mono = false;                               // True while both sides are alike.
    std::uint32_t epoch = 0;                         // The last Reset's number.

    bool operator==(const Model&) const = default;

    // Does what `action` says. A sound's group is its handle's lowest bits, and a stream's its number's.
    void act(const Action& action);
    // Does the part of it that is about streams, and that about the library's settings.
    void act_on_streams(const Action& action);
    void act_on_settings(const Action& action);
};

// The groups of the model's sounds.
constexpr std::uint32_t kGroups = 4;

void Model::act_on_streams(const Action& action) {
    // One branch a kind of command.
    if (const auto* play = std::get_if<PlayStream>(&action)) {
        ModelStream& stream = streams[play->slot];

        // A new one, or one more recording.
        if (stream.stream != play->stream) {
            stream = {play->stream, {}, play->volume, play->paused, play->group_paused};
        }

        stream.tracks.push_back(play->track);
    } else if (const auto* stop = std::get_if<StopStream>(&action)) {
        std::erase_if(streams, [&](const auto& s) { return s.second.stream == stop->stream; });
    } else if (const auto* volume = std::get_if<SetStreamVolume>(&action)) {
        streams[volume->slot].volume = volume->volume;
    } else if (const auto* paused = std::get_if<PauseStream>(&action)) {
        streams[paused->slot].paused = paused->paused;
        streams[paused->slot].group_paused = paused->group_paused;
    } else if (const auto* hold = std::get_if<HoldMusic>(&action)) {
        held = hold->held;
    } else if (const auto* groups = std::get_if<PauseGroups>(&action)) {
        // Those there are.
        for (auto& [slot, stream] : streams) {
            const std::uint32_t bit = 1u << (stream.stream % kGroups);

            stream.group_paused =
                (groups->pause & bit) != 0 || (stream.group_paused && (groups->resume & bit) == 0);
        }
    }
}

void Model::act_on_settings(const Action& action) {
    // One branch a kind of command.
    if (const auto* volume = std::get_if<SetGroupVolume>(&action)) {
        volumes[volume->group] = volume->volume;
    } else if (const auto* number = std::get_if<SetRegister>(&action)) {
        registers[number->number] = number->value;
    } else if (const auto* sides = std::get_if<SetMono>(&action)) {
        mono = sides->mono;
    }
}

void Model::act(const Action& action) {
    act_on_streams(action);
    act_on_settings(action);

    // One branch a kind of command.
    if (const auto* put = std::get_if<PutBank>(&action)) {
        std::erase_if(sounds, [&](const auto& s) { return s.second.slot == put->slot; });
        banks.erase(put->slot);

        // None for an unloaded bank.
        if (put->bank != nullptr) {
            banks[put->slot] = put->bank;
        }
    } else if (const auto* play = std::get_if<PlaySound>(&action)) {
        sounds[play->handle] = {play->slot, {play->params.volume, 0, 0, 0}, false, false};
    } else if (const auto* set = std::get_if<SetSound>(&action)) {
        const auto it = sounds.find(set->handle);

        const std::array<std::int32_t, 4> values{
            set->params.volume, set->params.pan, set->params.pitch_mod, set->params.pitch_bend
        };
        // The mask's bits for each of the four.
        constexpr std::array<std::int32_t, 4> kBits{1, 6, 8, 0x10};

        // Each part the mask names, of a sound that is there.
        for (std::size_t i = 0; i < values.size() && it != sounds.end(); ++i) {
            // The rest stays.
            if ((set->mask & kBits[i]) != 0) {
                it->second.set[i] = values[i];
            }
        }
    } else if (const auto* stop = std::get_if<StopSound>(&action)) {
        // A sound that is there.
        if (const auto it = sounds.find(stop->handle); it != sounds.end()) {
            it->second.stopped = true;
        }
    } else if (std::holds_alternative<StopAll>(action)) {
        sounds.clear();
    } else if (const auto* one = std::get_if<PauseSound>(&action)) {
        // The same.
        if (const auto it = sounds.find(one->handle); it != sounds.end()) {
            it->second.paused = one->paused;
        }
    } else if (const auto* pause = std::get_if<PauseGroups>(&action)) {
        // The sounds there are, and no later one.
        for (auto& [handle, sound] : sounds) {
            const std::uint32_t bit = 1u << (handle % kGroups);

            sound.paused = (pause->pause & bit) != 0 || (sound.paused && !(pause->resume & bit));
        }
    } else if (const auto* set_reverb = std::get_if<SetReverb>(&action)) {
        effect = set_reverb->keep ? effect : set_reverb->effect;
        reverb = {set_reverb->depth, set_reverb->feedback, 0};
    } else if (const auto* glide = std::get_if<GlideReverb>(&action)) {
        reverb[0] = glide->depth;
        reverb[2] = glide->delta;
    } else if (const auto* reset = std::get_if<Reset>(&action)) {
        *this = Model{};
        epoch = reset->epoch;
    }
}

// Returns the actions that wait in `waiting`, taking them out.
std::vector<Action> take_all(WaitingCommands& waiting) {
    std::vector<Action> actions;

    // Ends with the last one.
    while (!waiting.empty()) {
        actions.push_back(waiting.front().action);
        waiting.pop();
    }

    return actions;
}

// Checks that a value set again takes the place of the one that waits, and what is left of each.
void a_value_replaces_the_one_that_waits() {
    WaitingCommands waiting;

    waiting.add({.action = SetSound{5, 1, {.volume = 100}}});
    waiting.add({.action = SetSound{6, 1, {.volume = 50}}});
    waiting.add({.action = SetSound{5, 8, {.pitch_mod = 7}}});
    waiting.add({.action = SetSound{5, 1, {.volume = 200}}});
    waiting.add({.action = SetGroupVolume{3, 10}});
    waiting.add({.action = SetGroupVolume{4, 20}});
    waiting.add({.action = SetGroupVolume{3, 30}});
    CHECK(waiting.size() == 4);
    const std::vector<Action> actions = take_all(waiting);
    const auto* first = std::get_if<SetSound>(actions.data());
    const auto* group = std::get_if<SetGroupVolume>(&actions[2]);

    CHECK(first != nullptr && first->handle == 5 && first->mask == 9);
    CHECK(first->params.volume == 200 && first->params.pitch_mod == 7);
    CHECK(group != nullptr && group->group == 3 && group->volume == 30);
}

// Checks that a stop stays, behind its play, whatever else is asked of the sound; and once.
void a_stop_is_never_lost() {
    WaitingCommands waiting;

    waiting.add({.action = PlaySound{5, 0, 0, {}}});
    waiting.add({.action = StopSound{5}});

    // Far more than a lane holds, about the same sound and others.
    for (int i = 0; i < 10'000; ++i) {
        waiting.add({.action = SetSound{5, 1, {.volume = i}}});
        waiting.add({.action = PauseGroups{.pause = 2}});
        waiting.add({.action = StopSound{5}});
        waiting.add({.action = PauseGroups{.resume = 2}});
    }

    CHECK(waiting.size() == 4);
    const std::vector<Action> actions = take_all(waiting);

    CHECK(std::holds_alternative<PlaySound>(actions[0]));
    CHECK(std::holds_alternative<StopSound>(actions[1]));
}

// Checks that a bank taken away before the mixer saw it goes back, with its sounds' commands gone and
// the others' kept.
void a_bank_that_never_got_there_goes_back() {
    WaitingCommands waiting;
    LentObject first;
    LentObject second;

    waiting.add({.action = PutBank{1, &first}});
    waiting.add({.action = PutBank{2, &second}});
    waiting.add({.action = PlaySound{5, 1, 0, {}}});
    waiting.add({.action = PlaySound{6, 2, 0, {}}});
    waiting.add({.action = StopSound{5}});
    waiting.add({.action = StopSound{6}});
    waiting.add({.action = PutBank{1, nullptr}});
    CHECK((waiting.take_dropped() == std::vector<LentObject*>{&first}));
    CHECK(waiting.take_dropped().empty());
    CHECK(waiting.size() == 4);
    // Starting afresh gives back all of them.
    waiting.add({.action = Reset{1}});
    CHECK((waiting.take_dropped() == std::vector<LentObject*>{&second}));
    CHECK(waiting.size() == 1);
}

// Checks that a ducker waits once, with what was said of it last, and each by itself.
void a_ducker_waits_once() {
    WaitingCommands waiting;

    waiting.add({.action = SetDucker{0, {.source = 6}}});
    waiting.add({.action = SetDucker{1, {.source = 7}}});
    waiting.add({.action = SetDucker{0, {}}});
    CHECK(waiting.size() == 2);
    const auto* const first = std::get_if<SetDucker>(&waiting.front().action);

    CHECK(first != nullptr && first->index == 0 && first->setting.source == -1);
}

// Checks a reverb that never got there: it goes back once another takes its place, and stays while
// only its numbers change.
void a_reverb_that_never_got_there_goes_back() {
    WaitingCommands waiting;
    LentObject first;
    LentObject second;

    waiting.add({.action = SetReverb{.effect = &first, .depth = 1, .feedback = 2}});
    waiting.add({.action = GlideReverb{5, 5}});
    waiting.add({.action = SetReverb{.keep = true, .depth = 3, .feedback = 4}});
    CHECK(waiting.take_dropped().empty() && waiting.size() == 1);
    const auto* const kept = std::get_if<SetReverb>(&waiting.front().action);

    CHECK(kept != nullptr && kept->effect == &first && !kept->keep);
    CHECK(kept->depth == 3 && kept->feedback == 4);
    waiting.add({.action = SetReverb{.effect = &second}});
    CHECK((waiting.take_dropped() == std::vector<LentObject*>{&first}));
    // Off, which has no effect.
    waiting.add({.action = SetReverb{}});
    CHECK((waiting.take_dropped() == std::vector<LentObject*>{&second}));
    waiting.add({.action = SetReverb{.effect = &first}});
    // Starting afresh gives it back too.
    waiting.add({.action = Reset{1}});
    CHECK((waiting.take_dropped() == std::vector<LentObject*>{&first}));
    CHECK(waiting.size() == 1);
}

// Checks a stream's life in the lane: its recordings go back when it is stopped, and the stop itself is
// left out for one the mixer has never seen.
void a_stream_that_never_got_there_goes_back() {
    WaitingCommands waiting;
    std::array<LentObject, 3> tracks;

    // The mixer has this one, with one recording.
    waiting.add(
        {.action = PlayStream{.track = tracks.data(), .stream = 7, .slot = 1, .before = 1}}
    );
    waiting.add({.action = SetStreamVolume{7, 1, 100}});
    waiting.add({.action = PlayStream{.track = &tracks[1], .stream = 8, .slot = 2}});
    waiting.add({.action = PlayStream{.track = &tracks[2], .stream = 8, .slot = 2, .before = 1}});
    waiting.add({.action = PauseStream{8, 2, true}});
    waiting.add({.action = SetStreamVolume{7, 1, 200}});
    CHECK(waiting.size() == 5);
    waiting.add({.action = StopStream{8, 2}});
    CHECK(waiting.size() == 2);
    CHECK((waiting.take_dropped() == std::vector<LentObject*>{&tracks[1], &tracks[2]}));
    waiting.add({.action = StopStream{7, 1}});
    CHECK(waiting.size() == 1);
    CHECK(std::holds_alternative<StopStream>(waiting.front().action));
    CHECK(waiting.take_dropped() == std::vector<LentObject*>{tracks.data()});
}

// Checks thousands of reverbs, each one's own, at random: each gets to the mixer or goes back,
// once.
void no_reverb_is_lost() {
    std::vector<LentObject> effects(5000);
    std::map<const LentObject*, int> seen;
    std::mt19937 random(4);
    WaitingCommands waiting;

    // What waits is taken now and then, as by a mixer.
    for (LentObject& effect : effects) {
        waiting.add({.action = SetReverb{.effect = &effect}});

        switch (random() % 6) {
            case 0:
                waiting.add({.action = SetReverb{.keep = true, .depth = 1}});
                break;
            case 1:
                waiting.add({.action = GlideReverb{1, 1}});
                break;
            case 2:
                waiting.add({.action = Reset{1}});
                break;
            case 3:
                for (const Action& action : take_all(waiting)) {
                    // The one the mixer gets.
                    if (const auto* set = std::get_if<SetReverb>(&action); set && set->effect) {
                        ++seen[set->effect];
                    }
                }

                break;
            default:
                break;
        }

        for (const LentObject* object : waiting.take_dropped()) {
            ++seen[object];
        }
    }

    waiting.add({.action = Reset{2}});

    for (const LentObject* object : waiting.take_dropped()) {
        ++seen[object];
    }

    CHECK(seen.size() == effects.size());
    CHECK(std::ranges::all_of(seen, [](const auto& s) { return s.second == 1; }));
}

// A made-up game that asks for one thing after another, with no end to its sounds.
class Asker {
public:
    // Returns the next command, about a sound there is or a new one.
    Action next();

private:
    // Returns the next command about a stream.
    Action next_of_streams();

    // Returns a number below `end`.
    std::uint32_t below(std::uint32_t end) { return m_random() % end; }

    // Returns one of the last sounds started.
    std::uint32_t recent() { return m_handle - std::min(m_handle - 1, below(40)); }

    std::mt19937 m_random{1};           // The same run every time.
    std::uint32_t m_handle = 1;         // The last sound started.
    std::array<LentObject, 8> m_banks;  // The banks it has.
    std::uint32_t m_stream = 0;         // The last stream started.

    // The streams there are, by place: each one's number, 0 for none, and how many recordings it has had.
    std::array<std::pair<std::uint32_t, std::uint32_t>, 4> m_streams{};
};

Action Asker::next_of_streams() {
    const std::uint32_t slot = below(4);

    auto& [stream, before] = m_streams[slot];
    const auto value = static_cast<std::int32_t>(below(1000));

    // None there: a new one.
    if (stream == 0) {
        stream = ++m_stream;
        before = 1;

        return PlayStream{
            .track = &m_banks[below(8)], .stream = stream, .slot = slot, .volume = value
        };
    }

    // One that is there.
    switch (below(5)) {
        case 0:
            return StopStream{std::exchange(stream, 0), slot};
        case 1:
            return PlayStream{
                .track = &m_banks[below(8)], .stream = stream, .slot = slot, .before = before++
            };
        case 2:
            return PauseStream{stream, slot, value % 2 == 0, value % 3 == 0};
        case 3:
            return HoldMusic{value % 2 == 0};
        default:
            return SetStreamVolume{stream, slot, value};
    }
}

Action Asker::next() {
    const auto value = static_cast<std::int32_t>(below(1000));

    // The recordings' share.
    if (below(5) == 0) {
        return next_of_streams();
    }

    // Mostly sounds, now and then what cuts them.
    switch (below(44)) {
        case 0:
            return StopAll{};
        case 1:
            m_streams = {};
            return Reset{below(100)};
        case 2:
        case 3:
            return PutBank{below(4), &m_banks[below(8)]};
        case 4:
            return PutBank{below(4), nullptr};
        case 5:
        case 6:
            return PauseGroups{.pause = below(1u << kGroups)};
        case 7:
        case 8:
            return PauseGroups{.resume = below(1u << kGroups)};
        case 9:
        case 10:
            return SetGroupVolume{below(16), value};
        case 11:
            // Half of them with an effect of their own, some of those none.
            return value % 2 == 0 ? SetReverb{.keep = true, .depth = value, .feedback = value % 128}
                                  : SetReverb{
                                        .effect = value % 5 != 0 ? &m_banks[below(8)] : nullptr,
                                        .depth = value,
                                        .feedback = value % 128,
                                    };
        case 12:
            return GlideReverb{value, value};
        // A play in a third of the calls.
        case 13:
        case 14:
        case 15:
        case 16:
        case 17:
        case 18:
        case 19:
        case 20:
        case 21:
        case 22:
            return PlaySound{++m_handle, below(4), 0, {.volume = value}};
        case 23:
        case 24:
        case 25:
        case 26:
            return StopSound{recent()};
        case 27:
        case 28:
            return PauseSound{recent(), value % 2 == 0};
        case 29:
            return SetRegister{below(4), static_cast<std::int8_t>(value % 128)};
        case 30:
            return SetMono{value % 2 == 0};
        default:
            return SetSound{
                recent(), static_cast<std::int32_t>(below(32)), {value, value, value, value}
            };
    }
}

// Checks thousands of runs of commands: those kept leave the model as all of them would, from
// whatever state it was in.
void what_is_kept_does_the_same() {
    Asker asker;
    Model all;
    bool same = true;

    // Each run starts from the state the last one left.
    for (int run = 0; run < 3000; ++run) {
        Model kept = all;
        WaitingCommands waiting;

        // A run of up to 150 commands.
        for (int i = 0; i < run % 150; ++i) {
            const Action action = asker.next();

            all.act(action);
            waiting.add({.action = action});
        }

        // Only what was kept.
        for (const Action& action : take_all(waiting)) {
            kept.act(action);
        }

        same = same && kept == all;
    }

    CHECK(same);
}

}  // namespace

int main() {
    a_value_replaces_the_one_that_waits();
    a_stop_is_never_lost();
    a_bank_that_never_got_there_goes_back();
    a_reverb_that_never_got_there_goes_back();
    a_ducker_waits_once();
    a_stream_that_never_got_there_goes_back();
    no_reverb_is_lost();
    what_is_kept_does_the_same();

    return openrac::test::result();
}
