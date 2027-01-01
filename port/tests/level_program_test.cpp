// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Deadlocked's level programs read from a made disc (game/common/program/levels.cpp): the table of
// contents from sector 1001, its level table, a level header of 0xC68 bytes and the level data, whose
// second range is the program. Its layout is extractor/wads.py's; no byte of a real disc.

#include <chrono>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <utility>
#include <vector>

#include "openrac/elf.h"
#include "openrac/game_host.h"
#include "openrac/guest.h"
#include "program/program.h"
#include "tests/check.h"
#include "tests/disc/synthetic_disc.h"

namespace fs = std::filesystem;

// The game levels.cpp reads for, as a program's generated C defines it.
extern "C" const openrac_game_info openrac_game =
    {"rac4-ntsc", "Ratchet: Deadlocked (NTSC-U)", "rac4", "SCUS_974.65", 60, nullptr, 60};

namespace openrac::program {
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables): main.cpp's, as program.h declares it
Options g_options;

std::string program_name() {
    return "openrac-rac4-ntsc";
}
}  // namespace openrac::program

namespace openrac::runtime {
// There is no copy of the decompiler's: each program comes from the disc.
bool read_file(const fs::path&, std::vector<std::uint8_t>*) {
    return false;
}
}  // namespace openrac::runtime

namespace {

using openrac::test::kSs;
using openrac::test::put32;

// The pieces the runtime was handed: the level, the address and the bytes.
struct Piece {
    int level;
    gaddr base;
    std::vector<std::uint8_t> bytes;
};

// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables): the C stub's record
std::vector<Piece> g_pieces;

constexpr std::size_t kToc = 1001 * kSs;
constexpr std::uint32_t kGlobalHeader = 0x68;
constexpr std::uint32_t kEntry = 0x004E1418;

// Writes a record of `size` bytes of `fill` at `at` and returns where the next goes.
std::size_t record(
    std::vector<std::uint8_t>& image,
    std::size_t at,
    std::uint32_t address,
    std::uint32_t size,
    std::uint32_t entry,
    std::uint8_t fill
) {
    put32(image, at, address);
    put32(image, at + 4, size);
    put32(image, at + 8, 1);
    put32(image, at + 12, entry);
    std::memset(image.data() + at + 16, fill, size);
    return at + 16 + size;
}

// Writes level `level`: its row in the level table, its header at sector `header` and its data
// `data` sectors into the file at sector `file`.
void level(
    std::vector<std::uint8_t>& image,
    std::size_t row,
    int level,
    std::uint32_t header,
    std::uint32_t file,
    std::uint8_t fill
) {
    constexpr std::uint32_t kData = 3;
    const std::size_t table = kToc + kGlobalHeader + 8;  // a global header, then padding
    const std::size_t head = header * kSs;
    const std::size_t data = (file + kData) * kSs;

    // The level's header is the second of its three pairs; the others are other kinds of header.
    put32(image, table + row * 24, 1010);
    put32(image, table + row * 24 + 4, 1);
    put32(image, table + row * 24 + 8, header);
    put32(image, table + row * 24 + 12, 2);
    put32(image, head, 0xC68);
    put32(image, head + 4, file);
    put32(image, head + 8, level);
    put32(image, head + 0x10, 0x7777);  // where Up Your Arsenal keeps the data's sector
    put32(image, head + 0x18, kData);

    // The level data: a range that is not the program's, then the program's.
    put32(image, data, 0x40);
    put32(image, data + 4, 8);
    put32(image, data + 8, 0x100);
    std::size_t end = record(image, data + 0x100, 0x0021E180, 32, kEntry, fill);

    end = record(image, end, 0x003BF200, 64, kEntry, static_cast<std::uint8_t>(fill + 1));
    put32(image, data + 12, end - (data + 0x100));
}

// A disc with a global header, padding and two levels, as an image at <data>/iso_data/rac4.
void write_disc(const fs::path& data) {
    std::vector<std::uint8_t> image =
        openrac::test::make_iso(1200, {{"SYSTEM.CNF", openrac::test::system_cnf("SCUS_974.65")}});

    put32(image, kToc, kGlobalHeader);
    put32(image, 1010 * kSs, 0x1018);
    level(image, 0, 1, 1020, 1100, 0x10);
    level(image, 1, 44, 1030, 1120, 0x40);
    fs::create_directories(data / "iso_data");
    std::ofstream(data / "iso_data" / "rac4", std::ios::binary)
        .write(
            reinterpret_cast<const char*>(image.data()), static_cast<std::streamsize>(image.size())
        );
}

}  // namespace

extern "C" {

// Records a piece of a program, as the runtime keeps it.
void openrac_guest_add_level_program(
    int level, gaddr base, const std::uint8_t* bytes, std::uint32_t size
) {
    g_pieces.push_back({level, base, {bytes, bytes + size}});
}

void openrac_guest_clear_level_programs(void) {
    g_pieces.clear();
}

}  // extern "C"

int main() {
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const fs::path data =
        fs::temp_directory_path() / ("openrac-level-program-" + std::to_string(stamp));

    write_disc(data);
    openrac::program::g_options.data = data;

    // Each level's own program, both its pieces, by the number in the level's header.
    openrac::program::load_level_program(44);
    CHECK(g_pieces.size() == 2);

    // Read only when both are there; the count above says when they are not.
    if (g_pieces.size() == 2) {
        CHECK(g_pieces[0].level == 44 && g_pieces[0].base == 0x0021E180);
        CHECK(g_pieces[0].bytes == std::vector<std::uint8_t>(32, 0x40));
        CHECK(g_pieces[1].base == 0x003BF200);
        CHECK(g_pieces[1].bytes == std::vector<std::uint8_t>(64, 0x41));
    }

    g_pieces.clear();
    openrac::program::load_level_program(1);
    CHECK(g_pieces.size() == 2 && g_pieces[0].bytes == std::vector<std::uint8_t>(32, 0x10));

    // The front end is no level: host/program.c hands its program over.
    g_pieces.clear();
    openrac::program::load_level_program(99);
    CHECK(g_pieces.empty());

    std::error_code ignored;
    fs::remove_all(data, ignored);

    return openrac::test::result();
}
