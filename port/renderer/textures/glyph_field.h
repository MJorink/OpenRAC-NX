// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The distance field of a glyph page (TexturePool::distance_field): the picture text is drawn from
// so its edges stay sharp at any size. Its making is a hitch in the frame that first shows a page,
// so it is written for the compiler's vectors: rows of plain numbers, no call or clamp a texel.

#pragma once

#include "renderer/textures/texture.h"

namespace openrac::renderer {

// The field's texels a source texel, each way.
inline constexpr int kGlyphFieldScale = 4;

// The field of `source` (not empty), kGlyphFieldScale times as wide and tall. Alpha: the distance to
// the glyphs' edge, 0.5 on it and more inside, over two source texels either side. Red: the glyph's
// own opacity there. `opaque` is the source's alpha for opaque: 255, or 128 as the chip counts it.
Rgba8Image glyph_field(const Rgba8Image& source, float opaque);

}  // namespace openrac::renderer
