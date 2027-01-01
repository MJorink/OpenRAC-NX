// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// A recording's way from its ring to the mix (stream_voice.h).

#include "taunter/streams/stream_voice.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "taunter/sequencer/volume.h"

namespace openrac::taunter {
namespace {

// The output's rate.
constexpr double kRate = 48'000.0;
// The output frames played at a time.
constexpr std::size_t kPiece = 64;
// The frames the widest filter looks back and ahead (dsp/sinc.h).
constexpr std::int64_t kBack = sinc::kBefore;
constexpr std::int64_t kAhead = sinc::kTaps - sinc::kBefore - 1;
// How much of a recording has to be there before it goes on after a gap: a tenth of a second.
constexpr double kEnough = 0.1;

}  // namespace

// ---- What it plays ----

void StreamVoice::start(
    std::uint32_t stream, Track* track, bool loop, std::uint32_t before
) noexcept {
    *this = StreamVoice();
    m_stream = stream;
    m_over_count = before;
    m_queue[0] = {track, loop};
    m_parts = 1;
    clear_window();
}

void StreamVoice::chain(Track* track, bool loop) noexcept {
    std::int64_t end = m_origin;

    // What was read of the last one's next pass, or of the silence after it, is not what comes now. The
    // window is shorter than two recordings, or they are short.
    for (std::size_t n = 0; n < m_parts; ++n) {
        end += m_queue[(m_first + n) % kMostParts].track->frames();
    }

    m_have = std::min(m_have - std::exchange(m_blank, 0), end);
    m_queue[(m_first + m_parts - 1) % kMostParts].loop = false;
    m_queue[(m_first + m_parts) % kMostParts] = {track, loop};
    ++m_parts;
}

void StreamVoice::drop_front() noexcept {
    m_over[m_over_waiting++] = std::exchange(front().track, nullptr);
    ++m_over_count;
    m_first = (m_first + 1) % kMostParts;
    --m_parts;
    m_pass = 0;
}

void StreamVoice::fade_in() noexcept {
    // One that waits does so by itself.
    if (!m_waits) {
        m_fade = Ramp(0.0f);
        m_fade.go_to(1.0f, kPauseFade);
    }
}

void StreamVoice::end() noexcept {
    // One after the other.
    while (m_parts > 0) {
        drop_front();
    }
}

Track* StreamVoice::take_over() noexcept {
    return m_over_waiting > 0 ? m_over[--m_over_waiting] : nullptr;
}

std::uint32_t StreamVoice::take_gap() noexcept {
    return m_waits ? 0 : std::exchange(m_gap, 0);
}

// ---- The window ----

void StreamVoice::clear_window() noexcept {
    // Silence before the first frame, for the filter to look back on.
    std::fill_n(m_window.begin(), kBack * 2, std::int16_t{0});
    m_origin = kBack;
    m_have = kBack;
    m_blank = 0;
}

std::int64_t StreamVoice::next_frames(std::int64_t count, std::int16_t* out) noexcept {
    const std::int64_t size = front().track->frames();
    const std::int64_t at = m_have - m_origin;
    const bool alone = m_parts == 1;
    // Past its end is the next recording, unless this one begins again.
    const bool past = at >= size && !(front().loop && alone);
    const Part next = past && !alone ? m_queue[(m_first + 1) % kMostParts] : Part{};
    const Part& from = past ? next : front();
    const std::int64_t first = past ? at - size : m_pass * size + at;

    // None, or none yet: silence, which is read again at the turn. What comes after silence is silence
    // until then.
    if (m_blank > 0 || from.track == nullptr || from.track->state() != TrackState::Ready) {
        return blank(count, out);
    }

    // In a loop with nothing behind it the ring goes on; else only to the recording's end.
    if (!from.loop || m_parts > (past ? 2u : 1u)) {
        const std::int64_t end = past ? from.track->frames() : m_pass * size + size;

        // A very short one, and a third behind it.
        if (first >= end) {
            return blank(count, out);
        }

        count = std::min(count, end - first);
    }

    count = std::clamp<std::int64_t>(from.track->ring().written() - first, 0, count);
    from.track->ring().copy(first, count, out);

    return count;
}

std::int64_t StreamVoice::blank(std::int64_t count, std::int16_t* out) noexcept {
    std::fill_n(out, count * 2, std::int16_t{0});
    m_blank += count;

    return count;
}

void StreamVoice::read_on(std::int64_t last) noexcept {
    // Until it is there, or not decoded yet.
    while (m_have - m_origin <= last) {
        const std::int64_t keep =
            std::min(m_origin + static_cast<std::int64_t>(m_position) - kBack, m_have);

        // Room for more: what the filter does not look back on any more goes.
        if (m_have == kWindow) {
            std::copy(m_window.begin() + keep * 2, m_window.begin() + m_have * 2, m_window.begin());
            m_origin -= keep;
            m_have -= keep;
        }

        const std::int64_t read = next_frames(
            std::min(kWindow - m_have, last - (m_have - m_origin) + 1),
            &m_window[static_cast<std::size_t>(m_have) * 2]
        );

        // Dry.
        if (read == 0) {
            return;
        }

        m_have += read;
    }
}

std::size_t StreamVoice::ready_frames(std::size_t frames, double step) noexcept {
    const std::int64_t size = front().track->frames();
    // As many as the window has room for at this speed.
    const double room = static_cast<double>(kWindow - kBack - kAhead - 2) / std::max(step, 1e-9);
    const auto most = static_cast<std::size_t>(
        std::clamp(room, 1.0, static_cast<double>(std::min(frames, kPiece)))
    );
    const double last = m_position + step * static_cast<double>(most - 1);

    read_on(std::min(static_cast<std::int64_t>(last), size - 1) + kAhead);
    const std::int64_t there = m_have - m_origin - kAhead;
    std::size_t count = 0;

    // Each whose frames the window has, up to the recording's end. The position is added up as it
    // will be when they are played.
    for (double at = m_position; count < most; at += step) {
        const auto frame = static_cast<std::int64_t>(at);

        if (frame >= size || frame >= there) {
            break;
        }

        ++count;
    }

    return count;
}

void StreamVoice::let_go() noexcept {
    // Up to what the window has of the one that plays.
    if (m_parts > 0 && front().track->state() == TrackState::Ready) {
        const std::int64_t size = front().track->frames();
        const std::int64_t read = std::max<std::int64_t>(m_have - m_origin, 0);
        const bool again = front().loop && m_parts == 1;

        front().track->ring().let_go(m_pass * size + (again ? read : std::min(read, size)));
    }
}

// ---- Playing ----

void StreamVoice::mind_the_ring(std::size_t frames, double step) noexcept {
    const Part& part = front();
    Track& track = *part.track;
    const std::int64_t written = track.ring().written();
    // Up to where it is decoded, in this pass's frames; and whether that is all there is.
    const std::int64_t there = written - m_pass * track.frames();
    const bool all = !track.loops() && written >= track.frames();
    const double left = (static_cast<double>(there - kAhead) - m_position) / step;

    // Faded out: what has come meanwhile begins with a fade in.
    if (m_fade.target() == 0.0f && m_fade.still()) {
        m_waits = true;
    }

    // It stands until there is enough again.
    if (m_waits) {
        if (all || left >= kEnough * kRate) {
            m_waits = false;
            m_fade.go_to(1.0f, kPauseFade);
        }

        return;
    }

    // What there is does not last for these frames and the fade.
    if (!all && left < static_cast<double>(frames) + kPauseFade && m_fade.target() != 0.0f) {
        m_fade.go_to(0.0f, static_cast<std::int32_t>(std::clamp(left, 0.0, double{kPauseFade})));
    }
}

void StreamVoice::add_to(
    const Resampler& resampler,
    const StreamLoudness& loudness,
    std::span<float> out,
    StreamPace pace
) noexcept {
    const std::size_t frames = out.size() / 2;

    m_tempo = pace.tempo;

    // Recording after recording; one that is not there yet holds the stream where it is.
    for (std::size_t done = 0; done < frames && m_parts > 0;) {
        const TrackState state = front().track->state();

        // One that cannot be read is skipped.
        if (state == TrackState::Failed) {
            drop_front();
            m_position = 0.0;
            clear_window();
            continue;
        }

        if (state == TrackState::Opening) {
            return;
        }

        const double step = static_cast<double>(front().track->rate()) / kRate * pace.tempo;

        mind_the_ring(frames - done, step);
        const std::size_t count = m_waits ? 0 : ready_frames(frames - done, step);

        // Dry. The fade is over by now, or nothing was left for one.
        if (count == 0 && static_cast<std::int64_t>(m_position) < front().track->frames()) {
            m_waits = true;
            m_fade = Ramp(0.0f);
            m_gap += static_cast<std::uint32_t>(frames - done);
            return;
        }

        const std::span<float> into = out.subspan(done * 2, count * 2);

        std::array<float, kPiece * 2> room;
        const std::span<float> read = std::span(room).first(into.size());

        // It moves the position on.
        read_filtered(resampler, step, pace, done, read);
        add_loud(loudness, done, read, into);

        m_played += static_cast<double>(count) * pace.tempo;
        done += count;

        // Its end.
        if (static_cast<std::int64_t>(m_position) >= front().track->frames()) {
            turn();
        }
    }
}

void StreamVoice::turn() noexcept {
    const std::int64_t size = front().track->frames();

    // By as much as it went past, it is in the next pass or the next recording.
    m_position -= static_cast<double>(size);
    m_origin += size;

    if (front().loop && m_parts == 1) {
        ++m_pass;
        return;
    }

    // What was read ahead of a recording that was not there yet is read again.
    m_have -= std::exchange(m_blank, 0);
    drop_front();
}

void StreamVoice::read_filtered(
    const Resampler& resampler, double step, StreamPace& pace, std::size_t at, std::span<float> out
) noexcept {
    const bool stretched = !pace.stretched.empty();

    // All of it is made already: the place moves on alone, in the same steps.
    if (stretched && pace.stretch.still() && pace.stretch.now() == 1.0f) {
        std::ranges::copy(pace.stretched.subspan(at * 2, out.size()), out.begin());

        for (std::size_t n = 0; n < out.size(); n += 2) {
            m_position += step;
        }

        return;
    }

    // In the window's frames, which the filter reads.
    double position = m_position;

    resampler.read_piece(m_window.data() + m_origin * 2, 2, position, step, out);
    m_position = position;

    // From the one to the other, at the same place of the recording.
    for (std::size_t n = 0; stretched && n < out.size(); n += 2) {
        const float share = pace.stretch.next();

        out[n] += (pace.stretched[at * 2 + n] - out[n]) * share;
        out[n + 1] += (pace.stretched[at * 2 + n + 1] - out[n + 1]) * share;
    }
}

void StreamVoice::add_loud(
    const StreamLoudness& loudness,
    std::size_t at,
    std::span<const float> frames,
    std::span<float> out
) noexcept {
    const auto volume = static_cast<float>(loudness.volume);
    const float mono = loudness.mono ? 1.0f : 0.0f;

    // Its start is as it is asked to be.
    if (m_played == 0.0) {
        m_volume = Ramp(volume);
        m_mono = Ramp(mono);
    }

    if (m_volume.target() != volume) {
        m_volume.go_to(volume, kGainRamp);
    }

    if (m_mono.target() != mono) {
        m_mono.go_to(mono, kGainRamp);
    }

    // A mono ring already gives us the same sample on both sides. A pair starts hard left and right.
    const bool pair = front().track->ring().channels() == 2;
    std::array<float, 2> left{1.0f, 0.0f};
    std::array<float, 2> right{0.0f, 1.0f};

    if (loudness.place) {
        if (pair && loudness.pan != 0) {
            left = pan_gains(loudness.pan + 270);
            right = pan_gains(loudness.pan + 90);
        } else if (!pair && loudness.one_voice) {
            left = pan_gains(loudness.pan);
            right = {};
        }
    }

    // Frame by frame.
    for (std::size_t n = 0; n < out.size(); n += 2) {
        const double eased =
            loudness.eased_from + loudness.eased_by * static_cast<double>(loudness.at + at + n / 2);
        const float level = m_volume.next() * static_cast<float>(eased) * m_fade.next();
        // From where its voices are to all of them on both sides.
        const float share = m_mono.next();
        const float placed = 1.0f - share;
        const float whole = (pair ? frames[n] + frames[n + 1] : frames[n]) * share;

        out[n] += ((frames[n] * left[0] + frames[n + 1] * right[0]) * placed + whole) * level;
        out[n + 1] += ((frames[n] * left[1] + frames[n + 1] * right[1]) * placed + whole) * level;
    }
}

void StreamVoice::play_plain() noexcept {
    m_volume = Ramp(1.0f);
    m_mono = Ramp(0.0f);
    m_fade = Ramp(1.0f);
    // Not at its start any more, or that would be asked again.
    m_played = std::max(m_played, 1.0);
}

double StreamVoice::read_ahead() const noexcept {
    // Nothing yet.
    if (m_parts == 0 || m_queue[m_first].track->state() != TrackState::Ready) {
        return 0.0;
    }

    const Track& track = *m_queue[m_first].track;
    const std::int64_t written = track.ring().written();

    // Its end is there; behind it is the next, or silence.
    if (!track.loops() && written >= track.frames()) {
        return 60.0;
    }

    return (static_cast<double>(written - m_pass * track.frames() - kAhead) - m_position)
           / static_cast<double>(track.rate());
}

bool StreamVoice::jump(double& seconds) noexcept {
    // There is nothing to jump over.
    if (m_parts == 0 || front().track->state() == TrackState::Failed) {
        seconds = 0.0;
        return true;
    }

    // Nor anything yet.
    if (front().track->state() != TrackState::Ready) {
        return false;
    }

    const auto rate = static_cast<double>(front().track->rate());
    const std::int64_t size = front().track->frames();
    const bool ends = !front().loop || m_parts > 1;
    const double wanted = std::floor(seconds * rate);
    // Up to where it is decoded, less what it needs to go on with; and not past the end of one that ends.
    const double left = ends ? static_cast<double>(size - 1) - m_position : wanted;
    const double frames = std::floor(std::min({wanted, left, (read_ahead() - kEnough) * rate}));

    if (frames > 0.0) {
        m_position += frames;
        m_played += frames / rate * kRate;
        seconds -= frames / rate;

        // Round its loop, as often as that takes.
        while (!ends && m_position >= static_cast<double>(size)) {
            m_position -= static_cast<double>(size);
            ++m_pass;
        }

        // The window begins anew there, after silence.
        clear_window();
        m_origin = kBack - static_cast<std::int64_t>(m_position);
        fade_in();
        let_go();
    }

    // Less than a frame is none.
    if (frames < std::min(wanted, std::floor(left))) {
        return false;
    }

    seconds = 0.0;

    return true;
}

}  // namespace openrac::taunter
