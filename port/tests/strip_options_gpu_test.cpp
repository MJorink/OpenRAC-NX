// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// What a game that hands its world over in strips asks of them (openrac/frame.h), drawn by
// EffectRenderer on a real GPU: fog over the inverse of the depth (OPENRAC_STRIP_FOG_INVERSE), a
// line on the screen, a textured strip's alpha test (OPENRAC_STRIP_ALPHA_TEST), and an image
// projected on the strip (OPENRAC_STRIP_PROJECTED). And the colours of a strip that passes the
// camera, as water under a free camera does. Repeated liquid draws and adjacent glow marks are
// compared with the same triangles drawn separately. Weather is compared to the same individual
// quads drawn between two other effects, for colour and glow.
// OPENRAC_GL_API picks Vulkan or OpenGL. Skipped (exit 77) where it cannot start.

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "check.h"
#include "polaris/assets/textures/texture.h"
#include "polaris/assets/textures/texture_pool.h"
#include "polaris/core/frame/raster_pass.h"
#include "polaris/core/framebuffer.h"
#include "polaris/core/renderer.h"
#include "polaris/features/effects/effects.h"
#include "polaris/gpu/buffer.h"
#include "polaris/gpu/target.h"
#include "renderer_gl_context.h"

namespace {

using namespace openrac::renderer;

// The target's side, in pixels.
constexpr int kSide = 16;
// The grey the target is cleared to, and the image's.
constexpr int kBehind = 50;
constexpr int kImage = 200;
// The strip's depth at the left and at the right of the picture.
constexpr float kNearSide = 1.0f;
constexpr float kFarSide = 4.0f;

// Looks down -z with the depth as w, as the window's camera does.
Camera camera() {
    Camera c;

    c.projection = {};
    c.projection[0] = c.projection[5] = 1.0f;
    c.projection[11] = -1.0f;
    c.projection[14] = 0.1f;

    return c;
}

// A strip over the whole target, nearer at the left than at the right, and its four vertices added
// to `vertices`.
EffectStrip slanted_strip(std::vector<EffectVertex>& vertices) {
    EffectStrip strip;

    strip.count = 4;
    strip.image = 1;

    // Corner k is at the right with bit 0 and at the top with bit 1.
    for (int k = 0; k < 4; ++k) {
        const float depth = (k & 1) != 0 ? kFarSide : kNearSide;
        const float x = (k & 1) != 0 ? 1.0f : -1.0f;
        const float y = (k & 2) != 0 ? 1.0f : -1.0f;

        vertices.push_back(
            {x * depth, y * depth, -depth, (k & 1) != 0 ? 1.0f : 0.0f, 0.5f, 0x80808080u}
        );
    }

    return strip;
}

// An image of `kImage` grey, its left half with the alpha `left` and its right half opaque.
UiImage image(std::uint32_t left) {
    auto texels = std::make_shared<Rgba8Image>(2, 1);

    texels->set_texel(0, 0, left << 24 | kImage * 0x010101u);
    texels->set_texel(1, 0, 0x80u << 24 | kImage * 0x010101u);

    return {0x7374726970ull + left, texels, nullptr};  // any hash names the content once
}

// The red of the pixels of row `y`, the first at the top, after `strip` is drawn with `picture`.
std::array<int, kSide> drawn_row(
    TexturePool& textures,
    const UiImage& picture,
    const EffectStrip& strip,
    const std::vector<EffectVertex>& vertices,
    int y = kSide / 2
) {
    FrameBuffer target;
    std::string error;

    CHECK(target.create(kSide, kSide, error, 1));
    RenderState state{textures, {target.id(), kSide, kSide}, {}};
    EffectRenderer effects("strip options", EffectPart::All);

    CHECK(effects.init(state, error));
    const float grey = static_cast<float>(kBehind) / 255.0f;

    gpu::set_target(target.id(), {0, 0, kSide, kSide});
    gpu::clear({.colour = {{grey, grey, grey, 1.0f}}, .depth = 0.0f});
    FrameInput input;

    input.camera = camera();
    input.strips = {&strip, 1};
    input.strip_vertices = vertices;
    input.effect_images = {&picture, 1};
    effects.render(input, state);
    const std::vector<std::uint8_t> pixels = target.read_rgba();
    std::array<int, kSide> row{};

    // Four bytes a pixel.
    for (std::size_t x = 0; x < row.size(); ++x) {
        row[x] = pixels.at((static_cast<std::size_t>(y * kSide) + x) * 4);
    }

    effects.release();
    target.release();

    return row;
}

// F = offset + slope / depth, worked out at every pixel and cut to 0 to 255, towards black.
void test_fog_over_the_inverse_of_the_depth() {
    TexturePool textures;
    const UiImage picture = image(0x80);

    // Slope and offset: within the bounds, over them at the near side, under them at the far one.
    const std::array<std::array<float, 2>, 3> lines{
        {{200.0f, 20.0f}, {400.0f, 0.0f}, {300.0f, -150.0f}}
    };

    // Each line of fog over the same strip.
    for (const auto& [slope, offset] : lines) {
        std::vector<EffectVertex> vertices;
        EffectStrip strip = slanted_strip(vertices);

        strip.fogged = strip.fog_inverse = true;
        strip.fog = {slope, offset, 0.0f, 255.0f};
        const std::array<int, kSide> row = drawn_row(textures, picture, strip, vertices);
        int worst = 0;

        // One over the depth goes evenly over the screen.
        for (int x = 0; x < kSide; ++x) {
            const float part = (static_cast<float>(x) + 0.5f) / kSide;
            const float over_depth = (1.0f - part) / kNearSide + part / kFarSide;
            const float f = std::clamp(offset + slope * over_depth, 0.0f, 255.0f);
            const int wanted = static_cast<int>(kImage * f / 255.0f);

            worst = std::max(worst, std::abs(row[static_cast<std::size_t>(x)] - wanted));
        }

        std::printf("fog %.0f + %.0f / depth: off by %d\n", offset, slope, worst);
        CHECK(worst <= 2);
    }
}

// The clear half of the image leaves what is behind it with the strip's test on, and is drawn over
// it without.
void test_a_textured_strips_alpha_test() {
    TexturePool textures;
    const UiImage picture = image(0);
    std::vector<EffectVertex> vertices;
    EffectStrip strip = slanted_strip(vertices);

    // The same depth all over: the halves of the image are the halves of the target.
    vertices = {
        {-1.0f, -1.0f, -1.0f, 0.0f, 0.5f, 0x80808080u},
        {1.0f, -1.0f, -1.0f, 1.0f, 0.5f, 0x80808080u},
        {-1.0f, 1.0f, -1.0f, 0.0f, 0.5f, 0x80808080u},
        {1.0f, 1.0f, -1.0f, 1.0f, 0.5f, 0x80808080u},
    };
    // Drawn without a blend, which would leave the clear half out by itself.
    strip.state.blend.enabled = false;
    strip.state.alpha_test = {Compare::Greater, 0, FailWrites::Nothing};
    strip.state.texture_alpha = true;
    strip.tested = true;
    const std::array<int, kSide> tested = drawn_row(textures, picture, strip, vertices);

    CHECK(std::abs(tested.front() - kBehind) <= 1);
    CHECK(std::abs(tested.back() - kImage) <= 1);

    strip.tested = false;
    const std::array<int, kSide> untested = drawn_row(textures, picture, strip, vertices);

    CHECK(std::abs(untested.front() - kImage) <= 1);
    CHECK(std::abs(untested.back() - kImage) <= 1);
}

// How many of the row's pixels show the opaque half of an image whose left half is clear, on a strip
// whose s and q are these at the left and at the right.
std::ptrdiff_t opaque_pixels(
    TexturePool& textures,
    const std::array<float, 2>& s,
    const std::array<float, 2>& q,
    bool projected
) {
    std::vector<EffectVertex> vertices;
    EffectStrip strip;

    strip.count = 4;
    strip.image = 1;
    strip.state.blend.enabled = false;
    strip.state.alpha_test = {Compare::GreaterEqual, 0x40, FailWrites::Nothing};
    strip.state.texture_alpha = true;
    strip.state.repeat_s = strip.state.repeat_t = false;
    strip.tested = true;
    strip.projected = projected;

    // Corner k is at the right with bit 0 and at the top with bit 1, all at the same depth.
    for (std::size_t k = 0; k < 4; ++k) {
        const std::size_t side = k & 1;
        const float x = side != 0 ? 1.0f : -1.0f;
        const float y = (k & 2) != 0 ? 1.0f : -1.0f;

        vertices.push_back({x, y, -1.0f, s[side], 0.5f, 0x80808080u, q[side]});
    }

    const std::array<int, kSide> row = drawn_row(textures, image(0), strip, vertices);

    return std::ranges::count_if(row, [](int red) { return red > (kBehind + kImage) / 2; });
}

// The image's middle is where s is half of q, at every pixel and not only at the corners.
void test_an_image_projected_on_a_strip() {
    TexturePool textures;

    // s = 4 p and q = 1 + 3 p, with p from 0 to 1 across: the middle is at p = 0.2, and at the
    // middle of the strip when each corner is divided by itself.
    CHECK(opaque_pixels(textures, {0.0f, 4.0f}, {1.0f, 4.0f}, true) == 13);
    CHECK(opaque_pixels(textures, {0.0f, 1.0f}, {1.0f, 1.0f}, true) == 8);
    // Without the flag nothing is divided: s passes a half at p = 0.125.
    CHECK(opaque_pixels(textures, {0.0f, 4.0f}, {1.0f, 4.0f}, false) == 14);
    // A corner behind what projects the image has the image's edge: here p = 2 / 3.
    CHECK(opaque_pixels(textures, {-1.0f, 1.0f}, {0.0f, 1.0f}, true) == 5);
}

// A bright strip the game's cut leaves nothing of marks no glow and does not stop the frame; one in
// view does mark it.
void test_a_strip_cut_whole_does_not_glow() {
    TexturePool textures;
    const UiImage picture = image(0x80);
    std::vector<EffectVertex> vertices;
    EffectStrip strip = slanted_strip(vertices);

    strip.untextured = true;
    strip.state.colour_writes = kWriteColour | kWriteAlpha;
    strip.cut = true;
    strip.cut_matrix =
        {1.0f,
         0.0f,
         0.0f,
         0.0f,
         0.0f,
         1.0f,
         0.0f,
         0.0f,
         0.0f,
         0.0f,
         -1.0f,
         -1.0f,
         0.0f,
         0.0f,
         0.0f,
         0.0f};

    // In view, then far off to its right.
    for (const bool outside : {false, true}) {
        std::vector<EffectVertex> placed = vertices;

        // Bright either way.
        for (EffectVertex& v : placed) {
            v.x += outside ? 100.0f : 0.0f;
            v.rgba = 0xFF808080u;
        }

        FrameBuffer target;
        std::string error;

        CHECK(target.create(kSide, kSide, error, 1));
        RenderState state{textures, {target.id(), kSide, kSide}, {}};
        EffectRenderer effects("glow", EffectPart::All);

        CHECK(effects.init(state, error));
        gpu::set_target(target.id(), {0, 0, kSide, kSide});
        gpu::clear({.colour = {{0.0f, 0.0f, 0.0f, 0.0f}}, .depth = 0.0f});
        FrameInput input;

        input.camera = camera();
        input.strips = {&strip, 1};
        input.strip_vertices = placed;
        input.effect_images = {&picture, 1};
        effects.mark_glow(input, state);
        CHECK((state.stats.draw_calls != 0) != outside);
        effects.release();
        target.release();
    }
}

// Appends four overlapping strips to `vertices` and returns their draw order.
std::vector<EffectStrip> glow_strips(std::vector<EffectVertex>& vertices) {
    std::vector<EffectStrip> strips;

    // Two adjacent marks, a dark gap, then a half-strength mark over the whole picture.
    for (const std::uint32_t colour : {0xFF000000u, 0xDF000000u, 0u, 0xBF000000u}) {
        const auto first = static_cast<std::uint32_t>(vertices.size());
        EffectStrip strip = slanted_strip(vertices);

        strip.first = first;
        strip.untextured = true;
        strip.state.colour_writes = kWriteAlpha;

        // A constant alpha makes the last strip's contribution independent of interpolation.
        for (EffectVertex& vertex : std::span(vertices).subspan(first)) {
            vertex.rgba = colour;
        }

        strips.push_back(strip);
    }

    return strips;
}

// Checks that shared strip ranges and a later quad mark the same pixels as standalone glow.
void test_glow_keeps_strip_and_quad_order() {
    TexturePool textures;
    FrameBuffer target;
    std::string error;

    CHECK(target.create(kSide, kSide, error));
    RenderState state{textures, {target.id(), kSide, kSide}, {}};
    EffectRenderer effects;

    CHECK(effects.init(state, error));
    std::vector<EffectVertex> vertices;
    const auto strips = glow_strips(vertices);

    // A full-strength quad covers the left half and must come after the strips.
    constexpr std::uint32_t kFull = 0xFF000000u;

    EffectQuad quad{
        .corner = {{-1, -1, -1}, {0, -1, -1}, {-1, 1, -1}, {0, 1, -1}},
        .rgba = {kFull, kFull, kFull, kFull},
        .st = {},
        .untextured = true
    };
    quad.state.colour_writes = kWriteAlpha;

    FrameInput input;

    input.camera = camera();
    input.world_glow.strength = 1;
    input.strips = strips;
    input.strip_vertices = vertices;
    input.effects = {&quad, 1};

    // The render thread clears colour and depth before each comparison.
    const auto clear = [&target] {
        gpu::set_target(target.id(), {0, 0, kSide, kSide});
        gpu::clear({.colour = {{0, 0, 0, 0}}, .depth = 0.0f});
    };

    clear();
    effects.mark_glow(input, state);
    const auto reference = target.read_rgba();

    // Alpha is the last byte of each pixel. The quad glows more than the last strip.
    constexpr std::size_t kPixel = 4;

    CHECK(reference.at(kPixel - 1) > reference.at(kSide * kPixel - 1));

    effects.render(input, state);
    clear();
    state.glow_marks = true;
    effects.mark_glow(input, state);
    CHECK(target.read_rgba() == reference);
    effects.release();
    target.release();
}

// Checks that the second of two overlapping quad marks writes the same alpha as when drawn alone.
void test_glow_keeps_the_last_quad() {
    TexturePool textures;
    FrameBuffer target;
    std::string error;

    CHECK(target.create(kSide, kSide, error));
    RenderState state{textures, {target.id(), kSide, kSide}, {}};
    EffectRenderer effects;

    CHECK(effects.init(state, error));
    // Two full-screen marks with distinct alpha above the glow threshold.
    constexpr std::uint32_t kFull = 0xFF000000u;
    constexpr std::uint32_t kHalf = 0xBF000000u;

    EffectQuad quad{
        .corner = {{-1, -1, -1}, {1, -1, -1}, {-1, 1, -1}, {1, 1, -1}},
        .rgba = {kFull, kFull, kFull, kFull},
        .st = {},
        .untextured = true
    };
    quad.state.colour_writes = kWriteAlpha;
    std::array marks{quad, quad};

    std::ranges::fill(marks.back().rgba, kHalf);
    FrameInput input;

    input.camera = camera();
    input.effects = std::span(marks).last(1);
    gpu::set_target(target.id(), {0, 0, kSide, kSide});
    gpu::clear({.colour = {{0, 0, 0, 0}}, .depth = 0.0f});
    effects.mark_glow(input, state);
    const auto reference = target.read_rgba();

    input.effects = marks;
    state.stats = {};
    gpu::set_target(target.id(), {0, 0, kSide, kSide});
    gpu::clear({.colour = {{0, 0, 0, 0}}, .depth = 0.0f});
    effects.mark_glow(input, state);
    CHECK(state.stats.draw_calls == 1);
    CHECK(target.read_rgba() == reference);
    effects.release();
    target.release();
}

// Draws one view of the strips on a cleared target and returns all the pixels in order.
std::vector<std::uint8_t> liquid_picture(
    EffectRenderer& effects, RenderState& state, FrameBuffer& target, const FrameInput& input
) {
    gpu::set_target(target.id(), {0, 0, kSide, kSide});
    gpu::clear({.colour = {{0, 0, 0, 0}}, .depth = 0.0f});
    effects.render(input, state);

    return target.read_rgba();
}

// Checks repeated views, a new eye crossing and a changed capture against fresh strip expansion.
void test_liquids_follow_the_eye_and_capture() {
    TexturePool textures;
    FrameBuffer target;
    std::string error;

    CHECK(target.create(kSide, kSide, error));
    RenderState state{textures, {target.id(), kSide, kSide}, {}};
    EffectRenderer reference;
    EffectRenderer liquids("liquids", EffectPart::Liquids);

    CHECK(reference.init(state, error));
    CHECK(liquids.init(state, error));
    std::vector<EffectVertex> vertices;
    EffectStrip strip = slanted_strip(vertices);

    // Two draws in order, the second sampling a picture with transparent pixels.
    strip.before_mobys = true;
    std::array strips{strip, strip};
    constexpr std::uint32_t kSecond = 2;
    constexpr std::uint32_t kOpaque = 0x80;
    const std::array pictures{image(kOpaque), image(0)};

    strips.back().image = kSecond;
    FrameInput input;

    input.camera = camera();
    input.strips = strips;
    input.strip_vertices = vertices;
    input.effect_images = pictures;
    input.captured_strips = true;

    // First use, a repeated view, then a view from between the two ends of the strip.
    for (const float forward : {0.0f, 0.0f, kNearSide + 1.0f, 0.0f}) {
        // The view matrix's translation along z is element 14.
        input.camera.view[14] = forward;
        const auto expected = liquid_picture(reference, state, target, input);

        CHECK(liquid_picture(liquids, state, target, input) == expected);
    }

    // A new capture may use the same storage for geometry outside the picture.
    ++input.frame;

    // Every corner lies beyond the right edge, even at the far end of the strip.
    for (EffectVertex& vertex : vertices) {
        vertex.x = kFarSide + 1.0f;
    }

    const auto expected = liquid_picture(reference, state, target, input);

    CHECK(liquid_picture(liquids, state, target, input) == expected);
    liquids.release();
    reference.release();
    target.release();
}

// Builds an ordinary textured square over half the target, with `x` at its left edge.
EffectQuad weather_square(float x, std::uint32_t colour) {
    EffectQuad quad{
        .corner = {{x, -1, -1, 1}, {x + 1, -1, -1, 1}, {x, 1, -1, 1}, {x + 1, 1, -1, 1}},
        .rgba = {colour, colour, colour, colour},
        .st = {{0, 0}, {1, 0}, {0, 1}, {1, 1}},
        .image = 1
    };

    return quad;
}

// Makes two overlapping flakes moving from left to right, the last too faint to erase glow.
EffectQuad weather_field() {
    auto batch = std::make_shared<WeatherBatch>();
    // A bright alpha and an alpha below the glow threshold, both with the same RGB.
    constexpr std::uint32_t kBright = 0xFF408080u;
    constexpr std::uint32_t kFaint = 0x20408080u;

    batch->max_alpha = kBright >> 24;

    // A faint flake overlaps the bright one and must leave its glow intact.
    for (const auto colour : {kBright, kFaint}) {
        const EffectQuad square = weather_square(0, colour);
        auto& flake = batch->flakes.emplace_back();

        // All four corners move one unit along x.
        for (std::size_t n = 0; n < flake.size(); ++n) {
            const auto& p = square.corner[n];

            flake[n] = {{p[0], p[1], p[2]}, {p[0] - 1, p[1], p[2]}, colour};
        }
    }

    EffectQuad draw = weather_square(0, kBright);

    draw.weather = batch;
    draw.weather_follows = true;

    return draw;
}

// Reads colour and the standalone glow marks for the same ordered list.
auto weather_pixels(
    EffectRenderer& effects, RenderState& state, FrameBuffer& target, const FrameInput& input
) {
    gpu::set_target(target.id(), {0, 0, kSide, kSide});
    gpu::clear({.colour = {{0, 0, 0, 0}}, .depth = 0.0f});
    state.stats = {};
    effects.render(input, state);
    const auto colour = target.read_rgba();

    gpu::clear({.colour = {{0, 0, 0, 0}}, .depth = 0.0f});
    effects.mark_glow(input, state);

    return std::array{colour, target.read_rgba()};
}

// Checks a field with no ordinary stream and the left edge nearer than the camera's near plane.
void check_weather_cut(EffectRenderer& effects, RenderState& state, FrameBuffer& target) {
    // Both texels have the same alpha so only coverage changes at the cut.
    const UiImage picture = image(0x80);
    EffectQuad quad = weather_square(-1, 0xFF808080u);
    auto batch = std::make_shared<WeatherBatch>();
    auto& flake = batch->flakes.emplace_back();

    // Project the edges to opposite sides of the screen at half and twice the near distance.
    for (std::size_t n = 0; n < flake.size(); ++n) {
        // The low bit is the column. The camera uses a near distance of one tenth.
        const bool right = (n & 1u) != 0;
        const float depth = right ? 0.2f : 0.05f;
        auto& corner = quad.corner[n];

        // The horizontal coordinates divide by depth at projection.
        corner[0] = right ? depth : -depth;
        corner[2] = -depth;
        const Vec3 position{corner[0], corner[1], corner[2]};

        flake[n] = {position, position, quad.rgba[n]};
    }

    FrameInput input;

    input.camera = camera();
    input.effect_images = {&picture, 1};
    input.effects = {&quad, 1};
    const auto separate = weather_pixels(effects, state, target, input);

    // The near plane removes the first pixel and leaves the rightmost one.
    constexpr std::size_t kChannels = 4;

    CHECK(separate.front().front() == 0);
    CHECK(separate.front().at((kSide - 1) * kChannels) != 0);

    // The high byte sets the maximum for the glow pass.
    batch->max_alpha = quad.rgba[0] >> 24;
    quad.weather = batch;
    CHECK(weather_pixels(effects, state, target, input) == separate);
}

// Compares a batch between two ordinary draws to the same overlapping quads drawn individually.
void test_weather_keeps_colour_and_glow_order() {
    TexturePool textures;
    FrameBuffer target;
    std::string error;

    CHECK(target.create(kSide, kSide, error));
    RenderState state{textures, {target.id(), kSide, kSide}, {}};
    EffectRenderer effects;

    CHECK(effects.init(state, error));

    // Different texel alphas expose a wrong crop. Distinct neighbour colours expose reordering.
    const UiImage picture = image(0x40);
    const auto before = weather_square(-1, 0xF0804040u);
    const auto after = weather_square(0, 0x80408040u);
    const auto field = weather_field();
    const std::array batch{before, field, after};
    FrameInput input;

    input.camera = camera();
    input.effect_images = {&picture, 1};

    // The middle frame moves each flake half the width of one square.
    for (const float alpha : {0.0f, 0.5f, 1.0f}) {
        const auto& flakes = field.weather->flakes;

        const std::array separate{
            before,
            weather_square(alpha - 1, flakes.front().front().rgba),
            weather_square(alpha - 1, flakes.back().front().rgba),
            after
        };
        input.weather_alpha = alpha;
        input.effects = separate;
        const auto expected = weather_pixels(effects, state, target, input);

        input.effects = batch;
        CHECK(weather_pixels(effects, state, target, input) == expected);
        // Each of the three draws writes colour once and marks glow once.
        CHECK(state.stats.draw_calls == static_cast<int>(batch.size()) * 2);
    }

    check_weather_cut(effects, state, target);
    effects.release();
    target.release();
}

// A pass whose vertex buffer is empty is left out, not an error that ends the game.
void test_a_pass_without_vertices_is_left_out() {
    FrameBuffer target;
    std::string error;
    gpu::Buffer empty, filled;
    int drawn = 0;

    CHECK(target.create(kSide, kSide, error, 1));
    gpu::set_target(target.id(), {0, 0, kSide, kSide});
    gpu::clear({.colour = {{0.0f, 0.0f, 0.0f, 0.0f}}, .depth = 0.0f});
    empty.write({}, gpu::Usage::Stream);
    filled.write(gpu::bytes_of(std::array<float, 3>{}), gpu::Usage::Stream);

    // The empty one, one that is not there, and a filled one.
    for (const unsigned name : {empty.id(), 0u, filled.id()}) {
        const RasterBuffer geometry{name, 12};

        raster_pass(
            "test pass",
            {target.id(), kSide, kSide},
            {{&geometry, 1}, {}, ColourAttachments::ColourDepth},
            [&] { ++drawn; }
        );
        CHECK(drawn == (name == filled.id() ? 1 : 0));
    }

    empty.release();
    filled.release();
    target.release();
}

// A floor that goes on behind the camera, its colour not the same there: no pixel's colour lies
// outside its corners'.
void test_a_strip_past_the_camera_keeps_its_colours() {
    TexturePool textures;
    const UiImage picture = image(0x80);
    // The greys of the corners behind the camera and in front of it (0x80 is 1.0).
    constexpr int kBack = 0x70;
    constexpr int kFront = 0x78;

    // The darker end behind the camera, then in front of it.
    for (const auto& [back, front] : {std::array{kBack, kFront}, std::array{kFront, kBack}}) {
        std::vector<EffectVertex> vertices;
        EffectStrip strip = slanted_strip(vertices);

        // Corner k is at the right with bit 0 and in front with bit 1, as far as the other is
        // behind; the floor half a unit under the eye fills the lower half of the picture.
        for (std::size_t k = 0; k < vertices.size(); ++k) {
            const float x = (k & 1) != 0 ? 100.0f : -100.0f;
            const bool ahead = (k & 2) != 0;
            const auto grey = static_cast<std::uint32_t>(ahead ? front : back);

            vertices[k] =
                {x, -0.5f, ahead ? -100.0f : 100.0f, 0.5f, 0.5f, 0x80u << 24 | grey * 0x010101u};
        }

        // Drawn as it is, without a blend.
        strip.state.blend.enabled = false;
        const std::array<int, kSide> row = drawn_row(textures, picture, strip, vertices, kSide - 1);

        const auto [darkest, brightest] = std::ranges::minmax(row);

        std::printf("a strip past the camera: %d to %d\n", darkest, brightest);
        // The image's grey times a corner's, a step for the rounding.
        CHECK(darkest >= kImage * kBack / 0x80 - 1);
        CHECK(brightest <= kImage * kFront / 0x80 + 1);
    }
}

}  // namespace

// Runs the tests on the graphics API asked for; skips without it.
int main() {
    openrac::test::GlContext context;
    std::string why;

    // A machine without that API skips the test, as CTest is told.
    if (!context.open(why)) {
        std::printf("SKIP: %s\n", why.c_str());
        return openrac::test::kSkip;
    }

    test_fog_over_the_inverse_of_the_depth();
    test_a_textured_strips_alpha_test();
    test_an_image_projected_on_a_strip();
    test_a_strip_cut_whole_does_not_glow();
    test_glow_keeps_strip_and_quad_order();
    test_glow_keeps_the_last_quad();
    test_liquids_follow_the_eye_and_capture();
    test_weather_keeps_colour_and_glow_order();
    test_a_pass_without_vertices_is_left_out();
    test_a_strip_past_the_camera_keeps_its_colours();

    return openrac::test::result();
}
