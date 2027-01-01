/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Deadlocked's movie player (0x004EEEB0). As in Going Commando and Up Your Arsenal the native
 * player's sound counts the blanks, and the game draws its text over the recorded movie. Both
 * discs' movies are 4:3. The queue (0x004E5070) has already prepared the font pages, read the
 * subtitles and reset the counter. In-engine scenes have their own draw and clock.
 */
#include <rac4_version.h>
#include <stdint.h>
#include <string.h>

#include "openrac/game_host.h"
#include "rac4_game.h"

#define MOVIE_FLAGS 0x0021DAD8u
#define MOVIE_QUEUE 0x0023A800u
#define PLAYBACK 0x00237000u
#define OPTIONS 0x00171D38u
#define VIEW 0x001D3F40u
#define CURRENT_FONT 0x0021DEC4u
#define LIST_CURSOR 0x00221E20u

#define SUBTITLE_BYTES (16 * 2048)
#define CENTRE 256

/* All seven columns are byte offsets from the start of the 16-sector buffer. The first string
 * immediately follows the last row. Times are inclusive, in sixtieths on both discs. */
typedef struct {
    int16_t start, end, text[7];
} Cue;

_Static_assert(sizeof(Cue) == 18, "movie cue layout");

/* The game's text box (0x00455E40, 0x00455E78). */
typedef struct {
    int16_t top, bottom, left, right, x, y, width, height, spacing, flags;
    int16_t dx, dy, shadow_x, shadow_y;
} TextBox;

float func_00453928(float angle);
uint32_t func_00453C68(int from, int to, float part);
void func_00454350(int font);
void func_00454A70(
    float x,
    float y,
    float scale_x,
    float scale_y,
    unsigned long long colour,
    gaddr text,
    int length,
    int align,
    int shadow,
    unsigned long long shadow_colour,
    float dx,
    float dy
);
void func_00455E78(
    gaddr box,
    float scale_x,
    float scale_y,
    unsigned long long colour,
    gaddr text,
    int length,
    unsigned long long shadow_colour
);
void func_0044ABC0(int top, int bottom, int left, int right, int alpha, int rgb);
gaddr func_0045E038(int id);
void func_004596E0(void);
void func_004E7990(int name, unsigned long long word, int unused);

/* The last edge wins when the fades overlap. Both edges count their first blank. */
static unsigned opacity(int elapsed, int left, int steps, unsigned step, unsigned full) {
    if (left < steps) {
        return (unsigned)(left + 1) * step;
    }
    return elapsed < steps ? (unsigned)(elapsed + 1) * step : full;
}

/* 0x00449840: measure and wrap with font 0, then draw the rounded box and the same lines in it.
 * Flags 1 and 2 centre the text across and down, 4 asks for measurement only. */
static void dialogue(gaddr text, int elapsed, int left, int wide) {
    const int height = RAC4_HERE(int32_t, VIEW + 4u);
    const unsigned alpha = opacity(elapsed, left, 8, 16, 128);
    const uint32_t colour = (alpha << 24) | ((alpha + (alpha >> 1)) * 0x010101u);
    GFRAME(layout, sizeof(TextBox));
    TextBox* box = G(layout);

    *box = (TextBox){.top = 200,
                     .bottom = 420,
                     .left = 40,
                     .right = 472,
                     .x = CENTRE,
                     .y = (int16_t)(height - (wide ? 54 : 100)),
                     .spacing = 18,
                     .flags = 7};
    func_00455E78(layout, 1.0f, 1.0f, colour, text, -1, 0x80000000u);

    const int h = (box->height >> 1) + 5;
    const int w = (box->width >> 1) + 10;

    box->y -= 4;
    if (box->y + h > height - 20) {
        box->y = (int16_t)(height - 20 - h);
    }
    box->flags &= ~4;
    func_0044ABC0(box->y - h, box->y + h, CENTRE - w, CENTRE + w, (int)(alpha * 3 / 4), 0x40404);
    func_00455E78(layout, 1.0f, 1.0f, colour, text, -1, 0x80000000u);
}

/* 0x00454258 consumes two bytes for a letter with the high bit set. A broken pair must not
 * take the font past the terminator or the end of the buffer. */
static int text_length(const uint8_t* text, int room) {
    for (int i = 0; i < room; ++i) {
        if (text[i] == 0) {
            return i;
        }
        if (text[i] & 0x80) {
            ++i;
            if (i == room || text[i] == 0) {
                return -1;
            }
        }
    }
    return -1;
}

/* PAL's 0x00449E80 converts cue times to 50 Hz. The port runs both discs at 60 Hz, so only
 * its default language column differs. The audio channel can differ from the text language. */
static void subtitles(gaddr buffer, int time, int wide) {
    if (buffer == 0 || buffer > GUEST_RAM_SIZE - SUBTITLE_BYTES) {
        return;
    }

    const uint8_t* data = G(buffer);
    Cue cue;
    memcpy(&cue, data, sizeof cue);
    const int table = cue.text[0];

    if (table <= 0 || table % (int)sizeof cue != 0) {
        return;
    }

    const int language = GREF(uint8_t, OPTIONS + 0xBDu);
    const int fallback = RAC4_DISC == 1 ? 5 : 0;
    const int column = language >= 2 && language <= 5 ? language - 1 : fallback;
    const int enabled = GREF(uint8_t, OPTIONS + 6u);
    int line = 208;

    for (int row = 0; row < table; row += (int)sizeof cue) {
        memcpy(&cue, data + row, sizeof cue);
        const int offset = cue.text[column];

        if (time < cue.start || time > cue.end || offset < table) {
            continue;
        }

        const uint8_t* string = data + offset;
        const int length = text_length(string, SUBTITLE_BYTES - offset);

        if (length < 0) {
            continue;
        }

        const gaddr text = buffer + (gaddr)offset;
        const int elapsed = time - cue.start, left = cue.end - time;

        if (*string == '*') {
            const int label = string[1] == '*';
            const unsigned alpha = opacity(elapsed, left, 18, 8, 176);
            const int y = label ? (wide ? 24 : 64) : line;
            const gaddr before = RAC4_HERE(gaddr, LIST_CURSOR);

            func_00454A70(
                label ? 32.0f : CENTRE,
                (float)y,
                1.0f,
                1.0f,
                (alpha << 24) | 0xE0E0E0u,
                text + (label ? 2u : 1u),
                -1,
                !label,
                0,
                0x80000000u,
                0.0f,
                0.0f
            );
            /* Any number of marked lines can share the same scratch space. */
            RAC4_HERE(gaddr, LIST_CURSOR) = before;
            if (!label) {
                line += 20;
            }
        } else if (enabled) {
            /* Only the first active line of dialogue is considered, even if too long to show. */
            if (length < 150) {
                dialogue(text, elapsed, left, wide);
            }
            return;
        }
    }
}

/* 0x004496E0: the title's localised Start prompt pulses once every 100 blanks. */
static void press_start(int time, int wide) {
    const float turn = (float)(time % 100) / 50.0f - 1.0f;
    const float part = (func_00453928(turn * 3.1415927f) + 1.0f) * 0.5f;
    const uint32_t colour = func_00453C68(0x7FE0E0E0, 0x5F66CCFF, part);

    func_00454A70(
        CENTRE,
        wide ? 390.0f : 335.0f,
        1.0f,
        1.0f,
        colour,
        func_0045E038(0x244),
        -1,
        1,
        1,
        0x80000000u,
        1.0f,
        1.0f
    );
}

/* 0x00488A98: advance before drawing. The title loop never shows subtitles, even on the part
 * without a prompt. The wrapped font records sharp glyphs (ui2d.c). Its translated print still
 * advances a write pointer, so give it private room as the movie player does (0x004EEEB0). */
static void movie_text(int blanks) {
    const gaddr playback = OPENRAC_DATA(PLAYBACK);
    const int time = GREF(int32_t, playback + 0x74u) + blanks;
    const int title = RAC4_HERE(int32_t, MOVIE_QUEUE) != 0;
    const gaddr buffer = GREF(gaddr, playback + 0xB8u);

    GREF(int32_t, playback + 0x74u) = time;
    if (title ? RAC4_HERE(uint32_t, MOVIE_FLAGS) != 1 : buffer == 0) {
        return;
    }

    const int wide = GREF(uint8_t, OPTIONS + 0xB3u);
    const int saved_font = RAC4_HERE(int32_t, CURRENT_FONT);
    const gaddr saved_cursor = RAC4_HERE(gaddr, LIST_CURSOR);
    GFRAME(scratch, 0x4000);

    RAC4_HERE(gaddr, LIST_CURSOR) = scratch;
    func_004596E0();              /* whole screen, colour written, no depth test */
    func_004E7990(0x42, 0x44, 0); /* usual alpha blend */
    func_00454350(0);
    if (title) {
        press_start(time, wide);
    } else {
        subtitles(buffer, time, wide);
    }
    func_00454350(saved_font);
    RAC4_HERE(gaddr, LIST_CURSOR) = saved_cursor;
}

/* Set while the native player has a movie on. */
static int plays;

int rac4_movie_plays(void) {
    return plays;
}

/* Plays the movie of `bytes` bytes at disc sector `sector` with the native player, the sound on
 * `channel`. The retail allocator and display mode are not used. */
int func_004EEEB0(int sector, int bytes, int allocator, int channel, int display_mode) {
    (void)allocator;
    (void)display_mode;
    /* 0x004EF078 checks both the one-movie lock and the mode on a fresh Start press. */
    const uint32_t flags = RAC4_HERE(uint32_t, MOVIE_FLAGS);
    const int start_skips = !(flags & 0x80u) && (flags & ~0xC0u) != 2;

    plays = 1;
    const int skipped = openrac_game_play_movie_captioned(
        (uint32_t)sector, (uint32_t)bytes, channel, start_skips, movie_text
    );
    plays = 0;

    /* The queue still needs bit 6 to decide whether a skip cancels the next movie. */
    RAC4_HERE(uint32_t, MOVIE_FLAGS) &= ~0x80u;
    return skipped;
}
