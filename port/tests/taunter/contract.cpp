// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// What the games get back from the sound engine (openrac/sound_engine.h), call by call: a
// characterisation test that pins today's answers before the engine behind them is rebuilt
// (docs/taunter/PROGRESS.md, T0.10). It uses only the contract, so the same program judges the new
// engine. Expected values are arithmetic on the made-up sounds (tests/taunter/), or today's
// behaviour where a comment says so. tests/sound_engine_test.cpp pins the rest: sounds mixed ahead
// of the device, a stream's time left, paused groups, packs, the reverb's tail and stalls.

#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <span>
#include <vector>

#include "openrac/sound_engine.h"
#include "tests/check.h"
#include "tests/taunter/made_up_sounds.h"

using namespace openrac::test::sounds;

namespace {

// Full volume, and the pan that asks for the sound's own place (989snd's sentinel).
constexpr std::int32_t kFull = 0x400;
constexpr std::int32_t kOwnPan = -1;

// The library's flags for a sound's instance limit: it has one, the quieter copy gives way, the
// older copy gives way.
constexpr std::uint16_t kLimited = 8;
constexpr std::uint16_t kQuieterYields = 0x10;
constexpr std::uint16_t kOlderYields = 0x20;

// The masks of openrac_sound_set_params.
constexpr std::int32_t kSetVolume = 1;
constexpr std::int32_t kSetPan = 2;
constexpr std::int32_t kSetPitch = 8;
constexpr std::int32_t kSetBend = 0x10;

// The flags of openrac_stream_play.
constexpr std::uint32_t kStartPaused = 1;
constexpr std::uint32_t kLoop = 4;

// The volume groups of the games' music and speech.
constexpr std::int32_t kMusic = 1;
constexpr std::int32_t kSpeech = 2;

// The recordings on the disc: level tones, so that a sample says which one plays and how loud.
constexpr std::uint32_t kHighSector = 4;
constexpr std::uint32_t kLowSector = 100;
constexpr std::uint32_t kNoVagSector = 60;
constexpr std::int16_t kHighLevel = 16'000;
constexpr std::int16_t kLowLevel = 4000;
// Each recording's length: half a second, in whole ADPCM frames of 28 samples.
constexpr std::size_t kRecordingFrames = 24'024;

// A block long enough for any fast release or cut to be over: 10 ms.
constexpr std::size_t kShort = 480;
// Longer than the long release of a third of a second, and than a sound that plays once.
constexpr std::size_t kLong = 24'000;

// Plays sound `sound` of `bank` at `volume`, in its own place and at its own pitch.
std::uint32_t play(std::uint32_t bank, std::int32_t sound, std::int32_t volume = kFull) {
    return openrac_sound_play(bank, sound, volume, kOwnPan, 0, 0);
}

// Loads a bank of `sounds` and checks that it was taken.
std::uint32_t load(std::span<const BankSound> sounds) {
    const std::vector<std::uint8_t> file = make_bank(sounds);
    const std::uint32_t bank = openrac_sound_load_bank(file.data(), file.size());

    CHECK(bank != 0);

    return bank;
}

// Lets a cut, a pause or a new volume be over. Each takes 5 ms at most, so that nothing clicks (taunter/dsp/ramp.h).
void after_the_fade() {
    render(240);
}

// True when `value` is within `share` of `expected`.
bool near_to(double value, double expected, double share) {
    return std::abs(value - expected) <= std::abs(expected) * share;
}

// Returns the frames until sound `handle` is over for the game, to a script tick (200 frames); a
// second at most.
std::size_t frames_until_over(std::uint32_t handle) {
    // The library's scripts, which find a sound over, step every 200 frames.
    constexpr std::size_t kStep = 200;
    std::size_t frames = 0;

    // Ends when the sound does, or after a second.
    while (openrac_sound_playing(handle) != 0 && frames < kRate) {
        render(kStep);
        frames += kStep;
    }

    return frames;
}

// Checks that a play the engine cannot serve answers 0, and any other a handle no stream has.
void test_a_play_answers_a_handle_or_zero() {
    const std::array<BankSound, 2> sounds{BankSound{}, BankSound{.silent = true}};
    const std::uint32_t bank = load(sounds);
    const std::uint32_t first = play(bank, 0);
    const std::uint32_t second = play(bank, 0);

    CHECK(first != 0);
    CHECK(second == first + 1);
    CHECK((first & OPENRAC_STREAM_TAG) == 0);
    CHECK(play(bank, 1) == 0);      // no grains
    CHECK(play(bank, 2) == 0);      // no such sound
    CHECK(play(bank, -1) == 0);     // no such sound
    CHECK(play(bank + 1, 0) == 0);  // no such bank
    CHECK(openrac_sound_playing(0) == 0);
    openrac_sound_unload_bank(bank);
}

// Checks a bank file that is cut short or is no bank: refused with handle 0.
void test_a_damaged_bank_is_refused() {
    const std::array<BankSound, 1> sounds{};
    const std::vector<std::uint8_t> file = make_bank(sounds);
    const std::array<std::uint8_t, 64> zeros{};

    CHECK(openrac_sound_load_bank(file.data(), file.size() - 1) == 0);
    CHECK(openrac_sound_load_bank(zeros.data(), zeros.size()) == 0);
    CHECK(openrac_sound_load_bank(file.data(), 4) == 0);
}

// Checks who gives way at an instance limit of one: the older copy, the quieter copy, or the new
// play itself; and that a limit without its flag limits nothing.
void test_an_instance_limit_decides_who_gives_way() {
    const std::array<BankSound, 4> sounds{
        BankSound{.limit = 1, .flags = kLimited},
        BankSound{.limit = 1, .flags = kLimited | kOlderYields},
        BankSound{.limit = 1, .flags = kLimited | kQuieterYields},
        BankSound{.limit = 1},
    };
    const std::uint32_t bank = load(sounds);

    // No copy may give way: the new one does not start.
    CHECK(play(bank, 0) != 0);
    CHECK(play(bank, 0) == 0);

    // The older gives way, whatever its volume.
    const std::uint32_t older = play(bank, 1);
    const std::uint32_t newer = play(bank, 1, kFull / 4);

    CHECK(newer != 0);
    render(kShort);
    CHECK(openrac_sound_playing(older) == 0);
    CHECK(openrac_sound_playing(newer) != 0);

    // The quieter gives way to a louder play, and to no other.
    const std::uint32_t quiet = play(bank, 2, kFull / 2);

    CHECK(play(bank, 2, kFull / 2) == 0);
    const std::uint32_t loud = play(bank, 2);

    CHECK(loud != 0);
    render(kShort);
    CHECK(openrac_sound_playing(quiet) == 0);
    CHECK(play(bank, 2, kFull / 2) == 0);

    // A limit without flag 8 is not one.
    CHECK(play(bank, 3) != 0);
    CHECK(play(bank, 3) != 0);
    openrac_sound_unload_bank(bank);
}

// Checks that a stopped sound plays on for the game until its release ends, and counts for its
// instance limit as long.
void test_a_stopped_sound_plays_until_its_release_ends() {
    const std::array<BankSound, 1> sounds{
        BankSound{.lasts = Lasts::LongRelease, .limit = 1, .flags = kLimited}
    };
    const std::uint32_t bank = load(sounds);
    const std::uint32_t sound = play(bank, 0);

    render(kShort);
    openrac_sound_stop(sound);
    CHECK(openrac_sound_playing(sound) != 0);
    CHECK(peak(render(kShort), 0) > 0.0f);
    CHECK(openrac_sound_playing(sound) != 0);
    CHECK(openrac_sound_set_params(sound, 0, 0, 0, 0, 0) == sound);
    CHECK(play(bank, 0) == 0);

    // The release over, its handle is no sound's any more and the limit has room.
    render(kLong);
    CHECK(openrac_sound_playing(sound) == 0);
    CHECK(openrac_sound_set_params(sound, 0, 0, 0, 0, 0) == 0);
    CHECK(play(bank, 0) != 0);
    openrac_sound_unload_bank(bank);
}

// Checks that stopping every sound, and unloading a bank, end the sounds at once: no release.
void test_a_cut_ends_sounds_at_once() {
    const std::array<BankSound, 1> sounds{BankSound{.lasts = Lasts::LongRelease}};
    const std::uint32_t bank = load(sounds);
    const std::uint32_t kept = load(sounds);
    const std::uint32_t first = play(bank, 0);

    render(kShort);
    openrac_sound_stop_all();
    CHECK(openrac_sound_playing(first) == 0);
    after_the_fade();
    CHECK(peak(render(kShort), 0) == 0.0f);

    // Unloading a bank ends its own sounds and no other bank's.
    const std::uint32_t second = play(bank, 0);
    const std::uint32_t other = play(kept, 0);

    render(kShort);
    openrac_sound_unload_bank(bank);
    CHECK(openrac_sound_playing(second) == 0);
    CHECK(openrac_sound_playing(other) != 0);
    CHECK(play(bank, 0) == 0);
    openrac_sound_unload_bank(kept);
}

// Checks each part of a parameter mask: the volume, the pan, and what the mask leaves alone.
void test_the_parameter_mask_sets_only_its_parts() {
    const std::array<BankSound, 1> sounds{};
    const std::uint32_t bank = load(sounds);
    const std::uint32_t sound = play(bank, 0);

    render(kShort);
    const float full = peak(render(kShort), 0);

    CHECK(full > 0.0f);
    // An empty mask changes nothing, whatever the values.
    CHECK(openrac_sound_set_params(sound, 0, 0, 90, 0, 0) == sound);
    CHECK(peak(render(kShort), 0) == full);
    // The volume alone, on both sides still. Half of 1024 is 63 of the library's 127 steps, and the
    // library squares a sound's volume with its group's.
    constexpr double kHalf = 63.0 / 127.0;

    CHECK(openrac_sound_set_params(sound, kSetVolume, kFull / 2, 90, 0, 0) == sound);
    after_the_fade();
    const std::vector<float> half = render(kShort);

    CHECK(near_to(peak(half, 0), full * kHalf * kHalf, 0.001));
    CHECK(peak(half, 0) == peak(half, 1));
    // The pan alone: 90 degrees is all on the right, at the volume it had.
    CHECK(openrac_sound_set_params(sound, kSetPan, kFull, 90, 0, 0) == sound);
    after_the_fade();
    const std::vector<float> right = render(kShort);

    CHECK(peak(right, 0) == 0.0f);
    CHECK(peak(right, 1) > peak(half, 1));
    CHECK(openrac_sound_set_params(0, kSetVolume, kFull, 0, 0, 0) == 0);
    openrac_sound_unload_bank(bank);
}

// Checks that pitch and bend change how long a sound that plays once lasts: an octave halves it,
// a full bend of the tone's two semitones divides it by 2^(2/12).
void test_pitch_and_bend_change_a_sounds_length() {
    const std::array<BankSound, 1> sounds{BankSound{.lasts = Lasts::Once}};
    const std::uint32_t bank = load(sounds);
    // An octave in 1/128 semitones, and the largest bend.
    constexpr std::int32_t kOctave = 12 * 128;
    constexpr std::int32_t kFullBend = 0x7FFF;
    // The wait is known to two script ticks of 200 frames, a share of the shortest length here.
    constexpr double kTickShare = 2.0 * 200 / (kOnceFrames / 2.0);
    const auto once = static_cast<double>(kOnceFrames);

    CHECK(near_to(static_cast<double>(frames_until_over(play(bank, 0))), once, kTickShare));
    const std::uint32_t high = openrac_sound_play(bank, 0, kFull, kOwnPan, kOctave, 0);

    CHECK(near_to(static_cast<double>(frames_until_over(high)), once / 2, kTickShare));
    const std::uint32_t raised = play(bank, 0);

    CHECK(openrac_sound_set_params(raised, kSetPitch, 0, 0, kOctave, 0) == raised);
    CHECK(near_to(static_cast<double>(frames_until_over(raised)), once / 2, kTickShare));
    const std::uint32_t bent = play(bank, 0);
    const double bent_frames = once / std::exp2(2.0 / 12.0);

    CHECK(openrac_sound_set_params(bent, kSetBend, 0, 0, 0, kFullBend) == bent);
    CHECK(near_to(static_cast<double>(frames_until_over(bent)), bent_frames, 0.08));
    openrac_sound_unload_bank(bank);
}

// Checks that a group's master volume is squared, for sounds and streams alike, and that a group
// out of range is ignored for a master volume and held to the last for a stream.
void test_a_master_volume_is_squared() {
    const std::array<BankSound, 1> sounds{BankSound{.group = 3}};
    const std::uint32_t bank = load(sounds);

    CHECK(play(bank, 0) != 0);
    render(kShort);
    const float full = peak(render(kShort), 0);

    openrac_sound_set_master_volume(3, kFull / 2);
    after_the_fade();
    CHECK(near_to(peak(render(kShort), 0), full / 4, 0.02));
    openrac_sound_set_master_volume(3, kFull);
    openrac_sound_set_master_volume(-1, 0);
    openrac_sound_set_master_volume(16, 0);
    CHECK(peak(render(kShort), 0) == full);
    openrac_sound_unload_bank(bank);

    // A stream asked for in group 99 plays in the last, 15.
    const std::uint32_t stream = openrac_stream_play(kHighSector, kFull, 99, 0, kLoop);

    render(kShort);
    const float loud = peak(render(kShort), 0);

    CHECK(near_to(loud, kHighLevel / 32768.0, 0.05));
    openrac_sound_set_master_volume(15, kFull / 2);
    after_the_fade();
    CHECK(near_to(peak(render(kShort), 0), loud / 4, 0.02));
    openrac_sound_set_master_volume(15, kFull);
    openrac_stream_stop(stream);
}

// Checks that a paused group's sounds hold their place, silent, and still play for the game.
void test_a_paused_group_holds_its_sounds() {
    const std::array<BankSound, 1> sounds{BankSound{.lasts = Lasts::Once, .group = 3}};
    const std::uint32_t bank = load(sounds);
    const std::uint32_t sound = play(bank, 0);

    render(kShort);
    openrac_sound_pause_groups(1u << 3);
    after_the_fade();
    CHECK(peak(render(kLong), 0) == 0.0f);
    CHECK(openrac_sound_playing(sound) != 0);
    openrac_sound_continue_groups(1u << 3);
    CHECK(peak(render(kShort), 0) > 0.0f);
    render(kLong);
    CHECK(openrac_sound_playing(sound) == 0);
    openrac_sound_unload_bank(bank);
}

// Checks the batch's commands: a play and a parameter change answer as the calls do, a request cut
// short does nothing, and a command the port does not take answers 0.
void test_the_batchs_commands_answer_as_the_calls() {
    const std::array<BankSound, 1> sounds{};
    const std::uint32_t bank = load(sounds);

    const std::array<std::int32_t, 6> request{
        static_cast<std::int32_t>(bank), 0, kFull, kOwnPan, 0, 0
    };
    // One word short of the six a request holds.
    constexpr std::uint32_t kCutShort = 20;

    const std::uint32_t sound =
        openrac_sound_command(OPENRAC_SND_PLAY_VOL_PAN_PMPB, request.data(), sizeof request);

    CHECK(sound != 0 && openrac_sound_playing(sound) != 0);
    CHECK(openrac_sound_command(OPENRAC_SND_PLAY_VOL_PAN_PMPB, request.data(), kCutShort) == 0);
    render(kShort);
    const std::array<std::int32_t, 6> mute{
        static_cast<std::int32_t>(sound), kSetVolume, 0, 0, 0, 0
    };

    CHECK(openrac_sound_command(OPENRAC_SND_SET_SOUND_PARAMS, mute.data(), kCutShort) == 0);
    CHECK(peak(render(kShort), 0) > 0.0f);
    CHECK(openrac_sound_command(OPENRAC_SND_SET_SOUND_PARAMS, mute.data(), sizeof mute) == sound);
    after_the_fade();
    CHECK(peak(render(kShort), 0) == 0.0f);

    // Every other number up to a byte's is unknown to the port today.
    for (std::uint32_t command = 0; command < 0x100; ++command) {
        // The three it takes are checked above and in tests/sound_engine_test.cpp.
        if (command == OPENRAC_SND_PLAY_VOL_PAN_PMPB || command == OPENRAC_SND_SET_SOUND_PARAMS
            || command == OPENRAC_SND_SET_REVERB_EX) {
            continue;
        }

        CHECK(openrac_sound_command(command, request.data(), sizeof request) == 0);
    }

    openrac_sound_unload_bank(bank);
}

// Checks a recording the game starts paused: ready before it plays, still until it is let go.
void test_a_recording_started_paused_waits() {
    const std::uint32_t stream = openrac_stream_play(kHighSector, kFull, kSpeech, 0, kStartPaused);
    constexpr std::int32_t kWholeMs = kRecordingFrames * 1000 / kRate;

    CHECK((stream & 0xFF000000u) == OPENRAC_STREAM_TAG);
    CHECK(openrac_stream_live(stream) != 0);
    CHECK(openrac_stream_buffered(stream) != 0);
    CHECK(peak(render(kShort), 0) == 0.0f);
    CHECK(openrac_stream_remaining_ms(stream) == kWholeMs);
    openrac_stream_pause(stream, 0);
    CHECK(near_to(peak(render(kShort), 0), kHighLevel / 32768.0, 0.05));
    CHECK(openrac_stream_remaining_ms(stream) == kWholeMs - 10);  // kShort is 10 ms

    // A stream takes the volume of a sound's parameters, and answers its handle.
    CHECK(openrac_sound_set_params(stream, kSetVolume, 0, 0, 0, 0) == stream);
    after_the_fade();
    CHECK(peak(render(kShort), 0) == 0.0f);
    openrac_stream_set_volume(stream, kFull);
    CHECK(peak(render(kShort), 0) > 0.0f);
    render(kLong);
    CHECK(openrac_stream_live(stream) == 0);
    CHECK(openrac_stream_buffered(stream) == 0);
    CHECK(openrac_stream_remaining_ms(stream) == 0);
}

// Checks recordings that are not there: sector 0 answers 0; a sector with no recording is never
// ready and has a minute left, so that the game sees it playing, until the mix finds it failed.
void test_a_missing_recording_is_never_ready() {
    CHECK(openrac_stream_play(0, kFull, kMusic, 0, 0) == 0);
    const std::uint32_t missing = openrac_stream_play(kNoVagSector, kFull, kMusic, 0, 0);

    CHECK(missing != 0);
    CHECK(openrac_stream_buffered(missing) == 0);
    CHECK(openrac_stream_remaining_ms(missing) == 60'000);
    CHECK(openrac_stream_live(missing) != 0);
    render(kShort);
    CHECK(openrac_stream_live(missing) == 0);
}

// Checks a recording queued on a looping one: the loop ends its pass, the second follows with no
// gap, and either handle names the pair.
void test_a_queued_recording_follows_without_a_gap() {
    const std::uint32_t first = openrac_stream_play(kHighSector, kFull, kMusic, 0, kLoop);

    // Past its end the loop plays on.
    render(kRecordingFrames + kShort);
    CHECK(openrac_stream_live(first) != 0);
    const std::uint32_t second = openrac_stream_play(kLowSector, kFull, kMusic, first, 0);

    CHECK(second != first && openrac_stream_live(second) != 0);
    CHECK(openrac_stream_remaining_ms(first) == openrac_stream_remaining_ms(second));

    // From before the loop's end to after the second's start: the low recording's level is the
    // least there is, and half of it leaves room for the ADPCM's error.
    render(kRecordingFrames - 2 * kShort);
    const std::vector<float> join = render(2 * kShort);
    constexpr float kLeast = kLowLevel / 32768.0f * 0.5f;
    std::size_t quiet = 0;

    // Every sample of both sides.
    for (const float sample : join) {
        // A sample below any the recordings hold is a gap.
        if (sample < kLeast) {
            ++quiet;
        }
    }

    CHECK(quiet == 0);
    CHECK(join.front() > join.back() * 2);
    // Stopping either stops the pair.
    openrac_stream_stop(first);
    CHECK(openrac_stream_live(second) == 0);
}

// Checks what the port's own logs are told of the streams: their handles, group and rate, and how
// much of them has been heard.
void test_the_streams_say_how_far_they_are_heard() {
    std::array<openrac_stream_state, 4> states{};
    const auto room = static_cast<int>(states.size());

    CHECK(openrac_stream_states(states.data(), room) == 0);
    const std::uint32_t music = openrac_stream_play(kHighSector, kFull, kMusic, 0, kLoop);
    const std::uint32_t speech = openrac_stream_play(kLowSector, kFull, kSpeech, 0, kStartPaused);

    render(kShort);
    CHECK(openrac_stream_states(states.data(), 1) == 1);
    CHECK(openrac_stream_states(states.data(), room) == 2);
    CHECK(states[0].handle == music && states[0].newest == music);
    CHECK(states[0].group == kMusic && states[0].rate == kRate);
    CHECK(states[0].paused == 0 && states[0].heard == kShort);
    CHECK(states[1].handle == speech && states[1].group == kSpeech);
    CHECK(states[1].paused != 0 && states[1].heard == 0);

    // A recording queued on the music: the same stream, with a newest handle of its own.
    const std::uint32_t queued = openrac_stream_play(kLowSector, kFull, kMusic, music, 0);

    openrac_stream_states(states.data(), room);
    CHECK(states[0].handle == music && states[0].newest == queued);
    openrac_stream_stop(0);
}

// Checks music in two mono files: the first sector is the right side, the second the left.
void test_a_stereo_pair_is_right_then_left() {
    const std::uint32_t pair =
        openrac_stream_play_stereo(kHighSector, kLowSector, kFull, kMusic, 0, 0);

    render(kShort);
    const std::vector<float> mix = render(kShort);

    CHECK(near_to(peak(mix, 0), kLowLevel / 32768.0, 0.1));
    CHECK(near_to(peak(mix, 1), kHighLevel / 32768.0, 0.05));
    openrac_stream_stop(pair);
}

// Checks that held music stays at its sample, answers for any music asked for meanwhile, and is not
// stopped by the game; speech is not held.
void test_held_music_stays_at_its_sample() {
    const std::uint32_t music = openrac_stream_play(kHighSector, kFull, kMusic, 0, 0);
    const std::uint32_t speech = openrac_stream_play(kLowSector, kFull, kSpeech, 0, 0);

    render(kShort);
    const std::int32_t left = openrac_stream_remaining_ms(music);

    openrac_music_hold(1);
    after_the_fade();
    CHECK(near_to(peak(render(kShort), 0), kLowLevel / 32768.0, 0.1));
    CHECK(openrac_stream_remaining_ms(music) == left);
    CHECK(openrac_stream_remaining_ms(speech) == left - 15);  // the fade's 5 ms, and kShort is 10
    CHECK(openrac_stream_play(kLowSector, kFull, kMusic, 0, 0) == music);
    openrac_stream_stop(music);
    openrac_stream_stop(0);
    CHECK(openrac_stream_live(music) != 0);
    CHECK(openrac_stream_live(speech) == 0);
    openrac_music_hold(0);
    render(kShort);
    CHECK(openrac_stream_remaining_ms(music) == left - 10);
    openrac_stream_stop(0);
    CHECK(openrac_stream_live(music) == 0);
}

// Checks what the mods' sounds refuse, one voice's life, and that group 0's squared volume rules
// them.
void test_a_mod_sound_plays_at_group_0s_volume() {
    const std::vector<std::int16_t> level(kShort, kLowLevel);
    const int sound = openrac_sound_mod_add(level.data(), level.size(), 1, kRate);

    CHECK(sound >= 0);
    CHECK(openrac_sound_mod_add(nullptr, 1, 1, kRate) == -1);
    CHECK(openrac_sound_mod_add(level.data(), 0, 1, kRate) == -1);
    CHECK(openrac_sound_mod_add(level.data(), 1, 3, kRate) == -1);
    CHECK(openrac_sound_mod_add(level.data(), 1, 1, 0) == -1);
    CHECK(openrac_sound_mod_play(sound + 1, 1.0f, 1.0f, 0) == 0);
    CHECK(openrac_sound_mod_play(-1, 1.0f, 1.0f, 0) == 0);

    // A volume below 0 only asks whether the voice still plays.
    after_the_fade();
    const std::uint32_t once = openrac_sound_mod_play(sound, 1.0f, 1.0f, 0);

    openrac_sound_set_master_volume(0, kFull / 2);
    // Past its first frames, where a filter that reads ahead goes over a step.
    render(64);
    CHECK(near_to(peak(render(kShort / 2), 0), kLowLevel / 32768.0 / 4, 0.001));
    openrac_sound_set_master_volume(0, kFull);
    CHECK(openrac_sound_mod_set(once, -1.0f, 0.0f) == 1);
    render(kShort);
    CHECK(openrac_sound_mod_set(once, -1.0f, 0.0f) == 0);
}

// Checks that the mods have sixteen voices and no more, and that each stops at the mod's word.
void test_the_mods_have_sixteen_voices() {
    const std::vector<std::int16_t> level(kShort, kLowLevel);
    const int sound = openrac_sound_mod_add(level.data(), level.size(), 1, kRate);
    std::array<std::uint32_t, 16> voices{};

    // Sixteen looped voices, each with a handle.
    for (std::uint32_t& voice : voices) {
        voice = openrac_sound_mod_play(sound, 0.01f, 1.0f, 1);
        CHECK(voice != 0);
    }

    CHECK(openrac_sound_mod_play(sound, 1.0f, 1.0f, 1) == 0);
    render(kLong);

    // Looped, all still play long past the sound's length.
    for (const std::uint32_t voice : voices) {
        CHECK(openrac_sound_mod_set(voice, -1.0f, 0.0f) == 1);
        openrac_sound_mod_stop(voice);
        CHECK(openrac_sound_mod_set(voice, -1.0f, 0.0f) == 0);
    }

    after_the_fade();
}

// Checks that while the port's menu holds the game nothing moves on, and that the silence is told.
void test_a_hold_stops_everything_where_it_is() {
    const std::array<BankSound, 1> sounds{BankSound{.lasts = Lasts::Once}};
    const std::uint32_t bank = load(sounds);
    const std::uint32_t sound = play(bank, 0);
    const std::uint32_t stream = openrac_stream_play(kHighSector, kFull, kSpeech, 0, 0);
    // kLong frames at 48 kHz, in nanoseconds.
    constexpr std::int64_t kLongNs = std::int64_t{kLong} * 1'000'000'000 / kRate;

    openrac_sound_take_held_ns();
    openrac_sound_hold(1);
    CHECK(peak(render(kLong), 0) == 0.0f);
    CHECK(openrac_sound_playing(sound) != 0);
    CHECK(openrac_stream_remaining_ms(stream) == kRecordingFrames * 1000 / kRate);
    openrac_sound_hold(0);
    CHECK(openrac_sound_take_held_ns() == kLongNs);
    CHECK(openrac_sound_take_held_ns() == 0);
    CHECK(peak(render(kShort), 0) > 0.0f);
    openrac_stream_stop(stream);
    openrac_sound_unload_bank(bank);
}

// Checks a snapshot's form, which old save states hold: its size, its tag and its version.
void test_a_snapshot_keeps_its_form() {
    std::vector<std::uint8_t> snapshot(openrac_sound_snapshot_size());

    CHECK(snapshot.size() == std::size_t{8} * 1024 * 1024);
    CHECK(openrac_sound_snapshot_save(snapshot.data(), snapshot.size() - 1) == -1);
    CHECK(openrac_sound_snapshot_save(snapshot.data(), snapshot.size()) == 0);
    CHECK(std::memcmp(snapshot.data(), "ORACSND1", 8) == 0);
    std::uint32_t version = 0;

    // The version is the word after the 8-byte tag.
    std::memcpy(&version, snapshot.data() + 8, sizeof version);
    CHECK(version == 1);
}

// Checks what a snapshot brings back (the banks, the handles' count, the volumes) and ends (the
// streams), and that a damaged one changes nothing.
void test_a_snapshot_brings_the_banks_back() {
    const std::array<BankSound, 1> sounds{};
    const std::uint32_t bank = load(sounds);
    std::vector<std::uint8_t> snapshot(openrac_sound_snapshot_size());

    openrac_sound_set_master_volume(kMusic, kFull / 2);
    CHECK(openrac_sound_snapshot_save(snapshot.data(), snapshot.size()) == 0);

    // After the snapshot: a sound more, another volume, the bank gone, a recording playing.
    const std::uint32_t next = play(bank, 0);

    openrac_sound_set_master_volume(kMusic, kFull);
    openrac_sound_unload_bank(bank);
    const std::uint32_t stream = openrac_stream_play(kHighSector, kFull, kMusic, 0, 0);
    std::vector<std::uint8_t> damaged = snapshot;

    damaged[0] ^= 0xFF;
    CHECK(openrac_sound_snapshot_load(damaged.data(), damaged.size()) == -1);
    CHECK(openrac_sound_snapshot_load(snapshot.data(), snapshot.size() - 1) == -1);
    CHECK(openrac_stream_live(stream) != 0);
    CHECK(openrac_sound_snapshot_load(snapshot.data(), snapshot.size()) == 0);
    CHECK(openrac_stream_live(stream) == 0);
    CHECK(play(bank, 0) == next);
    openrac_sound_stop_all();
    const std::uint32_t music = openrac_stream_play(kHighSector, kFull, kMusic, 0, 0);

    // Half the group's volume, squared.
    render(kShort);
    CHECK(near_to(peak(render(kShort), 0), kHighLevel / 32768.0 / 4, 0.05));
    openrac_stream_stop(music);
    openrac_sound_set_master_volume(kMusic, kFull);
    openrac_sound_unload_bank(bank);
}

// Checks the player's settings of the sound: each kind is turned down over the game's own volume.
void test_the_players_volumes() {
    const std::array<BankSound, 1> sounds{BankSound{}};
    const std::uint32_t bank = load(sounds);
    const openrac_sound_settings half{
        .effects = 0.5f,
        .music = 1.0f,
        .speech = 1.0f,
        .original_filter = 0,
        .movies = 1.0f,
        .menu = 1.0f,
        .chat = 1.0f,
        .output = OPENRAC_SOUND_STEREO,
        .effects_on = 0,
    };
    const openrac_sound_settings whole{
        .effects = 1.0f,
        .music = 1.0f,
        .speech = 1.0f,
        .original_filter = 0,
        .movies = 1.0f,
        .menu = 1.0f,
        .chat = 1.0f,
        .output = OPENRAC_SOUND_STEREO,
        .effects_on = 0,
    };

    openrac_sound_stop_all();
    openrac_stream_stop(0);
    // The settings name the filter too, so both are measured with it.
    openrac_sound_apply_settings(&whole);
    after_the_fade();
    CHECK(play(bank, 0) != 0);
    render(kShort);
    const float full = peak(render(kShort), 0);

    openrac_sound_apply_settings(&half);
    after_the_fade();
    CHECK(near_to(peak(render(kShort), 0), full / 2, 0.02));
    openrac_sound_apply_settings(&whole);
    after_the_fade();
    CHECK(near_to(peak(render(kShort), 0), full, 0.02));
    openrac_sound_unload_bank(bank);
}

}  // namespace

// Checks the contract call by call on one made-up disc.
// NOLINTNEXTLINE(bugprone-exception-escape): a test; an exception ends it, and ctest counts a failure
int main() {
    const std::array<Recording, 2> recordings{
        Recording{kHighSector, kRate, std::vector<std::int16_t>(kRecordingFrames, kHighLevel)},
        Recording{kLowSector, kRate, std::vector<std::int16_t>(kRecordingFrames, kLowLevel)},
    };
    const TemporaryDisc disc(recordings);

    CHECK(disc.written());
    // Recordings are read before play returns, so every run is the same.
    openrac_stream_read_at_once(1);
    test_a_play_answers_a_handle_or_zero();
    test_a_damaged_bank_is_refused();
    test_an_instance_limit_decides_who_gives_way();
    test_a_stopped_sound_plays_until_its_release_ends();
    test_a_cut_ends_sounds_at_once();
    test_the_parameter_mask_sets_only_its_parts();
    test_pitch_and_bend_change_a_sounds_length();
    test_a_master_volume_is_squared();
    test_a_paused_group_holds_its_sounds();
    test_the_batchs_commands_answer_as_the_calls();
    test_a_recording_started_paused_waits();
    test_a_missing_recording_is_never_ready();
    test_a_queued_recording_follows_without_a_gap();
    test_the_streams_say_how_far_they_are_heard();
    test_a_stereo_pair_is_right_then_left();
    test_held_music_stays_at_its_sample();
    test_a_mod_sound_plays_at_group_0s_volume();
    test_the_players_volumes();
    test_the_mods_have_sixteen_voices();
    test_a_hold_stops_everything_where_it_is();
    test_a_snapshot_keeps_its_form();
    test_a_snapshot_brings_the_banks_back();

    return openrac::test::result();
}
