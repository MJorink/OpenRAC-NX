// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Finds a bank file's end and reads it (bank_loader.h).

#include "taunter/control/bank_loader.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstring>
#include <vector>

#include "assets/bytes.h"
#include "common/log.h"
#include "taunter/formats/sound_bank.h"

namespace openrac::taunter {
namespace {

// A bank file begins with its type and its number of parts, then each part's offset and size, all 32-bit
// (docs/engine/formats/SOUND_BANKS.md). More parts than this is no bank.
constexpr std::size_t kHeadBytes = 8;
constexpr std::size_t kPartBytes = 8;
constexpr std::size_t kMostParts = 8;
// No bank is as large as this, many times the largest of the three games; a head that says so is none.
constexpr std::size_t kMostBytes = std::size_t{64} << 20;
// A disc sector.
constexpr std::uint64_t kSectorBytes = 2048;

// Returns the 32-bit word at `at` of `bytes`, little-endian as the console and every computer the port
// runs on.
std::uint32_t word(std::span<const std::uint8_t> bytes, std::size_t at) {
    std::uint32_t value = 0;

    std::memcpy(&value, &bytes[at], sizeof value);

    return value;
}

// Returns the length of the bank file that begins with `head`, or 0 when that is not the head of one.
std::size_t bank_bytes(std::span<const std::uint8_t> head) {
    // Not even the number of parts.
    if (head.size() < kHeadBytes) {
        return 0;
    }

    const std::size_t parts = word(head, 4);

    // None, too many, or a table that is cut short.
    if (parts == 0 || parts > kMostParts || head.size() < kHeadBytes + parts * kPartBytes) {
        return 0;
    }

    std::size_t end = 0;

    // The file ends where the last of its parts does.
    for (std::size_t at = kHeadBytes; at < kHeadBytes + parts * kPartBytes; at += kPartBytes) {
        end = std::max(end, std::size_t{word(head, at)} + word(head, at + 4));
    }

    return end <= kMostBytes ? end : 0;
}

// Returns what `read` makes of the bank file at the start of `bytes`; or nothing, with a warning in the log, when
// there is none.
template <typename Read>
auto read_bank(std::span<const std::uint8_t> bytes, const Read& read) -> decltype(read(bytes)) {
    const std::size_t size = bank_bytes(bytes);

    // No head, or one that names more than there is.
    if (size == 0 || size > bytes.size()) {
        log::warn("sound: a bank with a bad header");
        return {};
    }

    // What the reader refuses is no bank either.
    try {
        return read(bytes.first(size));
    } catch (const assets::AssetError& e) {
        log::warn("sound: bank not loaded: {}", e.what());
        return {};
    }
}

}  // namespace

std::unique_ptr<LoadedBank> BankLoader::load(std::span<const std::uint8_t> bytes) {
    return read_bank(bytes, [this](std::span<const std::uint8_t> file) {
        return std::make_unique<LoadedBank>(file, &packs());
    });
}

std::unique_ptr<LoadedBank> BankLoader::load_from_disc(std::uint32_t sector, std::uint32_t offset) {
    const std::vector<std::uint8_t> file = read_file(sector, offset);

    return file.empty() ? nullptr : load(file);
}

bool BankLoader::has_bank(std::span<const std::uint8_t> bytes) {
    return read_bank(bytes, [](std::span<const std::uint8_t> file) {
        (void)assets::parse_sound_bank(file);

        return true;
    });
}

bool BankLoader::has_bank_on_disc(std::uint32_t sector, std::uint32_t offset) const {
    const std::vector<std::uint8_t> file = read_file(sector, offset);

    return !file.empty() && has_bank(file);
}

std::vector<std::uint8_t> BankLoader::read_file(std::uint32_t sector, std::uint32_t offset) const {
    // The game runs without its disc in some tests.
    if (!m_host.disc_available()) {
        return {};
    }

    const std::uint64_t at = sector * kSectorBytes + offset;
    std::array<std::uint8_t, kHeadBytes + kMostParts * kPartBytes> head{};
    std::vector<std::uint8_t> file;

    // The head says how long the file is.
    if (m_host.read_disc(at, head.data(), head.size())) {
        file.resize(bank_bytes(head));
    }

    // No head, or a disc that ends before the file does.
    if (file.empty() || !m_host.read_disc(at, file.data(), file.size())) {
        log::warn("sound: no bank at sector {} + {}", sector, offset);
        return {};
    }

    return file;
}

TrackFile BankLoader::find_recording(std::uint32_t sector) {
    TrackFile file{.sector = sector, .replacement = {}};

    // Its read fails later.
    if (!m_host.disc_available()) {
        return file;
    }

    read_disc_header(m_host, file);

    // The game's sound as the disc has it: the most there are.
    if (packs().empty()) {
        return file;
    }

    std::vector<std::uint8_t> start(audio::kStreamKeyBytes);

    // Near the disc's end there is less.
    start.resize(m_host.read_disc_some(sector * kSectorBytes, start.data(), start.size()));
    file.replacement = packs().stream(start);

    // This one is.
    if (!file.replacement.empty()) {
        log::info(
            "audio mods: the stream at sector {} plays {}",
            sector,
            file.replacement.filename().string()
        );
        read_pack_header(file);
    }

    return file;
}

const audio::SoundReplacements& BankLoader::packs() {
    const unsigned generation = m_host.mods_generation();

    // Read once for each mods folder.
    if (m_packs_generation != generation) {
        const char* const folder = m_host.mods_dir();

        m_packs_generation = generation;
        m_packs =
            folder != nullptr ? audio::SoundReplacements::read(folder) : audio::SoundReplacements();
    }

    return m_packs;
}

}  // namespace openrac::taunter
