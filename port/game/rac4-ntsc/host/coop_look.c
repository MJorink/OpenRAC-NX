/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * See coop_look.h. The panel has the brackets and the glass of the HUD's own, a bar has the shape
 * and the shades of its health bar, the line stands in the box of its help texts, and the question
 * in the menus' message box. All in the game's 512 by 416 pixels. */
#include "coop_look.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "../../common/lib/mp_match_draw.h"
#include "../../common/lib/mp_text.h"
#include "../../common/lib/ui_state.h"
#include "mp_match_look.h"
#include "mp_steel.h"
#include "mpui/badges.h"
#include "mpui/words.h"
#include "openrac/frame.h"
#include "openrac/game_host.h"
#include "openrac/guest.h"
#include "openrac/host_env.h"
#include "openrac/net_frame.h"

#define HUD_STEEL 0x80959595u
#define HUD_GLASS 0x40000000u
#define HELP_GLASS 0x50000000u
#define DIM 0x40D6CBBEu
#define ALERT 0x8040DCF0u

/* The port's picture under the line of a game that stands. */
#define STANDING_PICTURE 0x52340016u

/* How far a boss's health bar has come in at the right, 0 to 1 (0x004B4F40), and the room it takes. */
#define BOSS_BAR_SHOWN 0x00309860u
#define BOSS_BAR_ROOM 54

/* A line about somebody stands this long, in seconds. */
#define NEWS_SECONDS 4.0

struct rac4_coop_view rac4_coop;

static struct {
    float foot; /* of the panel */
    int row;    /* of the question, 0 or 1 */
    int asked;  /* the question that was up last */
    int answer;
    int started; /* the seats below are known */
    struct rac4_coop_seat before[RAC4_COOP_SEATS];
    char news[160];
    double news_until;
} g;

typedef struct {
    const MpView* v;
    float origin[2];
    openrac_steel_pen pen;
} Page;

static double now(void) {
    return (double)openrac_net_ms() * 1e-3;
}

/* ---- Shapes ---- */

static void quad(const Page* p, const float x[4], const float y[4], uint32_t top, uint32_t bottom) {
    const uint32_t ink[4] = {top, top, bottom, bottom};

    p->pen.quad(p->pen.user, x, y, ink);
}

static void fill(const Page* p, float l, float t, float r, float b, uint32_t ink) {
    quad(p, (const float[4]){l, r, l, r}, (const float[4]){t, t, b, b}, ink, ink);
}

/* The health bar's shape: a point at either end. */
static void lozenge(
    const Page* p, float l, float t, float r, float b, uint32_t top, uint32_t bottom
) {
    const float cut = (b - t) * 0.5f, middle = (t + b) * 0.5f;

    if (r - l < 2 * cut) {
        return;
    }

    quad(
        p,
        (const float[4]){l + cut, r - cut, l, r},
        (const float[4]){t, t, middle, middle},
        top,
        bottom
    );
    quad(
        p,
        (const float[4]){l, r, l + cut, r - cut},
        (const float[4]){middle, middle, b, b},
        bottom,
        bottom
    );
}

static uint32_t mixed(uint32_t rgb, int part) {
    uint32_t out = 0x80000000u;

    for (int at = 0; at < 24; at += 8) {
        out |= ((rgb >> at & 255u) * (uint32_t)part / 128u) << at;
    }

    return out;
}

static void bar(const Page* p, float l, float t, float r, float b, float share, int team) {
    const uint32_t ink = mpui_team_ink(team);

    lozenge(p, l, t, r, b, HUD_STEEL, 0x80606060u);
    lozenge(p, l + 2, t + 1.2f, r - 2, b - 1.2f, 0x80181818u, 0x80101010u);
    share = fminf(1, fmaxf(0, share));

    if (share > 0) {
        const float most = r - l - 4, least = b - t;

        lozenge(
            p,
            l + 2,
            t + 1.2f,
            l + 2 + fmaxf(least, most * share),
            b - 1.2f,
            mixed(ink, 116),
            mixed(ink, 58)
        );
    }
}

/* ---- Words ---- */

static void say_1(char* out, size_t size, const char* text, const char* first) {
    openrac_say_with(out, size, text, (const char* const[]){first, NULL});
}

static void say_seconds(char* out, size_t size, const char* text, const char* first, int seconds) {
    char number[12];

    snprintf(number, sizeof number, "%d", seconds);
    openrac_say_with(out, size, text, (const char* const[]){first, number, NULL});
}

/* The width of `text` as it will be printed. */
static float wide_as(const MpView* v, const char* text, float size) {
    char shown[129];
    GFRAME(bytes, 129);

    mp_text_hud(shown, sizeof shown, text, openrac_online.hud.glyphs);
    memcpy(G(bytes), shown, sizeof shown);

    return (float)v->game->width((int)bytes, (int)strlen(shown), size);
}

/* A long name prints smaller, down to `least`, before its letters are pressed together. */
static float name_size(const MpView* v, const char* name, float room, float size, float least) {
    const float wide = wide_as(v, name, size);

    return wide > room ? fmaxf(least, size * room / wide) : size;
}

/* ---- Traces in the game's memory ---- */

/* The game's own text routine writes the console's drawing list beside what it draws, and keeps what it
 * set last. Every computer of a campaign has the same memory, but not the same panel: what this drawing
 * leaves there is taken back. */

/* The display list's write pointer. */
#define LIST_CURSOR 0x00221E20u
/* The most of the list one panel may write; one with everything in it writes 5 kB. */
#define LIST_KEPT 0x4000u
/* What the game knows to be set (draw_settings_known): in use, then the words. */
#define KNOWN_SETTINGS 0x00239540u
#define KNOWN_BYTES 0x50u

static const struct {
    gaddr at;
    uint32_t size;
    int moves; /* with the level's program */
} kTraces[] = {
    {0x0021DA30u, 4, 0},    /* the next free video memory, which the font's pages take */
    {0x0021DE88u, 12, 0},   /* the font printed with */
    {0x0021DEC4u, 4, 0},    /* its number */
    {0x0021ECD8u, 0x18, 1}, /* the frame its pages were asked for in, and where they are */
    {LIST_CURSOR, 4, 1},
    {KNOWN_SETTINGS, KNOWN_BYTES, 1},
    {0x003D7BC0u, 0x184, 1}, /* the pages' names, and the colours a print starts with */
};

#define TRACES (sizeof kTraces / sizeof kTraces[0])

static struct {
    uint8_t words[TRACES][0x184];
    gaddr cursor;
    uint8_t list[LIST_KEPT];
} kept;

static gaddr trace_at(size_t n) {
    return kTraces[n].moves ? OPENRAC_DATA(kTraces[n].at) : kTraces[n].at;
}

static void keep_traces(void) {
    for (size_t n = 0; n < TRACES; n++) {
        memcpy(kept.words[n], G(trace_at(n)), kTraces[n].size);
    }

    kept.cursor = GREF(gaddr, OPENRAC_DATA(LIST_CURSOR));

    if (kept.cursor != 0) {
        memcpy(kept.list, G(kept.cursor), LIST_KEPT);
    }
}

/* The settings the game takes for set are set again: what was drawn since had its own. */
static void set_known(void) {
    static const struct {
        uint32_t at, name;
    } kWords[] =
        {{0x18, 0x42}, {0x20, 0x08}, {0x30, 0x47}, {0x38, 0x14}, {0x40, 0x06}, {0x48, 0x4E}};

    const gaddr known = OPENRAC_DATA(KNOWN_SETTINGS);

    for (size_t n = 0; GREF(uint8_t, known) != 0 && n < sizeof kWords / sizeof kWords[0]; n++) {
        openrac_ui_state_set(kWords[n].name, GREF(uint64_t, known + kWords[n].at));
    }
}

static void clear_traces(void) {
    const gaddr cursor = GREF(gaddr, OPENRAC_DATA(LIST_CURSOR));

    if (kept.cursor != 0) {
        if (cursor - kept.cursor > LIST_KEPT) {
            fprintf(
                stderr, "[error] rac4: co-op: the panel wrote %u bytes\n", cursor - kept.cursor
            );
        }

        memcpy(G(kept.cursor), kept.list, LIST_KEPT);
    }

    for (size_t n = 0; n < TRACES; n++) {
        memcpy(G(trace_at(n)), kept.words[n], kTraces[n].size);
    }

    set_known();
}

/* ---- Who is new, who is gone ---- */

static void tell(const char* text, const char* name) {
    say_1(g.news, sizeof g.news, text, name);
    g.news_until = now() + NEWS_SECONDS;
}

static int gone(const struct rac4_coop_seat* seat) {
    return !seat->here || seat->state == RAC4_COOP_LEFT;
}

static void follow(void) {
    for (int n = 0; n < RAC4_COOP_SEATS; n++) {
        const struct rac4_coop_seat *seat = &rac4_coop.seats[n], *before = &g.before[n];

        if (!g.started || n == rac4_coop.own) {
            continue;
        }
        if (gone(before) && !gone(seat)) {
            tell("{0} joined the game", seat->name);
        } else if (!gone(before) && gone(seat)) {
            tell("{0} left the game", before->name);
        } else if (
            before->state == RAC4_COOP_RECONNECTING && !gone(seat)
            && seat->state != RAC4_COOP_RECONNECTING
        ) {
            tell("{0} is back", seat->name);
        }
    }

    g.started = 1;
    memcpy(g.before, rac4_coop.seats, sizeof g.before);
}

/* ---- The others ---- */

/* What stands in the place of a bar; "" for the bar. */
static const char* state_text(const struct rac4_coop_seat* seat, char out[64]) {
    out[0] = 0;

    switch (seat->state) {
        case RAC4_COOP_LOADING:
            snprintf(out, 64, "%s", openrac_say("LOADING"));
            break;
        case RAC4_COOP_HELD:
            snprintf(out, 64, "%s", openrac_say("Catching up"));
            break;
        case RAC4_COOP_MENU:
            snprintf(out, 64, "%s", openrac_say("In a menu"));
            break;
        case RAC4_COOP_PAUSED:
            snprintf(out, 64, "%s", openrac_say("Paused"));
            break;
        case RAC4_COOP_RECONNECTING:
            snprintf(out, 64, "%s", openrac_say("Connection lost"));
            break;
        default:
            break;
    }

    return out;
}

static void draw_others(const Page* p) {
    const MpView* const v = p->v;
    const float s = v->scale, wide = 132 * s, pitch = 26 * s;
    const float boss = fminf(1, fmaxf(0, GREF(float, OPENRAC_DATA(BOSS_BAR_SHOWN))));
    /* The others make way for a boss's bar as it slides in. */
    const float r = v->w - 14 * s + v->at.side - BOSS_BAR_ROOM * s * boss, l = r - wide;
    /* Under the bolts' panel. */
    const float top = 66 * s;
    int count = 0;

    g.foot = 0;

    for (int n = 0; n < RAC4_COOP_SEATS; n++) {
        count += n != rac4_coop.own && !gone(&rac4_coop.seats[n]);
    }
    if (count == 0) {
        return;
    }

    const float bottom = top + 13 * s + pitch * (float)count;

    fill(p, l + 0.8f, top + 4, r - 0.8f, bottom - 4, HUD_GLASS);
    rac4_match_bracket(v, l, r, top, 1);
    rac4_match_bracket(v, l, r, bottom, -1);
    g.foot = bottom;

    float at = top + 7 * s;

    for (int n = 0; n < RAC4_COOP_SEATS; n++) {
        const struct rac4_coop_seat* const seat = &rac4_coop.seats[n];

        if (n == rac4_coop.own || gone(seat)) {
            continue;
        }

        const int down = seat->state == RAC4_COOP_DEAD;
        const float left = l + 7 * s, right = r - 7 * s, name_y = at + 7 * s;
        char number[24], state[64];
        float room = right - left;

        if (seat->health_most > 0) {
            snprintf(
                number,
                sizeof number,
                "%d/%d",
                (int)ceilf(fmaxf(0, seat->health)),
                (int)ceilf(seat->health_most)
            );
            const float taken = 32 * s;

            mp_draw_label(
                v,
                number,
                right - taken / 2,
                name_y,
                taken,
                0.72f * s,
                down ? DIM : OPENRAC_STEEL_TEXT,
                1
            );
            room -= taken + 4 * s;
        }

        mp_draw_words(
            v,
            seat->name,
            left,
            name_y,
            room,
            name_size(v, seat->name, room, 0.85f * s, 0.68f * s),
            down ? DIM : OPENRAC_STEEL_TEXT,
            0
        );

        if (state_text(seat, state)[0] != 0) {
            mp_draw_words(
                v,
                state,
                left,
                at + 18 * s,
                right - left,
                0.78f * s,
                seat->state == RAC4_COOP_RECONNECTING ? ALERT : OPENRAC_STEEL_GREY,
                0
            );
        } else {
            const float share = seat->health_most > 0 ? seat->health / seat->health_most : 0;

            bar(p, left, at + 14 * s, right, at + 22 * s, down ? 0 : share, seat->team);
        }

        at += pitch;
    }
}

/* ---- The line ---- */

/* Writes the names of the seats in `seats` as "A, B". */
static void name_seats(char out[104], unsigned seats) {
    size_t used = 0;

    out[0] = 0;

    for (int n = 0; n < RAC4_COOP_SEATS; n++) {
        if ((seats >> n & 1u) != 0 && !gone(&rac4_coop.seats[n]) && used < 104) {
            used += (size_t)snprintf(
                out + used, 104 - used, "%s%s", used != 0 ? ", " : "", rac4_coop.seats[n].name
            );
        }
    }
}

/* Says the most important thing there is to say; "" for nothing. */
static void say_line(char out[200]) {
    char names[104];
    unsigned held = 0;

    out[0] = 0;

    if (rac4_coop.lost) {
        if (rac4_coop.seconds >= 0) {
            snprintf(names, sizeof names, "%d", rac4_coop.seconds);
            say_1(out, 200, "Connection lost. Coming back... {0} s", names);
        } else {
            snprintf(
                out, 200, "%s", openrac_say("The connection was lost. Trying to come back...")
            );
        }

        return;
    }

    for (int n = 0; n < RAC4_COOP_SEATS; n++) {
        const struct rac4_coop_seat* const seat = &rac4_coop.seats[n];

        if (n == rac4_coop.own || gone(seat)) {
            continue;
        }
        if (seat->state == RAC4_COOP_RECONNECTING) {
            if (seat->seconds >= 0) {
                say_seconds(
                    out, 200, "{0} lost the connection. Waiting {1} s", seat->name, seat->seconds
                );
            } else {
                say_1(out, 200, "{0} lost the connection", seat->name);
            }

            return;
        }
        if (seat->state == RAC4_COOP_PAUSED) {
            say_1(out, 200, "{0} paused the game", seat->name);
            return;
        }

        held |= 1u << n & rac4_coop.waiting;
    }

    if (held != 0) {
        name_seats(names, held);
        say_1(out, 200, "Waiting for {0}", names);
    } else if (now() < g.news_until) {
        snprintf(out, 200, "%s", g.news);
    }
}

/* The box of the game's help texts: glass between two upright brackets. */
static void draw_line(const Page* p) {
    const MpView* const v = p->v;
    const float s = v->scale, y = v->h * 0.80f, most = v->w - 90 * s;
    const float high = 11 * s, thick = 2.6f * s, turn = 7 * s;
    char text[200];

    say_line(text);

    if (text[0] == 0) {
        return;
    }

    const float size = 0.95f * s, wide = fminf(most, wide_as(v, text, size));
    const float middle = v->w * 0.5f;
    const float l = middle - wide / 2 - 15 * s, r = middle + wide / 2 + 15 * s;

    fill(p, l + thick, y - high, r - thick, y + high, HELP_GLASS);

    for (int side = 0; side < 2; side++) {
        const float from = side ? r - thick : l, in = side ? r - turn : l;

        fill(p, from, y - high, from + thick, y + high, HUD_STEEL);
        fill(p, in, y - high - thick, in + turn, y - high, HUD_STEEL);
        fill(p, in, y + high, in + turn, y + high + thick, HUD_STEEL);
    }

    mp_draw_words(v, text, middle, y, most, size, OPENRAC_STEEL_TEXT, 1);
}

/* ---- The question ---- */

static void draw_question(const Page* p) {
    const MpView* const v = p->v;
    const int lost = rac4_coop.ask == RAC4_COOP_ASK_LOST;
    const char* const words[2] = {
        lost ? "The connection did not come back." : "Everyone else has left the game.",
        "Do you want to play on alone?",
    };
    const char* const rows[2] = {"PLAY ON", "LEAVE GAME"};
    const float middle = v->w * 0.5f, high = 146, wide = 300;
    const openrac_steel_box box =
        {middle - wide / 2, v->h * 0.5f - high / 2, middle + wide / 2, v->h * 0.5f + high / 2};
    char said[129];

    if (g.asked != rac4_coop.ask) {
        g.asked = rac4_coop.ask;
        g.row = 0;
        g.answer = RAC4_COOP_NO_ANSWER;
    }
    if (g.answer != RAC4_COOP_NO_ANSWER) {
        return;
    }
    if ((rac4_coop.presses & (RAC4_COOP_PRESS_UP | RAC4_COOP_PRESS_DOWN)) != 0) {
        g.row = (rac4_coop.presses & RAC4_COOP_PRESS_DOWN) != 0;
    }
    if ((rac4_coop.presses & RAC4_COOP_PRESS_CHOOSE) != 0) {
        g.answer = g.row == 0 ? RAC4_COOP_GO_ON : RAC4_COOP_LEAVE;
    }

    rac4_coop.presses = 0;

    /* The steel shows what is behind it: the game goes dark first. */
    fill(p, -p->origin[0] - v->at.side, 0, v->w + v->at.side, v->h, 0x40000000u);
    fill(p, box.left, box.top, box.right, box.bottom, 0x60000000u);
    openrac_steel_message(&p->pen, &box, 24, 8, 1);
    mp_draw_label(
        v,
        mp_draw_say(said, lost ? "CONNECTION LOST" : "COOPERATIVE PLAY"),
        middle,
        box.top + 13,
        wide - 30,
        1.05f,
        OPENRAC_STEEL_TEXT,
        1
    );

    for (int n = 0; n < 2; n++) {
        mp_draw_label(
            v,
            mp_draw_say(said, words[n]),
            middle,
            box.top + 42 + 18 * (float)n,
            wide - 30,
            0.95f,
            OPENRAC_STEEL_TEXT,
            1
        );
    }
    for (int n = 0; n < 2; n++) {
        const float y = box.bottom - 50 + 24 * (float)n;
        const openrac_steel_box row = {middle - 85, y - 10, middle + 85, y + 10};

        if (n == g.row) {
            openrac_steel_selected(&p->pen, &row, 1);
        } else {
            openrac_steel_recess(&p->pen, &row, OPENRAC_STEEL_RECESS, 1);
        }

        mp_draw_label(
            v,
            mp_draw_say(said, rows[n]),
            middle,
            y,
            160,
            1.0f,
            n == g.row ? OPENRAC_STEEL_SELECTED : OPENRAC_STEEL_TEXT,
            1
        );
    }
}

/* ---- All of it ---- */

/* The page of the player's view. `v` stays with the caller, as the page names it. */
static int open_page(Page* p, MpView* v) {
    if (!rac4_hud_page(v)) {
        return 0;
    }

    p->v = v;
    p->origin[0] = v->at.corner_x;
    p->origin[1] = v->at.corner_y;
    p->pen = rac4_steel_pen_at(p->origin, 1.0f);

    return 1;
}

void rac4_coop_draw(int view) {
    MpView v;
    Page p;

    rac4_coop_demo();

    if (!rac4_coop.active) {
        memset(&g, 0, sizeof g);
        return;
    }
    /* Each player has the whole picture: the partners' views are drawn for nobody. */
    if (view != rac4_coop.own) {
        return;
    }

    if (!open_page(&p, &v)) {
        return;
    }

    keep_traces();
    follow();

    const int font = v.game->font_now();

    v.game->font(1);

    if (rac4_coop.ask != RAC4_COOP_ASK_NONE) {
        draw_question(&p);
    } else {
        g.asked = RAC4_COOP_ASK_NONE;
        draw_others(&p);
        draw_line(&p);
    }

    v.game->font(font);
    openrac_ui_room(0);
    clear_traces();
}

void rac4_coop_draw_standing(int first) {
    MpView v;
    Page p;

    /* The last picture is kept: what is drawn over it would pile up. */
    openrac_frame_begin();

    if (first) {
        openrac_frame_snapshot(STANDING_PICTURE);
    } else {
        openrac_frame_picture(
            STANDING_PICTURE, NULL, 0x80808080u, OPENRAC_BLEND_OPAQUE | OPENRAC_PICTURE_WHOLE
        );
    }

    if (rac4_coop.active) {
        keep_traces();

        if (open_page(&p, &v)) {
            const int font = v.game->font_now();

            v.game->font(1);
            draw_line(&p);
            v.game->font(font);
            openrac_ui_room(0);
        }

        clear_traces();
    }

    openrac_frame_end();
}

int rac4_coop_take_answer(void) {
    const int answer = g.answer;

    /* It is given once; the question stays away until another is asked. */
    if (answer == RAC4_COOP_NO_ANSWER || answer < 0) {
        return RAC4_COOP_NO_ANSWER;
    }

    g.answer = -1;

    return answer;
}

float rac4_coop_panel_foot(void) {
    return rac4_coop.active ? g.foot : 0;
}

/* ---- TEST ONLY ---- */

void rac4_coop_demo(void) {
    static const struct rac4_coop_seat SEATS[RAC4_COOP_SEATS] = {
        {1, RAC4_COOP_PLAYING, -1, 0, 10, 10, "Veradictus"},
        {1, RAC4_COOP_PLAYING, -1, 1, 7, 10, "Skrunch"},
        {1, RAC4_COOP_PLAYING, -1, 2, 10, 10, "Małgosia"},
        {1, RAC4_COOP_PLAYING, -1, 3, 3, 10, "xX_Tyhrranoid_Xx"},
    };
    const char* const wanted = openrac_env_string("OPENRAC_RAC4_COOP_DEMO");

    if (wanted == NULL || wanted[0] == 0) {
        return;
    }

    rac4_coop.active = 1;
    memcpy(rac4_coop.seats, SEATS, sizeof SEATS);

    if (strcmp(wanted, "one") == 0 || strcmp(wanted, "two") == 0) {
        rac4_coop.seats[3].here = 0;
        rac4_coop.seats[2].here = strcmp(wanted, "two") == 0;
    } else if (strcmp(wanted, "wait") == 0) {
        rac4_coop.waiting = 0xC;
        rac4_coop.seats[2].state = RAC4_COOP_HELD;
        rac4_coop.seats[3].state = RAC4_COOP_LOADING;
    } else if (strcmp(wanted, "pause") == 0) {
        rac4_coop.seats[1].state = RAC4_COOP_PAUSED;
        rac4_coop.seats[2].state = RAC4_COOP_MENU;
        rac4_coop.seats[3].state = RAC4_COOP_DEAD;
        rac4_coop.seats[3].health = 0;
    } else if (strcmp(wanted, "back") == 0) {
        rac4_coop.seats[1].state = RAC4_COOP_RECONNECTING;
        rac4_coop.seats[1].seconds = 42;
    } else if (strcmp(wanted, "lost") == 0) {
        rac4_coop.lost = 1;
        rac4_coop.seconds = 25;
    } else if (strcmp(wanted, "alone") == 0) {
        rac4_coop.ask = RAC4_COOP_ASK_ALONE;
    } else if (strcmp(wanted, "gone") == 0) {
        rac4_coop.ask = RAC4_COOP_ASK_LOST;
    }
}
