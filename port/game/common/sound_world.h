// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// What the game's world is like for the effects on the sound (taunter/api/effects.h): what stands between the
// listener and a sound, what is around him, the water, the blasts. All of it is read from the game's memory once a
// tick, with a few lines through the level's walls, and the game never knows.

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <vector>

#include "game/common/level_grid.h"
#include "game/common/level_walls.h"
#include "game/common/profile.h"
#include "polaris/core/math.h"
#include "taunter/api/types.h"

namespace openrac::host {

// The world as it is heard. The game's thread's.
class HeardWorld {
public:
    // The most lines in one tick, whoever asks (the plan's limit).
    static constexpr int kLines = 8;

    HeardWorld() { clear(); }

    // Begins a tick `seconds` after the last: `ram` is the game's main memory, `places` where it keeps the walls and
    // the water, `ears` where the listeners are, one a player.
    void begin(
        std::span<const std::uint8_t> ram,
        const SoundWorldPlaces& places,
        std::span<const renderer::Vec3> ears,
        float seconds
    );
    // Forgets everything: another level, or nobody asks any more.
    void clear();

    // Returns how much of the sound at `position` stands behind walls for the listener nearest to it: 0 or 1, by one
    // line. `key` names it from tick to tick. One that is new gets its line at once while the tick has any; the
    // others take turns, and in between the answer is the last.
    float walls(std::uint64_t key, const renderer::Vec3& position);

    // Returns the way from the nearest listener to `position`.
    [[nodiscard]] renderer::Vec3 from_nearest(const renderer::Vec3& position) const;

    // Notes that something blew up at `position`, `size` big, 1 being an ordinary blast.
    void blast(const renderer::Vec3& position, float size);
    // Returns how big the blast is whose sound begins now at `position`; 0 when that is none's.
    [[nodiscard]] float blast_at(const renderer::Vec3& position) const;

    // Looks around the listener, a line a tick.
    void look_around();

    // Returns what the engine is told.
    [[nodiscard]] taunter::SoundWorld world() const { return m_world; }

private:
    // The directions of look_around(): eight around, four up at 45 degrees between those, and one straight up.
    static constexpr std::size_t kAround = 8;
    static constexpr std::size_t kUp = 5;

    // A sound, or a voice.
    struct Known {
        float walls = 0.0f;      // What its last line said.
        std::int64_t cast = 0;   // The tick of that line.
        std::int64_t asked = 0;  // The last tick it was asked for.
        bool due = false;        // Whether it is its turn.
    };

    // One that blew up.
    struct Blast {
        renderer::Vec3 position{};  // Where.
        float size = 0.0f;          // blast()'s.
        std::int64_t tick = 0;      // When.
    };

    // Works out who gets a line in this tick.
    void take_turns();
    // Returns where on the line from `from` to `to`, 0 to 1, the level's first wall is.
    [[nodiscard]] std::optional<float> wall(
        const renderer::Vec3& from, const renderer::Vec3& to
    ) const;
    // Returns whether the first listener is under water, as `places` says of it.
    [[nodiscard]] bool under_water(
        std::span<const std::uint8_t> ram, const SoundWorldPlaces& places
    ) const;

    std::vector<renderer::Vec3> m_ears;      // The listeners.
    LevelWalls m_walls{{}, 0};               // The level, for this tick,
    LevelGrid m_grid{{}, 0};                 // where the game has it as a grid.
    std::size_t m_up = 2;                    // The axis that points up.
    std::int64_t m_tick = 0;                 // The tick's number.
    int m_lines = 0;                         // The lines it has left.
    std::map<std::uint64_t, Known> m_known;  // By key.
    std::array<float, kAround + kUp>
        m_distances{};            // What look_around() found; below 0 for nothing.
    std::vector<Blast> m_blasts;  // Those of the last moment.
    std::size_t m_direction = 0;  // Where it looks next.
    taunter::SoundWorld m_world;  // What it all comes to.
};

}  // namespace openrac::host
