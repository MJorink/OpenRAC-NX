// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// A quantum, cut where its commands act (renderer.h).

#include "taunter/mix/renderer.h"

#include <algorithm>
#include <cstddef>
#include <utility>
#include <variant>

#include "taunter/effects/reverb.h"
#include "taunter/sequencer/volume.h"

namespace openrac::taunter {
namespace {

// The volume group of the music.
constexpr std::size_t kMusicGroup = 1;

}  // namespace

Renderer::Renderer(
    CommandLanes& lanes,
    EventQueue& events,
    const std::array<Bus, kVolumeGroups>& buses,
    Filter filter,
    const GameSound& game
)
    : m_lanes(lanes),
      m_events(events),
      m_mixer(buses, Resampler(filter)),
      m_sequencer(m_mixer, events, rules_of(game)),
      m_streams(m_mixer, events, rules_of(game)),
      m_movie(movie_gain(game)) {}

void Renderer::render(
    std::span<float> out, bool held, Layout layout, std::span<float> around
) noexcept {
    m_mixer.set_layout(layout);
    m_around = around;
    render(out, held);
    m_around = {};
}

std::span<float> Renderer::next_around(std::size_t frames) noexcept {
    const std::span<float> next =
        m_around.first(frames * (channels_of(m_mixer.layout()) - kFrontFeeds));

    std::ranges::fill(next, 0.0f);
    m_around = m_around.subspan(next.size());

    return next;
}

void Renderer::render(std::span<float> out, bool held) noexcept {
    const std::size_t frames = out.size() / 2;
    const std::int64_t end = m_mixed + static_cast<std::int64_t>(frames);
    // The frames of `out` that are done.
    std::size_t done = 0;
    Command command;

    // Mixes up to the frame `to` of `out`, or leaves it silent.
    const auto play_to = [&](std::size_t to) {
        const std::span<float> part = out.subspan(done * 2, (to - done) * 2);

        // Nothing moves on while it is held.
        if (held) {
            mix_held(part);
        } else {
            play(part, end);
        }

        done = to;
    };

    hold(held);
    m_lanes.begin(end);

    // In the order they act, each before the end. A late one's frame is past, and it acts at once.
    while (m_lanes.next(command)) {
        // Where it acts in `out`.
        if (const std::int64_t at = command.frame - m_mixed; at > static_cast<std::int64_t>(done)) {
            play_to(static_cast<std::size_t>(at));
        }

        act(command.action, m_mixed + static_cast<std::int64_t>(done));
    }

    play_to(frames);
    m_mixed = end;

    // A movie goes on while the game stands: it is not the game's, and has its own pace.
    m_movie.note(end);

    // A stream that is held has not moved.
    if (held) {
        m_streams.end_held(end);
    } else {
        m_streams.end(end);
    }
}

void Renderer::hold(bool held) noexcept {
    // As before.
    if (std::exchange(m_held, held) == held) {
        return;
    }

    if (!held) {
        m_mixer.go_on();
        return;
    }

    // Each fades out from its place, and in again from there. The mixer last: from then on nothing that
    // is cut is heard.
    m_streams.hold();
    leave_reverb(reverb_in(m_reverb), kPauseFade);
    // The one before it does not come back.
    leave_reverb(reverb_in(m_old_reverb), kPauseFade);
    m_old_reverb.put(nullptr, m_mixed, m_events);
    m_reverb_fade = Ramp(0.0f);
    m_reverb_fade.go_to(1.0f, kPauseFade);
    m_mixer.hold();
}

void Renderer::mix_held(std::span<float> out) noexcept {
    std::ranges::fill(out, 0.0f);
    m_streams.stand_still(static_cast<std::int64_t>(out.size() / 2));

    // From tail to tail, no more than a bus holds.
    for (std::size_t at = 0; at < out.size() / 2;) {
        const std::size_t frames = std::min(kMostFrames, out.size() / 2 - at);
        const std::span<float> part = out.subspan(at * 2, frames * 2);

        m_board.act(m_mixer, 0.0f, true);
        m_movie.leave_out(m_mixer);
        m_mixer.mix_held(frames);
        m_movie.mix(m_mixer, frames);
        const std::span<float> others = next_around(frames);

        m_mixer.sum(part, others);

        if (!m_reverb_tail.empty()) {
            m_reverb_tail.take(part);
        }

        m_mixer.finish(part, others);

        at += frames;
    }
}

void Renderer::act(const Action& action, std::int64_t frame) noexcept {
    // Some are for more than one of them; each leaves alone what is not its own.
    m_sequencer.act(action, frame);
    m_streams.act(action, frame);
    act_on_reverb(action, frame);

    // The duckers are for both, so they are nobody's of them.
    if (const auto* ducker = std::get_if<SetDucker>(&action)) {
        m_duckers.set(ducker->index, ducker->setting);
    } else if (std::holds_alternative<Reset>(action)) {
        m_duckers.reset();
        m_until_duckers = 0;
    }
}

void Renderer::play(std::span<float> out, std::int64_t end) noexcept {
    const std::size_t frames = out.size() / 2;

    // A run that repeats has no time, and may not ask for it: then there is no output that knows one.
    if (m_streams.heard().clock.load(std::memory_order_acquire) != nullptr) {
        m_streams.tell_time(m_lanes.timeline().time_ns());
    }

    m_streams.begin(frames);

    // From one script tick to the next.
    for (std::size_t at = 0; at < frames;) {
        const std::size_t until_tick = m_sequencer.advance(frames - at, end);

        step_duckers(until_tick);
        mix(out.subspan(at * 2, until_tick * 2));
        at += until_tick;
    }
}

void Renderer::step_duckers(std::size_t frames) noexcept {
    // A step is due with these frames, after the scripts' own tick.
    if (m_until_duckers == 0) {
        m_until_duckers = kDuckerStep;

        // In the games without one, always.
        if (!m_duckers.resting()) {
            const std::uint32_t changed =
                m_duckers.step(m_sequencer.groups_sounding() | m_streams.groups_sounding());

            m_sequencer.duck(changed, m_duckers);
            m_streams.duck(changed, m_duckers);
        }
    }

    // Both end where a script tick is due, or before.
    m_until_duckers -= std::min(frames, m_until_duckers);
}

void Renderer::mix(std::span<float> out) noexcept {
    const std::size_t frames = out.size() / 2;

    // The library squares a group's volume. The mods' sounds go with the game's, under a ducker too.
    const float master =
        static_cast<float>(m_streams.group_volume(0)) / static_cast<float>(kFullVolume);

    m_board.act(m_mixer, master * master * m_streams.ducked(0), false);
    m_movie.leave_out(m_mixer);
    m_mixer.mix(frames);
    m_movie.mix(m_mixer, frames);

    // On the buses of their groups.
    const float down = m_streams.ducked(kMusicGroup);

    m_streams.mix(frames);
    m_mixer.music_is_down(down, m_streams.ducked(kMusicGroup));

    const std::span<float> around = next_around(frames);

    m_mixer.sum(out, around);
    add_reverb(out);
    m_mixer.finish(out, around);
}

void Renderer::add_reverb(std::span<float> out) noexcept {
    // Of one that is gone.
    if (!m_reverb_tail.empty()) {
        m_reverb_tail.take(out);
    }

    add_old_reverb(out);
    Reverb* const reverb = reverb_in(m_reverb);

    // Off.
    if (reverb == nullptr) {
        return;
    }

    BusBuffer& send = m_mixer.reverb_send();
    // Its tail goes on when nothing is sent to it.
    const std::span<const float> sent = send.used() ? send.frames() : std::span<float>();

    // As loud as it is, as nearly always.
    if (m_reverb_fade.still()) {
        reverb->add_to(sent, out);
        return;
    }

    std::array<float, kMostFrames * 2> frames{};

    reverb->add_to(sent, std::span(frames).first(out.size()));

    // Coming up from silence.
    for (std::size_t n = 0; n < out.size(); n += 2) {
        const float level = m_reverb_fade.next();

        out[n] += frames[n] * level;
        out[n + 1] += frames[n + 1] * level;
    }
}

Reverb* Renderer::reverb_in(const ObjectSlot& slot) noexcept {
    return static_cast<Reverb*>(slot.object());
}

void Renderer::add_old_reverb(std::span<float> out) noexcept {
    Reverb* const reverb = reverb_in(m_old_reverb);

    // As nearly always.
    if (reverb == nullptr) {
        return;
    }

    std::array<float, kMostFrames * 2> frames{};

    // Nothing is sent to it any more.
    reverb->add_to({}, std::span(frames).first(out.size()));

    for (std::size_t n = 0; n < out.size(); n += 2) {
        const float level = m_old_fade.next();

        out[n] += frames[n] * level;
        out[n + 1] += frames[n + 1] * level;
    }

    // It is silent, and goes back to its owner.
    if (m_old_fade.still()) {
        m_old_reverb.put(nullptr, m_mixed, m_events);
    }
}

void Renderer::exchange_reverb(LentObject* next, std::int64_t frame) noexcept {
    // Silent already.
    if (m_held || m_reverb.object() == nullptr) {
        leave_reverb(reverb_in(m_reverb), kCutFade);
        m_reverb.put(next, frame, m_events);
        return;
    }

    // One that still fades has to go.
    leave_reverb(reverb_in(m_old_reverb), kCutFade);
    m_old_reverb.put(m_reverb.take(), frame, m_events);
    m_old_fade = Ramp(m_reverb_fade.now());
    m_old_fade.go_to(0.0f, kReverbFade);
    m_reverb_fade = Ramp();
    m_reverb.put(next, frame, m_events);
}

void Renderer::leave_reverb(Reverb* reverb, std::int32_t frames) noexcept {
    // None, or silent already.
    if (reverb == nullptr || !m_mixer.leaves()) {
        return;
    }

    NextFrames next;
    const std::span<float> part = next.first(frames);

    // Its lines are too long to copy: it moves on by so much, which the game is not told of anyway.
    reverb->add_to({}, part);
    m_reverb_tail.add(part);
}

void Renderer::act_on_reverb(const Action& action, std::int64_t frame) noexcept {
    const auto* const set = std::get_if<SetReverb>(&action);

    // Another effect, or none; starting afresh there is none.
    if (std::holds_alternative<Reset>(action)) {
        leave_reverb(reverb_in(m_reverb), kCutFade);
        leave_reverb(reverb_in(m_old_reverb), kCutFade);
        m_reverb.put(nullptr, frame, m_events);
        m_old_reverb.put(nullptr, frame, m_events);
    } else if (set != nullptr && !set->keep) {
        exchange_reverb(set->effect, frame);
    }

    Reverb* const reverb = reverb_in(m_reverb);

    // Off: there is nothing to set.
    if (reverb == nullptr) {
        return;
    }

    // The reverb's two commands.
    if (set != nullptr) {
        reverb->set(set->depth, set->feedback);
    } else if (const auto* glide = std::get_if<GlideReverb>(&action)) {
        reverb->glide(glide->depth, glide->delta);
    }
}

}  // namespace openrac::taunter
