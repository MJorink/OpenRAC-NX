// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// How a particle is known again (particle_motion.h). The numbers below were tried on particles
// recorded in three levels: flames, sparks, smoke, shots and the stars of the flights. In play, 78
// to 87 of a hundred are found; the rest are new ones, and some that are missed.

#include "particle_motion.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace openrac::game::rac5 {
namespace {

using Vector3 = std::array<float, 3>;

// How far apart in the lists two drawings of one particle are looked for.
constexpr std::size_t kWindow = 128;
// The same for particles that move as their neighbours do.
constexpr std::ptrdiff_t kFarthestShift = 24;
// How many neighbours must move alike. Of fewer it can be chance.
constexpr std::size_t kLeastRun = 4;
// How many movements an effect must have for the others to be measured by.
constexpr std::size_t kLeastCommon = 3;
// The farthest that a particle moves from one picture to the next, in the game's units. The stars
// that pass between two planets move by about 20.
constexpr float kFarthestStep = 40.0f;
// How much larger or smaller a particle may get in a step, as a natural logarithm.
constexpr float kMostGrowth = 1.0f;
// How many times its blur a particle may be off.
constexpr float kBlurs = 1.5f;
// How much of the cost a growth and another colour make.
constexpr float kGrowthCost = 1.0f;
constexpr float kColourCost = 1.0f / 1000.0f;
// How far apart the colours of a neighbour may be, all three together and squared.
constexpr float kOtherColour = 1700.0f;

Vector3 difference(const Vector3& a, const Vector3& b) {
    return {a[0] - b[0], a[1] - b[1], a[2] - b[2]};
}

Vector3 sum(const Vector3& a, const Vector3& b) {
    return {a[0] + b[0], a[1] + b[1], a[2] + b[2]};
}

float length(const Vector3& v) {
    return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
}

// Returns the square of the distance between two colours, without their alpha: most particles fade.
float colour_distance(std::uint32_t a, std::uint32_t b) {
    float sum = 0.0f;

    // Red, green and blue.
    for (unsigned shift = 0; shift < 24; shift += 8) {
        const float step =
            static_cast<float>(a >> shift & 0xFFu) - static_cast<float>(b >> shift & 0xFFu);

        sum += step * step;
    }

    return sum;
}

// Returns how much a particle of size `before` has grown when it is `now`, as a logarithm without
// its sign. What the game loses by counting in pixels, `blur`, does not count.
float growth(float now, float before, float blur) {
    constexpr float kLeast = 1.0e-4f;

    return std::abs(std::log((now + blur + kLeast) / (before + blur + kLeast)));
}

}  // namespace

void ParticleMotion::Picture::clear() {
    corners.clear();
    particles.clear();

    // An effect that is over leaves its empty list; a level has a few dozen of them.
    for (auto& [effect, members] : effects) {
        members.clear();
    }
}

void ParticleMotion::add(
    std::uint64_t effect, std::span<const float> corners, std::uint32_t colour, float blur
) {
    const std::size_t count = corners.size() / 3;
    Particle particle;

    // The caller counts particles as they are added, so that one without corners has its number too.
    if (count != 0) {
        for (std::size_t n = 0; n < count * 3; ++n) {
            particle.centre[n % 3] += corners[n] / static_cast<float>(count);
        }

        for (std::size_t n = 0; n < count; ++n) {
            const Vector3 corner{corners[n * 3], corners[n * 3 + 1], corners[n * 3 + 2]};

            particle.size = std::max(particle.size, length(difference(corner, particle.centre)));
        }
    }

    particle.blur = blur;
    particle.colour = colour;
    particle.first = static_cast<std::uint32_t>(m_now.corners.size());
    particle.count = static_cast<std::uint32_t>(count * 3);
    m_now.corners.insert(m_now.corners.end(), corners.begin(), corners.begin() + particle.count);
    m_now.effects[effect].push_back(m_now.particles.size());
    m_now.particles.push_back(particle);
}

void ParticleMotion::pair_up(const Effect& effect) {
    auto first = m_aims.begin();

    for (std::size_t n = 0; n < effect.now.size(); ++n) {
        const Particle& now = m_now.particles[effect.now[n]];

        if (now.before) {
            continue;
        }

        // The aims are in the order of the list.
        while (first != m_aims.end() && first->before + kWindow < n) {
            ++first;
        }

        for (auto aim = first; aim != m_aims.end() && aim->before <= n + kWindow; ++aim) {
            const Vector3 miss = difference(now.centre, aim->place);
            const float squared = miss[0] * miss[0] + miss[1] * miss[1] + miss[2] * miss[2];
            const float reach = aim->reach + kBlurs * now.blur;

            // Too far, or a number that is none.
            if (!(squared <= reach * reach)) {
                continue;
            }

            const Particle& before = m_before.particles[effect.before[aim->before]];
            const float grown = growth(now.size, before.size, now.blur);

            if (now.count == before.count && grown <= kMostGrowth) {
                m_pairs.push_back(
                    {squared / (reach * reach) + grown * grown * kGrowthCost
                         + colour_distance(now.colour, before.colour) * kColourCost,
                     n,
                     aim->before}
                );
            }
        }
    }

    m_aims.clear();
}

void ParticleMotion::join(Particle& now, std::size_t before) {
    Particle& old = m_before.particles[before];

    now.before = before;
    now.motion = difference(now.centre, old.centre);
    now.moving = true;
    old.taken = true;
}

void ParticleMotion::join_pairs(const Effect& effect) {
    std::ranges::sort(m_pairs, {}, &Pair::cost);

    for (const Pair& pair : m_pairs) {
        Particle& now = m_now.particles[effect.now[pair.now]];
        const std::size_t before = effect.before[pair.before];

        // A better pair can have had either.
        if (!now.before && !m_before.particles[before].taken) {
            join(now, before);
        }
    }

    m_pairs.clear();
}

void ParticleMotion::follow_own_motion(const Effect& effect) {
    for (std::size_t b = 0; b < effect.before.size(); ++b) {
        const Particle& before = m_before.particles[effect.before[b]];

        // It can slow down, fall or turn a little on the way.
        if (before.moving) {
            m_aims.push_back(
                {sum(before.centre, before.motion),
                 0.25f * length(before.motion) + 0.4f * before.size + 0.02f,
                 b}
            );
        }
    }

    pair_up(effect);
    join_pairs(effect);
}

std::optional<ParticleMotion::Vector3> ParticleMotion::common_motion(const Effect& effect) {
    Vector3 common{};

    for (std::size_t axis = 0; axis < common.size(); ++axis) {
        m_steps.clear();

        for (const std::size_t number : effect.now) {
            const Particle& now = m_now.particles[number];

            if (now.before) {
                m_steps.push_back(now.motion[axis]);
            }
        }

        if (m_steps.size() < kLeastCommon) {
            return std::nullopt;
        }

        const auto middle = m_steps.begin() + static_cast<std::ptrdiff_t>(m_steps.size() / 2);

        std::ranges::nth_element(m_steps, middle);
        common[axis] = *middle;
    }

    return common;
}

void ParticleMotion::follow_the_others(const Effect& effect, bool still) {
    const auto common = common_motion(effect);

    if (!common && !still) {
        return;
    }

    const Vector3 motion = common.value_or(Vector3{});
    const float step = 0.35f * length(motion) + 0.03f;

    for (std::size_t b = 0; b < effect.before.size(); ++b) {
        const Particle& before = m_before.particles[effect.before[b]];

        if (!before.taken) {
            m_aims.push_back({sum(before.centre, motion), step + 0.35f * before.size, b});
        }
    }

    pair_up(effect);
    join_pairs(effect);
}

void ParticleMotion::follow_neighbours_at(const Effect& effect, std::ptrdiff_t shift) {
    // Joins the neighbours found so far when they are enough, and starts anew.
    const auto end_run = [&] {
        if (m_run.size() >= kLeastRun) {
            for (const std::size_t n : m_run) {
                Particle& now = m_now.particles[effect.now[n]];

                if (!now.before) {
                    join(now, effect.before[n + static_cast<std::size_t>(shift)]);
                }
            }
        }

        m_run.clear();
    };

    const std::size_t first = shift < 0 ? static_cast<std::size_t>(-shift) : 0;
    Vector3 last{};

    for (std::size_t n = first; n < effect.now.size(); ++n) {
        // A shift to the left is added as a large number that comes round.
        const std::size_t b = n + static_cast<std::size_t>(shift);

        if (b >= effect.before.size()) {
            break;
        }

        const Particle& now = m_now.particles[effect.now[n]];
        const Particle& before = m_before.particles[effect.before[b]];
        const bool is_free = !now.before && !before.taken;
        const Vector3 motion = difference(now.centre, before.centre);
        const float step = length(motion);

        // One that was found at this very place shows the way as well.
        if (!(is_free || now.before == effect.before[b]) || now.count != before.count
            || !(step <= kFarthestStep) || growth(now.size, before.size, now.blur) > kMostGrowth
            || colour_distance(now.colour, before.colour) > kOtherColour) {
            end_run();
            continue;
        }

        const float reach = 0.1f * step + 0.1f * now.size + 2.0f * now.blur;

        if (!m_run.empty() && length(difference(motion, last)) > reach) {
            end_run();
        }

        m_run.push_back(n);
        last = motion;
    }

    end_run();
}

void ParticleMotion::follow_neighbours(const Effect& effect) {
    // Most keep their place in the list; the others are a few further on.
    follow_neighbours_at(effect, 0);

    for (std::ptrdiff_t shift = 1; shift <= kFarthestShift; ++shift) {
        follow_neighbours_at(effect, -shift);
        follow_neighbours_at(effect, shift);
    }
}

void ParticleMotion::follow() {
    for (const auto& [number, members] : m_now.effects) {
        const auto found = m_before.effects.find(number);

        // Nothing of it is in both pictures.
        if (members.empty() || found == m_before.effects.end() || found->second.empty()) {
            continue;
        }

        const Effect effect{members, found->second};

        follow_own_motion(effect);
        follow_the_others(effect, false);
        follow_neighbours(effect);
        follow_the_others(effect, true);
    }
}

bool ParticleMotion::corners_before(std::size_t number, std::span<float> corners) const {
    const Particle& now = m_now.particles[number];

    if (!now.before) {
        return false;
    }

    const Particle& before = m_before.particles[*now.before];
    const auto to = std::span(m_now.corners).subspan(now.first, now.count);
    const auto from = std::span(m_before.corners).subspan(before.first, before.count);
    float turned = 0.0f;
    float whole = 0.0f;

    for (std::size_t n = 0; n < to.size(); ++n) {
        const float now_out = to[n] - now.centre[n % 3];
        const float before_out = from[n] - before.centre[n % 3];

        turned += (now_out - before_out) * (now_out - before_out);
        whole += std::max(now_out * now_out, before_out * before_out);
    }

    // A flame gets a new angle in every picture. On the way from one to the other it would shrink
    // to nothing, so that it moves with the shape it has now.
    const bool keeps_shape = turned > 0.5f * whole;

    for (std::size_t n = 0; n < to.size() && n < corners.size(); ++n) {
        corners[n] = keeps_shape ? to[n] - now.motion[n % 3] : from[n];
    }

    return true;
}

void ParticleMotion::begin_picture() {
    std::swap(m_now, m_before);
    begin_again();
}

void ParticleMotion::begin_again() {
    m_now.clear();

    // What was found in the last picture is looked for anew.
    for (Particle& particle : m_before.particles) {
        particle.taken = false;
    }
}

void ParticleMotion::forget() {
    m_now = {};
    m_before = {};
}

}  // namespace openrac::game::rac5
