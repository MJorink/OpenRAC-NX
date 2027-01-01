// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// How a recording is read and decoded piece by piece (track.h): the same frames as when it is decoded
// whole, since a piece begins with what the decoder remembers of the last.

#include "taunter/streams/track.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <exception>
#include <fstream>
#include <span>
#include <utility>
#include <vector>

#include "assets/bytes.h"
#include "common/log.h"
#include "taunter/formats/adpcm.h"
#include "taunter/formats/vag.h"
#include "taunter/formats/wav.h"

namespace openrac::taunter {
namespace {

// A disc's sector.
constexpr std::uint64_t kSectorBytes = 2048;
// A body as large as this is a damaged header, not a recording: 64 MiB.
constexpr std::uint32_t kMostBody = 64u * 1024 * 1024;
// The blocks of ADPCM decoded at a time: 163 ms at 44.1 kHz. The mixer begins with the first piece; the
// plan asks for 100 ms. START VALUE.
constexpr std::int64_t kPieceBlocks = 256;
constexpr std::int64_t kBlockFrames = assets::kAdpcmFrameSamples;
constexpr std::int64_t kPieceFrames = kPieceBlocks * kBlockFrames;
// The bytes of a WAV file that say what it is, unless a long chunk comes first.
constexpr std::size_t kWavHead = 65'536;

// Returns the 32-bit number at `at`, the highest byte first.
std::uint32_t big_endian(const std::uint8_t* at) {
    return std::uint32_t{at[0]} << 24 | std::uint32_t{at[1]} << 16 | std::uint32_t{at[2]} << 8
           | at[3];
}

// Reads the VAG header at `sector`. Returns the size of the body, or 0 when there is no header.
std::uint32_t read_header(const Host& host, std::uint32_t sector, std::uint32_t& rate) {
    std::array<std::uint8_t, assets::kVagHeaderSize> header{};

    // Its first four bytes are its name.
    if (!host.disc_available()
        || !host.read_disc(sector * kSectorBytes, header.data(), header.size())
        || std::memcmp(header.data(), "VAGp", 4) != 0) {
        return 0;
    }

    rate = big_endian(&header[0x10]);

    return big_endian(&header[0x0C]);
}

// Reads what the WAV file at `path` says it is. Throws assets::AssetError when it says nothing usable.
assets::WavFormat read_wav_format(const std::filesystem::path& path) {
    const auto format_in = [&](std::uintmax_t most) {
        std::ifstream input(path, std::ios::binary);
        std::vector<char> head(most);

        input.read(head.data(), static_cast<std::streamsize>(most));

        return assets::parse_wav_format(
            assets::ByteView(
                reinterpret_cast<const std::uint8_t*>(head.data()),
                static_cast<std::size_t>(input.gcount())
            )
        );
    };

    // At its start, unless a long chunk comes before its sound.
    try {
        return format_in(kWavHead);
    } catch (const assets::AssetError&) {
        return format_in(std::filesystem::file_size(path));
    }
}

// ---- The two kinds of file ----

// A VAG file on the disc: a header and mono ADPCM.
class VagReader final : public FileReader {
public:
    // Reads the `file` whose body is `blocks` ADPCM frames long.
    VagReader(const Host& host, const TrackFile& file, std::uint32_t rate, std::int64_t blocks)
        : m_host(host),
          m_body(file.sector * kSectorBytes + assets::kVagHeaderSize) {
        m_file = file;
        m_file.rate = rate;
        m_file.channels = 1;
        m_file.frames = blocks * kBlockFrames;
    }

    bool read(std::int64_t frames, std::int16_t* out) override {
        // What is left of the last block, then block after block.
        while (frames > 0) {
            // Another piece of the disc.
            if (m_left.empty() && !decode(std::min(frames, m_file.frames - m_at))) {
                return false;
            }

            const std::size_t count = std::min(static_cast<std::size_t>(frames), m_left.size());

            std::copy_n(m_left.begin(), count, out);
            m_left = m_left.subspan(count);
            out += count;
            frames -= static_cast<std::int64_t>(count);
        }

        return true;
    }

    void rewind() override {
        m_at = 0;
        m_left = {};
        m_history = {};
    }

private:
    // Decodes the blocks the next `frames` frames are in, a piece at most.
    bool decode(std::int64_t frames) {
        const std::int64_t blocks =
            std::min((frames + kBlockFrames - 1) / kBlockFrames, kPieceBlocks);
        const auto bytes = static_cast<std::size_t>(blocks) * assets::kAdpcmFrameBytes;
        const auto at = static_cast<std::uint64_t>(m_at / kBlockFrames) * assets::kAdpcmFrameBytes;

        // The disc was there when it was opened.
        if (!m_host.read_disc(m_body + at, m_bytes.data(), bytes)) {
            return false;
        }

        // The decoder goes on from what it remembers.
        for (std::int64_t block = 0; block < blocks; ++block) {
            const auto decoded = assets::decode_adpcm_frame(
                &m_bytes[static_cast<std::size_t>(block) * assets::kAdpcmFrameBytes], m_history
            );

            std::ranges::copy(decoded, m_frames.begin() + block * kBlockFrames);
        }

        m_at += blocks * kBlockFrames;
        m_left = std::span(m_frames).first(static_cast<std::size_t>(blocks * kBlockFrames));

        return true;
    }

    Host m_host;                     // The disc.
    std::uint64_t m_body;            // Where the body begins on it.
    std::int64_t m_at = 0;           // The frame after those decoded.
    assets::AdpcmHistory m_history;  // What the decoder remembers.
    std::array<std::uint8_t, static_cast<std::size_t>(kPieceBlocks) * assets::kAdpcmFrameBytes>
        m_bytes{};                                                                // As read.
    std::array<std::int16_t, static_cast<std::size_t>(kPieceFrames)> m_frames{};  // Decoded.
    std::span<const std::int16_t> m_left;  // Those of m_frames that were not read yet.
};

// A pack's WAV file: 16-bit numbers in one or two channels.
class WavReader final : public FileReader {
public:
    // Reads the replacement of `file`. Throws when it has no sound the game can play.
    explicit WavReader(const TrackFile& file) : m_input(file.replacement, std::ios::binary) {
        const assets::WavFormat format = read_wav_format(file.replacement);
        const std::uintmax_t size = std::filesystem::file_size(file.replacement);
        // Cut to the file when its header says more.
        const std::uintmax_t bytes =
            std::min<std::uintmax_t>(format.data_bytes, size - format.data_offset);

        m_file = file;
        m_file.rate = format.sample_rate;
        m_file.channels = format.channels;
        m_file.frames = static_cast<std::int64_t>(bytes / 2 / format.channels);
        m_data = static_cast<std::streamoff>(format.data_offset);

        // Nothing to play in place of the game's.
        if (m_file.frames == 0) {
            assets::fail("WAV: no sound in it");
        }

        rewind();
    }

    bool read(std::int64_t frames, std::int16_t* out) override {
        const std::size_t count =
            static_cast<std::size_t>(frames) * static_cast<std::size_t>(m_file.channels);

        m_bytes.resize(count * 2);
        m_input.read(
            reinterpret_cast<char*>(m_bytes.data()), static_cast<std::streamsize>(m_bytes.size())
        );

        // The low byte first, whatever the computer.
        for (std::size_t n = 0; n < count; ++n) {
            out[n] = static_cast<std::int16_t>(
                static_cast<std::uint16_t>(m_bytes[n * 2] | m_bytes[n * 2 + 1] << 8)
            );
        }

        return static_cast<std::size_t>(m_input.gcount()) == m_bytes.size();
    }

    void rewind() override {
        m_input.clear();
        m_input.seekg(m_data);
    }

private:
    std::ifstream m_input;              // The file.
    std::streamoff m_data = 0;          // Where its sound begins.
    std::vector<std::uint8_t> m_bytes;  // As read.
};

}  // namespace

void read_disc_header(const Host& host, TrackFile& file) {
    std::uint32_t rate = 0;
    const std::uint32_t size = read_header(host, file.sector, rate);

    // Without a header the game is told that it does not know.
    if (rate != 0) {
        file.rate = rate;
        file.frames = static_cast<std::int64_t>(size / assets::kAdpcmFrameBytes) * kBlockFrames;
    }
}

void read_pack_header(TrackFile& file) {
    // The worker says why when it cannot be played.
    try {
        const assets::WavFormat format = read_wav_format(file.replacement);

        file.channels = format.channels;
        file.rate = format.sample_rate;
        file.frames = static_cast<std::int64_t>(format.data_bytes / 2 / format.channels);
    } catch (const std::exception&) {
        return;
    }
}

std::unique_ptr<FileReader> open_file(const Host& host, const TrackFile& file) {
    // A pack's first.
    if (!file.replacement.empty()) {
        // One that cannot be played leaves the game's own.
        try {
            return std::make_unique<WavReader>(file);
        } catch (const std::exception& e) {
            log::warn(
                "audio mods: {}: {}; the stream stays the game's own",
                file.replacement.filename().string(),
                e.what()
            );
        }
    }

    std::uint32_t rate = 0;
    const std::uint32_t size = read_header(host, file.sector, rate);
    const std::int64_t blocks = size / assets::kAdpcmFrameBytes;
    std::uint8_t last = 0;

    // A header that is none, or a disc that ends before the recording does.
    if (rate == 0 || blocks == 0 || size >= kMostBody
        || !host.read_disc(
            file.sector * kSectorBytes + assets::kVagHeaderSize + size - 1, &last, 1
        )) {
        log::warn("music: no VAG stream at sector {}", file.sector);
        return nullptr;
    }

    return std::make_unique<VagReader>(host, file, rate, blocks);
}

// ---- The recording ----

Track::Track(TrackFile file, TrackFile left, bool loop)
    : m_file(std::move(file)),
      m_left_file(std::move(left)),
      m_loop(loop),
      m_ring(m_left_file.sector != 0 || m_file.channels == 2 ? 2 : 1) {}

bool Track::can_go() noexcept {
    m_given_up.store(true, std::memory_order_release);

    return m_let_go.load(std::memory_order_acquire);
}

void Track::fail() noexcept {
    m_state.store(TrackState::Failed, std::memory_order_release);
    say_let_go();
}

void Track::say_let_go() noexcept {
    m_let_go.store(true, std::memory_order_release);
}

bool Track::open(const Host& host) {
    m_reader = open_file(host, m_file);

    // Without the right side there is no recording; without the left one it is heard on both.
    if (m_reader == nullptr) {
        return false;
    }

    if (m_left_file.sector != 0) {
        m_left_reader = open_file(host, m_left_file);
    }

    m_rate = m_reader->file().rate;
    m_frames = m_reader->file().frames;

    return true;
}

bool Track::read_frames(std::span<std::int16_t> out) {
    const auto sides = static_cast<std::size_t>(m_ring.channels());
    const std::size_t frames = out.size() / sides;
    const auto width = static_cast<std::size_t>(m_reader->file().channels);
    std::vector<std::int16_t> right(frames * width);

    // The disc went, or the file.
    if (!m_reader->read(static_cast<std::int64_t>(frames), right.data())) {
        return false;
    }

    // Its first channel on the ring's first side, and its last on the last.
    for (std::size_t n = 0; n < frames; ++n) {
        out[n * sides] = right[n * width];
        out[n * sides + sides - 1] = right[n * width + width - 1];
    }

    // The one file has both sides.
    if (m_left_reader == nullptr) {
        return true;
    }

    // The left side's first channel, for as long as it lasts; after that the right one is heard on both.
    const auto left_width = static_cast<std::size_t>(m_left_reader->file().channels);
    const std::int64_t there = std::clamp<std::int64_t>(
        m_left_reader->file().frames - m_at, 0, static_cast<std::int64_t>(frames)
    );
    std::vector<std::int16_t> left(static_cast<std::size_t>(there) * left_width);

    // Nor without it.
    if (there > 0 && m_left_reader->read(there, left.data())) {
        for (std::size_t n = 0; n < static_cast<std::size_t>(there); ++n) {
            out[n * sides] = left[n * left_width];
        }
    }

    return true;
}

bool Track::decode_piece() {
    const auto sides = static_cast<std::size_t>(m_ring.channels());
    std::vector<std::int16_t> piece(static_cast<std::size_t>(kPieceFrames) * sides);
    std::int64_t done = 0;

    // To its end; a loop goes on from the beginning, more than once when it is short.
    while (done < kPieceFrames && m_at < m_frames) {
        const std::int64_t count = std::min(kPieceFrames - done, m_frames - m_at);

        // The disc went, or the file.
        if (!read_frames(
                std::span(piece).subspan(
                    static_cast<std::size_t>(done) * sides, static_cast<std::size_t>(count) * sides
                )
            )) {
            return false;
        }

        done += count;
        m_at += count;

        // Again.
        if (m_at == m_frames && m_loop) {
            m_at = 0;
            m_reader->rewind();

            if (m_left_reader != nullptr) {
                m_left_reader->rewind();
            }
        }
    }

    m_ring.write(std::span(piece).first(static_cast<std::size_t>(done) * sides));

    return true;
}

bool Track::work(const Host& host) {
    // It cannot be read.
    if (m_state.load(std::memory_order_relaxed) == TrackState::Failed) {
        return false;
    }

    // New.
    if (m_reader == nullptr && !open(host)) {
        m_state.store(TrackState::Failed, std::memory_order_release);
        return false;
    }

    const bool room = m_ring.room() >= kPieceFrames;

    // One piece at a time, so that no recording waits long for another.
    if (room && m_at < m_frames && !decode_piece()) {
        log::warn("music: the recording at sector {} cannot be read any more", m_file.sector);
        m_reader.reset();
        m_state.store(TrackState::Failed, std::memory_order_release);

        return false;
    }

    // There is enough to begin with.
    if (m_state.load(std::memory_order_relaxed) == TrackState::Opening) {
        m_state.store(TrackState::Ready, std::memory_order_release);
    }

    return room && m_at < m_frames;
}

}  // namespace openrac::taunter
