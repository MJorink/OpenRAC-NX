// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Made-up sounds for measuring and testing the game's sound engine (openrac/sound_engine.h)
// without a game, a disc or a device: tones, bank files, and a disc folder with recordings, as the
// extractor writes one. The audio bench and the tests under tests/taunter/ share them.
//
// The program that links this gives the engine its disc through TemporaryDisc: the engine opens
// one disc in its life, so a program makes one TemporaryDisc and keeps it to its end.

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <vector>

#include "taunter/formats/sound_bank.h"

namespace openrac::test::sounds {

// The output's rate in frames a second.
inline constexpr std::uint32_t kRate = 48'000;

// ---- Samples ----

// Returns `frames` samples of a sine of `hertz` at `rate`, `level` (1 is full scale) at its peak.
std::vector<std::int16_t> sine(double hertz, std::uint32_t rate, std::size_t frames, double level);

// Returns a mono 16-bit WAV file of `samples` at `rate`, as a sound pack has them.
std::vector<std::uint8_t> make_wav(std::uint32_t rate, std::span<const std::int16_t> samples);

// ---- Banks ----

// How long a sound of a made-up bank lasts.
enum class Lasts : std::uint8_t {
    UntilStopped,  // Its sample loops; its release is the fastest there is.
    LongRelease,   // Its sample loops; its release takes about a third of a second.
    Once,          // Its sample plays once, kOnceFrames long.
};

// The length of a sound that plays once, in frames at its own speed.
inline constexpr std::size_t kOnceFrames = 5600;

// One sound of a made-up bank: its header fields and its one tone.
struct BankSound {
    Lasts lasts = Lasts::UntilStopped;  // How its tone ends.
    std::uint8_t group = 0;             // The volume group it plays in.
    std::uint8_t limit = 0;             // How many copies may play at once; 0 for no limit.
    std::uint16_t flags = 0;            // The library's flags: 8, 0x10 and 0x20 rule the limit.
    bool reverb = false;                // True when its tone feeds the reverb.
    bool silent = false;                // True for a sound with no grains, which plays nothing.
};

// Returns a bank file of `sounds`, each a loud tone at the console's rate, one grain a sound.
std::vector<std::uint8_t> make_bank(std::span<const BankSound> sounds);

// A sound of a made-up bank with a script of its own.
struct ScriptSound {
    std::vector<assets::Grain> grains;  // Its script, 255 grains at most.
    std::uint8_t volume = 127;          // Its own volume.
    std::int8_t group = 0;              // The volume group it plays in.
    std::int16_t pan = 0;               // Its own pan, in degrees.
    std::uint8_t limit = 0;             // How many copies may play at once; 0 for no limit.
    std::uint16_t flags = 0;            // The library's flags.
};

// Where the samples of a made-up bank are in its ADPCM: one that loops, and one that plays once,
// kOnceFrames long. For a tone's `sample_offset`.
inline constexpr std::uint32_t kLoopingSample = 0;
inline constexpr std::uint32_t kOnceSample = 16;

// Returns the grain that plays `tone`, `delay` script ticks after the one before it.
assets::Grain tone_grain(const assets::Tone& tone, std::int32_t delay = 0);
// Returns the grain that sets up one of a script's waves.
assets::Grain wave_grain(const assets::LfoSettings& settings, std::int32_t delay = 0);
// Returns a control grain with its numbers.
assets::Grain control_grain(
    assets::GrainType type, std::array<std::int16_t, 4> numbers = {}, std::int32_t delay = 0
);

// Returns the grain of `type` that starts, stops or goes on as another sound.
assets::Grain child_grain(assets::GrainType type, const assets::ChildSoundParams& child);

// Returns a bank file of `sounds`.
std::vector<std::uint8_t> make_script_bank(std::span<const ScriptSound> sounds);

// ---- A disc ----

// One mono recording to put on a made-up disc.
struct Recording {
    std::uint32_t sector = 0;           // The sector it begins at; never 0.
    std::uint32_t rate = kRate;         // Its rate in hertz.
    std::vector<std::int16_t> samples;  // Its sound, encoded to ADPCM on the disc.
};

// A disc folder in the system's temporary folder, given to the engine for as long as this lives.
// Its destructor takes the disc away again and deletes the folder.
class TemporaryDisc {
public:
    // Writes `recordings` to a new folder and points the engine at it.
    explicit TemporaryDisc(std::span<const Recording> recordings);
    ~TemporaryDisc();
    TemporaryDisc(const TemporaryDisc&) = delete;
    TemporaryDisc& operator=(const TemporaryDisc&) = delete;

    // Puts a mono 16-bit WAV file of `samples` at `rate` in place of the recording at `sector`, as
    // a sound pack does. The recording's own ADPCM then adds nothing to what is measured.
    void replace(std::uint32_t sector, std::uint32_t rate, std::span<const std::int16_t> samples);

    // True when every file so far was written.
    [[nodiscard]] bool written() const { return m_written; }

private:
    // Writes `bytes` to `path` and notes a failure in m_written.
    void write(const std::filesystem::path& path, std::span<const std::uint8_t> bytes);

    std::filesystem::path m_folder;  // The folder everything is in.
    std::string m_files;             // The disc folder's name, which the engine keeps a pointer to.
    std::string m_mods;              // The mods folder's name, kept for the engine the same way.
    std::vector<std::uint8_t> m_disc;  // The disc's bytes, which the replacements' keys come from.
    bool m_written = true;             // What written() returns.
};

// ---- Listening ----

// Returns the next `frames` frames of the engine's float mix, interleaved stereo.
std::vector<float> render(std::size_t frames);

// A tone in a mix.
struct HeardTone {
    double level = 0.0;         // Its own level; 1 is full scale.
    double over_rest_db = 0.0;  // It against everything else there, in dB.
};

// Looks for the sine of `hertz` in the left side of `mix`: the one that leaves the least of it, by least
// squares. Give the pitch it is played at to the last digit: a tone a little off would count as noise.
HeardTone find_tone(std::span<const float> mix, double hertz);

// Returns the loudest absolute sample of side `side` (0 left, 1 right) of an interleaved mix.
float peak(std::span<const float> mix, std::size_t side);

}  // namespace openrac::test::sounds
