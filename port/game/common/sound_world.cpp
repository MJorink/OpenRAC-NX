// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Lines through the level, shared out among those who ask (sound_world.h).

#include "game/common/sound_world.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <optional>

#include "game/common/guest_read.h"

namespace openrac::host {
namespace {

// A line ends so many units before the sound, and that much above: what makes it often stands at a wall or on the
// ground, which are not between. START VALUES, as the next two.
constexpr float kShort = 1.0f;
constexpr float kLift = 0.5f;
// The furthest a sound is asked about, as the games' own tests.
constexpr float kReach = 64.0f;
// The lines of a tick that are kept for sounds that begin in it, and for look_around().
constexpr int kForNew = 3;
constexpr int kForLook = 1;
// How long one is known that nobody asks for, in ticks.
constexpr std::int64_t kForget = 120;
// How far a wall may be to be around the listener.
constexpr float kAroundReach = 48.0f;
// How deep a water may be for one in it to be under it.
constexpr float kWaterReach = 64.0f;
// A blast's sound begins within so many ticks of it, no further away than this.
constexpr std::int64_t kBlastTicks = 6;
constexpr float kBlastSpread = 4.0f;
// How near an ordinary blast stuns, and for how long after it. START VALUES.
constexpr float kStunReach = 10.0f;
constexpr float kStunSeconds = 1.2f;

// Returns the length of `way`.
float length(const renderer::Vec3& way) {
    return std::sqrt(renderer::dot(way, way));
}

// Returns whether what is at `a` may be the blast at `b`.
bool near(const renderer::Vec3& a, const renderer::Vec3& b) {
    return length({a[0] - b[0], a[1] - b[1], a[2] - b[2]}) < kBlastSpread;
}

}  // namespace

void HeardWorld::begin(
    std::span<const std::uint8_t> ram,
    const SoundWorldPlaces& places,
    std::span<const renderer::Vec3> ears,
    float seconds
) {
    ++m_tick;
    m_lines = kLines;
    m_ears.assign(ears.begin(), ears.end());
    m_walls = LevelWalls(ram, places.walls);
    m_grid = LevelGrid(ram, places.grid);
    m_up = places.up;
    m_world.underwater = under_water(ram, places);
    m_world.stun = std::max(m_world.stun - seconds / kStunSeconds, 0.0f);
    std::erase_if(m_blasts, [this](const Blast& blast) {
        return m_tick - blast.tick > kBlastTicks;
    });
    take_turns();
}

std::optional<float> HeardWorld::wall(const renderer::Vec3& from, const renderer::Vec3& to) const {
    return m_grid.there() ? m_grid.first(from, to) : m_walls.first(from, to);
}

bool HeardWorld::under_water(
    std::span<const std::uint8_t> ram, const SoundWorldPlaces& places
) const {
    // The game knows it by itself.
    if (places.underwater != 0) {
        return read_guest<std::uint32_t>(ram, places.underwater) != 0;
    }

    // Nobody is there.
    if (m_ears.empty()) {
        return false;
    }

    const renderer::Vec3& ear = m_ears.front();
    renderer::Vec3 above = ear;

    above[m_up] += kWaterReach;

    return (places.sea && ear[m_up] < *places.sea) || m_grid.water_first(ear, above);
}

void HeardWorld::blast(const renderer::Vec3& position, float size) {
    // Nobody listens yet, or it is none.
    if (m_ears.empty() || !(size > 0.0f)) {
        return;
    }

    const float distance = length(from_nearest(position));

    const auto same = std::ranges::find_if(m_blasts, [&position](const Blast& blast) {
        return near(blast.position, position);
    });

    // One that spreads is told again and again.
    if (same != m_blasts.end()) {
        same->size = std::max(same->size, size);
        same->tick = m_tick;
    } else {
        m_blasts.push_back({position, size, m_tick});
    }

    m_world.stun = std::clamp(size * (1.0f - distance / (kStunReach * size)), m_world.stun, 1.0f);
}

float HeardWorld::blast_at(const renderer::Vec3& position) const {
    float size = 0.0f;

    for (const Blast& blast : m_blasts) {
        size = near(position, blast.position) ? std::max(size, blast.size) : size;
    }

    return size;
}

void HeardWorld::clear() {
    m_known.clear();
    m_blasts.clear();
    m_distances.fill(-1.0f);
    m_world = {};
}

void HeardWorld::take_turns() {
    std::erase_if(m_known, [this](const auto& known) {
        return m_tick - known.second.asked > kForget;
    });

    std::vector<Known*> waiting;

    for (auto& [key, known] : m_known) {
        known.due = false;

        // One that is over takes no turn.
        if (m_tick - known.asked <= 1) {
            waiting.push_back(&known);
        }
    }

    // Those whose line is the longest ago.
    const std::size_t count =
        std::min(waiting.size(), static_cast<std::size_t>(kLines - kForNew - kForLook));

    std::ranges::partial_sort(
        waiting, waiting.begin() + static_cast<std::ptrdiff_t>(count), {}, &Known::cast
    );

    for (std::size_t n = 0; n < count; ++n) {
        waiting[n]->due = true;
    }
}

renderer::Vec3 HeardWorld::from_nearest(const renderer::Vec3& position) const {
    renderer::Vec3 nearest{};
    bool any = false;

    for (const renderer::Vec3& ear : m_ears) {
        const renderer::Vec3 way{position[0] - ear[0], position[1] - ear[1], position[2] - ear[2]};

        if (!any || renderer::dot(way, way) < renderer::dot(nearest, nearest)) {
            nearest = way;
            any = true;
        }
    }

    return nearest;
}

float HeardWorld::walls(std::uint64_t key, const renderer::Vec3& position) {
    const auto [it, fresh] = m_known.try_emplace(key);
    Known& known = it->second;

    known.asked = m_tick;

    // Not its turn, or no line is left. One that is new is as if nothing were there until it gets one.
    if (!(known.due || fresh) || m_lines == 0) {
        return known.walls;
    }

    const renderer::Vec3 way = from_nearest(position);
    const float distance = length(way);

    known.due = false;
    known.cast = m_tick;
    known.walls = 0.0f;

    // Right here, or so far that it hardly is heard.
    if (!(distance > kShort * 2.0f) || distance > kReach) {
        return known.walls;
    }

    const float part = (distance - kShort) / distance;
    const renderer::Vec3 ear{position[0] - way[0], position[1] - way[1], position[2] - way[2]};
    renderer::Vec3 end{ear[0] + way[0] * part, ear[1] + way[1] * part, ear[2] + way[2] * part};

    end[m_up] += kLift;
    --m_lines;
    known.walls = wall(ear, end) ? 1.0f : 0.0f;

    return known.walls;
}

void HeardWorld::look_around() {
    // Nobody is there, or no line is left.
    if (m_ears.empty() || m_lines == 0) {
        return;
    }

    const bool up = m_direction >= kAround;
    const std::size_t turn = up ? (m_direction - kAround) * 2 + 1 : m_direction;
    const float angle = static_cast<float>(turn) * std::numbers::pi_v<float> * 2.0f / kAround;
    const bool straight = m_direction == kAround + kUp - 1;
    const float level = straight ? 0.0f : up ? std::numbers::sqrt2_v<float> / 2.0f : 1.0f;
    const renderer::Vec3 ear = m_ears.front();
    renderer::Vec3 end = ear;

    end[(m_up + 1) % 3] += std::cos(angle) * level * kAroundReach;
    end[(m_up + 2) % 3] += std::sin(angle) * level * kAroundReach;
    end[m_up] += std::sqrt(1.0f - level * level) * kAroundReach;
    --m_lines;
    m_distances[m_direction] = wall(ear, end).value_or(-1.0f) * kAroundReach;
    m_direction = (m_direction + 1) % m_distances.size();

    // What there is of walls and of a roof, and how far away.
    const std::span<const float> all(m_distances);
    const auto there = [](float distance) {
        return distance >= 0.0f;
    };
    const auto walls = static_cast<float>(std::ranges::count_if(all.first(kAround), there));
    const auto roof = static_cast<float>(std::ranges::count_if(all.subspan(kAround), there));
    float sum = 0.0f;

    for (const float distance : all) {
        sum += std::max(distance, 0.0f);
    }

    // Without a roof it is open land, however high the walls.
    m_world.closed = roof / kUp * (0.5f + 0.5f * walls / kAround);
    m_world.size = walls + roof > 0.0f ? sum / (walls + roof) : 0.0f;
}

}  // namespace openrac::host
