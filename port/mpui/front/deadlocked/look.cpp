// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Deadlocked's look, from the disc's own menus: the steel page with its bolts and red traces, dark
// panels let into it, red bands, the selected row in red with a white edge, and blue-white text
// (mpui/steel.h, kit.h). ONLINE PLAY, CREATE GAME and STAGING are its own screens; the others stand
// in the same frame.

#include "mpui/front/look.h"

#include <algorithm>
#include <array>

#include "mpui/front/chrome.h"
#include "mpui/front/deadlocked/kit.h"
#include "mpui/front/deadlocked/screens.h"
#include "mpui/front/theme.h"

namespace openrac::mpui::front {
namespace {

using namespace deadlocked;

// The strip of art over a page and the band under it, as CREATE GAME has them.
constexpr float kStripBottom = 60.5f;
constexpr float kBandTop = 64.0f;
constexpr float kBandBottom = 70.0f;

Frame places(float width) {
    Frame out;
    const float right = width / kAcross - (512.0f - kRight);
    out.body = px(kLeft + 1.0f, kBandBottom + 3.0f, right - 1.0f, kBottom);
    // The screens that ask before the frame is drawn want its commands' height only.
    out.hint_left = out.hint_middle = out.hint_right = px(kLeft, 369.0f, right, 389.0f);

    return out;
}

Frame frame(Ui& ui, std::string_view title) {
    Painter& paint = ui.paint();
    const float right = inner_right(paint);
    const Frame foot = draw_page(ui, title);
    const Area strip = px(kLeft, kTop, right, kStripBottom);
    draw_art(paint, ART_STRIP, strip);
    band(paint, px(kLeft, kBandTop, right, kBandBottom));
    Frame out = places(paint.picture().w);
    out.foot = foot.foot;
    out.status = strip.inset(8.0f, 0.0f);

    return out;
}

void draw_server_status(Front& front, const Area& area) {
    draw_server_line(front, area);
}

// Which of the disc's pictures a page shows beside its list, as ONLINE PLAY shows it for the command
// that opens the page.
int art_of(int screen) {
    switch (screen) {
        case OPENRAC_FRONT_CLAN:
            return ART_CLAN;
        case OPENRAC_FRONT_FRIENDS:
            return ART_FRIENDS;
        case OPENRAC_FRONT_SETTINGS:
            return ART_ARMOUR;
        default:
            return 0;
    }
}

Area side_art(Front& front, Area& side, int screen, float keep) {
    const int art = art_of(screen);
    constexpr float kLeast = 64.0f;  // Less cuts the heads off.
    const float high = std::min(side.w * 0.5f * kDown / kAcross, side.h - keep);

    if (art == 0 || high < kLeast) {
        return {side.x, side.y, 0.0f, 0.0f};
    }

    const Area picture = side.cut_top(high);
    side.cut_top(3.0f * kDown);
    draw_art(front.paint(), art, picture);

    return picture;
}

void side_player(
    Front& front, const Area& side, const openrac_front_person& person, std::string_view about
) {
    Painter& paint = front.paint();
    draw_hero(front, side, person, ART_HERO);
    Area words = side;
    words = words.cut_bottom(48.0f);
    paint.fill_down(words, {0, 0, 0, 0.0f}, {0, 0, 0, 0.75f});
    words = words.inset(8.0f, 3.0f);
    paint.text(words.cut_top(23.0f), person.name, kBodyText, name_colour(person.flags, true));
    paint.text(words, about, kSmallText, theme::kGold);
}

Area popup(Ui& ui, const Area& box, std::string_view title) {
    Painter& paint = ui.paint();
    constexpr float kHead = 24.0f;
    constexpr float kFoot = 10.0f;
    // What the callers count for the two bands.
    constexpr float kTaken = 44.0f;
    constexpr float kTakenUnder = 22.0f;
    message(paint, box, title.empty() ? kFoot : kHead, kFoot);
    paint.text(
        {box.x + 14.0f, box.y + 2.0f, box.w - 28.0f, kHead},
        title,
        kHeadingText,
        theme::kGold,
        Align::CENTRE
    );
    Area inside = box.inset(kPopupInset, 0.0f);
    inside.cut_top(kTaken);
    inside.cut_bottom(kTakenUnder);

    return inside;
}

void heading(Painter& paint, const Area& line) {
    band(paint, line.inset(-theme::kPad * 0.5f, 1.0f));
}

// The disc's: an arrow at either end, and between them a box with a light corner.
void scroll_bar(Painter& paint, const Area& track, const Area& thumb, bool lit) {
    const Colour light = steel_colour(OPENRAC_STEEL_EDGE).faded(lit ? 1.0f : 0.6f);
    const float side = track.w;
    const float middle = track.middle_x();
    const float half = side * 0.5f;
    const std::array<Point, 5> up{{
        {middle, track.y},
        {middle + half, track.y + side * 0.55f},
        {middle + half, track.y + side},
        {middle - half, track.y + side},
        {middle - half, track.y + side * 0.55f},
    }};
    std::array<Point, 5> down = up;

    for (Point& p : down) {
        p.y = track.y + track.bottom() - p.y;
    }

    paint.shape(up, steel_colour(0x40C8C8C8u));
    paint.shape(down, steel_colour(0x40C8C8C8u));
    const float share = std::max(track.h - 2.0f * side - 4.0f, 0.0f) / std::max(track.h, 1.0f);
    const Area box{
        track.x, track.y + side + 2.0f + (thumb.y - track.y) * share, side, thumb.h * share
    };
    paint.fill(box, steel_colour(0x33000000u));
    paint.fill({box.x, box.y, box.w * 0.8f, 1.4f}, light);
    paint.fill({box.x, box.y, 1.4f, std::min(box.h, side * 0.9f)}, light);
}

}  // namespace

constinit const Look kDeadlocked{
    .colours =
        {
            .gold = {190, 203, 214, 1.0f},
            .bright = {247, 190, 167, 1.0f},
            .muted = {146, 154, 162, 1.0f},
            .disabled = {112, 112, 112, 1.0f},
            .ally = {122, 230, 140, 1.0f},
            .danger = {255, 96, 64, 1.0f},
            .whisper = {206, 176, 248, 1.0f},
            .warning = {240, 220, 64, 1.0f},
            .shadow = {0, 0, 0, 0.5f},
            .line = {0, 0, 0, 0.5f},
            .line_hot = {208, 208, 208, 1.0f},
            .panel = {84, 11, 7, 0.80f},
            .popup = {60, 60, 60, 1.0f},
            .field = {0, 0, 0, 0.40f},
            .scrim = {0, 0, 0, 0.55f},
            .bar = {158, 22, 20, 0.70f},
            .bar_hover = {158, 22, 20, 0.28f},
            .teams =
                {
                    {92, 148, 255, 1.0f},
                    {255, 84, 70, 1.0f},
                    {96, 214, 104, 1.0f},
                    {255, 156, 56, 1.0f},
                    {246, 222, 76, 1.0f},
                    {176, 112, 246, 1.0f},
                    {86, 220, 224, 1.0f},
                    {248, 140, 200, 1.0f},
                    {162, 170, 72, 1.0f},
                    {186, 78, 104, 1.0f},
                },
        },
    .widest = kPictureHeight * 2.0f,  // A little past 16:9: the frame has no picture that ends.
    .places = places,
    .frame = frame,
    .popup = popup,
    .mark = selected,
    .text_size = 1.354f,
    .small_size = 1.15f,
    .shadow_across = 0.16f,
    .slide = 0.0f,
    .row_side = 1.0f,
    .row_mark = 8.0f,
    .bar = 10.0f * kAcross,
    .columns = true,
    .even_names = true,
    .clear_keys = true,
    .rules = false,
    .touch_result_pitch = 25.0f,
    .split_loading_players = true,
    .box = recess,
    .heading = heading,
    .scroll_bar = scroll_bar,
    .status = draw_server_status,
    .side_art = side_art,
    .side_player = side_player,
    .game_row = draw_game_row,
    .game_pitch = 49.0f * kDown,
    .online = draw_online_page,
    .create = draw_create_page,
    .staging = draw_staging_page,
    .coop = draw_coop_page,
    .coop_host = draw_coop_host_page,
    .coop_staging = draw_coop_staging_page,
};

}  // namespace openrac::mpui::front
