// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// A game that two computers play in step (openrac/in_step.h): the program's part of it.

#include "openrac/in_step.h"

#include <cstdio>
#include <string>

#include "openrac/game_host.h"
#include "openrac/match_room.h"
#include "program/program.h"

#ifdef OPENRAC_FRONTEND
#include <SDL3/SDL_clipboard.h>

#include "common/env.h"
#include "match_room_page.h"
#include "settings.h"
#endif

extern "C" {

const struct openrac_match_room* openrac_game_match_room = nullptr;

int openrac_match_room_busy(void) {
    // A game without such matches.
    if (openrac_game_match_room == nullptr) {
        return 0;
    }

    openrac_match_room_view view{};

    openrac_game_match_room->look(&view);

    return view.state != OPENRAC_MATCH_ROOM_NONE ? 1 : 0;
}

const char* openrac_match_room_server(void) {
#ifdef OPENRAC_FRONTEND
    static std::string server;

    server = openrac::match_room::server_of(
        openrac::env::value(openrac::env::Var::Server).value_or(""),
        openrac::settings::get().match_server
    );

    return server.c_str();
#else
    return nullptr;
#endif
}

void openrac_match_room_code_in(const char* text, char code[OPENRAC_MATCH_ROOM_CODE + 1]) {
    code[0] = '\0';
#ifdef OPENRAC_FRONTEND
    openrac::match_room::CodeEntry entry;

    entry.paste(text);
    std::snprintf(code, OPENRAC_MATCH_ROOM_CODE + 1, "%s", entry.code().c_str());
#else
    (void)text;
#endif
}

void openrac_match_room_copy(const char* code) {
#ifdef OPENRAC_FRONTEND
    // A window that nobody sees leaves the clipboard to the others.
    if (!openrac::env::flag(openrac::env::Var::Hidden)) {
        SDL_SetClipboardText(code);
    }
#else
    (void)code;
#endif
}

void openrac_in_step_begin(void) {
    openrac::program::sound_in_step(true);
}

void openrac_in_step_end(void) {
    openrac::program::sound_in_step(false);
}

void openrac_in_step_sound(void) {
    openrac::program::sound_tick_in_step();
}

void openrac_in_step_wait(void) {
    // A blank says that the next display list begins a new frame. This one is not the game's.
    const bool since_kick = openrac::program::g_vsync_since_kick;

    (void)openrac_game_vsync();
    openrac::program::g_vsync_since_kick = since_kick;
}

}  // extern "C"
