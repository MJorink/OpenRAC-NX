// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The game thread's side of the recordings: which streams there are and what they play, and every answer
// about them without waiting for the mixer or for the worker that reads them.

#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <span>
#include <vector>

#include "taunter/api/engine.h"
#include "taunter/control/bank_loader.h"
#include "taunter/control/game_calls.h"
#include "taunter/control/handles.h"
#include "taunter/control/registry.h"
#include "taunter/streams/decode_worker.h"
#include "taunter/streams/positions.h"
#include "taunter/streams/stream_player.h"
#include "taunter/streams/track.h"

namespace openrac::taunter {

// What the recordings need of the engine. All of it is the engine's, and outlives them.
struct RecordingParts {
    Registry& registry;                // The way to the mixer, and the events.
    const StreamPositions& positions;  // Where the mixer says how far each stream is.
    StreamPlayer& player;              // Its set_gain() alone.
    BankLoader& loader;                // Says what is at a sector.
    DecodeWorker& worker;              // Reads it.
    GameCalls& calls;                  // Knows the game's thread.
};

// The streams. The game's thread's alone, but for set_group_gain() and stop_readers(): a call from another
// does nothing and answers 0.
//
// A stream is one recording or several, one after the other; each has a handle of its own, and any of them
// names the stream. When it has ended in the mix it is there until the output has played that.
class Recordings final : public Streams {
public:
    explicit Recordings(const RecordingParts& parts) : m_parts(parts) {}

    std::uint32_t play(const StreamRequest& request) override;
    bool live(std::uint32_t stream) override;
    bool buffered(std::uint32_t stream) override;
    std::int32_t remaining_ms(std::uint32_t stream) override;
    std::int32_t track_count(std::uint32_t stream) override;
    void stop(std::uint32_t stream) override;
    void pause(std::uint32_t stream, bool paused) override;
    void set_volume(std::uint32_t stream, std::int32_t volume) override;
    void hold_music(bool held) override;
    void set_group_gain(std::int32_t group, float gain) override;
    std::size_t states(std::span<StreamState> states) override;

    void read_at_once(bool at_once) override {
        // Those that were are read on by the thread.
        if (!at_once) {
            m_parts.worker.hand_over();
        }

        m_at_once.store(at_once, std::memory_order_relaxed);
    }

    [[nodiscard]] bool reads_at_once() const override {
        return m_at_once.load(std::memory_order_relaxed);
    }

    void stop_readers() override { m_parts.worker.stop(); }

    // ---- 989snd's calls that can be about a recording ----

    // Sounds::set_params for a stream's handle: the stream's volume and pan.
    std::uint32_t set_params(std::uint32_t stream, std::int32_t mask, const SoundParams& params);
    // Sounds::playing and Sounds::stop for one: the library's calls know only a stream that has ended
    // and is still being heard.
    bool only_heard(std::uint32_t stream);
    void forget_heard(std::uint32_t stream);
    // Sounds::pause for one: going on, it plays although its group was paused.
    void pause_whole(std::uint32_t stream, bool paused);
    // Notes that the groups of `mask` are paused, or go on; the registry has sent it.
    void note_pause(std::uint32_t mask, bool paused);

    // ---- The engine's ----

    // Reads what the mixer has said: once a tick.
    void tick() { refresh(); }

    // Locks the recordings of a scene that are heard to its picture, once each; out of one, lets them go.
    void lock_scene(bool scene);

    // Forgets every stream: a save state was loaded, and the mixer has none any more.
    void start_afresh();
    // Cuts the streams of the groups of `mask` (Sounds::stop_groups).
    void stop_groups(std::uint32_t mask);

    // Adds to `sum` which streams there are and how far each is.
    void add_to(Checksum& sum);

    // Returns the number the next recording's handle gets, and sets it (Engine::save_handles).
    [[nodiscard]] std::uint32_t next_handle() const { return m_next; }

    void set_next_handle(std::uint32_t next) { m_next = next; }

private:
    // A stream there is.
    struct Stream {
        std::vector<std::uint32_t> handles;  // The first is its number for the mixer.
        std::size_t slot = 0;                // Its place in the mixer.
        std::deque<Track*> tracks;  // What it plays and what waits; the mixer has them lent.
        std::uint32_t over = 0;     // How many recordings it is done with.
        std::int32_t pan = 0;       // Degrees from the middle.
        std::int32_t volume = 0;    // The game's volume for it.
        std::int32_t group = 0;     // Its volume group.
        bool paused = false;        // By the game.
        bool group_paused = false;  // With its group.
        // Its pause and its volume as the music was held. One that starts while it is held has these, so
        // that it plays at full volume afterwards.
        bool held_paused = false;
        std::int32_t held_volume = 0x400;
        StreamPosition at;    // Where the mixer last said it is.
        bool locked = false;  // Locked to the scene's picture.
    };

    // A handle whose stream has ended in the mix.
    struct Ended {
        std::uint32_t handle = 0;  // The handle.
        std::int64_t frame = 0;    // The mix's frame at which it ended.
    };

    // Reads the events and the positions, and forgets what is over for the game now.
    void refresh();
    // Forgets the stream `event` says has ended, unless a recording was put after its last meanwhile.
    void end(const Event& event);
    // Reads where `stream` is, and lets go of the recordings it is done with.
    void read_position(Stream& stream);
    // Returns the stream `handle` names, or null.
    Stream* find(std::uint32_t handle);
    // Returns when the stream of `handle`, which is still being heard, ended; or null.
    [[nodiscard]] const Ended* find_ended(std::uint32_t handle) const;
    // Makes a new stream as `request` has it. Returns null, with a warning in the log, when there is no
    // place for one.
    Stream* add_stream(const StreamRequest& request);
    // Returns whether `stream` stands still.
    [[nodiscard]] bool waits(const Stream& stream) const;
    // Returns how much of what `stream` has played is not heard yet, in frames of 48 kHz at its own tempo.
    [[nodiscard]] std::int64_t unheard(const Stream& stream) const;

    // Sets a stream's pause or volume, and tells the mixer when that is new.
    void set_paused(Stream& stream, bool paused) {
        set_pauses(stream, paused, stream.group_paused);
    }

    // The same for its own pause and its group's together.
    void set_pauses(Stream& stream, bool paused, bool group_paused);
    void set_stream_volume(Stream& stream, std::int32_t volume);
    // Tells the mixer the stream's volume and pan.
    void send_volume(const Stream& stream);
    // Cuts `stream` in the mixer, and frees its place. The caller forgets it.
    void cut(const Stream& stream);

    RecordingParts m_parts;                    // The engine's.
    std::vector<Stream> m_streams;             // In the order they started.
    std::vector<Ended> m_ended;                // Those that are still being heard.
    std::array<bool, kMostStreams> m_slots{};  // Whether a place is taken.
    std::uint32_t m_next = 1;                  // The next handle's number.
    bool m_music_held = false;                 // hold_music()'s.
    bool m_locked = false;                     // True while any stream was locked.
    bool m_full = false;                       // True once the log has that there are too many.
    std::atomic<bool> m_at_once{false};        // read_at_once()'s; the rendering thread asks it.
};

}  // namespace openrac::taunter
