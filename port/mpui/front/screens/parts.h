// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// What the screens a game has of its own (look.h) share with the others: which commands there are,
// what they do and say, and the rows of their lists. Where it all stands is each game's.

#pragma once

#include <functional>
#include <string>
#include <vector>

#include "mpui/front/common.h"

namespace openrac::mpui::front {

// ---- ONLINE PLAY ----

// The menu's commands, in the order they are numbered by (Memory::command).
enum OnlineCommand : int {
    ONLINE_QUICK_MATCH,
    ONLINE_FIND,
    ONLINE_CREATE,
    ONLINE_LOBBY,
    ONLINE_FRIENDS,
    ONLINE_CLAN,
    ONLINE_STATS,
    ONLINE_SERVERS,
    ONLINE_SETTINGS,
};

// Returns how many commands the menu has here, the server's own pages with them.
int online_command_count(Front& front);
// Draws them, each on the row `next` gives, and carries out the one chosen.
void draw_online_commands(Front& front, const std::function<Area()>& next);
// Returns what the command last under the selection does.
std::string online_help(Front& front);
// "Rank 4    Wins 12    Clan QFRC".
std::string own_facts(const openrac_front_person& me);
// Returns how many friends are online: they come first in the list the game gives.
int friends_online(const openrac_front_state& state);
// Draws the lists of them and of the open games over `rows`, `pitch` a row, in `style`.
void draw_friends_online(Front& front, const Area& rows, float pitch, TextStyle style);
void draw_open_game_rows(Front& front, const Area& rows, float pitch, TextStyle style);
// Draws an invitation, or the server's message, or how busy it is, and answers a press on it.
void draw_online_news(Front& front, const Item& strip, Area line);

// ---- STAGING ----

enum class RoomCommand {
    GO,  // The host starts; everyone else says they are ready.
    INVITE,
    SKIN,
    PROFILE,  // Whose profile the player has, in local play.
    LEAVE,
};

void draw_room_command(Front& front, RoomCommand command, const Area& row);
// Opens what choosing seat `index` opens: an invitation, the picker or the player's card.
void choose_seat(Front& front, int index);
// Returns the seconds until the start in words, "" while nothing counts down.
std::string countdown_text(const openrac_front_match& match);
// "READY 3/8".
std::string ready_text(const openrac_front_match& match);
bool everyone_ready(const openrac_front_match& match);
// Returns what the room waits for: `map` is set when it is somebody's map.
std::string room_wait_text(const openrac_front_match& match, bool& map);
// The room's presses and the commands under it. `selected` is the player under the selection, or
// null; `chat_here` says that the screen has the chat's entry, "room entry", on it.
void take_room_presses(Front& front, const openrac_front_person* selected, bool chat_here);

}  // namespace openrac::mpui::front
