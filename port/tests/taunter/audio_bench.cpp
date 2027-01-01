// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Measures the game's sound engine without a game, a disc or a device, on made-up banks and tones
// (made_up_sounds.h), for the baseline and the comparisons of docs/taunter/GATE.md:
//
//   openrac_audio_bench [--no-time]
//
// It prints one `kind<TAB>name<TAB>value<TAB>unit` line a measurement. The kinds:
//
//   quality  a tone against everything else in the mix, in dB: what resampling adds. "recording" is
//            the whole engine's, the rest its filters alone
//   level    how loud a tone comes out of a filter, against how loud it went in
//   folding  the same for a tone too high for the output, which should not come out at all
//   hash     a hash of a fixed mix's samples: equal when the mix is, bit for bit, on one build
//   memory   the most heap in use at once above what was in use before, in bytes
//   time     the median of kRuns runs; --no-time leaves these out
//
// All but the times are the same in every run on one build. The program replaces the global
// operator new and delete to count the heap. It exits 1 when a sound cannot be made.

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <format>
#include <memory>
#include <new>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "openrac/sound_engine.h"
#include "taunter/dsp/resampler.h"
#include "taunter/dsp/sample.h"
#include "taunter/dsp/stretch.h"
#include "taunter/dsp/voice.h"
#include "tests/taunter/made_up_sounds.h"

namespace {

// ---- Counting the heap ----

// The bytes operator new has handed out and not got back, and the most there were. Any thread
// allocates, so both are atomic; the measured work runs alone, so their order does not matter.
struct HeapCount {
    std::atomic<std::size_t> used = 0;  // The bytes in use.
    std::atomic<std::size_t> most = 0;  // The most in use since measure_heap began.
};

// The counts, which operator new has no other way to reach.
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables): operator new reaches it
constinit HeapCount g_heap;

// The room before each block for its size, which keeps the block aligned as operator new must.
constexpr std::size_t kSizeRoom = __STDCPP_DEFAULT_NEW_ALIGNMENT__;

}  // namespace

// The global allocation functions, replaced in this program only. The memory comes from the C
// library, since counting the heap cannot use the heap it counts (check_conventions.py's
// ALLOCATION_EXCEPTIONS).
// NOLINTBEGIN(cppcoreguidelines-no-malloc,cppcoreguidelines-owning-memory): as above
void* operator new(std::size_t size) {
    void* block = std::malloc(size + kSizeRoom);

    // The C library has no memory left: what operator new says then.
    if (block == nullptr) {
        throw std::bad_alloc();
    }

    std::memcpy(block, &size, sizeof size);
    const std::size_t used = g_heap.used.fetch_add(size, std::memory_order_relaxed) + size;

    // Only a new peak is kept.
    if (used > g_heap.most.load(std::memory_order_relaxed)) {
        g_heap.most.store(used, std::memory_order_relaxed);
    }

    return static_cast<std::byte*>(block) + kSizeRoom;
}

// The array form, counted as the single one.
void* operator new[](std::size_t size) {
    return ::operator new(size);
}

// Gives back what operator new took.
void operator delete(void* memory) noexcept {
    // Deleting null does nothing.
    if (memory == nullptr) {
        return;
    }

    void* block = static_cast<std::byte*>(memory) - kSizeRoom;
    std::size_t size = 0;

    std::memcpy(&size, block, sizeof size);
    g_heap.used.fetch_sub(size, std::memory_order_relaxed);
    std::free(block);
}

// The sized form: the size is kept with the block.
void operator delete(void* memory, std::size_t /*size*/) noexcept {
    ::operator delete(memory);
}

// The array form.
void operator delete[](void* memory) noexcept {
    ::operator delete(memory);
}

// The sized array form.
void operator delete[](void* memory, std::size_t /*size*/) noexcept {
    ::operator delete(memory);
}

// NOLINTEND(cppcoreguidelines-no-malloc,cppcoreguidelines-owning-memory)

namespace {

namespace taunter = openrac::taunter;
using namespace openrac::test::sounds;

// Full volume, the pan that asks for a sound's own place, and the music's volume group.
constexpr std::int32_t kFull = 0x400;
constexpr std::int32_t kOwnPan = -1;
constexpr std::int32_t kMusic = 1;

// The library's voices, all of them busy in the measured mixes.
constexpr std::int32_t kVoices = 48;

// The frames rendered at once: 5 ms, a common block of the output's mixer thread.
constexpr std::size_t kQuantum = 240;

// The runs a time is the median of, and the sound each run renders, in seconds.
constexpr std::size_t kRuns = 9;
constexpr std::size_t kRunSeconds = 20;

// Where the recordings lie on the made-up disc: the tones' own, and a track of kTrackSeconds.
constexpr std::uint32_t kToneSector = 4;
constexpr std::uint32_t kTrackSector = 400;
constexpr std::uint32_t kTrackSeconds = 180;
constexpr std::uint32_t kTrackRate = 44'100;

// The tones' level, and the frames skipped before the measured second: past a filter's start.
constexpr double kToneLevel = 0.5;
constexpr std::size_t kSkipped = kRate / 10;

// A tone the quality is measured with: its source's rate and its pitch, in hertz.
struct ToneCase {
    std::uint32_t rate = 0;  // The recording's or sample's rate.
    int hertz = 0;           // The tone.
};

// The tones of the quality table in docs/taunter/GATE.md.
constexpr std::array<ToneCase, 4> kTones{
    {{44'100, 5000}, {44'100, 10'000}, {44'100, 15'000}, {22'050, 5000}}
};

// Prints one measurement's line.
void print(
    std::string_view kind, std::string_view name, std::string_view value, std::string_view unit
) {
    const std::string line = std::format("{}\t{}\t{}\t{}\n", kind, name, value, unit);

    std::fputs(line.c_str(), stdout);
}

// Says what could not be made and ends the program: a number measured without it would be wrong.
void require(bool made, const char* missing) {
    // Everything was made: go on.
    if (made) {
        return;
    }

    std::fprintf(stderr, "openrac_audio_bench: %s\n", missing);
    std::exit(1);
}

// Runs `work` and returns the most heap in use during it, above what was in use before it.
template <typename Work>
std::size_t measure_heap(const Work& work) {
    const std::size_t before = g_heap.used.load(std::memory_order_relaxed);

    g_heap.most.store(before, std::memory_order_relaxed);
    work();

    return g_heap.most.load(std::memory_order_relaxed) - before;
}

// Runs `work` kRuns times and returns the median time in milliseconds.
template <typename Work>
double median_ms(const Work& work) {
    std::array<double, kRuns> times{};

    // Each run timed alone.
    for (double& time : times) {
        const auto start = std::chrono::steady_clock::now();

        work();
        const std::chrono::duration<double, std::milli> taken =
            std::chrono::steady_clock::now() - start;

        time = taken.count();
    }

    std::ranges::sort(times);

    return times[kRuns / 2];
}

// ---- Quality ----

// Prints the quality of `tone` in `mix`, one second of it, under the name of its `source`.
void print_quality(std::string_view source, const ToneCase& tone, std::span<const float> mix) {
    print(
        "quality",
        std::format("{} {} Hz, tone {} Hz", source, tone.rate, tone.hertz),
        std::format("{:.1f}", find_tone(mix, tone.hertz).over_rest_db),
        "dB"
    );
}

// Prints the quality of a recording through the engine, for each tone.
void measure_recordings(TemporaryDisc& disc) {
    // Two seconds of each tone, one after the other in the same place.
    for (const ToneCase& tone : kTones) {
        const std::size_t length = std::size_t{2} * tone.rate;

        disc.replace(kToneSector, tone.rate, sine(tone.hertz, tone.rate, length, kToneLevel));
        const std::uint32_t stream = openrac_stream_play(kToneSector, kFull, kMusic, 0, 0);

        require(openrac_stream_buffered(stream) != 0, "a tone's recording was not read");
        render(kSkipped);
        print_quality("recording", tone, render(kRate));
        openrac_stream_stop(stream);
    }
}

// ---- The filters ----

// A filter, and one way of doing its sums.
struct Way {
    std::string_view name;                            // As the bench prints it.
    taunter::Filter filter;                           // Which.
    taunter::Kernel kernel = taunter::Kernel::Plain;  // For Clean.
};

// All of them; those this processor has not are left out.
constexpr std::array<Way, 5> kWays{{
    {"original", taunter::Filter::Original},
    {"clean, plain", taunter::Filter::Clean, taunter::Kernel::Plain},
    {"clean, SSE2", taunter::Filter::Clean, taunter::Kernel::Sse2},
    {"clean, AVX2", taunter::Filter::Clean, taunter::Kernel::Avx2},
    {"clean, NEON", taunter::Filter::Clean, taunter::Kernel::Neon},
}};

// Returns `frames` frames of a voice that plays `sample` at `speed`, once the filter has begun.
std::vector<float> play_voice(
    const taunter::Resampler& resampler,
    const taunter::Sample& sample,
    float speed,
    std::size_t frames
) {
    taunter::Voice voice;
    std::vector<float> mix((kSkipped + frames) * 2);

    voice.start(&sample, speed);
    voice.set_gain({1.0f, 1.0f});
    voice.add_to(resampler, mix);
    mix.erase(mix.begin(), mix.begin() + static_cast<std::ptrdiff_t>(kSkipped * 2));

    return mix;
}

// Prints each tone's quality with `way`, and how loud it comes out.
void measure_tones(const Way& way, const taunter::Resampler& resampler) {
    // Each tone on a voice of its own.
    for (const ToneCase& tone : kTones) {
        const taunter::Sample sample(
            sine(tone.hertz, tone.rate, std::size_t{2} * tone.rate, kToneLevel)
        );
        const float speed = static_cast<float>(tone.rate) / static_cast<float>(kRate);
        // The speed it is really read at: a float's, and with Original the nearest 1/4096.
        const double real_speed = way.filter == taunter::Filter::Original
                                      ? std::round(speed * 4096.0) / 4096.0
                                      : static_cast<double>(speed);
        const HeardTone heard = find_tone(
            play_voice(resampler, sample, speed, kRate),
            static_cast<double>(tone.hertz) / tone.rate * real_speed * kRate
        );
        const std::string name =
            std::format("{} {} Hz, tone {} Hz", way.name, tone.rate, tone.hertz);

        print("quality", name, std::format("{:.1f}", heard.over_rest_db), "dB");
        print(
            "level", name, std::format("{:.2f}", 20.0 * std::log10(heard.level / kToneLevel)), "dB"
        );
    }
}

// Prints how loud tones too high for the output come back with `resampler`, against how loud they are in
// the sample: at twice its speed and at four times.
void measure_folding(std::string_view name, const taunter::Resampler& resampler) {
    // A sample at the output's rate; each tone would be past half of it.
    for (const auto& [speed, hertz] :
         {std::pair{2.0f, 13'000}, {2.0f, 16'000}, {2.0f, 20'000}, {4.0f, 8000}, {4.0f, 14'000}}) {
        const auto length = static_cast<std::size_t>(speed * 1.2f * static_cast<float>(kRate));
        const taunter::Sample sample(sine(hertz, kRate, length, kToneLevel));
        const std::vector<float> mix = play_voice(resampler, sample, speed, kRate);
        double square = 0.0;

        // Nothing of what is there belongs there.
        for (const float value : mix) {
            square += static_cast<double>(value) * value;
        }

        // A sine's mean square is half its level's.
        const double level = std::sqrt(square / static_cast<double>(mix.size()) * 2.0);

        print(
            "folding",
            std::format("{} at {:.0f} times the speed, tone {} Hz", name, speed, hertz),
            std::format("{:.1f}", 20.0 * std::log10(level / kToneLevel)),
            "dB"
        );
    }
}

// Prints what a voice costs with `resampler`, the median of runs of 48 of them, each at a speed of its
// own around that of a 22 kHz sample; `channels` is the sample's.
void time_voices(std::string_view name, const taunter::Resampler& resampler, int channels) {
    const taunter::Sample sample(
        sine(1000, kRate, std::size_t{kRate} * static_cast<std::size_t>(channels), kToneLevel),
        channels,
        0
    );
    std::vector<taunter::Voice> voices(static_cast<std::size_t>(kVoices));
    std::array<float, kQuantum * 2> mix{};
    float speed = 0.4f;

    // A tenth of a semitone apart, or so.
    for (taunter::Voice& voice : voices) {
        voice.start(&sample, speed);
        voice.set_gain({0.01f, 0.01f});
        speed += 0.007f;
    }

    const double ms = median_ms([&] {
        // The whole stretch, in the output's blocks.
        for (std::size_t frames = 0; frames < kRunSeconds * kRate; frames += kQuantum) {
            for (taunter::Voice& voice : voices) {
                voice.add_to(resampler, mix);
            }
        }
    });

    // From milliseconds for kRunSeconds of sound to a percentage, for one voice.
    print(
        "time",
        std::format("one voice, {}, {}", name, channels == 1 ? "mono" : "stereo"),
        std::format("{:.4f}", ms / (kRunSeconds * 1000.0) * 100.0 / kVoices),
        "% of a core"
    );
}

// Prints everything about each filter.
void measure_filters(bool timed) {
    const auto start = std::chrono::steady_clock::now();
    const taunter::Resampler first(taunter::Filter::Clean);
    const std::chrono::duration<double, std::milli> taken =
        std::chrono::steady_clock::now() - start;

    // Worked out once in a program, so this one has no median.
    if (timed) {
        print("time", "clean's weights, once", std::format("{:.1f}", taken.count()), "ms");
    }

    // Each way this processor has.
    for (const Way& way : kWays) {
        if (!taunter::Resampler::has(way.kernel)) {
            continue;
        }

        const taunter::Resampler resampler(way.filter, way.kernel);

        measure_tones(way, resampler);
        measure_folding(way.name, resampler);

        // The times change from run to run.
        if (timed) {
            time_voices(way.name, resampler, 1);
            time_voices(way.name, resampler, 2);
        }
    }
}

// ---- The heavy mix ----

// Starts a tone on every voice, each at a pitch of its own; `reverb` sends them all to the reverb.
void play_every_voice(std::uint32_t bank, bool reverb) {
    // A tenth of a semitone apart, in 1/128 semitones, so that no two voices step alike.
    constexpr std::int32_t kApart = 13;
    // The bank's sound 0 is dry and its sound 1 feeds the reverb.
    const std::int32_t sound = reverb ? 1 : 0;

    // One play a voice, together at full volume.
    for (std::int32_t n = 0; n < kVoices; ++n) {
        const std::uint32_t handle =
            openrac_sound_play(bank, sound, kFull / kVoices, kOwnPan, -n * kApart, 0);

        require(handle != 0, "a sound did not start");
    }
}

// Renders `seconds` of the mix a quantum at a time and returns the FNV-1a hash of its samples.
std::uint64_t render_hash(std::size_t seconds) {
    // FNV-1a's 64-bit offset and prime (documented).
    constexpr std::uint64_t kOffset = 0xCBF29CE484222325;
    constexpr std::uint64_t kPrime = 0x100000001B3;
    std::array<float, kQuantum * 2> mix{};
    std::uint64_t hash = kOffset;

    // The whole stretch, in the output's blocks.
    for (std::size_t frames = 0; frames < seconds * kRate; frames += kQuantum) {
        openrac_sound_render_float(mix.data(), kQuantum);

        // Every byte of the block.
        for (const std::byte byte : std::as_bytes(std::span(mix))) {
            hash = (hash ^ std::to_integer<std::uint64_t>(byte)) * kPrime;
        }
    }

    return hash;
}

// Renders kRunSeconds of the mix a quantum at a time, for the timed runs.
void render_run() {
    std::array<float, kQuantum * 2> mix{};

    // The whole stretch, in the output's blocks.
    for (std::size_t frames = 0; frames < kRunSeconds * kRate; frames += kQuantum) {
        openrac_sound_render_float(mix.data(), kQuantum);
    }
}

// Prints the hash of the mix now playing, and with `timed` the share of one core it takes.
void measure_mix(std::string_view name, bool timed) {
    // Two seconds hold every pitch and the reverb's tail.
    print("hash", name, std::format("{:016x}", render_hash(2)), "fnv1a");

    // The times change from run to run, so a comparison of two runs leaves them out.
    if (timed) {
        // From milliseconds for kRunSeconds of sound to a percentage.
        const double share = median_ms(render_run) / (kRunSeconds * 1000.0) * 100.0;

        print("time", name, std::format("{:.2f}", share), "% of a core");
    }
}

// Prints the hashes and times of the mix: 48 voices without and with the reverb, then a recording.
void measure_mixes(bool timed) {
    // The library's Studio C at half its depth.
    constexpr std::int32_t kStudioC = 4;
    constexpr std::int32_t kDepth = 0x3FFF;
    const std::array<BankSound, 2> sounds{BankSound{}, BankSound{.reverb = true}};
    const std::vector<std::uint8_t> file = make_bank(sounds);
    const std::uint32_t bank = openrac_sound_load_bank(file.data(), file.size());

    require(bank != 0, "the bank was not loaded");
    play_every_voice(bank, false);
    measure_mix("48 voices", timed);
    openrac_sound_stop_all();
    openrac_sound_set_reverb(0, kStudioC, kDepth, 0, 0);
    play_every_voice(bank, true);
    measure_mix("48 voices with reverb", timed);
    openrac_sound_unload_bank(bank);
    openrac_sound_set_reverb(0, 0, 0, 0, 0);

    // Flag 4 loops the track, which is shorter than the timed runs together.
    const std::uint32_t music = openrac_stream_play(kTrackSector, kFull, kMusic, 0, 4);

    require(openrac_stream_buffered(music) != 0, "the track was not read");
    measure_mix("one mono recording", timed);
    openrac_stream_stop(music);
}

// ---- Loading ----

// Prints the heap a long track takes, and with `timed` how long it is from play to ready.
void measure_a_track(bool timed) {
    // Plays the track, read before the call returns, and stops it.
    const auto start_track = [] {
        const std::uint32_t music = openrac_stream_play(kTrackSector, kFull, kMusic, 0, 0);

        require(openrac_stream_buffered(music) != 0, "the track was not read");
        openrac_stream_stop(music);
    };
    const std::string name = std::format("{} s mono track, {} Hz", kTrackSeconds, kTrackRate);

    print("memory", name, std::format("{}", measure_heap(start_track)), "bytes");

    // The wait for the track with its file in the system's cache.
    if (timed) {
        const double wait_ms = median_ms(start_track);

        print("time", name + ", play to ready", std::format("{:.1f}", wait_ms), "ms");
    }
}

// A tone without an end, for the stretcher.
class EndlessTone final : public taunter::StretchSource {
public:
    void next(double speed, std::span<float> out) noexcept override {
        // Both sides alike.
        for (std::size_t n = 0; n < out.size(); n += 2) {
            out[n] = static_cast<float>(std::sin(0.03 * m_frame));
            out[n + 1] = out[n];
            m_frame += speed;
        }
    }

private:
    double m_frame = 0.0;  // How far it is.
};

// Prints what it takes to play a scene's recording slower at its own pitch: the stretcher's memory, its cost,
// and the longest it keeps the mixer in one quantum, its beginning included.
void measure_stretching(bool timed) {
    constexpr std::string_view kName = "one recording, slowed at its pitch";
    std::unique_ptr<taunter::Stretch> stretch;

    print(
        "memory",
        kName,
        std::format("{}", measure_heap([&] { stretch = std::make_unique<taunter::Stretch>(); })),
        "bytes"
    );

    if (!timed) {
        return;
    }

    constexpr int kQuanta = 4'000;  // 20 seconds.
    EndlessTone tone;
    std::array<float, 480> quantum{};
    double most = 0.0;
    double all = 0.0;

    // The first one begins.
    for (int n = 0; n < kQuanta; ++n) {
        const auto from = std::chrono::steady_clock::now();

        if (n == 0) {
            stretch->begin(tone);
        }

        stretch->read(tone, {.tempo = 0.83}, quantum);
        const std::chrono::duration<double, std::milli> took =
            std::chrono::steady_clock::now() - from;

        most = std::max(most, took.count());
        all += took.count();
    }

    print("time", kName, std::format("{:.2f}", all / (kQuanta * 5.0) * 100.0), "% of a core");
    print("time", std::string(kName) + ", longest quantum", std::format("{:.2f}", most), "ms");
}

}  // namespace

// Runs every measurement; see the file comment for the option and the output.
// NOLINTNEXTLINE(bugprone-exception-escape): an exception ends the program, which says enough
int main(int argc, char** argv) {
    const bool timed = argc < 2 || std::string_view(argv[1]) != "--no-time";
    const std::size_t track_frames = std::size_t{kTrackSeconds} * kTrackRate;

    // The track is a low tone: any sound decodes at the same speed.
    const std::array<Recording, 2> recordings{
        Recording{kToneSector, kRate, sine(1000, kRate, kRate, kToneLevel)},
        Recording{kTrackSector, kTrackRate, sine(220, kTrackRate, track_frames, kToneLevel)},
    };
    TemporaryDisc disc(recordings);

    require(disc.written(), "the disc's folder could not be written");
    // Recordings are read before play returns, so every run is the same.
    openrac_stream_read_at_once(1);
    measure_recordings(disc);
    measure_filters(timed);
    measure_mixes(timed);
    measure_a_track(timed);
    measure_stretching(timed);

    return 0;
}
