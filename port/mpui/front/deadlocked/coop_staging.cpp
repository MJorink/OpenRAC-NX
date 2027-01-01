// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The room of a campaign with others: the planet along the top, a card for each seat as the disc's
// staging for one console has them, P1 to P4, and under them the planet's missions, the talk, how
// hard it is and the room's buttons. A free seat invites a friend.

#include <algorithm>
#include <array>
#include <cmath>
#include <string>

#include "mpui/front/deadlocked/kit.h"
#include "mpui/front/deadlocked/screens.h"
#include "mpui/front/screens/parts.h"

namespace openrac::mpui::front::deadlocked {
namespace {

constexpr float kStripBottom = 67.5f;
constexpr float kBodyTop = 98.0f;
constexpr float kLabelHigh = 18.0f;
constexpr float kCardsBottom = 236.0f;
constexpr float kReadyBottom = 257.0f;
constexpr float kButton = 23.0f;
constexpr int kSeats = 4;  // The most cards that stand side by side.
constexpr float kStar = 11.0f;
constexpr float kMissionRows = 5.0f;
constexpr float kPi2 = 6.2832f;

// The planet along the top, who hosts and who may come in.
void draw_room_strip(Front& front, const Area& area) {
    const openrac_front_state& state = front.state();
    const openrac_front_coop& coop = state.coop;
    Painter& paint = front.paint();

    if (coop.planet.banner != 0) {
        draw_shown(paint, coop.planet.banner, area, kStripShape);
    } else {
        draw_art(paint, ART_STRIP, area);
    }

    paint.fill_down(area, {0, 0, 0, 0.1f}, {0, 0, 0, 0.7f});
    Area line = area.inset(10.0f, 3.0f);
    line = line.cut_bottom(18.0f);
    const std::string host = say("Host: {0}", state.match.host_name);
    paint.text(
        line.cut_right(std::min(paint.width(host, kSmallText) + 1.0f, line.w * 0.45f)),
        host,
        kSmallText,
        theme::kGold,
        Align::RIGHT
    );
    line.cut_right(12.0f);

    if (state.voice_trouble[0] != 0) {
        paint.icon(Icon::MICROPHONE_OFF, line.cut_left(16.0f), 12.0f, theme::kWarning);
        draw_sliding(front, line, state.voice_trouble, kSmallText, theme::kWarning);
    } else {
        line.cut_left(paint.text(line, coop.access, kSmallText, theme::kGold) + 14.0f);

        if (coop.code[0] != 0) {
            paint.text(line, say("Code: {0}", coop.code), kSmallText, theme::kWarning);
        }
    }
}

// The colour of a player's place: their team's, which the suit has too.
Colour place_colour(const openrac_front_person& person, int place) {
    const int team = person.team >= 0 ? person.team : place;

    return theme::kTeams[static_cast<std::size_t>(std::clamp(team, 0, 9))];
}

// The foot of a card, as the disc's staging prints it: "P1", large, and beside it what the player
// does.
void draw_card_foot(
    Painter& paint, const Area& bar, int place, Colour tone, std::string_view state, Colour ink
) {
    Area line = bar.inset(7.0f, 0.0f);
    constexpr TextStyle kLarge{Font::PLAIN, 16.0f};
    const std::string number = say("P{0}", std::to_string(place + 1));
    paint.fill(bar, {0, 0, 0, 0.55f});
    paint.fill({bar.x, bar.bottom() - 2.0f, bar.w, 2.0f}, tone);
    line.cut_left(paint.text(line, number, kLarge, tone) + 7.0f);
    // Long words print small before they are cut.
    const bool fits = paint.width(state, kBodyText) * 0.8f <= line.w;
    paint.text(line, state, fits ? kBodyText : kSmallText, ink, Align::RIGHT);
}

// A player's card: the name, the hero in their suit and colour, the suit's name with the round trip,
// and whether they are ready.
Item draw_player(Front& front, const Area& panel, const openrac_front_person& person, int place) {
    Ui& ui = front.ui();
    Painter& paint = front.paint();
    const Item item = ui.item(make_id("co-op seat", person.key), panel, true, false);
    const bool lit = item.focused;
    const bool away = has(person, OPENRAC_FRONT_AWAY);
    const bool ready = has(person, OPENRAC_FRONT_READY);
    const Colour tone = place_colour(person, place);
    draw_art(paint, ART_HERO, panel);
    paint.fill_down(
        {panel.x, panel.y + panel.h * 0.4f, panel.w, panel.h * 0.6f},
        tone.faded(0.0f),
        tone.faded(0.32f)
    );
    Area rest = panel;
    const Area head = rest.cut_top(21.0f);
    const Area bar = rest.cut_bottom(23.0f);
    Area suit = rest.cut_bottom(17.0f);
    paint.hero(place, person.skin, std::max(person.team, 0), rest.inset(4.0f, 0.0f));

    if (away) {
        paint.fill(panel, {0, 0, 0, 0.5f});
    }

    paint.fill(head, {0, 0, 0, 0.55f});
    Area name = head.inset(7.0f, 0.0f);
    Colour colour;

    if (const Icon mark = person_mark(person, colour); mark != Icon::NONE) {
        paint.icon(mark, name.cut_left(16.0f), 12.0f, colour);
    }

    paint.text(name, person.name, kBodyText, name_colour(person.flags, lit));
    suit = suit.inset(7.0f, 0.0f);
    ui.ping(suit.cut_right(44.0f), person.ping);
    suit.cut_right(4.0f);

    if (panel.w > 180.0f) {
        draw_card_icons(front, suit.cut_right(36.0f), person, lit);
        suit.cut_right(4.0f);
    }

    paint.text(suit, person.skin_name, kSmallText, theme::kGold);
    const bool loads = has(person, OPENRAC_FRONT_LOADING) && person.download >= 0;
    const std::string state = away    ? std::string(say("Connection lost"))
                              : loads ? say("Loading {0}%", std::to_string(person.download))
                              : ready ? std::string(say("READY"))
                                      : std::string(say("NOT READY"));
    draw_card_foot(
        paint,
        bar,
        place,
        tone,
        state,
        away || loads ? theme::kWarning
        : ready       ? theme::kFriend
                      : theme::kMuted
    );

    if (lit) {
        selected(paint, panel.inset(-2.6f * kAcross, -1.2f * kDown), 0.25f);
    }

    return item;
}

// A seat nobody has yet: choosing it invites a friend.
void draw_free_seat(Front& front, const Area& panel, int place) {
    const bool social = front.state().social != 0;
    Ui& ui = front.ui();
    Painter& paint = front.paint();
    const Item item = ui.item(
        make_id("co-op free seat", static_cast<std::uint64_t>(place)), panel, social, false
    );
    const Colour ink = item.focused ? theme::kBright : theme::kMuted;
    recess(paint, panel);
    Area rest = panel;
    const Area head = rest.cut_top(21.0f);
    paint.fill(head, {0, 0, 0, 0.25f});
    paint.text(head.inset(7.0f, 0.0f), say("Open slot"), kBodyText, ink);
    draw_card_foot(paint, rest.cut_bottom(23.0f), place, theme::kDisabled, {}, theme::kMuted);
    const float pulse =
        0.7f + 0.2f * static_cast<float>(std::sin(std::fmod(ui.time(), 2.0) * 0.5 * kPi2));
    rest = rest.inset(8.0f, 0.0f);
    rest.cut_top(rest.h * 0.2f);
    paint.icon(
        Icon::FRIEND_ADD,
        rest.cut_top(32.0f),
        28.0f,
        (item.focused ? theme::kBright : theme::kWarning).faded(social ? pulse : 0.3f)
    );

    if (social) {
        rest.cut_top(4.0f);
        paint.wrapped(rest, say("Invite a friend"), kSmallText, ink, 16.0f, Align::CENTRE);
    }
    if (item.focused) {
        selected(paint, panel.inset(-2.6f * kAcross, -1.2f * kDown), 0.25f);
    }
    if (item.chosen) {
        front.show(Popup::INVITE);
    }
}

// The missions of the planet, with the stars each was finished in. The host chooses.
void draw_missions(Front& front, const Area& area) {
    const openrac_front_state& state = front.state();
    const openrac_front_coop& coop = state.coop;
    Ui& ui = front.ui();
    Painter& paint = front.paint();
    Area panel = area;
    const Area label = panel.cut_top(kLabelHigh * kDown);
    const auto finished = std::count_if(
        coop.missions, coop.missions + coop.mission_count, [](const openrac_front_mission& each) {
            return each.stars > 0;
        }
    );
    band(paint, label);
    draw_label(
        paint, label, say("MISSIONS"), of_text(static_cast<int>(finished), coop.mission_count)
    );
    panel.cut_top(2.0f * kDown);
    recess(paint, panel);
    ListSpec spec;
    spec.name = "co-op missions";
    spec.count = coop.mission_count;
    // Rows of a size to read: a planet with more missions scrolls, and opens on the chosen one.
    spec.pitch = ui.touch() ? 25.0f : panel.h / kMissionRows;
    spec.shown = coop.mission;
    spec.key = [&coop](int n) {
        return static_cast<std::uint64_t>(coop.missions[n].id);
    };
    // One size for all the names. One too long even so slides while it is selected.
    TextStyle print = kSmallText;
    const float bar = ui.bar_width(panel, spec.count, spec.pitch);
    const float room = panel.w - bar - 12.0f - 14.0f - 29.0f;
    float longest = 1.0f;

    for (int n = 0; n < coop.mission_count; ++n) {
        longest = std::max(longest, paint.width(coop.missions[n].name, print));
    }

    print.across = std::clamp(room / longest, 0.78f, 1.0f);

    const ListResult result = ui.list(rows_of(panel), spec, [&](const ListRow& row) {
        const openrac_front_mission& mission = coop.missions[row.index];
        const bool on = row.index == coop.mission;
        Area line = row.area.inset(6.0f, 0.0f);

        if (on) {
            paint.fill(row.area.inset(2.6f * kAcross, 1.0f), steel_colour(0x501F1CA3u));
        }

        paint.icon(on ? Icon::PLAY : Icon::NONE, line.cut_left(14.0f), 10.0f, theme::kGold);

        // One star and its number: five would leave a name no room.
        Area stars = line.cut_right(mission.open == 0 ? 14.0f : mission.stars > 0 ? 29.0f : 0.0f);

        if (mission.open == 0) {
            paint.icon(Icon::LOCK, stars.cut_right(14.0f), 11.0f, theme::kDisabled);
        } else if (mission.stars > 0) {
            paint.icon(Icon::STAR, stars.cut_right(14.0f), kStar, theme::kWarning);
            stars.cut_right(2.0f);
            paint
                .text(stars, std::to_string(mission.stars), kSmallText, theme::kGold, Align::RIGHT);
        }

        const Colour tone = row.item.focused    ? theme::kBright
                            : mission.open == 0 ? theme::kDisabled
                            : on                ? theme::kGold
                                                : theme::kMuted;

        if (row.item.focused) {
            draw_sliding(front, line, mission.name, print, tone);
        } else {
            paint.text(line, cut_to(paint, mission.name, print, line.w), print, tone);
        }
    });

    if (result.chosen >= 0) {
        const openrac_front_mission& mission = coop.missions[result.chosen];

        if (state.match.host != 0 && mission.open != 0) {
            front.send(OPENRAC_FRONT_DO_COOP_MISSION, mission.id);
        } else {
            ui.sound(SOUND_DENIED);
        }
    }
}

}  // namespace

Frame draw_coop_staging_page(Front& front, std::string_view title) {
    const openrac_front_state& state = front.state();
    const openrac_front_coop& coop = state.coop;
    Ui& ui = front.ui();
    Painter& paint = front.paint();
    const float right = inner_right(paint);
    const bool wide = front.wide();
    // The three columns at the foot: the missions, the talk, the room's buttons.
    const float missions_right = kLeft + (wide ? 226.0f : 192.0f);
    const float buttons_left = right - (wide ? 170.0f : 130.0f);
    const float foot_top = kReadyBottom + 2.0f;
    const Frame frame = draw_page(ui, title);
    draw_room_strip(front, px(kLeft, kTop, right, kStripBottom));

    // ---- Where it goes: the planet and the mission ----

    const std::string mission = coop.mission >= 0 && coop.mission < coop.mission_count
                                    ? coop.missions[coop.mission].name
                                    : "";
    Area line = px(kLeft, 70.5f, right, 88.5f);
    recess(paint, line);
    line = line.inset(8.0f, 0.0f);
    const float wants = second_width(
        paint.width(coop.planet.name, kBodyText) + 1.0f,
        paint.width(mission, kBodyText) + 1.0f,
        line.w - 12.0f
    );
    paint.text(line.cut_right(wants), mission, kBodyText, theme::kGold, Align::RIGHT);
    line.cut_right(12.0f);
    paint.text(line, coop.planet.name, kBodyText, theme::kGold);
    band(paint, px(kLeft, 91.0f, right, 95.0f));

    // ---- The room's buttons, first: the selection starts on them ----

    constexpr std::array kCommands{RoomCommand::GO, RoomCommand::SKIN, RoomCommand::INVITE};
    constexpr float kPitch = kButton + 2.0f;
    const float buttons = kBottom - static_cast<float>(kCommands.size()) * kPitch + 2.0f;

    for (std::size_t n = 0; n < kCommands.size(); ++n) {
        const float top = buttons + static_cast<float>(n) * kPitch;
        const Area place = px(buttons_left, top, right, top + kButton);
        recess(paint, place);
        draw_room_command(front, kCommands[n], rows_of(place).inset(0.0f, -1.0f));

        // START waits for the others; whoever stands on it stays there.
        if (kCommands[n] == RoomCommand::GO) {
            ui.keep_reachable();
        }
    }

    // ---- The seats ----

    const int seats = std::clamp(std::max(state.match.most, state.people_count), 2, kSeats);
    const float card =
        (right - kLeft - 3.0f * static_cast<float>(seats - 1)) / static_cast<float>(seats);
    const openrac_front_person* chosen = nullptr;

    for (int place = 0; place < seats; ++place) {
        const float from = kLeft + static_cast<float>(place) * (card + 3.0f);
        const Area panel = px(from, kBodyTop, from + card, kCardsBottom);

        if (place >= state.people_count) {
            draw_free_seat(front, panel, place);
            continue;
        }

        const Item item = draw_player(front, panel, state.people[place], place);

        if (item.focused) {
            chosen = &state.people[place];
        }
        if (item.chosen) {
            choose_seat(front, place);
        }
    }

    draw_ready(front, px(kLeft, kCardsBottom + 3.0f, right, kReadyBottom));

    // ---- The missions, the talk, and how hard it is ----

    draw_missions(front, px(kLeft, foot_top, missions_right, kBottom));
    Area talk = px(missions_right + 3.0f, foot_top, buttons_left - 3.0f, kBottom);
    recess(paint, talk);
    const Area entry = talk.cut_bottom(20.0f * kDown).inset(3.0f, 1.0f);
    draw_chat_lines(front, talk, "room talk");
    draw_chat_entry(front, entry, "room entry");
    const Area hard = px(buttons_left, foot_top, right, buttons - 2.0f);
    recess(paint, hard);
    const Item step = ui.item(make_id("co-op difficulty"), rows_of(hard), coop.option_count > 0);
    Area words = hard.inset(8.0f, 0.0f);
    words.cut_left(draw_stars(paint, words, coop.difficulty, kStar) + 6.0f);

    if (const char* const said = coop.difficulties[std::clamp(coop.difficulty, 0, 4)];
        said != nullptr) {
        paint.text(
            words, said, kSmallText, step.focused ? theme::kBright : theme::kGold, Align::RIGHT
        );
    }
    if (step.focused && coop.option_count > 0) {
        const int by = ui.take(PRESS_LEFT) ? -1 : ui.take(PRESS_RIGHT) || step.chosen ? 1 : 0;

        if (by != 0) {
            ui.sound(SOUND_MOVE);
            front.send(OPENRAC_FRONT_DO_COOP_STEP, coop.options[0].id, by);
        }
    }

    take_room_presses(front, chosen, true);

    return frame;
}

}  // namespace openrac::mpui::front::deadlocked
