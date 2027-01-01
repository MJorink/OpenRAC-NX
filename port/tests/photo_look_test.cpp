// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Photo mode's look (polaris/features/ui/photo_look.h) on a real device: an HDR frame's light above
// white goes through it, and an 8-bit picture stops at white. Skips without a context.

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <span>
#include <string>

#include "polaris/core/framebuffer.h"
#include "polaris/features/ui/photo_look.h"
#include "polaris/gpu/framebuffer.h"
#include "tests/check.h"
#include "tests/renderer_gl_context.h"

using namespace openrac;
using namespace openrac::gl;
namespace photo_look = openrac::renderer::ui::photo_look;

namespace {

constexpr int kSize = 16;  // pixels across and down: small, any size works

using Pixel = std::array<float, 4>;

// Snow lit past white, a little blue.
constexpr Pixel kSnow{1.4f, 1.5f, 1.75f, 1.0f};

// The middle pixel of a `float_colour` or 8-bit picture of `colour` drawn through `look`.
Pixel drawn(const photo_look::Look& look, const Pixel& colour, bool float_colour) {
    renderer::FrameBuffer frame;
    std::string error;

    CHECK(frame.create(kSize, kSize, error, 1, false, float_colour));
    glBindFramebuffer(GL_FRAMEBUFFER, frame.id());
    glViewport(0, 0, kSize, kSize);
    glClearColor(colour[0], colour[1], colour[2], colour[3]);
    glClear(GL_COLOR_BUFFER_BIT);
    photo_look::apply_to(frame.id(), kSize, kSize, 0, 0, kSize, kSize, look, float_colour);

    const renderer::gpu::Rect middle{kSize / 2, kSize / 2, 1, 1};
    Pixel out{};

    // Each kind of picture is read in its own format.
    if (float_colour) {
        renderer::gpu::read(frame.id(), middle, std::span<float>(out));
    } else {
        std::array<std::byte, 4> bytes{};

        renderer::gpu::read(frame.id(), middle, std::span(bytes));

        // The four channels, as 0 to 1.
        for (std::size_t c = 0; c < out.size(); ++c) {
            out[c] = static_cast<float>(std::to_integer<int>(bytes[c])) / 255.0f;
        }
    }

    frame.release();

    return out;
}

// Whether two pixels are the same to an 8-bit step, printing both when not.
bool same(const Pixel& got, const Pixel& want) {
    // Red, green, blue and alpha.
    for (std::size_t c = 0; c < got.size(); ++c) {
        // Print the pair that differs.
        if (std::abs(got[c] - want[c]) > 1.5f / 255.0f) {
            std::printf("channel %zu: got %f, want %f\n", c, got[c], want[c]);
            return false;
        }
    }

    return true;
}

// A panorama changes where things are, not their light: an HDR frame keeps its light above white
// as the flat lens does, and an 8-bit picture stops at white.
void test_panorama_keeps_the_light() {
    photo_look::Look panorama;

    panorama.panorama = 1.0f;
    CHECK(same(drawn({}, kSnow, true), kSnow));
    CHECK(same(drawn(panorama, kSnow, true), kSnow));
    CHECK(same(drawn(panorama, {0.2f, 0.4f, 0.6f, 1.0f}, true), {0.2f, 0.4f, 0.6f, 1.0f}));
    CHECK(same(drawn(panorama, kSnow, false), {1.0f, 1.0f, 1.0f, 1.0f}));
}

// The other settings work in 0..1 and give the light above white back after: black and white snow
// stays brighter than white, and one with no light above white is as in SDR.
void test_filters_keep_the_light() {
    photo_look::Look grey;

    grey.saturation = -1.0f;
    const Pixel snow = drawn(grey, kSnow, true);

    CHECK(snow[0] > 1.3f && std::abs(snow[0] - snow[2]) < 1e-2f);

    const Pixel dim{0.2f, 0.4f, 0.6f, 1.0f};

    CHECK(same(drawn(grey, dim, true), drawn(grey, dim, false)));
}

}  // namespace

// Opens a context and draws the looks on it.
int main() {
    test::GlContext context;
    std::string error;

    // No context to draw with: nothing to test here.
    if (!context.open(error)) {
        std::printf("SKIP: no context: %s\n", error.c_str());
        return test::kSkip;
    }

    test_panorama_keeps_the_light();
    test_filters_keep_the_light();
    photo_look::release();

    return test::result();
}
