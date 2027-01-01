// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The voices on their way to the mix (chat_player.h).

#include "taunter/streams/chat_player.h"

#include <algorithm>
#include <cmath>

namespace openrac::taunter {
namespace {

// Full scale of the samples as they wait.
constexpr float kFull = 32'767.0f;
// The most a voice, and all of them, may have: the voice chat's rule since it exists, which leaves the game room.
constexpr float kMostOne = 0.65f;
constexpr float kMostAll = 0.8f;
// How long a voice takes to a new place: as long as its thread's turn, so it is on its way all the time.
constexpr std::int32_t kMove = 480;

}  // namespace

// ---- The chat's thread ----

std::size_t ChatPlayer::queued(std::size_t voice) const noexcept {
    const Voice& v = m_voices[voice];
    // What is cut does not count, whether the mixer has seen that or not.
    const std::int64_t from = std::max(
        v.taken.load(std::memory_order_acquire), v.cut_frames.load(std::memory_order_relaxed)
    );

    return static_cast<std::size_t>(v.pushed.load(std::memory_order_relaxed) - from);
}

std::size_t ChatPlayer::wanted(std::size_t voice) const noexcept {
    const auto reserve =
        static_cast<std::size_t>(m_voices[voice].reserve.load(std::memory_order_relaxed));

    return reserve - std::min(reserve, queued(voice));
}

bool ChatPlayer::push(std::size_t voice, const ChatPart& part) noexcept {
    Voice& v = m_voices[voice];
    const std::int64_t pushed = v.pushed.load(std::memory_order_relaxed);
    const auto room =
        static_cast<std::int64_t>(kRoom) - (pushed - v.taken.load(std::memory_order_acquire));
    const std::size_t count = std::min(part.samples.size(), kChatPart);

    // Nothing; or nobody mixes.
    if (count == 0 || static_cast<std::int64_t>(count) > room) {
        return false;
    }

    // Before the part, whose reader sees them then.
    for (std::size_t n = 0; n < count; ++n) {
        v.samples[(static_cast<std::size_t>(pushed) + n) % kRoom] = static_cast<std::int16_t>(
            std::lround(std::clamp(part.samples[n], -1.0f, 1.0f) * kFull)
        );
    }

    if (!v.parts.push({static_cast<std::uint32_t>(count), part.place, part.volume, part.first})) {
        return false;
    }

    v.pushed.store(pushed + static_cast<std::int64_t>(count), std::memory_order_release);

    return true;
}

void ChatPlayer::cut(std::size_t voice) noexcept {
    Voice& v = m_voices[voice];

    v.cut_frames.store(v.pushed.load(std::memory_order_relaxed), std::memory_order_relaxed);
    v.cut_parts.store(v.parts.written(), std::memory_order_release);
}

// ---- The mixer's ----

void ChatPlayer::leave_out(Voice& voice) noexcept {
    const std::uint64_t to = voice.cut_parts.load(std::memory_order_acquire);

    // Nothing, as nearly always.
    if (voice.parts.read() >= to) {
        return;
    }

    std::int64_t frames = -static_cast<std::int64_t>(voice.at);

    // All that was there when it was cut.
    while (voice.parts.read() < to) {
        frames += voice.parts.front()->count;
        voice.parts.pop();
    }

    voice.at = 0;
    voice.taken
        .store(voice.taken.load(std::memory_order_relaxed) + frames, std::memory_order_release);
    // No word more of it: only its last frame goes down to silence, so that it does not click.
    stop(voice);
}

void ChatPlayer::stop(Voice& voice) noexcept {
    // It has.
    if (!voice.plays) {
        return;
    }

    voice.plays = false;
    // From full, whatever was left of the time before.
    voice.left = Ramp(1.0f);
    voice.left.go_to(0.0f, kCutFade);
}

void ChatPlayer::begin(Voice& voice, const Pan& there, bool gap) noexcept {
    const std::int32_t reserve = voice.reserve.load(std::memory_order_relaxed);

    // Its thread was late, and may be again.
    if (gap) {
        voice.reserve
            .store(std::min(reserve + kReserveStep, kMostReserve), std::memory_order_relaxed);
        voice.calm = 0;
    }

    voice.plays = true;
    voice.level = Ramp(0.0f);
    voice.level.go_to(1.0f, kGainRamp);

    // Its last frame may still be on its way down.
    if (voice.left.still()) {
        voice.sound.begin(there);
    } else {
        voice.sound.go_to(there, kGainRamp);
    }
}

std::size_t ChatPlayer::read(Voice& voice, std::span<float> mono, Layout layout) noexcept {
    const auto from = static_cast<std::size_t>(voice.taken.load(std::memory_order_relaxed));
    std::size_t done = 0;

    // From part to part.
    while (done < mono.size()) {
        const Part* const part = voice.parts.front();

        if (part == nullptr) {
            break;
        }

        // To where it is by now.
        if (voice.at == 0) {
            const Pan there = pan(layout, part->place);

            voice.spot = part->place;

            if (voice.plays) {
                voice.sound.go_to(there, kMove);
            } else {
                begin(voice, there, !part->first);
            }
        }

        const std::size_t count = std::min(mono.size() - done, part->count - voice.at);

        for (std::size_t n = 0; n < count; ++n) {
            const float sample =
                static_cast<float>(voice.samples[(from + done + n) % kRoom]) / kFull * part->volume;

            mono[done + n] = std::clamp(sample, -kMostOne, kMostOne) * voice.level.next();
        }

        done += count;
        voice.at += count;

        // Played.
        if (voice.at == part->count) {
            voice.parts.pop();
            voice.at = 0;
        }
    }

    // What stop() goes on from.
    if (done > 0) {
        voice.last = mono[done - 1];
    }

    return done;
}

void ChatPlayer::change(std::size_t voice, std::span<float> mono) noexcept {
    std::array<float, kMostFrames * 2> samples;
    const std::span<float> sides = std::span(samples).first(mono.size() * 2);

    // The effects have two sides; a voice is the same on both.
    for (std::size_t n = 0; n < mono.size(); ++n) {
        sides[n * 2] = mono[n];
        sides[n * 2 + 1] = mono[n];
    }

    m_effects.sound(voice, SoundKind::Voice, m_voices[voice].spot, sides);

    for (std::size_t n = 0; n < mono.size(); ++n) {
        mono[n] = sides[n * 2];
    }
}

void ChatPlayer::count(Voice& voice, std::int32_t frames) noexcept {
    voice.calm += frames;

    // Its thread has been in time for long.
    if (voice.calm >= kCalm) {
        const std::int32_t reserve = voice.reserve.load(std::memory_order_relaxed);

        voice.calm = 0;
        voice.reserve
            .store(std::max(reserve - kReserveStep, kLeastReserve), std::memory_order_relaxed);
    }
}

bool ChatPlayer::mix(std::size_t frames, Layout layout) noexcept {
    m_field.begin(frames);
    m_effects.begin(frames);
    const bool effects = m_effects.at(EffectPlace::Sounds);

    // Voice by voice.
    for (std::size_t n = 0; n < m_voices.size(); ++n) {
        Voice& voice = m_voices[n];

        leave_out(voice);

        const std::span<float> mono = std::span(m_mono).first(frames);
        const bool played = voice.plays;
        const std::size_t there = read(voice, mono, layout);

        // Somebody begins to speak.
        if (effects && !played && voice.plays) {
            m_effects.start(n);
        }

        // It has no more, or never had.
        if (there < frames) {
            stop(voice);
        }

        count(voice, static_cast<std::int32_t>(there));
        voice.taken.fetch_add(static_cast<std::int64_t>(there), std::memory_order_release);

        // Nothing of it is left.
        if (there == 0 && voice.left.still()) {
            continue;
        }

        // Its last frame, down to silence; then nothing.
        for (float& sample : mono.subspan(there)) {
            sample = voice.last * voice.left.next();
        }

        // The player hears his own as it is.
        if (effects && n != kOwnVoice) {
            change(n, mono);
        }

        voice.sound.add_to(mono, m_field.feeds());
        m_field.use();
    }

    if (effects) {
        add_own();
    }

    return m_field.used();
}

void ChatPlayer::add_own() noexcept {
    std::array<float, kMostFrames * 2> samples{};
    const std::span<float> own = std::span(samples).first(m_field.feeds().size() * 2);

    m_effects.finish_sounds(own);

    // From the front, wherever the voices are.
    for (std::size_t side = 0; side < kFrontFeeds; ++side) {
        const std::span<float> feed = m_field.feeds().use(side);

        for (std::size_t n = 0; n < feed.size(); ++n) {
            feed[n] += own[n * 2 + side];
        }
    }

    m_field.use();
}

void ChatPlayer::add_to(std::span<float> out, Layout layout, float volume) noexcept {
    const std::size_t channels = channels_of(layout);
    const std::size_t others = channels - kFrontFeeds;
    const std::size_t frames = out.size() / channels;
    const float wanted = volume * m_wanted.load(std::memory_order_relaxed);

    m_field.set_layout(layout);

    // No more at once than the feeds hold.
    for (std::size_t at = 0; at < frames;) {
        const std::size_t part = std::min(kMostFrames, frames - at);

        // Nobody speaks: there is no way to go for the volume either.
        if (!mix(part, layout)) {
            m_volume = Ramp(wanted);
            at += part;
            continue;
        }

        if (m_volume.target() != wanted) {
            m_volume.go_to(wanted, kGainRamp);
        }

        const std::span<float> front = std::span(m_front).first(part * kFrontFeeds);
        const std::span<float> around = std::span(m_around).first(part * others);

        std::ranges::fill(front, 0.0f);
        std::ranges::fill(around, 0.0f);
        m_field.finish(Ramp(1.0f), front, around);
        Ramp level = m_volume;

        // Frame by frame, every loudspeaker.
        for (std::size_t n = 0; n < part; ++n) {
            const float gain = level.next();
            const std::span<float> to = out.subspan((at + n) * channels, channels);

            for (std::size_t c = 0; c < channels; ++c) {
                const float sample = c < kFrontFeeds ? front[n * kFrontFeeds + c]
                                                     : around[n * others + c - kFrontFeeds];

                to[c] += std::clamp(sample, -kMostAll, kMostAll) * gain;
            }
        }

        m_volume.skip(static_cast<std::int32_t>(part));
        at += part;
    }
}

}  // namespace openrac::taunter
