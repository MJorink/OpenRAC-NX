// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Tests what the multiplayer menus share (openrac/mp_ui.h, game/common/lib/mp_ui.cpp): a server's
// texts and limit, the input from the window and the pad, and the pages of a match's live scores.

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

#include "mpui/front/keys.h"
#include "mpui/scoreboard.h"
#include "openrac/game_host.h"
#include "openrac/mp_front_input.h"
#include "openrac/mp_ui.h"
#include "openrac/openrac_mod.h"
#include "tests/check.h"

// The game's input callbacks run on the test thread, with a menu open and no text field.
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables): the game's C contract.
struct openrac_online_session openrac_online{};

// Uses the same keyboard table as the native canvas.
extern "C" std::uint32_t openrac_front_key_press(int usage) {
    return openrac::mpui::front::key_press(usage);
}

// Keeps the front end in navigation mode.
extern "C" int openrac_front_editing() {
    return 0;
}

// Leaves text input off throughout these tests.
extern "C" void openrac_game_text_input(int on) {
    CHECK(!on);
}

// Returns an empty queue of characters.
extern "C" int openrac_game_text_take(std::uint32_t*, int) {
    return 0;
}

namespace {

// Returns whether `ui` took `json`.
bool describe(openrac_mp_ui* ui, std::string_view json) {
    return openrac_mp_ui_describe(ui, json.data(), json.size()) != 0;
}

// A server's texts and limit count, and a refused description leaves the last ones.
void test_a_description() {
    openrac_mp_ui* ui = openrac_mp_ui_create();

    CHECK(std::string(openrac_mp_ui_text(ui, 0)).empty() && openrac_mp_ui_text(ui, 1) == nullptr);
    CHECK(openrac_mp_ui_max_players(ui, 8) == 8);
    CHECK(describe(ui, R"({"schema":3,"limits":{"max_players":12},
        "text":{"motd":"Hello","announcements":["One","Two"]}})"));
    CHECK(!describe(ui, "{") && !describe(ui, R"({"schema":3,"script":"x"})"));
    CHECK(std::string(openrac_mp_ui_text(ui, 0)) == "Hello");
    CHECK(std::string(openrac_mp_ui_text(ui, 2)) == "Two");
    CHECK(openrac_mp_ui_text(ui, 3) == nullptr && openrac_mp_ui_text(ui, -1) == nullptr);
    CHECK(openrac_mp_ui_max_players(ui, 8) == 12);
    CHECK(describe(ui, R"({"schema":1})") && openrac_mp_ui_max_players(ui, 8) == 8);
    openrac_mp_ui_destroy(ui);
}

void test_live_pages() {
    mpui_score_clock clock{};

    CHECK(mpui_score_turn(&clock, 3990, 3, 0) == 0);
    CHECK(mpui_score_turn(&clock, 3999, 3, -1) == 2);
    CHECK(mpui_score_turn(&clock, 4000, 3, 0) == 2);
    CHECK(mpui_score_turn(&clock, 7999, 3, 0) == 0);
    CHECK(mpui_score_turn(&clock, 8000, 3, 1) == 1);
    CHECK(mpui_score_turn(&clock, 8000, 3, 0) == 1);
    CHECK(mpui_score_turn(&clock, 8001, 1, 1) == 0);
    CHECK(mpui_score_turn(&clock, 8002, 0, 1) == 0);
    CHECK(mpui_score_turn(&clock, 12, 2, 0) == 0);

    for (int count : {2, 8, 9, 12, 24}) {
        for (int teams : {0, 1, 2, 8}) {
            bool seen[24] = {};

            for (int page = 0; page < (count + 7) / 8; ++page) {
                mpui_score rows[24];

                for (int i = 0; i < count; ++i) {
                    rows[i] = {23 - i, teams ? i % teams : 23 - i, 2 * i - 1, i};
                }

                const auto p = mpui_live_page(rows, count, teams, static_cast<unsigned>(page));

                CHECK(p.player_count <= 8 && p.group_count <= 8);

                for (int g = 0; g < p.group_count; ++g) {
                    CHECK(p.length[g] > 0);

                    if (teams == 1) {
                        CHECK(p.groups[g].score == count * (count - 2));
                    }

                    for (int j = 0; j < p.length[g]; ++j) {
                        const auto& r = p.players[p.first[g] + j];

                        CHECK(r.team == p.groups[g].team);
                        CHECK(!seen[r.slot]);
                        seen[r.slot] = true;
                    }
                }
            }

            for (int i = 0; i < count; ++i) {
                CHECK(seen[23 - i]);
            }
        }
    }

    mpui_score rows[] = {{0, 0, 12, 0}, {1, 1, -1, 1}, {2, 1, -1, 0}, {3, 1, -1, 0}};

    mpui_rank(rows, 4, 1, 0);
    CHECK(rows[0].slot == 2 && rows[1].slot == 3 && rows[3].slot == 0);
    mpui_rank(rows, 4, -1, 0);
    CHECK(rows[0].slot == 0);

    // Equal captures put the player with more returns on the first page.
    mpui_score flags[24]{};

    // Give the last slot the most returns.
    for (int i = 0; i < 24; ++i) {
        flags[i] = {i, 0, 1, i};
    }

    CHECK(mpui_live_board(flags, 24, 1, 0, 1).players[0].slot == 23);
    CHECK(mpui_live_board(flags, 24, 1, 2, 1).players[7].slot == 0);
}

// A shared menu polls the frontend even when a mod has no assigned keyboard.
// Changing seats must take effect without waiting for another presentation.
void test_input_source() {
    static int reads = 0;

    openrac_mp_ui_set_input_source([]() -> const openrac_input* {
        ++reads;
        return nullptr;
    });
    CHECK(openrac_mp_ui_input() == nullptr && reads == 1);
    CHECK(openrac_mp_ui_input() == nullptr && reads == 2);
    openrac_mp_ui_set_input_source(nullptr);
    CHECK(openrac_mp_ui_input() == nullptr && reads == 2);
}

// One poll from the window and the pad, including directions from the left stick.
struct Poll {
    openrac_input window{};   // The input a mod sees.
    openrac_front_pad pad{};  // The buttons the game sees.

    // Starts a fresh poll, keeping the tick counter across tests.
    void tick() {
        const std::uint32_t next = window.tick + 1;

        window = {};
        window.size = sizeof window;
        window.tick = next;
        window.focused = 1;
        pad = {};
    }
};

// The callbacks have no context pointer. The test thread lends them main's poll.
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables): C callbacks.
const Poll* g_poll = nullptr;

// Supplies the first pad after the menu has claimed the keyboard and mouse.
int read_pad(openrac_front_pad* out) {
    CHECK(openrac_online.front_input);
    *out = g_poll->pad;
    return 1;
}

// Draws from the current poll, with the first player on both the keyboard and the pad.
openrac_front_input read_input() {
    return openrac_front_read_input(0, read_pad, 0);
}

// Checks that a lobby event or a polled direction can follow a key without waiting for release.
void test_pad_after_keys(Poll& input) {
    // HID Down and left Alt, and the pad's menu bits from mp_front_input.h.
    constexpr int kDown = 0x51;
    constexpr int kAlt = 0xE2;
    constexpr std::uint32_t kPadUp = 0x1000u;
    constexpr std::uint32_t kPadDown = 0x4000u;

    input.tick();
    input.window.keys[kDown] = OPENRAC_KEY_PRESSED | OPENRAC_KEY_HELD;
    CHECK(read_input().presses == OPENRAC_FRONT_PRESS_DOWN);
    CHECK(read_input().presses == 0);

    input.tick();
    input.window.keys[kDown] = OPENRAC_KEY_HELD;
    input.pad = {kPadUp, kPadUp};
    CHECK(read_input().presses == OPENRAC_FRONT_PRESS_UP);

    // Wait beyond the first repeat and two more, as timed in mp_front_input.c.
    constexpr int kHeldTicks = 36;

    // A stuck direction must not repeat over the pad after it takes over.
    for (int n = 0; n < kHeldTicks; ++n) {
        input.tick();
        input.window.keys[kDown] = OPENRAC_KEY_HELD;
        CHECK(read_input().presses == 0);
    }

    input.tick();
    input.window.keys[kAlt] = OPENRAC_KEY_HELD;
    input.window.mouse_held = OPENRAC_MOUSE_MIDDLE;
    openrac_front_input_event(OPENRAC_FRONT_PRESS_RIGHT, 1);
    const openrac_front_input event = read_input();

    CHECK(event.presses == OPENRAC_FRONT_PRESS_RIGHT);
    CHECK(event.held == OPENRAC_FRONT_PRESS_L2);
    CHECK(read_input().presses == 0);

    input.tick();
    input.window.keys[kDown] = OPENRAC_KEY_PRESSED;
    CHECK(read_input().presses == OPENRAC_FRONT_PRESS_DOWN);

    // A lobby event delivered on a second draw must not suppress the next tick's poll.
    openrac_front_input_event(OPENRAC_FRONT_PRESS_LEFT, 0);
    CHECK(read_input().presses == OPENRAC_FRONT_PRESS_LEFT);
    input.tick();
    input.pad = {kPadDown, kPadDown};
    CHECK(read_input().presses == OPENRAC_FRONT_PRESS_DOWN);
}

// Checks that an uninterrupted key hold repeats at the menu's pace, once per tick.
void test_key_repeat(Poll& input) {
    // HID Up and the initial repeat delay in mp_front_input.c.
    constexpr int kUp = 0x52;
    constexpr int kDelay = 24;

    input.tick();
    input.window.keys[kUp] = OPENRAC_KEY_HELD | OPENRAC_KEY_PRESSED;
    CHECK(read_input().presses == OPENRAC_FRONT_PRESS_UP);

    // Extra draws between the first press and the repeat must not advance the timer.
    for (int n = 1; n <= kDelay; ++n) {
        input.tick();
        input.window.keys[kUp] = OPENRAC_KEY_HELD;
        CHECK(read_input().presses == (n == kDelay ? OPENRAC_FRONT_PRESS_UP : 0u));
        CHECK(read_input().presses == 0);
    }
}

// Checks that losing focus cancels a click and leaves the first pad event on return usable.
void test_pad_after_focus_loss(Poll& input) {
    input.tick();
    input.window.mouse_pressed = OPENRAC_MOUSE_LEFT;
    CHECK(read_input().pointer_down);
    input.tick();
    input.window.focused = 0;
    CHECK(!read_input().has_pointer);
    input.tick();
    openrac_front_input_event(OPENRAC_FRONT_PRESS_ACCEPT, 0);
    const openrac_front_input back = read_input();

    CHECK(back.presses == OPENRAC_FRONT_PRESS_ACCEPT);
    CHECK(!back.pointer_released);
}

// Checks that rescaling the picture under a resting pointer is not mouse motion.
void test_pointer_motion(Poll& input) {
    // The centre and a point further right in the resized picture.
    constexpr float kCentre = 0.5f;
    constexpr float kRight = 0.6f;

    input.tick();
    input.window.pointer_x = kCentre;
    CHECK(!read_input().pointer_moved);
    input.tick();
    input.window.pointer_x = kRight;
    input.window.mouse_dx = 1.0f;
    CHECK(read_input().pointer_moved);
}

// A swipe can begin and end between polls. Another owner or a lost focus ends
// both kinds of capture, including edits waiting on the previous owner.
void test_touch_and_ownership() {
    auto* ui = openrac_mp_ui_create();
    openrac_mp_ui_contact c{};

    openrac_mp_ui_bind(ui, 39, 12, 0);
    CHECK(!openrac_mp_ui_touch(40, 7, OPENRAC_MP_UI_DOWN_TOUCH, 0.5f, 0.5f));
    CHECK(!openrac_mp_ui_touch(39, 7, OPENRAC_MP_UI_DOWN_TOUCH, -0.1f, 0.5f));
    CHECK(openrac_mp_ui_touch(39, 7, OPENRAC_MP_UI_DOWN_TOUCH, 0.5f, 0.5f));
    CHECK(!openrac_mp_ui_touch(39, 9, OPENRAC_MP_UI_UP_TOUCH, 0.5f, 0.5f));
    CHECK(openrac_mp_ui_touch(39, 7, OPENRAC_MP_UI_UP_TOUCH, 0.5f, 0.5f));
    CHECK(openrac_mp_ui_contact_read(ui, 12, &c) && c.pressed && c.tap && !c.held);
    CHECK(!openrac_mp_ui_contact_read(ui, 12, &c));
    CHECK(openrac_mp_ui_touch(39, 7, OPENRAC_MP_UI_DOWN_TOUCH, 0.5f, 0.5f));
    CHECK(openrac_mp_ui_touch(39, 7, OPENRAC_MP_UI_MOVE_TOUCH, 0.5f, 0.28f));
    CHECK(openrac_mp_ui_contact_read(ui, 12, &c) && c.held && c.rows == 4);
    CHECK(openrac_mp_ui_touch(39, 7, OPENRAC_MP_UI_UP_TOUCH, 0.5f, 0.28f));
    CHECK(openrac_mp_ui_contact_read(ui, 12, &c) && !c.tap && !c.rows);
    CHECK(openrac_mp_ui_touch(39, 1, OPENRAC_MP_UI_DOWN_TOUCH, 0.5f, 0.5f));
    openrac_mp_ui_bind(ui, 39, 19, 1);
    CHECK(!openrac_mp_ui_touch(39, 1, OPENRAC_MP_UI_UP_TOUCH, 0.5f, 0.5f));
    char text[32]{};

    openrac_mp_ui_paste(39, "draft");
    CHECK(!openrac_mp_ui_take_paste(ui, 12, text, sizeof text));
    CHECK(openrac_mp_ui_take_paste(ui, 19, text, sizeof text) == 5);
    CHECK(std::string(text) == "draft");
    openrac_mp_ui_paste(40, "other overlay");
    CHECK(!openrac_mp_ui_take_paste(ui, 19, text, sizeof text));
    openrac_mp_ui_paste(39, "private");
    openrac_mp_ui_blur();
    CHECK(!openrac_mp_ui_editing(39));
    CHECK(!openrac_mp_ui_take_paste(ui, 19, text, sizeof text));
    openrac_mp_ui_bind(ui, 39, 12, 0);
    CHECK(openrac_mp_ui_touch(39, 7, OPENRAC_MP_UI_DOWN_TOUCH, 0.4f, 0.5f));
    CHECK(openrac_mp_ui_touch(39, 7, OPENRAC_MP_UI_UP_TOUCH, 0.8f, 0.5f));
    CHECK(openrac_mp_ui_contact_read(ui, 12, &c) && c.back && !c.tap);
    CHECK(openrac_mp_ui_touch(39, 7, OPENRAC_MP_UI_DOWN_TOUCH, 0.4f, 0.5f));
    CHECK(openrac_mp_ui_touch(39, 7, OPENRAC_MP_UI_CANCEL_TOUCH, 0.4f, 0.5f));
    CHECK(openrac_mp_ui_contact_read(ui, 12, &c) && !c.held && !c.tap && !c.back);
    openrac_mp_ui_destroy(ui);
}

}  // namespace

// Runs each case in turn.
int main() {
    test_a_description();
    test_input_source();

    Poll input;

    g_poll = &input;
    // The menu reads this snapshot on the test thread.
    openrac_mp_ui_set_input_source([]() -> const openrac_input* { return &g_poll->window; });
    test_pad_after_keys(input);
    test_key_repeat(input);
    test_pad_after_focus_loss(input);
    test_pointer_motion(input);
    openrac_mp_ui_set_input_source(nullptr);
    g_poll = nullptr;

    test_touch_and_ownership();
    test_live_pages();

    return openrac::test::result();
}
