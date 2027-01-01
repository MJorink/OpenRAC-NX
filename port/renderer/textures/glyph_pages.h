// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The glyph pages met so far, in a file, so that a later start makes their distance fields
// (glyph_field.h) before the first frame instead of in the frame that first shows one: both games
// draw all their text from the same few pages. Only what a field is made from is kept, a page's
// alpha, and a field is found by that same alpha (TexturePool::distance_field): a damaged or old
// file gives fields nothing asks for, never wrong text.

#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <vector>

namespace openrac::renderer {

struct GlyphPage {
    int width = 0;
    int height = 0;
    bool full = false;                // opaque is 255, not the chip's 128
    std::vector<std::uint8_t> alpha;  // a byte a texel, the rows top first
    bool operator==(const GlyphPage&) const = default;
};

// The pages in `file`, `most` at most; those before the first damaged one, none without a file.
std::vector<GlyphPage> read_glyph_pages(const std::filesystem::path& file, std::size_t most);

// Whether the file was written (beside the old one first, then in its place).
bool write_glyph_pages(const std::filesystem::path& file, const std::vector<GlyphPage>& pages);

}  // namespace openrac::renderer
