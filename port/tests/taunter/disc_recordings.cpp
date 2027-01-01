// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Reads every recording of a disc as the engine does, piece by piece through its ring, and compares it
// with the recording decoded whole:
//
//   openrac_taunter_disc_recordings DISC.iso [DISC.iso ...]
//
// For whoever has a disc: it is no test of the suite, which needs none. It prints counts alone, never
// anything of the disc. Exits with 1 when anything differs, and with 77 without a disc.

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <mutex>
#include <span>
#include <string>
#include <thread>
#include <vector>

#include "common/joining_thread.h"
#include "taunter/formats/adpcm.h"
#include "taunter/formats/vag.h"
#include "taunter/streams/track.h"

using namespace openrac;
using taunter::Track;
using taunter::TrackState;

namespace {

constexpr std::size_t kSector = 2048;

// The disc's path. Written before any thread reads.
std::string g_path;

// Reads `size` bytes at `at` of the disc. Returns false when they are not all there.
bool read_disc(std::uint64_t at, void* dst, std::size_t size) {
    // Each thread its own.
    thread_local std::string tls_path;
    thread_local std::ifstream tls_disc;

    // Another disc than the last time.
    if (tls_path != g_path) {
        tls_path = g_path;
        tls_disc = std::ifstream(g_path, std::ios::binary);
    }

    tls_disc.clear();
    tls_disc.seekg(static_cast<std::streamoff>(at));
    tls_disc.read(static_cast<char*>(dst), static_cast<std::streamsize>(size));

    return static_cast<std::size_t>(tls_disc.gcount()) == size;
}

// Returns the program around a track.
taunter::Host host() {
    return {
        .disc_available = [] { return true; },
        .read_disc = &read_disc,
        .read_disc_some = [](std::uint64_t, void*, std::size_t) { return std::size_t{0}; },
        .mods_dir = []() -> const char* { return nullptr; },
        .mods_generation = [] { return 0u; },
    };
}

// Returns the sectors that begin with a VAG header.
std::vector<std::uint32_t> find_recordings() {
    constexpr std::size_t kAtOnce = 4096;
    std::vector<char> bytes(kAtOnce * kSector);
    std::ifstream disc(g_path, std::ios::binary);
    std::vector<std::uint32_t> found;

    // Eight megabytes at a time.
    for (std::uint32_t first = 0; disc; first += kAtOnce) {
        disc.read(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        const std::size_t sectors = static_cast<std::size_t>(disc.gcount()) / kSector;

        for (std::size_t n = 0; n < sectors; ++n) {
            if (std::memcmp(&bytes[n * kSector], "VAGp", 4) == 0) {
                found.push_back(first + static_cast<std::uint32_t>(n));
            }
        }
    }

    return found;
}

// Returns the recording at `sector` decoded whole; empty when it is none. `rate` is its header's.
std::vector<std::int16_t> decode_whole(std::uint32_t sector, std::uint32_t& rate) {
    std::vector<std::uint8_t> file(assets::kVagHeaderSize);
    const std::uint64_t at = std::uint64_t{sector} * kSector;

    // Whole; none is as long as 64 MiB.
    try {
        read_disc(at, file.data(), file.size());
        const std::uint32_t size = std::uint32_t{file[12]} << 24 | std::uint32_t{file[13]} << 16
                                   | std::uint32_t{file[14]} << 8 | file[15];

        if (size == 0 || size >= 64u << 20) {
            return {};
        }

        file.resize(file.size() + size);

        if (!read_disc(at, file.data(), file.size())) {
            return {};
        }

        const assets::VagFile vag = assets::parse_vag(file);

        rate = vag.header.sample_rate;

        return assets::decode_adpcm(vag.body);
    } catch (const assets::AssetError&) {
        return {};
    }
}

// Returns whether the recording at `sector` is `whole` when it is read in pieces, a mixer's quantum at a
// time; with `loop` for a second and a half longer than it is.
bool same(
    std::uint32_t sector, std::span<const std::int16_t> whole, std::uint32_t rate, bool loop
) {
    constexpr std::int64_t kPiece = 240;
    const taunter::Host disc = host();
    Track track({.sector = sector, .replacement = {}}, {}, loop);
    const auto size = static_cast<std::int64_t>(whole.size());
    const std::int64_t end = size + (loop ? taunter::kRingLength : 0);
    std::int64_t at = 0;
    std::vector<std::int16_t> piece(kPiece * 2);

    // The worker's part, then the mixer's.
    while (at < end && track.state() != TrackState::Failed) {
        track.work(disc);

        for (std::int64_t there = std::min(track.ring().written(), end); at < there;) {
            const std::int64_t count = std::min(kPiece, there - at);

            track.ring().copy(at, count, piece.data());

            // Both sides are the recording's one.
            for (std::int64_t n = 0; n < count * 2; ++n) {
                if (piece[static_cast<std::size_t>(n)]
                    != whole[static_cast<std::size_t>((at + n / 2) % size)]) {
                    return false;
                }
            }

            at += count;
            track.ring().let_go(at);
        }
    }

    return at == end && track.frames() == size && track.rate() == rate;
}

// Compares every recording of the disc. Returns how many differ, or -1 when it has none.
int compare_disc() {
    const std::vector<std::uint32_t> sectors = find_recordings();
    std::atomic<std::size_t> next{0};
    std::atomic<int> different{0};
    std::atomic<int> none{0};
    std::mutex lock;
    std::map<std::uint32_t, int> rates;  // Guarded by `lock`, as the three after it.
    std::size_t frames = 0;
    std::size_t longest = 0;
    std::size_t shortest = SIZE_MAX;

    {
        std::vector<JoiningThread> workers;

        // Two fewer than the computer has.
        for (unsigned n = 2; n < std::max(3u, std::thread::hardware_concurrency()); ++n) {
            workers.emplace_back([&] {
                // Ends with the last recording.
                for (std::size_t i = next++; i < sectors.size(); i = next++) {
                    std::uint32_t rate = 0;
                    const std::vector<std::int16_t> whole = decode_whole(sectors[i], rate);

                    // Neither engine plays it.
                    if (whole.empty()) {
                        ++none;
                        continue;
                    }

                    if (!same(sectors[i], whole, rate, false)
                        || !same(sectors[i], whole, rate, true)) {
                        ++different;
                    }

                    const std::lock_guard guard(lock);

                    ++rates[rate];
                    frames += whole.size();
                    longest = std::max(longest, whole.size());
                    shortest = std::min(shortest, whole.size());
                }
            });
        }
    }

    // Not a disc of these games.
    if (rates.empty()) {
        return -1;
    }

    std::printf(
        "%s: %zu recordings, %d of them none, %zu to %zu frames long, %.1f million frames: "
        "%d different\n  rates:",
        g_path.c_str(),
        sectors.size(),
        none.load(),
        shortest,
        longest,
        static_cast<double>(frames) / 1e6,
        different.load()
    );

    // With how many have each.
    for (const auto& [rate, count] : rates) {
        std::printf(" %u:%d", rate, count);
    }

    std::printf("\n");

    return different;
}

}  // namespace

// NOLINTNEXTLINE(bugprone-exception-escape): a tool; an exception ends it with a failure
int main(int argc, char** argv) {
    // CTest's word for skipped, should it ever be a test.
    if (argc < 2) {
        std::fprintf(stderr, "openrac_taunter_disc_recordings DISC.iso [DISC.iso ...]\n");
        return 77;
    }

    bool good = true;

    // Each disc named.
    for (int n = 1; n < argc; ++n) {
        g_path = argv[n];
        const int different = compare_disc();

        // No recording on a disc is a mistake in its name.
        if (different < 0) {
            return 77;
        }

        good = good && different == 0;
    }

    return good ? 0 : 1;
}
