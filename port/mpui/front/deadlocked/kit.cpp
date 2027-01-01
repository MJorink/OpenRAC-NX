// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors

#include "mpui/front/deadlocked/kit.h"

#include <algorithm>
#include <iterator>

namespace openrac::mpui::front::deadlocked {
namespace {

// The frame, by the middle of its edges, from the picture's sides.
constexpr float kFrameLeft = 20.0f;
constexpr float kFrameTop = 20.0f;
constexpr float kFrameRight = 24.0f;
constexpr float kFrameBottom = 392.0f;
constexpr float kFootTop = 369.0f;
constexpr float kFootBottom = 389.0f;
// The pictures a map has on the disc start here, its strip and its plan, then its banners.
constexpr int kFirstPlan = OPENRAC_FRONT_ART + 11;
constexpr int kMaps = 11;
constexpr int kFirstBanner = OPENRAC_FRONT_ART + 44;

void pen_quad(void* user, const float x[4], const float y[4], const std::uint32_t rgba[4]) {
    const Point corners[4] = {{x[0], y[0]}, {x[1], y[1]}, {x[2], y[2]}, {x[3], y[3]}};
    const Colour colours[4] = {
        steel_colour(rgba[0]), steel_colour(rgba[1]), steel_colour(rgba[2]), steel_colour(rgba[3])
    };
    static_cast<Painter*>(user)->quad(corners, colours);
}

void pen_shape(void* user, int number, float x, float y, std::uint32_t rgba) {
    static_cast<Painter*>(user)->menu_shape(number, 0.0f, steel_colour(rgba), [x, y](Point p) {
        return Point{x + p.x, y + p.y};
    });
}

openrac_steel_pen pen_of(Painter& paint) {
    return {&paint, pen_quad, pen_shape, kAcross, kDown};
}

// Returns the number of the map whose plan is `plan`, -1 for none.
int map_of(int plan) {
    const int number = plan - kFirstPlan;

    return number >= 0 && number % 2 == 0 && number / 2 < kMaps ? number / 2 : -1;
}

// Returns the width of the picture `art` against its height, as it is meant to be seen.
float shape_of(int art) {
    const bool strip = art == ART_STRIP;
    const bool square = art == ART_HERO;

    return (strip ? 8.0f : square ? 1.0f : art == ART_CARD ? 4.0f : 2.0f) * kAcross / kDown;
}

}  // namespace

int map_strip(int plan) {
    return map_of(plan) < 0 ? 0 : plan - 1;
}

int map_banner(int plan) {
    const int map = map_of(plan);

    return map < 0 ? 0 : kFirstBanner + map;
}

openrac_steel_box steel_box(const Area& area) {
    return {area.x, area.y, area.right(), area.bottom()};
}

Colour steel_colour(std::uint32_t rgba) {
    return {
        static_cast<std::uint8_t>(rgba),
        static_cast<std::uint8_t>(rgba >> 8),
        static_cast<std::uint8_t>(rgba >> 16),
        static_cast<float>(rgba >> 24) / 128.0f
    };
}

float inner_right(Painter& paint) {
    return paint.picture().w / kAcross - (512.0f - kRight);
}

Frame draw_page(Ui& ui, std::string_view title) {
    Painter& paint = ui.paint();
    const openrac_steel_pen pen = pen_of(paint);
    const float wide = paint.picture().w / kAcross;
    const float open = ui.glide_from(make_id(title, 0x57EE1), 0.0f, 1.0f, 0.12f);
    const openrac_steel_box box =
        steel_box(px(kFrameLeft, kFrameTop, wide - kFrameRight, kFrameBottom));
    openrac_steel_frame(&pen, &box, open, OPENRAC_STEEL_BOLTS);

    const float right = inner_right(paint);
    band(paint, px(25.0f, kFootTop, right + 0.5f, kFootBottom), 1);
    Area foot = px(32.0f, kFootTop, right - 6.0f, kFootBottom);
    const float most = foot.w * 0.33f;
    const float used = std::min(paint.width(title, kHeadingText) + 2.0f, most);
    paint.text(foot.cut_left(used), title, kHeadingText, theme::kGold);
    foot.cut_left(14.0f);
    Frame out;
    out.foot = foot;

    return out;
}

void recess(Painter& paint, const Area& area) {
    const openrac_steel_pen pen = pen_of(paint);
    const openrac_steel_box box = steel_box(area);
    openrac_steel_recess(&pen, &box, OPENRAC_STEEL_RECESS, 1.0f);
}

void recess_edge(Painter& paint, const Area& area) {
    const openrac_steel_pen pen = pen_of(paint);
    const openrac_steel_box box = steel_box(area);
    openrac_steel_recess(&pen, &box, 0, 1.0f);
}

void band(Painter& paint, const Area& area, int cut) {
    const openrac_steel_pen pen = pen_of(paint);
    const openrac_steel_box box = steel_box(area);
    openrac_steel_band(&pen, &box, cut, 1.0f);
}

void draw_shown(Painter& paint, int id, const Area& area, float shape, bool whole) {
    Picture picture{.id = id};

    if (!whole) {
        const float wanted = area.w / std::max(area.h, 1.0f);
        const float across = std::min(wanted / shape, 1.0f) * 0.5f;
        const float down = std::min(shape / wanted, 1.0f) * 0.5f;
        picture.u0 = 0.5f - across;
        picture.u1 = 0.5f + across;
        picture.v0 = 0.5f - down;
        picture.v1 = 0.5f + down;
    }

    paint.picture(picture, area, {255, 255, 255, 1.0f});
    recess_edge(paint, area);
}

void draw_art(Painter& paint, int art, const Area& area, bool whole) {
    draw_shown(paint, OPENRAC_FRONT_ART + art, area, shape_of(art), whole);
}

void message(Painter& paint, const Area& box, float head, float foot) {
    const openrac_steel_pen pen = pen_of(paint);
    const openrac_steel_box edges = steel_box(box);
    openrac_steel_message(&pen, &edges, head, foot, 1.0f);
}

void selected(Painter& paint, const Area& row, float strength) {
    const openrac_steel_pen pen = pen_of(paint);
    const openrac_steel_box box = steel_box(row.inset(2.6f * kAcross, 1.2f * kDown));
    openrac_steel_selected(&pen, &box, strength);
}

void draw_server_line(Front& front, Area line) {
    const openrac_front_state& state = front.state();
    const openrac_front_link& link = state.link;
    Painter& paint = front.paint();
    paint.dot(
        {line.x + 5.0f, line.middle_y()}, 3.5f, link.ping >= 0 ? theme::kFriend : theme::kWarning
    );
    line.cut_left(16.0f);
    front.ui().ping(line.cut_right(52.0f), link.ping);

    // The microphone lights while the player is heard.
    if (state.talking != 0) {
        paint.icon(Icon::TALKING, line.cut_right(20.0f), 12.0f, theme::kFriend);
    }

    paint.text(line, link.server, kBodyText, theme::kGold);
}

bool draw_button(Front& front, const Area& area, std::string_view label, bool enabled) {
    recess(front.paint(), area);
    return front.ui().command(rows_of(area).inset(0.0f, -1.0f), label, enabled);
}

void draw_label(Painter& paint, const Area& area, std::string_view label, std::string_view count) {
    Area line = area.inset(8.0f, 0.0f);
    const float wide = paint.width(count, kHeadingText) + 1.0f;
    paint.text(line.cut_right(wide), count, kHeadingText, theme::kGold);
    line.cut_right(8.0f);
    paint.text(line, label, kHeadingText, theme::kGold);
}

std::string cut_to(Painter& paint, std::string_view text, TextStyle style, float width) {
    std::string out(text);

    while (!out.empty() && paint.width(out, style) > width) {
        out.resize(out.size() - std::min<std::size_t>(out.ends_with("...") ? 4 : 1, out.size()));

        // Whole characters only, and no space before the dots.
        while (!out.empty() && (out.back() == ' ' || (out.back() & 0x80) != 0)) {
            const bool first = (out.back() & 0xC0) == 0xC0;
            const bool space = out.back() == ' ';
            out.pop_back();

            if (first && !space) {
                break;
            }
        }
        if (!out.empty()) {
            out += "...";
        }
    }

    return out;
}

float draw_stars(Painter& paint, const Area& area, int difficulty, float size) {
    const float pitch = size * 1.12f;

    for (int n = 0; n < OPENRAC_FRONT_DIFFICULTIES; ++n) {
        paint.icon(
            Icon::STAR,
            {area.x + static_cast<float>(n) * pitch, area.y, size, area.h},
            size,
            n <= difficulty ? theme::kWarning : theme::kDisabled.faded(0.55f)
        );
    }

    return pitch * static_cast<float>(OPENRAC_FRONT_DIFFICULTIES);
}

void draw_hero(Front& front, const Area& area, const openrac_front_person& person, int art) {
    Painter& paint = front.paint();
    draw_art(paint, art, area);
    const bool drawn =
        paint.hero(0, person.skin, std::max(person.team, 0), area.inset(area.w * 0.04f, 4.0f));

    // A winner can have left the room before the results come up.
    if (!drawn && front.screen() == OPENRAC_FRONT_RESULTS) {
        paint.icon(Icon::TROPHY, area, area.w * 0.5f, theme::kGold);
    }
}

}  // namespace openrac::mpui::front::deadlocked
