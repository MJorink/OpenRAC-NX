// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The stretcher (stretch.h).

#include "taunter/dsp/stretch.h"

#include <algorithm>
#include <cmath>

namespace openrac::taunter {
namespace {

// The frames taken from the source at a time: what a bus holds.
constexpr std::size_t kPiece = 200;
// The frames from one look for another place to the next, which is also what an attack is found by: 5 ms.
constexpr std::size_t kLook = 240;
// From so far off on it goes on from wherever is best: 10 ms; when something begins there: 12 ms.
constexpr double kFar = 480.0;
constexpr double kFarthest = 576.0;
// How alike two places have to be, and by how much less for each 5 ms it is late.
constexpr double kAlike = 0.97;
constexpr double kHurry = 0.5;
// It is quiet from 12 dB under what was loud on, and as quiet as it matters from 30 on.
constexpr double kQuiet = 12.0;
constexpr double kQuietRange = 18.0;
constexpr double kQuietShare = 1.2;
// Something begins where it gets louder by 9 dB within 5 ms; what is under -60 dB is nothing.
constexpr double kAttack = 8.0;
constexpr double kNothing = 1e-6;
// How much being of the wanted length counts beside being alike.
constexpr double kWanted = 0.02;
// How fast it slides to its place: 5 cents.
constexpr double kSlide = 0.003;

}  // namespace

bool Stretch::settled() const noexcept {
    return m_fade == 0 && std::abs(m_offset) < 1.0;
}

void Stretch::begin(StretchSource& source) noexcept {
    m_have = 0;
    m_at = 0;
    m_fade = 0;
    m_offset = 0.0;
    m_loud = 0.0;
    m_rest = 0;
    fill(source, 0, 1.0);
}

void Stretch::fill(StretchSource& source, std::size_t count, double speed) noexcept {
    const std::size_t wanted = m_at + count + kAhead;

    // What is behind it for good makes room.
    if (wanted + kPiece > kRoom) {
        const std::size_t oldest = m_fade > 0 ? std::min(m_at, m_from) : m_at;
        const std::size_t gone = oldest - std::min(oldest, kMost);
        const auto first = static_cast<std::ptrdiff_t>(gone);
        const auto last = static_cast<std::ptrdiff_t>(m_have);

        std::copy(m_frames.begin() + first, m_frames.begin() + last, m_frames.begin());
        std::copy(m_speeds.begin() + first, m_speeds.begin() + last, m_speeds.begin());
        m_have -= gone;
        m_at -= gone;
        m_from -= std::min(m_from, gone);
        fill(source, count, speed);
        return;
    }

    std::array<float, kPiece * 2> piece;

    // Piece by piece.
    while (m_have < wanted) {
        source.next(speed, piece);

        for (std::size_t n = 0; n < kPiece; ++n) {
            m_frames[m_have + n] = {piece[n * 2], piece[n * 2 + 1]};
            m_speeds[m_have + n] = static_cast<float>(speed);
        }

        m_have += kPiece;
    }
}

void Stretch::read(StretchSource& source, const StretchPace& pace, std::span<float> out) noexcept {
    // No more at once than is read ahead.
    for (std::size_t done = 0; done < out.size() / 2;) {
        const std::size_t count = std::min(kPiece, out.size() / 2 - done);

        fill(source, count, pace.settles ? pace.tempo - slide(pace.tempo) : 1.0);

        for (std::size_t n = done; n < done + count; ++n) {
            // Now and then, and not while it is on its way.
            if (--m_rest <= 0 && m_fade == 0 && !pace.settles) {
                m_rest = static_cast<std::int32_t>(kLook);
                consider(pace.aim);
            }

            const float speed = m_speeds[m_at];
            const Frame frame = next();

            out[n * 2] = frame[0];
            out[n * 2 + 1] = frame[1];
            m_offset += static_cast<double>(speed) - pace.tempo;
        }

        done += count;
    }
}

double Stretch::slide(double tempo) const noexcept {
    double off = m_offset;

    // Where the last frame there is will be: what is read already plays as it was read.
    for (std::size_t n = m_at; n < m_have; ++n) {
        off += static_cast<double>(m_speeds[n]) - tempo;
    }

    return std::clamp(off / static_cast<double>(kPiece), -kSlide, kSlide);
}

Stretch::Frame Stretch::next() noexcept {
    Frame frame = m_frames[m_at++];

    if (m_fade == 0) {
        return frame;
    }

    // From the one to the other, as loud all the way as two sounds so alike take.
    const double before = static_cast<double>(m_fade) / static_cast<double>(m_fades + 1);
    const double now = 1.0 - before;
    const double level =
        1.0 / std::sqrt(before * before + now * now + 2.0 * before * now * m_likeness);
    const Frame& old = m_frames[m_from++];

    for (std::size_t side = 0; side < 2; ++side) {
        frame[side] = frame[side] * static_cast<float>(now * level)
                      + old[side] * static_cast<float>(before * level);
    }

    --m_fade;

    return frame;
}

void Stretch::consider(double aim) noexcept {
    const double off = m_offset - aim;
    const double far = std::abs(off);

    // Near enough for the shortest.
    if (far < static_cast<double>(kLeast) / 2.0) {
        return;
    }

    const bool forward = off < 0.0;
    const Cut cut = find(forward, far);
    // By how much it is later than it could have been.
    const double late = far - static_cast<double>(cut.length) / 2.0;

    // As near as it was, or nearer, is where it goes.
    if (cut.length == 0 || (late < 0.0 && far < kFar)) {
        return;
    }

    const std::size_t to = forward ? m_at + cut.length : m_at - cut.length;
    const double here = std::max(power(m_at, kWindow), power(to, kWindow));

    m_loud = std::max(m_loud * kAlike, here);
    const double quiet =
        std::clamp((10.0 * std::log10(m_loud / here) - kQuiet) / kQuietRange, 0.0, 1.0);
    double needed = kAlike - late / static_cast<double>(kLook) * kHurry - quiet * kQuietShare;

    // Late, it has to; but a beginning can wait a little longer.
    if (far >= kFar) {
        needed = -1.0;
    }

    if (far < kFarthest && begins(std::min(m_at, to), std::max(m_at, to) + kWindow)) {
        return;
    }

    if (cut.likeness < needed) {
        return;
    }

    m_from = m_at;
    m_at = to;
    m_offset += (forward ? 1.0 : -1.0) * static_cast<double>(cut.length);
    m_fades = std::clamp(cut.length, kLook, kWindow);
    m_fade = m_fades;
    m_likeness = std::max(cut.likeness, 0.0);
}

Stretch::Cut Stretch::find(bool forward, double far) const noexcept {
    constexpr std::size_t kCoarse = 6;
    const std::size_t most = forward ? kMost : std::min(kMost, m_at);
    // Too far off for short ones: with those it would never get back.
    const std::size_t least =
        far < kFar ? kLeast : std::min(static_cast<std::size_t>(far - kFar / 2.0), kMost);
    // Where nothing is more alike than the rest, in silence or noise, one that takes it as far to the other side.
    const double wanted = std::min(far * 2.0, static_cast<double>(kMost));
    Cut best{.length = 0, .likeness = -2.0};
    double most_wanted = -2.0;
    const auto look = [&](std::size_t length, std::size_t step) {
        const double found = likeness(m_at, forward ? m_at + length : m_at - length, step);

        const double value =
            found
            - std::abs(static_cast<double>(length) - wanted) / static_cast<double>(kMost) * kWanted;

        if (value > most_wanted) {
            most_wanted = value;
            best = {length, found};
        }
    };

    // Roughly, then to the frame.
    for (std::size_t length = least; length <= most; length += kCoarse) {
        look(length, kCoarse);
    }

    if (best.length == 0) {
        return best;
    }

    const std::size_t from = std::max(least, best.length - kCoarse);
    const std::size_t to = std::min(most, best.length + kCoarse);

    most_wanted = -2.0;

    for (std::size_t length = from; length <= to; ++length) {
        look(length, 2);
    }

    return best;
}

double Stretch::likeness(std::size_t a, std::size_t b, std::size_t step) const noexcept {
    // Silence is like nothing.
    double both = 0.0;
    double one = 1e-9;
    double other = 1e-9;

    for (std::size_t n = 0; n < kWindow; n += step) {
        for (std::size_t side = 0; side < 2; ++side) {
            const auto x = static_cast<double>(m_frames[a + n][side]);
            const auto y = static_cast<double>(m_frames[b + n][side]);

            both += x * y;
            one += x * x;
            other += y * y;
        }
    }

    return both / std::sqrt(one * other);
}

double Stretch::power(std::size_t from, std::size_t count) const noexcept {
    constexpr std::size_t kStep = 3;
    double sum = 0.0;

    // Every third is enough.
    for (std::size_t n = 0; n < count; n += kStep) {
        const Frame& frame = m_frames[from + n];

        sum += static_cast<double>(frame[0] * frame[0] + frame[1] * frame[1]);
    }

    return sum * static_cast<double>(kStep) / static_cast<double>(count) + 1e-10;
}

bool Stretch::begins(std::size_t from, std::size_t to) const noexcept {
    std::size_t at = from >= kLook ? from - kLook : from;
    double before = power(at, kLook);

    // Each piece against the one before.
    for (at += kLook; at + kLook <= to; at += kLook) {
        const double now = power(at, kLook);

        if (now > kNothing && now > (before + kNothing / 10.0) * kAttack) {
            return true;
        }

        before = now;
    }

    return false;
}

}  // namespace openrac::taunter
