// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// An open game in Deadlocked's FIND GAME: its name, its mode and its map in three lines, with the
// disc's picture of the map beside them, as COOPERATIVE PLAY shows a campaign.

#include <algorithm>
#include <string>

#include "mpui/front/deadlocked/kit.h"
#include "mpui/front/deadlocked/screens.h"

namespace openrac::mpui::front::deadlocked {

void draw_game_row(Front& front, const ListRow& row, const openrac_front_game& game) {
    Painter& paint = front.paint();
    const bool closed = (game.flags & (OPENRAC_FRONT_GAME_FULL | OPENRAC_FRONT_GAME_REFUSED)) != 0;
    const bool lit = row.item.focused;
    const Colour tone = lit ? theme::kBright : closed ? theme::kDisabled : theme::kGold;
    Area line = row.area.inset(theme::kPad * 0.5f, 3.0f * kDown);
    const Area picture =
        line.cut_right(std::min(line.h * kStripShape, line.w * (front.wide() ? 0.42f : 0.38f)));
    line.cut_right(8.0f);

    if (const int banner = map_banner(game.plan); banner != 0) {
        draw_shown(paint, banner, picture, kStripShape);
    } else {
        paint.fill(picture, {0, 0, 0, 0.3f});
    }

    const float each = line.h / 3.0f;
    Area first = line.cut_top(each);
    Area second = line.cut_top(each);
    // The narrow page keeps the first line for the name.
    Area& numbers = front.wide() ? first : second;
    Area& marks = front.wide() ? second : line;
    front.ui().ping(numbers.cut_right(46.0f), game.ping);
    const std::string players = of_text(game.players, game.most);
    paint.text(
        numbers.cut_right(paint.width(players, kSmallText) + 6.0f), players, kSmallText, tone
    );
    numbers.cut_right(12.0f);
    const bool friends = (game.flags & OPENRAC_FRONT_GAME_FRIENDS) != 0;
    paint.text(first, game.name, kBodyText, friends && !lit ? theme::kFriend : tone);

    // The marks a player looks for before choosing, side by side from the right.
    const auto mark = [&](std::uint32_t flag, Icon icon, Colour colour) {
        if ((game.flags & flag) != 0) {
            paint.icon(icon, marks.cut_right(15.0f), 11.0f, colour);
        }
    };
    mark(OPENRAC_FRONT_GAME_LOCKED, Icon::LOCK, tone);
    mark(OPENRAC_FRONT_GAME_TRUSTED, Icon::SHIELD, tone);
    mark(OPENRAC_FRONT_GAME_VOICE, Icon::MICROPHONE, tone);
    mark(OPENRAC_FRONT_GAME_FRIENDS | OPENRAC_FRONT_GAME_INVITED, Icon::FRIEND, theme::kFriend);
    marks.cut_right(4.0f);

    // A game that cannot be joined says why in the mode's place.
    const bool why = game.reason[0] != 0;
    paint.text(
        second,
        why ? game.reason : game.mode_name,
        kSmallText,
        why   ? theme::kWarning.faded(0.85f)
        : lit ? theme::kBright
              : theme::kMuted
    );
    paint.text(line, game.map_name, kSmallText, tone);
}

}  // namespace openrac::mpui::front::deadlocked
