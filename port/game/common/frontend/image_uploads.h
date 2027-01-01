// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The images sent outside the display list (images.cpp) and what a new renderer inherits.

#pragma once

#include <vector>

#include "polaris/assets/textures/image_upload.h"
#include "polaris/assets/textures/texture_pool.h"

namespace openrac::frontend {

// Why the frontend discards the renderer.
enum class RenderReset {
    Restore,         // The same program resumes at a saved tick.
    ReplaceProgram,  // Another program starts with its own images.
};

// Pixel copies owned by the game thread. The graphics thread reads them only while the game
// thread waits for run_graphics.
struct ImageUploads {
    std::vector<renderer::ImageUpload> kept;        // Latest per rectangle, oldest first.
    std::vector<renderer::ImageUpload> pending;     // Waiting for the render worker.
    std::vector<renderer::ImageUpload> after_list;  // Sent again after the next display list.

    // Discards the old tick's work after the render worker has joined.
    void reset(RenderReset reason) {
        pending.clear();
        after_list.clear();

        // Resuming a saved tick skips boot, so the new pool still needs the program's uploads.
        if (reason == RenderReset::ReplaceProgram) {
            kept.clear();
        }
    }

    // Fills a fresh texture pool in upload order so later rectangles still win.
    void replay(renderer::TexturePool& pool) const {
        // The copies must outlive this pool too, for the next restore.
        for (const auto& image : kept) {
            pool.upload(image);
        }
    }
};

}  // namespace openrac::frontend
