// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Deadlocked's HUD at 4:3, 16:9, 21:9 and 32:9, whole and in split screens, with no disc and no
// window: each group of the interface is drawn as the game draws it (a box, its text word by word,
// its icons) through host/hud.c, the shared 2D layer and the 2D painter, and the places of its parts
// in the window are compared with those at 4:3. A group must move as one: no part of it may come
// nearer to another or go further from it, no word may leave its box, and only what belongs to a
// corner may leave the middle.
//
// The places are those of the interface's layouts and set-ups in parts of the screen (hud.c). The
// longest text with a button in it of each language is given by its lines' widths in pixels, measured
// with the game's glyphs and broken where the game breaks them, at the help box's 0.4 of the screen.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "openrac/frame.h"
#include "openrac/game_host.h"
#include "openrac/guest.h"
#include "openrac/ui.h"
#include "polaris/features/direct/ui_painter.h"
#include "tests/check.h"

extern "C" {
#include "game/rac4-ntsc/host/draw_state.h"
#include "game/rac4-ntsc/host/views.h"
}

using namespace openrac::renderer;

namespace {

// The game's screen, in its pixels.
constexpr float kWidth = 512.0f;
constexpr float kHeight = 416.0f;

// Where the test lays out the interface's page in the game's memory.
constexpr gaddr kManager = 0x002F0100u;
constexpr gaddr kPagePlace = 0x002F0000u;
constexpr gaddr kPage = 0x00300000u;
constexpr gaddr kRoots = 0x00320000u;  // One a slot.
constexpr gaddr kRootBytes = 0x100u;
constexpr gaddr kPart = 0x00311000u;
constexpr gaddr kPartBytes = 0x100u;
constexpr gaddr kLayouts = 0x002F0200u;

// Memory hud.c reads (its own comments say what each is).
constexpr gaddr kPages = 0x0022203Cu;
constexpr gaddr kSplit = 0x0021EDC8u;
constexpr gaddr kMaps = 0x00308B80u;

constexpr int kShared = 4;  // The page over all views.

struct Rect {
    float x0, y0, x1, y1;
};

// A part of a group: an element of the interface with its quads, of which the first may be the box
// that must hold the rest.
struct Part {
    float x = 0.5f;  // The element's own place, in parts of the screen.
    std::vector<Rect> quads;
    bool cut = false;  // Drawn in its box's own scissor, as a group that cuts its children is.
    int slot = -1;     // Its slot, when it is not the group's own.
};

struct Group {
    std::string name;
    int slot;
    int player;    // Whose page it is on.
    float toward;  // Where it must go: -1 left, 0 nowhere, 1 right.
    std::vector<Part> parts;
    bool boxed = false;  // The first quad of the first part holds every other one.
    float map_open = 0.0f;
};

// The memory, the group being drawn and what the recorder got: the C callbacks have no context.
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables)
std::vector<std::uint8_t> g_memory(0x02000000);
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables)
const Group* g_group = nullptr;
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables)
FrameRecording g_frame;
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables)
std::vector<FrameSplice> g_splices;
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables)
float g_wider = 1.0f;
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables)
bool g_edges = true;
bool g_online = false;  // Co-op online: several heroes, one view a player.

int slot_of(const Part& part) {
    return part.slot >= 0 ? part.slot : g_group->slot;
}

void command(const FrameCommand& c) {
    g_splices.push_back({0, static_cast<std::uint32_t>(g_frame.commands.size())});
    g_frame.commands.push_back(c);
}

Rect box(float x, float y, float w, float h) {
    return {
        (x - w / 2) * kWidth, (y - h / 2) * kHeight, (x + w / 2) * kWidth, (y + h / 2) * kHeight
    };
}

enum class Align {
    Left,
    Middle,
    Right
};

// Words of a text in lines, none of which touch: `lines` gives each line's width in parts of the
// box's, `icon` puts a square button picture after the first word.
std::vector<Rect> words(const Rect& in, const std::vector<float>& lines, Align align, bool icon) {
    constexpr float kWord = 26.0f;
    constexpr float kGap = 6.0f;
    constexpr float kMargin = 11.5f;  // The box is 0.045 wider than its text.
    const float room = in.x1 - in.x0 - 2 * kMargin;
    const float step = (in.y1 - in.y0) / static_cast<float>(lines.size());
    std::vector<Rect> out;

    for (std::size_t line = 0; line < lines.size(); ++line) {
        const float width = std::max(room * lines[line], 4.0f);

        const float start = align == Align::Left    ? in.x0 + kMargin
                            : align == Align::Right ? in.x1 - kMargin - width
                                                    : (in.x0 + in.x1 - width) / 2;
        const float y = in.y0 + step * (static_cast<float>(line) + 0.5f);

        for (float at = 0.0f; at < width; at += kWord + kGap) {
            const float end = std::min(at + kWord, width);
            const bool picture = icon && line == 0 && at > 0.0f && at < 2 * kWord;
            const float half = picture ? step * 0.45f : step * 0.3f;

            out.push_back({start + at, y - half, start + end, y + half});
        }
    }

    return out;
}

// A message as the game builds it, in two slots: the box that opens is in the frames' (0x13), the
// text in the messages' (0x16). Nothing the text overlaps is drawn with it.
Group message(
    const std::string& name,
    float x,
    float y,
    float w,
    float h,
    std::vector<float> lines,
    Align align,
    bool icon,
    int player = 0
) {
    const Rect in = box(x, y, w, h);

    return {
        name,
        0x16,
        player,
        0.0f,
        {{0.5f, {in}, false, 0x13}, {x, words(in, lines, align, icon)}},
        true
    };
}

// The help box's text is at most this wide, in pixels.
constexpr float kHelpWidth = 0.4f * kWidth;

// The lines of the longest text with a button in it, by language, the same on both discs.
const std::vector<std::pair<std::string, std::vector<float>>>& longest_texts() {
    static const std::vector<std::pair<std::string, std::vector<float>>> kLongest = {
        {"English", {108, 201, 181, 188, 177, 157, 196, 202, 165, 182, 189, 183, 175, 193, 94}},
        {"French",
         {117, 187, 155, 190, 195, 174, 94, 165, 172, 130, 196, 197, 187, 161, 182, 204, 176, 43}},
        {"German", {193, 201, 188, 66, 138, 155, 186, 166, 195, 201,
                    145, 164, 182, 79, 193, 203, 147, 159, 139, 182}},
        {"Spanish",
         {170, 112, 201, 201, 127, 159, 202, 152, 156, 181, 193, 169, 196, 168, 186, 198, 135, 68}},
        {"Italian",
         {191, 199, 132, 200, 188, 175, 184, 154, 184, 160, 192, 204, 200, 157, 168, 186, 140, 87}},
    };

    return kLongest;
}

std::vector<Group> groups(int split) {
    std::vector<Group> all;

    // Every language's longest, in the help's box and the page over all views'.
    for (const auto& [language, widths] : longest_texts()) {
        std::vector<float> lines;

        for (const float width : widths) {
            lines.push_back(width / kHelpWidth);
        }

        for (const Align align : {Align::Left, Align::Middle, Align::Right}) {
            for (const int page : {0, kShared}) {
                all.push_back(message(
                    "help: " + language + ", align " + std::to_string(static_cast<int>(align)),
                    0.5f,
                    0.5f,
                    0.445f,
                    0.04f * static_cast<float>(lines.size()),
                    lines,
                    align,
                    true,
                    page
                ));
            }
        }
    }

    const std::vector<std::pair<std::string, std::vector<float>>> texts = {
        {"one word", {0.1f}},
        {"one line", {1.0f}},
        {"two lines", {1.0f, 0.55f}},
        {"the longest", {1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f}},
    };

    // Every kind of text in a box, of every length, on both pages the messages have.
    for (const auto& [length, lines] : texts) {
        for (const Align align : {Align::Left, Align::Middle, Align::Right}) {
            for (const bool icon : {false, true}) {
                const std::string kind = length + (icon ? ", icon" : "") + ", align "
                                         + std::to_string(static_cast<int>(align));
                const float high = 0.05f * static_cast<float>(lines.size()) + 0.03f;

                all.push_back(
                    message("help: " + kind, 0.5f, 0.3f, 0.406f, high, lines, align, icon)
                );
                all.push_back(
                    message("prompt: " + kind, 0.5f, 0.75f, 0.4f, high, lines, align, icon)
                );
                all.push_back(message(
                    "subtitle: " + kind, 0.5f, 0.85f, 0.8f, high, lines, align, icon, kShared
                ));
                all.push_back(
                    message("quarter: " + kind, 0.25f, 0.15f, 0.25f, high, lines, align, icon)
                );

                // The pages, results, vendor and the port's unnamed slots: a box and its text.
                for (const int slot : {0x00, 0x0D, 0x0F, 0x11, 0x17, 0x22}) {
                    const Rect page = box(0.5f, 0.5f, 0.86f, 0.7f);
                    std::vector<Rect> quads = words(page, lines, align, icon);

                    quads.insert(quads.begin(), page);
                    all.push_back(
                        {"slot " + std::to_string(slot) + ": " + kind,
                         slot,
                         0,
                         0.0f,
                         {{0.5f, quads}},
                         true}
                    );
                }
            }
        }
    }

    // The score's lines at the right edge: three texts, whose middles do not agree.
    const std::vector<Rect> label = {box(0.93f, 0.67f, 0.08f, 0.04f)};

    const std::vector<Rect> count =
        {box(0.90f, 0.71f, 0.04f, 0.05f), box(0.96f, 0.71f, 0.03f, 0.05f)};

    all.push_back({"score", 0x16, 0, 1.0f, {{0.97f, label}, {0.97f, count}, {1.07f, label}}});
    // The speakers' icons of the page over all views, down its left.
    all.push_back(
        {"speakers",
         0x16,
         kShared,
         -1.0f,
         {{0.055f, {box(0.055f, 0.34f, 0.05f, 0.05f)}},
          {0.055f, {box(0.055f, 0.40f, 0.05f, 0.05f)}}}}
    );

    // The bolts: the count's digits left of the bolt's picture, and its multiplier.
    all.push_back(
        {"bolts",
         0x05,
         0,
         1.0f,
         {{0.5f,
           {box(0.936f, 0.081f, 0.074f, 0.089f),
            box(0.72f, 0.075f, 0.03f, 0.04f),
            box(0.78f, 0.075f, 0.1f, 0.04f),
            box(0.86f, 0.075f, 0.03f, 0.04f),
            box(0.955f, 0.113f, 0.04f, 0.03f)}}}}
    );
    // The arena's round, its pips reaching towards the middle, and the vehicle's.
    all.push_back(
        {"arena",
         0x05,
         split == 0 ? kShared : 0,
         1.0f,
         {{0.5f,
           {box(0.938f, 0.082f, 0.074f, 0.082f),
            box(0.869f, 0.089f, 0.043f, 0.053f),
            box(0.818f, 0.089f, 0.043f, 0.053f),
            box(0.6f, 0.089f, 0.043f, 0.053f)}}}}
    );
    all.push_back(
        {"meter",
         0x0A,
         split == 0 ? kShared : 0,
         1.0f,
         {{0.5f, {box(0.915f, 0.704f, 0.115f, 0.135f), box(0.938f, 0.423f, 0.047f, 0.418f)}}}}
    );
    all.push_back(
        {"directional pad",
         0x06,
         0,
         -1.0f,
         {{0.5f,
           {box(0.125f, 0.916f, 0.066f, 0.077f),
            box(0.189f, 0.84f, 0.066f, 0.079f),
            box(0.062f, 0.84f, 0.064f, 0.079f),
            box(0.128f, 0.74f, 0.2f, 0.03f)}}}}
    );
    // The weapon in hand with its two counts, and the quick select under it with the name beside it,
    // which on its own reaches past the middle third.
    all.push_back(
        {"weapon and quick select",
         0x0B,
         0,
         -1.0f,
         {{0.5f,
           {box(0.061f, 0.083f, 0.074f, 0.094f),
            box(0.105f, 0.094f, 0.04f, 0.04f),
            box(0.141f, 0.087f, 0.04f, 0.03f),
            box(0.137f, 0.304f, 0.223f, 0.281f),
            box(0.42f, 0.207f, 0.3f, 0.04f)}}}}
    );
    // Health stays in the middle except in a match's quarters, where it is on the right.
    all.push_back(
        {"health",
         0x08,
         0,
         split >= 2 ? 1.0f : 0.0f,
         {{0.5f,
           {box(0.318f, 0.084f, 0.03f, 0.03f),
            box(0.432f, 0.094f, 0.234f, 0.029f),
            box(0.662f, 0.103f, 0.04f, 0.03f),
            box(0.375f, 0.055f, 0.05f, 0.03f)}}}}
    );

    // The radar with its marks, half open and open, cut to its own frame.
    for (const float open : {0.0f, 0.5f, 1.0f}) {
        const Part map{
            0.5f,
            {box(0.893f - 0.27f * open,
                 0.876f - 0.3f * open,
                 0.145f + 0.5f * open,
                 0.175f + 0.5f * open),
             box(0.88f - 0.3f * open, 0.87f, 0.03f, 0.03f)},
            true
        };

        all.push_back({"radar", 0x07, 0, 1.0f - open, {map}, false, open});
    }

    // Between the views of a split screen the counters and the meter are bars across.
    if (split != 0) {
        const Part bars{
            0.5f,
            {box(0.129f, 0.5f, 0.277f, 0.053f),
             box(0.5f, 0.5f, 0.465f, 0.053f),
             box(0.871f, 0.5f, 0.277f, 0.053f),
             box(0.045f, 0.514f, 0.03f, 0.04f)}
        };

        all.push_back({"counters between the views", 0x05, kShared, 0.0f, {bars}});
        all.push_back({"meter between the views", 0x0A, kShared, 0.0f, {bars}});
    }

    return all;
}

}  // namespace

extern "C" {

std::uint8_t* openrac_guest_base = nullptr;
std::uint32_t openrac_guest_ram_size = 0x02000000u;
gaddr openrac_relocate_low = 0, openrac_relocate_high = 0;
gaddr openrac_guest_sp = 0x01F00000u;

gaddr openrac_relocate_data(gaddr address) {
    return address;
}

// The way out on each side, as the front end works it out (openrac_game_hud_side).
int openrac_game_hud_side(void) {
    return g_edges && g_wider > 1.0f ? static_cast<int>(256.0f * (g_wider - 1.0f)) : 0;
}

float openrac_game_picture_wider(void) {
    return g_wider;
}

void rac4_screen_size(int* width, int* height) {
    *width = static_cast<int>(kWidth);
    *height = static_cast<int>(kHeight);
}

void rac4_view_interface(int) {}

void rac4_view_lines(int) {}

// The game's layouts, without the port's side-by-side option (rac4_views_test.c).
int rac4_views_beside(void) {
    return 0;
}

int rac4_beside_hud(rac4_hud_beside*) {
    return 0;
}

int rac4_coop_on(void) {
    return g_online ? 1 : 0;
}

int func_00497810(unsigned player) {
    const auto split = GREF(std::int32_t, kSplit);

    if (player > static_cast<unsigned>(split)) {
        return player == kShared ? 0 : -1;
    }

    return split == 0 ? 2 : split == 1 ? 3 : 4;
}

void openrac_frame_wide(int) {}

void rac4_wide_holds(int on) {
    openrac_frame_wide(on);
}

void openrac_frame_screen(float, float) {}

// The four quarters and the two halves, as the game's table has them: left, right, top, bottom.
// No page of an online match is up (host/mp_hud.c).
int rac4_match_hud_covered(int) {
    return 0;
}

// The rows the console's letterbox bars would cover (letterbox.c).
float rac4_letterbox_open(void) {
    return 52.0f;
}

// The mission's title, drawn out by the 2D routines (ui2d.c): the last one asked for.
rac4_spread g_spread;

void rac4_spread_set(const rac4_spread* spread) {
    if (spread != nullptr) {
        g_spread = *spread;
    }
}

int func_00448A68(int player) {
    const int split = GREF(std::int32_t, kSplit);

    return player == kShared || split == 0 ? 0 : split == 1 ? 1 + player : 3 + player;
}

gaddr func_00448A20(int layout) {
    static const float kPlaces[7][4] = {
        {0, 1, 0, 1},
        {0, 1, 0, 0.5f},
        {0, 1, 0.5f, 1},
        {0, 0.5f, 0, 0.5f},
        {0, 0.5f, 0.5f, 1},
        {0.5f, 1, 0.5f, 1},
        {0.5f, 1, 0, 0.5f},
    };

    std::memcpy(G(kLayouts), kPlaces[layout], sizeof kPlaces[layout]);

    return kLayouts;
}

void openrac_frame_scissor(const float* rect) {
    FrameCommand c;

    c.op = FrameOp::Scissor;
    c.whole = rect == nullptr;
    c.screen_width = kWidth;
    c.screen_height = kHeight;

    if (rect != nullptr) {
        std::copy(rect, rect + 4, std::begin(c.rect));
    }

    command(c);
}

// The recorder's item, as frontend/recorder.cpp makes it.
int openrac_frame_ui_item(const openrac_game_ui_item* item) {
    UiItem out;
    FrameCommand c;

    std::copy(std::begin(item->x), std::end(item->x), out.x);
    std::copy(std::begin(item->y), std::end(item->y), out.y);
    std::copy(std::begin(item->clip), std::end(item->clip), out.clip);
    std::copy(std::begin(item->view), std::end(item->view), out.view);
    out.screen_width = item->screen_width;
    out.screen_height = item->screen_height;
    // A picture, as the game's glyphs, icons and frames are.
    out.flags = item->flags & ~kUiItemFlat;
    out.side = item->side;
    out.down = item->down;
    out.place = item->side != 0.0f || item->down != 0.0f ? item->place : 0u;
    c.op = FrameOp::UiItem;
    c.index = static_cast<std::uint32_t>(g_frame.ui_items.size());
    g_frame.ui_items.push_back(out);
    command(c);

    return 1;
}

void func_005002A8(gaddr page);
void func_0050C2B0(gaddr element, gaddr rect, int arg, float opacity);
void func_L00_005940A0(void);

void func_L00_005940A0__game(void) {}

// The game's draw of an element: the slot's root draws its parts, a part its quads.
void func_0050C2B0__game(gaddr element, gaddr, int, float opacity) {
    if (element >= kRoots) {
        const int slot = static_cast<int>((element - kRoots) / kRootBytes);

        for (std::size_t i = 0; i < g_group->parts.size(); ++i) {
            if (slot_of(g_group->parts[i]) == slot) {
                func_0050C2B0(kPart + kPartBytes * static_cast<gaddr>(i), 0, 0, opacity);
            }
        }

        return;
    }

    // In a view the game lays its page out in the view's part of the screen.
    const int player = GREF(std::int32_t, kManager + 0x14u);
    const gaddr place = func_00448A20(func_00448A68(player));
    const float left = GREF(float, place) * kWidth, top = GREF(float, place + 8) * kHeight;
    const float across = GREF(float, place + 4) - GREF(float, place);
    const float down = GREF(float, place + 12) - GREF(float, place + 8);
    const Part& part = g_group->parts[(element - kPart) / kPartBytes];
    const std::uint32_t white[4] = {~0u, ~0u, ~0u, ~0u};

    const auto put = [&](const Rect& q, float (&r)[4]) {
        r[0] = left + q.x0 * across;
        r[1] = top + q.y0 * down;
        r[2] = left + q.x1 * across;
        r[3] = top + q.y1 * down;
    };
    float r[4];

    // A group that cuts its children does so to its own rectangle.
    if (part.cut) {
        put(part.quads.front(), r);
        openrac_ui_scissor(r);
    }

    for (const Rect& q : part.quads) {
        put(q, r);
        openrac_ui_draw_rect(nullptr, r, nullptr, white, OPENRAC_UI_FLAT);
    }

    if (part.cut) {
        openrac_ui_scissor(nullptr);
    }
}

void func_005002A8__game(gaddr page) {
    for (gaddr slot = 0; slot < 0x23; ++slot) {
        const gaddr element = GREF(gaddr, GREF(gaddr, page) + 0x58u + 4u * slot);

        if (element != 0) {
            func_0050C2B0(element, 0, 0, 1.0f);
        }
    }
}

}  // extern "C"

namespace {

void game_screen(float* width, float* height) {
    *width = kWidth;
    *height = kHeight;
}

// A picture of one white pixel.
UiImage dot() {
    auto image = std::make_shared<Rgba8Image>();

    image->width = 1;
    image->height = 1;
    image->pixels.assign(4, 0x80);

    return {.hash = 1, .image = image, .indexed = nullptr};
}

// Draws the group and returns where each quad's left and right edges come, in the game's pixels.
std::vector<Rect> drawn(const Group& group, int split, float wider, bool edges) {
    g_group = &group;
    g_wider = wider;
    g_edges = edges;
    g_frame = {};
    g_frame.images.push_back(dot());
    g_splices.clear();

    std::memset(G(kPage), 0, 0x200);
    GREF(gaddr, kPages) = kManager;
    GREF(std::int32_t, kManager + 0x14u) = group.player;
    GREF(std::int32_t, kSplit) = split;
    GREF(gaddr, kPagePlace) = kPage;
    GREF(float, kMaps + 0x10u) = group.map_open;

    for (std::size_t i = 0; i < group.parts.size(); ++i) {
        const gaddr slot = static_cast<gaddr>(slot_of(group.parts[i]));
        const gaddr root = kRoots + kRootBytes * slot;

        GREF(gaddr, kPage + 0x58u + 4u * slot) = root;
        GREF(float, root + 0x14u) = 0.5f;
        GREF(float, kPart + kPartBytes * static_cast<gaddr>(i) + 0x14u) = group.parts[i].x;
    }

    func_005002A8(kPagePlace);

    TexturePool textures;
    UiPainter painter(textures);
    std::vector<Rect> out;

    painter.run(g_frame, g_splices);

    const auto& v = painter.vertices();

    // Two triangles a quad.
    for (std::size_t i = 0; i + 6 <= v.size(); i += 6) {
        Rect r{1e9f, 1e9f, -1e9f, -1e9f};

        for (std::size_t k = i; k < i + 6; ++k) {
            const float x = (v[k].x + 1.0f) * kWidth / 2, y = (1.0f - v[k].y) * kHeight / 2;

            r = {std::min(r.x0, x), std::min(r.y0, y), std::max(r.x1, x), std::max(r.y1, y)};
        }

        out.push_back(r);
    }

    return out;
}

bool near(float a, float b) {
    return std::abs(a - b) < 0.05f;
}

std::string shape(const Rect& r) {
    return std::to_string(r.x0) + ".." + std::to_string(r.x1) + ", " + std::to_string(r.y0) + ".."
           + std::to_string(r.y1);
}

// One group in one window: every quad moved by the same way, the right one, and in its box.
bool holds(const Group& group, int split, float wider, bool edges) {
    const std::vector<Rect> before = drawn(group, split, 1.0f, edges);
    const std::vector<Rect> after = drawn(group, split, wider, edges);
    const bool viewed = split != 0 && group.player != kShared;
    const gaddr place = func_00448A20(func_00448A68(group.player));
    const float left = GREF(float, place), right = GREF(float, place + 4u);
    const float side = edges ? static_cast<float>(static_cast<int>(256.0f * (wider - 1.0f))) : 0.0f;
    // A view's middle goes out as the picture grows, and the way out in it is its share.
    const float middle = viewed ? ((left + right) / 2 - 0.5f) * kWidth * (wider - 1.0f) : 0.0f;
    const float expected = middle + group.toward * side * (viewed ? right - left : 1.0f);
    std::string fault;

    if (before.empty() || before.size() != after.size()) {
        fault = "lost a part";
    }

    for (std::size_t i = 0; fault.empty() && i < after.size(); ++i) {
        const float moved = after[i].x0 - before[i].x0;

        if (!near(after[i].x1 - before[i].x1, moved) || !near(after[i].y0, before[i].y0)
            || !near(after[i].y1, before[i].y1)) {
            fault = "changed the shape of part " + std::to_string(i) + ": " + shape(before[i])
                    + " became " + shape(after[i]);
        } else if (!near(moved, after[0].x0 - before[0].x0)) {
            fault = "came apart";
        } else if (!near(moved, expected)) {
            fault = "went to the wrong place";
        } else if (group.boxed
                   && (after[i].x0 < after[0].x0 - 0.05f || after[i].x1 > after[0].x1 + 0.05f)) {
            fault = "has a text outside its box";
        }
    }

    if (!fault.empty()) {
        std::fprintf(
            stderr,
            "%s (slot %#x, player %d, split %d, %.2f times as wide, HUD %s): %s\n",
            group.name.c_str(),
            static_cast<unsigned>(group.slot),
            group.player,
            split,
            static_cast<double>(wider),
            edges ? "Edges" : "Centre",
            fault.c_str()
        );
    }

    return fault.empty();
}

// The part of the window a page's picture has: a view's, or the whole of it.
Rect window(const Group& group, float wider) {
    const gaddr place = func_00448A20(func_00448A68(group.player));
    const float middle = kWidth / 2, out = kWidth * wider;

    return {
        middle + (GREF(float, place) - 0.5f) * out,
        GREF(float, place + 8u) * kHeight,
        middle + (GREF(float, place + 4u) - 0.5f) * out,
        GREF(float, place + 12u) * kHeight
    };
}

// The weapon in hand and the quick select, `open` of the way (0 closed, 1 open): the layouts' places
// (0x0F, and 0x10 for a quarter of the screen), the group moved as the game does (func_004A98C0).
Group quick_select(bool quarter, float open) {
    const float middle = quarter ? 0.127f : 0.137f;
    const float in = -0.1f * (1.0f - open);
    Part grid{0.5f, {box(middle + in, 0.304f, 0.223f, 0.281f)}};

    // The nine cells, whose icons are this large at most.
    for (int cell = 0; cell < 9; ++cell) {
        const float x = middle + 0.076f * static_cast<float>(cell % 3 - 1);
        const float y = 0.308f + 0.0935f * static_cast<float>(cell / 3 - 1);

        grid.quads.push_back(box(x + in, y, 0.066f, 0.082f));
    }

    // The page's button, at the grid's top right.
    grid.quads.push_back(box(middle + 0.12f + in, 0.195f, 0.03f, 0.04f));

    const Part weapon{
        0.5f,
        {box(0.061f, 0.083f, 0.074f, 0.094f),
         box(0.141f, 0.087f, 0.09f, 0.04f),
         box(0.28f, 0.14f, 0.3f, 0.04f)}
    };

    return {"quick select", 0x0B, 0, -1.0f, {weapon, grid}};
}

// Every part of the open quick select is in the window, or in its player's view.
bool quick_select_in_sight(int split, int player, float wider, bool edges, float open) {
    Group group = quick_select(split == 3, open);
    bool in = true;

    group.player = player;

    const std::vector<Rect> at = drawn(group, split, wider, edges);
    const Rect all = window(group, wider);

    for (const Rect& r : at) {
        in = in && r.x0 >= all.x0 - 0.5f && r.x1 <= all.x1 + 0.5f && r.y0 >= all.y0 - 0.5f
             && r.y1 <= all.y1 + 0.5f;
    }

    return in && at.size() == 14;
}

// The results' groups, by the places of their outermost parts in the screen when they have slid in,
// and where each waits (func_004B4A98).
struct Sliding {
    const char* name;
    float left, right;
    float waits;
};

constexpr Sliding kSliding[] = {
    {"title", 0.0f, 0.93f, -0.5f},
    {"list", 0.173f, 0.93f, 1.35f},
    {"item's picture", 0.4f, 0.6f, -0.25f},
    {"item's name", 0.308f, 0.692f, 1.25f},
};

// A group of the results is out of sight where it waits, and in the middle once it has slid in.
bool results_hold(const Sliding& part, int split, int player, float wider, bool edges) {
    const auto at = [&](float x) {
        const float in = x - 0.5f;
        Group group{
            part.name,
            0x0C,
            player,
            0.0f,
            {{x, {{(part.left + in) * kWidth, 100.0f, (part.right + in) * kWidth, 200.0f}}}}
        };

        return drawn(group, split, wider, edges).at(0);
    };
    const Rect all = window({"", 0x0C, player, 0.0f, {}}, wider);
    const Rect waits = at(part.waits), there = at(0.5f);
    const float middle = (all.x0 + all.x1) / 2;
    const bool viewed = split != 0 && player != kShared;
    const gaddr place = func_00448A20(func_00448A68(player));
    const float share = viewed ? GREF(float, place + 4u) - GREF(float, place) : 1.0f;

    return (waits.x1 <= all.x0 || waits.x0 >= all.x1)
           && near(there.x0, middle + (part.left - 0.5f) * kWidth * share)
           && near(there.x1, middle + (part.right - 0.5f) * kWidth * share);
}

// A mission's title has slid in: its two groups stop 0.02 past the middle (func_004B56F8), and each
// side of theirs goes out by just what the picture is wider. The first goes up, the second down.
bool title_holds(float wider, bool edges) {
    const float side = edges ? 0.5f * kWidth * (wider - 1.0f) : 0.0f;
    const Rect bar{10.0f, 60.0f, 500.0f, 64.0f};
    Group title{"title", 0x0D, kShared, 0.0f, {{0.52f, {bar}}}};

    const auto out = [&](float down) {
        g_spread = {};
        drawn(title, 0, wider, edges);
        return g_spread.down == down && std::abs(g_spread.left + side) <= 1.0f
               && std::abs(g_spread.right - side) <= 1.0f;
    };
    const bool upper = out(-52.0f);

    title.parts.push_back({0.48f, {bar}});

    return upper && out(52.0f);
}

}  // namespace

int main() {
    const openrac_ui_adapter adapter{.screen = game_screen, .font_page = nullptr, .image = nullptr};

    openrac_guest_base = g_memory.data();
    openrac_ui_set_adapter(&adapter);

    int laid_out = 0;
    int failed = 0;

    // One view, two and four of them (the split's number, and the players it has).
    for (const auto& [split, players] : {std::pair{0, 1}, {1, 2}, {2, 3}, {3, 4}}) {
        for (const Group& group : groups(split)) {
            for (int player = 0; player < (group.player == kShared ? 1 : players); ++player) {
                Group of_player = group;

                of_player.player = group.player == kShared ? kShared : player;
                GREF(float, kMaps + 0x170u * static_cast<gaddr>(player) + 0x10u) = group.map_open;

                // 16:9, 21:9, 32:9 and a shape of the player's own (16:10) against 4:3.
                for (const float shape :
                     {16.0f / 9.0f, 21.0f / 9.0f, 32.0f / 9.0f, 16.0f / 10.0f}) {
                    for (const bool edges : {true, false}) {
                        ++laid_out;
                        failed += holds(of_player, split, shape * 0.75f, edges) ? 0 : 1;
                    }
                }
            }
        }
    }

    // Online co-op has several heroes, but the arena's counters and the boss's bar stand at the right as with
    // one: they are no bars between views.
    g_online = true;

    for (const Group& group : groups(0)) {
        if (group.player != kShared || (group.slot != 0x05 && group.slot != 0x0A)) {
            continue;
        }

        for (const int split : {1, 2, 3}) {
            for (const float shape : {4.0f / 3.0f, 16.0f / 9.0f, 21.0f / 9.0f, 32.0f / 9.0f}) {
                ++laid_out;
                failed += holds(group, split, shape * 0.75f, true) ? 0 : 1;
            }
        }
    }

    g_online = false;
    std::printf("%d layouts, %d failed\n", laid_out, failed);
    CHECK(laid_out > 1000);
    CHECK(failed == 0);

    // The quick select as it opens, and the results as they slide in, in every window and split.
    for (const auto& [split, players] : {std::pair{0, 1}, {1, 2}, {2, 3}, {3, 4}}) {
        for (const float shape :
             {4.0f / 3.0f, 16.0f / 10.0f, 16.0f / 9.0f, 21.0f / 9.0f, 32.0f / 9.0f}) {
            for (const bool edges : {true, false}) {
                for (int player = 0; player < players; ++player) {
                    CHECK(quick_select_in_sight(split, player, shape * 0.75f, edges, 1.0f));
                    // Its closed place, which it leaves by a fade, is past the edge as on the console:
                    // one drawn there is not one a player sees.
                    CHECK(!quick_select_in_sight(split, player, 1.0f, edges, 0.0f));
                }

                for (const Sliding& part : kSliding) {
                    CHECK(results_hold(part, split, kShared, shape * 0.75f, edges));

                    for (int player = 0; player < players; ++player) {
                        CHECK(results_hold(part, split, player, shape * 0.75f, edges));
                    }
                }
            }
        }
    }

    for (const float shape : {16.0f / 10.0f, 16.0f / 9.0f, 21.0f / 9.0f, 32.0f / 9.0f}) {
        CHECK(title_holds(shape * 0.75f, true));
        CHECK(title_holds(shape * 0.75f, false));
    }

    return openrac::test::result();
}
