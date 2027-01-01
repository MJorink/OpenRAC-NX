// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The mods' items of Going Commando's pause menu's Options page (mod_ui.h, the pages a game's host
// draws): the rows they share, OpenRAC's list of those that do not fit, and a mod that shows that
// list on its own page and hands over to the mod picked (openrac_api.ui_pause_list_take,
// ui_pause_item_info, ui_pause_item_open). The host, the pad and the mods are the test's own.

#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "check.h"
#include "exit_menu.h"
#include "mod_api/internal.h"
#include "mod_menu_rows.h"
#include "mod_ui.h"
#include "mods.h"
#include "openrac/game_host.h"
#include "openrac/guest.h"
#include "options_menu.h"

// What the rest of the front end gives mod_ui.cpp: nothing of it runs for a game whose host draws
// the pages.
const openrac_front_end* openrac_game_front_end = nullptr;
const openrac_game_play* openrac_game_play_host = nullptr;

namespace openrac::frontend::options_menu {

PauseRows pause_rows(int) {
    return {};
}

mods::menu_rows::Shown shown_rows(int, int, int, int) {
    return {};
}

RowPress row_press(std::uint32_t) {
    return RowPress::None;
}

// The game's letters, without its accents: the test's texts have none.
std::string game_text(const std::string& utf8) {
    return utf8;
}

}  // namespace openrac::frontend::options_menu

namespace openrac::frontend::exit_menu {

int text_id(Text) {
    return 0;
}

gaddr title_page(const openrac_front_end&) {
    return 0;
}

void update_title(const openrac_front_end&) {}

}  // namespace openrac::frontend::exit_menu

namespace {

namespace mods = openrac::mods;
namespace mod_ui = openrac::frontend::mod_ui;
using namespace openrac::mods::detail;

constexpr int kPause = OPENRAC_MOD_PAGES_PAUSE;
constexpr std::uint16_t kDown = 0x0040;
constexpr std::uint16_t kCross = 0x4000;
constexpr std::uint16_t kTriangle = 0x1000;

int g_item = -1;    // the host's item on the screen
int g_backs = 0;    // how often the host went back to its own page
std::string g_log;  // the pages' SHOW, HIDE, CHOOSE and BACK, by page id

int host_shown() {
    return g_item;
}

void host_back() {
    ++g_backs;
    g_item = -1;
}

constexpr openrac_mod_pages_host kHost = {host_shown, nullptr, nullptr, host_back, nullptr};

// Every page's callback: what it heard goes in the log.
void heard(void*, int page, const openrac_ui_event* e) {
    const char* const what = e->kind == OPENRAC_UI_SHOW     ? " show"
                             : e->kind == OPENRAC_UI_HIDE   ? " hide"
                             : e->kind == OPENRAC_UI_CHOOSE ? " choose"
                             : e->kind == OPENRAC_UI_BACK   ? " back"
                                                            : nullptr;

    // The frames in between say nothing.
    if (what != nullptr) {
        g_log += std::to_string(page) + what + ";";
    }
}

// Returns what the pages heard since the last call.
std::string log_since() {
    return std::exchange(g_log, {});
}

// A tick with `buttons` newly pressed, then let go.
void tick(std::uint16_t buttons = 0) {
    auto pad = static_cast<std::uint16_t>(~buttons);

    mod_ui::filter_pad(pad);
    mod_ui::update(0);
    pad = 0xFFFF;
    mod_ui::filter_pad(pad);
}

// The host shows its item `item` from now on.
void show_item(int item) {
    g_item = item;
    tick();
}

// A mod loaded as `id`, `load` its openrac_mod_load.
template <class F>
openrac_mod* load(const char* id, bool built_in, F load) {
    g_loaded.push_back(std::make_unique<openrac_mod>());
    openrac_mod* const mod = g_loaded.back().get();

    mod->id = id;
    mod->built_in = built_in;
    g_loading = mod;
    load(mod);
    g_loading = nullptr;

    return mod;
}

// Makes a page of `mod`'s with one button.
int page_of(openrac_mod* mod, const char* title, std::uint32_t flags = 0) {
    const openrac_ui_item items[] = {{OPENRAC_UI_BUTTON, 0, "Go", nullptr, 0, 0}};
    const openrac_ui_content content = {sizeof content, title, items, 1, nullptr, 0};
    const int page = api_ui_page(mod, flags, heard, nullptr);

    CHECK(page >= 0 && api_ui_set(mod, page, &content) == OPENRAC_HOOK_OK);

    return page;
}

// Loads a mod with one item named `label` on a page of its own.
openrac_mod* load_item(const char* label, bool built_in = false) {
    return load(label, built_in, [&](openrac_mod* mod) {
        CHECK(api_ui_pause_item(mod, label, page_of(mod, label)) == OPENRAC_HOOK_OK);
    });
}

// The label of Options row `row`, "" for none.
std::string label(int row) {
    char text[OPENRAC_MOD_PAGES_TEXT];

    return openrac_mod_pages_label(1, row, text, sizeof text) != 0 ? text : "";
}

// The title of what the host draws now, "" for nothing.
std::string title() {
    static openrac_mod_pages_view view;

    return openrac_mod_pages_view_of(&view) != 0 ? view.title : "";
}

// Starts again with no mod, in game `game`.
void start(const char* game) {
    static mods::Host host;

    show_item(-1);
    mods::reset();
    host.game = game;
    g_host = &host;
    openrac_game_mod_pages = &kHost;
    g_backs = 0;
    log_since();
}

// One installed mod beside the keyboard and mouse, and two without it, have rows of their own.
void items_that_fit_have_their_rows() {
    start("rac2");
    load_item("Keyb. and Mouse", true);
    load_item("Native+");
    CHECK(openrac_mod_pages_items(1) == 2);
    CHECK(label(0) == "Keyb. and Mouse" && label(1) == "Native+" && label(2).empty());
    show_item(kPause + 1);
    CHECK(log_since() == "1 show;" && title() == "Native+");
    tick(kTriangle);
    CHECK(g_backs == 1);

    start("rac2");
    load_item("Native+");
    load_item("Dead Aim");
    CHECK(openrac_mod_pages_items(1) == 2 && label(0) == "Native+" && label(1) == "Dead Aim");
}

// Two installed mods beside the keyboard and mouse share a row, whose list opens each one's page.
void items_that_do_not_fit_share_a_row() {
    start("rac2");
    load_item("Keyb. and Mouse", true);
    load_item("Native+");
    load_item("Dead Aim");
    CHECK(openrac_mod_pages_items(1) == 2 && label(0) == "Keyb. and Mouse" && label(1) == "Mods");
    show_item(kPause);
    CHECK(log_since() == "0 show;");
    show_item(kPause + 1);
    CHECK(log_since() == "0 hide;" && title() == "Mods");
    static openrac_mod_pages_view view;

    CHECK(openrac_mod_pages_view_of(&view) != 0 && view.rows == 2 && view.cursor == 0);
    CHECK(std::string(view.row[0].label) == "Native+");
    CHECK(std::string(view.row[1].label) == "Dead Aim");
    tick(kDown);
    tick(kCross);
    CHECK(log_since() == "2 show;" && title() == "Dead Aim");
    // Back to the list, its cursor where it was, then out.
    tick(kTriangle);
    CHECK(log_since() == "2 hide;" && title() == "Mods" && g_backs == 0);
    CHECK(openrac_mod_pages_view_of(&view) != 0 && view.cursor == 1);
    tick(kTriangle);
    CHECK(g_backs == 1);
}

// As many items as the interface names, the built-in's not counted; another game has its rows
// alone, and no list to take or to read.
void the_items_have_a_limit() {
    start("rac2");
    load_item("Keyb. and Mouse", true);
    load("many", false, [](openrac_mod* mod) {
        const int page = page_of(mod, "Many");

        for (int i = 0; i < OPENRAC_UI_PAUSE_LIST_ITEMS_MAX; ++i) {
            CHECK(api_ui_pause_item(mod, "Many", page) == OPENRAC_HOOK_OK);
        }

        CHECK(api_ui_pause_item(mod, "Past", page) == OPENRAC_HOOK_UNKNOWN);

        // Its pages have a limit of their own.
        for (int i = 1; i < OPENRAC_UI_PAGES_MAX; ++i) {
            CHECK(api_ui_page(mod, 0, heard, nullptr) >= 0);
        }

        CHECK(api_ui_page(mod, 0, heard, nullptr) == OPENRAC_HOOK_UNKNOWN);
    });
    load("next", false, [](openrac_mod* mod) { page_of(mod, "Next"); });

    start("rac1");
    load("three", false, [](openrac_mod* mod) {
        const int page = page_of(mod, "Three");

        CHECK(api_ui_pause_item(mod, "One", page) == OPENRAC_HOOK_OK);
        CHECK(api_ui_pause_item(mod, "Two", page) == OPENRAC_HOOK_OK);
        CHECK(api_ui_pause_item(mod, "Three", page) == OPENRAC_HOOK_UNKNOWN);
        CHECK(api_ui_pause_list_take(mod, page) == OPENRAC_E_UNKNOWN);
        openrac_ui_pause_item_info info{sizeof info, 0, nullptr};

        CHECK(api_ui_pause_item_info(mod, 0, &info) == OPENRAC_E_UNKNOWN);
    });
}

// The list's page (1) and a page under it (2), Dead Aim's page (3) with its own Back and a page
// under that (4), after the keyboard and mouse's (0).
struct Handover {
    openrac_mod* native = nullptr;
    openrac_mod* aim = nullptr;
};

// Loads the mods of a handover: Native+ shows the list and has an item, Dead Aim has another.
Handover load_the_handover() {
    Handover out;

    start("rac2");
    load_item("Keyb. and Mouse", true);
    out.native = load("native", false, [](openrac_mod* mod) {
        CHECK(page_of(mod, "Browser") == 1 && page_of(mod, "Sorted") == 2);
        CHECK(api_ui_pause_list_take(mod, 0) == OPENRAC_E_UNKNOWN);  // the keyboard's page
        CHECK(api_ui_pause_list_take(mod, 1) == OPENRAC_OK);
        CHECK(api_ui_pause_item(mod, "Native+", 1) == OPENRAC_HOOK_OK);
    });
    out.aim = load("aim", false, [](openrac_mod* mod) {
        CHECK(page_of(mod, "Dead Aim", OPENRAC_UI_OWN_BACK) == 3 && page_of(mod, "Curves") == 4);
        CHECK(api_ui_pause_list_take(mod, 3) == OPENRAC_E_TAKEN);
        CHECK(api_ui_pause_item(mod, "Dead Aim", 3) == OPENRAC_HOOK_OK);
    });

    return out;
}

// The items as the list's mod reads them, and who may open one, when.
void a_mod_reads_the_list() {
    const Handover m = load_the_handover();
    openrac_ui_pause_item_info info{sizeof info, 0, nullptr};

    CHECK(openrac_mod_pages_items(1) == 2 && label(1) == "Mods");
    CHECK(api_ui_pause_list_take(m.native, 1) == OPENRAC_E_TOO_LATE);
    CHECK(api_ui_pause_item_info(m.native, 0, &info) == OPENRAC_OK && info.mod == 1);
    CHECK(api_ui_pause_item_info(m.native, 1, &info) == OPENRAC_OK && info.mod == 2);
    CHECK(std::string(info.label) == "Dead Aim");
    CHECK(api_ui_pause_item_info(m.native, 2, &info) == OPENRAC_E_UNKNOWN);
    CHECK(api_ui_pause_item_info(m.native, -1, &info) == OPENRAC_E_UNKNOWN);
    info.size = 4;
    CHECK(api_ui_pause_item_info(m.native, 0, &info) == OPENRAC_E_UNKNOWN);
    // Not off the screen, nor by another mod, nor its own page again, nor past the last.
    CHECK(api_ui_pause_item_open(m.native, 1) == OPENRAC_E_UNKNOWN);
    show_item(kPause + 1);
    CHECK(log_since() == "1 show;" && title() == "Browser");
    CHECK(api_ui_pause_item_open(m.aim, 1) == OPENRAC_E_UNKNOWN);
    CHECK(api_ui_pause_item_open(m.native, 0) == OPENRAC_E_UNKNOWN);
    CHECK(api_ui_pause_item_open(m.native, 2) == OPENRAC_E_UNKNOWN);
}

// The list's mod opens another's page, which has the menu until it goes back.
void a_mod_hands_over() {
    const Handover m = load_the_handover();

    show_item(kPause + 1);
    // From a page under the list's, so that it comes back to that one.
    CHECK(api_ui_open(m.native, 2) == OPENRAC_HOOK_OK);
    tick();
    log_since();
    CHECK(api_ui_pause_item_open(m.native, 1) == OPENRAC_OK);
    tick();
    CHECK(log_since() == "2 hide;3 show;" && title() == "Dead Aim");
    // The input is Dead Aim's, and Native+ asks for nothing.
    tick(kCross);
    CHECK(log_since() == "3 choose;");
    CHECK(api_ui_open(m.native, 1) == OPENRAC_HOOK_UNKNOWN);
    CHECK(api_ui_pause_item_open(m.native, 1) == OPENRAC_E_UNKNOWN);
    // Dead Aim's own pages stay its own.
    CHECK(api_ui_open(m.aim, 4) == OPENRAC_HOOK_OK);
    tick();
    CHECK(log_since() == "3 hide;4 show;" && title() == "Curves");
    tick(kTriangle);
    CHECK(log_since() == "4 hide;3 show;");
    // Its first page has its own Back.
    tick(kTriangle);
    CHECK(log_since() == "3 back;" && title() == "Dead Aim");
    CHECK(api_ui_open(m.aim, OPENRAC_UI_GO_BACK) == OPENRAC_HOOK_OK);
    tick();
    CHECK(log_since() == "3 hide;2 show;" && title() == "Sorted" && g_backs == 0);
    tick(kTriangle);
    CHECK(log_since() == "2 hide;1 show;");
    tick(kTriangle);
    CHECK(g_backs == 1);
}

// Leaving the pause menu from the opened page closes it all, and the next visit starts at the list.
void leaving_closes_the_handover() {
    const Handover m = load_the_handover();

    show_item(kPause + 1);
    CHECK(api_ui_pause_item_open(m.native, 1) == OPENRAC_OK);
    tick();
    log_since();
    show_item(-1);
    CHECK(log_since() == "3 hide;" && title().empty());
    show_item(kPause + 1);
    CHECK(log_since() == "1 show;" && title() == "Browser");
    CHECK(api_ui_pause_item_open(m.native, 1) == OPENRAC_OK);
}

// The rows the list's mod draws are OpenRAC's on the page it opened, and its own again after.
void the_opened_page_keeps_its_rows() {
    namespace rows = mods::menu_rows;
    const Handover m = load_the_handover();
    // Nothing plays here, so no overlay phase is on (rows::taken): who has the rows is read as the
    // mod reads them.
    openrac_menu_view view{};

    view.size = sizeof view;
    CHECK(rows::take(m.native, OPENRAC_MENU_PAGES) == OPENRAC_OK);
    show_item(kPause + 1);
    (void)openrac_menu_rows_mod_page(0, 1, nullptr);
    CHECK(api_menu_view(m.native, OPENRAC_MENU_PAGES, &view) == OPENRAC_OK);
    CHECK(api_ui_pause_item_open(m.native, 1) == OPENRAC_OK);
    tick();
    (void)openrac_menu_rows_mod_page(0, 1, nullptr);
    CHECK(api_menu_view(m.native, OPENRAC_MENU_PAGES, &view) == OPENRAC_E_UNKNOWN);
    CHECK(api_menu_view(m.aim, OPENRAC_MENU_PAGES, &view) == OPENRAC_OK);
    CHECK(std::string(view.title) == "Dead Aim");
    CHECK(api_ui_open(m.aim, OPENRAC_UI_GO_BACK) == OPENRAC_HOOK_OK);
    tick();
    (void)openrac_menu_rows_mod_page(0, 1, nullptr);
    CHECK(api_menu_view(m.native, OPENRAC_MENU_PAGES, &view) == OPENRAC_OK);
    CHECK(std::string(view.title) == "Browser");
}

// The row is there with no item at all once a mod shows the list.
void the_row_stays_without_items() {
    start("rac2");
    load("native", false, [](openrac_mod* mod) {
        CHECK(api_ui_pause_list_take(mod, page_of(mod, "Browser")) == OPENRAC_OK);
    });
    CHECK(openrac_mod_pages_items(1) == 1 && label(0) == "Mods");
    show_item(kPause);
    CHECK(log_since() == "0 show;");
}

}  // namespace

int main() {
    items_that_fit_have_their_rows();
    items_that_do_not_fit_share_a_row();
    the_items_have_a_limit();
    a_mod_reads_the_list();
    a_mod_hands_over();
    leaving_closes_the_handover();
    the_opened_page_keeps_its_rows();
    the_row_stays_without_items();
    openrac_game_mod_pages = nullptr;
    mods::reset();

    return openrac::test::result();
}
