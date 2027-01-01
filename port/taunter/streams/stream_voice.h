// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Plays a recording from its ring, and the ones put after it without a gap. How far it moves is worked
// out in one order of steps, always the same: the game asks how much is left, and does
// what it does by that answer.

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

#include "taunter/dsp/ramp.h"
#include "taunter/dsp/resampler.h"
#include "taunter/streams/positions.h"
#include "taunter/streams/track.h"

namespace openrac::taunter {

// The recordings one after the other in a stream. The games put one behind another (assumed); more than
// this the game's thread refuses.
constexpr std::size_t kMostParts = 16;

// How loud a stream is over some frames.
struct StreamLoudness {
    double volume = 1.0;      // Its own volume with its group's, 1 being the recording's.
    double eased_from = 1.0;  // The port's gain on its group at the block's first frame.
    double eased_by = 0.0;    // How much that changes a frame.
    std::size_t at = 0;       // Which frame of the block these begin with.
    int pan = 0;              // The turn of a pair, or the pan of a mono recording.
    bool place = false;       // The third library positions each voice.
    bool mono = false;        // Both sides whole, on each side.
    bool one_voice = false;   // A mono recording on one voice takes the pan.
};

// At what tempo a stream plays over some frames, and how.
struct StreamPace {
    double tempo = 1.0;  // Seconds of the recording in a second.
    // The same frames, interleaved, slowed or hastened with their pitch as it was (dsp/stretch.h); empty
    // while the pitch goes with the tempo.
    std::span<const float> stretched;
    Ramp stretch{0.0f};  // From the one way, at 0, to the other, at 1.
};

// One stream. A value type, so that a copy can play on for a moment where this one was stopped; the
// mixer thread's. Nothing here locks, waits, allocates or frees.
class StreamVoice {
public:
    // Starts `track`, which plays again and again when `loop`, as the stream `stream`, which had
    // `before` recordings already. What it played before has been taken with take_over().
    void start(std::uint32_t stream, Track* track, bool loop, std::uint32_t before) noexcept;
    // Puts `track` after what there is; a loop then ends with its pass.
    void chain(Track* track, bool loop) noexcept;

    // Adds the next frames to `out`, interleaved stereo, read by `resampler`. It may end on the way.
    void add_to(
        const Resampler& resampler,
        const StreamLoudness& loudness,
        std::span<float> out,
        StreamPace pace = {}
    ) noexcept;
    // Leaves out the next `seconds` of the recording that plays, as many of them as are decoded, takes
    // those off `seconds`, and comes up from silence behind them. Returns whether that is all: no second
    // is left, or nothing of the recording.
    bool jump(double& seconds) noexcept;
    // Returns how many seconds of the recording that plays are decoded ahead; many when that is all of it.
    [[nodiscard]] double read_ahead() const noexcept;

    // Returns whether it stands because its ring is dry.
    [[nodiscard]] bool dry() const noexcept { return m_waits; }

    // Has it play just as its recording is: a copy, for whoever makes more of it.
    void play_plain() noexcept;
    // Gives the frames that are read back to their ring. For the voice itself, never for a copy.
    void let_go() noexcept;

    // Returns the next recording this is done with, or null when there is no other. It does not look at
    // it again.
    Track* take_over() noexcept;
    // Has it come up from silence when it goes on: it is paused here.
    void fade_in() noexcept;

    // Returns whether anything of it was heard, and it does not wait for its ring.
    [[nodiscard]] bool audible() const noexcept {
        return active() && m_played > 0.0 && !m_waits && m_fade.now() > 0.0f;
    }

    // Has it be done with all of them: nothing plays any more.
    void end() noexcept;

    // Returns the stream's number, 0 for none.
    [[nodiscard]] std::uint32_t stream() const noexcept { return m_stream; }

    // Returns whether it has something to play, or waits for it.
    [[nodiscard]] bool active() const noexcept { return m_parts != 0; }

    // Returns how far it is at the mix's frame `frame`.
    [[nodiscard]] StreamPosition position(std::int64_t frame) const noexcept {
        return {
            m_stream, m_over_count, m_position, static_cast<std::int64_t>(m_played), frame, m_tempo
        };
    }

    // Returns how much of its recordings it has played in all, in seconds.
    [[nodiscard]] double played() const noexcept { return m_played / 48'000.0; }

    // Returns the frames it stood silent because its ring was dry, once it goes on; else 0.
    std::uint32_t take_gap() noexcept;

private:
    // A recording in the queue.
    struct Part {
        Track* track = nullptr;  // Lent.
        bool loop = false;       // Again and again, until another is behind it.
    };

    // The frames kept in m_window: what the filter looks back on, those of a piece at the highest
    // speed, and what it looks ahead for.
    static constexpr std::int64_t kWindow = 512;

    // Returns the recording that plays.
    [[nodiscard]] Part& front() noexcept { return m_queue[m_first]; }

    // Lets the recording that plays go, and goes on with the next.
    void drop_front() noexcept;
    // Forgets what was read: the next recording begins after silence.
    void clear_window() noexcept;
    // Reads on until the window has frame `last` of the recording that plays, or its ring is dry.
    void read_on(std::int64_t last) noexcept;
    // Returns a run of frames that follow the ones in the window, `count` at most, by writing them to
    // `out`; 0 when they are not decoded yet.
    std::int64_t next_frames(std::int64_t count, std::int16_t* out) noexcept;
    // The same with silence, for want of a next recording.
    std::int64_t blank(std::int64_t count, std::int16_t* out) noexcept;
    // Returns how many of the next `frames` output frames can be played now, a few dozen at most.
    std::size_t ready_frames(std::size_t frames, double step) noexcept;
    // Fades out before the ring runs dry within the next `frames` frames, and in once it has some again.
    void mind_the_ring(std::size_t frames, double step) noexcept;
    // Writes `out`'s frames, all of which can be played, as `resampler` reads them, or as they are in
    // `pace`, or both on the way from one to the other; `at` is the first one's place there.
    void read_filtered(
        const Resampler& resampler,
        double step,
        StreamPace& pace,
        std::size_t at,
        std::span<float> out
    ) noexcept;
    // Adds `frames` to `out`, `at` being their place in the block, at the loudness they are to have.
    void add_loud(
        const StreamLoudness& loudness,
        std::size_t at,
        std::span<const float> frames,
        std::span<float> out
    ) noexcept;
    // At the end of the recording that plays: again from its beginning, or the next.
    void turn() noexcept;

    std::uint32_t m_stream = 0;               // The stream's number.
    std::array<Part, kMostParts> m_queue{};   // The recordings, used in turn.
    std::size_t m_first = 0;                  // The one that plays.
    std::size_t m_parts = 0;                  // How many there are.
    std::array<Track*, kMostParts> m_over{};  // Those it is done with, until take_over().
    std::size_t m_over_waiting = 0;           // How many of them.
    std::uint32_t m_over_count = 0;           // How many there were in all.

    double m_position = 0.0;  // Where it is, in frames of the recording that plays.
    std::int64_t m_pass = 0;  // How often that one has been through.
    double m_tempo = 1.0;     // The tempo of the last frames.
    double m_played = 0.0;    // How much it has played, in frames of 48 kHz at its own tempo.

    // The frames around the position, stereo: frame 0 of the recording that plays, in this pass, is at
    // m_origin, and m_have are there.
    std::array<std::int16_t, static_cast<std::size_t>(kWindow) * 2> m_window{};
    std::int64_t m_origin = 0;
    std::int64_t m_have = 0;
    std::int64_t m_blank =
        0;  // How many of the last ones are silence for want of a next recording.

    // 1 while it plays, 0 while the ring is dry, and the way between; also up from 0 after a pause.
    Ramp m_fade;
    Ramp m_volume;            // StreamLoudness::volume, on its way.
    Ramp m_mono{0.0f};        // The same for StreamLoudness::mono, 1 for mono.
    bool m_waits = false;     // True while it is dry.
    std::uint32_t m_gap = 0;  // The frames it has been, until take_gap().
};

}  // namespace openrac::taunter
