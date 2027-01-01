// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The intro's picture and timing (intro.h).

#include "intro.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <utility>

#include "polaris/assets/textures/pack_pictures.h"

namespace openrac::intro {
namespace {

// Bytes a pixel: red, green, blue, alpha.
constexpr std::size_t kChannels = 4;
// Full alpha, and the divisor of an 8-bit blend.
constexpr int kOpaque = 255;
// The logo's side lengths in its SVG's view box (docs/assets/openrac-logo-dark.svg).
constexpr int kLogoViewWidth = 1271;
constexpr int kLogoViewHeight = 354;

// The bar's height, and its distance under the logo, in the picture's pixels.
constexpr int kBarHeight = 8;
constexpr int kBarGap = 56;
// How far the logo goes up for the bar, so that the two are at the centre together: half of what the
// bar adds, with the 6 empty rows over the logo's ears.
constexpr int kRaise = (kBarGap + kBarHeight + 6) / 2;
// The logo's gold, and the grey of the bar's empty part.
constexpr std::array<float, 3> kGold{0xE8, 0xA3, 0x17};
constexpr float kEmpty = 0x26;

// The logo's size in the picture.
constexpr int kLogoWidth = static_cast<int>(static_cast<float>(kWidth) * kLogoShare);
constexpr int kLogoHeight = kLogoWidth * kLogoViewHeight / kLogoViewWidth;

// Returns how much of the pixel at (`x`, `y`) of the bar a bar of `length` with round ends covers.
float bar_covers(int x, int y, float length) {
    constexpr float kRound = kBarHeight / 2.0f;
    const float px = static_cast<float>(x) + 0.5f;
    // The nearest point of the line between the two ends' centres.
    const float near = std::clamp(px, kRound, std::max(kRound, length - kRound));
    const float away = std::hypot(px - near, static_cast<float>(y) + 0.5f - kRound);

    return std::clamp(kRound - away + 0.5f, 0.0f, 1.0f);
}

// A fade's share done at `t` (0 to 1) of its time: slow at both ends (smoothstep).
double ease(double t) {
    return t * t * (3.0 - 2.0 * t);
}

}  // namespace

float black_at(double seconds) {
    // Before the fade in ends: from black to the logo.
    if (seconds < kFadeIn) {
        return static_cast<float>(1.0 - ease(std::max(seconds, 0.0) / kFadeIn));
    }

    const double out_from = kFadeIn + kHold;

    // The hold shows the logo as it is.
    if (seconds < out_from) {
        return 0.0f;
    }

    return static_cast<float>(ease(std::min((seconds - out_from) / kFadeOut, 1.0)));
}

double fade_out_time(float black) {
    const double y = std::clamp(static_cast<double>(black), 0.0, 1.0);

    // The inverse of ease(): 3t^2 - 2t^3 = y.
    return (0.5 - std::sin(std::asin(1.0 - 2.0 * y) / 3.0)) * kFadeOut;
}

std::vector<std::uint8_t> on_black(
    std::span<const std::uint8_t> logo,
    int logo_width,
    int logo_height,
    int width,
    int height,
    int raise
) {
    std::vector<std::uint8_t> picture(
        static_cast<std::size_t>(std::max(width, 0)) * static_cast<std::size_t>(std::max(height, 0))
        * kChannels
    );

    // Black with full alpha everywhere first.
    for (std::size_t i = kChannels - 1; i < picture.size(); i += kChannels) {
        picture[i] = kOpaque;
    }

    // A logo whose bytes do not match its size is not drawn.
    if (logo_width <= 0 || logo_height <= 0
        || logo.size() < static_cast<std::size_t>(logo_width) * logo_height * kChannels) {
        return picture;
    }

    const int left = (width - logo_width) / 2;
    const int top = (height - logo_height) / 2 - raise;

    // Each logo row that falls inside the picture.
    for (int y = std::max(0, -top); y < logo_height && top + y < height; ++y) {
        // Each logo pixel of the row that falls inside the picture.
        for (int x = std::max(0, -left); x < logo_width && left + x < width; ++x) {
            const std::size_t from =
                (static_cast<std::size_t>(y) * logo_width + static_cast<std::size_t>(x))
                * kChannels;
            const std::size_t to =
                (static_cast<std::size_t>(top + y) * width + static_cast<std::size_t>(left + x))
                * kChannels;
            const int alpha = logo[from + 3];

            // Over black, a straight colour keeps its alpha's share: C * A.
            for (std::size_t c = 0; c < 3; ++c) {
                picture[to + c] = static_cast<std::uint8_t>((logo[from + c] * alpha) / kOpaque);
            }
        }
    }

    return picture;
}

std::vector<std::uint8_t> picture(std::string svg, bool with_bar, std::string& why) {
    const std::size_t tag = svg.find("<svg ");

    // The file is the repository's own; a missing tag means it was replaced by something else.
    if (tag == std::string::npos) {
        why = "the logo is not an SVG";
        return {};
    }

    // The SVG's full opacity is 255 here, not a game texture's 128 (pack_pictures.h).
    svg.insert(tag + 5, "data-max-alpha=\"255\" ");
    const auto logo =
        renderer::pack_pictures::rasterize_svg(std::move(svg), kLogoWidth, kLogoHeight, why);

    // A logo that cannot be drawn: `why` says why.
    if (!logo) {
        return {};
    }

    return on_black(
        logo->pixels, logo->width, logo->height, kWidth, kHeight, with_bar ? kRaise : 0
    );
}

void draw_bar(std::span<std::uint8_t> picture, float done) {
    constexpr int kLeft = (kWidth - kLogoWidth) / 2;
    constexpr int kTop = (kHeight + kLogoHeight) / 2 - kRaise + kBarGap;

    // Not picture()'s.
    if (picture.size() != static_cast<std::size_t>(kWidth) * kHeight * kChannels) {
        return;
    }

    const float length = std::clamp(done, 0.0f, 1.0f) * static_cast<float>(kLogoWidth);

    // Each row of the bar.
    for (int y = 0; y < kBarHeight; ++y) {
        // Each pixel of the row.
        for (int x = 0; x < kLogoWidth; ++x) {
            const std::size_t to =
                (static_cast<std::size_t>(kTop + y) * kWidth + static_cast<std::size_t>(kLeft + x))
                * kChannels;
            const float empty = kEmpty * bar_covers(x, y, static_cast<float>(kLogoWidth));
            // A bar shorter than its round ends has none to draw.
            const float full =
                length >= static_cast<float>(kBarHeight) ? bar_covers(x, y, length) : 0.0f;

            // The gold over the grey.
            for (std::size_t c = 0; c < kGold.size(); ++c) {
                picture[to + c] =
                    static_cast<std::uint8_t>(std::lerp(empty, kGold[c], full) + 0.5f);
            }
        }
    }
}

}  // namespace openrac::intro
