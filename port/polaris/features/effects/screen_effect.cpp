// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Implements screen_effect.h's post passes, with separate input and output textures at every size.
#include "polaris/features/effects/screen_effect.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <string>
#include <vector>

#include "common/log.h"
#include "common/stats.h"
#include "polaris/assets/textures/texture.h"
#include "polaris/core/renderer.h"
#include "polaris/gpu/draw.h"
#include "polaris/gpu/target.h"
#include "renderer_shaders.h"

namespace openrac::renderer {
namespace {

// The shader's passes (screen_effect.frag `mode`).
constexpr int kCopy = 0;      // the frame, tinted, its pixels under the threshold left black
constexpr int kBlur = 1;      // a 3 x 3 binomial blur, from four bilinear reads
constexpr int kResample = 2;  // one bilinear read: a size from the next
constexpr int kAdd = 3;       // the frame with the blurred copy added
constexpr int kMix = 4;       // the frame mixed toward the blurred copy
constexpr int kLayer = 5;     // one distance layer of that mix, blended over the target
constexpr int kWeighed = 6;   // the frame, each pixel times its alpha
constexpr int kAddOnly = 7;   // the blurred copy alone, for a blend that adds it
constexpr int kFill = 8;      // the strength in every channel

// A MarkedGlow's copy of a whole 4:3 picture, in pixels each way (Deadlocked's 0x004FA100).
constexpr float kMarkedSize = 256.0f;
constexpr float kPictureAspect = 4.0f / 3.0f;

// The game's units: a colour or alpha of 0x80 is 1.0.
constexpr float kUnit = 128.0f;

// The blur passes at each size, as the game's glow builds them (rac3 0x004DDE98, 0x004DE5B0):
// the largest copy blurred again only when the game asks (`blur`), the quarter once more than
// that, the eighth five times (three blurs and two four-tap passes), and the half once more after
// the copy is made large again.
constexpr int kQuarterBlurs = 1;
constexpr int kEighthBlurs = 5;
constexpr int kHalfBlursAfter = 1;
// The second effect (rac3 0x004DF070): the half-size copy blurred twice.
constexpr int kSoftenBlurs = 2;

// The second effect's weight (rac3 0x004DF1B0): the depth turned over, its bits 8 to 14 the alpha
// (0x80 = 1.0), so 0x7F at the farthest, one less each 256 steps of the chip's depth nearer.
constexpr float kFarthestAlpha = 127.0f;
constexpr float kDepthPerAlpha = 256.0f;
// The chip's depth at the game's far plane, and what the near plane is above it (func_003873C0).
constexpr float kChipFar = 32.0f;
constexpr float kChipRange = 16776160.0f;
// The steps the weight is drawn in: triangles at fixed depths, which the depth test cuts by each
// sample, so the target may be multisampled and its depth need not be a texture.
constexpr int kDistanceLayers = 32;

// The distance, in world units, at which the game's planes give the chip's depth `chip`.
float chip_distance(float chip, const ScreenEffect& effect) {
    const float near_z = effect.near_plane;
    const float far_z = effect.far_plane;
    const float share = std::max(0.0f, chip - kChipFar) / kChipRange;

    return near_z * far_z / (share * (far_z - near_z) + near_z);
}

// The bytes of a 0xAABBGGRR colour as 0x80 = 1.0.
std::array<float, 4> channels(std::uint32_t rgba) {
    constexpr int kByte = 8;
    constexpr std::uint32_t kMask = 0xFFu;
    std::array<float, 4> out{};

    // One float per byte, red in the lowest byte.
    for (std::size_t i = 0; i < out.size(); ++i) {
        out[i] = static_cast<float>((rgba >> (kByte * i)) & kMask) / kUnit;
    }

    return out;
}

// A pass's constants, by the shader's names.
struct PassConstants {
    std::array<float, 4> tint{};
    std::array<float, 2> texel{};
    float threshold = 0.0f;
    float strength = 0.0f;
    float layer_depth = 0.0f;
    int mode = kCopy;
};

constexpr std::array kPassConstants{
    OPENRAC_GPU_CONSTANT(PassConstants, tint),
    OPENRAC_GPU_CONSTANT(PassConstants, texel),
    OPENRAC_GPU_CONSTANT(PassConstants, threshold),
    OPENRAC_GPU_CONSTANT(PassConstants, strength),
    OPENRAC_GPU_CONSTANT(PassConstants, layer_depth),
    OPENRAC_GPU_CONSTANT(PassConstants, mode),
};

// One pass over a view. Each pair of UV rows holds the four corners of a scrolling layer.
struct AtmosphereConstants {
    float layer_depth = 0.0f;
    std::array<float, 2> depth_map{};
    std::array<float, 4> distance_tint{}, fixed_tint{}, monochrome{}, blend_modes{};
    std::array<float, 4> first_colour{}, second_colour{};
    std::array<float, 4> first_top{}, first_bottom{}, second_top{}, second_bottom{};
    std::array<float, 2> radius{};
    int has_veil = 0;
};

constexpr std::array kAtmosphereConstants{
    OPENRAC_GPU_CONSTANT(AtmosphereConstants, layer_depth),
    OPENRAC_GPU_CONSTANT(AtmosphereConstants, depth_map),
    OPENRAC_GPU_CONSTANT(AtmosphereConstants, distance_tint),
    OPENRAC_GPU_CONSTANT(AtmosphereConstants, fixed_tint),
    OPENRAC_GPU_CONSTANT(AtmosphereConstants, monochrome),
    OPENRAC_GPU_CONSTANT(AtmosphereConstants, blend_modes),
    OPENRAC_GPU_CONSTANT(AtmosphereConstants, first_colour),
    OPENRAC_GPU_CONSTANT(AtmosphereConstants, second_colour),
    OPENRAC_GPU_CONSTANT(AtmosphereConstants, first_top),
    OPENRAC_GPU_CONSTANT(AtmosphereConstants, first_bottom),
    OPENRAC_GPU_CONSTANT(AtmosphereConstants, second_top),
    OPENRAC_GPU_CONSTANT(AtmosphereConstants, second_bottom),
    OPENRAC_GPU_CONSTANT(AtmosphereConstants, radius),
    OPENRAC_GPU_CONSTANT(AtmosphereConstants, has_veil),
};

// Returns what a pass of `mode` reads of `effect`.
PassConstants constants_for(const ScreenEffect& effect, int mode) {
    return {
        .tint = channels(effect.tint),
        .threshold = static_cast<float>(effect.threshold) / kUnit,
        .strength = static_cast<float>(effect.strength) / kUnit,
        .mode = mode,
    };
}

}  // namespace

ScreenEffects::~ScreenEffects() {
    release();
}

void ScreenEffects::release() {
    m_program.release();
    m_atmosphere.release();
    release_pictures();
    m_retry = {};
    m_failed = false;
    m_atmosphere_failed = false;
}

void ScreenEffects::release_pictures() {
    m_frame.release();
    m_world.release();
    m_veil.release();
    m_veil_image.reset();

    // The steps down to a MarkedGlow's first level.
    for (Level& level : m_halves) {
        level.release();
    }

    m_halves.clear();

    // Every size gives back both of its buffers and starts again from the first.
    for (Level& level : m_levels) {
        level.release();
    }
}

void ScreenEffects::Level::release() {
    buffers[0].release();
    buffers[1].release();
    current = 0;
}

bool ScreenEffects::Level::size(int w, int h, std::string& error) {
    // It is made again only when the size changes.
    if (width() == w && height() == h) {
        return true;
    }

    // It has two buffers, so each pass reads one and writes the other.
    for (FrameBuffer& buffer : buffers) {
        // Without every size the blur has no place to go.
        if (!buffer.create_colour(w, h, error)) {
            return false;
        }
    }

    current = 0;

    return true;
}

bool ScreenEffects::size_levels(int width, int height, std::string& error) {
    int w = std::max(1, width);
    int h = std::max(1, height);

    // Each size is half the one before it, down to one pixel.
    for (Level& level : m_levels) {
        // The effect needs all of them.
        if (!level.size(w, h, error)) {
            return false;
        }

        w = std::max(1, w / 2);
        h = std::max(1, h / 2);
    }

    return true;
}

bool ScreenEffects::size_halves(int width, int height, std::string& error) {
    int w = width / 2;
    int h = height / 2;
    std::size_t count = 0;

    // One bilinear read halves a picture without leaving pixels out: a small light must not come
    // and go as it moves over them.
    while (w > m_levels[0].width() && h > m_levels[0].height()) {
        // The first of its place.
        if (count == m_halves.size()) {
            m_halves.emplace_back();
        }

        // The effect needs all of them.
        if (!m_halves[count].size(w, h, error)) {
            return false;
        }

        ++count;
        w /= 2;
        h /= 2;
    }

    // Fewer for a smaller target.
    while (m_halves.size() > count) {
        m_halves.back().release();
        m_halves.pop_back();
    }

    return true;
}

bool ScreenEffects::build(bool atmosphere) {
    std::string error;

    if (atmosphere) {
        if (!m_atmosphere
            && !m_atmosphere.build(
                {"Atmosphere",
                 shaders::screen_effect_vert,
                 shaders::atmosphere_frag,
                 kAtmosphereConstants},
                error
            )) {
            log::error("Atmosphere disabled: {}", error);
            m_atmosphere_failed = true;
            return false;
        }
        return true;
    }

    // The program is built once, at the first effect.
    if (!m_program
        && !m_program.build(
            {"Screen effects",
             shaders::screen_effect_vert,
             shaders::screen_effect_frag,
             kPassConstants},
            error
        )) {
        log::error("Screen effects disabled: {}", error);
        m_failed = true;
        return false;
    }

    return true;
}

bool ScreenEffects::copy_target(const RenderTarget& target, unsigned readable, std::string& error) {
    // The target as drawn so far: every pass reads this copy, and the last writes the target.
    if (!m_frame.copy_from({readable, target.width, target.height})) {
        error = std::format("no memory for a {}x{} copy of the frame", target.width, target.height);
        return false;
    }

    // Most effects work at a half, a quarter and an eighth of the target.
    if (m_effect.kind != ScreenEffectKind::MarkedGlow) {
        return size_levels(target.width / 2, target.height / 2, error);
    }

    // The game's own size, whatever the target's, so that the glow is as wide on the screen; a
    // window wider than its picture takes more of it across.
    const float aspect = static_cast<float>(target.width) / static_cast<float>(target.height);
    const float lines = std::min(kMarkedSize * m_effect.share, static_cast<float>(target.height));
    const float columns =
        std::min(lines * aspect / kPictureAspect, static_cast<float>(target.width));

    return size_levels(
               static_cast<int>(std::lround(columns)), static_cast<int>(std::lround(lines)), error
           )
           && size_halves(target.width, target.height, error);
}

void ScreenEffects::fill_alpha(const RenderTarget& target, float value) {
    const PassConstants constants{.strength = value, .mode = kFill};
    const std::array textures{0u, 0u};

    const gpu::Draw draw{
        .program = &m_program,
        .constants = gpu::constants_of(constants),
        .textures = textures,
        .channels = gpu::kAlpha,
    };

    gpu::draw_pass({.name = "glow marks", .target = target}, {&draw, 1});
}

bool ScreenEffects::begin_marks(
    const RenderTarget& target, gpu::AllocationRetry::Clock::time_point now
) {
    // Without a glow to come nothing would take the marks out of the picture's alpha again.
    if (m_failed || target.width <= 0 || target.height <= 0 || !m_retry.due(now) || !build(false)) {
        return false;
    }

    fill_alpha(target, 0.0f);

    return true;
}

void ScreenEffects::draw_marked_glow(const RenderTarget& target) {
    auto& [whole, half, quarter] = m_levels;

    pass(
        kWeighed,
        m_frame.id(),
        target.width,
        target.height,
        m_halves.empty() ? whole : m_halves.front()
    );

    // Halved again and again towards the game's size.
    for (std::size_t i = 1; i < m_halves.size(); ++i) {
        resample(m_halves[i - 1], m_halves[i]);
    }

    // The last step, to the size itself.
    if (!m_halves.empty()) {
        resample(m_halves.back(), whole);
    }

    resample(whole, half);
    blur(half, kQuarterBlurs);
    resample(half, quarter);
    blur(quarter, kEighthBlurs);
    resample(quarter, half);
    resample(half, whole);
    blur(whole, kHalfBlursAfter);

    // Added to the picture as it is, so that a multisampled one keeps its samples; its alpha,
    // which held the marks, is whole again.
    const PassConstants constants = constants_for(m_effect, kAddOnly);
    const std::array textures{whole.texture(), whole.texture()};

    const gpu::Draw draw{
        .program = &m_program,
        .constants = gpu::constants_of(constants),
        .textures = textures,
        .blend = {.target = gpu::Factor::One},
        .may_wait = true,
    };

    gpu::draw_pass({.name = "screen effect", .target = target}, {&draw, 1});
}

void ScreenEffects::pass(int mode, unsigned source, int width, int height, Level& into) {
    const FrameBuffer& out = into.buffers[into.current ^ 1];

    PassConstants constants = constants_for(m_effect, mode);

    constants.texel =
        {1.0f / static_cast<float>(std::max(width, 1)),
         1.0f / static_cast<float>(std::max(height, 1))};
    // The passes read one picture; the shader's other sampler gets it too.
    const std::array textures{source, source};

    const gpu::Draw draw{
        .program = &m_program,
        .constants = gpu::constants_of(constants),
        .textures = textures,
    };

    gpu::draw_pass(
        {.name = "screen effect",
         .target = {out.id(), out.width(), out.height()},
         .contents = gpu::Contents::Replace},
        {&draw, 1}
    );
    into.current ^= 1;
}

void ScreenEffects::blur(Level& level, int times) {
    // Each pass is one blur, from the level's current buffer into its other one.
    for (int i = 0; i < times; ++i) {
        pass(kBlur, level.texture(), level.width(), level.height(), level);
    }
}

void ScreenEffects::resample(const Level& from, Level& into) {
    pass(kResample, from.texture(), from.width(), from.height(), into);
}

void ScreenEffects::put_back(int mode, const RenderTarget& target) {
    const PassConstants constants = constants_for(m_effect, mode);
    const std::array textures{m_frame.id(), m_levels[0].texture()};

    const gpu::Draw draw{
        .program = &m_program,
        .constants = gpu::constants_of(constants),
        .textures = textures,
    };

    gpu::draw_pass({.name = "screen effect", .target = target}, {&draw, 1});
}

void ScreenEffects::mix_by_distance(const RenderTarget& target) {
    const float most = kFarthestAlpha / kUnit * static_cast<float>(m_effect.strength) / kUnit;
    std::vector<PassConstants> layers;
    float before = 0.0f;

    // From the nearest layer to the farthest: each brings what is behind it to its weight.
    for (int layer = 1; layer <= kDistanceLayers; ++layer) {
        const float weight = static_cast<float>(layer) / static_cast<float>(kDistanceLayers);
        // The layer starts where the game's weight is halfway to its own.
        const float middle = weight - 0.5f / static_cast<float>(kDistanceLayers);
        const float chip = kFarthestAlpha * (1.0f - middle) * kDepthPerAlpha;

        // In front of the effect's depth the game clears the weight.
        if (chip > static_cast<float>(m_effect.depth)) {
            continue;
        }

        const float now = std::min(most * weight, 1.0f);
        PassConstants& constants = layers.emplace_back(constants_for(m_effect, kLayer));

        constants.layer_depth =
            target.depth_lens[1] / chip_distance(chip, m_effect) - target.depth_lens[0];
        // What is left of the frame goes from 1 - before to 1 - now.
        constants.strength = before < 1.0f ? 1.0f - (1.0f - now) / (1.0f - before) : 0.0f;
        before = now;
    }

    const unsigned blurred = m_levels[0].texture();
    const std::array textures{blurred, blurred};
    std::vector<gpu::Draw> draws;

    // A layer covers what is at its distance or behind it.
    for (const PassConstants& constants : layers) {
        draws.push_back(
            {.program = &m_program,
             .constants = gpu::constants_of(constants),
             .textures = textures,
             .blend = gpu::kOver,
             .depth = gpu::Compare::GreaterEqual,
             .may_wait = true}
        );
    }

    gpu::draw_pass({.name = "screen effect", .target = target}, draws);
}

void ScreenEffects::draw_effect(const ScreenEffect& effect, const RenderTarget& target) {
    // The glow by the pixels' marks.
    if (effect.kind == ScreenEffectKind::MarkedGlow) {
        draw_marked_glow(target);
        return;
    }

    auto& [half, quarter, eighth] = m_levels;

    // The glow: its pixels shrunk and blurred down to an eighth, made large again and added.
    if (effect.kind == ScreenEffectKind::Glow) {
        pass(kCopy, m_frame.id(), target.width, target.height, half);
        blur(half, effect.blur);
        resample(half, quarter);
        blur(quarter, kQuarterBlurs + (effect.blur != 0 ? 1 : 0));
        resample(quarter, eighth);
        blur(eighth, kEighthBlurs);
        resample(eighth, quarter);
        resample(quarter, half);
        blur(half, kHalfBlursAfter);
        put_back(kAdd, target);
    } else {
        // A depth to weigh by but no world in the target: nothing lies behind it.
        if (effect.depth != 0 && target.depth_lens[1] <= 0.0f) {
            return;
        }

        // The second effect: the whole frame at half size, blurred, mixed back.
        pass(kResample, m_frame.id(), target.width, target.height, half);
        blur(half, kSoftenBlurs + effect.blur);

        // By distance where the game gives a depth, else over the whole frame.
        if (effect.depth != 0) {
            mix_by_distance(target);
        } else {
            put_back(kMix, target);
        }
    }
}

bool ScreenEffects::prepare_atmosphere(
    const ScreenEffect& effect, const RenderTarget& target, unsigned readable, std::string& error
) {
    const int w = target.width, h = target.height;
    const auto& image = effect.atmosphere->veil;

    if (image && image != m_veil_image) {
        m_veil_image.reset();
        if (!m_veil.make(
                {.width = image->width, .height = image->height, .sampler = gpu::kLinearRepeat},
                std::as_bytes(std::span(image->pixels))
            )) {
            error = "no memory for the weather texture";
            return false;
        }
        m_veil_image = image;
    }

    // A colour filter alone needs no second attachment or blur pyramid.
    if (!effect.reads_depth()) {
        if (!m_frame.copy_from({readable, w, h})) {
            error = "no memory for the atmosphere colour copy";
            return false;
        }
        return true;
    }

    // Never sample an attachment of the target being written. Depth belongs to the original
    // target even when the colour came from a separate multisample resolve.
    if ((m_world.width() != w || m_world.height() != h) && !m_world.create(w, h, error, 1, true)) {
        return false;
    }
    const gpu::Rect whole{.width = w, .height = h};
    gpu::copy({readable, m_world.id(), whole, whole});
    // The stencil is not read, and a frame without original shadows never wrote it (Enhanced).
    gpu::copy({target.framebuffer, m_world.id(), whole, whole, gpu::kDepth});
    return true;
}

void ScreenEffects::draw_atmosphere(const ScreenEffect& effect, const RenderTarget& target) {
    const Atmosphere& a = *effect.atmosphere;
    AtmosphereConstants c;

    // Invert perspective_reversed and project back into the game's depth in one affine map.
    // A missing lens leaves a uniform far distance, as for the sky.
    if (effect.reads_depth() && target.depth_lens[1] > 0.0f) {
        const float scale = kChipRange * effect.near_plane / (effect.far_plane - effect.near_plane);
        const float slope = scale * effect.far_plane / target.depth_lens[1];
        c.depth_map = {2.0f * slope, kChipFar - scale + slope * (target.depth_lens[0] - 1.0f)};
    }
    c.distance_tint = channels(a.distance_tint);
    c.fixed_tint = channels(a.fixed_tint);
    c.monochrome = channels(a.monochrome);
    c.blend_modes =
        {float(a.distance_add), float(a.fixed_add), float(a.veil_add), float(a.veil_uses_alpha)};
    // Match the spread of the game's repeated half-texel offsets at 256 lines. Keep the
    // footprint round in wide and split views, without reducing the output resolution.
    const float spread =
        std::sqrt(0.5f * static_cast<float>(effect.blur) + 0.25f) / (256.0f * a.view_height);
    c.radius = {spread * float(target.height) / float(target.width), spread};
    if (a.veil) {
        c.has_veil = 1;
        c.first_colour = channels(a.colour[0]);
        c.second_colour = channels(a.colour[1]);
        std::copy_n(a.uv[0].begin(), 4, c.first_top.begin());
        std::copy_n(a.uv[0].begin() + 4, 4, c.first_bottom.begin());
        std::copy_n(a.uv[1].begin(), 4, c.second_top.begin());
        std::copy_n(a.uv[1].begin() + 4, 4, c.second_bottom.begin());
    }

    const unsigned frame = effect.reads_depth() ? m_world.colour_texture() : m_frame.id();
    const std::array textures{
        frame, effect.reads_depth() ? m_world.depth_texture() : frame, a.veil ? m_veil.id() : frame
    };
    const gpu::Draw draw{
        .program = &m_atmosphere,
        .constants = gpu::constants_of(c),
        .textures = textures,
    };
    gpu::draw_pass({.name = "Atmosphere", .target = target}, {&draw, 1});
}

void ScreenEffects::apply(
    const ScreenEffect& effect,
    const RenderTarget& target,
    unsigned readable,
    gpu::AllocationRetry::Clock::time_point now
) {
    // Nothing to put back, or a program that would not build, draws nothing.
    if (effect.kind == ScreenEffectKind::None || target.width <= 0 || target.height <= 0) {
        return;
    }

    // After a refusal the effect is left out for a while: each try can hold the frame up.
    const bool atmosphere = effect.kind == ScreenEffectKind::Atmosphere;
    if (atmosphere ? m_atmosphere_failed || !effect.atmosphere : m_failed) {
        return;
    }
    if (!m_retry.due(now) || !build(atmosphere)) {
        return;
    }

    const stats::Scope timing("Screen effect", stats::kGpu);

    std::string error;

    m_effect = effect;

    // Without all of its pictures the effect is left out, and the memory of the others given back.
    const bool ready = atmosphere ? prepare_atmosphere(effect, target, readable, error)
                                  : copy_target(target, readable, error);
    if (!ready) {
        release_pictures();

        // The marks are taken out of the picture's alpha.
        if (effect.kind == ScreenEffectKind::MarkedGlow) {
            fill_alpha(target, 1.0f);
        }

        // One line for the whole stretch without the effects.
        if (m_retry.refused(now)) {
            log::warn(
                "screen effects left out: {}; a lower render scale or anti-aliasing frees memory",
                error
            );
        }

        return;
    }

    // The effects were left out before and are drawn from now on.
    if (m_retry.made()) {
        log::info("screen effects are drawn again");
    }

    if (atmosphere) {
        draw_atmosphere(effect, target);
        return;
    }

    draw_effect(effect, target);
}

}  // namespace openrac::renderer
