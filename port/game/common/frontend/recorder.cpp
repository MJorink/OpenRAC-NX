// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The frame recorder's game-thread side (openrac/frame.h, docs/port/FRAME_RECORDER.md): each
// openrac_frame_* call appends a command to the open recording (State::recorder), with the records
// it carries; capture_2d_path (frame.cpp) closes it each tick and finds the recording the display
// list it walks was built with. Only the game's thread calls these, as the rest of the window's
// game-facing state (state.h).

#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>
#include <optional>
#include <span>
#include <vector>

#include "frontend.h"
#include "game/common/frontend/camera_strips.h"
#include "game/common/frontend/effect_material.h"
#include "game/common/frontend/geometry.h"
#include "game/common/frontend/list_stream.h"
#include "game/common/frontend/state.h"
#include "game/common/frontend/ui_images.h"
#include "game/common/lib/wide_view.h"
#include "openrac/game_copy.h"
#include "openrac/game_host.h"
#include "polaris/assets/textures/interface_run.h"
#include "polaris/assets/textures/texture.h"
#include "polaris/assets/textures/texture_pool.h"

namespace openrac::frontend::recorder {
namespace {

// Decodes a game image for the recording; set by the window (set_image_resolver), read on the
// game's thread.
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables): set_image_resolver and the recorder's free functions carry no state pointer (11.4)
ImageResolver g_resolver;

// What the strips recorded now follow a free camera by, null for none; game thread only.
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables): the recorder's free functions carry no state pointer (11.4)
std::shared_ptr<const renderer::CameraStrips> g_follow;

// Returns the blend the low byte of `blend` names, or Mix for a value past the last blend.
renderer::BlendMode blend_mode(int blend) {
    const int mode = blend & 0xFF;

    // A value the renderer has no blend for draws as Mix.
    return mode >= 0 && mode <= static_cast<int>(renderer::BlendMode::Multiply)
               ? static_cast<renderer::BlendMode>(mode)
               : renderer::BlendMode::Mix;
}

// Gives the command `rect` (x0, y0, x1, y1), or the whole screen when `rect` is null.
void set_rect(renderer::FrameCommand& c, const float* rect) {
    c.whole = rect == nullptr;

    // A rectangle is copied; none leaves the command whole.
    if (rect != nullptr) {
        std::copy(rect, rect + 4, c.rect.begin());
    }
}

// The image `found` in the open recording's images, added once by its hash.
std::uint32_t keep_image(const renderer::UiImage& found) {
    auto& images = g->recorder.open().images;

    // An image already kept is found by its hash and pixels, and its index reused.
    for (std::size_t i = 0; i < images.size(); ++i) {
        // This image is the one kept at `i`.
        if (images[i].hash == found.hash && images[i].image == found.image) {
            return static_cast<std::uint32_t>(i);
        }
    }

    images.push_back(found);

    return static_cast<std::uint32_t>(images.size() - 1);
}

// Returns true when the window draws what is recorded: there is one, and the lists are not being
// written for the PS2 model (list_stream.h), which needs the game's own packets in them.
bool native() {
    return g != nullptr && !list_stream::armed();
}

// The strip record of `d`, drawn with `state`: its flags, fog and fog colour. Its image and its
// place in the recording's vertices are the caller's to set.
renderer::StripRecord strip_record(
    const openrac_frame_strip_desc& d, const renderer::EffectState& state
) {
    renderer::StripRecord out;

    out.state = state;
    out.untextured = (d.material.flags & OPENRAC_MATERIAL_UNTEXTURED) != 0;
    out.liquid = (d.flags & OPENRAC_STRIP_LIQUID) != 0;
    out.fogged = (d.flags & OPENRAC_STRIP_FOG) != 0;
    out.fog_inverse = (d.flags & OPENRAC_STRIP_FOG_INVERSE) != 0;
    out.tested = (d.flags & OPENRAC_STRIP_ALPHA_TEST) != 0;
    out.projected = (d.flags & OPENRAC_STRIP_PROJECTED) != 0;
    out.chain_depth = (d.flags & OPENRAC_STRIP_CHAIN_DEPTH) != 0;
    out.second_layer = (d.flags & OPENRAC_STRIP_SECOND_LAYER) != 0;
    out.frame_copy = (d.flags & OPENRAC_STRIP_FRAME_COPY) != 0;
    out.game_cut = (d.flags & OPENRAC_STRIP_GAME_CUT) != 0;
    std::ranges::copy(d.cut, out.cut.begin());

    // The strip program drops what is off the 4:3 picture of its tick: the sides of a wider one, and
    // what a turn of the camera shows, keep theirs.
    if (out.game_cut) {
        static const unsigned char* const fix = openrac_game_fix("fix_wide_liquids");

        // With the fix off the cut is the console's.
        if (*fix != 0) {
            const float opened = openrac_game_view_opened() * WIDE_TURN;

            open_strip_cut(out.cut, openrac_game_picture_wider() * opened, opened);
        }
    }

    std::copy(d.fog, d.fog + 4, out.fog.begin());
    // The fog colour is its low three bytes, red, green, blue.
    out.fog_colour = d.fog_colour & 0xFFFFFFu;

    return out;
}

// Whether `d` has what a strip needs, and asks for nothing that the contract does not name.
bool whole_strip(const openrac_frame_strip_desc& d) {
    constexpr std::uint32_t kKnown = OPENRAC_STRIP_LIQUID | OPENRAC_STRIP_FOG
                                     | OPENRAC_STRIP_CHAIN_DEPTH | OPENRAC_STRIP_GAME_CUT
                                     | OPENRAC_STRIP_SECOND_LAYER | OPENRAC_STRIP_FRAME_COPY
                                     | OPENRAC_STRIP_FOG_INVERSE | OPENRAC_STRIP_ALPHA_TEST
                                     | OPENRAC_STRIP_PROJECTED | OPENRAC_STRIP_SCREEN;
    // The 2D layer has no fog, no part of the world and no cut of the game's.
    constexpr std::uint32_t kOnScreen =
        OPENRAC_STRIP_SCREEN | OPENRAC_STRIP_ALPHA_TEST | OPENRAC_STRIP_PROJECTED;
    const bool untextured = (d.material.flags & OPENRAC_MATERIAL_UNTEXTURED) != 0;

    // Its arrays, and from 3 vertices (one triangle) to the most the contract allows.
    if (d.count < 3 || d.count > OPENRAC_STRIP_MOST_VERTICES || d.position == nullptr
        || d.st == nullptr || d.rgba == nullptr || (d.flags & ~kKnown) != 0
        || ((d.flags & OPENRAC_STRIP_SCREEN) != 0 && (d.flags & ~kOnScreen) != 0)) {
        return false;
    }

    // Only an image can be projected, and each vertex has to say how.
    if ((d.flags & OPENRAC_STRIP_PROJECTED) != 0
        && (untextured || (d.flags & OPENRAC_STRIP_FRAME_COPY) != 0 || d.q == nullptr)) {
        return false;
    }

    // The untextured shader has no fog line.
    return !untextured || (d.flags & OPENRAC_STRIP_FOG) == 0;
}

// Appends the validated strip `d` to `vertices` in draw order.
void add_strip_vertices(
    const openrac_frame_strip_desc& d, std::vector<renderer::StripVertex>& vertices
) {
    const bool projected = (d.flags & OPENRAC_STRIP_PROJECTED) != 0;
    const std::size_t first = vertices.size();

    // Grow once per strip so the inner loop can write consecutive vertices without capacity checks.
    vertices.resize(first + d.count);

    // Each vertex: its position's three floats, its texture's two, and its colour.
    for (std::size_t n = 0; n < d.count; ++n) {
        // Only a projected image supplies a divisor for the texture coordinates.
        const float divisor = projected ? d.q[n] : 1.0f;

        vertices[first + n] =
            {d.position[3 * n],
             d.position[3 * n + 1],
             d.position[3 * n + 2],
             d.st[2 * n],
             d.st[2 * n + 1],
             d.rgba[n],
             divisor};
    }
}

// Appends where `d`'s vertices were in the last picture to `recording`, which holds them by now.
void add_strip_previous(const openrac_frame_strip_desc& d, renderer::FrameRecording& recording) {
    auto& previous = recording.strip_previous;

    // Nothing in the recording has said so yet.
    if (d.previous == nullptr && previous.empty()) {
        return;
    }

    const std::size_t known = previous.size();

    // Not a reserve for each strip: it would take just that much, and move all of it every time.
    previous.resize(recording.strip_vertices.size());

    // This strip supplies its own history when present.
    const std::size_t first = previous.size() - d.count;
    const std::size_t missing = d.previous ? first : previous.size();

    // The strips before the first that says so, and any other that does not, stay where they are.
    for (std::size_t n = known; n < missing; ++n) {
        const renderer::StripVertex& v = recording.strip_vertices[n];

        previous[n] = {v.x, v.y, v.z};
    }

    // This one's vertices are the last.
    if (d.previous != nullptr) {
        // Three spatial coordinates per previous vertex.
        for (std::size_t n = 0; n < d.count; ++n) {
            previous[first + n] = {d.previous[3 * n], d.previous[3 * n + 1], d.previous[3 * n + 2]};
        }
    }
}

// Adds to `recording` where the picture that `d` projects was on its vertices, which start at
// `first`.
void add_picture_slide(
    const openrac_frame_strip_desc& d, std::uint32_t first, renderer::FrameRecording& recording
) {
    if (d.previous_st == nullptr || (d.flags & OPENRAC_STRIP_PROJECTED) == 0) {
        return;
    }

    renderer::PictureSlide slide;

    slide.first = first;

    slide.before.reserve(d.count);

    for (std::size_t n = 0; n < d.count; ++n) {
        const float* st = &d.previous_st[3 * n];

        slide.before.push_back({st[0], st[1], st[2]});
    }

    recording.picture_slides.push_back(std::move(slide));
}

// The depth test the contract's `depth_test` names, or none for a value it does not name.
std::optional<renderer::DepthCompare> depth_compare(int depth_test) {
    // Only the tests the contract names; another value is refused, never guessed.
    switch (depth_test) {
        case OPENRAC_DEPTH_ALWAYS:  // the default, Always
            return renderer::DepthCompare::Always;
        case OPENRAC_DEPTH_GEQUAL:  // nearer or level with the buffer
            return renderer::DepthCompare::GreaterEqual;
        case OPENRAC_DEPTH_GREATER:  // nearer than the buffer
            return renderer::DepthCompare::Greater;
        // Any other value is not a test the contract names.
        default:
            return std::nullopt;
    }
}

}  // namespace

void set_image_resolver(ImageResolver resolver) {
    g_resolver = std::move(resolver);
}

renderer::UiImage effect_image(
    std::span<const std::uint8_t> ram, const openrac_game_ui_image& image
) {
    // A host picture is decoded already.
    if (image.bits == 0) {
        const auto picture = g->pictures.find(image.pixels);

        return picture != g->pictures.end() ? picture->second : renderer::UiImage{};
    }

    // Without the window's cache there is nothing to decode with: no image.
    if (!g_resolver) {
        return {};
    }

    return g_resolver().find(ram, image, renderer::interface_run::Category::Effects);
}

void begin() {
    // With no window open there is no recording to add to.
    if (g) {
        g->recorder.close();
    }
}

void end() {
    // With no window open there is no recording to add to.
    if (g) {
        g->recorder.close();
    }
}

void list_begin(gaddr root) {
    // Only an actual producer reset retires a buffer; empty window ticks must not do so.
    if (g && openrac_game_unseen == 0) {
        g->recorder.begin_list(root);
    }
}

void anchor(gaddr list_cursor) {
    // With no window open, or nobody to see it, there is no recording to add to.
    if (g && openrac_game_unseen == 0) {
        g->recorder.set_anchor(list_cursor);
    }
}

void world(unsigned layers) {
    // With no window open, or nobody to see it, there is no recording to add to.
    if (g && openrac_game_unseen == 0) {
        renderer::FrameCommand c;

        c.op = renderer::FrameOp::World;
        c.index = layers;
        g->recorder.push(c);
    }
}

void world_mobys() {
    // With no window open, or nobody to see it, there is no recording to add to.
    if (g && openrac_game_unseen == 0) {
        renderer::FrameCommand c;

        c.op = renderer::FrameOp::WorldMobys;
        g->recorder.push(c);
    }
}

bool mobys(std::span<const std::uint8_t> ram, gaddr list, int count) {
    // No window, or a count the command's 16 bits cannot hold.
    if (!g || count <= 0 || count > 0xFFFF) {
        return false;
    }

    // Nobody sees the picture: the game's draw is taken and dropped.
    if (openrac_game_unseen != 0) {
        return true;
    }

    mobys_drawn(ram, list, count);
    renderer::FrameCommand c;

    c.op = renderer::FrameOp::Mobys;
    // The count in bits 32-47, the list's address in the low 32.
    c.value = (static_cast<std::uint64_t>(count) & 0xFFFFu) << 32 | list;
    g->recorder.push(c);

    return true;
}

bool glyph_ink(
    std::span<const std::uint8_t> ram,
    const openrac_game_ui_image& page,
    const float cell[4],
    float ink[4]
) {
    return g_resolver && g_resolver().glyph_ink(ram, page, cell, ink);
}

bool ui_item(std::span<const std::uint8_t> ram, const openrac_game_ui_item& item) {
    // The game sends its own packets instead, or no window is open.
    if (!native()) {
        return false;
    }

    // Nobody sees the picture: the game's draw is taken and dropped.
    if (openrac_game_unseen != 0) {
        return true;
    }

    renderer::UiItem out;

    std::memcpy(out.x, item.x, sizeof(out.x));
    std::memcpy(out.y, item.y, sizeof(out.y));
    std::memcpy(out.u, item.u, sizeof(out.u));
    std::memcpy(out.v, item.v, sizeof(out.v));
    std::memcpy(out.rgba, item.rgba, sizeof(out.rgba));
    std::memcpy(out.clip, item.clip, sizeof(out.clip));
    // An item that names no screen is on the console's 512 by 448 (assumed).
    out.screen_width = item.screen_width > 0.0f ? item.screen_width : 512.0f;
    out.screen_height = item.screen_height > 0.0f ? item.screen_height : 448.0f;
    // The recorder passes flags through unchanged, so a light must never become a stencil.
    static_assert(OPENRAC_UI_ADD == renderer::kUiItemAdd);
    static_assert(OPENRAC_UI_SHAPE == renderer::kUiItemShape);
    static_assert(OPENRAC_UI_OUTSIDE == renderer::kUiItemOutside);
    static_assert(OPENRAC_UI_WHOLE == renderer::kUiItemWhole);
    out.flags = item.flags;
    out.side = item.side;
    // A place means something only for an item placed beside the picture.
    out.place = item.side != 0.0f || item.down != 0.0f ? item.place : 0u;
    std::memcpy(out.view, item.view, sizeof(out.view));
    out.down = item.down;
    out.line = item.line;

    // A host glyph page is already decoded. Keep it alive with its frame like any game page.
    if ((item.flags & OPENRAC_UI_GLYPH) && !item.image.bits) {
        const auto page = g->pictures.find(item.image.pixels);

        // The picture may be absent while a window is being recreated.
        if (page == g->pictures.end() || !page->second.image) {
            return false;
        }

        out.image = keep_image(page->second);
        // The page has colour and coverage already, so sample it as a tinted sprite.
        out.flags &= ~OPENRAC_UI_GLYPH;
    } else if ((item.flags & OPENRAC_UI_FLAT) == 0) {
        // No resolver: the item is left to the game's own packets.
        if (!g_resolver) {
            return false;
        }

        const renderer::UiImage found = g_resolver().find(ram, item.image);

        // An image that cannot be decoded leaves the item to the game.
        if (!found.image) {
            return false;
        }

        out.image = keep_image(found);
    }

    auto& items = g->recorder.open().ui_items;

    items.push_back(out);
    renderer::FrameCommand c;

    c.op = renderer::FrameOp::UiItem;
    c.index = static_cast<std::uint32_t>(items.size() - 1);
    g->recorder.push(c);

    return true;
}

bool ui_quad(const openrac_game_ui_rect& quad) {
    // The game sends its own packets instead, or no window is open.
    if (!native()) {
        return false;
    }

    // Nobody sees the picture: the game's draw is taken and dropped.
    if (openrac_game_unseen != 0) {
        return true;
    }

    auto& quads = g->recorder.open().ui_quads;

    quads.push_back(ui_quad_record(quad));
    renderer::FrameCommand c;

    c.op = renderer::FrameOp::UiQuad;
    c.index = static_cast<std::uint32_t>(quads.size() - 1);
    g->recorder.push(c);

    return true;
}

namespace {

// Records `bytes` of the game's memory at `address` as the image `image` describes.
void upload(renderer::ImageUpload image, std::span<const std::uint8_t> bytes) {
    image.data.assign(bytes.begin(), bytes.end());

    auto& uploads = g->recorder.open().uploads;
    renderer::FrameCommand c;

    uploads.push_back(std::move(image));
    c.op = renderer::FrameOp::Upload;
    c.index = static_cast<std::uint32_t>(uploads.size() - 1);
    g->recorder.push(c);
}

}  // namespace

bool texture(std::span<const std::uint8_t> ram, const openrac_frame_texture_desc& d) {
    constexpr std::uint32_t kPaletteSide = 16;  // A palette is 16 x 16 colours.
    constexpr std::size_t kPaletteBytes = std::size_t{kPaletteSide} * kPaletteSide * 4;
    constexpr unsigned kMostSide = 10;   // The console's largest texture, as a power of two.
    constexpr unsigned kBufferSide = 6;  // A buffer's width is counted in 64 texels.

    // The game sends its own packets instead, or it is no texture.
    if (!native() || d.width_log2 > kMostSide || d.height_log2 > kMostSide) {
        return false;
    }

    // Nobody sees the picture: the game's draw is taken and dropped.
    if (openrac_game_unseen != 0) {
        return true;
    }

    const std::size_t bytes = std::size_t{1} << (d.width_log2 + d.height_log2);

    // Both parts have to be whole in the game's memory.
    if (d.palette > ram.size() || ram.size() - d.palette < kPaletteBytes || d.texels > ram.size()
        || ram.size() - d.texels < bytes) {
        return false;
    }

    renderer::ImageUpload palette;

    palette.dbp = d.palette_block;
    palette.width = kPaletteSide;
    palette.height = kPaletteSide;
    upload(std::move(palette), ram.subspan(d.palette, kPaletteBytes));

    renderer::ImageUpload texels;

    texels.dbp = d.texel_block;
    texels.dbw = d.width_log2 > kBufferSide ? 1u << (d.width_log2 - kBufferSide) : 1u;
    texels.dpsm = renderer::gs::kPsmt8;
    texels.width = 1u << d.width_log2;
    texels.height = 1u << d.height_log2;
    upload(std::move(texels), ram.subspan(d.texels, bytes));

    return true;
}

bool strip(std::span<const std::uint8_t> ram, const openrac_frame_strip_desc& d) {
    // The window draws nothing, or the call is not one of the contract's.
    if (!native() || !g_resolver || !whole_strip(d)) {
        return false;
    }

    // Nobody sees the picture: the game's draw is taken and dropped.
    if (openrac_game_unseen != 0) {
        return true;
    }

    const bool untextured = (d.material.flags & OPENRAC_MATERIAL_UNTEXTURED) != 0;
    const bool on_screen = (d.flags & OPENRAC_STRIP_SCREEN) != 0;
    const std::optional<renderer::EffectState> state = effect_state(d.material);

    // A material the native effects cannot draw stays with the game.
    if (!state) {
        return false;
    }

    renderer::StripRecord out = strip_record(d, *state);

    // A textured strip needs its image decoded; a frame copy samples the picture instead.
    if (!untextured && !out.frame_copy) {
        const renderer::UiImage found = effect_image(ram, d.image);

        // The name of a snapshot has no pixels here: the renderer keeps them.
        if (!found.image && on_screen && d.image.bits == 0) {
            out.snapshot = d.image.pixels;
        } else if (!found.image) {
            // An image that cannot be decoded leaves the strip to the game.
            return false;
        } else {
            out.image = keep_image(found);
        }
    }

    auto& recording = g->recorder.open();

    out.first = static_cast<std::uint32_t>(recording.strip_vertices.size());
    out.count = d.count;
    out.follow = g_follow;
    add_strip_vertices(d, recording.strip_vertices);
    add_strip_previous(d, recording);
    add_picture_slide(d, out.first, recording);
    recording.strips.push_back(out);
    renderer::FrameCommand c;

    c.op = on_screen ? renderer::FrameOp::ScreenStrip : renderer::FrameOp::Strip;
    c.value = g->recorder.view_open() ? d.owner : 0;
    c.index = static_cast<std::uint32_t>(recording.strips.size() - 1);
    g->recorder.push(c);

    return true;
}

void strips_follow(const openrac_frame_follow_desc* follow) {
    g_follow = follow != nullptr ? camera_strips(*follow) : nullptr;
}

bool drawing() {
    return native();
}

void fill(const float* rect, std::uint32_t rgba, int blend) {
    // With no window open there is no recording to add to.
    if (!g) {
        return;
    }

    renderer::FrameCommand c;

    c.op = renderer::FrameOp::Fill;
    set_rect(c, rect);
    c.rgba = rgba;
    c.blend = blend_mode(blend);
    c.wide = (blend & OPENRAC_PICTURE_WHOLE) != 0 || rect == nullptr;
    g->recorder.push(c);
}

// The C contract's channel bits are the native ones, so `writes` passes through unchanged.
static_assert(
    OPENRAC_WRITE_RED == renderer::kWriteRed && OPENRAC_WRITE_GREEN == renderer::kWriteGreen
    && OPENRAC_WRITE_BLUE == renderer::kWriteBlue && OPENRAC_WRITE_ALPHA == renderer::kWriteAlpha
    && OPENRAC_WRITE_COLOUR == renderer::kWriteColour
);

// NOLINTNEXTLINE(readability-function-size): seven parameters, frontend.h's signature, kept for game_host.cpp in this pass
bool fill_depth(
    const float* rect,
    std::uint32_t rgba,
    int blend,
    std::uint32_t depth,
    int depth_bits,
    int depth_test,
    unsigned writes
) {
    // The game sends its own packets instead, as for the 2D layer's quads.
    if (!native()) {
        return false;
    }

    const std::optional<renderer::DepthCompare> compare = depth_compare(depth_test);

    // A depth test the contract does not name is refused.
    if (!compare) {
        return false;
    }

    // The low byte names the blend; OPENRAC_PICTURE_WHOLE is above it.
    const int mode = blend & 0xFF;

    // An unknown blend or write bit would otherwise draw as something the producer did not ask for.
    if (mode > static_cast<int>(renderer::BlendMode::Multiply)
        || (writes & ~(OPENRAC_WRITE_COLOUR | OPENRAC_WRITE_DEPTH)) != 0) {
        return false;
    }

    const auto c = renderer::depth_fill_command(
        rect,
        rgba,
        blend_mode(blend),
        (blend & OPENRAC_PICTURE_WHOLE) != 0 || rect == nullptr,
        depth,
        depth_bits,
        *compare,
        (writes & OPENRAC_WRITE_DEPTH) != 0,
        static_cast<std::uint8_t>(writes & OPENRAC_WRITE_COLOUR)
    );

    // A bit count or depth the buffer cannot hold leaves the rectangle to the caller.
    if (!c) {
        return false;
    }

    g->recorder.push(*c);

    return true;
}

void clear(std::uint32_t rgba, int what) {
    // No window, or a clear of nothing.
    if (!g || (what & (OPENRAC_CLEAR_COLOUR | OPENRAC_CLEAR_DEPTH)) == 0) {
        return;
    }

    renderer::FrameCommand c;

    c.op = renderer::FrameOp::Clear;
    c.rgba = rgba;
    // The two clear bits, colour and depth.
    c.clear = static_cast<std::uint8_t>(what & 3);
    c.wide = true;
    g->recorder.push(c);
}

void picture(std::uint32_t id, const float* rect, std::uint32_t rgba, int blend) {
    // With no window open there is no recording to add to.
    if (!g) {
        return;
    }

    renderer::FrameCommand c;

    c.op = renderer::FrameOp::Picture;
    c.index = id;

    // Pixels the host gave the picture go with the recording; otherwise it is a snapshot the back
    // end holds by id.
    if (const auto found = g->pictures.find(id); found != g->pictures.end()) {
        c.value = keep_image(found->second) + 1ull;
    }

    set_rect(c, rect);
    c.rgba = rgba;
    c.blend = blend_mode(blend);
    c.wide = (blend & OPENRAC_PICTURE_WHOLE) != 0;
    g->recorder.push(c);
}

void picture_image(
    std::span<const std::uint8_t> ram,
    const openrac_game_ui_image& image,
    const float* rect,
    std::uint32_t rgba,
    int blend
) {
    // No window, or nothing to decode the image with.
    if (!g || !g_resolver) {
        return;
    }

    const renderer::UiImage found = g_resolver().find(ram, image);

    // An image that cannot be decoded draws nothing.
    if (!found.image) {
        return;
    }

    renderer::FrameCommand c;

    c.op = renderer::FrameOp::Picture;
    c.index = renderer::kImagePicture;
    c.value = keep_image(found) + 1ull;
    set_rect(c, rect);
    c.rgba = rgba;
    c.blend = blend_mode(blend);
    c.wide = (blend & OPENRAC_PICTURE_WHOLE) != 0;
    g->recorder.push(c);
}

void picture_set(std::uint32_t id, const std::uint8_t* rgba, int width, int height) {
    // No window, no pixels, or an empty picture.
    if (!g || rgba == nullptr || width <= 0 || height <= 0) {
        return;
    }

    auto pixels = std::make_shared<renderer::Rgba8Image>(width, height);

    std::memcpy(pixels->pixels.data(), rgba, pixels->pixels.size());
    // The content and the id name it, so that the pool's texture follows the pixels.
    const std::uint64_t hash = renderer::hash_bytes(pixels->pixels.data(), pixels->pixels.size())
                               ^ (static_cast<std::uint64_t>(id) << 32);

    g->pictures[id] =
        {.hash = hash, .image = std::move(pixels), .indexed = nullptr, .passing = true};
}

void snapshot(std::uint32_t id) {
    // With no window open there is no recording to add to.
    if (g) {
        renderer::FrameCommand c;

        c.op = renderer::FrameOp::Snapshot;
        c.index = id;
        g->pictures.erase(id);
        g->recorder.push(c);
    }
}

void previous(std::uint32_t id, std::uint32_t run) {
    // With no window open there is no recording to add to.
    if (g) {
        renderer::FrameCommand c;

        c.op = renderer::FrameOp::Previous;
        c.index = id;
        c.value = run;
        g->recorder.push(c);
    }
}

void zoom(const float part[4], std::uint32_t rgba) {
    // With no window open there is no recording to add to.
    if (!g) {
        return;
    }

    snapshot(renderer::kZoomPicture);
    renderer::FrameCommand c;

    c.op = renderer::FrameOp::Picture;
    c.index = renderer::kZoomPicture;
    std::copy(part, part + 4, c.part.begin());
    c.rgba = rgba;
    c.blend = renderer::BlendMode::MixByTarget;
    c.wide = true;
    g->recorder.push(c);
}

void target_begin(std::uint32_t id, int width, int height, std::uint32_t block) {
    // Ids below kRecordedTargets are the renderer's own targets; with no window, no recording.
    if (g && id >= renderer::kRecordedTargets) {
        renderer::FrameCommand c;

        c.op = renderer::FrameOp::TargetBegin;
        c.index = id;
        c.block = block;
        // The command holds each side in 16 bits.
        c.width = static_cast<std::uint16_t>(std::clamp(width, 1, 0xFFFF));
        c.height = static_cast<std::uint16_t>(std::clamp(height, 1, 0xFFFF));
        g->recorder.push(c);
    }
}

void target_end() {
    // With no window open there is no recording to add to.
    if (g) {
        renderer::FrameCommand c;

        c.op = renderer::FrameOp::TargetEnd;
        g->recorder.push(c);
    }
}

void water_motion(const openrac_frame_water_motion_desc& motion) {
    // With no window open there is no recording to add to.
    if (g) {
        renderer::FrameRecording& recording = g->recorder.open();
        renderer::WaterMotion record;

        record.amplitude = motion.amplitude;
        record.phase = motion.phase;
        std::copy(std::begin(motion.offsets), std::end(motion.offsets), record.offsets.begin());
        recording.water_motions.push_back(record);
        placement(
            renderer::FrameOp::WaterMotion,
            static_cast<std::uint32_t>(recording.water_motions.size() - 1),
            0
        );
    }
}

void placement(renderer::FrameOp op, std::uint32_t index, std::uint64_t value) {
    // With no window open there is no recording to add to.
    if (g) {
        renderer::FrameCommand c;

        c.op = op;
        c.index = index;
        c.value = value;
        g->recorder.push(c);
    }
}

void screen(float width, float height) {
    // With no window open there is no recording to add to.
    if (g) {
        g->recorder.set_screen(width, height);
    }
}

void view_begin(int view, const openrac_frame_viewport& rect) {
    // No window, a view the contract does not have, or an empty or reversed rectangle.
    if (!g || view < 0 || view >= OPENRAC_FRAME_VIEWS || !(rect.x1 > rect.x0)
        || !(rect.y1 > rect.y0)) {
        return;
    }

    g->recorder.view_begin(static_cast<std::uint32_t>(view), {rect.x0, rect.y0, rect.x1, rect.y1});
}

void view_camera(std::span<const std::uint8_t> ram) {
    // No window, no view open, or no profile to read the game's camera with.
    if (!g || !g->recorder.view_open() || g->render.profile == nullptr) {
        return;
    }

    // The world of the open view is drawn now: the camera the game holds is the view's.
    const host::GameState state = g->render.profile->read_state(ram, openrac_game_loaded_level());
    renderer::FrameViewCamera camera;

    camera.position = state.camera_position;
    camera.forward = state.forward;
    camera.left = state.left;
    camera.up = state.up;
    camera.tan_half_fov_x = state.tan_half_fov_x;
    camera.tan_half_fov_y = state.tan_half_fov_y;
    g->recorder.view_camera(camera);
    // The state MobyProc tests this view's mobys from (pose_mobys): the first, as the camera.
    const auto& views = g->recorder.open().views;

    // Only the view's first camera is kept, and only for a view the frame has room for.
    if (!views.empty() && views.back().view < renderer::kFrameViews
        && !g->view_states[views.back().view]) {
        g->view_states[views.back().view] = state;
    }
}

void view_layers(unsigned layers) {
    // With no window open there is no recording to add to.
    if (g) {
        g->recorder.view_layers(layers);
    }
}

void view_end() {
    // With no window open there is no recording to add to.
    if (g) {
        g->recorder.view_end();
    }
}

void mute(bool on) {
    // With no window open there is no recording to leave out of.
    if (g) {
        g->recorder.mute(on);
    }
}

void scissor(const float* rect) {
    // With no window open there is no recording to add to.
    if (g) {
        renderer::FrameCommand c;

        c.op = renderer::FrameOp::Scissor;
        set_rect(c, rect);
        g->recorder.push(c);
    }
}

void world_glow(std::uint32_t strength) {
    // Added by a byte of the GS's own (FIX).
    if (g) {
        g->recorder.set_world_glow(std::min(strength, 0xFFu));
    }
}

// Records supported effects with bounded parameters before the renderer consumes the recording.
void screen_effect(std::span<const std::uint8_t> ram, const openrac_screen_effect& effect) {
    if (!g) {
        return;
    }

    renderer::ScreenEffect e;

    if (effect.kind == OPENRAC_SCREEN_GLOW) {
        e.kind = renderer::ScreenEffectKind::Glow;
    } else if (effect.kind == OPENRAC_SCREEN_SOFTEN) {
        e.kind = renderer::ScreenEffectKind::Soften;
    } else if (effect.kind == OPENRAC_SCREEN_ATMOSPHERE && effect.atmosphere) {
        const auto& a = *effect.atmosphere;
        auto layer = std::make_shared<renderer::Atmosphere>();

        layer->distance_tint = a.distance_tint;
        layer->distance_add = a.distance_add != 0;
        layer->fixed_tint = a.fixed_tint;
        layer->fixed_add = a.fixed_add != 0;

        if (a.view_height > 0.0f && a.view_height <= 1.0f) {
            layer->view_height = a.view_height;
        }

        layer->monochrome = a.monochrome;

        if (a.veil.pixels) {
            layer->veil = effect_image(ram, a.veil).image;
            layer->veil_add = a.veil_add != 0;
            layer->veil_uses_alpha = a.veil_uses_alpha != 0;

            for (std::size_t i = 0; i < layer->uv.size(); ++i) {
                std::copy_n(a.uv[i], layer->uv[i].size(), layer->uv[i].begin());
                layer->colour[i] = a.colour[i];
            }
        }

        if (!layer->veil && !layer->monochrome && !layer->distance_tint && !layer->fixed_tint) {
            return;
        }

        e.kind = renderer::ScreenEffectKind::Atmosphere;
        e.atmosphere = std::move(layer);
    } else {
        return;
    }

    e.tint = effect.tint;
    // Bounded: a threshold of a byte, a strength up to 0x100 (one), up to 2 extra glow steps.
    e.threshold = std::min(effect.threshold, 0xFFu);
    e.strength = std::min(effect.strength, 0x100u);
    const unsigned max_blur = effect.kind == OPENRAC_SCREEN_ATMOSPHERE ? 3u : 2u;

    e.blur = static_cast<std::uint8_t>(std::min(effect.blur, max_blur));

    // Without two usable planes the game's depth says nothing: the whole frame is blurred alike.
    if (effect.near_plane > 0.0f && std::isfinite(effect.far_plane)
        && effect.far_plane > effect.near_plane) {
        e.depth = std::min(effect.depth, 0xFFFFFFu);
        e.near_plane = effect.near_plane;
        e.far_plane = effect.far_plane;
    }

    g->recorder.push_screen_effect(e);
}

}  // namespace openrac::frontend::recorder
