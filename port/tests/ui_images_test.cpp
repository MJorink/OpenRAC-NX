// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The 2D layer's game images (game/common/frontend/ui_images.h): 4-bit, 8-bit and 32-bit decodes,
// the 256-colour palette's stored order, pixels in the chip's order, the content hash and the cache's
// reuse. A synthetic tile checks which uploads reach a new texture pool.
#include <algorithm>
#include <array>
#include <cstdint>
#include <numeric>
#include <vector>

#include "game/common/frontend/game_image_sources.h"
#include "game/common/frontend/image_uploads.h"
#include "game/common/frontend/ui_images.h"
#include "polaris/assets/textures/image_upload.h"
#include "polaris/assets/textures/texture.h"
#include "polaris/assets/textures/texture_pool.h"
#include "polaris/features/direct/gs.h"
#include "tests/check.h"

namespace {

using openrac::frontend::decode_ui_image;
using openrac::frontend::UiImageCache;

// A palette whose entry i is the colour (i, i, i, 0x80), written in the order `stored(i)` gives.
template <std::size_t N, typename Order>
std::vector<std::uint8_t> grey_palette(Order stored) {
    std::vector<std::uint8_t> palette(N * 4);

    // Entry i goes to the slot the stored order puts it in.
    for (std::uint32_t i = 0; i < N; ++i) {
        const std::uint32_t at = stored(i);

        palette[at * 4 + 0] = static_cast<std::uint8_t>(i);
        palette[at * 4 + 1] = static_cast<std::uint8_t>(i);
        palette[at * 4 + 2] = static_cast<std::uint8_t>(i);
        palette[at * 4 + 3] = 0x80;
    }

    return palette;
}

// 4 bits a pixel: the low nibble is the first pixel.
void test_four_bits_low_nibble_first() {
    openrac_game_ui_image image{};

    image.width = 2;
    image.height = 1;
    image.bits = 4;
    image.palette = 1;
    const std::vector<std::uint8_t> pixels = {0x5A};
    const auto palette = grey_palette<16>([](std::uint32_t i) { return i; });
    const auto out = decode_ui_image(image, pixels, palette);

    CHECK(out.width == 2 && out.height == 1);
    CHECK(out.rgba.size() == 8);
    CHECK(out.rgba[0] == 0xA && out.rgba[4] == 0x5);
    CHECK(out.rgba[3] == 0x80);
}

// 8 bits a pixel through a palette in the game's stored order: entries 8-15 and 16-23 of each 32
// trade places.
void test_eight_bits_stored_palette() {
    openrac_game_ui_image image{};

    image.width = 4;
    image.height = 1;
    image.bits = 8;
    image.palette = 1;
    image.swizzled = 1;
    const std::vector<std::uint8_t> pixels = {3, 9, 17, 40};

    const auto palette = grey_palette<256>([](std::uint32_t i) {
        return ((i >> 3) & 1) != ((i >> 4) & 1) ? i ^ 0x18 : i;
    });
    const auto out = decode_ui_image(image, pixels, palette);

    CHECK(out.rgba.size() == 16);
    CHECK(out.rgba[0] == 3 && out.rgba[4] == 9 && out.rgba[8] == 17 && out.rgba[12] == 40);
}

// Pixels in the order of the console's chip, 8 bits and 4: rows come out.
void test_pixels_in_blocks() {
    openrac_game_ui_image image{};

    image.width = 16;
    image.height = 16;
    image.bits = 8;
    image.palette = 1;
    image.swizzled = OPENRAC_UI_SWIZZLED_PALETTE | OPENRAC_UI_SWIZZLED_PIXELS;
    std::vector<std::uint8_t> pixels(256);

    // Each byte is its own place in the data.
    for (std::size_t i = 0; i < pixels.size(); ++i) {
        pixels[i] = static_cast<std::uint8_t>(i);
    }

    const auto palette = grey_palette<256>([](std::uint32_t i) {
        return ((i >> 3) & 1) != ((i >> 4) & 1) ? i ^ 0x18 : i;
    });
    const auto out = decode_ui_image(image, pixels, palette);

    // The first row begins with the first bytes of the first two 32-bit pixels, and its ninth texel is the
    // third byte of the first; the first pixel's second byte is two rows below.
    CHECK(out.rgba.size() == 1024);
    CHECK(out.rgba[0] == 0 && out.rgba[4] == 4 && out.rgba[32] == 2);
    CHECK(out.rgba[(2 * 16 + 4) * 4] == 1);

    // As rows, the same bytes are another picture, under another hash.
    openrac_game_ui_image rows = image;

    rows.swizzled = OPENRAC_UI_SWIZZLED_PALETTE;
    CHECK(decode_ui_image(rows, pixels, palette).rgba[32] == 8);
    CHECK(
        openrac::frontend::ui_image_hash(image, pixels, palette)
        != openrac::frontend::ui_image_hash(rows, pixels, palette)
    );

    // 4 bits: every texel is one of the data's, and each of the 32 by 32 comes once.
    image.width = 32;
    image.height = 32;
    image.bits = 4;
    std::vector<std::uint8_t> pairs(512, 0);

    pairs[0] = 0x21;
    const auto small =
        decode_ui_image(image, pairs, grey_palette<16>([](std::uint32_t i) { return i; }));
    int ones = 0;
    int twos = 0;

    // Only the first byte's two texels have a colour.
    for (std::size_t i = 0; i < small.rgba.size(); i += 4) {
        ones += small.rgba[i] == 1 ? 1 : 0;
        twos += small.rgba[i] == 2 ? 1 : 0;
    }

    CHECK(small.rgba.size() == 4096 && small.rgba[0] == 1 && ones == 1 && twos == 1);
}

// Deadlocked's stored order of texels: the byte of each place, as extractor/level.py's unswizzle
// reads a 16 x 4 image whose bytes count up.
void test_tiled_texels() {
    constexpr std::array<std::uint8_t, 64> kRows = {
        0,  4,  8,  12, 16, 20, 24, 28, 2,  6,  10, 14, 18, 22, 26, 30, 32, 36, 40, 44, 48, 52,
        56, 60, 34, 38, 42, 46, 50, 54, 58, 62, 17, 21, 25, 29, 1,  5,  9,  13, 19, 23, 27, 31,
        3,  7,  11, 15, 49, 53, 57, 61, 33, 37, 41, 45, 51, 55, 59, 63, 35, 39, 43, 47,
    };
    openrac_game_ui_image image{};

    image.width = 16;
    image.height = 4;
    image.bits = 8;
    image.palette = 16;
    image.swizzled = OPENRAC_UI_SWIZZLED_PIXELS;

    std::vector<std::uint8_t> pixels(64);
    std::vector<std::uint8_t> palette(1024);

    // Byte i holds i, and colour i, at its stored place, has i as its red.
    for (std::size_t i = 0; i < 256; ++i) {
        const std::size_t at = ((i >> 3) & 1) != ((i >> 4) & 1) ? i ^ 0x18 : i;

        palette[at * 4] = static_cast<std::uint8_t>(i);
    }

    std::iota(pixels.begin(), pixels.end(), std::uint8_t{0});

    const auto out = openrac::frontend::decode_ui_image(image, pixels, palette);

    CHECK(out.rgba.size() == 256);

    for (std::size_t i = 0; i < kRows.size() && out.rgba.size() == 256; ++i) {
        CHECK(out.rgba[i * 4] == kRows[i]);
    }

    // The same texels without a palette, as a particle's come.
    const auto rows = openrac::frontend::untiled_texels(pixels, 16, 4);

    CHECK(std::ranges::equal(rows, kRows));
}

// A 4-bit image in Deadlocked's stored order (its font pages) decodes in rows. Both sides of the order
// are written out as tables here: where the 128 texels of 32 by 4 lie in 64 bytes, in half bytes, and
// where the 32 texels of 16 by 2 lie there for the picture of half the sides it is stored as. The
// order itself was checked by eye on the disc's own font pages, menu icons and level maps.
void test_tiled_pairs() {
    constexpr std::array<std::uint8_t, 128> kNarrow = {
        0,   8,   32, 40,  64,  72,  96,  104, 2,   10,  34,  42,  66,  74, 98,  106, 4,   12,  36,
        44,  68,  76, 100, 108, 6,   14,  38,  46,  70,  78,  102, 110, 16, 24,  48,  56,  80,  88,
        112, 120, 18, 26,  50,  58,  82,  90,  114, 122, 20,  28,  52,  60, 84,  92,  116, 124, 22,
        30,  54,  62, 86,  94,  118, 126, 65,  73,  97,  105, 1,   9,   33, 41,  67,  75,  99,  107,
        3,   11,  35, 43,  69,  77,  101, 109, 5,   13,  37,  45,  71,  79, 103, 111, 7,   15,  39,
        47,  81,  89, 113, 121, 17,  25,  49,  57,  83,  91,  115, 123, 19, 27,  51,  59,  85,  93,
        117, 125, 21, 29,  53,  61,  87,  95,  119, 127, 23,  31,  55,  63,
    };
    constexpr std::array<std::uint8_t, 32> kWide = {
        0, 2, 8,  10, 16, 18, 24, 26, 1, 3, 9,  11, 17, 19, 25, 27,
        4, 6, 12, 14, 20, 22, 28, 30, 5, 7, 13, 15, 21, 23, 29, 31,
    };
    constexpr std::size_t kWidth = 64;
    constexpr std::size_t kHeight = 32;
    openrac_game_ui_image image{};

    image.width = kWidth;
    image.height = kHeight;
    image.bits = 4;
    image.palette = 16;
    image.swizzled = OPENRAC_UI_SWIZZLED_PIXELS | OPENRAC_UI_SWIZZLED_UPRIGHT;

    std::vector<std::uint8_t> pixels(kWidth * kHeight / 2);
    std::vector<std::uint8_t> palette(64);

    // Colour i has i as its red.
    for (std::size_t i = 0; i < 16; ++i) {
        palette[i * 4] = static_cast<std::uint8_t>(i);
    }

    // A picture whose neighbours all differ, along a row and down a column.
    const auto wanted = [](std::size_t x, std::size_t y) {
        return static_cast<std::uint8_t>((x * 7 + y * 5 + x / 16 + y / 8) & 15);
    };

    for (std::size_t y = 0; y < kHeight; ++y) {
        for (std::size_t x = 0; x < kWidth; ++x) {
            const std::size_t column = y % 16 / 4;
            // Every second group of four lines has the halves of its eights the other way round.
            const std::size_t half = kNarrow[(y % 4 * 32) + ((x % 32) ^ (column % 2 * 4))];
            const auto wide = static_cast<std::size_t>(
                std::find(kWide.begin(), kWide.end(), half / 4) - kWide.begin()
            );
            const std::size_t stored_x = (x / 32 * 16) + (wide % 16);
            const std::size_t stored_y = (y / 16 * 8) + (column * 2) + (wide / 16);
            const std::size_t at = (stored_y * kWidth / 2 + stored_x) * 4 + half % 4;

            pixels[at / 2] |= static_cast<std::uint8_t>(wanted(x, y) << (at % 2 * 4));
        }
    }

    const auto out = openrac::frontend::decode_ui_image(image, pixels, palette);

    CHECK(out.rgba.size() == kWidth * kHeight * 4);

    for (std::size_t i = 0; i < out.rgba.size() / 4; ++i) {
        CHECK(out.rgba[i * 4] == wanted(i % kWidth, i / kWidth));
    }
}

// 32 bits a pixel: copied as they are; a short buffer decodes to nothing.
void test_thirty_two_bits_and_short_input() {
    openrac_game_ui_image image{};

    image.width = 1;
    image.height = 2;
    image.bits = 32;
    const std::vector<std::uint8_t> pixels = {1, 2, 3, 4, 5, 6, 7, 8};
    const auto out = decode_ui_image(image, pixels, {});

    CHECK(out.rgba == pixels);
    const auto cut = decode_ui_image(image, std::span(pixels).first(4), {});

    CHECK(cut.rgba.empty());
}

// The cache reads game memory by address, decodes once per content and follows changes from one
// tick to the next.
void test_cache_by_content() {
    std::vector<std::uint8_t> ram(0x1000);
    openrac_game_ui_image image{};

    image.pixels = 0x100;
    image.palette = 0x200;
    image.width = 8;
    image.height = 8;
    image.bits = 8;

    // Palette entry i at 0x200 is red i at alpha 0x80, so each index decodes to its own colour.
    for (int i = 0; i < 256; ++i) {
        ram[0x200 + i * 4] = static_cast<std::uint8_t>(i);
        ram[0x200 + i * 4 + 3] = 0x80;
    }

    ram[0x100] = 7;
    UiImageCache cache;
    const auto first = cache.find(ram, image);

    CHECK(first.image != nullptr);
    CHECK(first.image != nullptr && first.image->pixels[0] == 7);
    const auto again = cache.find(ram, image);

    CHECK(again.image == first.image && again.hash == first.hash);
    ram[0x120] = 9;  // between the first and last 16 bytes: a tick reads it once
    const auto same_tick = cache.find(ram, image);

    CHECK(same_tick.hash == first.hash);
    ram[0x100] = 8;  // its first bytes: read again, even in the same tick
    const auto rewritten = cache.find(ram, image);

    CHECK(rewritten.hash != first.hash);
    cache.next_tick();
    const auto changed = cache.find(ram, image);

    CHECK(changed.hash != first.hash);
    CHECK(changed.image != nullptr && changed.image->pixels[0] == 8);
    image.pixels = 0x2000;  // past the memory
    CHECK(cache.find(ram, image).image == nullptr);
}

// Checks a font page loaded late, then recoloured in place without moving its glyphs.
void test_glyph_reload() {
    // Four 8-bit texels. Palette entries 1 and 2 light opposite ends of the cell.
    std::vector<std::uint8_t> ram(0x800);
    openrac_game_ui_image page{};
    UiImageCache cache;
    const float cell[] = {0, 0, 4, 1};
    float ink[4]{};

    page.pixels = 0x100;
    page.width = 4;
    page.height = 1;
    page.bits = 8;
    ram[page.pixels] = 1;
    ram[page.pixels + 3] = 2;
    CHECK(!cache.glyph_ink(ram, page, cell, ink));

    // A blank glyph has no bounds until its palette arrives.
    page.palette = 0x200;
    CHECK(!cache.glyph_ink(ram, page, cell, ink));
    ram[page.palette + 4 + 3] = 0x80;
    cache.next_tick();
    CHECK(cache.glyph_ink(ram, page, cell, ink));
    CHECK(ink[0] == 0 && ink[2] == 1);

    // Change only the two alphas. The same cell now has ink on the right.
    ram[page.palette + 4 + 3] = 0;
    ram[page.palette + 8 + 3] = 0x80;
    cache.next_tick();
    CHECK(cache.glyph_ink(ram, page, cell, ink));
    CHECK(ink[0] == 3 && ink[2] == 4);
}

// What the game handed over at an address stands in for what memory holds there later
// (openrac_game_image_keep: rac3's HUD bank, sent from a buffer it reuses); the indices and the
// palette in index order are kept for a PCSX2-format pack's names.
void test_kept_sources() {
    auto& sources = openrac::frontend::game_image_sources();

    sources.clear();
    std::vector<std::uint8_t> ram(0x1000, 0);
    openrac_game_ui_image image{};

    image.pixels = 0x100;
    image.palette = 0x200;
    image.width = 2;
    image.height = 2;
    image.bits = 8;
    image.swizzled = 1;

    // Palette entry i at 0x200 is red i at alpha 0x80, so each index decodes to its own colour.
    for (std::uint32_t i = 0; i < 256; ++i) {
        ram[0x200 + i * 4] = static_cast<std::uint8_t>(i);
        ram[0x200 + i * 4 + 3] = 0x80;
    }

    ram[0x100] = 3;
    sources.keep(ram, 0x100, 4);
    ram[0x100] = 9;  // the game reuses its buffer
    UiImageCache cache;

    cache.set_keep_indexed(true);
    const auto kept = cache.find(ram, image);

    CHECK(kept.image != nullptr && kept.image->pixels[0] == 3);
    CHECK(kept.indexed != nullptr && kept.indexed->indices[0] == 3);
    CHECK(kept.indexed != nullptr && kept.indexed->palette[11] == 0x80000013u);  // stored at 19
    // Handed over again: what it is now, even within the tick.
    sources.keep(ram, 0x100, 4);
    const auto again = cache.find(ram, image);

    CHECK(again.indexed != nullptr && again.indexed->indices[0] == 9);
    sources.clear();
}

// Checks that each restore supplies the boot tile to a fresh pool without repeating old tick work.
void test_boot_upload_survives_restore() {
    using openrac::frontend::RenderReset;
    openrac::frontend::ImageUploads images;
    openrac::renderer::ImageUpload tile;
    openrac::renderer::gs::Tex0 texture{};

    // An eight by eight white tile, four bytes per texel. TEX0 takes the log2 of each side.
    tile.dbp = 1;
    tile.width = 8;
    tile.height = 8;
    tile.data.assign(tile.width * tile.height * 4, 0xFF);
    texture.tbp0 = tile.dbp;
    texture.tbw = tile.dbw;
    texture.psm = tile.dpsm;
    texture.tw = 3;
    texture.th = 3;
    texture.tcc = true;
    images.kept.push_back(tile);
    // Deferred copies from the abandoned tick must never overwrite the tile.
    tile.data.assign(tile.data.size(), 0);
    images.pending.push_back(tile);
    images.after_list.push_back(tile);

    // A second restore needs the same bytes after the first pool is gone.
    for (int restore = 0; restore < 2; ++restore) {
        images.reset(RenderReset::Restore);
        CHECK(images.pending.empty());
        CHECK(images.after_list.empty());
        openrac::renderer::TexturePool pool;

        images.replay(pool);
        const openrac::renderer::TextureHandle handle = pool.resolve(texture, {});

        CHECK(handle != pool.placeholder());
        CHECK(pool.image(handle).texel(0, 0) == 0xFFFF'FFFFu);  // Opaque white.
    }

    // Another program starts with none of this one's uploads.
    images.reset(RenderReset::ReplaceProgram);
    CHECK(images.kept.empty());
}

}  // namespace

// Runs the image decoding, cache and upload checks.
int main() {
    test_four_bits_low_nibble_first();
    test_eight_bits_stored_palette();
    test_pixels_in_blocks();
    test_tiled_texels();
    test_tiled_pairs();
    test_thirty_two_bits_and_short_input();
    test_cache_by_content();
    test_glyph_reload();
    test_kept_sources();
    test_boot_upload_survives_restore();

    return openrac::test::result();
}
