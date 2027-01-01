// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// GAME OVER: who won, and what everyone did, by team.

#include <algorithm>
#include <string>
#include <vector>

#include "mpui/front/common.h"

namespace openrac::mpui::front {
namespace {

// A line of the table: a team's heading, or a player.
struct Line {
    int team = -1;
    int result = -1;  // The index of the player, -1 for the heading.
};

}  // namespace

void draw_results(Front& front, Area body) {
    const openrac_front_state& state = front.state();
    const openrac_front_match& match = state.match;
    Ui& ui = front.ui();
    Painter& paint = front.paint();

    Area top = body.cut_top(34.0f);

    body.cut_top(theme::kGap);
    top = draw_text_box(ui, top);
    const bool both = match.map_name[0] != 0 && match.mode_name[0] != 0;
    const std::string where = std::string(match.map_name) + (both ? ", " : "") + match.mode_name;

    const float room = second_width(
        paint.width(where, kBodyText) + 2.0f * theme::kPad,
        paint.width(match.name, kBodyText) + 1.0f,
        top.w
    );
    paint.text(top.cut_right(room), match.name, kBodyText, theme::kMuted, Align::RIGHT);
    top.cut_right(2.0f * theme::kPad);
    paint.text(top, where, kBodyText, theme::kGold);

    // Players stand under their team, the winners first, in the order the game ranks them.
    std::vector<Line> lines;
    std::vector<int> teams;

    for (const bool won : {true, false}) {
        for (int n = 0; n < state.result_count; ++n) {
            const int team = state.results[n].team;

            if ((state.results[n].won != 0) == won
                && std::find(teams.begin(), teams.end(), team) == teams.end()) {
                teams.push_back(team);
            }
        }
    }

    const bool grouped = match.team_play != 0 && teams.size() > 1;

    if (grouped) {
        for (const int team : teams) {
            lines.push_back({team, -1});

            for (int n = 0; n < state.result_count; ++n) {
                if (state.results[n].team == team) {
                    lines.push_back({team, n});
                }
            }
        }
    } else {
        for (int n = 0; n < state.result_count; ++n) {
            lines.push_back({state.results[n].team, n});
        }
    }

    int heads = 0;

    while (heads < 5 && state.result_heads[heads] != nullptr) {
        ++heads;
    }

    // The winner, or the best of the winning team, beside the table.
    const auto winner =
        std::find_if(state.results, state.results + state.result_count, [](const auto& each) {
            return each.won != 0;
        });
    const bool shown = look().side_player != nullptr && front.wide() && state.result_count > 0
                       && winner != state.results + state.result_count;

    if (shown) {
        look().side_player(front, body.cut_right(180.0f), winner->person, say("Winner"));
        body.cut_right(theme::kGap);
    }

    const float column = !front.wide() ? 58.0f : shown ? 74.0f : 88.0f;
    const Area table = draw_box(ui, body);

    Area head = Area{table.x, table.y, table.w, theme::kRow}
                    .inset(theme::kPad * 0.5f + look().row_mark, 0.0f);
    const Area rows = draw_heading(ui, table, say("PLAYER"), {}, Align::LEFT);

    const float least = ui.touch() ? look().touch_result_pitch : 19.0f;

    head.cut_right(Ui::bar_width(rows, static_cast<int>(lines.size()), least));

    for (int n = heads - 1; n >= 0; --n) {
        // Two long headings side by side keep a gap.
        paint.text(
            head.cut_right(column).cut_right(column - 6.0f),
            state.result_heads[n],
            {front.wide() && !shown ? Font::WIDE : Font::PLAIN, 11.5f},
            theme::kGold,
            Align::RIGHT
        );
    }

    ListSpec spec;

    spec.name = "results";
    spec.count = static_cast<int>(lines.size());
    spec.pitch = std::clamp(
        rows.h / static_cast<float>(std::max(spec.count, 1)), least, std::max(least, theme::kRow)
    );
    spec.heading = [&lines](int n) {
        return lines[static_cast<std::size_t>(n)].result < 0;
    };

    // Team headings and the winning team can both move the player's row.
    if (state.result_focus > 0) {
        for (std::size_t n = 0; n < lines.size(); ++n) {
            if (lines[n].result == state.result_focus - 1) {
                spec.shown = static_cast<int>(n);
                ui.focus_first(make_id(spec.name, n));
                break;
            }
        }
    }

    spec.empty = say("Waiting for the results...");
    // One size for all names, the one the longest needs beside its cup.
    Fit names;
    bool measured = !look().even_names;

    const ListResult result = ui.list(rows, spec, [&](const ListRow& row) {
        const Line& at = lines[static_cast<std::size_t>(row.index)];
        Area line = row.area.inset(theme::kPad * 0.5f, 0.0f);

        if (at.result < 0) {
            const bool won = std::any_of(
                state.results, state.results + state.result_count, [&at](const auto& each) {
                    return each.team == at.team && each.won != 0;
                }
            );
            draw_team(front, {line.x + 7.0f, line.middle_y()}, at.team, 11.0f);
            line.cut_left(20.0f);
            // The winners' chip keeps its room beside a long name.
            const float chip = won ? paint.width(say("Winner"), kSmallText) + 36.0f : 0.0f;
            const float wide = paint.text(
                {line.x, line.y, line.w - chip, line.h},
                capitals(say("{0} team", std::string(team_name(state, at.team)))),
                kHeadingText,
                theme::kBright
            );

            if (won) {
                line.cut_left(wide + 12.0f);
                ui.chip(
                    {line.x, line.middle_y() - 7.5f}, say("Winner"), theme::kFriend, Icon::TROPHY
                );
            }

            return;
        }

        const openrac_front_result& each = state.results[at.result];

        for (int n = heads - 1; n >= 0; --n) {
            paint.text(
                line.cut_right(column).cut_right(column - 6.0f),
                each.cells[n],
                kBodyText,
                row.item.focused ? theme::kBright : theme::kGold,
                Align::RIGHT
            );
        }

        line.cut_right(8.0f);

        if (grouped) {
            line.cut_left(20.0f);
        } else {
            draw_team(front, {line.x + 7.0f, line.middle_y()}, at.team, 9.0f);
            line.cut_left(20.0f);
        }

        if (!measured) {
            measured = true;

            for (int n = 0; n < state.result_count; ++n) {
                const float cup = state.results[n].won != 0 && !grouped ? 16.0f : 0.0f;
                const float icons = state.result_icons != 0 ? 42.0f : 0.0f;
                const Fit one =
                    paint.fit(state.results[n].person.name, kBodyText, line.w - cup - icons);

                names = {std::min(names.across, one.across), std::min(names.size, one.size)};
            }
        }

        if (each.won != 0 && !grouped) {
            paint.icon(Icon::TROPHY, line.cut_right(16.0f), 12.0f, theme::kGold);
        }

        if (state.result_icons != 0) {
            draw_card_icons(front, line.cut_right(36.0f), each.person, row.item.focused);
            line.cut_right(6.0f);
        }

        if (!look().even_names) {
            names = paint.fit(each.person.name, kBodyText, line.w);
        }

        paint.text(
            line,
            each.person.name,
            kBodyText,
            name_colour(each.person.flags, row.item.focused),
            names
        );
    });

    if (state.local == 0 && result.chosen >= 0
        && lines[static_cast<std::size_t>(result.chosen)].result >= 0) {
        front.show_person(
            state.results[lines[static_cast<std::size_t>(result.chosen)].result].person
        );
    }

    const bool again = state.result_last == 0;

    // In local play the next game is made on CREATE GAME, which keeps the last one's options.
    if (again && (ui.take(PRESS_CIRCLE) || ui.take(PRESS_START))) {
        ui.sound(SOUND_SELECT);
        front.send(state.local != 0 ? OPENRAC_FRONT_DO_LEAVE_GAME : OPENRAC_FRONT_DO_READY);
    }

    if (state.local != 0) {
        ui.hints({{PRESS_CIRCLE, say("PLAY AGAIN")}, {PRESS_BACK, say("LEAVE")}});
        return;
    }

    if (ui.take(PRESS_CHAT) || ui.take(PRESS_SQUARE)) {
        show_chat(front);
    }

    ui.hints(
        {{PRESS_ACCEPT, say("CARD"), result.cursor >= 0},
         {PRESS_CIRCLE, say("PLAY AGAIN"), again},
         {PRESS_SQUARE, say("CHAT")},
         {PRESS_BACK, say("LEAVE")}}
    );
}

}  // namespace openrac::mpui::front
