// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// What each grain does (grains.h). A grain that moves the script sets `next` to the grain before the
// one it means, since every grain is followed by a step to the next.

#include "taunter/sequencer/grains.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

#include "taunter/control/loaded_bank.h"

namespace openrac::taunter {
namespace {

using assets::Grain;
using assets::GrainType;
// A control grain's four numbers.
using Numbers = std::array<std::int16_t, 4>;

// A pitch bend's lowest and highest value, over the tone's range.
constexpr std::int32_t kBendDown = -0x8000;
constexpr std::int32_t kBendUp = 0x7FFF;

// ---- Moving in the script ----

// Returns the grain of `type` nearest to `from` in the direction of `step`, 1 or -1, `from` included;
// with `mark`, the one with that number. None when there is none.
std::optional<std::int32_t> find_grain(
    const Script& script,
    GrainType type,
    std::int32_t from,
    std::int32_t step,
    std::optional<std::int16_t> mark = {}
) noexcept {
    const auto count = static_cast<std::int32_t>(script.grains.size());

    // Ends at either end of the script.
    for (std::int32_t n = from; n >= 0 && n < count; n += step) {
        const Grain& grain = script.grains[static_cast<std::size_t>(n)];

        // Of the type, and with the number where one is asked for.
        if (grain.type == type && (!mark || grain.params()[0] == *mark)) {
            return n;
        }
    }

    return std::nullopt;
}

// LoopEnd: back to the loop's start.
void loop_back(Script& script) noexcept {
    // Without one the script goes on.
    if (const auto start = find_grain(script, GrainType::LoopStart, script.next - 1, -1)) {
        script.next = *start - 1;
    }
}

// LoopContinue: out of the loop, past its end.
void leave_loop(Script& script) noexcept {
    // Without one the script goes on.
    if (const auto end = find_grain(script, GrainType::LoopEnd, script.next + 1, 1)) {
        script.next = *end;
    }
}

// GotoMarker and GotoRandomMarker: to the first marker with that number.
void go_to_marker(Script& script, std::int16_t mark) noexcept {
    // Without one the script goes on.
    if (const auto marker = find_grain(script, GrainType::Marker, 0, 1, mark)) {
        script.next = *marker - 1;
    }
}

// WaitForAllVoices: stays at this grain while the script's voices sound. Returns the ticks to wait.
std::int32_t wait_for_voices(Script& script, Library& library) noexcept {
    // They are over: on.
    if (library.voices().of(script.handle) == 0) {
        return 0;
    }

    --script.next;

    return 1;
}

// ---- One of several ----

// Runs option `pick` of `options`, `length` grains each, and skips the others.
void run_option(
    Script& script, std::int32_t pick, std::int32_t options, std::int32_t length
) noexcept {
    script.next += pick * length;
    // The grain that picks counts too.
    script.to_run = static_cast<std::uint32_t>(length + 1);
    script.to_skip = static_cast<std::uint32_t>((options - 1 - pick) * length);
    script.picking = true;
}

// RandPlay: a random one of p[0] options of p[1] grains, and not `last` again, the pick before, which
// the bank remembers for every play of the sound.
void pick_random(Script& script, std::int16_t& last, const Numbers& p, Random& random) noexcept {
    const std::int32_t options = std::max<std::int32_t>(p[0], 1);
    std::int32_t pick = random.next() % options;

    // The next one instead.
    if (pick == last) {
        pick = (pick + 1) % options;
    }

    last = static_cast<std::int16_t>(pick);
    run_option(script, pick, options, p[1]);
}

// PlayCycle: the next of p[0] options of p[1] grains; `turn` is the bank's to remember as well.
void pick_in_turn(Script& script, std::int16_t& turn, const Numbers& p) noexcept {
    const std::int32_t pick = turn;

    turn = static_cast<std::int16_t>(pick + 1 == p[0] ? 0 : pick + 1);
    run_option(script, pick, p[0], p[1]);
}

// ---- Registers and pitch ----

// Returns `value` as a register holds it: held to -128 to 127, not wrapped.
std::int8_t held(std::int32_t value) noexcept {
    return static_cast<std::int8_t>(std::clamp(value, -128, 127));
}

// TestRegister: whether the next grain is skipped. `mode` 0 skips it when `value` is at least
// `against`, 1 when they differ, any other when it is at most that.
bool skips_next(std::int32_t value, std::int32_t mode, std::int32_t against) noexcept {
    // At least.
    if (mode == 0) {
        return value >= against;
    }

    return mode == 1 ? value != against : value <= against;
}

// Sets the script's bend, as if the game had asked for it.
void bend_to(Script& script, Library& library, std::int32_t bend) noexcept {
    // With what it has started.
    library.family().bend(script, bend);
}

// RandPitchBend: a random bend within `percent` of the whole range.
std::int32_t random_bend(std::int32_t percent, Random& random) noexcept {
    // Anywhere from the lowest to the highest, then the share of it, both cut off to whole numbers.
    const std::int32_t anywhere = 0xFFFF * (random.next() % kBendUp) / kBendUp + kBendDown;

    return percent * anywhere / 100;
}

// PitchBend: `amount`, -128 to 127, as a bend.
std::int32_t bend_of(std::int32_t amount) noexcept {
    return amount >= 0 ? kBendUp * amount / 127 : kBendDown * amount / -128;
}

// ---- The grains ----

// Does what a register grain of `type` says with its numbers `p`. Any other does nothing.
void change_register(Script& script, Library& library, GrainType type, const Numbers& p) noexcept {
    // Each has its numbers in an order of its own.
    switch (type) {
        case GrainType::SetRegister:  // register, value
            library.reg(script, p[0]) = static_cast<std::int8_t>(p[1]);
            break;
        case GrainType::SetRegisterRand:  // register, lowest, highest
            library.reg(script, p[0]) = static_cast<std::int8_t>(
                library.random().next() % std::max(p[2] - p[1] + 1, 1) + p[1]
            );
            break;
        case GrainType::IncRegister:  // register
            library.reg(script, p[0]) = held(library.reg(script, p[0]) + 1);
            break;
        case GrainType::DecRegister:  // register
            library.reg(script, p[0]) = held(library.reg(script, p[0]) - 1);
            break;
        case GrainType::AddRegister:  // value, register
            library.reg(script, p[1]) = held(library.reg(script, p[1]) + p[0]);
            break;
        case GrainType::CopyRegister:  // from, to
            library.reg(script, p[1]) = library.reg(script, p[0]);
            break;
        case GrainType::TestRegister:  // register, mode, value
            script.next += skips_next(library.reg(script, p[0]), p[1], p[2]) ? 1 : 0;
            break;
        default:
            break;
    }
}

// Does what a pitch grain of `type` says with its number `amount`. Any other does nothing.
void bend_pitch(Script& script, Library& library, GrainType type, std::int32_t amount) noexcept {
    // A new bend, or one added to what the voices play at now, the waves included.
    switch (type) {
        case GrainType::RandPitchBend:
            bend_to(script, library, random_bend(amount, library.random()));
            break;
        case GrainType::PitchBend:
            bend_to(script, library, bend_of(amount));
            break;
        case GrainType::AddPitchBend:
            bend_to(
                script,
                library,
                std::clamp(script.now.pitch_bend + kBendUp * amount / 127, kBendDown, kBendUp)
            );
            break;
        default:
            break;
    }
}

// Does what the control grain number `at` of the script says. Returns the ticks to wait on top of the
// next grain's own.
std::int32_t control(Script& script, Library& library, std::size_t at) noexcept {
    const Grain& grain = script.grains[at];
    const Numbers p = grain.params();
    std::int16_t& pick = script.bank->picks()[script.sound->first_grain + at];

    // Those that move the script or its voices, and then the others.
    switch (grain.type) {
        case GrainType::LoopEnd:
            loop_back(script);
            break;
        case GrainType::LoopContinue:
            leave_loop(script);
            break;
        case GrainType::GotoMarker:
            go_to_marker(script, p[0]);
            break;
        case GrainType::GotoRandomMarker:  // lowest, highest
            go_to_marker(
                script,
                static_cast<std::int16_t>(
                    library.random().next() % std::max(p[1] - p[0] + 1, 1) + p[0]
                )
            );
            break;
        case GrainType::OnStopMarker:
            // What follows is for a stop (run_stopped_grains): the script ends here.
            script.next = static_cast<std::int32_t>(script.grains.size()) - 1;
            break;
        case GrainType::RandPlay:
            pick_random(script, pick, p, library.random());
            break;
        case GrainType::PlayCycle:
            pick_in_turn(script, pick, p);
            break;
        case GrainType::RandDelay:
            return library.random().next() % std::max(grain.rand_delay_amount(), 1);
        case GrainType::WaitForAllVoices:
            return wait_for_voices(script, library);
        case GrainType::Stop:
            // As the game's own call, once this grain is done.
            script.stop_due = true;
            break;
        case GrainType::KeyOffVoices:
            library.release_voices(script);
            break;
        case GrainType::KillVoices:
            library.mute_voices(script);
            break;
        default:
            // What does nothing, a marker say, passes both.
            bend_pitch(script, library, grain.type, p[0]);
            change_register(script, library, grain.type, p);
            break;
    }

    return 0;
}

// Does what a grain about other sounds says: starts one, stops one, or goes on as one.
void run_family_grain(Script& script, Library& library, const Grain& grain) noexcept {
    const assets::ChildSoundParams params = grain.child_sound();

    // One of another bank is named and not numbered; no disc has any.
    if (params.sound_id < 0) {
        library.unsupported(Unsupported::ChildSound, script);
        return;
    }

    // The three.
    if (grain.type == GrainType::StartChildSound) {
        library.family().start_child(script, params);
    } else if (grain.type == GrainType::StopChildSound) {
        library.family().stop_children(script, params.sound_id);
    } else {
        library.family().become(script, params.sound_id);
    }
}

// Does what grain number `at` of the script says. Returns the ticks to wait on top of the next
// grain's own.
std::int32_t run_grain(Script& script, Library& library, std::size_t at) noexcept {
    const Grain& grain = script.grains[at];

    // The grains with parameters of a form of their own, and those the port does not play.
    switch (grain.type) {
        case GrainType::Tone:
        case GrainType::Tone2:
            library.start_tone(script, grain.tone());
            return 0;
        case GrainType::LfoSettings: {
            const assets::LfoSettings settings = grain.lfo();

            // One of the four, by its lower two bits.
            script.lfos[settings.which & 3] = Lfo(settings, script.own_volume, library.random());
            return 0;
        }
        case GrainType::XrefId:
        case GrainType::XrefNum:
            library.unsupported(Unsupported::BankReference, script);
            return 0;
        case GrainType::StartChildSound:
        case GrainType::StopChildSound:
        case GrainType::Branch:
            run_family_grain(script, library, grain);
            return 0;
        case GrainType::PluginMessage:
            library.unsupported(Unsupported::PluginMessage, script);
            return 0;
        default:
            return control(script, library, at);
    }
}

// Runs the grain the script is at, and moves it on to the next.
void step(Script& script, Library& library) noexcept {
    const std::int32_t wait = run_grain(script, library, static_cast<std::size_t>(script.next));

    // It goes no further.
    if (script.stop_due) {
        return;
    }

    // The last grain of an option leads past the others.
    if (script.picking && --script.to_run == 0) {
        script.next += static_cast<std::int32_t>(script.to_skip);
        script.picking = false;
    }

    ++script.next;

    // Past its last grain, or where a damaged bank leads out of it: the script is over, and its voices
    // sound on.
    if (script.next < 0 || script.next >= static_cast<std::int32_t>(script.grains.size())) {
        script.done = true;
        // One that ends in silence is stopped, so that what is for a stop is heard.
        script.stop_due =
            !script.stopping && script.children == 0 && library.voices().of(script.handle) == 0;
        return;
    }

    script.countdown = script.grains[static_cast<std::size_t>(script.next)].delay + wait;
}

}  // namespace

void run_due_grains(Script& script, Library& library) noexcept {
    // Ends with a grain that waits, or with the script.
    for (int ran = 0; script.countdown <= 0 && !script.done && !script.stop_due; ++ran) {
        // It would never end.
        if (ran == kMostGrainsAtOnce) {
            library.unsupported(Unsupported::EndlessGrains, script);
            library.finish(script);
            return;
        }

        step(script, library);
    }

    // By a grain, or at its end.
    if (script.stop_due) {
        script.stop_due = false;
        library.family().stop(script);
    }
}

bool run_stopped_grains(Script& script, Library& library) noexcept {
    const auto marker = find_grain(script, GrainType::OnStopMarker, 0, 1);

    // Nothing is for a stop.
    if (!marker || *marker + 1 >= static_cast<std::int32_t>(script.grains.size())) {
        return false;
    }

    script.next = *marker + 1;
    script.done = false;

    // All of them now, whatever they say about waiting, as the library does.
    for (int ran = 0; !script.done && !script.stop_due; ++ran) {
        // It would never end.
        if (ran == kMostGrainsAtOnce) {
            library.unsupported(Unsupported::EndlessGrains, script);
            break;
        }

        step(script, library);
    }

    script.stop_due = false;
    script.done = true;

    return true;
}

}  // namespace openrac::taunter
