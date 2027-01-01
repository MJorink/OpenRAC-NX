/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * This player's saved campaigns for HOST GAME: the four files of the memory card's folder, read as
 * they lie there (save_format.h). They are only read. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#include "mp_front_live.h"
#include "openrac/game_host.h"
#include "openrac/net_frame.h"
#include "save_format.h"

/* The card is looked at again after this long, in milliseconds. */
#define LOOK_AGAIN_MS 2000
/* A level's progress (0x001F87F0): 12 bytes a mission, its flags, how often it was won, and one more than
 * the hardest difficulty it was won in. */
#define CHUNK_MISSIONS 7009
#define MISSION_BYTES 12
#define MISSION_FLAGS 8
#define MISSION_BEST 10
#define MISSION_OPEN 2
/* The story's levels, and how far from them the ones for several players are. */
#define LEVELS 15
#define APART 20

static struct {
    openrac_front_save row;
    long long at, size; /* of the file read last, to read it again only when it changed */
    uint8_t missions[64 * MISSION_BYTES]; /* of the level it goes on in */
} g_saves[RAC4_SAVE_SLOTS];

static openrac_front_save g_rows[RAC4_SAVE_SLOTS];
static double g_looked;
static int g_known;

/* Writes `value` with a comma at each thousand. */
static void say_number(char* out, size_t size, unsigned value) {
    char digits[12];
    const int count = snprintf(digits, sizeof digits, "%u", value);
    size_t used = 0;

    for (int n = 0; n < count && used + 2 < size; n++) {
        if (n > 0 && (count - n) % 3 == 0) {
            out[used++] = ',';
        }

        out[used++] = digits[n];
    }

    out[used] = 0;
}

static void take(int slot, const uint8_t* bytes, uint32_t size, time_t when) {
    openrac_front_save* const row = &g_saves[slot].row;
    int32_t level, bolts, seconds;

    memset(row, 0, sizeof *row);
    row->difficulty = -1; /* a save does not hold it */

    if (!rac4_save_whole(bytes, size) || !rac4_save_info(bytes, size, &level, &bolts, &seconds)) {
        return;
    }

    /* One saved in a split screen names the same place by its other number. */
    const int planet = (level - 1) % APART + 1;

    if (planet > LEVELS) {
        return;
    }

    const uint8_t* const section =
        bytes + 8 + RAC4_SAVE_GLOBAL_SIZE + (uint32_t)(planet - 1) * RAC4_SAVE_LEVEL_SIZE;
    uint32_t length = 0;
    const uint8_t* const missions =
        openrac_save_chunk(section, RAC4_SAVE_LEVEL_SIZE, CHUNK_MISSIONS, &length);

    if (missions == NULL || length < sizeof g_saves[slot].missions) {
        return;
    }

    memcpy(g_saves[slot].missions, missions, sizeof g_saves[slot].missions);
    row->used = 1;
    row->planet.level = planet;
    say_number(row->bolts, sizeof row->bolts, bolts > 0 ? (unsigned)bolts : 0u);

    const struct tm* const local = localtime(&when);

    if (local != NULL) {
        strftime(row->saved, sizeof row->saved, "%m/%d/%Y %H:%M", local);
    }
}

static void look_at(int slot) {
    char path[1200];
    struct stat now;

    snprintf(path, sizeof path, "%s/%s/save%d.bin", openrac_game_card_dir, RAC4_SAVE_FOLDER, slot);

    if (stat(path, &now) != 0) {
        memset(&g_saves[slot], 0, sizeof g_saves[slot]);
        return;
    }
    if (g_saves[slot].at == (long long)now.st_mtime
        && g_saves[slot].size == (long long)now.st_size) {
        return;
    }

    uint8_t* const bytes = malloc(RAC4_SAVE_SIZE);
    FILE* const file = fopen(path, "rb");

    if (bytes != NULL && file != NULL) {
        take(slot, bytes, (uint32_t)fread(bytes, 1, RAC4_SAVE_SIZE, file), now.st_mtime);
        g_saves[slot].at = (long long)now.st_mtime;
        g_saves[slot].size = (long long)now.st_size;
    }
    if (file != NULL) {
        fclose(file);
    }

    free(bytes);
}

static void look(void) {
    const double now = openrac_net_ms();

    if (openrac_game_card_dir == NULL || (g_known && now - g_looked < LOOK_AGAIN_MS)) {
        return;
    }

    g_known = 1;
    g_looked = now;

    for (int n = 0; n < RAC4_SAVE_SLOTS; n++) {
        look_at(n);
    }
}

const openrac_front_save* rac4_front_saves(int* count) {
    look();
    *count = RAC4_SAVE_SLOTS;

    for (int n = 0; n < RAC4_SAVE_SLOTS; n++) {
        g_rows[n] = g_saves[n].row;

        /* The planet's name is in the language of now. */
        if (g_rows[n].used) {
            rac4_front_planet(&g_rows[n].planet, g_saves[n].row.planet.level);
        }
    }

    return g_rows;
}

int rac4_front_save_level(int slot) {
    look();

    return slot >= 0 && slot < RAC4_SAVE_SLOTS && g_saves[slot].row.used
               ? g_saves[slot].row.planet.level
               : 0;
}

void rac4_front_save_missions(int slot, openrac_front_mission* missions, int count) {
    if (rac4_front_save_level(slot) == 0) {
        return;
    }

    for (int n = 0; n < count; n++) {
        const uint8_t* const at = &g_saves[slot].missions[missions[n].id * MISSION_BYTES];

        missions[n].open =
            missions[n].id == 0 || (at[MISSION_FLAGS] & MISSION_OPEN) != 0 || at[MISSION_BEST] != 0;
        missions[n].stars = at[MISSION_BEST] > 5 ? 5 : at[MISSION_BEST];
    }
}
