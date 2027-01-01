// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The locks (scene_sync.h).

#include "taunter/streams/scene_sync.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <type_traits>
#include <utility>

namespace openrac::taunter {
namespace {

constexpr double kRate = 48'000.0;
constexpr double kSecondNs = 1e9;
// A recording that began longer ago than this before it was locked is taken as it is then: what parted it
// from the picture earlier is not this scene's.
constexpr std::int64_t kFreshNs = 500'000'000;
// A scene may jump once in so long.
constexpr double kBetweenJumps = 5.0;
// The recording that waited goes on when it is this near.
constexpr double kNearSeconds = 0.02;
// The way from the stretched recording back to the plain one, which are at the same place then: 5 ms.
constexpr std::int32_t kBlend = 240;
// The stretcher makes up for an error by its own beats, up to so many frames, 10 ms; the tempo for the rest. It is
// told of one over a tenth of a second.
constexpr double kMostAim = 480.0;
constexpr double kAimSeconds = 0.1;
// What must be read of a recording for its stretcher to begin: three times what that looks ahead for.
constexpr double kAheadSeconds = 0.1;

static_assert(kAheadSeconds * kRate >= 3.0 * static_cast<double>(Stretch::kAhead));
// The errors of a lock's first seconds are the device's delay being taken back.
constexpr float kSettles = 4.0f;

static_assert(std::is_trivially_copyable_v<SceneReport> && sizeof(SceneReport) % 4 == 0);

}  // namespace

SceneSync::SceneSync(const Resampler& resampler) {
    // Here, for the mixer thread may not.
    for (std::unique_ptr<Lock>& lock : m_locks) {
        lock = std::make_unique<Lock>(resampler);
    }
}

void SceneSync::Ahead::next(double speed, std::span<float> out) noexcept {
    StreamPace pace;

    pace.tempo = speed;
    std::ranges::fill(out, 0.0f);
    m_voice.add_to(m_resampler, {}, out, pace);
}

SceneSync::Lock* SceneSync::find(std::size_t slot) const noexcept {
    for (const std::unique_ptr<Lock>& lock : m_locks) {
        if (lock != nullptr && lock->used && lock->slot == slot) {
            return lock.get();
        }
    }

    return nullptr;
}

// ---- What the commands say ----

void SceneSync::tick(const SceneTick& tick) noexcept {
    m_tick = tick;
    m_line.tick(tick.index, tick.time_ns);
}

void SceneSync::hold(std::int64_t frames) noexcept {
    m_line.hold(static_cast<std::int64_t>(static_cast<double>(frames) * kSecondNs / kRate));
}

void SceneSync::rest(std::size_t slot, bool rests) noexcept {
    if (Lock* const lock = find(slot)) {
        lock->rests = rests;
    }
}

void SceneSync::moves(std::size_t slot, const StreamVoice& voice, std::int64_t tick) noexcept {
    m_starts[slot] = {static_cast<double>(tick), voice.played(), m_now_ns};

    if (Lock* const lock = find(slot)) {
        lock->ticks = m_starts[slot].ticks;
        lock->played = m_starts[slot].played;
        lock->marked = 0;
    }
}

void SceneSync::lock(std::size_t slot, const StreamVoice& voice) noexcept {
    // It is; or it was until a moment ago, and still knows where its picture is.
    if (Lock* const known = find(slot)) {
        if (std::exchange(known->leaves, false)) {
            known->report = {.stream = voice.stream()};
        }

        return;
    }

    auto free = std::ranges::find_if(m_locks, [](const auto& lock) { return !lock->used; });

    // One that is only on its way back gives up its place.
    if (free == m_locks.end()) {
        free = std::ranges::find_if(m_locks, [](const auto& lock) { return lock->leaves; });
    }

    // Two scenes' recordings at once are not known of.
    if (free == m_locks.end()) {
        return;
    }

    Lock& lock = **free;
    Start& start = m_starts[slot];
    const bool fresh = start.kept || m_now_ns - start.time_ns < kFreshNs;

    // As it began, or as it is now; and so for every scene that shares it.
    if (!fresh) {
        start.ticks = static_cast<double>(m_line.last());
        start.played = voice.played();
    }

    start.kept = true;

    lock.used = true;
    lock.leaves = false;
    lock.slot = slot;
    lock.ticks = start.ticks;
    lock.played = start.played;
    lock.loop = {};
    lock.rests = false;
    lock.stands = false;
    lock.jump = 0.0;
    lock.since_jump = kBetweenJumps;
    lock.marked = 0;
    lock.stretching = false;
    lock.aim = 0.0;
    lock.blend = Ramp(0.0f);
    lock.report = {.stream = voice.stream()};
}

void SceneSync::unlock_all() noexcept {
    for (const std::unique_ptr<Lock>& lock : m_locks) {
        // What it did until now is its scene's.
        if (lock != nullptr && lock->used && !std::exchange(lock->leaves, true)) {
            (void)m_reports.push(lock->report);
        }
    }
}

void SceneSync::end(Lock& lock) noexcept {
    lock.used = false;

    // That was said as its scene ended.
    if (!lock.leaves) {
        (void)m_reports.push(lock.report);
    }
}

void SceneSync::drop(std::size_t slot) noexcept {
    if (Lock* const lock = find(slot)) {
        end(*lock);
    }
}

void SceneSync::changed(std::size_t slot) noexcept {
    // It begins anew, from what there is now.
    if (Lock* const lock = find(slot)) {
        lock->stretching = false;
        lock->blend = Ramp(0.0f);
    }
}

// ---- The tempo ----

SceneSync::Place SceneSync::played_at(const Lock& lock, double frame) noexcept {
    const std::uint64_t oldest = lock.marked > kMarks ? lock.marked - kMarks : 0;
    std::uint64_t at = lock.marked - 1;

    // Back to the last mark before that frame.
    while (at > oldest && static_cast<double>(lock.marks[at % kMarks].frame) > frame) {
        --at;
    }

    const Mark& before = lock.marks[at % kMarks];
    const double past = frame - static_cast<double>(before.frame);

    // Before the first one it had not begun: it is as far back as that is long ago. The same past the last.
    if (past < 0.0 || at + 1 == lock.marked) {
        return {before.played + past / kRate, before.beside};
    }

    const Mark& after = lock.marks[(at + 1) % kMarks];

    return {
        before.played
            + (after.played - before.played) * past
                  / static_cast<double>(after.frame - before.frame),
        before.beside,
    };
}

void SceneSync::steer(
    Lock& lock, std::int64_t now_ns, double seconds, const HeardLink& link
) noexcept {
    const HeardClock* const clock = link.clock.load(std::memory_order_acquire);
    const Trust trust = clock != nullptr ? clock->trust() : Trust::None;
    const double usual = m_tick.tick_rate / m_tick.video_rate;
    const double seen = m_line.rate() / m_tick.video_rate;
    // A tick that came late by itself is no new rate.
    const double rate = seen > 0.0 && std::abs(seen - usual) >= 0.01 ? seen : usual;
    TempoLoop::Input input{.rate = rate, .seconds = seconds, .trusted = false};
    SceneReport& report = lock.report;
    double beside = 0.0;

    if (lock.leaves) {
        input.rate = 1.0;
    } else if (trust != Trust::None && lock.marked > 0) {
        const double extra = static_cast<double>(link.extra_ns.load(std::memory_order_relaxed));
        const auto held = static_cast<double>(link.limiter.load(std::memory_order_relaxed));
        // What leaves the speaker now, and what the picture on the screen now needs.
        const auto [have, stretched] =
            played_at(lock, clock->frame_at(now_ns) - held - extra * kRate / kSecondNs);
        const double want =
            lock.played
            + (m_line.ticks_at(now_ns - m_tick.show_ns) - lock.ticks) / m_tick.video_rate;

        input.error = have - want;
        beside = stretched;
        input.trusted = true;
        report.delay = static_cast<float>(
            (static_cast<double>(lock.marked > 0 ? lock.marks[(lock.marked - 1) % kMarks].frame : 0)
             - clock->frame_at(now_ns))
                / kRate * 1000.0
            + extra / 1e6
        );
    }

    lock.loop.next(input);
    lock.aim += (std::clamp(-input.error * kRate, -kMostAim, kMostAim) - lock.aim)
                * std::min(seconds / kAimSeconds, 1.0);
    lock.since_jump += seconds;

    // Too far to be caught up: over it, or a wait until the picture is there.
    if (input.trusted && std::abs(input.error) > kJumpSeconds && lock.since_jump >= kBetweenJumps) {
        lock.since_jump = 0.0;
        ++report.jumps;
        lock.stands = input.error > 0.0;
        lock.jump = std::max(-input.error, 0.0);
    }

    lock.stands = lock.stands && input.trusted && input.error > kNearSeconds;

    // What the ear has: the stretcher is beside its place by a part of a beat.
    const auto error = static_cast<float>((input.error + beside) * 1000.0);

    report.seconds += static_cast<float>(seconds);
    report.trust = trust;
    report.tempo = static_cast<float>(lock.loop.tempo());
    report.game = static_cast<float>(rate);
    report.stretches = lock.loop.stretches() ? 1 : 0;

    // What it was let go at is its last.
    if (!lock.leaves) {
        report.error = error;
        report.slowest = std::min(report.slowest, report.tempo);
        report.fastest = std::max(report.fastest, report.tempo);
        report.slowest_game = std::min(report.slowest_game, static_cast<float>(rate / usual));
        report.stretched += lock.loop.stretches() ? static_cast<float>(seconds) : 0.0f;

        if (std::abs(error) > std::abs(report.largest_ever)) {
            report.largest_ever = error;
        }

        if (report.seconds > kSettles && std::abs(error) > std::abs(report.largest)) {
            report.largest = error;
        }
    }
}

void SceneSync::begin(std::int64_t now_ns, std::size_t frames, const HeardLink& link) noexcept {
    SceneReport live;

    m_now_ns = now_ns;

    for (const std::unique_ptr<Lock>& lock : m_locks) {
        if (lock == nullptr || !lock->used) {
            continue;
        }

        // Paused, it has no picture to be with.
        if (!lock->rests || lock->leaves) {
            steer(*lock, now_ns, static_cast<double>(frames) / kRate, link);
        }

        live = lock->report;

        // Its own tempo again, and no stretching any more.
        if (lock->leaves && lock->loop.tempo() == 1.0 && !lock->stretching) {
            end(*lock);
        }
    }

    std::array<std::uint32_t, sizeof(SceneReport) / 4> words;
    const std::uint32_t version = m_version.load(std::memory_order_relaxed);

    // For whoever looks on.
    std::memcpy(words.data(), &live, sizeof live);
    m_version.store(version + 1, std::memory_order_relaxed);

    for (std::size_t n = 0; n < words.size(); ++n) {
        m_live[n].store(words[n], std::memory_order_release);
    }

    m_version.store(version + 2, std::memory_order_release);
}

bool SceneSync::stands(std::size_t slot) const noexcept {
    const Lock* const lock = find(slot);

    return lock != nullptr && lock->stands;
}

double* SceneSync::jump(std::size_t slot) noexcept {
    Lock* const lock = find(slot);

    return lock != nullptr && lock->jump > 0.0 ? &lock->jump : nullptr;
}

StreamPace SceneSync::stretched(Lock& lock, std::size_t frames) noexcept {
    const std::span<float> out = std::span(lock.frames).first(frames * 2);
    StreamPace pace;

    pace.tempo = lock.loop.tempo();
    lock.stretch.read(
        lock.ahead, {.tempo = pace.tempo, .aim = lock.aim, .settles = !lock.loop.stretches()}, out
    );
    pace.stretched = out;
    pace.stretch = lock.blend;
    lock.blend.skip(static_cast<std::int32_t>(frames));

    return pace;
}

StreamPace SceneSync::leaves(std::size_t slot, std::size_t frames) noexcept {
    Lock* const lock = find(slot);
    StreamPace pace;

    // As it is.
    if (lock == nullptr) {
        return pace;
    }

    // At its tempo, in the way it was heard.
    if (std::exchange(lock->stretching, false)) {
        pace = stretched(*lock, frames);
    } else {
        pace.tempo = lock->loop.tempo();
    }

    return pace;
}

StreamPace SceneSync::pace(
    std::size_t slot, const StreamVoice& voice, std::size_t frames
) noexcept {
    Lock* const lock = find(slot);
    StreamPace pace;

    // Nearly every stream.
    if (lock == nullptr) {
        return pace;
    }

    pace.tempo = lock->loop.tempo();
    const bool wanted = kSlowing == Slowing::Stretch && lock->loop.stretches();

    // It begins at the recording's place, some of which it reads ahead.
    if (wanted && !lock->stretching && voice.read_ahead() > kAheadSeconds) {
        lock->ahead.begin(voice);
        lock->stretch.begin(lock->ahead);
        lock->stretching = true;
        // Its first frame is the recording's next one.
        lock->blend = Ramp(1.0f);
    }

    // The plain recording alone.
    if (!lock->stretching) {
        return pace;
    }

    // Back from the place where the plain one is; or from wherever, on what is read already, when the frames ahead are
    // late.
    const bool stays = (wanted || !lock->stretch.settled()) && !lock->ahead.dry();
    const float target = stays ? 1.0f : 0.0f;

    if (lock->blend.target() != target) {
        lock->blend.go_to(target, kBlend);
    }

    pace = stretched(*lock, frames);

    // All the way back.
    if (!stays && lock->blend.still()) {
        lock->stretching = false;
    }

    return pace;
}

void SceneSync::note(std::size_t slot, const StreamVoice& voice, std::int64_t frame) noexcept {
    if (Lock* const lock = find(slot)) {
        lock->marks[lock->marked % kMarks] =
            {frame, voice.played(), lock->stretching ? lock->stretch.offset() / kRate : 0.0};
        ++lock->marked;
    }
}

// ---- The game's thread ----

bool SceneSync::take_report(SceneReport& report) noexcept {
    const SceneReport* const oldest = m_reports.front();

    if (oldest == nullptr) {
        return false;
    }

    report = *oldest;
    m_reports.pop();

    return true;
}

SceneReport SceneSync::now() const noexcept {
    // Again when it was written meanwhile.
    while (true) {
        const std::uint32_t version = m_version.load(std::memory_order_acquire);
        std::array<std::uint32_t, sizeof(SceneReport) / 4> words;

        for (std::size_t n = 0; n < words.size(); ++n) {
            words[n] = m_live[n].load(std::memory_order_acquire);
        }

        if ((version & 1) == 0 && m_version.load(std::memory_order_relaxed) == version) {
            SceneReport report;

            std::memcpy(&report, words.data(), sizeof report);

            return report;
        }
    }
}

}  // namespace openrac::taunter
