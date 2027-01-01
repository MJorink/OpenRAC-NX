// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The launcher play's logo intro (game/common/intro.h): its fade over time, the logo over black,
// and the repository's own logo drawn.
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "game/common/intro.h"
#include "tests/check.h"

namespace {

using namespace openrac::intro;

// Checks that the intro starts and ends black and holds the logo between.
void test_fade() {
    CHECK(black_at(-1.0) == 1.0f);
    CHECK(black_at(0.0) == 1.0f);
    CHECK(black_at(kFadeIn / 2) > 0.4f && black_at(kFadeIn / 2) < 0.6f);
    CHECK(black_at(kFadeIn) == 0.0f);
    CHECK(black_at(kFadeIn + kHold / 2) == 0.0f);
    CHECK(black_at(kFadeIn + kHold + kFadeOut / 2) > 0.4f);
    CHECK(black_at(kFadeIn + kHold + kFadeOut) == 1.0f);
    CHECK(black_at(10.0) == 1.0f);
    // Soft ends: a tenth into the fade in, the picture is still nearly black.
    CHECK(black_at(kFadeIn / 10) > 0.95f);
}

// Checks that a press's jump into the fade out lands on the brightness the picture has now.
void test_fade_out_time() {
    const double out_from = kFadeIn + kHold;

    CHECK(fade_out_time(0.0f) < 1e-6);
    CHECK(fade_out_time(1.0f) > kFadeOut - 1e-6);

    // Each brightness, from nearly the logo to nearly black.
    for (float black : {0.1f, 0.25f, 0.5f, 0.8f}) {
        const float there = black_at(out_from + fade_out_time(black));

        CHECK(there > black - 1e-4f && there < black + 1e-4f);
    }
}

// Checks a 2x1 logo, one white opaque pixel and one half-covered red one, at the centre of 4x3.
void test_on_black() {
    const std::vector<std::uint8_t> logo = {255, 255, 255, 255, 255, 0, 0, 128};
    const std::vector<std::uint8_t> picture = on_black(logo, 2, 1, 4, 3);
    // Row 1 (the middle), pixels 1 and 2.
    const std::size_t white = (4 + 1) * 4;
    const std::size_t red = (4 + 2) * 4;

    CHECK(picture.size() == 4u * 3u * 4u);
    CHECK(picture[0] == 0 && picture[3] == 255);
    CHECK(picture[white] == 255 && picture[white + 1] == 255 && picture[white + 3] == 255);
    CHECK(picture[red] == 128 && picture[red + 1] == 0 && picture[red + 3] == 255);
}

// Checks that a logo larger than the picture is cut, and a short buffer draws nothing.
void test_edges() {
    const std::vector<std::uint8_t> big(5 * 5 * 4, 255);
    const std::vector<std::uint8_t> cut = on_black(big, 5, 5, 3, 3);

    CHECK(cut.size() == 3u * 3u * 4u);
    CHECK(cut[0] == 255);

    const std::vector<std::uint8_t> blank = on_black(big, 9, 9, 2, 2);

    CHECK(blank[0] == 0 && blank[3] == 255);
}

// Checks that the bar is under the logo of `drawn`, as wide as it, and gold up to its share.
void test_bar(const std::vector<std::uint8_t>& drawn) {
    std::vector<std::uint8_t> half = drawn;
    std::vector<std::uint8_t> none = drawn;
    const int logo = static_cast<int>(static_cast<float>(kWidth) * kLogoShare);
    int gold = 0;
    int changed = 0;

    draw_bar(half, 0.9f);
    // The later share takes the earlier one's place.
    draw_bar(half, 0.5f);
    draw_bar(none, 0.0f);

    // Each pixel of the lower half of the picture, which has the bar.
    for (std::size_t at = half.size() / 2; at < half.size(); at += 4) {
        // The logo has gold of its own.
        gold += half[at] == 0xE8 && drawn[at] == 0 ? 1 : 0;
        changed += none[at] != drawn[at] ? 1 : 0;
    }

    // Eight rows high, but for the round ends.
    CHECK(gold > logo * 4 - 60 && gold <= logo * 4);
    CHECK(changed > logo * 8 - 60 && changed <= logo * 8);

    int first = kHeight;
    int last = 0;

    // Each row with something on it.
    for (int y = 0; y < kHeight; ++y) {
        const auto row = none.begin() + static_cast<std::ptrdiff_t>(y) * kWidth * 4;

        // The logo's or the bar's.
        if (std::any_of(row, row + kWidth * 4, [](int c) { return c > 24 && c < 255; })) {
            first = std::min(first, y);
            last = y;
        }
    }

    // The logo and the bar are at the centre together.
    CHECK(std::abs((first + last + 1) - kHeight) <= 2);

    std::vector<std::uint8_t> small(16);

    draw_bar(small, 1.0f);
    CHECK(small == std::vector<std::uint8_t>(16));
}

// Checks that the repository's logo draws: black corners, and the logo's light at the centre row.
void test_logo() {
    std::ifstream file(INTRO_LOGO, std::ios::binary);
    std::string svg((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    std::string why;
    const std::vector<std::uint8_t> drawn = picture(svg, false, why);

    CHECK(why.empty());
    CHECK(drawn.size() == static_cast<std::size_t>(kWidth) * kHeight * 4);

    // Nothing can be checked in an empty picture.
    if (drawn.empty()) {
        return;
    }

    CHECK(drawn[0] == 0 && drawn[1] == 0 && drawn[2] == 0 && drawn[3] == 255);
    int lit = 0;
    const std::size_t row = static_cast<std::size_t>(kHeight / 2) * kWidth * 4;

    // The middle row's light pixels: the logo's letters cross it.
    for (std::size_t x = 0; x < static_cast<std::size_t>(kWidth); ++x) {
        lit += drawn[row + x * 4] > 128 ? 1 : 0;
    }

    CHECK(lit > kWidth / 20);
    test_bar(picture(svg, true, why));
    CHECK(picture("not a picture", false, why).empty());
    CHECK(!why.empty());
}

}  // namespace

int main() {
    test_fade();
    test_fade_out_time();
    test_on_black();
    test_edges();
    test_logo();

    return openrac::test::result();
}
