/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Drive the online settings with the commands from draw_options. Read the results back
 * through the Multiplayer tab's option keys, wheel slots, filters and social profile.
 * Check the room options written when switching maps and modes. */
#undef NDEBUG
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "game/common/lib/mp_text.h"
#include "mp_filters.h"
#include "mp_front_parts.h"
#include "openrac/game_host.h"
#include "openrac/social.h"

/* The network fixture supplies its own seat count. Exercise the real option writer without
 * entering the disc's listing, room and player calls. */
int mp_func_L39_006CC120(int);
void mp_func_L39_006CC340(int, int, int);
void mp_func_L39_006CC360(int, int);
void mp_func_L39_006CC158(int, int);
int mp_func_00183BDC(void);
int mp_func_L39_006D4ED8(int, int, int, int, int, int, int);
int mp_func_L39_006D3A30(int, int, int, int);
void mp_func_00196208(void);
void mp_func_0019AE90(int mode);
#define rac3_front_seats test_create_seats
#include "../game/rac3-pal/host/mp_front_create.c"
#undef rac3_front_seats

static openrac_front_state state;
static int stepped;

/* The preset a lobby wheel slot shows. */
static const char* lobby_preset(int slot) {
    return mp_text_quick(0, mp_text_quick_slot(MP_QUICK_LOBBY, slot));
}

/* The network fixture owns the option store. Its live chat slots stand in for saved strings. */
const char* openrac_game_quick_phrase(int id, const char* text) {
    assert((unsigned)id < 8);
    char* saved = openrac_online.hud.phrases[id];

    if (text) {
        assert(strlen(text) <= 128);
        strcpy(saved, text);
    }

    return saved;
}

/* A microphone and speaker with different stable keys, plus their defaults. */
static int device(int input, int key, int by, char label[128]) {
    snprintf(label, 128, "%s", key ? input ? "Mic" : "Speakers" : "Default");
    return !by ? key : key ? 0 : input ? 101 : 202;
}

/* A fresh state reflects changes from either editor. */
static void fill(void) {
    state = (openrac_front_state){0};
    openrac_front_fill_settings(&state);
    assert(state.setting_count == 74 && state.setting_page_count == 5);
}

/* The command carries the id of the row, even in a filtered tab. */
static void step(int id, int by, float share) {
    const openrac_front_command command =
        {.kind = OPENRAC_FRONT_DO_SETTING, .id = id, .value = by, .share = share};
    assert(openrac_front_settings_command(&command));
    fill();
}

/* The text prompt can deliver more bytes than fit in the saved phrase. */
static void write_text(int id, const char* text) {
    openrac_front_command command = {.kind = OPENRAC_FRONT_DO_SETTING_TEXT, .id = id};
    snprintf(command.text, sizeof command.text, "%s", text);
    assert(openrac_front_settings_command(&command));
    fill();
}

/* Find a section or control by its visible label. */
static int row(const char* label) {
    for (int i = 0; i < state.setting_count; ++i) {
        if (!strcmp(state.settings[i].label, label)) {
            return i;
        }
    }

    assert(0);
    return -1;
}

/* Disabled controls explain what is missing and cannot write through stale commands. */
static void test_dependencies(void) {
    fill();
    const openrac_front_option* rows = state.settings;
    const int volume = row("VOICE VOLUME");
    const int gate = row("DETECTION LEVEL");
    const int mic = row("MICROPHONE:");
    assert(!rows[volume].enabled && strstr(rows[volume].help, "voice chat"));
    step(volume, 0, 0);
    assert(openrac_game_option("game_voice_volume", 80) == 80);
    openrac_game_set_option("game_voice", 1);
    fill();
    assert(rows == state.settings && rows[volume].enabled && !rows[mic].enabled);
    openrac_online.voice_device = device;
    openrac_game_set_option("game_voice_push", 1);
    fill();
    assert(rows[mic].enabled && !rows[gate].enabled && strstr(rows[gate].help, "push"));
    openrac_game_set_option("game_voice_push", 0);
    openrac_game_set_option("game_chat", 0);
    fill();
    assert(rows[gate].enabled && !rows[row("CHAT LINES")].enabled);
    assert(!rows[row("INVISIBLE")].enabled);
    openrac_game_set_option("game_chat", 1);
    fill();
    const char* pages[] = {"VOICE", "CHAT", "PRIVACY", "DISPLAY", "CONNECTION"};
    for (int i = 0; i < state.setting_page_count; ++i) {
        assert(!strcmp(state.setting_pages[i], pages[i]));
    }

    for (int i = 0; i < state.setting_count; ++i) {
        assert(rows[i].id == i && (unsigned)rows[i].page < 5);
        assert(rows[i].label[0] && !strpbrk(rows[i].label, "abcdefghijklmnopqrstuvwxyz"));
        assert(rows[i].kind == OPENRAC_FRONT_OPTION_HEADING || rows[i].help[0]);
    }
}

/* The launcher returns a schema 2 snapshot with one player name and no social lists. */
static void test_profile(const char** reply) {
    char snapshot[169];
    memset(snapshot, '0', sizeof snapshot - 1);
    memcpy(snapshot, "1 1 02", 6);
    memset(snapshot + 6, 'a', 64);
    memcpy(snapshot + 70, "01004e", 6);
    snapshot[168] = 0;
    *reply = snapshot;
    assert(openrac_social_refresh());
    fill();
    const int id = row("INVISIBLE");
    assert(state.settings[id].enabled && !state.settings[id].on);

    /* The acknowledged profile is the only source for this switch. */
    snapshot[77] = '1';
    step(id, 1, 0);
    assert(openrac_social_read()->invisible && state.settings[id].on);
    ++stepped;
    snapshot[81] = '1';
    assert(openrac_social_refresh());
    fill();
    assert(!state.settings[id].enabled && strstr(state.settings[id].help, "Open your profile"));
    openrac_social_clear();
    *reply = NULL;
}

/* Test the exact stored integer behind every ordinary control, including slider steps. */
static void test_controls(void) {
    static const struct {
        const char* key;
        int value;
    } expected[] = {{"game_voice", 0},          {"game_voice_volume", 81},
                    {"game_voice_mute", 1},     {"game_voice_push", 1},
                    {"game_voice_pad", 1},      {"game_voice_input", 101},
                    {"game_voice_output", 202}, {"game_voice_mic", 101},
                    {"game_voice_gate", 6},     {"game_voice_3d", 0},
                    {"game_voice_mono", 1},     {"game_voice_saver", 1},
                    {"game_chat", 0},           {"game_chat_filter", 0},
                    {"game_quick_only", 1},     {"game_chat_events", 0},
                    {"game_chat_pad", 2},       {"game_ping_pad", 1},
                    {"game_card_visible", 0},   {NULL, 0},
                    {"game_chat_lines", 6},     {"game_chat_seconds", 9},
                    {"game_chat_size", 105},    {"game_chat_background", 5},
                    {"game_ping_markers", 0},   {"game_score_badges", 0},
                    {"game_voice_overlay", 0}};

    for (int i = 0; i < (int)(sizeof expected / sizeof expected[0]); ++i) {
        const char* key = expected[i].key;

        /* Account visibility uses the launcher instead of an integer option. */
        if (!key) {
            continue;
        }

        fill();
        const openrac_front_option before = state.settings[i];
        assert(before.enabled);
        const int toggle = before.kind == OPENRAC_FRONT_OPTION_TOGGLE;
        step(i, toggle ? !before.on : 1, before.share + before.step);
        assert(openrac_game_option(key, -1) == expected[i].value);
        ++stepped;
        const openrac_front_option after = state.settings[i];

        /* Reverse the step so a parent control cannot disable the next test. */
        if (toggle) {
            assert(after.on != before.on);
            step(i, before.on, 0);
        } else {
            assert(strcmp(before.value, after.value));
            step(i, -1, before.share);
        }
    }

    const int size = row("CHAT TEXT SIZE");
    step(size, 0, -1);
    assert(openrac_game_option("game_chat_size", 0) == 75);
    step(size, 0, 2);
    step(size, 0, NAN);
    assert(openrac_game_option("game_chat_size", 0) == 160);
    openrac_game_set_option("game_chat_size", 120);
    fill();
    assert(!strcmp(state.settings[size].value, "120%"));
}

/* A custom line belongs to its wire id across swaps and quick-only mode. */
static void test_wheel(void) {
    static const char* const keys[] =
        {"game_quick_n",
         "game_quick_ne",
         "game_quick_e",
         "game_quick_se",
         "game_quick_s",
         "game_quick_sw",
         "game_quick_w",
         "game_quick_nw"};
    const int text = row("QUICK MESSAGES") + 1;
    const int wheel = row("WHEEL PRESETS") + 1;
    for (int i = 0; i < 8; ++i) {
        char message[32];
        snprintf(message, sizeof message, "Meet at %d", i);
        assert(state.settings[text + i].kind == OPENRAC_FRONT_OPTION_TEXT);
        assert(state.settings[text + i].most == 128);
        write_text(text + i, message);
        assert(!strcmp(openrac_game_quick_phrase(i, NULL), message));
        assert(!strcmp(state.settings[text + i].value, message));
        ++stepped;
        step(wheel + i, 1, 0);
        const int other = (i + 1) % 8;
        assert(openrac_game_option(keys[i], -1) == other);
        assert(openrac_game_option(keys[other], -1) == i);
        assert(!strcmp(state.settings[text + other].value, message));
        ++stepped;
        step(wheel + i, -1, 0);
    }

    openrac_game_set_option("game_quick_only", 1);
    write_text(text, "Ignored");
    assert(!state.settings[text].enabled);
    assert(!strcmp(state.settings[text].value, lobby_preset(0)));
    assert(!strcmp(openrac_game_quick_phrase(0, NULL), "Meet at 0"));
    openrac_game_set_option("game_quick_only", 0);
    write_text(text, lobby_preset(0));
    assert(!*openrac_game_quick_phrase(0, NULL));
}

/* An unchanged preview must not truncate the saved UTF-8 message. */
static void test_limits(void) {
    const int text = row("QUICK MESSAGES") + 1;
    char message[130];
    memset(message, 'a', 128);
    memcpy(message + 62, "é", 2);
    message[128] = 0;
    write_text(text, message);
    assert(strlen(state.settings[text].value) == 62);
    write_text(text, state.settings[text].value);
    assert(!strcmp(openrac_game_quick_phrase(0, NULL), message));
    message[128] = 'b';
    message[129] = 0;
    write_text(text, message);
    write_text(text, "\xc3");
    openrac_front_command command = {.kind = OPENRAC_FRONT_DO_SETTING_TEXT, .id = text};
    memset(command.text, 'q', sizeof command.text);
    assert(openrac_front_settings_command(&command));
    assert(strlen(openrac_game_quick_phrase(0, NULL)) == 128);
    step(-1, 1, 0);
    step(state.setting_count, 1, 0);
    command.kind = OPENRAC_FRONT_DO_RANKS;
    assert(!openrac_front_settings_command(&command));
}

/* Every list and host choice steps through mp_filters and keeps its final platform. */
static void test_filters(void) {
    for (int host = 0; host <= 1; ++host) {
        const int first = row(host ? "HOSTING" : "FIND GAME") + 1;
        for (int i = 0; i < mp_filter_count(host); ++i) {
            const int before = mp_filter_choice(host, i);
            step(first + i, 1, 0);
            const int next = mp_filter_choice(host, i);
            assert(next != before);
            assert(!strcmp(state.settings[first + i].value, mp_filter_value(host, i, next)));
            ++stepped;
            step(first + i, -1, 0);
            assert(mp_filter_choice(host, i) == before);
        }

        for (int i = MP_FILTER_LINUX; i <= MP_FILTER_OTHER; ++i) {
            step(first + i, 1, 0);
        }

        step(first + MP_FILTER_WINDOWS, 1, 0);
        assert(!state.settings[first + MP_FILTER_WINDOWS].enabled);
        assert(mp_filter_platforms(host) == 1);
    }
}

/* Models the switches that the disc's mode selector sets before the player edits the rules
 * (seen in game code: net_set_mode_defaults). */
void mp_func_0019AE90(int mode) {
    GREF(uint8_t, GAME_SETTINGS + BLOCK_BASE_STRUCTURES) = mode != FRONT_DEATHMATCH;
    GREF(uint8_t, GAME_SETTINGS + BLOCK_NODES) = mode == FRONT_SIEGE;
    GREF(uint8_t, GAME_SETTINGS + BLOCK_BASES) = mode == FRONT_SIEGE;
}

/* Checks that Korgon's Base Lights return after a map without bases, even with nodes off
 * (seen in game code: net_set_mode_defaults, mp_create_submit). */
static void test_siege_base_lights(void) {
    const int korgon = 43 - FRONT_FIRST_LEVEL;

    GREF(uint8_t, GAME_SETTINGS + BLOCK_BASE_STRUCTURES) = 1;
    g_new.map = FIRST_MAP_NO_NODES;
    g_new.mode = FRONT_CTF;
    g_new.bases = 1;
    write_block();
    assert(GREF(uint8_t, GAME_SETTINGS + BLOCK_BASE_STRUCTURES) == 0);

    g_new.map = korgon;
    g_new.mode = FRONT_SIEGE;
    g_new.nodes = 0;
    write_block();
    assert(GREF(uint8_t, GAME_SETTINGS + BLOCK_BASE_STRUCTURES) == 1);
    assert(GREF(uint8_t, GAME_SETTINGS + BLOCK_BASES) == 1);
    assert(GREF(uint8_t, GAME_SETTINGS + BLOCK_NODES) == 0);

    /* Turning the guns off leaves the base itself in play. */
    g_new.bases = 0;
    write_block();
    assert(GREF(uint8_t, GAME_SETTINGS + BLOCK_BASE_STRUCTURES) == 1);
    assert(GREF(uint8_t, GAME_SETTINGS + BLOCK_BASES) == 0);

    g_new.mode = FRONT_DEATHMATCH;
    write_block();
    assert(GREF(uint8_t, GAME_SETTINGS + BLOCK_BASE_STRUCTURES) == 0);
    assert(GREF(uint8_t, GAME_SETTINGS + BLOCK_BASES) == 0);
}

/* Runs in a new instance of the network core, without a server or audio devices. */
int test_front_settings(const char** reply) {
    test_dependencies();
    test_profile(reply);
    test_controls();
    test_wheel();
    test_limits();
    test_filters();
    test_siege_base_lights();
    assert(stepped == 69);
    printf("7 settings tests passed, %d controls stepped\n", stepped);

    return 0;
}
