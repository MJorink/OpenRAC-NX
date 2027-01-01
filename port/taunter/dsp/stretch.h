// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Slows sound down, or speeds it up, and leaves its pitch as it is: it plays the sound as it is, and now and then
// repeats a short stretch of it, or leaves one out, where it is most like what follows. In a voice that is one beat of
// its pitch, so nothing of the voice is lost. The owner chose it by ear over two others (docs/taunter/PROGRESS.md, T4.6).

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace openrac::taunter {

// Gives the next frames of a sound, interleaved stereo at 48 kHz.
class StretchSource {
public:
    virtual ~StretchSource() = default;
    // Fills `out`, with the sound at `speed`, 1 being its own.
    virtual void next(double speed, std::span<float> out) noexcept = 0;
};

// How the next frames are to be.
struct StretchPace {
    double tempo = 1.0;    // Seconds of the sound in a second.
    double aim = 0.0;      // By how many frames the sound is to be ahead of where the tempo has it.
    bool settles = false;  // Repeats nothing any more, and slides to where the tempo has it.
};

// One sound's stretcher. It is never just where the tempo has it, for it moves by whole beats: some 5 ms from there as
// a rule, and offset() says how far. The mixer thread's: nothing here locks, waits, allocates or frees. Large, so on
// the heap.
class Stretch {
public:
    // Begins with `source`. The first frame it gives is the first that read() gives. Reads kAhead frames of it.
    void begin(StretchSource& source) noexcept;
    // Fills `out` with the sound; `source` is asked for what that takes.
    void read(StretchSource& source, const StretchPace& pace, std::span<float> out) noexcept;

    // Returns by how many frames the next one is ahead of where the tempos asked for have it; below 0 behind.
    [[nodiscard]] double offset() const noexcept { return m_offset; }

    // Returns whether it is where they have it, to a frame, and plays the sound just as it is.
    [[nodiscard]] bool settled() const noexcept;

    // The shortest and the longest stretch it repeats: 400 Hz to 60 Hz.
    static constexpr std::size_t kLeast = 120;
    static constexpr std::size_t kMost = 800;
    // What is compared: 12.5 ms.
    static constexpr std::size_t kWindow = 600;
    // What it reads ahead of where it is.
    static constexpr std::size_t kAhead = kMost + kWindow + 8;

private:
    using Frame = std::array<float, 2>;

    // A place to go on from.
    struct Cut {
        std::size_t length = 0;  // How far away; 0 for none.
        double likeness = 0.0;   // -1 to 1: how much the sound there is like the one here.
    };

    // Has `count` frames more than kAhead behind the place now, from `source` at `speed`.
    void fill(StretchSource& source, std::size_t count, double speed) noexcept;
    // Returns by how much slower than `tempo` the next frames are to be read for it to get to its place.
    [[nodiscard]] double slide(double tempo) const noexcept;
    // Goes on from another place when it is time for that.
    void consider(double aim) noexcept;
    // Returns the best place for that, behind or, with `forward`, ahead, when it is `far` frames off.
    [[nodiscard]] Cut find(bool forward, double far) const noexcept;
    // Returns how alike the kWindow frames from `a` and `b` are, both sides together, by every `step`th.
    [[nodiscard]] double likeness(std::size_t a, std::size_t b, std::size_t step) const noexcept;
    // Returns the mean power of `count` frames from `from`.
    [[nodiscard]] double power(std::size_t from, std::size_t count) const noexcept;
    // Returns whether something begins in the frames from `from` to `to`, which would be heard twice, or not at all.
    [[nodiscard]] bool begins(std::size_t from, std::size_t to) const noexcept;
    // Returns the next frame.
    Frame next() noexcept;

    // The frames there is room for.
    static constexpr std::size_t kRoom = 8'192;

    std::array<Frame, kRoom> m_frames{};  // The sound around the place now.
    std::array<float, kRoom> m_speeds{};  // At what speed each was read.
    std::size_t m_have = 0;               // How many there are.
    std::size_t m_at = 0;                 // The next one.
    std::size_t m_from = 0;               // The next one of where it was before, which still fades,
    std::size_t m_fade = 0;               // for so many frames
    std::size_t m_fades = 0;              // of so many.
    double m_likeness = 1.0;              // How alike the two are.
    double m_offset = 0.0;                // offset()'s.
    double m_loud = 0.0;                  // How loud it was lately.
    std::int32_t m_rest = 0;              // The frames until it considers another place.
};

}  // namespace openrac::taunter
