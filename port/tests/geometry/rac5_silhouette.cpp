// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Size Matters' shadow pictures on synthetic triangles: which pixels a triangle covers, the soft and
// the clear edges, and the brighter shade of the game's four copies, worked out by hand.

#include "assets/geometry/rac5_silhouette.h"

#include <cstdlib>
#include <limits>
#include <vector>

#include "tests/check.h"

using namespace openrac::assets;
using namespace openrac::assets::rac5;

namespace {

// The bytes of the pixel at the game's pixel (`x`, `y`): its shade and its alpha.
std::array<int, 2> pixel(const std::vector<u8>& rgba, int x, int y) {
    constexpr int kScale = Silhouette::kSide / Silhouette::kGameSide;
    const auto at = static_cast<std::size_t>((y * Silhouette::kSide + x) * kScale) * 4;

    CHECK(rgba.at(at) == rgba.at(at + 1) && rgba.at(at) == rgba.at(at + 2));

    return {rgba.at(at), rgba.at(at + 3)};
}

// Fills the rectangle between two corners, its halves turned opposite ways.
void fill_rectangle(Silhouette& picture, f32 x0, f32 y0, f32 x1, f32 y1, u8 shade) {
    picture.fill({{{x0, y0}, {x1, y0}, {x0, y1}}}, {shade, shade, shade});
    picture.fill({{{x1, y0}, {x0, y1}, {x1, y1}}}, {shade, shade, shade});
}

// A rectangle covers what is inside it, softly at its edge, and nothing else.
void test_a_rectangle() {
    Silhouette picture;

    CHECK(picture.empty());
    fill_rectangle(picture, 32.0f, 16.0f, 96.0f, 48.0f, 60);
    CHECK(!picture.empty());
    const std::vector<u8> rgba = picture.rgba();

    CHECK(rgba.size() == std::size_t{4} * Silhouette::kSide * Silhouette::kSide);
    CHECK((pixel(rgba, 64, 32) == std::array{60, 0x80}));
    CHECK((pixel(rgba, 64, 60) == std::array{0, 0}));
    CHECK((pixel(rgba, 20, 32) == std::array{0, 0}));
    // The first column inside has two thirds of its neighbours inside.
    CHECK((pixel(rgba, 32, 32) == std::array{40, 0x80 * 6 / 9}));

    picture.clear();
    CHECK(picture.empty());
    CHECK((pixel(picture.rgba(), 64, 32) == std::array{0, 0}));
}

// What reaches past the picture is cut, and the outermost pixels stay clear.
void test_the_edges() {
    Silhouette picture;

    fill_rectangle(picture, -500.0f, -500.0f, 500.0f, 500.0f, 0);
    const std::vector<u8> rgba = picture.rgba();

    CHECK((pixel(rgba, 0, 64) == std::array{0, 0}));
    CHECK((pixel(rgba, 1, 64) == std::array{0, 0x80}));
    // The last pixel of the picture.
    CHECK(rgba.back() == 0);
}

// A corner that is no number leaves its triangle out.
void test_a_corner_that_is_no_place() {
    Silhouette picture;

    picture.fill(
        {{{std::numeric_limits<f32>::quiet_NaN(), 0.0f}, {64.0f, 0.0f}, {0.0f, 64.0f}}}, {9, 9, 9}
    );
    CHECK(picture.empty());
}

// Each of the four copies adds 55 / 128 of what is there: 20 becomes 28, 40, 57 and 81.
void test_the_copies() {
    Silhouette picture;

    fill_rectangle(picture, 32.0f, 32.0f, 96.0f, 96.0f, 20);
    picture.spread(2);
    const std::vector<u8> rgba = picture.rgba();

    CHECK((pixel(rgba, 64, 64) == std::array{81, 0x80}));
    // One pixel of the game's outside there is a shade, but no body.
    CHECK(pixel(rgba, 31, 64)[0] > 0);
    CHECK((pixel(rgba, 28, 64) == std::array{0, 0}));

    // Black stays black, and a bright shade stops at the brightest.
    picture.clear();
    fill_rectangle(picture, 32.0f, 32.0f, 96.0f, 96.0f, 0);
    picture.spread(1);
    CHECK((pixel(picture.rgba(), 64, 64) == std::array{0, 0x80}));
    fill_rectangle(picture, 32.0f, 32.0f, 96.0f, 96.0f, 200);
    picture.spread(1);
    CHECK((pixel(picture.rgba(), 64, 64) == std::array{0xFF, 0x80}));
}

// A square of 16 bits a pixel keeps five bits of each part at every step: 31 is kept as 24 and
// becomes 32, 40, 56 and 80, where 32 becomes 40, 56, 80 and 112.
void test_five_bits() {
    Silhouette picture(5);

    picture.fill({{{0.0f, 0.0f}, {256.0f, 0.0f}, {0.0f, 256.0f}}}, {31, 32, 7});
    picture.spread(2);
    const std::vector<u8> rgba = picture.rgba();
    const std::size_t middle = (std::size_t{Silhouette::kSide} * 100 + 100) * 4;

    CHECK(rgba.at(middle) == 80);
    CHECK(rgba.at(middle + 1) == 112);
    CHECK(rgba.at(middle + 2) == 0);
    CHECK(rgba.at(middle + 3) == 0x80);
}

}  // namespace

int main() {
    test_a_rectangle();
    test_the_edges();
    test_a_corner_that_is_no_place();
    test_the_copies();
    test_five_bits();

    return openrac::test::result();
}
