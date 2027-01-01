// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The page for a match with another computer: its code, its sentences and its server
// (game/common/match_room_page.h).

#include <cstring>
#include <string>

#include "match_room_page.h"
#include "tests/check.h"

namespace {

using openrac::match_room::CodeEntry;
using openrac::match_room::page_of;

// Checks a code entered letter by letter: small ones count, those that no code has do not.
void test_a_code_is_typed() {
    CodeEntry entry;

    CHECK(entry.shown() == "_ _ _ _ _ _");
    entry.put('a');
    entry.put('0');
    entry.put('O');
    entry.put('1');
    entry.put(' ');
    entry.put('7');
    CHECK(entry.code() == "A7");
    CHECK(entry.shown() == "A 7 _ _ _ _");
    CHECK(!entry.whole());
    entry.erase();
    CHECK(entry.code() == "A");
    entry.paste("bcdefgh");
    CHECK(entry.code() == "ABCDEF");
    CHECK(entry.whole());
    entry.put('G');
    CHECK(entry.code() == "ABCDEF");
    entry.clear();
    entry.erase();
    CHECK(entry.code().empty());
}

// Checks a code taken out of what the other player sent.
void test_a_code_is_pasted() {
    CodeEntry entry;

    entry.paste("Join me, the code is PP2GHJ!\n");
    CHECK(entry.code() == "PP2GHJ");
    entry.paste("XK7Q2M");
    CHECK(entry.code() == "XK7Q2M");
}

openrac_match_room_view view_of(openrac_match_room_state state, bool first) {
    openrac_match_room_view view{};

    view.state = state;
    view.first = first ? 1 : 0;
    std::strcpy(view.code, "PP2GHJ");
    view.delay_ms = 100;

    return view;
}

// Checks what the page offers in each state.
void test_the_page_follows_the_room() {
    openrac_match_room_view view = view_of(OPENRAC_MATCH_ROOM_NONE, false);

    CHECK(page_of(view).fields && page_of(view).can_open && page_of(view).leave == nullptr);
    CHECK(page_of(view).note.empty());
    view.cannot = "Go to the title menu first.";
    std::strcpy(view.why, "no room has that code");
    CHECK(page_of(view).fields && !page_of(view).can_open);
    CHECK(page_of(view).status == "Go to the title menu first.");
    CHECK(page_of(view).note == "The last room: no room has that code.");

    // A code is there to be told once the room is open.
    CHECK(!page_of(view_of(OPENRAC_MATCH_ROOM_OPENING, true)).code);
    CHECK(page_of(view_of(OPENRAC_MATCH_ROOM_OPENING, true)).leave != nullptr);
    CHECK(page_of(view_of(OPENRAC_MATCH_ROOM_WAITING, true)).code);
    CHECK(!page_of(view_of(OPENRAC_MATCH_ROOM_WAITING, true)).fields);
    CHECK(
        page_of(view_of(OPENRAC_MATCH_ROOM_PLAYING, false)).note.find("100 ms") != std::string::npos
    );
    CHECK(page_of(view_of(OPENRAC_MATCH_ROOM_PLAYING, false)).leave != nullptr);
    CHECK(page_of(view_of(OPENRAC_MATCH_ROOM_ALONE, false)).leave == nullptr);
}

// Checks which server is taken, and what can be typed as one.
void test_the_server() {
    using openrac::match_room::is_address;
    using openrac::match_room::server_of;

    CHECK(server_of("", "") == "hub.openrac.dev:7177");
    CHECK(server_of("", "home.example:7770") == "home.example:7770");
    CHECK(server_of("127.0.0.1:7770", "home.example") == "127.0.0.1:7770");
    CHECK(is_address(""));
    CHECK(is_address("[::1]:7770"));
    CHECK(!is_address("two words"));
    CHECK(!is_address("host/ABCDEF"));
    CHECK(!is_address("what!!"));
    CHECK(!is_address(std::string(300, 'a')));
}

}  // namespace

int main() {
    test_a_code_is_typed();
    test_a_code_is_pasted();
    test_the_page_follows_the_room();
    test_the_server();

    return openrac::test::result();
}
