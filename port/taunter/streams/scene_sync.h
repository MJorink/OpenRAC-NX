// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The recordings that are locked to a scene's picture (control/scene_lock.h has the arithmetic): how far each
// is from it, by the clock of what is heard, and the tempo it is given for it.

#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>

#include "taunter/control/commands.h"
#include "taunter/control/scene_lock.h"
#include "taunter/control/spsc_queue.h"
#include "taunter/dsp/ramp.h"
#include "taunter/dsp/resampler.h"
#include "taunter/dsp/stretch.h"
#include "taunter/mix/bus.h"
#include "taunter/output/clock.h"
#include "taunter/streams/stream_voice.h"

namespace openrac::taunter {

// The recordings locked at once: a scene has one, and may begin the next before it lets go of it.
constexpr std::size_t kMostLocks = 2;

// How a locked recording did, for the log and the debug overlay. Errors in milliseconds, above 0 for sound
// that is early.
struct SceneReport {
    std::uint32_t stream = 0;   // Which.
    float seconds = 0.0f;       // For how long it was locked.
    float error = 0.0f;         // The error now, or at the end: of what is heard, stretched or not.
    float largest = 0.0f;       // The one farthest from 0, once the first four seconds are over.
    float largest_ever = 0.0f;  // The same from its beginning.
    float tempo = 1.0f;         // The tempo now.
    float slowest = 1.0f;       // The slowest and the fastest.
    float fastest = 1.0f;
    float slowest_game = 1.0f;   // The least the game kept of its rate over a quarter of a second.
    float stretched = 0.0f;      // The seconds in which its pitch was kept.
    float delay = 0.0f;          // From the mix to the speaker, the player's own part included.
    float game = 1.0f;           // The seconds of the recording the game goes through in one, now.
    std::int32_t stretches = 0;  // 1 while its pitch is kept, now.
    std::int32_t jumps = 0;      // How often it jumped.
    Trust trust = Trust::None;   // How the delay is known.
};

// Where the engine learns what is heard. Set by whoever has the output; read by the mixer.
struct HeardLink {
    // The output's clock; null without one, and then nothing is locked.
    std::atomic<const HeardClock*> clock{nullptr};
    // What to add to its delay: the player's own number for this device, in nanoseconds. Atomic.
    std::atomic<std::int64_t> extra_ns{0};
    // The frames the mix waits in the limiter behind the engine. Atomic.
    std::atomic<std::int64_t> limiter{0};
};

// The locks. The mixer thread's, but for take_report() and now(), which are the game's; nothing but the
// constructor allocates.
//
// Neither copyable nor movable; large, so on the heap.
class SceneSync {
public:
    // Reads samples with `resampler`, which outlives it.
    explicit SceneSync(const Resampler& resampler);

    // ---- The mixer ----

    // Takes a tick of the game.
    void tick(const SceneTick& tick) noexcept;
    // The mix stood still for `frames` frames.
    void hold(std::int64_t frames) noexcept;

    // Returns the tick whose doing a command is that acts now: its picture comes next.
    [[nodiscard]] std::int64_t tick_now() const noexcept { return m_line.last() + 1; }

    // Notes that the stream in `slot` starts, or goes on after a pause, at `voice`'s place, as `tick` asked.
    void moves(std::size_t slot, const StreamVoice& voice, std::int64_t tick) noexcept;
    // Notes whether the game has it stand still: nothing is to be caught up then.
    void rest(std::size_t slot, bool rests) noexcept;
    // Locks the stream in `slot`, which `voice` plays. Without a free lock it is left as it is.
    void lock(std::size_t slot, const StreamVoice& voice) noexcept;
    // Lets every one go: each gets back to its own tempo.
    void unlock_all() noexcept;
    // The stream in `slot` is over.
    void drop(std::size_t slot) noexcept;
    // It has another recording behind it now than was read ahead.
    void changed(std::size_t slot) noexcept;

    // Works out the tempo of every lock at `now_ns`, for a block of `frames` frames.
    void begin(std::int64_t now_ns, std::size_t frames, const HeardLink& link) noexcept;
    // Returns how the stream in `slot`, which `voice` plays, plays its next `frames` frames, kMostFrames
    // at most.
    StreamPace pace(std::size_t slot, const StreamVoice& voice, std::size_t frames) noexcept;
    // The same for the `frames`, kPauseFade at most, in which it falls silent. What comes afterwards begins
    // anew.
    StreamPace leaves(std::size_t slot, std::size_t frames) noexcept;
    // Returns the seconds the stream in `slot` is to leave out, for whoever does it to take them off; null
    // when there are none.
    [[nodiscard]] double* jump(std::size_t slot) noexcept;
    // Returns whether the stream in `slot` is to stand still, for its picture to catch up.
    [[nodiscard]] bool stands(std::size_t slot) const noexcept;
    // Notes where the stream in `slot` is at the mix's frame `frame`, after a block.
    void note(std::size_t slot, const StreamVoice& voice, std::int64_t frame) noexcept;

    // ---- The game's thread ----

    // Takes the report of a lock that ended into `report`. Returns false when there is none.
    bool take_report(SceneReport& report) noexcept;
    // Returns how the newest lock does now; its stream is 0 while there is none.
    [[nodiscard]] SceneReport now() const noexcept;

private:
    // Gives a recording's frames some way ahead of where it is heard, from a copy of its voice.
    class Ahead final : public StretchSource {
    public:
        explicit Ahead(const Resampler& resampler) : m_resampler(resampler) {}

        // Begins at `voice`'s place.
        void begin(const StreamVoice& voice) noexcept {
            m_voice = voice;
            m_voice.play_plain();
        }

        void next(double speed, std::span<float> out) noexcept override;

        // Returns whether it has nothing to give: the frames are not read yet.
        [[nodiscard]] bool dry() const noexcept { return m_voice.dry(); }

    private:
        const Resampler& m_resampler;  // As the recording itself is read.
        StreamVoice m_voice;           // The copy. It lets go of no frame.
    };

    // Where a recording was as a frame was mixed.
    struct Mark {
        std::int64_t frame = 0;  // The mix's frame.
        double played = 0.0;     // The seconds played by then, as its tempo has it.
        double beside = 0.0;     // By how many the stretcher was ahead of that.
    };

    // Where one was at any frame, in seconds.
    struct Place {
        double played = 0.0;
        double beside = 0.0;
    };

    // The marks kept: over a second of quanta, longer than any device's delay.
    static constexpr std::size_t kMarks = 512;

    // One lock, with all it needs, so that nothing has to be made for it later.
    struct Lock {
        explicit Lock(const Resampler& resampler) : ahead(resampler) {}

        bool used = false;                 // Whether it has a stream.
        bool leaves = false;               // It was let go, and gets back to its own tempo.
        std::size_t slot = 0;              // Its stream's place.
        double ticks = 0.0;                // The tick the picture was at,
        double played = 0.0;               // and the seconds of the recording that belong to it.
        TempoLoop loop;                    // Its tempo.
        bool rests = false;                // The game has paused it.
        bool stands = false;               // It waits for the picture.
        double jump = 0.0;                 // The seconds to leave out next.
        double since_jump = 0.0;           // The seconds since the last time.
        std::array<Mark, kMarks> marks{};  // Where it was, used in turn.
        std::uint64_t marked = 0;          // How many there were.
        Stretch stretch;                   // Keeps its pitch.
        Ahead ahead;                       // Feeds that.
        bool stretching = false;           // Whether it is under way.
        double aim = 0.0;                  // Where it is to be beside its tempo's place, in frames.
        Ramp blend{0.0f};                  // From the plain recording to the stretched one.
        // The stretched frames.
        std::array<float, std::max<std::size_t>(kMostFrames, kPauseFade) * 2> frames{};
        SceneReport report;  // How it does.
    };

    // Where the picture and the sound of a stream belong together, from moves().
    struct Start {
        double ticks = 0.0;        // The tick,
        double played = 0.0;       // the seconds of the recording,
        std::int64_t time_ns = 0;  // and when that was.
        bool kept = false;         // Whether a scene has gone by it already.
    };

    // Returns the lock of the stream in `slot`, or null.
    [[nodiscard]] Lock* find(std::size_t slot) const noexcept;
    // Goes on by `frames` frames with `lock`'s stretcher, which is under way. Returns how they are played.
    static StreamPace stretched(Lock& lock, std::size_t frames) noexcept;
    // Works out `lock`'s tempo.
    void steer(Lock& lock, std::int64_t now_ns, double seconds, const HeardLink& link) noexcept;
    // Returns where `lock`'s recording is that leaves the speaker at the mix's frame `frame`. It has a mark.
    static Place played_at(const Lock& lock, double frame) noexcept;
    // Ends `lock` and leaves its report.
    void end(Lock& lock) noexcept;

    std::array<std::unique_ptr<Lock>, kMostLocks> m_locks;  // Null when it is not able.
    std::array<Start, kMostStreams> m_starts{};             // By slot.
    TickLine m_line;                                        // The game's ticks.
    SceneTick m_tick;                                       // The last one.
    std::int64_t m_now_ns = 0;                              // The last begin()'s.

    SpscQueue<SceneReport, 16> m_reports;  // Of those that ended.
    std::array<std::atomic<std::uint32_t>, sizeof(SceneReport) / 4>
        m_live{};                             // now()'s, word by word.
    std::atomic<std::uint32_t> m_version{0};  // As StreamPositions has it.
};

}  // namespace openrac::taunter
