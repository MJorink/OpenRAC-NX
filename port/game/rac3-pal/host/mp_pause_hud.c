/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The way from a match's pause menu to the multiplayer settings, in local play and online: a line at
 * the foot of the paused player's view names the button, which opens the native settings. The game
 * darkens a paused view after its HUD, so the line is drawn after that (ui2d.c). The pause menu
 * itself has no use for Square (seen in game code: func_L39_005E4150). */
#include <math.h>
#include <rac3_version.h>
#include <string.h>

#include "../../common/lib/mp_text.h"
#include "game/common/lib/pad_report.h"
#include "mp_front.h"
#include "mp_hud_panel.h"
#include "mp_ping.h"
#include "mpui/words.h"
#include "openrac/frame.h"
#include "openrac/game_host.h"
#include "openrac/guest.h"
#include "openrac/mp_front_input.h"
#include "openrac/mp_front_settings.h"
#include "openrac/mp_ui.h"

/* The font the map prints with (mp_chat_hud.c). */
#define HUD_FONT RAC3_MADDR(0x00241470u)

/* In a pad's record: the buttons that went down in this update. */
#define PAD_PRESSED 0x1C4u
#define PAD_SQUARE 0x80u
/* Square's icon in the game's fonts. */
#define SQUARE_ICON 0x13

#define TEXT_BYTES 128

/* The view whose pause menu is up, kept until the game has darkened it. */
static struct {
    int waits;
    MpHud hud;
    float w, h;
} g_line;

/* Bit k: local player k has pressed Square since its last picture. A slow machine runs more than
 * one update for a picture, so a press seen only while drawing would be lost. */
static unsigned g_pressed;

/* The settings own one paused player and leave the other player's controller alone. */
static int g_owner = -1;
static openrac_front_pad g_pad;
static int g_release = -1;

void mp_pause_reset(void) {
    /* A map can end with the chat editor or the settings open. */
    if (g_owner >= 0) {
        openrac_game_text_input(0);
        openrac_mp_ui_blur();
        openrac_front_reset();
    }

    g_owner = -1;
    g_release = -1;
    g_pad = (openrac_front_pad){0};
    g_pressed = 0;
    g_line.waits = 0;
}

void mp_pause_report(int port, uint8_t* report, int analog) {
    /* The host has one port per local player. Keep Back from closing the underlying pause. */
    if (port != g_owner && port != g_release) {
        return;
    }

    /* The game's menu bits are the active-low report bytes inverted and swapped (pad_report.h). */
    uint32_t held = ((uint32_t)report[0] << 8 | report[1]) ^ 0xFFFFu;

    /* Digital mode has no axes. The middle half of an analog axis is at rest. */
    if (analog) {
        held |= report[4] < 64 ? 0x8000u : 0;
        held |= report[4] > 192 ? 0x2000u : 0;
        held |= report[5] < 64 ? 0x1000u : 0;
        held |= report[5] > 192 ? 0x4000u : 0;
    }

    /* Accumulate presses until a picture is drawn. */
    if (port == g_owner) {
        g_pad.pressed |= held & ~g_pad.held;
        g_pad.held = held;
    } else if ((held & 0x10u) == 0) { /* Triangle, the menu's Back button. */
        g_release = -1;
    }

    /* No buttons, centred sticks and released pressure sensors (pad_report.h). */
    memset(report, 0xFF, 2);
    memset(report + 2, analog ? 0x80 : 0, 4);
    memset(report + 6, 0, OPENRAC_PAD_REPORT - 6);
}

/* Gives the shared input reader just the presses since its last poll. */
static int pause_pad(openrac_front_pad* out) {
    *out = g_pad;
    g_pad.pressed = 0;
    return 1;
}

int mp_pause_covers(void) {
    /* Both views lose their reticles on the opening frame, before mp_pause_view takes the press. */
    return g_owner >= 0 || g_pressed != 0;
}

void mp_pause_settings(void) {
    /* Neither the lobby's data nor its commands are valid on a map. */
    if (g_owner < 0) {
        return;
    }

    openrac_front_state state = {.stage = OPENRAC_FRONT_STAGE_PAUSE, .local = 1};
    openrac_front_fill_settings(&state);
    const openrac_front_input input =
        openrac_front_read_input(openrac_game_loaded_overlay(), pause_pad, 0);

    rac3_front_shapes_kept(1);
    const uint32_t sounds = openrac_front_frame(&state, &input);
    rac3_front_shapes_kept(0);
    openrac_frame_anchor(0);

    /* Only preference edits are accepted while paused. */
    for (openrac_front_command command; openrac_front_take(&command);) {
        openrac_front_settings_command(&command);
    }

    /* A closed page returns to the same player's pause, without leaving the match. */
    if (openrac_front_screen() == OPENRAC_FRONT_CLOSED) {
        const int owner = g_owner;
        mp_pause_reset();
        g_release = owner;
    }

    rac3_front_play_sounds(sounds);
}

void mp_pause_pads(void) {
    /* Losing the pause also releases its input, even when no HUD is drawn. */
    if (g_owner >= 0 && !rac3_mp_paused_pad(g_owner)) {
        mp_pause_reset();
    }

    for (int local = 0; local < 2; local++) {
        const gaddr pad = rac3_mp_paused_pad(local);

        if (pad != 0 && (GREF(uint32_t, pad + PAD_PRESSED) & PAD_SQUARE)) {
            g_pressed |= 1u << local;
        }
    }
}

void mp_pause_view(int local, const MpHud* hud) {
    const unsigned bit = 1u << local;
    const int pressed = (g_pressed & bit) != 0;

    g_pressed &= ~bit;
    g_line.waits = rac3_mp_paused_pad(local) != 0 && mp_hud_size(&g_line.w, &g_line.h);

    if (!g_line.waits) {
        return;
    }

    g_line.hud = *hud;

    /* Only the player who opened the page can operate it. */
    if (pressed && g_owner < 0) {
        g_owner = local;
        rac3_front_install();
        rac3_front_play_sounds(OPENRAC_FRONT_SOUND_SELECT);
    }

    /* The settings have their own prompts. */
    if (g_owner >= 0) {
        g_line.waits = 0;
    }
}

int mp_pause_waits(void) {
    return g_line.waits;
}

void mp_pause_draw(void) {
    const MpHud* hud = &g_line.hud;

    g_line.waits = 0;

    GFRAME(text, TEXT_BYTES);
    char* line = (char*)G(text);

    line[0] = SQUARE_ICON;
    line[1] = ' ';
    mp_text_hud(
        line + 2, TEXT_BYTES - 2, openrac_say("MULTIPLAYER SETTINGS"), openrac_online.hud.glyphs
    );

    const int saved = GREF(int, HUD_FONT);

    hud->font(1);

    /* A long text, or a view half as wide, narrows the letters. */
    const int length = (int)strlen(line);
    const float size = 0.7f;
    const float wide = (float)hud->width((int)text, length, size);
    const float across = size * fminf(1.0f, g_line.w * 0.9f / fmaxf(wide, 1.0f));

    hud->print(
        g_line.w * 0.5f,
        g_line.h * 0.93f,
        across,
        size,
        (int)MP_PANEL_NORMAL,
        (int)text,
        length,
        4, /* centred both ways */
        1,
        0x80000000u,
        1,
        1
    );
    hud->font(saved);
}
