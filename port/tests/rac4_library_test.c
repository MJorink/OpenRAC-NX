/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * What Deadlocked did with the console's own hardware and the port does for itself: the kernel's
 * clock and alarms (host/clock.c), the stored order of its 8-bit textures (host/texels.c) and the
 * frame kept under its pause menu (host/kept_picture.c). No disc is read. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "game/rac4-ntsc/host/coop.h"
#include "game/rac4-ntsc/host/coop_card.h"
#include "game/rac4-ntsc/host/coop_state.h"
#include "game/rac4-ntsc/host/kept_picture.h"
#include "game/rac4-ntsc/host/mp_front_live.h"
#include "game/rac4-ntsc/host/mp_match.h"
#include "game/rac4-ntsc/host/rac4_game.h"
#include "openrac/frame.h"
#include "openrac/game_host.h"
#include "openrac/guest.h"
#include "openrac/net_frame.h"
#include "openrac/sound_engine.h"

long long func_0012E370(void);
int func_0012EAA8(unsigned long long ticks, int handler, int argument);
int func_0012E978(unsigned long long ticks, gaddr handler, gaddr argument);
int func_0012EB98(int alarm);
int func_00461440(gaddr texels, int base, int width, int height);
void func_004E7D90(int to, int frame, int bytes);
void func_L00_006796D0(int from, int frame, int bytes);

static uint8_t memory[0x240000];
uint8_t* openrac_guest_base = memory;

/* One program is loaded: every address is its own. */
gaddr openrac_relocate_low, openrac_relocate_high;

gaddr openrac_relocate_data(gaddr address) {
    return address;
}

/* Fails the program with the line of the check that did not hold. */
static void check(int ok, int line) {
    if (!ok) {
        fprintf(stderr, "rac4 library check failed at line %d\n", line);
        exit(1);
    }
}

#define CHECK(value) check((value), __LINE__)

/* The host's clock, as the test sets it. */
static int64_t now_ns = 5000000000;

int64_t openrac_net_ns(void) {
    return now_ns;
}

/* The one function at a game address: the vertical blank's alarm handler, which sets the next alarm
 * while some are left. */
#define HANDLER 0x001618B0u

static int handled, last_alarm, left;

static int handler(int alarm, int clock, int count, int argument) {
    CHECK(clock == 0 && count == 0 && argument == 0x00173BB8);
    ++handled;
    last_alarm = alarm;

    if (left > 0) {
        --left;
        func_0012EAA8(0, (int)HANDLER, argument);
    }

    return 0;
}

openrac_host_fn openrac_guest_function(gaddr address) {
    CHECK(address == HANDLER);
    return (openrac_host_fn)handler;
}

/* The keyboard's repeat and the online waits divide the time by 0x24000 for milliseconds. */
static void test_clock(void) {
    CHECK(func_0012E370() == 0x24000);
    now_ns += 250000000; /* a quarter of a second */
    CHECK(func_0012E370() == 251LL * 0x24000);
    now_ns += 3600LL * 1000000000 * 1000; /* a thousand hours on, nothing has overflowed */
    CHECK(func_0012E370() == (3600LL * 1000000 + 251) * 0x24000);
}

static void test_alarms(void) {
    left = 5;
    CHECK(func_0012EAA8(0, (int)HANDLER, 0x00173BB8) > 0);
    CHECK(handled == 6 && left == 0 && last_alarm > 0);
    CHECK(func_0012E978(147456u * 20u, HANDLER, 0x00173BB8u) > 0 && handled == 7);
    /* A time-out of thirty seconds does not come; without a handler there is no alarm. */
    CHECK(func_0012E978(147456ull * 30000u, HANDLER, 0x00173BB8u) > 0 && handled == 7);
    CHECK(func_0012EAA8(0, 0, 0) < 0 && handled == 7);
    CHECK(func_0012EB98(last_alarm) == 0);
}

/* The texel that stored byte `i` is, as the texture readers work it out (common/frontend/
 * ui_images.cpp, untiled; tools' unswizzle): the order the level's own textures are in. */
static size_t texel_of(size_t i, size_t width) {
    const size_t pair = i / (width * 2);
    const size_t row = pair % 2 == 0 ? pair * 2 : (pair - 1) * 2 + 1;
    const size_t block = i % (width * 2) / 32, quad = i / 4 % 4, odd = i % 2;
    const size_t turn = (i / 16 + pair / 2) % 2;
    const size_t lane = (i % 4 + (odd == 0 ? turn : 4 - turn)) % 4;

    return (quad + (lane + block * 4) * 4) % width + (row + odd * 2) * width;
}

static void test_texels(void) {
    static const int sizes[][2] = {{16, 16}, {64, 32}, {32, 64}, {256, 128}};
    const gaddr at = 0x1000u;

    for (size_t s = 0; s < sizeof sizes / sizeof *sizes; ++s) {
        const size_t width = (size_t)sizes[s][0], bytes = width * (size_t)sizes[s][1];
        uint32_t random = 1;
        uint8_t* rows = malloc(bytes);

        CHECK(rows != NULL);

        for (size_t i = 0; i < bytes; ++i) {
            random = random * 1103515245u + 12345u;
            rows[i] = memory[at + i] = (uint8_t)(random >> 16);
        }

        memory[at + bytes] = 0xA5;
        func_00461440(at, 0, sizes[s][0], sizes[s][1]);

        for (size_t i = 0; i < bytes; ++i) {
            CHECK(memory[at + i] == rows[texel_of(i, width)]);
        }

        CHECK(memory[at + bytes] == 0xA5);
        free(rows);
    }

    /* The half of a 16 texel picture. */
    memcpy(&memory[at], "0123456789abcdef", 16);
    func_00461440(at, 0, 8, 8);
    CHECK(memcmp(&memory[at], "0123456789abcdef", 16) == 0);
}

static uint32_t kept, drawn, before;
static uint32_t loads, backdrops;

void openrac_frame_snapshot_world(uint32_t id) {
    kept = id;
}

void openrac_frame_picture(uint32_t id, const float* rect, uint32_t rgba, int blend) {
    CHECK(rect == NULL && rgba == 0x80808080u);
    CHECK(blend == (OPENRAC_BLEND_OPAQUE | OPENRAC_PICTURE_WHOLE));
    drawn = id;
}

void openrac_frame_snapshot(uint32_t id) {
    before = id;
}

uint32_t rac4_program_loads(void) {
    return loads;
}

void rac4_menu_backdrop_draw(void) {
    ++backdrops;
}

/* A menu opens after a fade to black: it stands on what the fade covered. */
static void test_pause_after_fade(void) {
    uint32_t* const frames = (uint32_t*)&memory[0x002211CCu];

    *frames = 100;
    rac4_picture_covered(0x10000000u);
    CHECK(before != 0 && before != kept);
    before = 0;

    /* The fade goes on: the view it began with is kept, not a darker one. */
    *frames = 101;
    CHECK(rac4_picture_covered(0x80000000u));
    CHECK(before == 0);

    *frames = 102;
    kept = drawn = 0;
    func_004E7D90(0x1000, 0x80000, 0xD0000);
    func_L00_006796D0(0x1000, 0x80000, 0xD0000);
    CHECK(kept == 0 && drawn != 0 && backdrops == 0);

    /* The fade held over the page's picture is left out, a lighter shade or a colour is not. */
    CHECK(!rac4_picture_covered(0x80000000u));
    CHECK(rac4_picture_covered(0x40000000u));
    CHECK(rac4_picture_covered(0x800000FFu));
    *frames = 103;
    CHECK(rac4_picture_covered(0x80000000u));

    /* Another level was loaded since and has shown nothing: the menus' picture. */
    drawn = 0;
    ++loads;
    func_004E7D90(0x1000, 0x80000, 0xD0000);
    func_L00_006796D0(0x1000, 0x80000, 0xD0000);
    CHECK(kept == 0 && drawn == 0 && backdrops == 1);

    /* The fade is long over: the last view, as ever. */
    *frames = 200;
    func_004E7D90(0x1000, 0x80000, 0xD0000);
    func_L00_006796D0(0x1000, 0x80000, 0xD0000);
    CHECK(kept != 0 && drawn == kept);
}

static void test_pause(void) {
    func_004E7D90(0x1000, 0x80000, 0xD0000);
    CHECK(kept != 0 && drawn == 0);
    func_L00_006796D0(0x1000, 0x80000, 0xD0000);
    CHECK(drawn == kept);
    /* The game's memory for the tiles is not written. */
    CHECK(memory[0x100] == 0);
}

/* Each part of the host's copy can fail independently. */
static int card_ok, state_ok, sound_ok;

/* The first copy carries one byte of card data in this test. */
int coop_card_apply(const char* dir, const uint8_t* bytes, size_t size) {
    CHECK(dir != NULL && size == 1 && *bytes == 'c');
    return card_ok;
}

/* Memory follows the optional card and extends to the end of the message. */
int coop_state_apply(const uint8_t* copy, size_t size) {
    CHECK(size == 1 && *copy == 'm');
    return state_ok;
}

/* The handle count excludes alignment padding. Sound returns zero on success. */
int openrac_sound_handles_load(const void* input, size_t size) {
    CHECK(size == 1 && *(const uint8_t*)input == 's');
    return sound_ok ? 0 : -1;
}

/* A guest takes the host's tick only after restoring the entire copy. */
static void test_restore(void) {
    /* Kind, run, tick, six date words, two lengths and one padded sound word. */
    uint32_t words[] = {0, 1, 7, 0, 0, 0, 0, 0, 0, 1, 1, 's', 0};
    uint8_t* copy = (uint8_t*)words;
    const uint32_t card = sizeof words - sizeof words[0];

    const uint32_t size = card + 2; /* a byte each of card and memory */
    uint32_t tick = 0;

    copy[card] = 'c';
    copy[card + 1] = 'm';
    state_ok = sound_ok = 1;
    CHECK(rac4_coop_restore(copy, size, "", &tick) == RAC4_COOP_CARD_FAILED);
    CHECK(tick == 0);
    card_ok = 1;
    state_ok = 0;
    CHECK(rac4_coop_restore(copy, size, "", &tick) == RAC4_COOP_NOT_ALIKE);
    state_ok = 1;
    sound_ok = 0;
    CHECK(rac4_coop_restore(copy, size, "", &tick) == RAC4_COOP_NOT_ALIKE);
    sound_ok = 1;
    CHECK(rac4_coop_restore(copy, size, NULL, &tick) == RAC4_COOP_CARD_FAILED);
    CHECK(tick == 0);
    CHECK(rac4_coop_restore(copy, size - 1, "", &tick) == RAC4_COOP_NOT_ALIKE);
    words[10] = UINT32_MAX; /* a card length that would wrap on a 32-bit host */
    CHECK(rac4_coop_restore(copy, size, "", &tick) == RAC4_COOP_NOT_ALIKE);
    words[9] = UINT32_MAX; /* the handle count must fit before rounding */
    words[10] = 1;
    CHECK(rac4_coop_restore(copy, size, "", &tick) == RAC4_COOP_NOT_ALIKE);
    CHECK(tick == 0);

    words[9] = 1;
    CHECK(rac4_coop_restore(copy, size, "", &tick) == RAC4_COOP_GOES_ON);
    CHECK(tick == words[2]);
    /* A later meeting can omit the card. */
    words[10] = 0;
    copy[card] = 'm';
    CHECK(rac4_coop_restore(copy, size - 1, NULL, &tick) == RAC4_COOP_GOES_ON);
}

static enum mp_match_phase match;
static int game_phase, destination, redrawn;
const openrac_game_play* openrac_game_play_host;

/* The loading pack has no copy of the menu's snapshot. */
int rac4_front_waiting(void) {
    ++redrawn;
    return 1;
}

/* The phase chosen by the loading test. */
enum mp_match_phase rac4_mp_match_phase(void) {
    return match;
}

/* Reports the destination even while the lobby still owns the screen. */
static int phase(int32_t* level) {
    *level = destination;
    return game_phase;
}

/* Only the trip to a match can keep its last page, and never over play or after cancellation. */
static void test_loading_page(void) {
    static const openrac_game_play play = {.phase = phase};

    openrac_game_play_host = &play;
    game_phase = OPENRAC_GAME_PHASE_LOADING;
    before = drawn = 0;
    rac4_keep_loading_page();
    rac4_show_loading_page();
    CHECK(!before && !drawn);

    match = MATCH_PLAYING;
    rac4_keep_loading_page();
    rac4_show_loading_page();
    CHECK(!before && !drawn);

    /* The lobby fades after the request has been consumed. */
    destination = 44;
    GREF(int32_t, GAME_MODE) = 10; /* multiplayer menu */
    rac4_keep_loading_page();
    rac4_show_loading_page();
    CHECK(!before && !drawn && !redrawn);

    /* Same program, new renderer. The menu's page must be drawn from its data. */
    GREF(int32_t, GAME_MODE) = MODE_LOADING;
    GREF(int32_t, CURRENT_LEVEL) = destination;
    game_phase = OPENRAC_GAME_PHASE_FRONT_END;
    rac4_show_loading_page();
    CHECK(!before && !drawn && redrawn == 1);

    rac4_keep_loading_page();
    rac4_show_loading_page();
    CHECK(before && drawn == before && redrawn == 1);
    drawn = 0;

    /* The map has a fresh renderer. Never replay the lobby's texture there. */
    ++loads;
    game_phase = OPENRAC_GAME_PHASE_LOADING;
    rac4_show_loading_page();
    CHECK(!drawn);
    rac4_keep_loading_page();
    game_phase = OPENRAC_GAME_PHASE_PLAYING;
    rac4_show_loading_page();
    CHECK(!drawn);
    game_phase = OPENRAC_GAME_PHASE_LOADING;
    rac4_show_loading_page();
    CHECK(!drawn);

    rac4_keep_loading_page();
    match = MATCH_NONE;
    rac4_show_loading_page();
    CHECK(!drawn);
}

/* Run the library checks without a game. */
int main(void) {
    test_clock();
    test_alarms();
    test_texels();
    test_pause();
    test_pause_after_fade();
    test_restore();
    test_loading_page();

    return 0;
}
