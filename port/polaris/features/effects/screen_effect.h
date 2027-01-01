// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// A game's screen effects as native post passes (openrac_frame_screen_effect,
// docs/port/SCREEN_EFFECTS.md): the target as drawn so far copied, shrunk to a half, a quarter
// and an eighth, blurred there and put back over the target, with the game's tint, threshold and
// strength. Weather and colour filters instead read the full-size view in one pass. They run
// before the HUD on each view of a split frame.
//
// What it holds on the GPU is made at the first effect and freed by release(), while the graphics
// device is open.

#pragma once

#include <array>
#include <cstddef>
#include <deque>
#include <string>

#include "polaris/core/frame/frame_record.h"
#include "polaris/core/framebuffer.h"
#include "polaris/gpu/allocation_retry.h"
#include "polaris/gpu/program.h"
#include "polaris/gpu/texture.h"

namespace openrac::renderer {

struct RenderTarget;

// The screen effect passes and the copies they blur. Not copyable. Made, run and released on
// the thread that holds the graphics context.
class ScreenEffects {
public:
    ScreenEffects() = default;
    // Frees its GPU objects; the context must be current.
    ~ScreenEffects();
    ScreenEffects(const ScreenEffects&) = delete;
    ScreenEffects& operator=(const ScreenEffects&) = delete;

    // `effect` over `target` (its colour as drawn so far, read through `readable`, the
    // framebuffer it is resolved into when multisampled). Without memory for its copies the effect
    // is left out, and they are asked for again once AllocationRetry::kDelay has passed at `now`.
    void apply(
        const ScreenEffect& effect,
        const RenderTarget& target,
        unsigned readable,
        gpu::AllocationRetry::Clock::time_point now = gpu::AllocationRetry::Clock::now()
    );
    // Clears `target`'s alpha for the marks a MarkedGlow weighs its pixels by: how far above 0x80
    // the game's alpha is there. False, and nothing drawn, when apply() could not put it back.
    bool begin_marks(
        const RenderTarget& target,
        gpu::AllocationRetry::Clock::time_point now = gpu::AllocationRetry::Clock::now()
    );
    // Frees its GPU objects and clears its failure, so the next effect builds them again. The
    // context must be current.
    void release();

private:
    // One size of the copy: two framebuffers to blur from one into the other, and which holds it.
    struct Level {
        std::array<FrameBuffer, 2> buffers;  // The two halves of the ping-pong, the same size.
        std::size_t current = 0;             // Index of the last buffer written, always 0 or 1.

        // Makes both buffers `w` x `h` unless they are; false, with the reason in `error`, when one
        // cannot be made.
        bool size(int w, int h, std::string& error);

        // Gives back both buffers.
        void release();

        // Returns the colour texture of the buffer last written.
        [[nodiscard]] unsigned texture() const { return buffers[current].colour_texture(); }

        // Returns the size's width in pixels.
        [[nodiscard]] int width() const { return buffers[0].width(); }

        // Returns the size's height in pixels.
        [[nodiscard]] int height() const { return buffers[0].height(); }
    };

    // Builds the program if needed; false, with the effects off, when it does not build.
    bool build(bool atmosphere);
    // The world's colour and (for weather) depth at full resolution, then one composite draw.
    bool prepare_atmosphere(
        const ScreenEffect& effect,
        const RenderTarget& target,
        unsigned readable,
        std::string& error
    );
    void draw_atmosphere(const ScreenEffect& effect, const RenderTarget& target);
    // Copies `target` from `readable` and sizes the three levels to it; false, with the reason in
    // `error`, when there is no memory for one of them.
    bool copy_target(const RenderTarget& target, unsigned readable, std::string& error);
    // Sizes the three levels, the first `width` x `height` and each half the one before it; false,
    // with the reason in `error`, when a buffer cannot be made.
    bool size_levels(int width, int height, std::string& error);
    // Frees the frame's copy and the three levels, and keeps the program.
    void release_pictures();
    // Sizes the halves between a `width` x `height` target and the first level, for a MarkedGlow;
    // false, with the reason in `error`, when a buffer cannot be made.
    bool size_halves(int width, int height, std::string& error);
    // Fills `target`'s alpha with `value`.
    void fill_alpha(const RenderTarget& target, float value);
    // Draws a MarkedGlow over `target` from the frame's copy.
    void draw_marked_glow(const RenderTarget& target);
    // Draws `effect`'s passes from the frame's copy and puts the result back in `target`.
    void draw_effect(const ScreenEffect& effect, const RenderTarget& target);
    // Draws `mode` from `source` (width x height) into `into`'s other buffer, which then holds it.
    void pass(int mode, unsigned source, int width, int height, Level& into);
    // Blurs `level` in place `times` times.
    void blur(Level& level, int times);
    // Draws `from`'s current picture into `into` with one bilinear read.
    void resample(const Level& from, Level& into);
    // The blurred half mixed over the part of the target behind the effect's depth, more with the
    // distance, as the game weighs it. Needs the target's own depth and its depth_lens.
    void mix_by_distance(const RenderTarget& target);
    // The copy put back over the target, from the frame's copy and the blurred half.
    void put_back(int mode, const RenderTarget& target);

    gpu::Program m_atmosphere;
    FrameBuffer m_world;
    gpu::Texture m_veil;
    std::shared_ptr<const Rgba8Image> m_veil_image;
    gpu::Program m_program;         // The glow and soften passes (screen_effect.frag).
    gpu::Texture m_frame;           // The target as drawn so far, first row at the bottom.
    std::array<Level, 3> m_levels;  // A half, a quarter and an eighth of the target.
    std::deque<Level> m_halves;     // A MarkedGlow's steps from the target down to the first level.
    // The effect being applied, kept for the passes it runs.
    ScreenEffect m_effect{};
    gpu::AllocationRetry m_retry;  // When the copies are asked for again after a refusal.
    // A failed program stays off until release(). Other programs may still draw.
    bool m_failed = false, m_atmosphere_failed = false;
};

}  // namespace openrac::renderer
