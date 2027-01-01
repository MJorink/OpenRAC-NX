// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The streams' commands and blocks (stream_player.h).

#include "taunter/streams/stream_player.h"

#include <algorithm>
#include <utility>
#include <variant>

#include "taunter/sequencer/volume.h"

namespace openrac::taunter {
namespace {

// How far the port's gain moves in a frame: all the way in a tenth of a second.
constexpr double kGainStep = 10.0 / 48'000.0;
// The volume group of the music, which can be held.
constexpr std::size_t kMusicGroup = 1;

}  // namespace

StreamPlayer::StreamPlayer(Mixer& mixer, EventQueue& events, const LibraryRules& rules)
    : m_mixer(mixer),
      m_rules(rules),
      m_sync(mixer.resampler()),
      m_events(events) {
    m_group_volumes.fill(kFullVolume);
    m_gains.fill(1.0);
    m_gains_from.fill(1.0);

    // An atomic has no fill.
    for (std::atomic<float>& target : m_gain_targets) {
        target.store(1.0f, std::memory_order_relaxed);
    }
}

// ---- The commands ----

void StreamPlayer::act(const Action& action, std::int64_t frame) noexcept {
    // One branch a kind; the others are not about streams.
    if (const auto* started = std::get_if<PlayStream>(&action)) {
        play(*started);
    } else if (const auto* stopped = std::get_if<StopStream>(&action)) {
        // One that is over is left alone, here and below.
        if (find(stopped->stream, stopped->slot) != nullptr) {
            stop(stopped->slot, frame);
        }
    } else if (const auto* set = std::get_if<SetStreamVolume>(&action)) {
        if (Stream* const stream = find(set->stream, set->slot)) {
            stream->volume = set->volume;
            stream->pan = wrap_degrees(set->pan);
        }
    } else if (const auto* mode = std::get_if<SetMono>(&action)) {
        m_mono = mode->mono;
    } else if (const auto* pause = std::get_if<PauseStream>(&action)) {
        if (Stream* const stream = find(pause->stream, pause->slot)) {
            stream->paused = pause->paused;
            stream->group_paused = pause->group_paused;
            stream->tick = m_sync.tick_now();
        }
    } else if (const auto* hold = std::get_if<HoldMusic>(&action)) {
        m_music_held = hold->held;
        note_tick();
    } else if (const auto* volume = std::get_if<SetGroupVolume>(&action)) {
        m_group_volumes[volume->group] = volume->volume;
    } else if (const auto* groups = std::get_if<PauseGroups>(&action)) {
        pause_groups(*groups);
        note_tick();
    } else if (std::holds_alternative<Reset>(action)) {
        reset(frame);
    } else {
        act_on_scene(action);
    }
}

void StreamPlayer::act_on_scene(const Action& action) noexcept {
    // The game's ticks, and which recordings go with them.
    if (const auto* tick = std::get_if<SceneTick>(&action)) {
        m_sync.tick(*tick);
    } else if (const auto* lock = std::get_if<LockStream>(&action)) {
        if (const Stream* const stream = find(lock->stream, lock->slot)) {
            m_sync.lock(lock->slot, stream->voice);
        }
    } else if (std::holds_alternative<UnlockStreams>(action)) {
        m_sync.unlock_all();
    }
}

void StreamPlayer::note_tick() noexcept {
    for (std::size_t n = 0; n < m_count; ++n) {
        m_streams[m_order[n]].tick = m_sync.tick_now();
    }
}

void StreamPlayer::play(const PlayStream& play) noexcept {
    auto* const track = static_cast<Track*>(play.track);

    // Behind what it has.
    if (Stream* const stream = find(play.stream, play.slot)) {
        stream->voice.chain(track, play.loop);
        m_sync.changed(play.slot);
        return;
    }

    Stream& stream = m_streams[play.slot];

    stream.volume = play.volume;
    stream.pan = 0;
    stream.one_voice = play.one_voice;
    stream.level = m_rules.recording;

    // Deadlocked places the channels of each track separately, including a pack's stereo WAV.
    if (!m_rules.separate_volumes && play.one_voice) {
        stream.level *= m_rules.one_voice;
    }

    stream.group = play.group;
    stream.paused = play.paused;
    stream.group_paused = play.group_paused;
    stream.rested = true;
    stream.waited = false;
    stream.tick = m_sync.tick_now();
    stream.voice.start(play.stream, track, play.loop, play.before);
    m_order[m_count++] = play.slot;
}

void StreamPlayer::stop(std::size_t slot, std::int64_t frame) noexcept {
    // One that stands still is silent already.
    if (!m_streams[slot].waited) {
        leave(slot, kCutFade);
    }

    m_sync.drop(slot);
    m_streams[slot].voice.end();
    give_back(slot, frame);
    forget(slot);
}

void StreamPlayer::pause_groups(const PauseGroups& pause) noexcept {
    // The streams there are; one that starts later plays.
    for (std::size_t n = 0; n < m_count; ++n) {
        Stream& stream = m_streams[m_order[n]];
        const std::uint32_t bit = 1u << stream.group;

        // No group is in both.
        if ((pause.pause & bit) != 0) {
            stream.group_paused = true;
        } else if ((pause.resume & bit) != 0) {
            stream.group_paused = false;
        }
    }
}

void StreamPlayer::reset(std::int64_t frame) noexcept {
    // Each takes itself out of the list.
    while (m_count > 0) {
        stop(m_order[m_count - 1], frame);
    }

    m_group_volumes.fill(kFullVolume);
    m_ducks.fill(Ramp());
    m_music_held = false;
    m_mono = false;
}

StreamPlayer::Stream* StreamPlayer::find(std::uint32_t stream, std::size_t slot) noexcept {
    StreamVoice& voice = m_streams[slot].voice;

    return voice.active() && voice.stream() == stream ? &m_streams[slot] : nullptr;
}

void StreamPlayer::forget(std::size_t slot) noexcept {
    const auto end = m_order.begin() + static_cast<std::ptrdiff_t>(m_count);

    (void)std::remove(m_order.begin(), end, slot);
    --m_count;
}

void StreamPlayer::give_back(std::size_t slot, std::int64_t frame) noexcept {
    // The game's thread frees them.
    while (Track* const track = m_streams[slot].voice.take_over()) {
        m_events.send({.kind = EventKind::Retired, .frame = frame, .object = track});
    }
}

// ---- The mix ----

bool StreamPlayer::waits(const Stream& stream) const noexcept {
    return stream.paused || stream.group_paused || (m_music_held && stream.group == kMusicGroup);
}

void StreamPlayer::leave(std::size_t slot, std::int32_t frames) noexcept {
    const Stream& stream = m_streams[slot];

    // As for a voice (Mixer::leave_voice).
    if (!m_mixer.leaves() || !stream.voice.audible()) {
        return;
    }

    NextFrames next;
    const std::span<float> part = next.first(frames);
    StreamLoudness loud = loudness(stream, 0);

    // The gains stay where they are for so long.
    loud.eased_from += loud.eased_by * static_cast<double>(std::exchange(loud.at, 0));
    loud.eased_by = 0.0;
    // A copy plays on. It reads frames that are its original's still, and lets go of none.
    StreamVoice(stream.voice)
        .add_to(m_mixer.resampler(), loud, part, m_sync.leaves(slot, part.size() / 2));
    m_mixer.leave(m_mixer.group_bus(static_cast<int>(stream.group)), part);
}

void StreamPlayer::hold() noexcept {
    // Those that play.
    for (std::size_t n = 0; n < m_count; ++n) {
        Stream& stream = m_streams[m_order[n]];

        if (!stream.waited && stream.voice.audible()) {
            leave(m_order[n], kPauseFade);
            stream.voice.fade_in();
        }
    }
}

std::uint32_t StreamPlayer::groups_sounding() const noexcept {
    std::uint32_t groups = 0;

    for (std::size_t n = 0; n < m_count; ++n) {
        const Stream& stream = m_streams[m_order[n]];

        // One that waits for its first frames has no voice in the library either. One that has begun counts while its
        // ring is dry, or while it comes up from a pause.
        if (!waits(stream) && stream.voice.active() && stream.voice.played() > 0.0) {
            groups |= 1u << stream.group;
        }
    }

    return groups;
}

void StreamPlayer::duck(std::uint32_t groups, const Duckers& duckers) noexcept {
    for (std::size_t group = 0; group < kVolumeGroups; ++group) {
        if ((groups >> group & 1) != 0) {
            m_ducks[group].go_to(duckers.gain(group), static_cast<std::int32_t>(kDuckerStep));
        }
    }
}

StreamLoudness StreamPlayer::loudness(const Stream& stream, std::size_t frames) const noexcept {
    const double master = static_cast<double>(m_group_volumes[stream.group]) / kFullVolume;
    const double from = m_gains_from[stream.group];
    const Ramp& duck = m_ducks[stream.group];

    StreamLoudness loud{
        // The library squares a group's volume.
        .volume = static_cast<double>(stream.volume) / kFullVolume * master * master * stream.level,
        .eased_from = from,
        .eased_by = (m_gains[stream.group] - from) / static_cast<double>(m_block),
        .at = m_done,
        .pan = stream.pan,
        .place = m_rules.separate_volumes,
        .mono = m_mono,
        .one_voice = stream.one_voice,
    };

    // As nearly always. Not in the volume, whose changes the voice eases by itself.
    if (duck.still() || frames == 0) {
        loud.eased_from *= static_cast<double>(duck.now());
        loud.eased_by *= static_cast<double>(duck.now());
        return loud;
    }

    Ramp later = duck;

    later.skip(static_cast<std::int32_t>(frames));

    // Both gains in one line over these frames.
    const auto done = static_cast<double>(m_done);
    const double first = (from + loud.eased_by * done) * static_cast<double>(duck.now());

    const double last = (from + loud.eased_by * (done + static_cast<double>(frames)))
                        * static_cast<double>(later.now());

    loud.eased_from = first;
    loud.eased_by = (last - first) / static_cast<double>(frames);
    loud.at = 0;

    return loud;
}

void StreamPlayer::begin(std::size_t frames) noexcept {
    const double most = kGainStep * static_cast<double>(frames);

    m_gains_from = m_gains;
    m_block = std::max<std::size_t>(frames, 1);
    m_done = 0;

    // Each a straight line over the block.
    for (std::size_t group = 0; group < kVolumeGroups; ++group) {
        const auto target =
            static_cast<double>(m_gain_targets[group].load(std::memory_order_relaxed));

        m_gains[group] += std::clamp(target - m_gains[group], -most, most);
    }

    settle(frames);
}

void StreamPlayer::settle(std::size_t frames) noexcept {
    // What the commands since the last block paused, or let go on.
    for (std::size_t n = 0; n < m_count; ++n) {
        Stream& stream = m_streams[m_order[n]];
        const bool rested = std::exchange(stream.rested, waits(stream));

        if (rested && !stream.rested) {
            m_sync.moves(m_order[n], stream.voice, stream.tick);
        }

        m_sync.rest(m_order[n], stream.rested);
    }

    // Only where there is a time to go by.
    if (m_now_ns != 0) {
        m_sync.begin(m_now_ns, frames, m_heard);
    }

    for (std::size_t n = 0; n < m_count; ++n) {
        Stream& stream = m_streams[m_order[n]];
        const bool stands = stream.rested || m_sync.stands(m_order[n]) || seeks(m_order[n]);
        const bool waited = std::exchange(stream.waited, stands);

        // It falls silent, and comes back the same way. One that was not heard yet begins at once when it
        // does.
        if (stream.waited && !waited && stream.voice.audible()) {
            leave(m_order[n], kPauseFade);
            stream.voice.fade_in();
        }
    }
}

bool StreamPlayer::seeks(std::size_t slot) noexcept {
    double* const left = m_sync.jump(slot);

    // Nearly always.
    if (left == nullptr) {
        return false;
    }

    Stream& stream = m_streams[slot];

    // From where it is it goes out as it would into a pause.
    if (!stream.waited && stream.voice.audible()) {
        leave(slot, kPauseFade);
    }

    // As much as is read by now; silent until it is there.
    return !stream.voice.jump(*left);
}

void StreamPlayer::mix(std::size_t frames) noexcept {
    // In the order they started.
    for (std::size_t n = 0; n < m_count; ++n) {
        Stream& stream = m_streams[m_order[n]];

        // It keeps its place.
        if (stream.waited) {
            continue;
        }

        const StreamPace pace = m_sync.pace(m_order[n], stream.voice, frames);

        stream.voice.add_to(
            m_mixer.resampler(),
            loudness(stream, frames),
            m_mixer.bus(m_mixer.group_bus(static_cast<int>(stream.group))).use(),
            pace
        );
        stream.voice.let_go();
    }

    m_done += frames;

    for (Ramp& duck : m_ducks) {
        duck.skip(static_cast<std::int32_t>(frames));
    }
}

void StreamPlayer::end_held(std::int64_t frame) noexcept {
    // Where each is, which is where it was.
    for (std::size_t n = 0; n < m_count; ++n) {
        m_sync.note(m_order[n], m_streams[m_order[n]].voice, frame);
    }
}

void StreamPlayer::end(std::int64_t frame) noexcept {
    // The loop steps on only past one that stays.
    for (std::size_t n = 0; n < m_count;) {
        const std::size_t slot = m_order[n];
        StreamVoice& voice = m_streams[slot].voice;
        const StreamPosition position = voice.position(frame);

        // Before a recording goes back: the game's thread looks here for which one it may still use.
        m_events.positions().write(slot, position);
        m_sync.note(slot, voice, frame);

        // For the log.
        if (const std::uint32_t gap = voice.take_gap(); gap > 0) {
            m_events.send(
                {.kind = EventKind::Underrun,
                 .handle = position.stream,
                 .frame = frame,
                 .amount = gap}
            );
        }

        // Its last recording is over.
        const bool over = !voice.active();

        if (over) {
            m_sync.drop(slot);
            m_events.send(
                {.kind = EventKind::StreamEnded,
                 .handle = position.stream,
                 .frame = frame,
                 .amount = position.parts}
            );
        }

        give_back(slot, frame);

        if (over) {
            forget(slot);
        } else {
            ++n;
        }
    }
}

}  // namespace openrac::taunter
