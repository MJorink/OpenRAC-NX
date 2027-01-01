// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// What Deadlocked's online screens are made of: the disc's steel frame (mpui/steel.h), its panels,
// bands, pictures and buttons, drawn with a screen's painter. Places are in the pixels of the
// game's 512 by 416 screen, as the disc's own pages give theirs.

#pragma once

#include <cstdint>
#include <string>
#include <string_view>

#include "mpui/front/common.h"
#include "mpui/steel.h"

namespace openrac::mpui::front::deadlocked {

// One of the game's pixels in units.
inline constexpr float kAcross = kNarrowWidth / 512.0f;
inline constexpr float kDown = kPictureHeight / 416.0f;

// Inside the frame of the disc's own page.
inline constexpr float kLeft = 24.5f;
inline constexpr float kRight = 484.5f;
inline constexpr float kTop = 23.5f;
inline constexpr float kBottom = 364.5f;
inline constexpr float kRowHigh = 20.0f;  // A row of the disc's lists.

// The disc's pictures for these menus, by their numbers on it (OPENRAC_FRONT_ART).
enum Art : int {
    ART_SERVERS = 34,
    ART_QUICK = 56,
    ART_CREATE = 57,
    ART_FIND = 58,
    ART_FRIENDS = 59,
    ART_STATS = 60,
    ART_CLAN = 61,
    ART_LOBBY = 62,
    ART_ARMOUR = 63,
    ART_STRIP = 65,  // The strip along the top of ONLINE PLAY, 512 by 64.
    ART_CARD = 66,   // The red art at its foot, 256 by 64.
    ART_HERO = 68,   // Red art, 256 by 256.
    ART_HELMET = 69,
};

// Returns the strips of the map whose plan is the picture `plan`: CREATE GAME's, 512 by 32, and
// STAGING's, 512 by 128. 0 for none.
int map_strip(int plan);
int map_banner(int plan);

// Returns the area between these pixels.
constexpr Area px(float left, float top, float right, float bottom) {
    return {left * kAcross, top * kDown, (right - left) * kAcross, (bottom - top) * kDown};
}

// Returns the right end of the inside of the frame, in pixels: a wide picture has a wider frame.
float inner_right(Painter& paint);

// Draws the frame, the footer and `title` in it, and returns the footer's room for the commands. A
// page that comes up lets the frame's pieces fly in, as the disc's do.
Frame draw_page(Ui& ui, std::string_view title);

openrac_steel_box steel_box(const Area& area);
// The colour of one of the game's (0xAABBGGRR, 0x80 full).
Colour steel_colour(std::uint32_t rgba);

// Draws a dark panel let into the steel.
void recess(Painter& paint, const Area& area);
// The shadow at the right and the foot of one that holds a picture.
void recess_edge(Painter& paint, const Area& area);
void band(Painter& paint, const Area& area, int cut = 0);
// Draws the disc's picture `art` over `area`, or the picture `id`: as much of its middle as has
// the area's shape. `whole` stretches all of it, as the disc does with its plans.
void draw_art(Painter& paint, int art, const Area& area, bool whole = false);
void draw_shown(Painter& paint, int id, const Area& area, float shape, bool whole = false);

// The message box, `head` and `foot` its bands, in units.
void message(Painter& paint, const Area& box, float head, float foot);
// Prints the server on a page's strip, as ONLINE PLAY has it: its light, its name and its ping.
void draw_server_line(Front& front, Area line);
// The selected row.
void selected(Painter& paint, const Area& row, float strength);

// Returns where a list's rows go in `panel`, so that the edge of the selected one lies on the
// panel's own.
inline Area rows_of(const Area& panel) {
    return panel.inset(-2.6f * kAcross, 0.0f);
}

// A command in a panel of its own. Returns whether it was chosen.
bool draw_button(Front& front, const Area& area, std::string_view label, bool enabled = true);

// A heading in the band over a list: its name, and at the right how many it holds.
void draw_label(Painter& paint, const Area& area, std::string_view label, std::string_view count);

// Returns as much of `text` as prints within `width` in just this style, "..." at its end if it is
// cut. Rows that shall look alike use it: Painter::text prints a long one smaller.
std::string cut_to(Painter& paint, std::string_view text, TextStyle style, float width);

// The pictures of a planet of the campaign, in their shapes on the disc.
inline constexpr float kStripShape = 4.0f * kAcross / kDown;
inline constexpr float kGlobeShape = 2.0f * kAcross / kDown;

// Shows how hard a campaign is, from the left of `area`: 0 to 4 are one star to five. Returns the
// width.
float draw_stars(Painter& paint, const Area& area, int difficulty, float size);

// A player in 3D before red art, over `area`.
void draw_hero(Front& front, const Area& area, const openrac_front_person& person, int art);

}  // namespace openrac::mpui::front::deadlocked
