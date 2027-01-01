// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Measures the sky in the depth of small targets on a real device (sky_meter.h): behind a wall,
// beside it, at its edge, with several samples a pixel and in a wide or a split picture. Skips
// without a device.

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "polaris/core/framebuffer.h"
#include "polaris/core/renderer.h"
#include "polaris/features/effects/sky_meter.h"
#include "polaris/features/effects/sky_reads.h"
#include "polaris/gpu/draw.h"
#include "polaris/gpu/program.h"
#include "tests/check.h"
#include "tests/renderer_gl_context.h"

using namespace openrac;
using namespace openrac::renderer;

namespace {

constexpr int kSize = 64;  // Pixels across and down.
// Areas on the wall's side, half on it, and beside it: the wall is the picture's left half.
constexpr SkyArea kBehind{.x = 0.125f, .y = 0.25f, .width = 0.125f, .height = 0.125f};
constexpr SkyArea kEdge{.x = 0.4375f, .y = 0.25f, .width = 0.125f, .height = 0.125f};
constexpr SkyArea kBeside{.x = 0.75f, .y = 0.25f, .width = 0.125f, .height = 0.125f};

constexpr const char* kVertex = R"glsl(#version 410 core
void main() {
    vec2 corner = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));
    gl_Position = vec4(corner * 2.0 - 1.0, 0.0, 1.0);
}
)glsl";

constexpr const char* kFragment = R"glsl(#version 410 core
out vec4 colour;
void main() { colour = vec4(1.0); }
)glsl";

// Draws the wall over the left half of an empty `target`.
void draw_wall(const gpu::Program& wall, const RenderTarget& target) {
    const gpu::Draw draw{
        .program = &wall,
        .depth = gpu::Compare::GreaterEqual,
        .depth_write = true,
        .scissor = gpu::Rect{0, 0, kSize / 2, kSize},
    };

    gpu::clear(target, {0.0f, 0.0f, 0.0f, 1.0f}, 0.0f);
    gpu::draw_pass({.name = "wall", .target = target}, {&draw, 1});
}

// Returns the share of sky `area` has once the counts of `questions` came back.
float share_of(
    SkyMeter& meter,
    SkyArea area,
    SkyQuestions questions,
    const FrameBuffer& picture,
    const RenderTarget& target
) {
    SkyReads reads;

    static_cast<void>(reads.ask(area));

    const std::vector<SkyArea> asked = reads.take_asked();

    questions.areas = asked;
    questions.reads = &reads;
    meter.measure(questions, target);

    // Reading the picture back ends the frame's work; the next calls only collect.
    for (int frame = 0; frame < 4; ++frame) {
        CHECK(!picture.read_rgba().empty());
        questions.areas = {};
        meter.measure(questions, target);
    }

    return reads.ask(area);
}

// Returns whether both shares are the same but for a pixel at the edge.
bool near(float share, float wanted) {
    return std::abs(share - wanted) < 0.05f;
}

// The wall hides, its edge hides a part, and the picture is left as it was.
void test_samples(SkyMeter& meter, const gpu::Program& wall, int samples) {
    FrameBuffer picture;
    std::string error;

    CHECK(picture.create(kSize, kSize, error, samples));

    RenderTarget target{picture.id(), kSize, kSize};

    draw_wall(wall, target);

    const std::vector<std::uint8_t> before = picture.read_rgba();

    CHECK(near(share_of(meter, kBehind, {}, picture, target), 0.0f));
    CHECK(near(share_of(meter, kEdge, {}, picture, target), 0.5f));
    CHECK(near(share_of(meter, kBeside, {}, picture, target), 1.0f));
    CHECK(picture.read_rgba() == before);

    // On a wide target the game's picture is in the middle: its left quarter is by the middle.
    target.picture_scale_x = 0.5f;
    CHECK(near(share_of(meter, kEdge, {}, picture, target), 0.5f));
    CHECK(near(share_of(meter, kBeside, {}, picture, target), 1.0f));
    target.picture_scale_x = 1.0f;

    // The right player's view: the screen's middle is its left side.
    const SkyQuestions right{.view = {.x = 0.5f, .width = 0.5f, .height = 1.0f}};

    SkyArea middle = kBeside;

    middle.x = 0.6875f;
    CHECK(near(share_of(meter, middle, right, picture, target), 0.5f));
    CHECK(near(share_of(meter, kBehind, right, picture, target), 0.0f));
    picture.release();
}

}  // namespace

// Opens a device and measures pictures with one sample a pixel and with several.
int main() {
    test::GlContext context;
    std::string error;

    // No device to draw with: nothing to test here.
    if (!context.open(error)) {
        std::printf("SKIP: no context: %s\n", error.c_str());
        return test::kSkip;
    }

    gpu::Program wall;
    SkyMeter meter;

    CHECK(wall.build({"wall", kVertex, kFragment}, error));
    test_samples(meter, wall, 1);

    // A device without anti-aliasing has no such framebuffer.
    if (FrameBuffer::max_samples() >= 4) {
        test_samples(meter, wall, 4);
    }

    meter.release();
    wall.release();

    return test::result();
}
