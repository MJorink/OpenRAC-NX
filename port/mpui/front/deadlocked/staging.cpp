// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// STAGING after the disc's pages: a strip of the map with the game's name and rules, the map and the
// mode on a line under it, the contestants in one or two columns, the talk under them, and at the
// right the selected one in 3D over the room's buttons. Two teams have a column each, in their
// colours. Twenty-four players stand in it as two do.

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "mpui/front/deadlocked/kit.h"
#include "mpui/front/deadlocked/screens.h"
#include "mpui/front/screens/parts.h"

namespace openrac::mpui::front::deadlocked {
namespace {

constexpr float kStripBottom = 67.5f;
constexpr float kBodyTop = 98.0f;
constexpr float kHeroWide = 151.0f;
constexpr float kHeroWider = 214.0f;
constexpr float kButton = 20.0f;
constexpr float kTalkHigh = 56.0f;
constexpr float kReadyHigh = 18.0f;
constexpr int kOneColumn = 12;  // The most seats that stand in one column.

// A column of the contestants: who sits there, by their place in the state, then the open seats.
struct Column {
    std::vector<int> people;
    int seats = 0;
    int team = -1;
};

std::vector<Column> make_columns(const openrac_front_state& state) {
    const openrac_front_match& match = state.match;
    const int most = std::max(match.most, state.people_count);

    if (match.team_play != 0 && match.teams == 2) {
        std::vector<Column> out(2);

        for (int n = 0; n < state.people_count; ++n) {
            out[state.people[n].team == 1 ? 1 : 0].people.push_back(n);
        }
        for (int team = 0; team < 2; ++team) {
            Column& column = out[static_cast<std::size_t>(team)];
            column.team = team;
            column.seats = std::max((most + 1 - team) / 2, static_cast<int>(column.people.size()));
        }

        return out;
    }

    const int count = most > kOneColumn ? 2 : 1;
    const int each = (most + count - 1) / count;
    std::vector<Column> out(static_cast<std::size_t>(count));

    for (int n = 0; n < count; ++n) {
        Column& column = out[static_cast<std::size_t>(n)];
        column.seats = std::min(each, most - n * each);

        for (int seat = n * each; seat < std::min((n + 1) * each, state.people_count); ++seat) {
            column.people.push_back(seat);
        }
    }

    return out;
}

// Whether they are ready, or what keeps them.
void draw_mark(Painter& paint, const Area& area, const openrac_front_person& person) {
    if (has(person, OPENRAC_FRONT_AWAY)) {
        paint.icon(Icon::CLOCK, area, 12.0f, theme::kMuted);
    } else if (has(person, OPENRAC_FRONT_LOADING)) {
        paint.icon(Icon::HOURGLASS, area, 11.0f, theme::kWarning);
    } else if (has(person, OPENRAC_FRONT_READY)) {
        paint.icon(Icon::CHECK, area, 13.0f, theme::kFriend);
    }
}

void draw_contestant(
    Front& front,
    const ListRow& row,
    const openrac_front_person* person,
    TextStyle style,
    bool marks
) {
    Painter& paint = front.paint();
    Area line = row.area.inset(4.0f, 0.0f);

    if (person == nullptr) {
        line.cut_left(17.0f);
        paint.text(
            line,
            say("Open slot"),
            style,
            row.item.focused ? theme::kBright : theme::kDisabled.faded(0.8f)
        );
        return;
    }

    const bool lit = row.item.focused;
    draw_mark(paint, line.cut_right(16.0f), *person);

    // A wide column says more of them.
    if (line.w > 182.0f && !has(*person, OPENRAC_FRONT_LOADING)) {
        front.ui().ping(line.cut_right(46.0f), person->ping);
        line.cut_right(6.0f);
        draw_card_icons(front, line.cut_right(36.0f), *person, lit);
        line.cut_right(4.0f);
    }
    if (line.w > 222.0f && !has(*person, OPENRAC_FRONT_LOADING)) {
        paint.text(
            line.cut_right(96.0f),
            person->skin_name,
            style,
            lit ? theme::kBright : theme::kMuted,
            Align::RIGHT
        );
        line.cut_right(6.0f);
    }
    if (has(*person, OPENRAC_FRONT_LOADING)) {
        const std::string part = person->download < 0 ? std::string(say("No map"))
                                                      : std::to_string(person->download) + "%";
        paint.text(line.cut_right(38.0f), part, style, theme::kWarning, Align::RIGHT);
        line.cut_right(4.0f);
    }
    if (has(*person, OPENRAC_FRONT_SECOND_SEAT)) {
        line.cut_left(7.0f);
    }

    Colour colour;
    const Icon mark = person_mark(*person, colour);

    if (mark != Icon::NONE || !marks) {
        paint.icon(mark, line.cut_left(15.0f), 12.0f, colour);
    } else {
        const Area team = line.cut_left(15.0f);
        draw_team(front, {team.middle_x(), team.middle_y()}, person->team, 9.0f);
    }

    line.cut_left(2.0f);
    paint.text(
        line,
        person->name,
        style,
        has(*person, OPENRAC_FRONT_AWAY) ? theme::kMuted : name_colour(person->flags, lit)
    );
}

// Draws the contestants over `area`. Returns the one under the selection, null for none.
const openrac_front_person* draw_contestants(Front& front, const Area& area) {
    const openrac_front_state& state = front.state();
    const openrac_front_match& match = state.match;
    Ui& ui = front.ui();
    Painter& paint = front.paint();
    const std::vector<Column> columns = make_columns(state);
    const float gap = 3.0f * kAcross;
    const auto count = static_cast<float>(columns.size());
    const float wide = (area.w - gap * (count - 1.0f)) / count;
    const bool marks = match.team_play != 0 && match.teams != 2;
    const openrac_front_person* selected_person = nullptr;

    for (std::size_t n = 0; n < columns.size(); ++n) {
        const Column& column = columns[n];
        Area panel{area.x + static_cast<float>(n) * (wide + gap), area.y, wide, area.h};
        const Area head = panel.cut_top(18.0f * kDown);
        Area words = head.inset(8.0f, 0.0f);
        std::string label;
        std::string tally;

        if (column.team >= 0) {
            paint.fill(head, mix({0, 0, 0, 0.8f}, theme::kTeams[column.team].faded(0.8f), 0.42f));
            label = capitals(std::string(team_name(state, column.team)));
            tally = of_text(static_cast<int>(column.people.size()), column.seats);
            draw_team(front, {words.x + 6.0f, words.middle_y()}, column.team, 10.0f);
            words.cut_left(17.0f);
        } else {
            band(paint, head);
            label = n == 0 ? say("PLAYERS") : "";
        }
        if (column.team < 0 && n + 1 == columns.size()) {
            tally = of_text(match.players, match.most);
        }

        paint.text(words, tally, kHeadingText, theme::kGold, Align::RIGHT);
        words.cut_right(paint.width(tally, kHeadingText) + 6.0f);
        paint.text(words, label, kHeadingText, theme::kGold);
        panel.cut_top(1.5f * kDown);
        recess(paint, panel);

        if (column.team >= 0) {
            paint.fill_down(
                panel,
                theme::kTeams[column.team].faded(0.16f),
                theme::kTeams[column.team].faded(0.04f)
            );
        }

        ListSpec spec;
        const std::string name = "seats " + std::to_string(n);
        spec.name = name;
        spec.count = std::max(column.seats, 1);
        // A crowd stands closer, but a finger still needs its row.
        const float least = ui.touch() ? 25.0f : 14.0f;
        spec.pitch = std::clamp(panel.h / static_cast<float>(spec.count), least, kRowHigh * kDown);
        spec.pitch = std::max(spec.pitch, least);
        const auto seated = static_cast<int>(column.people.size());
        spec.key = [&state, &column, seated](int seat) {
            return seat < seated ? state.people[column.people[static_cast<std::size_t>(seat)]].key
                                 : 0xF000u + static_cast<std::uint64_t>(seat);
        };
        // The text of a row as high as the disc's is the disc's, and a lower one's fits it.
        const float small = spec.pitch * 0.92f / look().small_size;
        const TextStyle print{Font::PLAIN, small < theme::kBody ? small : theme::kBody};
        const ListResult result = ui.list(rows_of(panel), spec, [&](const ListRow& row) {
            const openrac_front_person* person =
                row.index < seated
                    ? &state.people[column.people[static_cast<std::size_t>(row.index)]]
                    : nullptr;
            draw_contestant(front, row, person, print, marks);
        });

        if (result.focused && result.cursor < seated) {
            selected_person = &state.people[column.people[static_cast<std::size_t>(result.cursor)]];
        }
        if (result.chosen >= 0) {
            choose_seat(
                front,
                result.chosen < seated ? column.people[static_cast<std::size_t>(result.chosen)]
                                       : state.people_count
            );
        }
    }

    return selected_person;
}

// The strip: the game's name and its rules over the map.
void draw_game_strip(Front& front, const Area& area) {
    const openrac_front_state& state = front.state();
    const openrac_front_match& match = state.match;
    Painter& paint = front.paint();
    draw_shown(paint, map_banner(state.map_plan), area, 4.0f * kAcross / kDown);
    paint.fill_down(area, {0, 0, 0, 0.15f}, {0, 0, 0, 0.62f});
    Area words = area.inset(10.0f, 3.0f);
    Area rules = words.cut_bottom(18.0f);
    const std::string host = say("Host: {0}", match.host_name);
    const float host_wide = std::min(paint.width(host, kSmallText) + 1.0f, words.w * 0.42f);
    paint.text(words.cut_right(host_wide), host, kSmallText, theme::kGold, Align::RIGHT);
    words.cut_right(24.0f);
    const float wide = paint.text(words, match.name, {Font::PLAIN, 15.5f}, theme::kGold);

    if (match.locked != 0) {
        paint.icon(
            Icon::LOCK, {words.x + wide + 5.0f, words.y, 14.0f, words.h}, 13.0f, theme::kGold
        );
    }

    if (state.voice_trouble[0] != 0) {
        paint.icon(Icon::MICROPHONE_OFF, rules.cut_left(16.0f), 12.0f, theme::kWarning);
        draw_sliding(front, rules, state.voice_trouble, kSmallText, theme::kWarning);
        return;
    }

    std::string text = minutes_text(match.minutes);

    if (match.rules[0] != 0) {
        text += std::string(", ") + match.rules;
    }
    if (match.voice[0] != 0) {
        text += ", " + say("Voice: {0}", match.voice);
    }

    draw_sliding(front, rules, text, kSmallText, theme::kGold);
}

// The contestant at the right: the figure, the name over it and the skin and the team under it.
void draw_selected(Front& front, const Area& area, const openrac_front_person& person) {
    const openrac_front_state& state = front.state();
    Painter& paint = front.paint();
    draw_art(paint, ART_HERO, area);
    Area words = area.inset(8.0f, 3.0f);
    Area name = words.cut_top(20.0f);
    const Area facts = words.cut_bottom(17.0f);
    const bool teams = state.match.team_play != 0 && person.team >= 0;

    // The figure stands in a glow of the team's colour.
    if (teams) {
        const Colour tone = theme::kTeams[std::min(person.team, 9)];
        paint.fill_down(
            {area.x, area.y + area.h * 0.45f, area.w, area.h * 0.55f},
            tone.faded(0.0f),
            tone.faded(0.30f)
        );
    }

    paint.hero(0, person.skin, std::max(person.team, 0), words);
    paint.fill_down({area.x, area.y, area.w, 24.0f}, {0, 0, 0, 0.55f}, {0, 0, 0, 0.15f});
    paint.fill_down(
        {area.x, facts.y - 6.0f, area.w, area.bottom() - facts.y + 6.0f},
        {0, 0, 0, 0.0f},
        {0, 0, 0, 0.7f}
    );
    draw_card_icons(front, name.cut_right(36.0f), person, false);
    paint.text(name, person.name, kBodyText, name_colour(person.flags, false));
    Area foot = facts;

    if (teams) {
        const std::string_view team = team_name(state, person.team);
        const float wide = std::min(paint.width(team, kSmallText) + 1.0f, foot.w * 0.45f);
        paint.text(foot.cut_right(wide), team, kSmallText, theme::kGold);
        const Area mark = foot.cut_right(16.0f);
        draw_team(front, {mark.middle_x(), mark.middle_y()}, person.team, 9.0f);
    }

    paint.text(foot, person.skin_name, kSmallText, theme::kGold);
}

}  // namespace

void draw_ready(Front& front, const Area& area) {
    const openrac_front_match& match = front.state().match;
    Painter& paint = front.paint();
    band(paint, area);
    Area line = area.inset(8.0f, 0.0f);

    // The countdown replaces both the ready count and the host's hint.
    if (match.countdown >= 0) {
        const float pulse =
            0.6f + 0.4f * static_cast<float>(std::cos(std::fmod(front.ui().time(), 1.0) * 6.2832));
        paint.fill(area, steel_colour(0x801F1CA3u).faded(pulse));
        paint.text(line, countdown_text(match), kHeadingText, theme::kGold, Align::CENTRE);
        return;
    }

    line.cut_left(
        paint.text(
            line,
            ready_text(match),
            kHeadingText,
            everyone_ready(match) ? theme::kFriend : theme::kGold
        )
        + 12.0f
    );
    bool map = false;
    const std::string wait = room_wait_text(match, map);
    paint.text(line, wait, kSmallText, map ? theme::kWarning : theme::kGold, Align::RIGHT);
}

Frame draw_staging_page(Front& front, std::string_view title) {
    const openrac_front_state& state = front.state();
    const openrac_front_match& match = state.match;
    Memory& memory = front.memory();
    Painter& paint = front.paint();
    const float right = inner_right(paint);
    const float hero_left = right - (front.wide() ? kHeroWider : kHeroWide);
    const float list_right = hero_left - 3.0f;
    const Frame frame = draw_page(front.ui(), title);

    draw_game_strip(front, px(kLeft, kTop, right, kStripBottom));
    Area line = px(kLeft, 70.5f, right, 88.5f);
    recess(paint, line);
    line = line.inset(8.0f, 0.0f);
    const float mode = second_width(
        paint.width(match.map_name, kBodyText) + 1.0f,
        paint.width(match.mode_name, kBodyText) + 1.0f,
        line.w - 12.0f
    );
    paint.text(line.cut_right(mode), match.mode_name, kBodyText, theme::kGold, Align::RIGHT);
    line.cut_right(12.0f);
    paint.text(line, match.map_name, kBodyText, theme::kGold);
    band(paint, px(kLeft, 91.0f, right, 95.0f));

    // ---- The room's buttons, first: the selection starts on them ----

    constexpr std::array kCommands{RoomCommand::GO, RoomCommand::SKIN, RoomCommand::INVITE};
    const float buttons_top = kBottom - static_cast<float>(kCommands.size()) * (kButton + 2.0f);
    const Area hero = px(hero_left, kBodyTop, right, buttons_top - 1.0f);

    for (std::size_t n = 0; n < kCommands.size(); ++n) {
        const float top = buttons_top + 2.0f + static_cast<float>(n) * (kButton + 2.0f);
        const Area place = px(hero_left, top, right, top + kButton);
        recess(paint, place);
        draw_room_command(front, kCommands[n], rows_of(place).inset(0.0f, -1.0f));

        // START waits for the others; whoever stands on it stays there.
        if (kCommands[n] == RoomCommand::GO) {
            front.ui().keep_reachable();
        }
    }

    // ---- The contestants and the talk ----

    const float talk_top = kBottom - kTalkHigh;
    const float ready_top = talk_top - kReadyHigh - 2.0f;
    const openrac_front_person* selected_person =
        draw_contestants(front, px(kLeft, kBodyTop, list_right, ready_top - 3.0f));
    draw_ready(front, px(kLeft, ready_top, list_right, ready_top + kReadyHigh));
    Area talk = px(kLeft, talk_top, list_right, kBottom);
    recess(paint, talk);
    const Area entry = talk.cut_bottom(20.0f * kDown).inset(3.0f, 1.0f);
    draw_chat_lines(front, talk, "room talk");
    draw_chat_entry(front, entry, "room entry");

    // ---- The one last selected, until then the player ----

    if (selected_person != nullptr) {
        memory.seat = selected_person->key;
    }

    const openrac_front_person* shown = &state.me;

    for (int n = 0; n < state.people_count; ++n) {
        const openrac_front_person& person = state.people[n];

        if (person.key == memory.seat) {
            shown = &person;
            break;
        }
        if (shown == &state.me && has(person, OPENRAC_FRONT_SELF)) {
            shown = &person;
        }
    }

    draw_selected(front, hero, *shown);
    take_room_presses(front, selected_person, true);

    return frame;
}

}  // namespace openrac::mpui::front::deadlocked
