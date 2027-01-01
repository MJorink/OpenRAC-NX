// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// COOPERATIVE PLAY online: the campaigns open to others, a row each as the disc lists its
// saves, beside the planet of the selected one; and HOST GAME, where a campaign of one's own is
// chosen, with its difficulty and who may join.

#include <algorithm>
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

#include "mpui/front/deadlocked/kit.h"
#include "mpui/front/deadlocked/screens.h"
#include "mpui/front/screens/parts.h"

namespace openrac::mpui::front::deadlocked {
namespace {

constexpr float kStripBottom = 83.5f;
constexpr float kBandTop = 87.0f;
constexpr float kBandBottom = 93.0f;
constexpr float kBodyTop = 96.5f;
constexpr float kLabelHigh = 18.0f;
constexpr float kListTop = kBodyTop + kLabelHigh + 2.0f;
constexpr float kGameHigh = 49.0f;  // A row of the open games, and of the saves.
constexpr float kButton = 24.0f;
constexpr float kButtonPitch = 28.0f;
constexpr float kStar = 11.0f;

// The strip along the top: the pictures of the two heroes, the server and what is new.
void draw_coop_strip(Front& front, const Area& area) {
    const openrac_front_link& link = front.state().link;
    Ui& ui = front.ui();
    Painter& paint = front.paint();
    // The two faces keep their size at the ends, and the red between them takes the rest.
    constexpr float kFace = 0.25f;
    constexpr float kHigh = 0.6f;  // How much of the picture's height the strip shows.
    const float face = std::min(area.h / kHigh * kStripShape * kFace, area.w * 0.4f);
    Picture faces{.id = OPENRAC_FRONT_COOP_FACES};
    faces.v0 = 0.36f;
    faces.v1 = faces.v0 + kHigh;
    faces.u0 = kFace;
    faces.u1 = 1.0f - kFace;
    constexpr Colour kPlain{255, 255, 255, 1.0f};
    paint.picture(faces, {area.x + face, area.y, area.w - 2.0f * face, area.h}, kPlain);
    faces.u0 = 0.0f;
    faces.u1 = kFace;
    paint.picture(faces, {area.x, area.y, face, area.h}, kPlain);
    faces.u0 = 1.0f - kFace;
    faces.u1 = 1.0f;
    paint.picture(faces, {area.right() - face, area.y, face, area.h}, kPlain);
    recess_edge(paint, area);

    Area words = area;
    const Area news = words.cut_bottom(18.0f * kDown);
    Area line = words.cut_top(20.0f * kDown).inset(8.0f, 0.0f);
    line = line.inset(face, 0.0f);
    paint.dot(
        {line.x + 5.0f, line.middle_y()}, 3.5f, link.ping >= 0 ? theme::kFriend : theme::kWarning
    );
    line.cut_left(16.0f);
    ui.ping(line.cut_right(52.0f), link.ping);
    paint.text(line, link.server, kBodyText, theme::kGold);
    paint.fill(news, {0, 0, 0, 0.55f});
    const Item strip = ui.item(make_id("co-op strip"), news);
    draw_online_news(front, strip, news.inset(6.0f, 0.0f));
}

// The landscape at the right end of a row, an edge around it. Takes it off `row`.
void draw_landscape(Painter& paint, Area& row, int picture, float wide, bool lit) {
    const Area place = row.cut_right(wide);

    if (picture != 0) {
        draw_shown(paint, picture, place, kStripShape);
    } else {
        paint.fill(place, {0, 0, 0, 0.3f});
    }
    if (lit) {
        paint.outline(place, theme::kLineHot);
    }

    row.cut_right(8.0f);
}

void draw_game(Front& front, const ListRow& row, float landscape) {
    const openrac_front_coop_game& game = front.state().coop.games[row.index];
    Painter& paint = front.paint();
    const bool lit = row.item.focused;
    const bool refused = (game.flags & OPENRAC_FRONT_GAME_REFUSED) != 0;
    const Colour tone = lit ? theme::kBright : refused ? theme::kDisabled : theme::kGold;
    Area line = row.area.inset(6.0f, 3.0f * kDown);
    draw_landscape(paint, line, game.planet.thumb, landscape, lit);
    const float each = line.h / 3.0f;
    Area first = line.cut_top(each);
    front.ui().ping(first.cut_right(46.0f), game.ping);
    const std::string players = of_text(game.players, game.most);
    paint.text(first.cut_right(paint.width(players, kSmallText) + 6.0f), players, kSmallText, tone);
    first.cut_right(4.0f);

    if ((game.flags & (OPENRAC_FRONT_GAME_FRIENDS | OPENRAC_FRONT_GAME_INVITED)) != 0) {
        paint.icon(Icon::FRIEND, first.cut_left(16.0f), 12.0f, theme::kFriend);
    } else if (refused) {
        paint.icon(Icon::LOCK, first.cut_left(16.0f), 12.0f, theme::kDisabled);
    }

    const bool friendly = (game.flags & OPENRAC_FRONT_GAME_FRIENDS) != 0;
    paint.text(first, game.host, kBodyText, friendly && !lit ? theme::kFriend : tone);
    // A game that cannot be joined says why in the mission's place.
    const bool why = refused && game.reason[0] != 0;
    paint.text(
        line.cut_top(each),
        why ? game.reason : game.mission,
        kSmallText,
        why   ? theme::kWarning.faded(0.85f)
        : lit ? theme::kBright
              : theme::kMuted
    );
    paint.text(
        {line.x + kStar * 1.12f * 5.0f + 8.0f,
         line.y,
         line.w - kStar * 1.12f * 5.0f - 8.0f,
         line.h},
        game.planet.name,
        kSmallText,
        tone
    );
    draw_stars(paint, line, game.difficulty, kStar);
}

// What the selected game is: its planet from space, and under it who hosts what.
void draw_planet(
    Front& front,
    Area area,
    const openrac_front_planet& planet,
    const std::string& head,
    std::string_view second,
    int difficulty,
    std::string_view about
) {
    const openrac_front_coop& coop = front.state().coop;
    Painter& paint = front.paint();
    const Area globe = area.cut_top(std::min(area.w / kGlobeShape, area.h * 0.55f));

    if (planet.globe != 0) {
        draw_shown(paint, planet.globe, globe, kGlobeShape);
    } else {
        draw_art(paint, ART_CARD, globe);
    }

    Area name = globe;
    name = name.cut_bottom(20.0f);
    paint.fill_down(name, {0, 0, 0, 0.0f}, {0, 0, 0, 0.75f});
    paint.text(name.inset(8.0f, 0.0f), planet.name, kNameText, theme::kGold);
    area.cut_top(3.0f * kDown);
    recess(paint, area);
    Area words = area.inset(8.0f, 4.0f);
    paint.text(words.cut_top(18.0f), head, kBodyText, theme::kGold);

    if (!second.empty()) {
        paint.text(words.cut_top(16.5f), second, kSmallText, theme::kMuted);
    }
    if (words.h >= 18.0f && difficulty >= 0) {
        Area hard = words.cut_top(18.0f);
        hard.cut_left(draw_stars(paint, hard, difficulty, kStar) + 6.0f);

        if (const char* const said = coop.difficulties[difficulty]; said != nullptr) {
            paint.text(hard, said, kSmallText, theme::kGold);
        }
    }

    words.cut_top(4.0f);

    if (!about.empty() && words.h >= 16.0f) {
        paint.wrapped(words, about, kSmallText, theme::kMuted, 16.0f);
    }
}

void join(Front& front, const openrac_front_coop_game& game) {
    if ((game.flags & OPENRAC_FRONT_GAME_REFUSED) != 0) {
        front.ui().sound(SOUND_DENIED);
        return;
    }

    front.send(OPENRAC_FRONT_DO_COOP_JOIN, 0, 0, game.key);
}

}  // namespace

Frame draw_coop_page(Front& front, std::string_view title) {
    const openrac_front_coop& coop = front.state().coop;
    Memory& memory = front.memory();
    Ui& ui = front.ui();
    Painter& paint = front.paint();
    const bool wide = front.wide();
    const float right = inner_right(paint);
    const float split = right - (wide ? 236.0f : 168.0f);
    const Frame frame = draw_page(ui, title);

    draw_coop_strip(front, px(kLeft, kTop, right, kStripBottom));
    band(paint, px(kLeft, kBandTop, right, kBandBottom));

    // ---- The buttons, first: the selection starts on them ----

    const float buttons = kBottom + 4.0f - 2.0f * kButtonPitch;
    ui.focus_first(make_id(say("HOST GAME")));

    if (draw_button(
            front,
            px(split + 3.0f, buttons, right, buttons + kButton),
            say("HOST GAME"),
            coop.offered != 0
        )) {
        front.open(OPENRAC_FRONT_COOP_HOST);
    }

    openrac_front_command by_code{};
    by_code.kind = OPENRAC_FRONT_DO_COOP_JOIN;
    const auto ask_code = [&front, &by_code] {
        front.ask(
            say("ENTER A CODE"),
            say("The host sees the code in their game's room."),
            by_code,
            false,
            8
        );
    };

    if (draw_button(
            front,
            px(split + 3.0f, buttons + kButtonPitch, right, buttons + kButtonPitch + kButton),
            say("ENTER A CODE"),
            coop.offered != 0
        )) {
        ask_code();
    }

    // ---- The open games ----

    const Area label = px(kLeft, kBodyTop, split, kBodyTop + kLabelHigh);
    band(paint, label);
    draw_label(paint, label, say("OPEN GAMES"), count_text(coop.game_count));
    const Area panel = px(kLeft, kListTop, split, kBottom);
    recess(paint, panel);

    ListSpec spec;
    spec.name = "co-op games";
    spec.count = coop.game_count;
    spec.pitch = kGameHigh * kDown;
    spec.key = [&coop](int n) {
        return coop.games[n].key;
    };
    spec.empty = coop.offered == 0     ? say("This server has no cooperative games")
                 : coop.searching != 0 ? say("Looking for games...")
                                       : say("No game is open. Create the first!");
    const ListResult result = ui.list(rows_of(panel), spec, [&](const ListRow& row) {
        draw_game(front, row, wide ? 150.0f : 104.0f);
    });

    if (result.cursor >= 0 && result.cursor < coop.game_count) {
        memory.game = coop.games[result.cursor].key;
    }
    if (result.chosen >= 0) {
        join(front, coop.games[result.chosen]);
    }

    // ---- The one last selected ----

    const openrac_front_coop_game* shown = nullptr;

    for (int n = 0; n < coop.game_count; ++n) {
        if (coop.games[n].key == memory.game || shown == nullptr) {
            shown = &coop.games[n];
        }
    }

    const Area side = px(split + 3.0f, kBodyTop, right, buttons - 4.0f);

    if (shown != nullptr) {
        const std::string about = shown->reason[0] != 0 ? std::string(shown->reason)
                                  : (shown->flags & OPENRAC_FRONT_GAME_STARTED) != 0
                                      ? std::string(say("They are playing. You start beside them."))
                                      : std::string(say("Waiting for players"));
        draw_planet(
            front, side, shown->planet, shown->host, shown->mission, shown->difficulty, about
        );
    } else {
        draw_shown(paint, OPENRAC_FRONT_COOP_TEAM, side, kStripShape);
    }

    if (ui.take(PRESS_CIRCLE) && coop.offered != 0) {
        ui.sound(SOUND_SELECT);
        ask_code();
    }
    if (ui.take(PRESS_SQUARE)) {
        ui.sound(SOUND_SELECT);
        front.send(OPENRAC_FRONT_DO_REFRESH, OPENRAC_FRONT_COOP);
    }

    std::vector<Hint> hints{
        {PRESS_ACCEPT, result.focused ? say("JOIN") : say("SELECT")},
        {PRESS_SQUARE, say("REFRESH")},
        {PRESS_BACK, say("BACK")},
    };

    // A narrow band has no room for it, and its button stands just above.
    if (wide) {
        hints.insert(hints.begin() + 2, {PRESS_CIRCLE, say("CODE"), coop.offered != 0});
    }

    ui.hints(std::move(hints));

    return frame;
}

// ---- HOST GAME ----

namespace {

void draw_save(Front& front, const ListRow& row, float landscape) {
    const openrac_front_coop& coop = front.state().coop;
    const openrac_front_save* const save = row.index == 0 ? nullptr : &coop.saves[row.index - 1];
    Painter& paint = front.paint();
    const bool lit = row.item.focused;
    const Colour tone = lit ? theme::kBright : theme::kGold;
    Area line = row.area.inset(6.0f, 3.0f * kDown);
    const bool chosen = coop.save == row.index - 1;
    paint
        .icon(Icon::CHECK, line.cut_left(17.0f), 13.0f, theme::kFriend.faded(chosen ? 1.0f : 0.0f));

    if (save == nullptr) {
        draw_landscape(paint, line, OPENRAC_FRONT_COOP_TEAM, landscape, lit);
        paint.text(line.cut_top(line.h * 0.5f), say("NEW GAME"), kBodyText, tone);
        paint.text(line, say("Start from the beginning"), kSmallText, lit ? tone : theme::kMuted);
        return;
    }

    draw_landscape(paint, line, save->used != 0 ? save->planet.thumb : 0, landscape, lit);

    if (save->used == 0) {
        paint.text(line, say("Empty"), kBodyText, theme::kDisabled);
        return;
    }

    const float each = line.h / 3.0f;
    paint.text(line.cut_top(each), save->planet.name, kBodyText, tone);
    paint.text(line.cut_top(each), save->saved, kSmallText, lit ? tone : theme::kMuted);

    if (save->difficulty >= 0) {
        line.cut_left(draw_stars(paint, line, save->difficulty, kStar) + 6.0f);
    }

    paint.icon(Icon::BOLT, line.cut_left(13.0f), 11.0f, theme::kMuted);
    paint.text(line, save->bolts, kSmallText, lit ? tone : theme::kGold);
}

}  // namespace

Frame draw_coop_host_page(Front& front, std::string_view title) {
    const openrac_front_coop& coop = front.state().coop;
    Ui& ui = front.ui();
    Painter& paint = front.paint();
    const bool wide = front.wide();
    const float right = inner_right(paint);
    const float split = wide ? 290.0f : 250.0f;
    const Frame frame = draw_page(ui, title);
    const Area strip = px(kLeft, kTop, right, kStripBottom);

    if (coop.planet.banner != 0) {
        draw_shown(paint, coop.planet.banner, strip, kStripShape);
    } else {
        draw_art(paint, ART_STRIP, strip);
    }

    Area foot = strip;
    foot = foot.cut_bottom(24.0f);
    paint.fill_down(foot, {0, 0, 0, 0.0f}, {0, 0, 0, 0.75f});
    foot = foot.inset(10.0f, 2.0f);
    foot.cut_right(8.0f);
    paint.text(foot, coop.planet.name, kNameText, theme::kGold);
    band(paint, px(kLeft, kBandTop, right, kBandBottom));

    // ---- Which campaign ----

    const Area label = px(kLeft, kBodyTop, split, kBodyTop + kLabelHigh);
    band(paint, label);
    draw_label(paint, label, say("CAMPAIGN"), "");
    const Area panel = px(kLeft, kListTop, split, kBottom);
    recess(paint, panel);
    ListSpec spec;
    spec.name = "co-op saves";
    spec.count = coop.save_count + 1;
    // A new game and the disc's four saves fill the panel; fewer keep their size.
    constexpr int kSaves = 5;
    spec.pitch = std::max(
        panel.h / static_cast<float>(std::max(spec.count, kSaves)), kGameHigh * kDown * 0.9f
    );
    const ListResult saves = ui.list(rows_of(panel), spec, [&](const ListRow& row) {
        draw_save(front, row, wide ? 112.0f : 84.0f);
    });

    if (saves.chosen >= 0) {
        if (saves.chosen == 0 || coop.saves[saves.chosen - 1].used != 0) {
            front.send(OPENRAC_FRONT_DO_COOP_SAVE, 0, saves.chosen - 1);
        } else {
            ui.sound(SOUND_DENIED);
        }
    }

    // ---- How it is played ----

    const Area rules = px(split + 3.0f, kBodyTop, right, kBodyTop + kLabelHigh);
    band(paint, rules);
    draw_label(paint, rules, say("OPTIONS"), "");
    const float options_bottom = kListTop + static_cast<float>(coop.option_count) * kRowHigh;
    const Area box = px(split + 3.0f, kListTop, right, options_bottom);
    recess(paint, box);
    const OptionsResult chosen = draw_options(
        front,
        {box.x - 2.6f * kAcross, box.y, box.w + 2.6f * kAcross + look().bar + 5.0f, box.h + 4.0f},
        "co-op options",
        coop.options,
        coop.option_count,
        0,
        {},
        OPENRAC_FRONT_DO_COOP_STEP,
        OPENRAC_FRONT_DO_COOP_STEP
    );

    const float button = kBottom - kButton;
    Area rest = px(split + 3.0f, options_bottom + 3.0f, right, button - 4.0f);
    // What a star less or more means, in the disc's words.
    Area hard = rest.cut_top(22.0f * kDown);
    band(paint, hard);
    hard = hard.inset(8.0f, 0.0f);
    hard.cut_left(draw_stars(paint, hard, coop.difficulty, 13.0f) + 8.0f);

    if (const char* const said = coop.difficulties[std::clamp(coop.difficulty, 0, 4)];
        said != nullptr) {
        paint.text(hard, said, kBodyText, theme::kGold);
    }

    rest.cut_top(2.0f * kDown);
    recess(paint, rest);
    Area words = rest.inset(8.0f, 5.0f);
    const char* help = chosen.selected != nullptr ? chosen.selected->help : "";
    const std::size_t lines = paint.wrap(coop.difficulty_about, kSmallText, words.w).size()
                              + paint.wrap(help, kSmallText, words.w).size();

    // Keep the star description when both texts fit. Otherwise explain the selected option.
    if (chosen.selected == coop.options || help[0] == 0
        || static_cast<float>(lines) * 16.0f + 6.0f <= words.h) {
        words.cut_top(
            paint.wrapped(words, coop.difficulty_about, kSmallText, theme::kGold, 16.0f) + 6.0f
        );
    }

    if (help[0] != 0) {
        paint.wrapped(words, help, kSmallText, theme::kMuted, 16.0f);
    }

    ui.focus_first(make_id(say("HOST GAME")));
    const bool host =
        draw_button(front, px(split + 3.0f, button, right, kBottom), say("HOST GAME"));

    if (host || ui.take(PRESS_CIRCLE) || ui.take(PRESS_START)) {
        ui.sound(SOUND_SELECT);
        front.send(OPENRAC_FRONT_DO_COOP_HOST);
    }

    ui.hints(
        {{PRESS_CIRCLE, say("HOST GAME")}, {PRESS_ACCEPT, say("SELECT")}, {PRESS_BACK, say("BACK")}}
    );

    return frame;
}

}  // namespace openrac::mpui::front::deadlocked
