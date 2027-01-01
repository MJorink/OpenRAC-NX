// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// ONLINE PLAY after the disc's page: the commands at the left over the count of players, what the
// selected one does at the right with its picture, and under them the player's own card and the
// friends who are online. A wide frame has a third column, with the hero from head to foot, and room
// for the open games.

#include <algorithm>
#include <array>
#include <string>

#include "mpui/front/deadlocked/kit.h"
#include "mpui/front/deadlocked/screens.h"
#include "mpui/front/screens/parts.h"

namespace openrac::mpui::front::deadlocked {
namespace {

constexpr float kListRight = 203.5f;
constexpr float kHelpLeft = 206.5f;
constexpr float kMiddleTop = 86.5f;
constexpr float kMiddleBottom = 264.5f;
constexpr float kLowerTop = 287.5f;
constexpr float kDense = 18.5f;  // A row of the lists at the foot, and its text.
constexpr TextStyle kDenseText{Font::PLAIN, 12.8f};

// The picture of each command, in OnlineCommand's order.
constexpr std::array<int, 10> kPictures{
    ART_QUICK,
    ART_FIND,
    ART_CREATE,
    ART_LOBBY,
    ART_FRIENDS,
    ART_CLAN,
    ART_STATS,
    ART_HELMET,
    ART_SERVERS,
    ART_ARMOUR,
};

// The strip along the top: the server, and under it an invitation or the server's message.
void draw_server_strip(Front& front, const Area& area) {
    Ui& ui = front.ui();
    Painter& paint = front.paint();
    draw_art(paint, ART_STRIP, area);
    Area words = area;
    const Area news = words.cut_bottom(18.0f * kDown);
    const Area line = words.inset(8.0f, 0.0f);
    draw_server_line(front, line);
    paint.fill(news, {0, 0, 0, 0.35f});
    const Item strip = ui.item(make_id("online strip"), news);
    draw_online_news(front, strip, news.inset(6.0f, 0.0f));
}

void draw_menu(Front& front, const Area& panel) {
    Painter& paint = front.paint();
    recess(paint, panel);
    Area rows = rows_of(panel);
    Area foot = rows.cut_bottom(20.0f * kDown).inset(10.0f, 0.0f);
    paint.text(foot, say("PLAYERS"), kHeadingText, theme::kGold);
    paint.text(
        foot,
        std::to_string(std::max(front.state().link.players, 0)),
        kHeadingText,
        theme::kGold,
        Align::RIGHT
    );
    const float high = std::min(
        kRowHigh * kDown, rows.h / static_cast<float>(std::max(online_command_count(front), 1))
    );
    draw_online_commands(front, [&rows, high] { return rows.cut_top(high); });
}

void draw_help(Front& front, const Area& panel) {
    const Memory& memory = front.memory();
    Painter& paint = front.paint();
    Area rest = panel;
    const Area picture = rest.cut_top(116.0f * kDown);
    rest.cut_top(4.0f * kDown);
    const bool page = !memory.command_page.empty();

    const auto command = static_cast<std::size_t>(
        std::clamp(memory.command, 0, static_cast<int>(kPictures.size()) - 1)
    );
    draw_art(paint, page ? ART_HELMET : kPictures[command], picture);
    recess(paint, rest);
    paint.wrapped(
        rest.inset(5.0f, 3.0f),
        online_help(front),
        kBodyText,
        theme::kGold,
        19.0f * kDown,
        Align::CENTRE
    );
}

// The player's own card: name, rank, wins and clan, which opens it. `hero` shows them in it too.
void draw_card(Front& front, const Area& area, bool hero) {
    const openrac_front_person& me = front.state().me;
    Ui& ui = front.ui();
    Painter& paint = front.paint();
    const Item card = ui.item(make_id("my card"), area.inset(-2.6f * kAcross, 0.0f), true, false);
    Area words = area.inset(10.0f, 4.0f);

    if (hero) {
        draw_art(paint, ART_CARD, area);
        const Area figure = words.cut_right(area.h * 0.8f);
        paint.hero(0, me.skin, std::max(me.team, 0), figure);
    } else {
        draw_hero(front, area, me, ART_HERO);
        paint.fill_down(
            {area.x, area.bottom() - 88.0f, area.w, 88.0f}, {0, 0, 0, 0.0f}, {0, 0, 0, 0.75f}
        );
        words = words.cut_bottom(74.0f);
    }
    if (card.focused) {
        selected(paint, area.inset(-2.6f * kAcross, -1.2f * kDown), 0.35f);
    }

    Area name = words.cut_top(21.0f);
    draw_card_icons(front, name.cut_right(36.0f), me, card.focused);
    paint.text(name, me.name, kBodyText, card.focused ? theme::kBright : theme::kGold);
    const bool guest = has(me, OPENRAC_FRONT_GUEST);
    const std::string rank = guest         ? std::string(say("Guest, not ranked"))
                             : me.rank > 0 ? say("Rank {0}", std::to_string(me.rank))
                                           : std::string(say("Not ranked yet"));
    paint.text(words.cut_top(16.5f), rank, kSmallText, theme::kGold);

    if (!guest && me.wins >= 0) {
        paint.text(
            words.cut_top(16.5f), say("Wins {0}", std::to_string(me.wins)), kSmallText, theme::kGold
        );
    }
    if (me.clan[0] != 0 && words.h >= 14.0f) {
        paint.text(words.cut_top(16.5f), say("Clan {0}", me.clan), kSmallText, theme::kGold);
    }
    if (card.chosen || ui.take(PRESS_CIRCLE)) {
        front.show_person(me);
    }
}

}  // namespace

Frame draw_online_page(Front& front, std::string_view title) {
    const openrac_front_state& state = front.state();
    Painter& paint = front.paint();
    const bool wide = front.wide();
    const float right = inner_right(paint);
    const float help_right = wide ? right - 173.0f : right;
    const Frame frame = draw_page(front.ui(), title);

    draw_server_strip(front, px(kLeft, kTop, right, 73.5f));
    band(paint, px(kLeft, 76.5f, right, 83.5f));
    draw_menu(front, px(kLeft, kMiddleTop, kListRight, kMiddleBottom));
    draw_help(front, px(kHelpLeft, kMiddleTop - 1.0f, help_right, kMiddleBottom));

    // ---- The foot ----

    const float half = wide ? 254.0f : 284.0f;
    band(paint, px(kLeft, 267.0f, help_right, 286.0f));

    if (wide) {
        draw_label(
            paint, px(kLeft, 267.0f, half, 286.0f), say("OPEN GAMES"), count_text(state.game_count)
        );
        const Area games = px(kLeft, kLowerTop, half, kBottom);
        recess(paint, games);
        draw_open_game_rows(front, rows_of(games), kDense * kDown, kDenseText);
        draw_card(front, px(help_right + 3.0f, kMiddleTop - 1.0f, right, kBottom), false);
    } else {
        draw_card(front, px(kLeft, kLowerTop, half, kBottom), true);
    }

    draw_label(
        paint,
        px(half + 3.0f, 267.0f, help_right, 286.0f),
        say("FRIENDS ONLINE"),
        state.social != 0 ? count_text(friends_online(state)) : ""
    );
    const Area friends = px(half + 3.0f, kLowerTop, help_right, kBottom);
    recess(paint, friends);
    draw_friends_online(front, rows_of(friends), kDense * kDown, kDenseText);

    front.ui().hints(
        {{PRESS_ACCEPT, say("SELECT")},
         {PRESS_CIRCLE, say("MY CARD")},
         {PRESS_BACK, say("LOG OUT")}}
    );

    return frame;
}

}  // namespace openrac::mpui::front::deadlocked
