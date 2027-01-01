// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Size Matters' batches of particles, split into single ones and given their last places in the
// strips they were joined to (game/rac5-ntsc/host/particle_batches.h, strips.h).

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "game/rac5-ntsc/host/particle_batches.h"
#include "tests/check.h"

// What strips.cpp takes from the game's side and the window. Nothing here draws.
extern "C" {
openrac_material rac5_draw_material(const rac5_draw_state* /*state*/, int, int) {
    return {};
}

int openrac_frame_strip(const openrac_frame_strip_desc* /*strip*/) {
    return 1;
}
}

namespace {

using openrac::game::rac5::ParticleBatches;
using openrac::game::rac5::ParticlePiece;
using openrac::game::rac5::ParticleView;

constexpr std::uint32_t kEffect = 7;
// The vertices of a rectangle in a strip of many.
constexpr std::size_t kJoined = 6;

Vertex vertex(float x, float y) {
    Vertex out;

    out.position = {x, y, 0.0f};
    out.colour = 0x80808080u;

    return out;
}

// Appends a rectangle at `x`, its first and last corner twice.
void join_rectangle(std::vector<Vertex>& batch, float x) {
    const std::array corners{
        vertex(x, 0.0f), vertex(x, 1.0f), vertex(x + 1.0f, 0.0f), vertex(x + 1.0f, 1.0f)
    };

    batch.push_back(corners.front());
    batch.insert(batch.end(), corners.begin(), corners.end());
    batch.push_back(corners.back());
}

// A picture of one batch, which the game draws in pieces of `most` vertices, each piece after the
// first starting with the last two of the one before. Something else is drawn before it.
Strip draw(ParticleBatches& batches, std::span<const Vertex> batch, std::size_t most) {
    std::vector<Strip> strips(1);
    std::size_t first = 0;

    append_strip(strips[0], {vertex(-9.0f, 0.0f), vertex(-9.0f, 1.0f), vertex(-8.0f, 0.0f)});

    while (first + 2 < batch.size()) {
        const auto piece = batch.subspan(first, std::min(most, batch.size() - first));

        append_strip(strips[0], {piece.begin(), piece.end()});
        batches.add(
            {.batch = 1,
             .effect = kEffect,
             .first = first,
             .place = strips[0].colours.size() - piece.size()},
            piece
        );
        first += piece.size() - 2;
    }

    append_strip(strips[0], {vertex(9.0f, 0.0f), vertex(9.0f, 1.0f), vertex(8.0f, 0.0f)});

    const std::array views{ParticleView{&strips, {}, 0.0f}};

    batches.move(views);
    batches.begin_picture();

    return strips[0];
}

// How far vertex `n` of `strip` came across.
float step_of(const Strip& strip, std::size_t n) {
    return strip.positions[n * 3] - strip.previous[n * 3];
}

// Whether every two neighbours at one place come from one place too: a triangle that joins two
// strips has no area on the way either.
bool joins_stay_closed(const Strip& strip) {
    for (std::size_t n = 1; n < strip.colours.size(); ++n) {
        const auto same = [n](const std::vector<float>& places) {
            return std::equal(&places[n * 3], &places[n * 3] + 3, &places[(n - 1) * 3]);
        };

        if (same(strip.positions) && !same(strip.previous)) {
            return false;
        }
    }

    return true;
}

// The rectangles of a joined strip move one by one, whatever pieces the strip is drawn in, and what
// is drawn beside them stays.
void test_joined_rectangles_move_one_by_one() {
    for (const std::size_t most : {std::size_t{40}, std::size_t{10}, std::size_t{7}}) {
        ParticleBatches batches;
        std::vector<Vertex> batch;

        for (const float x : {0.0f, 3.0f, 6.0f}) {
            join_rectangle(batch, x);
        }

        CHECK(!draw(batches, batch, most).moved);
        batch.clear();

        // The second one stands, the last is another one.
        for (const float x : {0.25f, 3.0f, 60.0f}) {
            join_rectangle(batch, x);
        }

        const Strip strip = draw(batches, batch, most);

        CHECK(strip.moved);
        CHECK(joins_stay_closed(strip));

        for (std::size_t n = 0; n < strip.colours.size(); ++n) {
            const float x = strip.positions[n * 3];
            const bool of_first = x == 0.25f || x == 1.25f;

            CHECK(step_of(strip, n) == (of_first ? 0.25f : 0.0f));
        }
    }
}

// A batch that is not whole, as a part of it has no place in the world, stays where it is.
void test_a_batch_with_a_gap_stays() {
    ParticleBatches batches;
    std::vector<Vertex> batch;

    join_rectangle(batch, 0.0f);
    (void)draw(batches, batch, 40);

    std::vector<Strip> strips(1);

    append_strip(strips[0], batch);
    batches.add({.batch = 1, .effect = kEffect, .first = kJoined}, batch);

    const std::array views{ParticleView{&strips, {}, 0.0f}};

    batches.move(views);
    CHECK(!strips[0].moved);
}

// An image that moves over one piece of a strip stays where it is on what comes before and after.
void test_an_image_slides_over_a_piece() {
    Strip strip;
    std::vector<Vertex> piece{vertex(0.0f, 0.0f), vertex(0.0f, 1.0f), vertex(1.0f, 0.0f)};

    for (Vertex& one : piece) {
        one.coordinates = {0.5f, 0.25f};
        one.divisor = 2.0f;
    }

    append_strip(strip, piece);
    append_strip(strip, piece);

    const std::size_t second = strip.colours.size() - piece.size();
    const std::vector<float> before{0.1f, 0.2f, 1.0f, 0.3f, 0.4f, 1.0f, 0.5f, 0.6f, 1.0f};

    CHECK(strip.slid.empty());
    set_slid(strip, second, before);
    append_strip(strip, piece);
    CHECK(strip.slid.size() == strip.colours.size() * 3);
    CHECK(std::equal(before.begin(), before.end(), &strip.slid[second * 3]));

    for (std::size_t n = 0; n < strip.colours.size(); ++n) {
        const bool slides = n >= second && n < second + piece.size();

        CHECK(slides || (strip.slid[n * 3] == 0.5f && strip.slid[n * 3 + 2] == 2.0f));
    }

    clear_strip(strip);
    CHECK(strip.slid.empty());
}

}  // namespace

int main() {
    test_joined_rectangles_move_one_by_one();
    test_a_batch_with_a_gap_stays();
    test_an_image_slides_over_a_piece();

    return openrac::test::result();
}
