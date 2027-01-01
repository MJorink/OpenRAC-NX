// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// What the menu's page for a match with another computer says and lets the player do
// (openrac/match_room.h, debug/menu_match_room.cpp), without its drawing.
#pragma once

#include <string>
#include <string_view>

#include "openrac/match_room.h"

namespace openrac::match_room {

// The letters that codes are made of.
inline constexpr std::string_view kLetters = OPENRAC_MATCH_ROOM_LETTERS;

// The code of a room as the player enters it, letter by letter or all at once.
class CodeEntry {
public:
    // Adds `letter`, small or capital. One that no code has, or one too many, is left out.
    void put(char letter);
    // Takes the text of a message that holds a code ("the code is ABC234"), or adds its letters.
    void paste(std::string_view text);
    // Takes the last letter back.
    void erase();

    void clear() { m_code.clear(); }

    const std::string& code() const { return m_code; }

    bool whole() const { return m_code.size() == OPENRAC_MATCH_ROOM_CODE; }

    // As the page shows it: "A B C 2 _ _".
    std::string shown() const;

private:
    std::string m_code;
};

// `code` with its letters apart, to be read out: "A B C 2 3 4".
std::string apart(std::string_view code);

// What the page shows besides its fields.
struct Page {
    std::string status;           // how it stands, a sentence
    std::string note;             // what else there is to know, or empty
    bool fields = false;          // the server, "Create a room" and "Join a room"
    bool can_open = false;        // and they can be used now
    bool code = false;            // the room's code, large
    const char* leave = nullptr;  // the row that leaves, or null
};

Page page_of(const openrac_match_room_view& view);

// The server the page names: OPENRAC_SERVER (`named`), else the player's own (`kept`), else the hub
// that online play uses by default.
std::string server_of(std::string_view named, std::string_view kept);

// Whether `text` can be a server's address, HOST or HOST:PORT; an empty one is the default's.
bool is_address(std::string_view text);

}  // namespace openrac::match_room
