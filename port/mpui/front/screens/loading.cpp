// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// LOADING: a match's map on its way. The map, what one has to do there, the rules, the weapons and
// who plays, each in a box of its own. There is nothing to choose, so no input is read.
#include <algorithm>
#include <string>

#include "mpui/edit.h"
#include "mpui/front/common.h"

namespace openrac::mpui::front {
namespace {

// The weapons stand in two columns.
constexpr int kWeaponColumns = 2;
// Up to eight players fit in the original panel at the normal text size.
constexpr int kSingleColumnLimit = 8;
// Two columns leave twelve rows above the bottom edge, including the shadows under the names.
constexpr int kPlayerColumns = 2;
constexpr float kShortTop = 104.0f;
// Leave room for both columns, the weapon pictures and a rule with its value at 4:3.
constexpr float kPlayersWidth = 226.0f;
constexpr float kWeaponsWidth = 102.0f;
constexpr float kRulesWidth = 144.0f;
// Deadlocked gives more players than this the whole height of the page, in two columns once a
// single one would press them closer than a row of this height.
constexpr int kTallRosterOver = 7;
constexpr float kLeastRow = 16.0f;
// Deadlocked turns its emblem in the corner below the names.
constexpr float kEmblemHeight = 46.0f;

// The rules, line by line: a name with its value at the right, or a line by itself.
void draw_terms(Front& front, const Area& area) {
    const openrac_front_state& state = front.state();
    const int rows = std::max(1, state.term_count);
    Painter& paint = front.paint();
    Area box = draw_heading(front.ui(), draw_box(front.ui(), area), say("RULES"));

    // The map and the goal leave less height on a wide screen. Keep every rule.
    const float pitch = std::min(theme::kRow, box.h / static_cast<float>(rows));
    const TextStyle style = pitch < theme::kRow ? kSmallText : kBodyText;

    // A rule with no value takes its entire line.
    for (int n = 0; n < state.term_count; ++n) {
        const openrac_front_fact& term = state.terms[n];
        const Area row = box.cut_top(pitch);
        Area line = row.inset(theme::kPad * 0.5f, 0.0f);
        paint.rule(row);

        if (term.value[0] == 0) {
            paint.text(line, term.label, style, theme::kGold);
            continue;
        }

        const float wide = std::min(paint.width(term.value, style) + 1.0f, line.w * 0.68f);

        paint.text(line.cut_right(wide), term.value, style, theme::kBright, Align::RIGHT);
        line.cut_right(6.0f);
        paint.text(line, term.label, style, theme::kGold);
    }
}

// The weapons of the match, the ones it goes without dark.
void draw_weapons(Front& front, const Area& area) {
    const openrac_front_state& state = front.state();
    Painter& paint = front.paint();
    const Area box = draw_heading(front.ui(), draw_box(front.ui(), area), say("WEAPONS"));
    const int rows = (state.weapon_count + kWeaponColumns - 1) / kWeaponColumns;

    if (rows == 0) {
        return;
    }

    const float wide = box.w / static_cast<float>(kWeaponColumns);
    const float high = box.h / static_cast<float>(rows);
    const float side = std::min(wide, high) * 0.82f;

    for (int n = 0; n < state.weapon_count; ++n) {
        const Area cell{
            box.x + static_cast<float>(n / rows) * wide,
            box.y + static_cast<float>(n % rows) * high,
            wide,
            high
        };
        const bool on = (state.weapons_on >> n & 1) != 0;

        paint.picture(
            {state.weapon_pictures[n], 0.0f, 0.0f, 1.0f, 1.0f, true},
            {cell.middle_x() - side * 0.5f, cell.middle_y() - side * 0.5f, side, side},
            on ? theme::kGold : theme::kMuted.faded(0.35f)
        );
    }
}

// The seat tells identical names apart. On a narrow line keep the end, often a guest number.
void draw_short_name(Painter& paint, Area line, const openrac_front_person& person, int seat) {
    const std::string number = std::to_string(seat) + " ";
    const Colour colour = name_colour(person.flags, false);
    const float wide = paint.width(number, kSmallText);

    paint.text(line.cut_left(wide), number, kSmallText, theme::kMuted);
    const Fit fit = paint.fit(person.name, kSmallText, line.w);

    // Use the same limits as an ordinary name before shortening it.
    if (paint.width(person.name, kSmallText) * fit.size * fit.across <= line.w + 0.5f) {
        paint.text(line, person.name, kSmallText, colour);
        return;
    }

    int first = 0;
    std::string name;

    // Cut whole characters so the last part of a UTF-8 name stays readable.
    do {
        first = mpui_next(person.name, first, 0);
        name = std::string("...") + (person.name + first);
    } while (person.name[first] != 0
             && paint.width(name, kSmallText) * fit.size * fit.across > line.w);

    paint.text(line, name, kSmallText, colour);
}

// Draws the players in seat order, down each column in turn.
void draw_players(Front& front, const Area& area, int columns) {
    const openrac_front_state& state = front.state();
    Painter& paint = front.paint();
    Area box = draw_heading(front.ui(), draw_box(front.ui(), area), say("PLAYERS"));

    if (look().split_loading_players) {
        box.cut_bottom(kEmblemHeight);
    }

    const int rows = std::max(1, (state.people_count + columns - 1) / columns);
    const float high = std::min(theme::kRow, box.h / static_cast<float>(rows));
    const float width = box.w / static_cast<float>(columns);
    Area column;

    // An odd roster has one more name on the left.
    for (int n = 0; n < state.people_count; ++n) {
        // Each column starts under the same heading.
        if (n % rows == 0) {
            column = box.cut_left(width);
        }

        const openrac_front_person& person = state.people[n];
        Area line = column.cut_top(high).inset(theme::kPad * 0.5f, 0.0f);

        // Leave a gap between the team or status mark and the name.
        const Area team = line.cut_left(14.0f);

        line.cut_left(5.0f);

        // Free-for-all players have no team mark.
        if (state.match.team_play != 0) {
            draw_team(front, {team.middle_x(), team.middle_y()}, person.team, 9.0f);
        } else {
            Colour colour;
            const Icon mark = person_mark(person, colour);

            paint.icon(mark, team, 12.0f, colour);
        }

        // Two columns can leave less than half a row for a long name.
        if (look().split_loading_players && columns > 1) {
            draw_short_name(paint, line, person, n + 1);
        } else {
            draw_name(front, line, person, name_colour(person.flags, false));
        }
    }
}

// What one does on the map.
void draw_goal(Front& front, const Area& area) {
    const Area goal = draw_heading(front.ui(), draw_box(front.ui(), area), say("GOAL"));

    front.paint().wrapped(
        Area{goal.x, goal.y + 6.0f, goal.w, goal.h - 6.0f}.inset(theme::kPad * 0.5f, 0.0f),
        front.state().goal,
        kBodyText,
        theme::kGold,
        18.0f
    );
}

// A crowded room of Deadlocked's: the names take the whole height at the right.
void draw_tall_roster(Front& front, Area body) {
    const openrac_front_state& state = front.state();
    const bool wide = front.wide();
    const Area names = body.cut_right(wide ? 250.0f : 256.0f);
    const float row =
        (names.h - theme::kRow - kEmblemHeight) / static_cast<float>(state.people_count);

    draw_players(front, names, row < kLeastRow ? kPlayerColumns : 1);
    body.cut_right(theme::kGap);
    Area top = body.cut_top(wide ? 134.0f : 112.0f);

    body.cut_top(theme::kGap);

    if (wide) {
        const Area picture = top.cut_left(top.w * 0.5f);

        top.cut_left(theme::kGap);
        draw_map_photo(front, picture, state.match.map_name, state.match.mode_name);
        draw_goal(front, top);
    } else {
        // Three short lines beneath the photo leave the rules their full panel.
        constexpr float kPitch = 16.0f;
        const Area goal = top.cut_bottom(3.0f * kPitch).inset(theme::kPad, 0.0f);

        front.paint().wrapped(goal, state.goal, kSmallText, theme::kGold, kPitch);
        draw_map_photo(front, top, state.match.map_name, state.match.mode_name);
    }

    if (wide && state.map_plan != 0 && body.w > 460.0f) {
        draw_framed_picture(front, body.cut_left(body.h), state.map_plan);
        body.cut_left(theme::kGap);
    }

    draw_weapons(front, body.cut_right(92.0f));
    body.cut_right(theme::kGap);
    draw_terms(front, body);
}

}  // namespace

void draw_loading(Front& front, Area body) {
    const openrac_front_state& state = front.state();
    const bool wide = front.wide();
    const bool plan = wide && state.map_plan != 0;
    const bool split = state.people_count > kSingleColumnLimit && !look().split_loading_players;

    if (look().split_loading_players && state.people_count > kTallRosterOver) {
        draw_tall_roster(front, body);
        return;
    }

    // ---- The map and what one does there ----

    // The second column needs room for twelve rows below the picture.
    const float top_height = wide ? 134.0f : 112.0f;
    Area top = body.cut_top(split ? kShortTop : top_height);

    body.cut_top(theme::kGap);
    const Area picture = top.cut_left(wide ? 330.0f : 220.0f);

    top.cut_left(theme::kGap);
    draw_map_photo(front, picture, state.match.map_name, state.match.mode_name);
    draw_goal(front, top);

    // ---- The rest, side by side ----

    // Keep the original widths for a single column.
    const float players_width = wide ? 168.0f : 156.0f;
    const float weapons_width = wide ? 116.0f : 124.0f;
    const Area players = body.cut_right(split ? kPlayersWidth : players_width);

    body.cut_right(theme::kGap);
    const Area weapons = body.cut_right(split ? kWeaponsWidth : weapons_width);

    body.cut_right(theme::kGap);

    // Keep the plan square even when the extra column leaves less room than its height.
    if (plan) {
        // At the narrow end of the wide layout the rules still need a label and value.
        const float side = split ? std::min(body.h, body.w - theme::kGap - kRulesWidth) : body.h;
        const Area square = body.cut_left(side).inset(0.0f, (body.h - side) * 0.5f);

        draw_framed_picture(front, square, state.map_plan);
        body.cut_left(theme::kGap);
    }

    draw_terms(front, body);
    draw_weapons(front, weapons);

    // A single column keeps the original seats in their usual places.
    draw_players(front, players, split ? kPlayerColumns : 1);
}

}  // namespace openrac::mpui::front
