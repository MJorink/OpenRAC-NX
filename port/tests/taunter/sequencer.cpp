// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The sequencer (taunter/sequencer/) on made-up banks of random scripts with every kind of grain, played as games do
// it: every answer is held to the last bit, and the mix by how loud it is (record.h).

#include <algorithm>
#include <array>
#include <cstdint>
#include <memory>
#include <random>
#include <vector>

#include "tests/check.h"
#include "tests/taunter/bank_player.h"
#include "tests/taunter/made_up_sounds.h"
#include "tests/taunter/realtime_guard.h"

using namespace openrac;
using assets::Grain;
using assets::GrainType;
using test::BankPlayer;
using test::Record;
using test::Tally;
using test::sounds::control_grain;
using test::sounds::ScriptSound;

namespace {

// The grains of a script but tones and waves, with the rare ones as often as any other.
constexpr std::array kControls{
    GrainType::Null,
    GrainType::XrefId,
    GrainType::XrefNum,
    GrainType::StartChildSound,
    GrainType::StopChildSound,
    GrainType::PluginMessage,
    GrainType::Branch,
    GrainType::ControlNull,
    GrainType::LoopStart,
    GrainType::LoopEnd,
    GrainType::LoopContinue,
    GrainType::Stop,
    GrainType::RandPlay,
    GrainType::RandDelay,
    GrainType::RandPitchBend,
    GrainType::PitchBend,
    GrainType::AddPitchBend,
    GrainType::SetRegister,
    GrainType::SetRegisterRand,
    GrainType::IncRegister,
    GrainType::DecRegister,
    GrainType::TestRegister,
    GrainType::Marker,
    GrainType::GotoMarker,
    GrainType::GotoRandomMarker,
    GrainType::WaitForAllVoices,
    GrainType::PlayCycle,
    GrainType::AddRegister,
    GrainType::KeyOffVoices,
    GrainType::KillVoices,
    GrainType::OnStopMarker,
    GrainType::CopyRegister,
};

// Makes scripts up, the same ones every run.
class ScriptMaker {
public:
    // Returns a bank file of `sounds` random sounds.
    std::vector<std::uint8_t> bank(int sounds);

private:
    // Returns a number from `lowest` to `highest`.
    int from(int lowest, int highest) {
        return lowest + static_cast<int>(m_random() % static_cast<unsigned>(highest - lowest + 1));
    }

    // Returns one of the grains a script is made of.
    Grain grain();
    // Returns a tone with any setting there is.
    Grain tone(std::int32_t delay);
    // Returns a wave of any shape on any target, one there is not included.
    Grain wave(std::int32_t delay);
    // Returns a control grain with numbers that mean something to it.
    Grain control(std::int32_t delay);

    std::mt19937 m_random{7};  // The same scripts every run.
};

Grain ScriptMaker::tone(std::int32_t delay) {
    // Volumes and pans below 0 name registers and random numbers.
    const std::array<std::uint16_t, 8> flags{
        0, 0, 0, 0, 0, 1, assets::kToneNoise, assets::kToneReverbOnly
    };
    // Fast, slow and falling envelopes, some of which end by themselves.
    const std::array<std::uint16_t, 5> ends{0x1FC0, 0x1FCD, 0x4E40, 0xCA00, 0x5FC8};
    Grain grain = test::sounds::tone_grain(
        {
            .priority = static_cast<std::int8_t>(from(0, 127)),
            .volume = static_cast<std::int8_t>(from(-40, 127)),
            .center_note = static_cast<std::int8_t>(from(0, 3) == 0 ? from(40, 80) : -from(40, 80)),
            .center_fine = static_cast<std::int8_t>(from(-128, 127)),
            .pan = static_cast<std::int16_t>(from(-40, 720)),
            .bend_down = static_cast<std::int8_t>(from(0, 24)),
            .bend_up = static_cast<std::int8_t>(from(0, 24)),
            .adsr1 = static_cast<std::uint16_t>(from(0, 1) == 0 ? 0x000F : from(0, 0x7FFF)),
            .adsr2 = ends[static_cast<std::size_t>(from(0, 4))],
            .flags = flags[static_cast<std::size_t>(from(0, 7))],
            .sample_offset =
                from(0, 1) == 0 ? test::sounds::kLoopingSample : test::sounds::kOnceSample,
        },
        delay
    );

    // The second kind of tone does the same.
    grain.type = from(0, 5) == 0 ? GrainType::Tone2 : GrainType::Tone;

    return grain;
}

Grain ScriptMaker::wave(std::int32_t delay) {
    return test::sounds::wave_grain(
        {
            .which = static_cast<std::uint8_t>(from(0, 5)),
            .target = static_cast<std::uint8_t>(from(0, 5)),
            .shape = static_cast<std::uint8_t>(from(0, 6)),
            .duty_cycle = static_cast<std::uint16_t>(from(0, 2047)),
            .depth = static_cast<std::uint16_t>(from(0, 1024)),
            .flags = static_cast<std::uint16_t>(from(0, 3)),
            .start_offset = static_cast<std::uint16_t>(from(0, 2047)),
            .step_size = static_cast<std::uint32_t>(from(0, 200 << 16)),
        },
        delay
    );
}

Grain ScriptMaker::control(std::int32_t delay) {
    const GrainType type = kControls[static_cast<std::size_t>(from(0, std::ssize(kControls) - 1))];
    const auto number = [this](int lowest, int highest) {
        return static_cast<std::int16_t>(from(lowest, highest));
    };

    // Each kind's numbers; those of the others say nothing.
    switch (type) {
        case GrainType::RandPlay:
        case GrainType::PlayCycle:  // options, grains each
            return control_grain(type, {number(1, 4), number(0, 3)}, delay);
        case GrainType::RandDelay:  // ticks, a 32-bit number
            return control_grain(type, {number(0, 60)}, delay);
        case GrainType::RandPitchBend:  // percent
            return control_grain(type, {number(0, 100)}, delay);
        case GrainType::Marker:
        case GrainType::GotoMarker:
            return control_grain(type, {number(0, 3)}, delay);
        case GrainType::GotoRandomMarker:  // lowest, highest
            return control_grain(type, {number(0, 1), number(0, 3)}, delay);
        case GrainType::SetRegister:
        case GrainType::CopyRegister:
        case GrainType::IncRegister:
        case GrainType::DecRegister:  // register, value or register
            return control_grain(type, {number(-6, 4), number(-6, 127)}, delay);
        case GrainType::AddRegister:  // value, register
            return control_grain(type, {number(-100, 100), number(-6, 4)}, delay);
        case GrainType::SetRegisterRand:  // register, lowest, highest
            return control_grain(type, {number(-6, 4), number(-20, 60), number(50, 127)}, delay);
        case GrainType::TestRegister:  // register, mode, value
            return control_grain(type, {number(-6, 4), number(0, 2), number(-20, 100)}, delay);
        default:
            return control_grain(type, {number(-128, 127)}, delay);
    }
}

Grain ScriptMaker::grain() {
    // Often none; and a wait before any that can lead back: a loop without one is cut short.
    const std::int32_t delay = from(0, 2) == 0 ? from(1, 40) : 0;
    const int kind = from(0, 9);

    // A script is mostly tones.
    if (kind < 4) {
        return tone(delay);
    }

    if (kind < 5) {
        return wave(delay);
    }

    Grain made = control(delay);

    // Those that lead back.
    if (made.type == GrainType::LoopEnd || made.type == GrainType::GotoMarker
        || made.type == GrainType::GotoRandomMarker) {
        made.delay = std::max(made.delay, 1);
    }

    return made;
}

std::vector<std::uint8_t> ScriptMaker::bank(int sounds) {
    std::vector<ScriptSound> made(static_cast<std::size_t>(sounds));

    // Each with settings and a script of its own.
    for (ScriptSound& sound : made) {
        sound.volume = static_cast<std::uint8_t>(from(30, 127));
        sound.group = static_cast<std::int8_t>(from(0, 17));  // two there are not
        sound.pan = static_cast<std::int16_t>(from(0, 359));

        // From one grain to a long script.
        for (int n = from(1, 30); n > 0; --n) {
            sound.grains.push_back(grain());
        }
    }

    return test::sounds::make_script_bank(made);
}

// Checks 40 banks of 24 random sounds, each alone and changed as it plays, and in crowds that take
// each other's voices.
void every_script_sounds_as_it_did() {
    ScriptMaker maker;
    Tally total;
    Record record;

    for (int n = 0; n < 40; ++n) {
        // Large, so on the heap.
        const auto player = std::make_unique<BankPlayer>(maker.bank(24), record);

        player->play_each_alone();
        player->play_crowds();
        total.add(player->tally());

        // Ten banks a part.
        if (n % 10 == 9) {
            record.part();
        }
    }

    CHECK(record.is(0x7C87'0FF8'2754'5ED7, {0.025193, 0.018845, 0.026392, 0.049586}));
    // The banks had it all: every kind of grain, all voices taken, most of the sounds heard, and
    // something of each kind the port leaves out.
    CHECK(total.grains.size() == kControls.size() + 3);
    CHECK(total.most_voices == taunter::kGameVoices);
    CHECK(total.silent < total.sounds / 2);

    for (const auto& [kind, count] : total.left_out) {
        CHECK(count > 0 || kind == "endless grains");
    }

    // And the mixer thread has not used the heap for any of it.
}

}  // namespace

// NOLINTNEXTLINE(bugprone-exception-escape): a test; an exception ends it, and ctest counts a failure
int main() {
    every_script_sounds_as_it_did();

    return test::result();
}
