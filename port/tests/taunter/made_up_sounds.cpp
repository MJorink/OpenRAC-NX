// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The writer of the made-up tones, banks and disc folders (made_up_sounds.h). The bank's layout is
// the one docs/engine/formats/SOUND_BANKS.md gives for a version 1 bank.

#include "tests/taunter/made_up_sounds.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <fstream>
#include <numbers>
#include <span>
#include <string_view>
#include <system_error>
#include <vector>

#include "assets/bytes.h"
#include "openrac/sound_engine.h"
#include "taunter/formats/adpcm.h"
#include "taunter/formats/sound_bank.h"
#include "taunter/library/sound_replacements.h"

// The host's C the engine reads: the disc's folder, the mods folder and its generation.
// NOLINTBEGIN(cppcoreguidelines-avoid-non-const-global-variables,readability-identifier-naming)
extern "C" const char* openrac_game_disc_files;
extern "C" const char* openrac_game_mods_dir;
extern "C" unsigned openrac_game_mods_generation;
const char* openrac_game_disc_files = nullptr;
const char* openrac_game_mods_dir = nullptr;
unsigned openrac_game_mods_generation = 0;

// NOLINTEND(cppcoreguidelines-avoid-non-const-global-variables,readability-identifier-naming)

namespace openrac::test::sounds {

namespace {

// A disc sector's bytes, and a VAG file's header before its ADPCM (documented: SOUND_BANKS.md).
constexpr std::size_t kSectorBytes = 2048;
constexpr std::size_t kVagHeaderBytes = 0x30;

// The bytes of a sound's record and of a grain's in a version 1 bank, and where the sounds begin.
constexpr std::uint32_t kSoundBytes = 12;
constexpr std::uint32_t kGrainBytes = 0x28;
constexpr std::uint32_t kFirstSound = 0x3C;

// The bank file's header: a type and count of parts, then the block's and the samples' extents.
constexpr std::uint32_t kFileHeaderBytes = 0x18;

// The grain type that starts a tone.
constexpr std::uint32_t kToneGrain = 1;

// A tone's second envelope field: a held sustain, then the fastest linear release, or one of 8 of
// 32,768 levels every 4 samples, which is 16,384 samples from full (psx-spx, "SPU ADSR").
constexpr std::uint16_t kFastRelease = 0x1FC0;
constexpr std::uint16_t kLongRelease = 0x1FC0 | 13;

// Appends the bytes of `text`.
void put_text(std::vector<std::uint8_t>& bytes, std::string_view text) {
    bytes.insert(bytes.end(), text.begin(), text.end());
}

// Appends `value` as `count` bytes, the lowest first.
void put_little(std::vector<std::uint8_t>& bytes, std::uint32_t value, int count) {
    // One byte a pass; a byte is 8 bits.
    for (int n = 0; n < count; ++n) {
        bytes.push_back(static_cast<std::uint8_t>(value >> (8 * n)));
    }
}

// Writes `value` at `at` with its highest byte first, as a VAG header keeps its fields.
void put_big(std::vector<std::uint8_t>& bytes, std::size_t at, std::uint32_t value) {
    // The four bytes, the highest first; a byte is 8 bits.
    for (std::size_t n = 0; n < 4; ++n) {
        bytes[at + n] = static_cast<std::uint8_t>(value >> (24 - 8 * n));
    }
}

// Appends the one grain of `sound`: a tone on the sample at byte `sample` of the bank's samples.
void put_tone(assets::ByteWriter& block, const BankSound& sound, std::uint32_t sample) {
    const std::size_t at = block.size();

    block.put(kToneGrain);
    block.put<std::int32_t>(0);        // delay
    block.put<std::int8_t>(64);        // priority
    block.put<std::int8_t>(127);       // volume
    block.put<std::int8_t>(-60);       // centre note: a sample at the console's rate
    block.put<std::int8_t>(0);         // centre fine
    block.put<std::int16_t>(0);        // pan
    block.put<std::int8_t>(0);         // lowest note
    block.put<std::int8_t>(127);       // highest note
    block.put<std::int8_t>(2);         // bend down, semitones
    block.put<std::int8_t>(2);         // bend up, semitones
    block.put<std::uint16_t>(0x000F);  // the fastest attack, full sustain
    block.put(sound.lasts == Lasts::LongRelease ? kLongRelease : kFastRelease);
    block.put<std::uint16_t>(sound.reverb ? assets::kToneToReverb : 0);
    block.put(sample);
    block.resize(at + kGrainBytes);
}

// Returns a sample of loud ADPCM `frames` 16-byte frames long: a square wave of the frame's own.
std::vector<std::uint8_t> loud_adpcm(std::size_t frames, bool loop) {
    std::vector<std::int16_t> samples(frames * assets::kAdpcmFrameSamples);

    // Half a frame up and half a frame down, at about a third of full scale.
    for (std::size_t n = 0; n < samples.size(); ++n) {
        const bool up = n % assets::kAdpcmFrameSamples < assets::kAdpcmFrameSamples / 2;

        samples[n] = up ? std::int16_t{12'000} : std::int16_t{-12'000};
    }

    return assets::encode_adpcm(samples, loop);
}

// Writes the head of a block of `sounds` sounds with `grains` grains: its tag and version, the counts,
// and where its tables are.
void put_block_head(assets::ByteWriter& block, std::size_t sounds, std::size_t grains) {
    put_text(block.bytes(), "SBlk");
    block.put<std::uint32_t>(1);
    block.put_at<std::int16_t>(0x16, static_cast<std::int16_t>(sounds));
    block.put_at<std::int16_t>(0x18, static_cast<std::int16_t>(grains));
    block.put_at<std::int16_t>(0x1A, 1);
    block.put_at<std::uint32_t>(0x1C, kFirstSound);
    block.put_at<std::uint32_t>(
        0x20, static_cast<std::uint32_t>(kFirstSound + kSoundBytes * sounds)
    );
    block.resize(kFirstSound);
}

// Returns the sounds' block of a bank: its header, a record a sound and their grains.
assets::ByteWriter make_block(std::span<const BankSound> sounds) {
    const auto grains = std::ranges::count(sounds, false, &BankSound::silent);
    assets::ByteWriter block;

    put_block_head(block, sounds.size(), static_cast<std::size_t>(grains));
    std::uint32_t grain_at = 0;

    // One record a sound, each pointing at its grain.
    for (const BankSound& sound : sounds) {
        const std::uint8_t count = sound.silent ? 0 : 1;

        block.put<std::uint8_t>(127);  // volume
        block.put(sound.group);
        block.put<std::int16_t>(0);  // pan
        block.put(count);
        block.put(sound.limit);
        block.put(sound.flags);
        block.put(grain_at);
        grain_at += count * kGrainBytes;
    }

    // The grains, in the sounds' order.
    for (const BankSound& sound : sounds) {
        // A silent sound has none.
        if (!sound.silent) {
            put_tone(block, sound, sound.lasts == Lasts::Once ? kOnceSample : kLoopingSample);
        }
    }

    return block;
}

// Returns the samples of every made-up bank: one looping frame at kLoopingSample, then the one-shot
// at kOnceSample.
std::vector<std::uint8_t> make_samples() {
    std::vector<std::uint8_t> samples = loud_adpcm(1, true);
    const std::vector<std::uint8_t> once =
        loud_adpcm(kOnceFrames / assets::kAdpcmFrameSamples, false);

    samples.insert(samples.end(), once.begin(), once.end());

    return samples;
}

// Returns the bank file of a block of sounds and the samples.
std::vector<std::uint8_t> make_file(const assets::ByteWriter& block) {
    const std::vector<std::uint8_t> samples = make_samples();
    assets::ByteWriter file;
    const auto block_bytes = static_cast<std::uint32_t>(block.size());
    const auto sample_bytes = static_cast<std::uint32_t>(samples.size());

    // The file's type and count of parts, then each part's offset and size.
    for (const std::uint32_t word :
         {3u, 2u, kFileHeaderBytes, block_bytes, kFileHeaderBytes + block_bytes, sample_bytes}) {
        file.put(word);
    }

    file.put_bytes(block.bytes());
    file.put_bytes(samples);

    return file.bytes();
}

// The VAG file of `recording`: its header, then its ADPCM.
std::vector<std::uint8_t> make_vag(const Recording& recording) {
    const std::vector<std::uint8_t> body = assets::encode_adpcm(recording.samples, false);
    std::vector<std::uint8_t> file(kVagHeaderBytes);

    std::copy_n("VAGp", 4, file.begin());
    put_big(file, 4, 0x20);  // the version
    put_big(file, 12, static_cast<std::uint32_t>(body.size()));
    put_big(file, 16, recording.rate);
    file.insert(file.end(), body.begin(), body.end());

    return file;
}

}  // namespace

std::vector<std::int16_t> sine(double hertz, std::uint32_t rate, std::size_t frames, double level) {
    std::vector<std::int16_t> samples(frames);
    const double step = 2.0 * std::numbers::pi * hertz / rate;

    // 32,767 is a 16-bit sample's full scale.
    for (std::size_t n = 0; n < frames; ++n) {
        samples[n] = static_cast<std::int16_t>(
            std::lround(std::sin(step * static_cast<double>(n)) * level * 32767.0)
        );
    }

    return samples;
}

std::vector<std::uint8_t> make_wav(std::uint32_t rate, std::span<const std::int16_t> samples) {
    const auto data_bytes = static_cast<std::uint32_t>(samples.size() * sizeof(std::int16_t));
    std::vector<std::uint8_t> wav;

    // The RIFF header, the 16-byte format chunk (1 is PCM, 2 bytes a frame, 16 bits a sample), then
    // the sound (documented).
    put_text(wav, "RIFF");
    put_little(wav, data_bytes + 36, 4);
    put_text(wav, "WAVEfmt ");
    put_little(wav, 16, 4);
    put_little(wav, 1, 2);
    put_little(wav, 1, 2);
    put_little(wav, rate, 4);
    put_little(wav, rate * 2, 4);
    put_little(wav, 2, 2);
    put_little(wav, 16, 2);
    put_text(wav, "data");
    put_little(wav, data_bytes, 4);

    // Every sample, its low byte first.
    for (const std::int16_t sample : samples) {
        put_little(wav, static_cast<std::uint16_t>(sample), 2);
    }

    return wav;
}

std::vector<std::uint8_t> make_bank(std::span<const BankSound> sounds) {
    return make_file(make_block(sounds));
}

assets::Grain tone_grain(const assets::Tone& tone, std::int32_t delay) {
    assets::Grain grain{.type = assets::GrainType::Tone, .delay = delay, .data = {}};
    assets::ByteWriter data;

    // A tone's fields as a version 1 bank keeps them.
    data.put(tone.priority);
    data.put(tone.volume);
    data.put(tone.center_note);
    data.put(tone.center_fine);
    data.put(tone.pan);
    data.put(tone.map_low);
    data.put(tone.map_high);
    data.put(tone.bend_down);
    data.put(tone.bend_up);
    data.put(tone.adsr1);
    data.put(tone.adsr2);
    data.put(tone.flags);
    data.put(tone.sample_offset);
    std::ranges::copy(data.bytes(), grain.data.begin());

    return grain;
}

assets::Grain wave_grain(const assets::LfoSettings& settings, std::int32_t delay) {
    assets::Grain grain{.type = assets::GrainType::LfoSettings, .delay = delay, .data = {}};
    assets::ByteWriter data;

    // The fields as a version 1 bank keeps them.
    data.put(settings.which);
    data.put(settings.target);
    data.put(settings.target_extra);
    data.put(settings.shape);
    data.put(settings.duty_cycle);
    data.put(settings.depth);
    data.put(settings.flags);
    data.put(settings.start_offset);
    data.put(settings.step_size);
    std::ranges::copy(data.bytes(), grain.data.begin());

    return grain;
}

assets::Grain control_grain(
    assets::GrainType type, std::array<std::int16_t, 4> numbers, std::int32_t delay
) {
    assets::Grain grain{.type = type, .delay = delay, .data = {}};
    assets::ByteWriter data;

    // Four 16-bit numbers.
    for (const std::int16_t number : numbers) {
        data.put(number);
    }

    std::ranges::copy(data.bytes(), grain.data.begin());

    return grain;
}

assets::Grain child_grain(assets::GrainType type, const assets::ChildSoundParams& child) {
    assets::Grain grain{.type = type, .delay = 0, .data = {}};
    assets::ByteWriter data;

    data.put(child.volume);
    data.put(child.pan);

    // The registers it would start with, which no game's library looks at.
    for (const std::int8_t value : child.registers) {
        data.put(value);
    }

    data.put(child.sound_id);
    std::ranges::copy(data.bytes(), grain.data.begin());

    return grain;
}

std::vector<std::uint8_t> make_script_bank(std::span<const ScriptSound> sounds) {
    assets::ByteWriter block;
    std::size_t grains = 0;

    // The grains of all of them.
    for (const ScriptSound& sound : sounds) {
        grains += sound.grains.size();
    }

    put_block_head(block, sounds.size(), grains);
    std::uint32_t grain_at = 0;

    // One record a sound, each pointing at its first grain.
    for (const ScriptSound& sound : sounds) {
        block.put(sound.volume);
        block.put(sound.group);
        block.put(sound.pan);
        block.put(static_cast<std::uint8_t>(sound.grains.size()));
        block.put(sound.limit);
        block.put(sound.flags);
        block.put(grain_at);
        grain_at += static_cast<std::uint32_t>(sound.grains.size()) * kGrainBytes;
    }

    // The grains, in the sounds' order.
    for (const ScriptSound& sound : sounds) {
        // As they are in the file.
        for (const assets::Grain& grain : sound.grains) {
            block.put(static_cast<std::uint32_t>(grain.type));
            block.put(grain.delay);
            block.put_bytes(grain.data);
        }
    }

    return make_file(block);
}

TemporaryDisc::TemporaryDisc(std::span<const Recording> recordings) {
    // The clock's count names a folder no other run has.
    const auto now = std::chrono::steady_clock::now().time_since_epoch().count();

    std::error_code error;

    m_folder = std::filesystem::temp_directory_path(error) / std::format("openrac_audio_{}", now);
    std::filesystem::create_directories(m_folder / "mods" / "audio", error);
    m_written = !error;

    // Each recording at its sector, the disc grown to hold it.
    for (const Recording& recording : recordings) {
        const std::vector<std::uint8_t> file = make_vag(recording);
        const std::size_t at = recording.sector * kSectorBytes;

        m_disc.resize(std::max(m_disc.size(), at + file.size()));
        std::ranges::copy(file, m_disc.begin() + static_cast<std::ptrdiff_t>(at));
    }

    // Whole sectors, as a disc has.
    m_disc.resize((m_disc.size() + kSectorBytes - 1) / kSectorBytes * kSectorBytes);
    write(m_folder / "disc.bin", m_disc);

    std::vector<std::uint8_t> map;

    put_text(
        map,
        std::format(
            "# openrac sector map 1: first sector, sectors, bytes, file\n0\t{}\t{}\tdisc.bin\n",
            m_disc.size() / kSectorBytes,
            m_disc.size()
        )
    );
    write(m_folder / "sectors.tsv", map);
    m_files = m_folder.string();
    m_mods = (m_folder / "mods").string();
    openrac_game_disc_files = m_files.c_str();
}

TemporaryDisc::~TemporaryDisc() {
    openrac_game_disc_files = nullptr;
    openrac_game_mods_dir = nullptr;
    std::error_code ignored;

    // A file the engine still holds open stays in the temporary folder.
    std::filesystem::remove_all(m_folder, ignored);
}

void TemporaryDisc::replace(
    std::uint32_t sector, std::uint32_t rate, std::span<const std::int16_t> samples
) {
    // The key a pack's file is named by comes from the recording's own first bytes.
    const audio::SoundKey key =
        audio::stream_key(std::span<const std::uint8_t>(m_disc).subspan(sector * kSectorBytes));

    write(m_folder / "mods" / "audio" / std::format("{:016x}.wav", key), make_wav(rate, samples));
    openrac_game_mods_dir = m_mods.c_str();
    ++openrac_game_mods_generation;
}

void TemporaryDisc::write(const std::filesystem::path& path, std::span<const std::uint8_t> bytes) {
    std::ofstream out(path, std::ios::binary);

    // The bytes cross to the stream's char interface.
    out.write(
        reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size())
    );
    out.close();
    m_written = m_written && !out.fail();
}

std::vector<float> render(std::size_t frames) {
    std::vector<float> mix(frames * 2);

    openrac_sound_render_float(mix.data(), frames);

    return mix;
}

HeardTone find_tone(std::span<const float> mix, double hertz) {
    const std::size_t frames = mix.size() / 2;
    const double step = 2.0 * std::numbers::pi * hertz / kRate;
    // The sums of the sine and the cosine with each other and with the mix.
    double sines = 0.0;
    double cosines = 0.0;
    double both = 0.0;
    double sine_sum = 0.0;
    double cosine_sum = 0.0;

    // How much of each the left side holds.
    for (std::size_t n = 0; n < frames; ++n) {
        const double sine = std::sin(step * static_cast<double>(n));
        const double cosine = std::cos(step * static_cast<double>(n));

        sines += sine * sine;
        cosines += cosine * cosine;
        both += sine * cosine;
        sine_sum += mix[n * 2] * sine;
        cosine_sum += mix[n * 2] * cosine;
    }

    // The two equations of the fit, solved.
    const double divisor = sines * cosines - both * both;
    const double sine_share = (sine_sum * cosines - cosine_sum * both) / divisor;
    const double cosine_share = (cosine_sum * sines - sine_sum * both) / divisor;
    double tone = 0.0;
    double rest = 0.0;

    // The tone's energy, and that of the rest once it is taken out.
    for (std::size_t n = 0; n < frames; ++n) {
        const double angle = step * static_cast<double>(n);
        const double fitted = sine_share * std::sin(angle) + cosine_share * std::cos(angle);
        const double left_over = mix[n * 2] - fitted;

        tone += fitted * fitted;
        rest += left_over * left_over;
    }

    // A sine and a cosine together are as high as the third side of their right angle.
    return {std::hypot(sine_share, cosine_share), 10.0 * std::log10(tone / rest)};
}

float peak(std::span<const float> mix, std::size_t side) {
    float loudest = 0.0f;

    // Every second sample is this side's.
    for (std::size_t n = side; n < mix.size(); n += 2) {
        loudest = std::max(loudest, std::abs(mix[n]));
    }

    return loudest;
}

}  // namespace openrac::test::sounds
