// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// STAGING: the game about to start, its players by team, and the room's talk. A 16:9 picture shows
// the talk beside the players; a 4:3 one shows its last line and opens the rest over the screen.

#include <algorithm>
#include <array>
#include <cmath>
#include <string>

#include "mpui/front/screens/parts.h"

namespace openrac::mpui::front {
namespace {

// The columns at the right of the player table.
struct Columns {
    float ready;
    float skin;
    float team;
    float ping;
    float card;
};

// The game in a box of its own, its name, what is played and by which rules, and beside it the
// commands of the room in theirs.
void draw_game(Front& front, Area area) {
    const openrac_front_state& state = front.state();
    const openrac_front_match& match = state.match;
    Ui& ui = front.ui();
    Painter& paint = front.paint();
    CommandBox commands(ui, area.cut_right(front.wide() ? 196.0f : 168.0f), 4);

    area.cut_right(theme::kGap);
    Area box = draw_text_box(ui, area);

    Area title = box.cut_top(theme::kRow);

    const float wide = paint.text(
        {title.x, title.y, title.w - 16.0f, title.h}, match.name, kNameText, theme::kBright
    );

    if (match.locked != 0) {
        paint.icon(
            Icon::LOCK, {title.x + wide + 5.0f, title.y, 13.0f, title.h}, 12.0f, theme::kGold
        );
    }

    paint.text(
        box.cut_top(17.0f),
        std::string(match.map_name) + ", " + match.mode_name,
        kBodyText,
        theme::kGold
    );

    // The host and the voice chat share a line, which leaves the rules two. The host's name is worth
    // more than how the voice chat is set.
    const Area last = box.cut_bottom(state.local != 0 ? 0.0f : 15.0f);

    const std::string host =
        match.host_name[0] != 0 ? say("Host: {0}", match.host_name) : std::string();
    const std::string voice = match.voice[0] != 0 ? say("Voice: {0}", match.voice) : std::string();
    const float both = paint.width(host, kSmallText) + theme::kPad + paint.width(voice, kSmallText);

    paint.text(last, host, kSmallText, theme::kMuted);

    if (both <= last.w) {
        paint.text(last, voice, kSmallText, theme::kMuted, Align::RIGHT);
    }

    if (state.voice_trouble[0] != 0 && box.h >= 14.0f) {
        Area line = box.cut_bottom(15.0f);

        paint.icon(Icon::MICROPHONE_OFF, line.cut_left(15.0f), 11.0f, theme::kWarning);
        paint.text(line, state.voice_trouble, kSmallText, theme::kWarning);
    }

    const std::string rules =
        minutes_text(match.minutes) + (match.rules[0] != 0 ? ", " : "") + match.rules;
    paint.wrapped(box, rules, kSmallText, theme::kMuted, 15.0f);

    // Local play invites nobody. Online the player has the profile they logged in with.
    constexpr std::array kLocal{
        RoomCommand::GO, RoomCommand::SKIN, RoomCommand::PROFILE, RoomCommand::LEAVE
    };
    constexpr std::array kOnline{
        RoomCommand::GO, RoomCommand::INVITE, RoomCommand::SKIN, RoomCommand::LEAVE
    };

    for (const RoomCommand command : state.local != 0 ? kLocal : kOnline) {
        draw_room_command(front, command, commands.row());
    }
}

void draw_seat(
    Front& front, const ListRow& row, const openrac_front_person* person, const Columns& columns
) {
    Painter& paint = front.paint();
    Area line = row.area.inset(theme::kPad * 0.35f, 0.0f);

    if (person == nullptr) {
        line.cut_left(20.0f);
        paint.text(line, say("Open slot"), kBodyText, theme::kMuted.faded(0.7f));
        return;
    }

    const bool lit = row.item.focused;
    const Colour tone = lit ? theme::kBright : theme::kGold;
    const Area ready = line.cut_right(columns.ready);

    if (has(*person, OPENRAC_FRONT_AWAY)) {
        paint.icon(Icon::CLOCK, ready, 13.0f, theme::kMuted);
    } else if (has(*person, OPENRAC_FRONT_LOADING)) {
        paint.icon(Icon::HOURGLASS, ready, 12.0f, theme::kWarning);
    } else if (has(*person, OPENRAC_FRONT_READY)) {
        paint.icon(Icon::CHECK, ready, 14.0f, theme::kFriend);
    }

    const Area skin = line.cut_right(columns.skin);

    // Who still gets the room's map shows how far that is where the skin stands.
    if (has(*person, OPENRAC_FRONT_LOADING)) {
        const std::string part = person->download < 0
                                     ? std::string(say("No map"))
                                     : say("Map {0}%", std::to_string(person->download));
        paint.text(skin, part, kBodyText, theme::kWarning, Align::CENTRE);
    } else {
        paint.text(skin, person->skin_name, kBodyText, tone, Align::CENTRE);
    }

    const Area team = line.cut_right(columns.team);

    if (front.state().match.team_play != 0) {
        draw_team(front, {team.middle_x(), team.middle_y()}, person->team, 10.0f);
    }

    if (columns.ping > 0.0f) {
        front.ui().ping(line.cut_right(columns.ping), person->ping);
        line.cut_right(8.0f);
    }

    draw_card_icons(front, line.cut_right(columns.card), *person, lit);
    line.cut_right(4.0f);

    // A second player on one console stands a little in, under the first.
    if (has(*person, OPENRAC_FRONT_SECOND_SEAT)) {
        line.cut_left(8.0f);
    }

    Colour colour;
    const Icon mark = person_mark(*person, colour);

    paint.icon(mark, line.cut_left(16.0f), 13.0f, colour);
    line.cut_left(4.0f);
    draw_name(
        front,
        line,
        *person,
        has(*person, OPENRAC_FRONT_AWAY) ? theme::kMuted : name_colour(person->flags, lit)
    );
}

// What the room waits for before its map can be played, "" when everyone has it.
std::string map_wait_text(const openrac_front_match& match) {
    switch (match.map_wait) {
        case OPENRAC_FRONT_MAP_OWN:
            return say("Getting the map: {0}%", std::to_string(match.download));
        case OPENRAC_FRONT_MAP_FAILED:
            return say("Could not get the map. Trying again");
        case OPENRAC_FRONT_MAP_OTHERS:
            return say("Waiting for others to get the map");
        default:
            return "";
    }
}

// The line under the table in local play: how the second player joins.
void draw_local_footer(Front& front, Area line) {
    const openrac_front_match& match = front.state().match;
    Ui& ui = front.ui();

    const char* text = match.most < 2 ? say("Two players cannot share the screen on this map.")
                       : match.players < match.most
                           ? say("A second player can join with another controller.")
                           : say("Everyone is ready");

    line = line.inset(3.0f, 0.0f);

    // The button is a controller's: a keyboard's key would name the wrong one.
    if (match.players < match.most && ui.input().device != Device::KEYBOARD) {
        constexpr float kCue = 14.0f;

        line.cut_left(
            ui.prompt({line.x, line.middle_y() - kCue * 0.5f}, kCue, PRESS_CIRCLE) + 5.0f
        );
    }

    front.paint().text(line, text, kSmallText, theme::kMuted, Align::CapsLeft);
}

// The line under the table: how many are ready, or the seconds until the start.
void draw_footer(Front& front, Area line) {
    const openrac_front_state& state = front.state();
    const openrac_front_match& match = state.match;
    Ui& ui = front.ui();
    Painter& paint = front.paint();

    if (match.countdown >= 0) {
        const float pulse =
            0.7f + 0.3f * static_cast<float>(std::cos(std::fmod(ui.time(), 1.0) * 6.2832));
        const std::string text = countdown_text(match);
        paint.fill(line, theme::kBar.faded(0.4f * pulse));
        paint.text(line, text, kHeadingText, theme::kBright, Align::CENTRE);
        return;
    }

    const std::string ready = ready_text(match);
    const bool all = everyone_ready(match);

    line.cut_left(
        paint.text(line.inset(3.0f, 0.0f), ready, kHeadingText, all ? theme::kFriend : theme::kGold)
        + 14.0f
    );

    const std::string map_wait = map_wait_text(match);

    // At 4:3 the newest line of talk stands here, with the way to the rest.
    if (!front.wide()) {
        const Item open = ui.item(make_id("open talk"), line);
        const float wide = paint.width(say("CHAT"), kHeadingText);

        paint.text(
            line.cut_right(wide + 3.0f),
            say("CHAT"),
            kHeadingText,
            open.focused ? theme::kBright : theme::kGold,
            Align::CapsLeft
        );
        const float cue = ui.prompt_width(14.0f, PRESS_CHAT);
        const Area place = line.cut_right(cue + 5.0f);

        ui.prompt({place.x, place.middle_y() - 7.0f}, 14.0f, PRESS_CHAT);
        line.cut_right(6.0f);

        if (!map_wait.empty()) {
            paint.text(line, map_wait, kSmallText, theme::kWarning);
        } else if (state.line_count > 0) {
            const openrac_front_line& last = state.lines[state.line_count - 1];
            const bool fresh = last.id > front.memory().seen_line;

            const std::string text = last.name[0] != 0 ? std::string(last.name) + ": " + last.text
                                                       : std::string(last.text);
            paint.text(line, text, kSmallText, fresh ? theme::kFriend : theme::kMuted);
        }

        if (open.chosen) {
            front.show(Popup::CHAT);
        }

        return;
    }

    bool map = false;
    const std::string wait = room_wait_text(match, map);
    paint.text(
        line.inset(3.0f, 0.0f),
        wait,
        kSmallText,
        map ? theme::kWarning : theme::kMuted,
        Align::RIGHT
    );
}

}  // namespace

void draw_room_command(Front& front, RoomCommand command, const Area& row) {
    const openrac_front_state& state = front.state();
    const openrac_front_match& match = state.match;
    Ui& ui = front.ui();

    switch (command) {
        case RoomCommand::GO: {
            const bool ready = has(state.me, OPENRAC_FRONT_READY);
            const char* label = match.host != 0 ? say("START GAME")
                                : ready         ? say("NOT READY")
                                                : say("READY");
            ui.focus_first(make_id(label));

            if (match.host != 0) {
                if (ui.command(row, label, match.can_start != 0)) {
                    front.send(OPENRAC_FRONT_DO_START);
                }
            } else if (ui.command(
                           row, label, match.can_ready != 0, ready ? theme::kGold : theme::kFriend
                       )) {
                front.send(OPENRAC_FRONT_DO_READY);
            }
            break;
        }
        case RoomCommand::INVITE: {
            // Guests have no friends list to invite from.
            const bool social = state.social != 0;
            const char* label = social ? say("INVITE PLAYER") : say("SIGN IN TO INVITE");

            // A guest can read the hint but cannot open the list.
            if (ui.command(row, label, social)) {
                front.show(Popup::INVITE);
            }

            break;
        }
        case RoomCommand::SKIN:
            if (ui.command(row, match.team_play != 0 ? say("TEAM AND SKIN") : say("SKIN"))) {
                front.memory().person_seat = 0;
                front.show(Popup::PICKER);
            }
            break;
        case RoomCommand::PROFILE:
            if (ui.command(row, say("PROFILE"), state.profile_count > 0)) {
                front.memory().person_seat = 0;
                front.show(Popup::PROFILE);
            }
            break;
        case RoomCommand::LEAVE:
            if (ui.command(row, say("LEAVE GAME"))) {
                front.back();
            }
            break;
    }
}

// Opens the card, picker or invitation for a seat in this room.
void choose_seat(Front& front, int index) {
    const openrac_front_state& state = front.state();

    if (index >= state.people_count) {
        // An open seat and the Invite button both need the launcher's friends list.
        if (state.local == 0 && state.social != 0) {
            front.show(Popup::INVITE);
        } else {
            front.ui().sound(SOUND_DENIED);
        }
    } else if (has(state.people[index], OPENRAC_FRONT_SELF)) {
        front.memory().person_seat = has(state.people[index], OPENRAC_FRONT_SECOND_SEAT) ? 1 : 0;
        front.show(Popup::PICKER);
    } else {
        front.show_person(state.people[index]);
    }
}

std::string countdown_text(const openrac_front_match& match) {
    return match.countdown < 0   ? std::string()
           : match.countdown > 0 ? say("STARTS IN {0}", std::to_string(match.countdown))
                                 : std::string(say("STARTING"));
}

std::string ready_text(const openrac_front_match& match) {
    return say("READY {0}", of_text(match.ready, match.players));
}

bool everyone_ready(const openrac_front_match& match) {
    return match.players > 0 && match.ready >= match.players;
}

std::string room_wait_text(const openrac_front_match& match, bool& map) {
    std::string wait = map_wait_text(match);
    map = !wait.empty();

    // The map must be available even when the host plays alone.
    if (map) {
        return wait;
    }

    // A joining guest can hold up START before the next row appears.
    if (match.players == 1 && match.host != 0 && match.can_start != 0) {
        return say("You may start alone");
    }

    // Wait for the missing player even if every visible row is ready.
    if (match.players <= 1 || (match.host != 0 && match.can_start == 0 && everyone_ready(match))) {
        return say("Waiting for players");
    }

    // Each guest has a READY button until the countdown starts.
    if (!everyone_ready(match)) {
        return say("Waiting for everyone to be ready");
    }

    // Only the host can start the countdown.
    return match.host != 0 ? say("Everyone is ready") : say("Waiting for the host to start");
}

void take_room_presses(Front& front, const openrac_front_person* selected, bool chat_here) {
    const openrac_front_state& state = front.state();
    const openrac_front_match& match = state.match;
    Ui& ui = front.ui();

    // Nobody is there to talk to or to wait for in local play.
    if (state.local != 0) {
        if (ui.take(PRESS_START)) {
            ui.sound(SOUND_SELECT);
            front.send(OPENRAC_FRONT_DO_START);
        }

        ui.hints(
            {{PRESS_ACCEPT, say(selected != nullptr ? "EDIT" : "SELECT")},
             {PRESS_BACK, say("LEAVE")}}
        );
        return;
    }

    const bool ready = has(state.me, OPENRAC_FRONT_READY);

    if (ui.take(PRESS_CIRCLE) && match.can_ready != 0) {
        ui.sound(SOUND_SELECT);
        front.send(OPENRAC_FRONT_DO_READY);
    }

    if (ui.take(PRESS_START) && match.host != 0) {
        ui.sound(match.can_start != 0 ? SOUND_SELECT : SOUND_DENIED);

        if (match.can_start != 0) {
            front.send(OPENRAC_FRONT_DO_START);
        }
    }

    if (ui.take(PRESS_CHAT)) {
        if (chat_here) {
            ui.focus(make_id("room entry"));
            ui.edit("room entry");
        } else {
            show_chat(front);
        }
    }

    const char* choose = selected == nullptr                  ? say("SELECT")
                         : has(*selected, OPENRAC_FRONT_SELF) ? say("EDIT")
                                                              : say("OPEN CARD");
    // At 4:3 the longer words do not fit beside QUICK CHAT.
    const char* unready = front.wide() ? "NOT READY" : "UNREADY";

    ui.hints(
        {{PRESS_ACCEPT, choose},
         {PRESS_CIRCLE,
          say(ready && match.can_ready != 0 ? unready : "READY"),
          match.can_ready != 0},
         {PRESS_R1, say(front.wide() ? "QUICK CHAT" : "CHAT")},
         {PRESS_BACK, say("LEAVE")}}
    );
}

void draw_staging(Front& front, Area body) {
    const openrac_front_state& state = front.state();
    const openrac_front_match& match = state.match;
    Ui& ui = front.ui();
    Painter& paint = front.paint();
    const bool wide = front.wide();

    Area top = body.cut_top(106.0f);

    body.cut_top(theme::kGap);
    // Nobody is there to talk to in local play.
    const bool talks = state.local == 0;
    const Area picture = top.cut_right(wide ? 236.0f : 150.0f);

    top.cut_right(theme::kGap);
    draw_game(front, top);
    draw_framed_picture(front, picture, state.map_picture);

    if (wide && talks) {
        Area talk = body.cut_right(236.0f);

        body.cut_right(theme::kGap);
        talk = draw_heading(
            ui,
            draw_box(ui, talk),
            say("CHAT"),
            front.memory().team_chat ? say("Your team") : say("Everyone")
        );
        const Area entry = talk.cut_bottom(23.0f);

        talk.cut_bottom(4.0f);
        draw_chat_lines(front, talk, "room talk");
        draw_chat_entry(front, entry, "room entry");
    }

    // ---- The players ----

    const Columns columns = !talks ? Columns{24.0f, wide ? 160.0f : 110.0f, 90.0f, 0.0f, 0.0f}
                            : wide ? Columns{22.0f, 98.0f, 80.0f, 44.0f, 36.0f}
                                   : Columns{24.0f, 96.0f, 80.0f, 46.0f, 40.0f};
    Area table = draw_box(ui, body);

    if (talks) {
        draw_footer(front, table.cut_bottom(23.0f));
    } else {
        draw_local_footer(front, table.cut_bottom(23.0f));
    }

    table.cut_bottom(3.0f);
    Area head = Area{table.x, table.y, table.w, theme::kRow}.inset(theme::kPad * 0.35f, 0.0f);
    const Area rows = draw_heading(ui, table, "");

    head.cut_right(columns.ready);
    constexpr TextStyle kColumn{Font::WIDE, 13.0f};

    paint.text(
        head.cut_right(columns.skin).inset(3.0f, 0.0f),
        say("SKIN"),
        kColumn,
        theme::kGold,
        Align::CENTRE
    );
    paint.text(
        head.cut_right(columns.team).inset(3.0f, 0.0f),
        match.team_play != 0 ? say("TEAM") : "",
        kColumn,
        theme::kGold,
        Align::CENTRE
    );
    paint.text(
        head, say("PLAYERS {0}", of_text(match.players, match.most)), kHeadingText, theme::kGold
    );

    ListSpec spec;

    spec.name = "seats";
    // Ten slots at least, and one more to invite somebody into while there is room.
    spec.count =
        std::max(std::min(state.people_count + 1, match.most), std::clamp(match.most, 1, 10));
    spec.count = std::max(spec.count, state.people_count);
    // A crowd stands closer, but a finger still needs its row.
    const float least = ui.touch() ? 25.0f : 20.0f;
    spec.pitch = std::clamp(
        rows.h / static_cast<float>(spec.count),
        least,
        std::max(least, std::min(theme::kRow, rows.h / 8.0f))
    );
    spec.key = [&state](int n) {
        return n < state.people_count ? state.people[n].key
                                      : 0xF000u + static_cast<std::uint64_t>(n);
    };
    const ListResult result = ui.list(rows, spec, [&](const ListRow& row) {
        draw_seat(
            front, row, row.index < state.people_count ? &state.people[row.index] : nullptr, columns
        );
    });
    const openrac_front_person* selected = result.focused && result.cursor < state.people_count
                                               ? &state.people[result.cursor]
                                               : nullptr;

    if (result.chosen >= 0) {
        choose_seat(front, result.chosen);
    }

    take_room_presses(front, selected, wide);
}

namespace {

// Returns the own player on seat `seat` of this console, or null when nobody sits there.
const openrac_front_person* own_seat(const openrac_front_state& state, int seat) {
    for (int n = 0; n < state.people_count; ++n) {
        const openrac_front_person& person = state.people[n];

        if (has(person, OPENRAC_FRONT_SELF)
            && has(person, OPENRAC_FRONT_SECOND_SEAT) == (seat == 1)) {
            return &person;
        }
    }

    return nullptr;
}

}  // namespace

void draw_picker_popup(Front& front) {
    const openrac_front_state& state = front.state();
    const int seat = front.memory().person_seat;
    Ui& ui = front.ui();
    Painter& paint = front.paint();
    const bool teams = state.match.team_play != 0 && state.match.teams > 1;
    const float high = !teams ? 270.0f : state.match.teams > 8 ? 336.0f : 306.0f;
    Area area =
        begin_popup(front, "picker", 400.0f, high, teams ? say("TEAM AND SKIN") : say("SKIN"));

    // The own row of this seat says what is worn now.
    const openrac_front_person* own = own_seat(state, seat);

    own = own != nullptr ? own : &state.me;

    // The teams stand side by side, each with its mark, at most four in a row.
    if (teams) {
        constexpr int kAcross = 4;
        const int count = std::min(state.match.teams, OPENRAC_FRONT_TEAMS);
        const float wide = area.w / static_cast<float>(std::min(count, kAcross));
        Area strip;

        for (int team = 0; team < count; ++team) {
            if (team % kAcross == 0) {
                strip = area.cut_top(30.0f);
            }

            const Area cell = strip.cut_left(wide).inset(2.0f, 1.0f);

            const Item it =
                ui.item(make_id("team", static_cast<std::uint64_t>(team)), cell, true, false);
            const bool mine = own->team == team;

            const auto count_on = std::count_if(
                state.people, state.people + state.people_count, [team](const auto& person) {
                    return person.team == team;
                }
            );
            paint.outline(cell, theme::kLine.faded(mine ? 2.0f : 1.0f));

            if (it.focused) {
                paint.fill(cell.inset(4.0f, 4.0f), theme::kBar);
            }

            draw_team(front, {cell.x + 13.0f, cell.middle_y()}, team, 10.0f);
            Area words = cell.inset(theme::kPad, 0.0f);

            words.cut_left(15.0f);
            paint.text(
                words.cut_right(look().text_size > 1.0f ? 20.0f : 12.0f),
                std::to_string(count_on),
                kSmallText,
                theme::kMuted,
                Align::RIGHT
            );
            paint.text(
                words, team_name(state, team), kBodyText, mine ? theme::kBright : theme::kGold
            );

            if (it.chosen && !mine) {
                front.send(OPENRAC_FRONT_DO_TEAM, seat, team);
            }
        }

        area.cut_top(6.0f);
    }

    ListSpec spec;

    spec.name = "skins";
    spec.count = state.skin_count;
    spec.key = [&state](int n) {
        return static_cast<std::uint64_t>(state.skin_ids[n]) + 1;
    };
    spec.empty = say("No skin to choose here");
    const ListResult result = ui.list(area, spec, [&](const ListRow& row) {
        const bool worn = state.skin_ids[row.index] == own->skin;
        Area line = row.area.inset(theme::kPad * 0.5f, 0.0f);

        if (worn) {
            paint.icon(Icon::CHECK, line.cut_right(16.0f), 13.0f, theme::kFriend);
        }

        paint.text(
            line,
            state.skins[row.index],
            kBodyText,
            row.item.focused ? theme::kBright
            : worn           ? theme::kFriend
                             : theme::kGold
        );
    });

    if (result.chosen >= 0) {
        front.send(OPENRAC_FRONT_DO_SKIN, seat, state.skin_ids[result.chosen]);
    }

    const bool profiles = state.local != 0 && state.profile_count > 0;

    ui.hints({{PRESS_ACCEPT, say("WEAR")}, {PRESS_BACK, say("DONE")}});

    if (profiles) {
        ui.add_hint({PRESS_SQUARE, say("PROFILE")});
    }

    if (profiles && ui.take(PRESS_SQUARE)) {
        ui.sound(SOUND_SELECT);
        front.close_popup();
        front.show(Popup::PROFILE);
    }

    if (ui.take(PRESS_BACK)) {
        ui.sound(SOUND_BACK);
        front.close_popup();
    }

    ui.end_layer();
}

void draw_profile_popup(Front& front) {
    const openrac_front_state& state = front.state();
    const int seat = front.memory().person_seat;
    const openrac_front_person* own = own_seat(state, seat);
    const int current = own != nullptr ? own->profile : -1;
    Ui& ui = front.ui();
    Painter& paint = front.paint();
    const Area area = begin_popup(front, "profiles", 340.0f, 250.0f, say("PROFILE"));

    ListSpec spec;

    // The first row is no profile, so a profile's row is one after its number.
    spec.name = "profiles";
    spec.count = state.profile_count + 1;
    const ListResult result = ui.list(area, spec, [&](const ListRow& row) {
        const int profile = row.index - 1;
        const bool used = profile == current;
        Area line = row.area.inset(theme::kPad * 0.5f, 0.0f);

        if (used) {
            paint.icon(Icon::CHECK, line.cut_right(16.0f), 13.0f, theme::kFriend);
        }

        paint.text(
            line,
            profile < 0 ? say("No profile") : state.profiles[profile],
            kBodyText,
            row.item.focused ? theme::kBright
            : used           ? theme::kFriend
                             : theme::kGold
        );
    });

    if (result.chosen >= 0) {
        front.send(OPENRAC_FRONT_DO_PROFILE, seat, result.chosen - 1);
        front.close_popup();
    }

    ui.hints({{PRESS_ACCEPT, say("SELECT")}, {PRESS_BACK, say("BACK")}});

    if (ui.take(PRESS_BACK)) {
        ui.sound(SOUND_BACK);
        front.close_popup();
    }

    ui.end_layer();
}

}  // namespace openrac::mpui::front
