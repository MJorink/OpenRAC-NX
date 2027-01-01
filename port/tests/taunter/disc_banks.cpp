// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Plays every sound of every bank on a disc, alone and in crowds, and counts what came of it:
//
//   openrac_taunter_disc_banks DISC.iso [DISC.iso ...]
//
// or, with --load before the discs, how long each bank takes to load, on the thread that asks, and what its
// samples take of the memory:
//
//   openrac_taunter_disc_banks --load DISC.iso
//
// or, with --left-out, how many sounds something is left out of (Unsupported), each played alone and
// stopped; exits with 1 when there is any:
//
//   openrac_taunter_disc_banks --left-out DISC.iso
//
// For whoever has a disc: it is no test of the suite, which needs none. It prints counts alone, never
// anything of the disc. Exits with 77 without a disc.

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <memory>
#include <mutex>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "assets/disc/wad.h"
#include "common/joining_thread.h"
#include "taunter/control/bank_loader.h"
#include "tests/taunter/bank_player.h"
#include "tests/taunter/fake_device.h"
#include "tests/taunter/stand_in_mixer.h"

using namespace openrac;
using test::BankPlayer;
using test::Tally;

namespace {

// The largest bank looked for: more than twice the largest of the three games (measured).
constexpr std::size_t kMostBankBytes = std::size_t{32} << 20;

// ---- Finding the banks ----

// Returns the little-endian word at `at` of `bytes`.
std::uint32_t word(std::span<const std::uint8_t> bytes, std::size_t at) {
    std::uint32_t value = 0;

    std::memcpy(&value, &bytes[at], sizeof value);

    return value;
}

// Returns the length of the bank file whose block of sounds begins at `block` of `bytes`, and puts
// where the file begins in `start`; 0 when there is none.
std::size_t bank_around(
    std::span<const std::uint8_t> bytes, std::size_t block, std::size_t& start
) {
    // A file begins with its type, its two parts, and each part's offset and size: 24 bytes, and the
    // block right after them, or after a few words of padding.
    for (std::size_t head = 24; head <= 64 && head <= block; head += 4) {
        start = block - head;
        const std::size_t samples = word(bytes, start + 16);
        const std::size_t end = samples + word(bytes, start + 20);

        // Two parts, the first where the block is, the second after it.
        if (word(bytes, start) == 3 && word(bytes, start + 4) == 2 && word(bytes, start + 8) == head
            && samples >= head + word(bytes, start + 12) && end <= kMostBankBytes) {
            return end;
        }
    }

    return 0;
}

// Banks, each once.
using Banks = std::set<std::vector<std::uint8_t>>;

// Returns where the four bytes of `tag` are in `bytes`, from `from` on; the end when they are not.
std::size_t find_tag(std::span<const std::uint8_t> bytes, std::string_view tag, std::size_t from) {
    const auto at = std::search(
        bytes.begin() + static_cast<std::ptrdiff_t>(from), bytes.end(), tag.begin(), tag.end()
    );

    return static_cast<std::size_t>(at - bytes.begin());
}

// Adds every bank that is whole in `bytes` to `banks`.
void add_banks(std::span<const std::uint8_t> bytes, Banks& banks) {
    // Every block of sounds.
    for (std::size_t at = find_tag(bytes, "SBlk", 0); at < bytes.size();
         at = find_tag(bytes, "SBlk", at + 1)) {
        std::size_t start = 0;
        const std::size_t size = bank_around(bytes, at, start);

        // A tag in something else, or a bank that goes on past the end.
        if (size == 0 || size > bytes.size() - start) {
            continue;
        }

        const std::span<const std::uint8_t> bank = bytes.subspan(start, size);

        banks.emplace(bank.begin(), bank.end());
    }
}

// Adds every bank in the compressed streams that begin in the first `starts` of `bytes`: a few banks are
// in a level's or the menu's packed data.
void add_packed_banks(std::span<const std::uint8_t> bytes, std::size_t starts, Banks& banks) {
    // Every head of a stream: its tag, and its size right after it.
    for (std::size_t at = find_tag(bytes, "WAD", 0);
         at < std::min(starts, bytes.size() - assets::disc::kWadHeaderSize);
         at = find_tag(bytes, "WAD", at + 1)) {
        const std::size_t size = std::size_t{bytes[at + 3]} | std::size_t{bytes[at + 4]} << 8
                                 | std::size_t{bytes[at + 5]} << 16
                                 | std::size_t{bytes[at + 6]} << 24;

        // The letters in something else.
        if (size <= assets::disc::kWadHeaderSize || size > bytes.size() - at) {
            continue;
        }

        // What does not unpack is none either.
        try {
            add_banks(assets::disc::wad_decompress(bytes.subspan(at, size)), banks);
        } catch (const assets::AssetError&) {
            continue;
        }
    }
}

// Returns every bank on the disc at `path`: it is read through for blocks of sounds and packed streams,
// so that no file system and no table of contents has to be known.
std::vector<std::vector<std::uint8_t>> find_banks(const std::string& path) {
    std::ifstream disc(path, std::ios::binary);
    Banks banks;
    // A window on the disc: a step's bytes, and what the largest bank from its end needs.
    constexpr std::size_t kStep = std::size_t{64} << 20;
    std::vector<std::uint8_t> window;

    // Step by step to the disc's end.
    for (std::uint64_t from = 0; disc; from += kStep) {
        window.resize(kStep + kMostBankBytes);
        disc.clear();
        disc.seekg(static_cast<std::streamoff>(from));
        disc.read(reinterpret_cast<char*>(window.data()), std::ssize(window));
        window.resize(static_cast<std::size_t>(disc.gcount()));
        add_banks(window, banks);
        add_packed_banks(window, kStep, banks);

        // The window reached the end.
        if (window.size() < kStep) {
            break;
        }
    }

    return {banks.begin(), banks.end()};
}

// ---- A disc ----

// Returns whether `make` refuses its bank with an AssetError, and why in `why`.
template <typename Make>
bool refuses(const Make& make, std::string& why) {
    // A bank the engine takes is thrown away: BankPlayer makes it again.
    try {
        make();
    } catch (const assets::AssetError& e) {
        why = e.what();
        return true;
    }

    return false;
}

// Plays the bank file at `file`. Returns what it came to.
Tally play_bank(std::span<const std::uint8_t> file) {
    std::string why;

    if (refuses([&] { const taunter::LoadedBank bank(file); }, why)) {
        Tally tally;

        tally.left_out["bank refused: " + why] = 1;

        return tally;
    }

    test::Record record;
    const auto player = std::make_unique<BankPlayer>(file, record);

    player->play_each_alone();
    player->play_crowds();

    return player->tally();
}

// Plays every bank of the disc at `path`, several at once. Returns what it came to.
Tally play_disc(const std::string& path) {
    const std::vector<std::vector<std::uint8_t>> banks = find_banks(path);
    std::atomic<std::size_t> next{0};
    std::mutex lock;
    Tally total;  // Guarded by `lock`.

    std::printf("%s: %zu banks\n", path.c_str(), banks.size());

    {
        std::vector<JoiningThread> workers;

        // Two fewer than the computer has.
        for (unsigned n = 2; n < std::max(3u, std::thread::hardware_concurrency()); ++n) {
            workers.emplace_back([&] {
                // Ends with the last bank.
                for (std::size_t bank = next++; bank < banks.size(); bank = next++) {
                    const Tally tally = play_bank(banks[bank]);
                    const std::lock_guard guard(lock);

                    total.add(tally);
                }
            });
        }
    }

    return total;
}

// ---- Loading ----

// How long `load` takes, in milliseconds: the least of five times, as the others wait for something else
// too.
template <typename Load>
double milliseconds(const Load& load) {
    using Clock = std::chrono::steady_clock;
    double least = 1e9;

    // Each time from nothing.
    for (int n = 0; n < 5; ++n) {
        const Clock::time_point from = Clock::now();

        load();
        least =
            std::min(least, std::chrono::duration<double, std::milli>(Clock::now() - from).count());
    }

    return least;
}

// ---- What is left out ----

// What one disc came to.
struct LeftOut {
    std::size_t sounds = 0;  // The sounds played.
    std::size_t rare = 0;    // Those with grains or tones few have.
    std::size_t silent = 0;  // Those of them that were not heard.
    std::array<std::size_t, taunter::kUnsupportedKinds> undone{};  // What was left out, by kind.
};

// Returns whether a sound starts others, plays noise, or has a tone for the reverb alone.
bool is_rare(std::span<const assets::Grain> grains) {
    return std::ranges::any_of(grains, [](const assets::Grain& grain) {
        const bool family = grain.type == assets::GrainType::StartChildSound
                            || grain.type == assets::GrainType::StopChildSound
                            || grain.type == assets::GrainType::Branch;

        return family
               || (grain.is_tone()
                   && (grain.tone().flags & (assets::kToneNoise | assets::kToneReverbOnly)) != 0);
    });
}

// Plays each sound of the bank file at `file` for a second, and stops it.
// Adds to `total`.
void play_and_stop(std::span<const std::uint8_t> file, LeftOut& total) {
    std::unique_ptr<taunter::LoadedBank> bank = test::make_playable_bank(file);

    // No bank after all.
    if (bank == nullptr) {
        return;
    }

    const assets::SoundBank contents = assets::parse_sound_bank(file);
    const auto lanes = std::make_unique<taunter::CommandLanes>(&test::made_up_time);
    const auto events = std::make_unique<taunter::EventQueue>();
    const auto mixer = std::make_unique<test::StandInMixer>(*lanes, *events);
    const auto registry = std::make_unique<taunter::Registry>(*lanes, *events);
    const std::uint32_t handle = registry->add_bank(std::move(bank));
    std::vector<float> out(std::size_t{4'800} * 2);

    for (std::size_t sound = 0; sound < contents.sounds.size(); ++sound) {
        const bool rare = is_rare(contents.sound_grains(sound));
        const std::uint32_t playing =
            registry->play(handle, static_cast<std::int32_t>(sound), {0x400, 0, 0, 0});
        bool heard = false;

        // Ten times 100 ms, then until it is over, two seconds more at most.
        for (int n = 0; n < 30; ++n) {
            if (n == 10) {
                registry->stop(playing);
            }

            std::ranges::fill(out, 0.0f);
            mixer->render(out);
            registry->tick();
            heard = heard || std::ranges::any_of(out, [](float sample) { return sample != 0.0f; });

            if (n >= 10 && mixer->sequencer().sounds() == 0) {
                break;
            }
        }

        registry->stop_all();
        ++total.sounds;
        total.rare += rare ? 1 : 0;
        total.silent += rare && !heard ? 1 : 0;
    }

    const auto& counts = mixer->sequencer().library().unsupported_counts();

    for (std::size_t kind = 0; kind < counts.size(); ++kind) {
        total.undone[kind] += counts[kind];
    }
}

// Prints what is left out on the disc at `path`. Returns how much it is.
std::size_t print_left_out(const std::string& path) {
    constexpr std::array<const char*, taunter::kUnsupportedKinds> kNames{
        "tones without a voice",
        "tones of other banks",
        "sounds of other sounds",
        "words to a plug-in",
        "scripts without end"
    };
    LeftOut total;

    for (const std::vector<std::uint8_t>& file : find_banks(path)) {
        play_and_stop(file, total);
    }

    std::printf(
        "%s: %zu sounds, %zu of them rare (%zu not heard)\n",
        path.c_str(),
        total.sounds,
        total.rare,
        total.silent
    );
    std::size_t undone = 0;

    for (std::size_t kind = 0; kind < kNames.size(); ++kind) {
        std::printf("  left out: %zu %s\n", total.undone[kind], kNames[kind]);
        // The library has 48 voices too: a tone that gets none is as it should be.
        undone += kind == static_cast<std::size_t>(taunter::Unsupported::NoVoice)
                      ? 0
                      : total.undone[kind];
    }

    return undone;
}

// Returns a program with neither a disc nor mods.
taunter::Host no_host() {
    return {
        .disc_available = [] { return false; },
        .read_disc = [](std::uint64_t, void*, std::size_t) { return false; },
        .read_disc_some = [](std::uint64_t, void*, std::size_t) { return std::size_t{0}; },
        .mods_dir = []() -> const char* { return nullptr; },
        .mods_generation = [] { return 0u; },
    };
}

// Prints a line for each bank of the disc at `path`: its sounds, its file, and what loading it costs.
void time_loads(const std::string& path) {
    constexpr double kMega = 1024.0 * 1024.0;

    std::printf("sounds\tfile MB\tms\tMB\n");

    // One after the other, so that they do not hold each other up.
    for (const std::vector<std::uint8_t>& file : find_banks(path)) {
        std::string why;

        // What is refused is no bank.
        if (refuses([&] { const taunter::LoadedBank bank(file); }, why)) {
            continue;
        }

        const assets::SoundBank bank = assets::parse_sound_bank(file);
        std::size_t frames = 0;

        // Every sample once.
        for (const assets::SampleExtent& extent : bank.sample_extents) {
            frames += extent.samples();
        }

        // As at the game's call: the file kept for a save state as well.
        const double is = milliseconds([&] { taunter::BankLoader(no_host()).load(file); });

        std::printf(
            "%zu\t%.2f\t%.2f\t%.2f\n",
            bank.sounds.size(),
            static_cast<double>(file.size()) / kMega,
            is,
            static_cast<double>(file.size() + frames * sizeof(std::int16_t)) / kMega
        );
    }
}

// Prints what a disc came to.
void print(const Tally& tally) {
    std::printf(
        "  %zu sounds, %zu plays, %zu blocks, %zu silent alone, up to %zu voices\n",
        tally.sounds,
        tally.played,
        tally.blocks,
        tally.silent,
        tally.most_voices
    );
    std::printf("  grains by type:");

    // Every type there is, with how many.
    for (const auto& [type, count] : tally.grains) {
        std::printf(" %d:%zu", type, count);
    }

    std::printf("\n  volume groups:");

    // The groups the sounds name.
    for (const int group : tally.groups) {
        std::printf(" %d", group);
    }

    std::printf("\n");

    // What was left out.
    for (const auto& [kind, count] : tally.left_out) {
        // The others were not met.
        if (count != 0) {
            std::printf("  left out: %zu x %s\n", count, kind.c_str());
        }
    }
}

}  // namespace

// NOLINTNEXTLINE(bugprone-exception-escape): a tool; an exception ends it with a failure
int main(int argc, char** argv) {
    // CTest's word for skipped, should it ever be a test.
    if (argc < 2) {
        std::fprintf(stderr, "openrac_taunter_disc_banks DISC.iso [DISC.iso ...]\n");
        return 77;
    }

    // The other thing it does.
    if (std::string_view(argv[1]) == "--load") {
        // Each disc after it.
        for (int n = 2; n < argc; ++n) {
            time_loads(argv[n]);
        }

        return 0;
    }

    // And the third.
    if (std::string_view(argv[1]) == "--left-out") {
        std::size_t undone = 0;

        for (int n = 2; n < argc; ++n) {
            undone += print_left_out(argv[n]);
        }

        return undone != 0 ? 1 : 0;
    }

    // Each disc named.
    for (int n = 1; n < argc; ++n) {
        const Tally tally = play_disc(argv[n]);

        print(tally);

        // No bank on a disc is a mistake in its name.
        if (tally.sounds == 0) {
            return 77;
        }
    }

    return 0;
}
