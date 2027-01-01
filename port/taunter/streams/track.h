// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// One recording as three threads see it: the game's makes it from what its header says, the decode
// worker fills its ring, and the mixer plays from that. What it is made of (a VAG file on the disc, two
// of them for stereo, or a pack's WAV in place of either) only the worker knows.

#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>

#include "taunter/api/types.h"
#include "taunter/control/lent_objects.h"
#include "taunter/streams/frame_ring.h"

namespace openrac::taunter {

// One file of a recording: where it is, and what its header, or its pack's, says.
struct TrackFile {
    std::uint32_t sector = 0;           // On the disc; 0 for no file.
    std::filesystem::path replacement;  // A pack's WAV to play instead; empty for none.
    std::uint32_t rate = 44'100;        // In hertz.
    int channels = 1;                   // 1; a pack's may have 2.
    std::int64_t frames = 0;            // Its length; 0 when there is no header.
};

// Reads the header of the VAG file at `sector` of the disc into the file's rate and length. Without
// one, or without a disc, those stay as they are.
void read_disc_header(const Host& host, TrackFile& file);
// Reads the format of the file's replacement the same way; one with no sound in it changes nothing.
void read_pack_header(TrackFile& file);

// Reads one file piece by piece, from its beginning. The worker's.
class FileReader {
public:
    virtual ~FileReader() = default;

    // Returns its rate, its channels and its length, exactly.
    [[nodiscard]] const TrackFile& file() const noexcept { return m_file; }

    // Writes its next `frames` frames, which it has, to `out`, in its channels. Returns false when
    // they cannot be read after all.
    virtual bool read(std::int64_t frames, std::int16_t* out) = 0;
    // Goes back to the beginning.
    virtual void rewind() = 0;

protected:
    TrackFile m_file;  // What it reads.
};

// Opens `file`: its replacement, or, with a line in the log when that cannot be played, the disc's.
// Returns null when there is no sound in either.
std::unique_ptr<FileReader> open_file(const Host& host, const TrackFile& file);

// How far a track is.
enum class TrackState : std::uint8_t {
    Opening,  // The worker has not got a first piece of it yet.
    Ready,    // It can be played.
    Failed,   // It cannot be read.
};

// The recording. The game's thread makes and frees it (Recordings); the mixer has it lent.
class Track final : public LentObject {
public:
    // A recording of `file`, the right side of `left` when that is one too, that plays again and again
    // when `loop`. `file` has its header's numbers.
    Track(TrackFile file, TrackFile left, bool loop);

    // ---- Any thread ----

    // Returns how far it is.
    [[nodiscard]] TrackState state() const noexcept {
        return m_state.load(std::memory_order_acquire);
    }

    // Returns the frames it plays a second, and how many it has: its header's until it is Ready.
    [[nodiscard]] std::uint32_t rate() const noexcept {
        return state() == TrackState::Ready ? m_rate : m_file.rate;
    }

    [[nodiscard]] std::int64_t frames() const noexcept {
        return state() == TrackState::Ready ? m_frames : m_file.frames;
    }

    // Returns whether it plays again from its beginning at its end.
    [[nodiscard]] bool loops() const noexcept { return m_loop; }

    // Returns its frames: those of a loop go on past its end, again from its beginning.
    [[nodiscard]] FrameRing& ring() noexcept { return m_ring; }

    [[nodiscard]] const FrameRing& ring() const noexcept { return m_ring; }

    // ---- The game's thread ----

    // Has it not read any more: the mixer is done with it. Returns whether the worker is too.
    [[nodiscard]] bool can_go() noexcept override;
    // Marks it as one that cannot be read, in place of giving it to a worker.
    void fail() noexcept;

    // ---- The worker ----

    // Opens it, and fills its ring as far as there is room and it has frames. Returns whether there is
    // more to do at once.
    bool work(const Host& host);

    // Returns whether the game has given it up; the worker then forgets it and says so.
    [[nodiscard]] bool given_up() const noexcept {
        return m_given_up.load(std::memory_order_acquire);
    }

    void say_let_go() noexcept;

private:
    // Opens the files. Returns false when there is no sound.
    bool open(const Host& host);
    // Decodes the next piece into the ring, which has room for it. Returns false when it cannot be read.
    bool decode_piece();
    // Reads the next frames, no more than there are to its end, in the ring's channels.
    bool read_frames(std::span<std::int16_t> out);

    TrackFile m_file;                           // As the game asked for it; not changed.
    TrackFile m_left_file;                      // The left side's, or none.
    const bool m_loop;                          // Plays again and again.
    std::unique_ptr<FileReader> m_reader;       // The worker's: the file, or the right side.
    std::unique_ptr<FileReader> m_left_reader;  // The worker's: the left side, or null.
    std::int64_t m_at = 0;                      // The worker's: the frame it is at.
    std::uint32_t m_rate = 0;                   // Written before m_state leaves Opening.
    std::int64_t m_frames = 0;                  // The same.
    FrameRing m_ring;                           // From the worker to the mixer.
    std::atomic<TrackState> m_state{TrackState::Opening};  // Stored by the worker, or by fail().
    std::atomic<bool> m_given_up{false};                   // Stored by the game's thread.
    std::atomic<bool> m_let_go{false};                     // Stored by the worker, or by fail().
};

}  // namespace openrac::taunter
