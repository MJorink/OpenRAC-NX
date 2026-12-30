/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * What a player of Deadlocked sees of the others in an online match (host/mp_chat.c, mp_ping.c,
 * mp_hud.c, mp_spectate.c): a match of ten written into game memory, the server's packets, and the
 * game's drawing calls recorded. No server and no disc.
 *
 * `rac4_mp_match_test DIR [INDEX [LAYOUTS]]` writes what each scene draws to DIR, for
 * tools/match_hud_shots.py, which wrote the letters' widths to INDEX. LAYOUTS is the game's file of
 * its interface's shapes (gui_layouts); without it the frames lack their corner pieces. */
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../game/common/lib/mp_pings.h"
#include "../game/common/lib/mp_talk.h"
#include "../game/common/lib/ui_state.h"
#include "../game/rac4-ntsc/host/menu_backdrop.h"
#include "../game/rac4-ntsc/host/mp_chat.h"
#include "../game/rac4-ntsc/host/mp_controls.h"
#include "../game/rac4-ntsc/host/mp_match.h"
#include "../game/rac4-ntsc/host/mp_match_look.h"
#include "../game/rac4-ntsc/host/mp_net.h"
#include "../game/rac4-ntsc/host/mp_wide.h"
#include "../game/rac4-ntsc/host/rac4_game.h"
#include "../game/rac4-ntsc/host/views.h"
#include "mpui/badge_sheet.h"
#include "mpui/words.h"
#include "openrac/ee.h"
#include "openrac/frame.h"
#include "openrac/game_host.h"
#include "openrac/guest.h"
#include "openrac/mp_server.h"
#include "openrac/mp_ui.h"
#include "openrac/net_wire.h"
#include "openrac/social.h"
#include "openrac/ui.h"

/* The frames' code with its clock out of the way: the test's own is below. */
#define openrac_net_ms steady_ms
#include "../game/common/net/frame.c"
#undef openrac_net_ms

static void check(int ok, int line) {
    if (!ok) {
        fprintf(stderr, "rac4 mp match check failed at line %d\n", line);
        exit(1);
    }
}

#define CHECK(value) check((value), __LINE__)

/* ---- The game's functions under test ---- */

void func_L00_0059F8E8(int view);
int func_00541060(void);
int func_005419D0(void);
void func_0045CC28(void);
void func_L00_006B1190(gaddr moby);
int func_004572E0(int x, int y, int colour, gaddr text, int length);
void func_00457648(
    unsigned long long colour, gaddr text, int length, float x, float y, float scale
);
void func_00513018(gaddr hero);

/* ---- The runtime ---- */

uint8_t* openrac_guest_base;
uint32_t openrac_guest_ram_size = 0x02000000u;
gaddr openrac_relocate_low, openrac_relocate_high, openrac_guest_sp = 0x01F00000u;
openrac_vu0_state openrac_vu0;
struct openrac_online_session openrac_online;
static gaddr statics = 0x01000000u;
static int64_t now = 1000000;
static int side, voice_ticks, voice_closed;

gaddr openrac_relocate_data(gaddr address) {
    return address;
}

gaddr openrac_relocate_level_data(int from, gaddr address) {
    CHECK(from == 0 || from == 41);
    return address;
}

int func_00505B20(void) {
    return 0;
}

gaddr openrac_guest_static(uint32_t size) {
    const gaddr at = statics;

    statics += (size + 15) & ~15u;

    return at;
}

gaddr openrac_guest_frame(uint32_t size) {
    openrac_guest_sp -= (size + 15) & ~15u;
    return openrac_guest_sp;
}

int64_t openrac_net_ms(void) {
    return now;
}

const char* openrac_env_string(const char* name) {
    (void)name;
    return NULL;
}

const char* openrac_build_commit(void) {
    return "test";
}

static struct {
    const char* key;
    int value;
} option;

int openrac_game_option(const char* key, int fallback) {
    return option.key != NULL && strcmp(key, option.key) == 0 ? option.value : fallback;
}

static struct {
    char key[32];
    int value, count;
} saved;

void openrac_game_set_option(const char* key, int value) {
    snprintf(saved.key, sizeof saved.key, "%s", key);
    saved.value = value;
    saved.count++;
}

/* The picture of a co-op game that stands, which no match draws. */
void openrac_frame_begin(void) {}

void openrac_frame_end(void) {}

void openrac_frame_snapshot(uint32_t id) {
    (void)id;
}

void openrac_frame_picture(uint32_t id, const float* rect, uint32_t rgba, int blend) {
    (void)id;
    (void)rect;
    (void)rgba;
    (void)blend;
}

int openrac_frame_strip(const openrac_frame_strip_desc* strip) {
    (void)strip;
    return 0;
}

int openrac_game_hud_side(void) {
    return side;
}

float openrac_game_picture_wider(void) {
    return 1 + (float)side / 256;
}

float openrac_game_view_opened(void) {
    return 1.0f;
}

const char* openrac_game_quick_phrase(int id, const char* text) {
    (void)id, (void)text;
    return "";
}

const struct openrac_input* openrac_mp_ui_input(void) {
    return NULL;
}

int openrac_social_refresh(void) {
    return 0;
}

const openrac_social_profile* openrac_social_read(void) {
    return NULL;
}

int openrac_social_blocked(const char* key) {
    (void)key;
    return 0;
}

const char* openrac_social_key(int32_t session) {
    (void)session;
    return "";
}

const openrac_social_voice* openrac_social_settings(const char* key) {
    (void)key;
    return NULL;
}

int openrac_social_set_voice(const char* key, int volume, int muted) {
    (void)key, (void)volume, (void)muted;
    return 1;
}

int openrac_social_activity(
    const char* text, const char* server, int joinable, int platform, int input, const char* label
) {
    (void)text, (void)server, (void)joinable, (void)platform, (void)input, (void)label;
    return 1;
}

static int32_t shunned;

int openrac_staff_blocked(int32_t session) {
    return session == shunned;
}

void openrac_staff_delivered(int32_t sender, int32_t message) {
    (void)sender, (void)message;
}

int openrac_staff_replayed(int32_t sender, int32_t message) {
    (void)sender, (void)message;
    return 0;
}

static void voice_tick(int log) {
    (void)log;
    voice_ticks++;
}

static void voice_close(int logout) {
    (void)logout;
    voice_closed++;
}

/* ---- The link ---- */

static struct mp_client client;
static int linked;
static struct rac4_mp_part part;

static struct {
    int kind;
    size_t size;
    uint8_t body[512];
} sent;

struct mp_client* rac4_mp_client(void) {
    return linked ? &client : NULL;
}

int rac4_mp_part(const struct rac4_mp_part* p) {
    part = *p;
    return 1;
}

int mp_client_packet(struct mp_client* c, int packet, const uint8_t* body, size_t size) {
    CHECK(c == &client && size <= sizeof sent.body);
    sent.kind = packet;
    sent.size = size;
    memcpy(sent.body, body, size);

    return 1;
}

static uint8_t frame[4096];
static size_t length;

static int arrives(int packet) {
    const size_t n = length;

    length = 0;

    return part.packet(part.user, packet, (openrac_net_reader){frame, n});
}

/* ---- The map ---- */

#define HEROES 0x00680000u
#define HERO_BYTES 0x31F0u
#define WIDE_HEROES 0x00700000u
#define PADS 0x00500000u
#define SETTINGS 0x00510000u
#define RULES_AT 0x00511000u
#define TEXTS 0x00520000u
#define MATCH_AT 0x00354630u
#define PLACE_ROWS 0x00229BE0u
#define CONTEXT 0x00237240u
#define HIT 0x00239740u
#define MOBYS 0x00600000u

static int in_level = 1, map_open;
static rac4_view_canvas canvas;

/* The shades laid over the match, and the last one's place: the view's, or all of the window (-1). */
static struct {
    int count;
    uint32_t rgba;
    float left, top;
} filled;

int rac4_view_covers(float rect[4]) {
    rect[0] = canvas.left;
    rect[1] = canvas.top;
    rect[2] = canvas.left + canvas.width;
    rect[3] = canvas.top + canvas.height;

    return canvas.views > 1;
}

void openrac_frame_fill(const float* rect, uint32_t rgba, int blend) {
    CHECK((blend & OPENRAC_PICTURE_WHOLE) != 0 || rect != NULL);
    filled.count++;
    filled.rgba = rgba;
    filled.left = rect != NULL ? rect[0] : -1;
    filled.top = rect != NULL ? rect[1] : -1;
}

int rac4_in_level(void) {
    return in_level;
}

void rac4_screen_size(int* width, int* height) {
    *width = 512;
    *height = 416;
}

int rac4_split_canvas(rac4_view_canvas* out) {
    if (canvas.width > 0) {
        *out = canvas;
    }

    return canvas.width > 0;
}

long long func_00496E38(int local) {
    return map_open >> local & 1;
}

static gaddr hero_at(int slot) {
    return HEROES + HERO_BYTES * (gaddr)slot;
}

static void health(int slot, float value) {
    GREF(float, hero_at(slot) + HERO_HEALTH) = value;
}

static void player(gaddr hero, int slot, int team, int local) {
    GREF(int32_t, hero + HERO_PLAYER) = slot;
    GREF(int32_t, hero + 0x2F14u) = team;
    GREF(uint8_t, hero + HERO_LOCAL) = local >= 0;
    GREF(uint8_t, hero + 0x2FEAu) = (uint8_t)(local < 0 ? 0 : local);
}

static void set_match(int mode, int teams, int players) {
    static const char* const NAMES[] =
        {"Vex",
         "Captain Rook",
         "Mira",
         "Dr. Halberd",
         "Tolliver",
         "J\x80\x3Drg",
         "Nine Lives",
         "Brack",
         "Sable",
         "A Long Name 15c"};

    GREF(int32_t, CURRENT_LEVEL) = 44;
    GREF(int32_t, GAME_MODE) = MODE_PLAY;
    GREF(gaddr, NET_SETTINGS) = SETTINGS;
    GREF(gaddr, 0x0021DFF0u) = RULES_AT;
    GREF(uint8_t, SETTINGS + SETTINGS_MODE) = (uint8_t)mode;
    GREF(uint8_t, RULES_AT + 0x22u) = (uint8_t)teams;
    GREF(int8_t, RULES_AT + 0x24u) = 3;
    memset(G(RULES_AT + 0x44u), 10, 6);
    memset(G(MATCH_AT), 0, 0x700);
    GREF(int16_t, MATCH_AT + 0x580u) = 1200;
    GREF(int16_t, MATCH_AT + 0x582u) = 1600;
    GREF(uint8_t, MATCH_AT + 0x64Cu) = 4;
    GREF(uint8_t, MATCH_AT + 0x64Du) = 3;
    memset(client.slot_client, 0xFF, sizeof client.slot_client);

    for (int slot = 0; slot < 10; slot++) {
        const gaddr hero = hero_at(slot);

        GREF(gaddr, HERO_POINTERS + 4 * (gaddr)slot) = slot < players ? hero : 0;
        memcpy(G(SETTINGS + 16 * (gaddr)slot), NAMES[slot], strlen(NAMES[slot]) + 1);
        player(hero, slot, teams ? slot % teams : slot, slot == 0 ? 0 : -1);
        GREF(gaddr, hero + HERO_PAD) = PADS + 0x400 * (gaddr)slot;
        GREF(gaddr, hero + HERO_SEAT) = slot == 0 ? 0x0022CA80u : 0;
        GREF(gaddr, hero + HERO_MOBY) = MOBYS + 0x100 * (gaddr)slot;
        GREF(int32_t, hero + HERO_STATE) = 0;
        GREF(float, hero + HERO_POSITION) = 100.0f + (float)slot;
        health(slot, 50);

        if (slot < players) {
            client.slot_client[slot] = (uint8_t)slot;
        }

        GREF(int16_t, MATCH_AT + 0x418u + 2 * (gaddr)slot) = (int16_t)(20 - slot);
        GREF(int16_t, MATCH_AT + 0x42Cu + 2 * (gaddr)slot) = (int16_t)(3 + slot);
        GREF(int16_t, MATCH_AT + 0x440u + 2 * (gaddr)slot) = 1;
        GREF(uint8_t, MATCH_AT + 0x490u + (gaddr)slot) = (uint8_t)(slot * 7 % 5);
        GREF(uint8_t, MATCH_AT + 0x4B8u + (gaddr)slot) = (uint8_t)(3 - slot / 3);
        GREF(float, MATCH_AT + 0x4CCu + 4 * (gaddr)slot) = 61.5f * (float)(9 - slot);
        GREF(int16_t, MATCH_AT + 0x56Cu + 2 * (gaddr)slot) = (int16_t)(10 * (20 - slot));
    }
}

/* ---- The game's drawing calls ---- */

static struct {
    int prints, boxes, markers, badges, covered_lines;
    char last[256];
    float last_x, last_y;
    gaddr message;
    int message_frames;
    char texts[8192];
    int cut, senders;
    float badge_right;
    int pictures;
    unsigned slots;
    int rows, headsets, selections;
    float row_bottom;
} drawn;

static FILE* shot;
static const char* shots;
static int font;
static int widths[3][256];

static struct {
    gaddr hero;
    int calls, cuts;
} camera;

/* The badges' sheet, white on black. */
static void write_badges(void) {
    char path[1024];

    snprintf(path, sizeof path, "%s/badges.pgm", shots);
    FILE* f = fopen(path, "wb");

    CHECK(f != NULL);
    fprintf(f, "P5 %d %d 255\n", MPUI_SHEET, MPUI_SHEET);

    for (int i = 0; i < MPUI_SHEET * MPUI_SHEET; i++) {
        fputc(mpui_covered(i % MPUI_SHEET, i / MPUI_SHEET) ? 255 : 0, f);
    }

    fclose(f);
}

static void hex(FILE* f, const char* text) {
    for (; *text; text++) {
        fprintf(f, "%02x", (unsigned char)*text);
    }
}

/* The widths of the index's fonts, or eight pixels a letter. */
static void read_index(const char* path) {
    char row[8192];
    FILE* f = path != NULL ? fopen(path, "r") : NULL;

    for (int i = 0; i < 3 * 256; i++) {
        widths[i / 256][i % 256] = 8;
    }

    while (f != NULL && fgets(row, sizeof row, f) != NULL) {
        int set, code, width;

        if (sscanf(row, "width %d %d %d", &set, &code, &width) == 3 && set >= 0 && set < 3
            && code >= 0 && code < 256) {
            widths[set][code] = width;
        }
    }

    if (f != NULL) {
        fclose(f);
    }
}

int func_00454780(gaddr text, int size, float scale) {
    float width = 0;

    for (int i = 0; i != size && GREF(uint8_t, text + (gaddr)i) != 0; i++) {
        unsigned code = GREF(uint8_t, text + (gaddr)i);

        if (code == 0x80) {
            code = 0x7Fu + GREF(uint8_t, text + (gaddr)++i);
        }

        width += (float)widths[font][code & 0xFF] * scale;
    }

    return (int)width;
}

void func_00454350(int f) {
    CHECK(f >= 0 && f < 3);
    font = f;
    GREF(int32_t, 0x0021DEC4u) = f;
}

gaddr func_0045E038(int id) {
    static const struct {
        int id;
        const char* text;
    } TABLE[] = {
        {0x11C4, "SHIFT"},
        {0x11C3, "CAPS"},
        {0x11C2, "SPACE"},
        {0x1397, "DONE"},
        {0x1396, "DEL"},
        {0x1398, "CANCEL"},
        {0x1005, "PLAYERS"},
        {0xF86, "Chat"},
        {0xF84, "Chat Message"},
        {0x1332, "PLAYER"},
        {0xFD3, "Message List"},
        {0xFDF, "KEYBOARD"},
        {0x1178, "ALL"},
        {0x3419, "MESSAGES"},
        {0x1631, "TEAM"},
        {0x10FC, "Location"},
        {0x117, "Enemies"},
        {0x106, "Help"},
        {0x105, "Items"},
        {0xF1A, "Blue"},
        {0xF1B, "Red"},
        {0xF1C, "Green"},
        {0xF1D, "Orange"},
        {0xF20, "Yellow"},
        {0xF1F, "Purple"},
        {0x1644, "Aqua"},
        {0xF1E, "Pink"},
        {0x3526, "Olive"},
        {0x3525, "Maroon"},
        {0x1336, "KILLS"},
        {0x1337, "DEATHS"},
        {0xF37, "NODES"},
        {0x2ED9, "BOLTS"},
        {0x1765, "SAVES"},
        {0x2EDA, "H TIME"},
        {0x2EDB, "J TIME"},
        {0x8D7, "Time"},
        {0x240D, "GAME SCORE"},
        {0x362D, "BACK"},
        {0x23C6, "\x10 SELECT"},
        {0x184F, "Message Send Failed"},
        {0x25FB, "Respawn Timer"},
        {0x12A5, "Press \x10 to respawn"},
    };

    for (size_t i = 0; i < sizeof TABLE / sizeof *TABLE; i++) {
        if (TABLE[i].id == id) {
            const gaddr at = TEXTS + 0x20 * (gaddr)i;

            memcpy(G(at), TABLE[i].text, strlen(TABLE[i].text) + 1);
            return at;
        }
    }

    return 0;
}

/* sprintf, as the wait for a new life uses it. */
int func_0011D920(gaddr buffer, gaddr format, ...) {
    va_list args;

    CHECK(format == OPENRAC_DATA(0x00220D48u));
    va_start(args, format);

    const char* words = G(va_arg(args, gaddr));
    const int seconds = va_arg(args, int);
    const int size = sprintf(G(buffer), "%s: %02d.%02d", words, seconds, va_arg(args, int));

    va_end(args);

    return size;
}

void func_00454A70(
    float x,
    float y,
    float scale_x,
    float scale_y,
    unsigned long long colour,
    gaddr text,
    int size,
    int align,
    int shadow,
    unsigned long long shadow_colour,
    float shadow_x,
    float shadow_y
) {
    char bytes[256];
    const size_t n = strnlen(G(text), size < 0 || size > 255 ? 255 : (size_t)size);

    memcpy(bytes, G(text), n);
    bytes[n] = 0;
    drawn.prints++;
    drawn.last_x = x;
    drawn.last_y = y;

    if (n == 5 && strncmp(bytes, "Row", 3) == 0) {
        const int slot = atoi(bytes + 3);

        CHECK(slot >= 0 && slot < MP_ROOM_MAX && !(drawn.slots & (1u << slot)));
        drawn.slots |= 1u << slot;
        drawn.rows++;
        drawn.row_bottom = fmaxf(drawn.row_bottom, y + 13 * scale_y + shadow_y);
    }

    if (canvas.width == 0 && n > 0) {
        /* Neither end of a line may be past what the 2D layer draws. */
        const float width = (float)func_00454780(text, (int)n, scale_x);
        const float left = x - (float)(align % 3) * width / 2;
        const int first = 0x7000 + (int)(left * 16), last = first + (int)(width * 16);

        drawn.cut += openrac_ui_glyph_outside((const int[4]){first, 0x8000, first, 0x8000}, 0)
                     || openrac_ui_glyph_outside((const int[4]){last, 0x8000, last, 0x8000}, 0);

        /* A name stands clear of the pictures before it. */
        if (n > 2 && align == 0 && strcmp(bytes + n - 2, ": ") == 0) {
            drawn.senders++;
            CHECK(drawn.badges == 0 || x >= drawn.badge_right + 2);
            /* Light enough for grass and dirt, over a shadow. */
            CHECK(
                (colour & 255) + (colour >> 8 & 255) + (colour >> 16 & 255) > 330 && shadow == 1
                && shadow_x == 1 && shadow_y == 1
            );
        }
    }

    memcpy(drawn.last, bytes, n + 1);

    if (strlen(drawn.texts) + n + 2 < sizeof drawn.texts) {
        strcat(drawn.texts, bytes);
        strcat(drawn.texts, "\n");
    }

    if (shot != NULL) {
        fprintf(
            shot,
            "print %f %f %f %f %08x %d %d %08x %f %f %d ",
            x + canvas.left,
            y + canvas.top,
            scale_x,
            scale_y,
            (unsigned)colour,
            align,
            shadow,
            (unsigned)shadow_colour,
            shadow_x,
            shadow_y,
            font
        );
        hex(shot, bytes);
        fputc('\n', shot);
    }
}

void func_00449E98(int y0, int y1, int x0, int x1, unsigned long long colour) {
    drawn.boxes++;

    if (shot != NULL) {
        fprintf(
            shot,
            "box %f %f %f %f %08x\n",
            x0 + canvas.left,
            y0 + canvas.top,
            x1 + canvas.left,
            y1 + canvas.top,
            (unsigned)colour
        );
    }
}

/* 0x0044ABC0 as the disc has it. */
void func_0044ABC0(int top, int bottom, int left, int right, int alpha, int rgb) {
    const unsigned c = (unsigned)alpha << 24 | (unsigned)rgb;

    func_00449E98(top, bottom, left, right, c);
    func_00449E98(top + 1, bottom - 1, left - 2, left, c);
    func_00449E98(top + 2, bottom - 2, left - 3, left - 2, c);
    func_00449E98(top + 4, bottom - 4, left - 4, left - 3, c);
    func_00449E98(top + 1, bottom - 1, right, right + 2, c);
    func_00449E98(top + 2, bottom - 2, right + 2, right + 3, c);
    func_00449E98(top + 4, bottom - 4, right + 3, right + 4, c);
}

void func_L00_0059EEB0(gaddr marker, float x, float y) {
    const float size = GREF(float, marker + 0x10u) * 40;

    drawn.markers++;

    if (shot != NULL) {
        fprintf(
            shot,
            "marker %f %f %f %08x %d\n",
            x + canvas.left,
            y + canvas.top,
            size,
            GREF(uint32_t, marker + 0x14u),
            GREF(int32_t, marker + 0x18u)
        );
    }
}

int openrac_ui_draw_glyph(const openrac_ui_glyph* glyph) {
    const float* place = glyph->rect;

    drawn.badges++;
    drawn.badge_right = place[2];

    if (shot != NULL) {
        fprintf(
            shot,
            "badge %d %f %f %f %08x\n",
            (int)(glyph->cell[1] / MPUI_CELL) * MPUI_ACROSS + (int)(glyph->cell[0] / MPUI_CELL),
            (place[0] + place[2]) / 2,
            (place[1] + place[3]) / 2,
            place[2] - place[0],
            glyph->rgba[0]
        );
    }

    return 1;
}

void func_00497980(int sound) {
    (void)sound;
}

void func_L00_0061E508(gaddr text, int frames) {
    drawn.message = text;
    drawn.message_frames = frames;
}

int openrac_ui_draw_quad(const openrac_ui_quad* q) {
    /* The steel selection, including its two-pixel rim. */
    if (q->rgba[3] == 0x601F1CA3u) {
        drawn.selections++;
        drawn.row_bottom = fmaxf(drawn.row_bottom, q->y[3] - canvas.top + 2);
    }

    if (shot != NULL) {
        fprintf(shot, "quad");

        for (int k = 0; k < 4; k++) {
            fprintf(shot, " %f %f %08x", q->x[k], q->y[k], q->rgba[k]);
        }

        fputc('\n', shot);
    }

    return 1;
}

int rac4_match_picture(int id, const float rect[4], const float cell[4], uint32_t rgba) {
    drawn.pictures++;

    if (id == MATCH_ICON_HEADSET) {
        drawn.headsets++;
        drawn.row_bottom = fmaxf(drawn.row_bottom, rect[3] - canvas.top);

        if (canvas.width > 0) {
            CHECK(rect[0] >= canvas.left && rect[2] <= canvas.left + canvas.width);
        }
    }

    if (shot != NULL) {
        fprintf(shot, "picture %d", id);

        for (int k = 0; k < 8; k++) {
            fprintf(shot, " %f", k < 4 ? rect[k] : cell[k - 4]);
        }

        fprintf(shot, " %08x\n", rgba);
    }

    return 1;
}

/* 0x00498918 with the disc's colours of the teams. */
uint32_t func_00498918(int team, int shade) {
    static const uint32_t INKS[11] =
        {0x80734c00u,
         0x8015136du,
         0x80244b27u,
         0x801c2b91u,
         0x802699bfu,
         0x80632773u,
         0x80737326u,
         0x809973bfu,
         0x80264c4cu,
         0x8000004cu,
         0x80808080u};

    CHECK(team >= 0 && team < 11 && shade == 0);

    return INKS[team];
}

void rac4_mp_status(char* out, size_t size) {
    snprintf(out, size, "In lobby");
}

const char* rac4_front_map_name(int map) {
    return map == 3 ? "Sarathos Swamp" : "";
}

int rac4_front_map_of(int level) {
    return level == 44 ? 3 : -1;
}

const char* rac4_front_mode_name(int mode, int teams) {
    static const char* const NAMES[] =
        {"Conquest", "Capture the Flag", "Deathmatch", "King of the Hill", "Juggernaut"};

    return mode == MODE_DEATHMATCH && teams ? "Team Deathmatch" : NAMES[mode];
}

static int reticles;

void func_L00_0059F8E8__game(int view) {
    (void)view;
    reticles++;
}

/* The game's own line, as 0x00541060 prints it. */
int func_00541060__game(void) {
    memcpy(G(TEXTS + 0x2000u), "Vex Magma Cannon Brack", 23);
    func_00457648(
        0x90FFFFFFu, TEXTS + 0x2000u, 22, 13.0f, canvas.width > 0 ? 156.0f : 360.0f, 1.0f
    );

    return 0;
}

int func_005419D0__game(void) {
    return func_00541060__game();
}

void func_00457648__game(
    unsigned long long colour, gaddr text, int size, float x, float y, float scale
) {
    func_00454A70(x, y, scale, scale, colour, text, size, 0, 0, 0x80000000u, 0, 0);
}

/* A tight group, submitted farthest first through one reused text buffer. */
static int group_size;
static int label_x[MP_ROOM_MAX], label_y[MP_ROOM_MAX], label_width[MP_ROOM_MAX];
static int shade_x, shade_y, projected_y;

/* Prints the shadows just before the names as the game does. */
void func_L00_006B1190__game(gaddr moby) {
    /* The ordinary drawing test uses one name away from the centre. */
    if (group_size) {
        /* A shared projection makes every pair collide. */
        for (int slot = 0; slot < group_size; slot++) {
            const char* name = G(mp_wide_at(WIDE_GS_NAMES, slot));

            snprintf(G(moby), 32, "%s[ORC]", name);
            func_004572E0(257, projected_y + 1, 0, moby, -1);
            func_004572E0(256, projected_y, slot + 1, moby, -1);
        }

        return;
    }

    memcpy(G(moby), "Captain Rook[ORC]", 18);
    func_004572E0(300, 100, (int)0x80000000u, moby, -1);
    func_004572E0(299, 99, (int)0x802020C0u, moby, -1);
}

/* Records the two passes and the player they belong to. */
int func_004572E0__game(int x, int y, int colour, gaddr text, int size) {
    /* Zero marks a shadow. Each other colour identifies a seat. */
    if (group_size && colour == 0) {
        shade_x = x;
        shade_y = y;
    } else if (group_size) {
        const int slot = colour - 1;
        const char* name = G(mp_wide_at(WIDE_GS_NAMES, slot));

        CHECK(strncmp(G(text), name, strlen(name)) == 0);
        CHECK(y + 1 == shade_y && x + 1 == shade_x);
        label_x[slot] = x;
        label_y[slot] = y;
        label_width[slot] = func_00454780(text, size, 1);
    }

    func_00454A70((float)x, (float)y, 1, 1, (uint32_t)colour, text, size, 1, 0, 0x80000000u, 0, 0);
    return x - func_00454780(text, size, 1) / 2;
}

/* ---- The camera ---- */

void func_00513018__game(gaddr hero) {
    const gaddr record = GREF(gaddr, hero + HERO_SEAT);

    CHECK(record == 0x0022CA80u);
    camera.hero = hero;
    camera.calls++;
    GREF(gaddr, record + 0x150u + 0x134u) = GREF(gaddr, hero + HERO_PAD);
}

void func_0043D780(int local, int cut) {
    CHECK(local == 0 && cut == 1);
    camera.cuts++;
    func_00513018(hero_at(0));
}

static int looked, looked_past;

int func_00441088(int from, int to, int flags, int moby, int x) {
    const float place[3] = {300.0f, 200.0f, 100.0f};

    CHECK(flags == 0x82 && x == 0 && to == from + 16);
    looked++;
    looked_past = moby;
    memcpy(G(HIT + 0x20u), place, sizeof place);

    return 1;
}

static void set_camera(void) {
    const float rows[3][4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}};
    const float eye[4] = {100.0f, 200.0f, 100.0f, 1};

    memcpy(G(PLACE_ROWS - 0x20u), eye, sizeof eye);
    memcpy(G(PLACE_ROWS), rows, sizeof rows);
    GREF(float, CONTEXT + 0xB0u) = 0.8f;
    GREF(float, CONTEXT + 0xB4u) = 0.6f;
    GREF(gaddr, HIT) = 1;
    RAC4_HERE(gaddr, 0x0022140Cu) = MOBYS;
    RAC4_HERE(gaddr, 0x00221410u) = MOBYS + 0x1000u;
}

/* ---- The server's packets ---- */

static void put_card(int platform, int input) {
    openrac_net_put_u8(frame, &length, 2);
    openrac_net_put_u8(frame, &length, platform);
    openrac_net_put_text(frame, &length, "");
    openrac_net_put_u8(frame, &length, input);
    openrac_net_put_text(frame, &length, "1");
    openrac_net_put_text(frame, &length, "test");
    openrac_net_put_u8(frame, &length, 0);
    openrac_net_put_text(frame, &length, "none");
}

static void roster(int players, int teams) {
    static const char* const NAMES[] =
        {"Vex",
         "Captain Rook",
         "Mira",
         "Dr. Halberd",
         "Tolliver",
         "Jörg",
         "Nine Lives",
         "Brack",
         "Sable",
         "A Long Name 15c"};

    openrac_net_put_i32(frame, &length, 501);
    openrac_net_put_u8(frame, &length, players);

    for (int i = 0; i < players; i++) {
        openrac_net_put_i32(frame, &length, 501 + i);
        openrac_net_put_text(frame, &length, NAMES[i]);
        openrac_net_put_i32(frame, &length, 0);
        openrac_net_put_i32(frame, &length, 9000 + i);
        openrac_net_put_u8(frame, &length, i);
        put_card(i % 4, i % 3);
    }

    openrac_net_put_u8(frame, &length, players);

    for (int i = 0; i < players; i++) {
        openrac_net_put_i32(frame, &length, 501 + i);
        openrac_net_put_u8(frame, &length, 0);
        openrac_net_put_u8(frame, &length, i);
        openrac_net_put_u8(frame, &length, teams ? i % teams : 255);
    }

    CHECK(arrives(PACKET_ROSTER));
}

static void says(int32_t session, int channel, const char* text) {
    static int32_t message;

    openrac_net_put_i32(frame, &length, session);
    openrac_net_put_u8(frame, &length, channel);
    openrac_net_put_u8(frame, &length, 0);
    openrac_net_put_i32(frame, &length, ++message);
    openrac_net_put_bytes(frame, &length, text, strlen(text));
    CHECK(arrives(PACKET_CHAT2));
}

/* ---- Pictures of what is drawn ---- */

static void begin(const char* name) {
    memset(&drawn, 0, sizeof drawn);

    if (shots != NULL) {
        char path[1024];

        snprintf(path, sizeof path, "%s/%s.txt", shots, name);
        shot = fopen(path, "w");
        CHECK(shot != NULL);
        fprintf(shot, "side %d\n", side);
    }
}

static void end(void) {
    if (shot != NULL) {
        fclose(shot);
        shot = NULL;
    }

    CHECK(openrac_guest_sp == 0x01F00000u);
    CHECK(drawn.cut == 0);
}

static int shows(const char* text) {
    return strstr(drawn.texts, text) != NULL;
}

/* ---- The tests ---- */

uint32_t rac4_program_loads(void) {
    return 1;
}

enum mp_match_phase rac4_mp_match_phase(void) {
    return MATCH_PLAYING;
}

static int32_t account = 7001;

static void enter(int mode, int teams, int players) {
    memset(&client, 0, sizeof client);
    client.phase = MP_READY;
    client.account = account;
    client.offer = OFFER_CHAT;
    client.locals = 1;
    client.session = 501;
    client.room.in = 1; /* a guest: room.started is the host's alone */
    client.room.host = 501;
    client.room.count = players;

    for (int i = 0; i < players; i++) {
        client.room.member[i].session = 501 + i;
        client.room.member[i].client = i;
    }

    linked = 1;
    set_match(mode, teams, players);
    set_camera();
    rac4_talk_open();
    roster(players, teams);
    rac4_talk_tick();
    CHECK(openrac_online.active && openrac_online.match && openrac_online.count == players);
    openrac_online.hud.visible = openrac_online.hud.voice = 1;
}

static void leave(void) {
    rac4_talk_close();
    CHECK(!openrac_online.active && !openrac_online.count && !openrac_online.dpad);
    linked = 0;
    memset(&canvas, 0, sizeof canvas);
    side = 0;
}

static void letters(void) {
    /* A letter past ASCII is 0x80 and its number; the composer's four pages are whole. */
    CHECK(openrac_online.hud.glyphs[0xF6] == 0x803D && openrac_online.hud.glyphs[0xA1] == 0x8002);
    CHECK(openrac_online.hud.pages == 4);

    for (int page = 0; page < 4; page++) {
        for (int key = 0; key < 45; key++) {
            const char* k = openrac_online.hud.keys[page][key];
            const unsigned char first = (unsigned char)k[0];

            CHECK(first > 32);

            if (first >= 0x80) {
                const unsigned code = (first & 0x1Fu) << 6 | ((unsigned char)k[1] & 0x3Fu);

                CHECK(openrac_online.hud.glyphs[code] != 0);
            }
        }
    }

    CHECK(strcmp(openrac_online.hud.keys[0][12], "q") == 0);
}

static void chat(void) {
    CHECK(part.extensions == (EXT_PING | EXT_VOICE | EXT_VOICE_MUTE | EXT_ROOM_RULES));
    letters();
    CHECK(strcmp(openrac_online.quick[1], "Take the nodes") == 0);

    /* Lines come, one of them for the team alone, and ours go out. */
    says(502, MP_TALK_PARTY, "Anyone near the bridge?");
    says(
        503,
        MP_TALK_TEAM,
        "Führe sie über die Brücke, ich nehme den linken Knoten und komme dann nach"
    );
    CHECK(openrac_online.lines >= 2);
    CHECK(openrac_online.send(0, -1, "On it") && sent.kind == PACKET_CHAT2);

    /* A room for controllers: the keys stay out of the match, until the room is gone. */
    CHECK(openrac_game_takes(OPENRAC_INPUT_KEYS) && openrac_game_takes(OPENRAC_INPUT_TOUCH));
    frame[length++] = PARTY_RULES;
    frame[length++] = 15;
    CHECK(arrives(PACKET_PARTY));
    rac4_talk_tick();
    CHECK(!openrac_game_takes(OPENRAC_INPUT_KEYS) && !openrac_game_takes(OPENRAC_INPUT_TOUCH));
    CHECK(openrac_game_takes(1));
    client.room.in = 0;
    rac4_talk_tick();
    CHECK(openrac_game_takes(OPENRAC_INPUT_KEYS));
    client.room.in = 1;
    rac4_talk_tick();
    CHECK(openrac_game_takes(OPENRAC_INPUT_KEYS) && openrac_online.match);
    /* The rest of the party's packets are the front end's. */
    frame[length++] = PARTY_ROLES;
    CHECK(!arrives(PACKET_PARTY));

    /* A blocked player is not heard. */
    const int lines = openrac_online.lines;

    shunned = 504;
    says(504, MP_TALK_PARTY, "hello");
    CHECK(openrac_online.lines == lines);
    shunned = 0;

    /* A player whose link is lost, and his return. */
    client.room.member[3].away = 1;
    rac4_talk_tick();
    CHECK(
        strcmp(
            openrac_online.history[openrac_online.lines - 1].text, "Dr. Halberd lost the connection"
        )
        == 0
    );
    rac4_talk_tick();
    CHECK(openrac_online.lines == lines + 1);
    client.room.member[3].away = 0;
    rac4_talk_tick();
    CHECK(
        strcmp(openrac_online.history[openrac_online.lines - 1].text, "Dr. Halberd is back") == 0
    );

    GREF(int32_t, MATCH_AT + 0x1Cu) = 1;
    begin("chat");
    func_L00_0059F8E8(0);
    func_00541060();
    CHECK(reticles && shows("Captain Rook: ") && shows("Anyone near"));
    CHECK(shows("F\x80\x42hre") && drawn.badges == 0);
    end();
}

/* Opens a message's box, `middle` down its page and `high` high, in parts of it. */
static void message_box(gaddr box, float middle, float high, float shown) {
    GREF(float, box) = 0;
    GREF(float, box + 0x18u) = middle;
    GREF(float, box + 0x20u) = high;
    GREF(float, box + 0x28u) = shown;
}

/* Who left stands over the message's box, with the talk over them, and all of them on the screen. */
static void departures(void) {
    const gaddr own = 0x003072A8u, all = 0x003070A8u;
    const int kills = GREF(int32_t, MATCH_AT + 0x1Cu);

    GREF(int32_t, MATCH_AT + 0x1Cu) = 0;

    for (int split = 0; split < 2; split++) {
        const float high = split ? 208 : 416, step = split ? 12 : 15;

        if (split) {
            canvas = (rac4_view_canvas){0, 0, 0, 512, 208, 256, 104, 0, 2};
        }

        for (int lines = 1; lines <= 9; lines += 2) {
            GREF(int32_t, 0x00222060u) = lines;
            message_box(own, 0, 0, 0);
            memset(&drawn, 0, sizeof drawn);
            func_005419D0();

            const float free = drawn.last_y, below = (float)(lines - 1) * step + 14;

            CHECK(free + below <= high);
            CHECK(lines > 3 || free == (split ? 156.0f : 360.0f));

            /* Its box reaches from 0.803 of the page down. */
            message_box(own, 0.87f, 0.12f, 1);
            func_005419D0();
            CHECK(drawn.last_y < free && drawn.last_y + below < 0.803f * high);

            /* The one over both views lies in the lower one. */
            message_box(own, 0, 0, 0);
            message_box(all, 0.87f, 0.12f, 1);
            func_005419D0();
            CHECK(split ? drawn.last_y == free : drawn.last_y + below < 0.803f * high);
            message_box(all, 0, 0, 0);
        }
    }

    memset(&canvas, 0, sizeof canvas);
    GREF(int32_t, 0x00222060u) = 0;
    GREF(int32_t, MATCH_AT + 0x1Cu) = kills;
}

static void voices(void) {
    CHECK(voice_ticks > 0);
    openrac_net_put_i32(frame, &length, 1);
    openrac_net_put_u8(frame, &length, 1);
    openrac_net_put_u8(frame, &length, 10);

    for (int i = 0; i < 10; i++) {
        openrac_net_put_i32(frame, &length, 501 + i);
        openrac_net_put_u8(frame, &length, 1);
    }

    CHECK(arrives(PACKET_VOICE_ROSTER));
    CHECK(openrac_online.members[4].voice == 2);
    option.key = "game_voice";
    option.value = 1;
    rac4_talk_tick();
    CHECK(openrac_online.voice.spatial && openrac_online.voice.eye[0] == 100.0f);
    CHECK(
        openrac_online.voice.heroes[3].valid && openrac_online.voice.heroes[3].position[0] == 103.0f
    );
    CHECK(!openrac_online.voice.heroes[12].valid);
    option.key = NULL;

    openrac_online.members[4].speaking = openrac_online.members[5].speaking = 1;
    openrac_online.hud.levels[4] = 0.5f;
    begin("voices");
    func_L00_0059F8E8(0);
    CHECK(shows("Tolliver") && shows("J\x80\x3Drg"));
    end();
    openrac_online.members[4].speaking = openrac_online.members[5].speaking = 0;
}

static void pings(void) {
    /* The match's marks have a number of their own, with the map's. */
    openrac_net_put_i32(frame, &length, 77);
    openrac_net_put_u8(frame, &length, 44);
    CHECK(arrives(PACKET_PING));
    rac4_talk_tick();
    CHECK(openrac_online.ping.players == 1);

    /* The wheel is let go: a look, one packet, and nothing of the look stays. */
    GREF(int32_t, HIT + 0x20u) = 0;
    openrac_online.ping.release[0] = 2;
    begin("wheel");
    openrac_online.ping.selection[0] = 2;
    func_L00_0059F8E8(0);
    openrac_online.ping.selection[0] = 0;
    CHECK(looked == 1 && looked_past == (int)MOBYS && sent.kind == PACKET_PING && sent.size == 12);
    CHECK(GREF(int32_t, HIT + 0x20u) == 0);
    /* The disc's query leaves these empty. */
    CHECK(GREF(gaddr, HIT + 4) == 0 && GREF(gaddr, HIT + 8) == 0);
    CHECK(shows("Enemies"));
    /* A long hint is on two lines. */
    CHECK(shows("Right stick\nthen release"));
    end();

    openrac_online.input = 4;
    begin("wheel_keys");
    openrac_online.ping.selection[0] = 1;
    func_L00_0059F8E8(0);
    openrac_online.ping.selection[0] = 0;
    CHECK(shows("Arrows then\nrelease"));
    end();
    openrac_online.input = 0;

    /* The server's word puts it on the map: straight ahead is the middle of the view. */
    openrac_net_put_i32(frame, &length, 503);
    openrac_net_put_bytes(frame, &length, sent.body, sent.size);
    CHECK(arrives(PACKET_PING));
    begin("marks");
    func_L00_0059F8E8(0);
    CHECK(drawn.markers == 1 && shows("Enemies"));
    end();

    now += PING_LIFE_MS;
    begin("marks_gone");
    func_L00_0059F8E8(0);
    CHECK(drawn.markers == 0);
    end();
}

/* Reads the game's interface layouts, whose file has its pointers from their own places on. */
static void read_layouts(const char* path) {
    static const uint16_t SHAPES[] =
        {0x154,
         0x1B8,
         0x21C,
         0x280,
         0x2F4,
         0x368,
         0x3DC,
         0x444,
         0x558,
         0x5F4,
         0x658,
         0x6BC,
         0x720,
         0x834,
         0x8C4,
         0x92C,
         0x994,
         0x9FC,
         0xAA8};
    const gaddr at = 0x00270CC0u;
    FILE* f = path != NULL ? fopen(path, "rb") : NULL;

    if (f == NULL) {
        return;
    }

    CHECK(fread(G(at), 1, 0x18000, f) > 0x1000);
    fclose(f);

    for (size_t i = 0; i < sizeof SHAPES / sizeof *SHAPES; i++) {
        GREF(gaddr, at + SHAPES[i]) += at + SHAPES[i];
        GREF(gaddr, at + SHAPES[i] + 0xCu) += at + SHAPES[i] + 0xCu;
    }
}

static void names(void) {
    begin("names");
    func_L00_006B1190(TEXTS + 0x3000u);
    CHECK(drawn.prints == 2 && drawn.badges == 0);
    end();
}

static void composer(void) {
    struct openrac_chat_editor* c = &openrac_online.hud.editor[0];

    openrac_online.input = 4;
    c->open = 1;
    snprintf(c->text, sizeof c->text, "Wait for me at the node");
    c->caret = c->anchor = 4;
    begin("composer");
    func_L00_0059F8E8(0);
    CHECK(shows("Wait for me at the node") && shows("SPACE") && rac4_match_hud_covered(0));
    drawn.prints = 0;
    func_00541060();
    CHECK(drawn.prints == 0);
    end();

    /* The cursor's plate is on one key, whoever hears the message. */
    c->team = 1;
    begin("composer_team");
    func_L00_0059F8E8(0);
    CHECK(shows("TEAM"));
    end();
    c->team = 0;

    c->quick = 1;

    for (int i = 0; i < 8; i++) {
        c->order[i] = i;
    }

    begin("quick");
    func_L00_0059F8E8(0);
    CHECK(shows("Take the nodes"));
    end();

    /* Players: the game's match keeps its HUD beside it. */
    c->quick = 0;
    c->player = 502;
    c->account = 9001;
    begin("players");
    func_L00_0059F8E8(0);
    CHECK(shows("MUTE CHAT") && !rac4_match_hud_covered(0));
    end();
    memset(c, 0, sizeof *c);
}

static void scores(void) {
    static const struct {
        int mode;
        const char *name, *head, *best;
    } MODES[] = {
        {MODE_CONQUEST, "scores_conquest", "NODES", "200"},
        {MODE_CAPTURE_THE_FLAG, "scores_flag", "CAPS", "3"},
        {MODE_DEATHMATCH, "scores_deathmatch", "KILLS", "19"},
        {MODE_KING_OF_THE_HILL, "scores_hill", "H TIME", "9:13"},
    };

    begin("alive");
    filled.count = 0;
    func_L00_0059F8E8(0);
    CHECK(!openrac_online.hud.scores[0] && filled.count == 0);
    end();
    health(0, 0);

    for (int i = 0; i < 4; i++) {
        GREF(uint8_t, SETTINGS + SETTINGS_MODE) = (uint8_t)MODES[i].mode;
        now += 8000 - now % 8000; /* the board's first page */
        begin(MODES[i].name);
        filled.count = 0;
        func_L00_0059F8E8(0);
        CHECK(filled.count == 1 && filled.rgba == RAC4_SCORE_SHADE && filled.left < 0);
        CHECK(openrac_online.hud.scores[0] && rac4_match_hud_covered(0));
        CHECK(shows(MODES[i].head) && shows("DEATHS") && shows(MODES[i].best));
        CHECK(shows("Blue") && shows("Red"));
        end();
    }

    /* What the game's box would say while he waits. */
    GREF(int32_t, hero_at(0) + HERO_STATE) = 0x99;
    GREF(int16_t, hero_at(0) + 0x3B2u) = 4 * 60 + 30;
    begin("waits");
    func_L00_0059F8E8(0);
    CHECK(shows("Respawn Timer: 04.50"));
    end();
    GREF(int16_t, hero_at(0) + 0x3B2u) = 0;
    begin("may_come_back");
    func_L00_0059F8E8(0);
    CHECK(shows("Press \x10 to respawn"));
    end();
    GREF(int32_t, hero_at(0) + HERO_STATE) = 0;

    /* The map where he chooses his place takes its place, and the end of the match does. */
    map_open = 1;
    begin("map_open");
    func_L00_0059F8E8(0);
    CHECK(!openrac_online.hud.scores[0]);
    end();
    map_open = 0;
    GREF(int32_t, MATCH_AT + 0x64u) = 5;
    begin("match_over");
    func_L00_0059F8E8(0);
    CHECK(!openrac_online.hud.scores[0]);
    end();
    GREF(int32_t, MATCH_AT + 0x64u) = 0;
    health(0, 50);
}

static void pad_rule(void) {
    rac4_talk_tick();
    CHECK(openrac_online.dpad == 1);
    GREF(int32_t, PADS + 0x1A0u) = 0x10;
    rac4_talk_tick();
    CHECK(openrac_online.dpad == 0);
    GREF(int32_t, PADS + 0x1A0u) = 0;
    GREF(int32_t, GAME_MODE) = MODE_PAUSE;
    rac4_talk_tick();
    CHECK(openrac_online.dpad == 0);
    GREF(int32_t, GAME_MODE) = MODE_PLAY;
    map_open = 1;
    rac4_talk_tick();
    CHECK(openrac_online.dpad == 0);
    map_open = 0;
    rac4_talk_tick();
    CHECK(openrac_online.dpad == 1);
}

/* One late reply in the game's HUD test. */
static int refused;

/* Delivers a refusal once, like the launcher's queue. */
enum openrac_social_outcome openrac_social_take_outcome(void) {
    /* Other frames have no edits. */
    if (!refused) {
        return OPENRAC_SOCIAL_NONE;
    }

    refused = 0;
    return OPENRAC_SOCIAL_REFUSED;
}

/* A refusal that arrives after loading the map puts one message on the HUD. */
static void test_social_message(void) {
    refused = 1;
    drawn.message = 0;
    rac4_talk_tick();
    CHECK(drawn.message && strstr(G(drawn.message), "It was not taken") != NULL);
    drawn.message = 0;
    rac4_talk_tick();
    CHECK(!drawn.message);
}

static void lost_link(void) {
    const int lines = openrac_online.lines;

    client.resume.until = now + 1000;
    client.phase = MP_CLOSED;
    memset(&drawn, 0, sizeof drawn);
    rac4_talk_tick();
    CHECK(drawn.message != 0 && drawn.message_frames == 5);
    CHECK(openrac_online.active && openrac_online.lines == lines);

    client.phase = MP_RESUMING;
    memset(&drawn, 0, sizeof drawn);
    rac4_talk_tick();
    CHECK(drawn.message != 0 && drawn.message_frames == 5);
    CHECK(strcmp(G(drawn.message), "The connection was lost. Trying to come back...") == 0);
    CHECK(openrac_online.active && openrac_online.lines == lines);
    client.phase = MP_READY;
    client.resume.until = 0;
}

static void press(int buttons) {
    GREF(int32_t, PADS + 0x1A4u) = buttons;
    rac4_talk_tick();
    GREF(int32_t, PADS + 0x1A4u) = 0;
}

/* Watches living players without losing a launcher reply behind the spectator caption. */
static void spectate(void) {
    /* A dead player who comes back keeps his own camera. */
    health(0, 0);
    now += 10000;
    rac4_talk_tick();
    now += 10000;
    rac4_talk_tick();
    CHECK(rac4_watched(0) == 0 && camera.cuts == 0);

    /* Without respawns he watches his team, in turn, after a look at the scores. */
    GREF(int8_t, RULES_AT + 0x24u) = -1;
    rac4_talk_tick();
    CHECK(rac4_watched(0) == 0);
    now += 5000;
    memset(&drawn, 0, sizeof drawn);
    refused = 1;
    rac4_talk_tick();
    CHECK(rac4_watched(0) == 2 && camera.cuts == 1 && camera.hero == hero_at(2));
    CHECK(refused);
    CHECK(strcmp(G(drawn.message), "Watching Mira   L1 / R1: change player") == 0);
    CHECK(GREF(gaddr, 0x0022CA80u + 0x284u) == PADS && GREF(gaddr, hero_at(2) + HERO_SEAT) == 0);
    func_00513018(hero_at(0));
    CHECK(camera.hero == hero_at(2));
    press(0x8);
    CHECK(rac4_watched(0) == 4);
    press(0x4);
    CHECK(rac4_watched(0) == 2);
    press(0x4);
    CHECK(rac4_watched(0) == 8);

    /* The watched one falls: his end is shown, then the next. */
    health(8, 0);
    rac4_talk_tick();
    CHECK(rac4_watched(0) == 8);
    now += 3000;
    rac4_talk_tick();
    CHECK(rac4_watched(0) == 2);

    /* With no team mate left it is anybody, and at the end his own camera again. */
    health(2, 0), health(4, 0), health(6, 0);
    rac4_talk_tick();
    now += 3000;
    rac4_talk_tick();
    CHECK(rac4_watched(0) == 3);
    GREF(int32_t, MATCH_AT + 0x64u) = 5;
    rac4_talk_tick();
    CHECK(rac4_watched(0) == 0 && camera.hero == hero_at(0));
    CHECK(!refused && strstr(G(drawn.message), "It was not taken") != NULL);
    GREF(int32_t, MATCH_AT + 0x64u) = 0;
    GREF(int8_t, RULES_AT + 0x24u) = 3;

    for (int i = 0; i < 10; i++) {
        health(i, 50);
    }
}

/* Two players side by side in a wide picture, then above each other, and one in a wide one. */
static void split(void) {
    static const rac4_view_canvas views[2][2] =
        {{{0, 0, 0, 512, 208, 256, 104, 0, 2}, {1, 0, 208, 512, 208, 256, 312, 0, 2}},
         {{0, 0, 0, 256, 416, 128, 208, 1, 2}, {1, 256, 0, 256, 416, 384, 208, 1, 2}}};

    client.locals = 2;
    GREF(uint8_t, hero_at(1) + HERO_LOCAL) = 1;
    GREF(uint8_t, hero_at(1) + 0x2FEAu) = 1;
    GREF(int32_t, CURRENT_LEVEL) = 64;
    says(502, MP_TALK_PARTY, "Split screen here");

    for (int beside = 0; beside < 2; beside++) {
        now += 5000;
        begin(beside ? "split_beside" : "split_over");

        for (int view = 0; view < 2; view++) {
            canvas = views[beside][view];
            health(1, view ? 0 : 50);
            filled.count = 0;
            func_L00_0059F8E8(view);
            /* The second player's board darkens his view alone. */
            CHECK(filled.count == view);
            CHECK(!view || (filled.left == canvas.left && filled.top == canvas.top));
            func_00541060();
            CHECK(openrac_online.hud.views == 2 && openrac_online.hud.beside == beside);
            CHECK(openrac_online.hud.scores[view] == view);
            CHECK(view || drawn.last_y == (beside ? 156.0f + 208.0f : 156.0f));
        }

        end();

        /* The choice of a mark in both views: two players of one team on this console. */
        const struct openrac_online_seat other = openrac_online.seats[1];

        openrac_online.seats[1] = openrac_online.seats[0];
        openrac_online.seats[1].local = 1;
        openrac_net_put_i32(frame, &length, 78 + beside);
        openrac_net_put_u8(frame, &length, 44);
        CHECK(arrives(PACKET_PING));
        rac4_talk_tick();
        CHECK(openrac_online.ping.players == 3);
        begin(beside ? "wheel_beside" : "wheel_over");

        for (int view = 0; view < 2; view++) {
            canvas = views[beside][view];
            health(1, 50);
            openrac_online.ping.selection[view] = 2;
            func_L00_0059F8E8(view);
            func_00541060();
            openrac_online.ping.selection[view] = 0;
            CHECK(shows("Arrows then\nrelease"));
        }

        end();
        openrac_online.seats[1] = other;

        /* The player card's rows stand clear of each other. */
        begin(beside ? "card_beside" : "card_over");

        for (int view = 0; view < 2; view++) {
            struct openrac_chat_editor* c = &openrac_online.hud.editor[view];
            const struct openrac_chat_hit* hits = openrac_online.hud.hit[view];

            canvas = views[beside][view];
            c->open = 1;
            c->player = 502;
            c->account = 9001;
            func_L00_0059F8E8(view);
            c->open = c->player = 0;
            CHECK(
                hits[OPENRAC_CHAT_CANCEL].y - hits[OPENRAC_CHAT_MUTE_VOICE].y > 16.0f / 416
                && hits[OPENRAC_CHAT_CANCEL].half_h > 0
            );
        }

        end();
    }

    memset(&canvas, 0, sizeof canvas);
    health(1, 50);
    client.locals = 1;
    GREF(uint8_t, hero_at(1) + HERO_LOCAL) = 0;
    GREF(int32_t, CURRENT_LEVEL) = 44;
    side = 85;
    says(501, MP_TALK_TEAM, "On my way");
    says(503, MP_TALK_PARTY, "Hello from the other side");
    begin("wide");
    func_L00_0059F8E8(0);
    func_00541060();
    CHECK(drawn.last_x == 13.0f - 85.0f);
    CHECK(drawn.senders > 0 && shows("Split screen here"));
    end();
    side = 0;
}

/* The disc's 0x0045CC28 for one player here, in `slot`. */
static int back_slot;

void func_0045CC28__game(void) {
    for (int kind = 0; kind < 3; kind++) {
        for (int m = 0; m < 3; m++) {
            GREF(int32_t, 0x001DFAB0u + 0x60u * kind + 0x20u * m) =
                GREF(int32_t, 0x00171D50u + 0x30u * kind + 0x10u * m);
        }
    }

    GREF(uint8_t, 0x001DFBD0u) = GREF(uint8_t, 0x001711D0u + 4u * back_slot);
    GREF(uint8_t, 0x001DFBD8u) = GREF(uint8_t, 0x00171DECu);
}

/* A player's options go to his slot, and what he changed in the match is there in the next one. */
static void controls(void) {
    const gaddr settings = GREF(gaddr, 0x0021DFE8u);

    memset(&saved, 0, sizeof saved);
    memset(&GREF(uint8_t, settings + 0x104u), 0xFF, 10);
    GREF(int32_t, 0x00172170u) = 5;
    GREF(uint8_t, settings + 0x104u + 3u) = 5;
    GREF(int32_t, 0x00171D50u) = 1;          /* third person, up/down */
    GREF(int32_t, 0x00171D50u + 0x70u) = 40; /* lock-strafe's speed */
    GREF(uint8_t, 0x00171DE0u) = 1;
    GREF(uint8_t, 0x00171DE3u) = 0;

    rac4_mp_controls_start(1);
    CHECK(GREF(uint8_t, 0x00171DE3u) == 1 && GREF(int32_t, 0x001711DCu) == 1);
    CHECK(GREF(int32_t, 0x001DFBE0u) == 0 && GREF(int32_t, 0x001DFBE4u) == -1);

    /* Nothing changed: nothing is kept. */
    back_slot = 3;
    func_0045CC28();
    CHECK(saved.count == 0);

    /* Faster, first person. In the next match he sits elsewhere. */
    GREF(int32_t, 0x00171D50u + 0x70u) = 64;
    GREF(int32_t, 0x001711DCu) = 2;
    func_0045CC28();
    CHECK(saved.count == 1 && strcmp(saved.key, "online_controls_1") == 0);
    CHECK(
        (saved.value & 1) == 1 && (saved.value >> 13 & 0x7F) == 64 && (saved.value >> 27 & 3) == 2
    );
    GREF(uint8_t, settings + 0x104u + 3u) = 9;
    GREF(uint8_t, settings + 0x104u + 7u) = 5;
    GREF(int32_t, 0x00171D50u + 0x70u) = 0;
    rac4_mp_controls_start(1);
    CHECK(GREF(uint8_t, 0x00171DE7u) == 2 && GREF(int32_t, 0x00171D50u + 0x70u) == 64);
}

/* Pictures of a room of `players` in a usual and a wide picture. */
static void gallery(int players) {
    char name[64];

    for (int i = 0; i < openrac_online.count; i++) {
        openrac_online.members[i].ping_ms_plus_one = 24 + 17 * i % 60;
        openrac_online.members[i].voice = i % 5 == 3 ? 0 : 2;
        openrac_online.members[i].speaking = i == 1 || i == 5;
    }

    for (int wide = 0; wide < 2; wide++) {
        side = wide ? 85 : 0;
        now += 8000 - now % 8000;
        snprintf(name, sizeof name, "board_%d_%s", players, wide ? "16x9" : "4x3");
        health(0, 0);
        GREF(int32_t, 0x00172160u + 0x218u) = 583000;
        begin(name);
        func_L00_0059F8E8(0);
        CHECK(openrac_online.hud.scores[0]);
        end();
    }

    side = 0;
    health(0, 50);
}

/* Slot zero is last on points. Give each row a name the drawing calls can count. */
static void standings(int mode, int teams, int count) {
    set_match(mode, teams, count);
    health(0, 0);

    for (int i = 0; i < MP_ROOM_MAX; i++) {
        /* Past the disc's ten they stand in the port's rows, behind the console's RAM. */
        const gaddr hero = i < MP_DISC_SLOTS ? hero_at(i) : mp_wide_at(WIDE_HERO_POOL, i);

        GREF(gaddr, mp_wide_at(WIDE_HERO_LIST, i)) = i < count ? hero : 0;
        player(hero, i, teams ? i % teams : i, i == 0 ? 0 : -1);
        snprintf((char*)G(mp_wide_at(WIDE_GS_NAMES, i)), 16, "Row%02d", i);
        GREF(int16_t, mp_wide_at(WIDE_SCORE_KILLS, i)) = (int16_t)i;
        GREF(int16_t, mp_wide_at(WIDE_SCORE_SUICIDES, i)) = 0;
        GREF(uint8_t, mp_wide_at(WIDE_SCORE_CAPTURES, i)) = 0;
        GREF(float, mp_wide_at(WIDE_SCORE_HILL, i)) = (float)i;
        GREF(int16_t, mp_wide_at(WIDE_SCORE_LAST_2, i)) = (int16_t)i;
    }
}

static void draw_scores(int local) {
    memset(&drawn, 0, sizeof drawn);
    func_L00_0059F8E8(local);
    end();

    const int slot = GREF(int32_t, rac4_local_hero(local) + HERO_PLAYER);
    /* The rule above Time, or the space before the footer in a stacked view. */
    const float lower = canvas.beside ? 274.5f : canvas.views == 2 ? 176 : 282;

    CHECK(openrac_online.hud.scores[local] && drawn.row_bottom <= lower);
    CHECK(drawn.rows > 0 && drawn.rows <= 10 && drawn.headsets == drawn.rows + 1);
    CHECK(slot >= 0 && slot < MP_ROOM_MAX);
    CHECK(drawn.selections == (int)((drawn.slots >> slot) & 1u));
}

static void check_pages(int count, int teams) {
    struct openrac_match_hud* hud = &openrac_online.hud;
    const int pages = (count + 9) / 10;
    unsigned seen = 0;

    hud->scores[0] = 0;

    for (int turn = 0; turn < pages; turn++) {
        hud->page_turn = turn != 0;
        draw_scores(0);
        CHECK(hud->separate_pages && hud->score_pages == pages && !(seen & drawn.slots));
        CHECK(turn || (drawn.slots & 1u));
        CHECK(shows("PgUp / PgDn") == (pages > 1));
        seen |= drawn.slots;

        if (!teams && pages > 1) {
            const int page = (pages - 1 + turn) % pages;
            char hint[48];

            snprintf(hint, sizeof hint, "PgUp / PgDn  %d/%d", page + 1, pages);
            CHECK(shows(hint) && drawn.rows == (page == pages - 1 ? count - 10 * page : 10));
        }
    }

    CHECK(seen == (1u << count) - 1u);
}

/* The room still holds 24, but only eleven slots are occupied. The local hero is in the last. */
static void sparse_scores(void) {
    struct openrac_match_hud* hud = &openrac_online.hud;

    standings(MODE_DEATHMATCH, 0, MP_ROOM_MAX);
    const gaddr last = rac4_match_hero(23);

    for (int i = 10; i < 23; i++) {
        GREF(gaddr, mp_wide_at(WIDE_HERO_LIST, i)) = 0;
    }

    GREF(uint8_t, hero_at(0) + HERO_LOCAL) = 0;
    player(last, 23, 23, 0);
    GREF(float, last + HERO_HEALTH) = 0;
    GREF(int16_t, mp_wide_at(WIDE_SCORE_KILLS, 23)) = -50;
    openrac_online.input = 5;
    hud->scores[0] = 0;
    draw_scores(0);
    CHECK(shows("Swipe  2/2") && drawn.rows == 1 && shows("Row23"));
    openrac_online.input = 1;
    hud->page_turn = -1;
    draw_scores(0);
    CHECK(shows("\x14 \x15  1/2") && drawn.rows == 10 && !shows("Row23"));

    /* A change in rank leaves a manual choice alone. A shorter room drops its page hint. */
    GREF(int16_t, mp_wide_at(WIDE_SCORE_KILLS, 23)) = 50;
    draw_scores(0);
    CHECK(shows("1/2") && shows("Row23"));
    GREF(gaddr, mp_wide_at(WIDE_HERO_LIST, 0)) = 0;
    draw_scores(0);
    CHECK(hud->score_pages == 1 && drawn.rows == 10 && !shows("1/2"));
    openrac_online.input = 4;
}

static void score_pages(void) {
    static const int MODES[][2] = {
        {MODE_DEATHMATCH, 0},
        {MODE_DEATHMATCH, 2},
        {MODE_DEATHMATCH, 3},
        {MODE_DEATHMATCH, 4},
        {MODE_CONQUEST, 2},
        {MODE_CAPTURE_THE_FLAG, 2},
        {MODE_KING_OF_THE_HILL, 0},
        {MODE_KING_OF_THE_HILL, 4},
        {MODE_JUGGERNAUT, 0},
    };
    static const int SIDES[] = {0, 85, 192};

    openrac_online.input = 4;

    for (size_t m = 0; m < sizeof MODES / sizeof *MODES; m++) {
        for (int count = 1; count <= MP_ROOM_MAX; count++) {
            standings(MODES[m][0], MODES[m][1], count);

            for (size_t s = 0; s < sizeof SIDES / sizeof *SIDES; s++) {
                side = SIDES[s];
                const float half = 256 + (float)side;

                canvas = (rac4_view_canvas){0};
                check_pages(count, MODES[m][1]);
                canvas = (rac4_view_canvas){0, 0, 0, 2 * half, 208, half, 104, 0, 2};
                check_pages(count, MODES[m][1]);
                canvas = (rac4_view_canvas){0, 0, 0, half, 416, half / 2, 208, 1, 2};
                check_pages(count, MODES[m][1]);
            }
        }
    }

    canvas = (rac4_view_canvas){0};
    side = 0;
}

/* The two local players open on opposite ends of the standings. A turn in the
 * second view survives the first one's draw and starts a fresh four seconds. */
static void split_scores(void) {
    const rac4_view_canvas left = {0, 0, 0, 448, 416, 224, 208, 1, 2};
    const rac4_view_canvas right = {1, 448, 0, 448, 416, 672, 208, 1, 2};

    struct openrac_match_hud* hud = &openrac_online.hud;

    standings(MODE_DEATHMATCH, 0, MP_ROOM_MAX);
    client.locals = 2;
    player(hero_at(1), 1, 1, 1);
    health(1, 0);
    GREF(int16_t, mp_wide_at(WIDE_SCORE_KILLS, 1)) = 100;
    hud->scores[0] = hud->scores[1] = 0;
    side = 192;
    canvas = left;
    draw_scores(0);
    CHECK(shows("3/3") && shows("Row00"));
    canvas = right;
    draw_scores(1);
    CHECK(shows("1/3") && shows("Row01"));
    now += 1000;
    hud->page_turn = 1;
    hud->second_turn = -1;
    canvas = left;
    draw_scores(0);
    CHECK(shows("1/3") && hud->second_turn == -1);
    canvas = right;
    draw_scores(1);
    CHECK(shows("3/3") && !shows("Row01"));
    now += 3999;
    draw_scores(1);
    CHECK(shows("3/3"));
    now++;
    draw_scores(1);
    CHECK(shows("1/3"));
    hud->second_turn = 1;
    draw_scores(1);
    CHECK(shows("2/3"));
    map_open = 2;
    func_L00_0059F8E8(1);
    CHECK(!hud->scores[1]);
    map_open = 0;
    draw_scores(1);
    CHECK(shows("1/3"));
    canvas = (rac4_view_canvas){0};
    side = 0;
    client.locals = 1;
}

/* Every name, including every teammate, stays legible. The nearest gets the projection. */
static void test_nearby_names(int height) {
    set_camera();
    group_size = MP_ROOM_MAX;
    projected_y = height / 2;

    /* The last slot stands closest to the camera. */
    for (int slot = 0; slot < group_size; slot++) {
        const gaddr hero = rac4_match_hero(slot);
        const float position[] = {100.0f + (float)(group_size - slot), 200.0f, 100.0f};

        memcpy(G(hero + HERO_POSITION), position, sizeof position);
    }

    begin("nearby");
    func_L00_006B1190(TEXTS + 0x3000u);
    CHECK(drawn.prints == 2 * group_size && label_y[group_size - 1] == projected_y);
    CHECK(label_x[group_size - 1] == 256);

    /* Each thirteen-pixel line and its shadow must stay inside this player's view. */
    for (int slot = 0; slot < group_size; slot++) {
        CHECK(label_y[slot] >= 0 && label_y[slot] + 14 <= height);

        /* The players can share a line only if the names stand side by side. */
        for (int other = 0; other < slot; other++) {
            CHECK(
                abs(label_y[slot] - label_y[other]) >= 14
                || abs(label_x[slot] - label_x[other])
                       > (label_width[slot] + label_width[other]) / 2
            );
        }
    }

    end();
    group_size = 0;
}

/* The other fourteen of a room of 24: their rows are the port's own. */
static void wide_room(void) {
    mp_wide_open(24);
    set_match(MODE_DEATHMATCH, 2, 10);

    for (int slot = 10; slot < 24; slot++) {
        const gaddr hero = WIDE_HEROES + HERO_BYTES * (gaddr)slot;
        char* name = (char*)G(mp_wide_at(WIDE_GS_NAMES, slot));

        snprintf(name, 16, "Wide %d", slot);
        GREF(gaddr, mp_wide_at(WIDE_HERO_LIST, slot)) = hero;
        player(hero, slot, slot % 2, -1);
        GREF(int32_t, hero + HERO_STATE) = 0;
        GREF(int16_t, mp_wide_at(WIDE_SCORE_KILLS, slot)) = (int16_t)(100 + slot);
        GREF(int16_t, mp_wide_at(WIDE_SCORE_DEATHS, slot)) = 5;
        GREF(int16_t, mp_wide_at(WIDE_SCORE_SUICIDES, slot)) = 0;
        GREF(float, hero + HERO_HEALTH) = 50;
    }

    linked = 1;
    client =
        (struct mp_client){.phase = MP_READY, .locals = 1, .session = 501, .offer = OFFER_CHAT};
    client.room.in = 1;
    client.room.host = 501;
    rac4_talk_open();
    openrac_online.active = openrac_online.match = openrac_online.hud.visible = 1;
    openrac_online.hud.views = 1;
    openrac_online.count = 1;
    openrac_online.members[0].session = openrac_online.session = 501;
    CHECK(rac4_match_hero(23) == WIDE_HEROES + HERO_BYTES * 23 && rac4_match_hero(24) == 0);

    /* One full screen and one low view of a wide split screen. */
    test_nearby_names(416);
    canvas = (rac4_view_canvas){0, -128, 0, 768, 208, 256, 104, 0, 2};
    test_nearby_names(208);
    canvas = (rac4_view_canvas){0};

    /* The opening page includes players past the disc's ten. Team totals count all three pages. */
    health(0, 0);
    begin("room_of_24");
    func_L00_0059F8E8(0);
    CHECK(openrac_online.hud.scores[0] && openrac_online.hud.score_pages == 3);
    CHECK(shows("Wide ") && shows("889") && shows("887"));
    end();

    if (shots != NULL) {
        static const char* const MORE[14] =
            {"Rook Jr",
             "Clip",
             "Nova",
             "Hex",
             "Marlow",
             "Ozzy",
             "Pike",
             "Quill",
             "Rust",
             "Sprocket",
             "Talon",
             "Uma",
             "Volt",
             "Wren"};

        GREF(uint8_t, SETTINGS + SETTINGS_MODE) = MODE_CONQUEST;
        openrac_online.count = 24;

        for (int slot = 0; slot < 24; slot++) {
            openrac_online.members[slot].session = 501 + slot;
            openrac_online.members[slot].team = slot % 2;
            openrac_online.seats[slot].session = 501 + slot;

            if (slot >= 10) {
                snprintf((char*)G(mp_wide_at(WIDE_GS_NAMES, slot)), 16, "%s", MORE[slot - 10]);
                GREF(int16_t, mp_wide_at(WIDE_SCORE_KILLS, slot)) = (int16_t)(33 - slot);
                GREF(uint8_t, mp_wide_at(WIDE_SCORE_BYTE_0, slot)) = (uint8_t)(slot % 4);
                GREF(int16_t, mp_wide_at(WIDE_SCORE_LAST_2, slot)) = (int16_t)(10 * (34 - slot));
            }
        }

        gallery(24);
        memset(openrac_online.seats, 0, sizeof openrac_online.seats);
    }

    score_pages();
    split_scores();
    sparse_scores();
    rac4_talk_close();
    linked = 0;
    mp_wide_open(0);
    CHECK(rac4_match_hero(10) == 0);
}

/* The scenes beside the disc's own screens. */
static void design(void) {
    struct openrac_chat_editor* c = &openrac_online.hud.editor[0];

    openrac_online.lines = 0;
    says(502, MP_TALK_PARTY, "Anyone near the bridge?");
    says(501, MP_TALK_TEAM, "On my way, hold the node");
    says(505, MP_TALK_PARTY, "Two of them at the turrets");
    says(504, MP_TALK_TEAM, "Need a ride to the north base");

    static const int TALKS[4] = {1, 2, 4, 5};
    static const float LEVELS[4] = {0.8f, 0.3f, 0.1f, 0.55f};

    for (int i = 0; i < 4; i++) {
        openrac_online.members[TALKS[i]].speaking = 1;
        openrac_online.hud.levels[TALKS[i]] = LEVELS[i];
    }

    for (int k = 0; k < 8; k++) {
        c->order[k] = k;
    }

    for (int wide = 0; wide < 2; wide++) {
        const char* const shape = wide ? "16x9" : "4x3";
        char name[64];

        side = wide ? 85 : 0;
        GREF(int32_t, MATCH_AT + 0x1Cu) = 1;
        snprintf(name, sizeof name, "talk_%s", shape);
        begin(name);
        func_L00_0059F8E8(0);
        func_00541060();
        end();

        openrac_online.input = 1;
        c->open = c->quick = 1;
        c->choice = 2;
        snprintf(name, sizeof name, "phrases_%s", shape);
        begin(name);
        func_L00_0059F8E8(0);
        end();

        c->quick = 0;
        c->choice = 17;
        snprintf(c->text, sizeof c->text, "Wait for me at the node");
        c->caret = c->anchor = 23;
        snprintf(name, sizeof name, "keyboard_%s", shape);
        begin(name);
        func_L00_0059F8E8(0);
        end();

        c->player = 502;
        c->account = 9001;
        c->choice = 1;
        snprintf(name, sizeof name, "player_%s", shape);
        begin(name);
        func_L00_0059F8E8(0);
        end();
        c->open = c->player = 0;
    }

    for (int i = 0; i < 4; i++) {
        openrac_online.members[TALKS[i]].speaking = 0;
    }

    memset(c, 0, sizeof *c);
    side = 0;
}

/* Checks that a late player's scoreboard gets the host's rows and both team totals. */
static void test_live_scores(int players) {
    uint8_t body[MATCH_STATE_BYTES] = {0};
    uint8_t wide[MP_WIDE_ROWS * MP_MATCH_WIDE_ROW];

    mp_wide_open(players);

    /* Each row has its slot number in two different columns so a misplaced row stands out. */
    for (int slot = 0; slot < players; slot++) {
        GREF(int16_t, mp_wide_at(WIDE_SCORE_KILLS, slot)) = (int16_t)slot;
        GREF(float, mp_wide_at(WIDE_SCORE_HILL, slot)) = (float)slot;
    }

    GREF(int16_t, mp_wide_at(WIDE_SCORE_TEAM_POINTS, 1)) = (int16_t)players;
    GREF(uint8_t, mp_wide_at(WIDE_SCORE_TEAM_FLAGS, 0)) = 1;
    mp_write_live_scores(body);
    const size_t size = mp_wide_match_write(wide, sizeof wide, mp_wide_slots());

    /* The receiving console has no scores yet. */
    for (int slot = 0; slot < players; slot++) {
        GREF(int16_t, mp_wide_at(WIDE_SCORE_KILLS, slot)) = 0;
        GREF(float, mp_wide_at(WIDE_SCORE_HILL, slot)) = 0;
    }

    GREF(int16_t, mp_wide_at(WIDE_SCORE_TEAM_POINTS, 1)) = 0;
    GREF(uint8_t, mp_wide_at(WIDE_SCORE_TEAM_FLAGS, 0)) = 0;
    CHECK(mp_read_live_scores(body));

    /* Only a wide match carries a companion packet. */
    if (players > MP_DISC_SLOTS) {
        CHECK(mp_wide_match_read(wide, size, players));
    }

    /* Check the displayed values on both sides of the disc's last row. */
    for (int slot = 0; slot < players; slot++) {
        CHECK(GREF(int16_t, mp_wide_at(WIDE_SCORE_KILLS, slot)) == slot);
        CHECK(GREF(float, mp_wide_at(WIDE_SCORE_HILL, slot)) == (float)slot);
    }

    CHECK(GREF(int16_t, mp_wide_at(WIDE_SCORE_TEAM_POINTS, 1)) == players);
    CHECK(GREF(uint8_t, mp_wide_at(WIDE_SCORE_TEAM_FLAGS, 0)) == 1);

    /* A bad hill time must leave the earlier columns untouched. */
    GREF(float, mp_wide_at(WIDE_SCORE_HILL, 0)) = NAN;
    mp_write_live_scores(body);
    GREF(float, mp_wide_at(WIDE_SCORE_HILL, 0)) = 0;
    GREF(int16_t, mp_wide_at(WIDE_SCORE_KILLS, 1)) = 0;
    CHECK(!mp_read_live_scores(body));
    CHECK(GREF(int16_t, mp_wide_at(WIDE_SCORE_KILLS, 1)) == 0);
    mp_wide_open(0);
}

/* Runs the in-memory match tests and optionally records the HUD pictures. */
int main(int argc, char** argv) {
    /* Memory and the scratchpad far above it; only what is touched is there. */
    openrac_guest_base = calloc(1, (size_t)GUEST_SCRATCHPAD + GUEST_SCRATCHPAD_SIZE);
    CHECK(openrac_guest_base != NULL);
    shots = argc > 1 ? argv[1] : NULL;
    read_index(argc > 2 ? argv[2] : NULL);
    read_layouts(argc > 3 ? argv[3] : NULL);

    if (shots != NULL) {
        write_badges();
    }

    openrac_online.voice_tick = voice_tick;
    openrac_online.voice_close = voice_close;

    enter(MODE_CONQUEST, 2, 10);
    chat();
    departures();
    voices();
    pings();
    names();
    composer();
    pad_rule();
    lost_link();
    test_social_message();
    scores();
    spectate();
    split();
    controls();
    leave();
    CHECK(voice_closed == 1);

    if (shots != NULL) {
        enter(MODE_CONQUEST, 2, 8);
        design();
        gallery(8);
        leave();
        enter(MODE_CONQUEST, 2, 2);
        gallery(2);
        leave();
    }

    /* Ten teams of one, and a match without teams. */
    enter(MODE_DEATHMATCH, 10, 10);
    CHECK(strcmp(openrac_online.quick[0], "Nice shot!") == 0);
    health(0, 0);
    begin("ten_teams");
    func_L00_0059F8E8(0);
    CHECK(shows("Aqua") && openrac_online.hud.score_pages == 1);
    end();
    leave();
    enter(MODE_JUGGERNAUT, 0, 6);
    health(0, 0);
    begin("alone");
    func_L00_0059F8E8(0);
    CHECK(openrac_online.hud.scores[0] && !shows("Blue"));
    end();
    leave();

    /* The same player finds the talk again; the next one on this console does not. */
    openrac_online.lines = 3;
    enter(MODE_JUGGERNAUT, 0, 6);
    CHECK(openrac_online.lines >= 3);
    leave();
    account = 7002;
    openrac_online.lines = 50;
    enter(MODE_JUGGERNAUT, 0, 6);
    CHECK(openrac_online.lines < 50);
    leave();

    wide_room();
    /* A pair, the disc limit and the largest room exercise both packet layouts. */
    test_live_scores(2);
    test_live_scores(MP_DISC_SLOTS);
    test_live_scores(MP_ROOM_MAX);

    /* Without a link the hooks only pass on. */
    begin("off");
    func_L00_0059F8E8(0);
    func_00541060();
    CHECK(drawn.prints == 1 && drawn.boxes == 0);
    end();
    puts("rac4 mp match test passed");

    return 0;
}
