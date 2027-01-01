// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Which particle of Size Matters' last picture each particle of the new one is, so that the window
// can draw the frames between the two. The host C sees corners without a name or a number: the game
// packs its particles after every step, so that the order they are drawn in changes too.
//
// Particles of one effect are drawn with the same state. Among them one is known again by where its
// last movement takes it, by how the others move, and by its size and colour. One that nothing fits
// stays where it is until the next picture, as all of them did on the console.

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <unordered_map>
#include <vector>

namespace openrac::game::rac5 {

// The particles of a picture, and of the picture before it. Not copied; the game draws from one
// thread, which alone uses it.
class ParticleMotion {
public:
    // Adds a particle of `effect`, drawn after those added before it. `corners` has three numbers
    // for each corner, `colour` a byte for red, green, blue and alpha, the lowest first. `blur` is
    // how far the game may have moved a corner by counting in whole pixels, in its units.
    void add(
        std::uint64_t effect, std::span<const float> corners, std::uint32_t colour, float blur
    );

    // Finds each particle that was added among those of the last picture. Once a picture.
    void follow();

    // Writes to `corners` where the corners of particle `number`, counted as they were added, were
    // in the last picture. False when it is new: nothing is written.
    bool corners_before(std::size_t number, std::span<float> corners) const;

    // Starts the next picture: what was added is the last one's from here on.
    void begin_picture();

    // Starts the picture again: the game left it unfinished.
    void begin_again();

    // Forgets both pictures: what comes next has nothing to move from.
    void forget();

private:
    using Vector3 = std::array<float, 3>;

    // A particle as it was drawn.
    struct Particle {
        Vector3 centre{};
        Vector3 motion{};          // How it came there from the picture before.
        bool moving = false;       // `motion` is known.
        bool taken = false;        // A particle of the new picture was found to be this one.
        float size = 0.0f;         // From the centre to the farthest corner.
        float blur = 0.0f;         // As add was given it.
        std::uint32_t colour = 0;  // As add was given it.
        std::uint32_t first = 0;   // Its first number in Picture::corners.
        std::uint32_t count = 0;   // How many numbers it has there.
        std::optional<std::size_t> before;  // Which one of the last picture it is.
    };

    // One picture's particles.
    struct Picture {
        std::vector<float> corners;       // Every particle's, one after the other.
        std::vector<Particle> particles;  // In the order they were drawn.
        // By effect: the numbers of its particles, in the order they were drawn.
        std::unordered_map<std::uint64_t, std::vector<std::size_t>> effects;

        // Takes everything out and keeps the memory.
        void clear();
    };

    // Two particles that may be the same one, by their places in the effect's lists.
    struct Pair {
        float cost = 0.0f;  // The less, the better they fit.
        std::size_t now = 0;
        std::size_t before = 0;
    };

    // Where a particle of the last picture should be now.
    struct Aim {
        Vector3 place{};
        float reach = 0.0f;      // How far from there it may be, besides what the pixels make.
        std::size_t before = 0;  // Its place in the effect's list.
    };

    // One effect's particles in the two pictures.
    struct Effect {
        std::span<const std::size_t> now;
        std::span<const std::size_t> before;
    };

    // Puts every pair of a particle that was not found yet and one of m_aims that is near enough to
    // m_pairs.
    void pair_up(const Effect& effect);

    // Says that `now` is `before`.
    void join(Particle& now, std::size_t before);

    // Joins the pairs of m_pairs, the best first; each particle is of one pair at most.
    void join_pairs(const Effect& effect);

    // Joins the particles that go on as they moved before.
    void follow_own_motion(const Effect& effect);

    // Joins those that move as most of the effect does; `still`: that stay about where they are,
    // when there is no such movement yet.
    void follow_the_others(const Effect& effect, bool still);

    // Joins those that move as the ones drawn beside them do.
    void follow_neighbours(const Effect& effect);

    // The same, for each particle and the one `shift` places after it in the last picture.
    void follow_neighbours_at(const Effect& effect, std::ptrdiff_t shift);

    // Returns the middle one of the movements of the particles that were found, in each direction;
    // nothing for less than three.
    std::optional<Vector3> common_motion(const Effect& effect);

    Picture m_now;            // The picture being drawn.
    Picture m_before;         // The last one.
    std::vector<Aim> m_aims;  // Kept for its memory, as those below.
    std::vector<Pair> m_pairs;
    std::vector<float> m_steps;      // The movements in one direction.
    std::vector<std::size_t> m_run;  // Neighbours that move together, by their place in the list.
};

}  // namespace openrac::game::rac5
