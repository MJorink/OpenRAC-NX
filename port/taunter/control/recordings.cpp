// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The answers recordings.h promises.

#include "taunter/control/recordings.h"

#include <algorithm>
#include <bit>
#include <memory>
#include <utility>

#include "common/log.h"

namespace openrac::taunter {
namespace {

constexpr std::int64_t kRate = 48'000;
// The volume group of the music, which can be held.
constexpr std::int32_t kMusicGroup = 1;
// The volume groups that carry a scene's recording, a bit each: 2 in all three games (docs/taunter/SYNC.md).
constexpr std::uint32_t kSceneGroups = 1u << 2;
// What is left of a recording of which nothing is known: a minute, so that the game sees it playing.
constexpr std::int32_t kUnknownMs = 60'000;
// The number in a stream's handle.
constexpr std::uint32_t kNumberMask = 0x00FF'FFFF;

}  // namespace

// ---- What there is ----

void Recordings::refresh() {
    m_parts.registry.read_events();

    // Where they are first: a recording the mixer has given back is freed by now.
    for (Stream& stream : m_streams) {
        read_position(stream);
    }

    // Those that have ended.
    for (const Event& event : m_parts.registry.take_ended_streams()) {
        end(event);
    }

    // Most calls find none: the output need not be asked.
    if (!m_ended.empty()) {
        const std::int64_t heard = m_parts.registry.heard_to();

        std::erase_if(m_ended, [heard](const Ended& ended) { return ended.frame <= heard; });
    }
}

void Recordings::end(const Event& event) {
    const auto stream = std::ranges::find_if(m_streams, [&](const Stream& s) {
        return s.handles.front() == event.handle;
    });

    // Stopped by the game meanwhile; or it goes on with a recording the mixer did not have yet.
    if (stream == m_streams.end() || event.amount < stream->over + stream->tracks.size()) {
        return;
    }

    // Each of its handles is still heard until then.
    for (const std::uint32_t handle : stream->handles) {
        m_ended.push_back({handle, event.frame});
    }

    m_slots[stream->slot] = false;
    m_streams.erase(stream);
}

void Recordings::read_position(Stream& stream) {
    const StreamPosition position = m_parts.positions.read(stream.slot);

    // The mixer has not come to it yet: the place says something of the stream before it.
    if (position.stream != stream.handles.front()) {
        return;
    }

    stream.at = position;

    // The mixer does not have these any more.
    while (stream.over < position.parts && !stream.tracks.empty()) {
        stream.tracks.pop_front();
        ++stream.over;
    }
}

Recordings::Stream* Recordings::find(std::uint32_t handle) {
    // It answers to each of its handles.
    for (Stream& stream : m_streams) {
        if (std::ranges::find(stream.handles, handle) != stream.handles.end()) {
            return &stream;
        }
    }

    return nullptr;
}

const Recordings::Ended* Recordings::find_ended(std::uint32_t handle) const {
    const auto found = std::ranges::find(m_ended, handle, &Ended::handle);

    return found != m_ended.end() ? &*found : nullptr;
}

bool Recordings::waits(const Stream& stream) const {
    return stream.paused || stream.group_paused || (m_music_held && stream.group == kMusicGroup);
}

std::int64_t Recordings::unheard(const Stream& stream) const {
    const std::int64_t heard = m_parts.registry.heard_to();

    // All of it is.
    if (heard >= stream.at.frame) {
        return 0;
    }

    const double ahead = static_cast<double>(stream.at.frame - heard);

    // At the tempo it has now; it moves by a hair in so short a time.
    return std::min(static_cast<std::int64_t>(ahead * stream.at.tempo), stream.at.moved);
}

// ---- Starting ----

std::uint32_t Recordings::play(const StreamRequest& request) {
    // Sector 0 is no recording.
    if (!m_parts.calls.counted() || request.sector == 0) {
        return 0;
    }

    refresh();

    // Held music answers for new music.
    if (m_music_held && request.group == kMusicGroup) {
        const auto held = std::ranges::find(m_streams, kMusicGroup, &Stream::group);

        if (held != m_streams.end()) {
            return held->handles.front();
        }
    }

    TrackFile file = m_parts.loader.find_recording(request.sector);
    TrackFile left =
        request.left_sector != 0 ? m_parts.loader.find_recording(request.left_sector) : TrackFile{};
    Stream* stream = find(request.queue_on);
    const bool first = stream == nullptr;

    // One of its own when there is nothing to put it after.
    if (first) {
        stream = add_stream(request);
    }

    auto* const track =
        stream != nullptr && stream->tracks.size() < kMostParts
            ? static_cast<Track*>(m_parts.registry.lend(
                  std::make_unique<Track>(std::move(file), std::move(left), request.loop)
              ))
            : nullptr;

    // Far more than any game has: the mixer has stood still for long.
    if (track == nullptr) {
        // A stream with nothing to play is none.
        if (first && stream != nullptr) {
            m_slots[stream->slot] = false;
            m_streams.pop_back();
        }

        // Said once, until there is room again.
        if (!std::exchange(m_full, true)) {
            m_parts.registry.later_log().add(
                log::Level::Warn,
                "sound: {} streams have not ended, a recording is left out",
                m_streams.size()
            );
        }

        return 0;
    }

    m_full = false;
    const std::uint32_t handle = kStreamTag | (m_next++ & kNumberMask);
    const auto before = static_cast<std::uint32_t>(stream->over + stream->tracks.size());

    stream->tracks.push_back(track);
    stream->handles.push_back(handle);
    m_parts.worker.add(*track, reads_at_once());
    m_parts.registry.send(
        PlayStream{
            .track = track,
            .stream = stream->handles.front(),
            .slot = static_cast<std::uint32_t>(stream->slot),
            .before = before,
            .volume = stream->volume,
            .group = static_cast<std::uint8_t>(stream->group),
            .paused = stream->paused,
            .group_paused = stream->group_paused,
            .loop = request.loop,
            .one_voice = request.one_voice,
        }
    );

    return handle;
}

Recordings::Stream* Recordings::add_stream(const StreamRequest& request) {
    const auto free = std::ranges::find(m_slots, false);

    // Every place has one.
    if (free == m_slots.end()) {
        return nullptr;
    }

    *free = true;
    Stream& stream = m_streams.emplace_back();

    stream.slot = static_cast<std::size_t>(free - m_slots.begin());
    stream.volume = request.volume;
    stream.group =
        std::clamp<std::int32_t>(request.group, 0, static_cast<std::int32_t>(kVolumeGroups) - 1);
    stream.paused = request.paused;

    return &stream;
}

// ---- The answers ----

bool Recordings::live(std::uint32_t stream) {
    // Another thread's call.
    if (!m_parts.calls.on_game_thread()) {
        return false;
    }

    refresh();

    return find(stream) != nullptr || find_ended(stream) != nullptr;
}

bool Recordings::buffered(std::uint32_t stream) {
    // As above.
    if (!m_parts.calls.on_game_thread()) {
        return false;
    }

    refresh();
    const Stream* const s = find(stream);

    return s != nullptr && !s->tracks.empty() && s->tracks.front()->state() == TrackState::Ready;
}

std::int32_t Recordings::remaining_ms(std::uint32_t stream) {
    // As above.
    if (!m_parts.calls.on_game_thread()) {
        return 0;
    }

    refresh();
    const Stream* const s = find(stream);

    // Over in the mix: what is left is what is still to be heard.
    if (s == nullptr || s->tracks.empty()) {
        const Ended* const ended = find_ended(stream);

        return ended != nullptr ? static_cast<std::int32_t>(
                                      (ended->frame - m_parts.registry.heard_to()) * 1000 / kRate
                                  )
                                : 0;
    }

    const Track& track = *s->tracks.front();
    const bool ready = track.state() == TrackState::Ready;
    // Its header's while it is not read. rac1's crossfade measures the old music's fade against the first
    // answer for the transition (music_Update, case 2): a made-up length there cuts the old music.
    const std::int64_t frames = track.frames();

    // Not even a header.
    if (!ready && frames == 0) {
        return kUnknownMs;
    }

    // Where the mixer is in this one: in an earlier one it is at the beginning of this.
    const double position = s->at.parts == s->over ? s->at.position : 0.0;
    const double left = std::max(0.0, static_cast<double>(frames) - position);
    // What it moved on in and is not heard yet is still to come.
    const double ahead =
        ready && !waits(*s) ? static_cast<double>(unheard(*s)) * 1000.0 / kRate : 0.0;

    return static_cast<std::int32_t>(left * 1000.0 / track.rate() + ahead);
}

std::int32_t Recordings::track_count(std::uint32_t stream) {
    // As above.
    if (!m_parts.calls.on_game_thread()) {
        return 0;
    }

    refresh();
    const Stream* const s = find(stream);

    // Over in the mix: the last one is still heard for a moment.
    if (s == nullptr) {
        return find_ended(stream) != nullptr ? 1 : 0;
    }

    return static_cast<std::int32_t>(s->tracks.size());
}

std::size_t Recordings::states(std::span<StreamState> states) {
    // As above.
    if (!m_parts.calls.on_game_thread()) {
        return 0;
    }

    refresh();
    std::size_t count = 0;

    // In the order they started.
    for (const Stream& stream : m_streams) {
        // No room for more.
        if (count == states.size()) {
            break;
        }

        // It has ended, and the word of it is on its way.
        if (stream.tracks.empty()) {
            continue;
        }

        states[count++] = {
            .handle = stream.handles.front(),
            .newest = stream.handles.back(),
            .group = stream.group,
            .rate = stream.tracks.back()->rate(),
            .paused = waits(stream),
            .heard = static_cast<std::uint64_t>(stream.at.moved - unheard(stream)),
        };
    }

    return count;
}

// ---- Changing and stopping ----

void Recordings::cut(const Stream& stream) {
    m_parts.registry.send(
        StopStream{
            .stream = stream.handles.front(), .slot = static_cast<std::uint32_t>(stream.slot)
        }
    );
    m_slots[stream.slot] = false;
}

void Recordings::stop_groups(std::uint32_t mask) {
    refresh();
    std::erase_if(m_streams, [&](const Stream& stream) {
        // Held music outlives the group stop at a mission's end.
        if ((mask >> stream.group & 1) == 0 || (m_music_held && stream.group == kMusicGroup)) {
            return false;
        }

        cut(stream);
        return true;
    });
}

void Recordings::stop(std::uint32_t stream) {
    // As above.
    if (!m_parts.calls.counted()) {
        return;
    }

    refresh();

    // The game does not stop held music.
    std::erase_if(m_streams, [&](const Stream& s) {
        const bool named = stream == 0 || std::ranges::find(s.handles, stream) != s.handles.end();
        const bool stops = named && !(m_music_held && s.group == kMusicGroup);

        if (stops) {
            cut(s);
        }

        return stops;
    });

    // Those that are only still being heard are over too, at its word.
    std::erase_if(m_ended, [stream](const Ended& ended) {
        return stream == 0 || ended.handle == stream;
    });
}

void Recordings::set_pauses(Stream& stream, bool paused, bool group_paused) {
    // Nothing new.
    if (stream.paused == paused && stream.group_paused == group_paused) {
        return;
    }

    stream.paused = paused;
    stream.group_paused = group_paused;
    m_parts.registry.send(
        PauseStream{
            .stream = stream.handles.front(),
            .slot = static_cast<std::uint32_t>(stream.slot),
            .paused = paused,
            .group_paused = group_paused,
        }
    );
}

void Recordings::set_stream_volume(Stream& stream, std::int32_t volume) {
    // As above.
    if (std::exchange(stream.volume, volume) == volume) {
        return;
    }

    send_volume(stream);
}

void Recordings::send_volume(const Stream& stream) {
    m_parts.registry.send(
        SetStreamVolume{
            stream.handles.front(),
            static_cast<std::uint32_t>(stream.slot),
            stream.volume,
            stream.pan
        }
    );
}

void Recordings::pause(std::uint32_t stream, bool paused) {
    // Another thread's call.
    if (!m_parts.calls.counted()) {
        return;
    }

    refresh();

    // One that is over is left alone.
    if (Stream* const s = find(stream)) {
        set_paused(*s, paused);
    }
}

void Recordings::set_volume(std::uint32_t stream, std::int32_t volume) {
    // As above.
    if (!m_parts.calls.counted()) {
        return;
    }

    refresh();

    // The same.
    if (Stream* const s = find(stream)) {
        set_stream_volume(*s, volume);
    }
}

void Recordings::hold_music(bool held) {
    // Another thread's, or nothing new.
    if (!m_parts.calls.on_game_thread() || m_music_held == held) {
        return;
    }

    refresh();
    m_music_held = held;

    // The music's streams remember what they were, or are that again.
    for (Stream& stream : m_streams) {
        if (stream.group != kMusicGroup) {
            continue;
        }

        if (held) {
            stream.held_paused = stream.paused;
            stream.held_volume = stream.volume;
        } else {
            // What the game did meanwhile, a fade or a stop of its own, does not count, but going on
            // does, and so does a louder volume.
            set_paused(stream, stream.held_paused && stream.paused);
            set_stream_volume(stream, std::max(stream.volume, stream.held_volume));
        }
    }

    m_parts.registry.send(HoldMusic{held});
}

void Recordings::set_group_gain(std::int32_t group, float gain) {
    m_parts.player.set_gain(static_cast<std::size_t>(group), std::clamp(gain, 0.0f, 1.0f));
}

// ---- 989snd's calls ----

std::uint32_t Recordings::set_params(
    std::uint32_t stream, std::int32_t mask, const SoundParams& params
) {
    refresh();

    // Bit 0 sets the volume. Either pan bit turns the pair. -1 centres it and -2 keeps it.
    if (Stream* const s = find(stream)) {
        const auto volume = (mask & 1) != 0 ? params.volume : s->volume;
        auto pan = s->pan;

        if ((mask & 6) != 0 && params.pan != -2) {
            pan = params.pan == -1 ? 0 : params.pan;
        }

        if (volume != s->volume || pan != s->pan) {
            s->volume = volume;
            s->pan = pan;
            send_volume(*s);
        }

        return stream;
    }

    return find_ended(stream) != nullptr ? stream : 0;
}

bool Recordings::only_heard(std::uint32_t stream) {
    refresh();

    return find_ended(stream) != nullptr;
}

void Recordings::forget_heard(std::uint32_t stream) {
    refresh();
    std::erase_if(m_ended, [stream](const Ended& ended) { return ended.handle == stream; });
}

void Recordings::pause_whole(std::uint32_t stream, bool paused) {
    refresh();

    // One that is over is left alone.
    if (Stream* const s = find(stream)) {
        set_pauses(*s, paused, paused && s->group_paused);
    }
}

void Recordings::note_pause(std::uint32_t mask, bool paused) {
    refresh();

    // The streams there are.
    for (Stream& stream : m_streams) {
        if ((mask >> stream.group & 1) != 0) {
            stream.group_paused = paused;
        }
    }
}

void Recordings::lock_scene(bool scene) {
    // The scene is over.
    if (!scene) {
        if (std::exchange(m_locked, false)) {
            m_parts.registry.send(UnlockStreams{});
        }

        for (Stream& stream : m_streams) {
            stream.locked = false;
        }

        return;
    }

    // Whether the game says so as it starts one is not enough: many are opened before their scene
    // (docs/taunter/PROGRESS.md, decided by the owner).
    for (Stream& stream : m_streams) {
        const bool of_scene = (kSceneGroups >> stream.group & 1) != 0;
        const bool heard = stream.at.moved - unheard(stream) > 0;

        if (stream.locked || !of_scene || !heard || waits(stream)) {
            continue;
        }

        stream.locked = true;
        m_locked = true;
        m_parts.registry.send(
            LockStream{stream.handles.front(), static_cast<std::uint32_t>(stream.slot)}
        );
    }
}

void Recordings::add_to(Checksum& sum) {
    refresh();

    for (const Stream& stream : m_streams) {
        // Its own, and one for each recording after the first.
        for (const std::uint32_t handle : stream.handles) {
            sum.add(handle);
        }

        sum.add(stream.over);
        sum.add(std::bit_cast<std::uint64_t>(stream.at.position));
        sum.add(static_cast<std::uint64_t>(stream.at.moved));
        sum.add(static_cast<std::uint32_t>(stream.volume));
        sum.add(waits(stream) ? 1 : 0);
    }
}

void Recordings::start_afresh() {
    m_locked = false;
    m_streams.clear();
    m_ended.clear();
    m_slots.fill(false);
    m_music_held = false;
}

}  // namespace openrac::taunter
