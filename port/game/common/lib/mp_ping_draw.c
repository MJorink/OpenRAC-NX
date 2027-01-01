/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Team markers in the active map's reticle pass. Draw directly with the
 * game's marker and label routines, leaving its fourteen owner slots alone. */
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "mp_pings.h"
#include "mp_text.h"
#include "mpui/words.h"
#include "openrac/game_host.h"
#include "openrac/guest.h"
#include "openrac/mp_badges.h"
#include "ui_state.h"

static float along(const float a[3], const float b[3]) {
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

/* coll_line rejects either endpoint outside the 1024-unit collision cube.
 * A 512-unit ray crosses at most 222 cells, including a diagonal. */
int mp_ping_ray(const PingCamera* c, float end[4]) {
    float length = 512;
    const float norm = along(c->forward, c->forward);
    if (!(norm > 0.98f && norm < 1.02f)) {
        return 0;
    }
    for (int i = 0; i < 3; i++) {
        const float p = c->eye[i], d = c->forward[i];
        if (!(p >= 0 && p < 1024)) {
            return 0;
        }
        if (fabsf(d) > 0.00001f) {
            length = fminf(length, ((d > 0 ? 1023.99f : 0.01f) - p) / d);
        }
    }
    for (int i = 0; i < 3; i++) {
        end[i] = c->eye[i] + c->forward[i] * length;
    }
    end[3] = 1;
    return length > 0.01f;
}

int mp_ping_point(const float position[3], PingPoint* point) {
    for (int i = 0; i < 3; i++) {
        if (!(position[i] >= 0 && position[i] <= 1024)) {
            return 0;
        }
        point->xyz[i] = (uint16_t)(position[i] * PING_SCALE + 0.5f);
    }
    return 1;
}

/* The centred, single-sprite form of the reticles' 0x40-byte marker.
 * The game obtains its texture from the map and calls DrawRotatedSprite. */
typedef struct {
    float point[4], scale;
    uint32_t colour;
    int texture;
    float angle;
    int owner, flags;
    float step;
    int kind;
    float sx, sy, width, height;
} Reticle;

_Static_assert(sizeof(Reticle) == 64, "reticle record size");

/* The text call returns the disc's own string in the active language.
 * Its missing-text sentinel is printable but never a useful caption. */
const char* mp_hud_caption(const MpHud* hud, int id, const char* fallback) {
    const gaddr at = (gaddr)hud->text(id);
    if (!at || at > GUEST_RAM_SIZE - 128 || !GREF(uint8_t, at)) {
        return fallback;
    }
    const char* text = G(at);
    return memchr(text, 0, 128) && strcmp(text, "Paradox ERR") ? text : fallback;
}

typedef struct {
    const MpHud* game;
    const PingStyle* styles;
    float scale;
} PingHud;

/* Direct draw in the active scissor, without consuming a slot in the
 * game's shared reticle queue. The maps supply their own texture lookup. */
void mp_hud_icon(mp_ping_marker draw, int texture, uint32_t colour, float x, float y, float size) {
    GFRAME(record, sizeof(Reticle));
    const Reticle marker =
        {.scale = size / 40.0f,
         .colour = colour,
         .texture = texture,
         .kind = 2,
         .width = 40,
         .height = 40};
    memcpy(G(record), &marker, sizeof marker);
    draw((int)record, x, y);
}

static void icon(const PingHud* hud, int kind, float x, float y, float size, int alpha) {
    const PingStyle* style = &hud->styles[kind];
    mp_hud_icon(
        hud->game->marker,
        style->texture,
        style->rgb | ((uint32_t)alpha << 24),
        x,
        y,
        size * hud->scale
    );
}

/* The player name font. As in the weapon selector, shrink the selected name to 80 pixels,
 * print it in gold and use a two-pixel shadow. */
static void label(const PingHud* hud, int kind, float x, float y, int alpha, int wheel) {
    const PingStyle* style = &hud->styles[kind];
    const char* line = mp_hud_caption(hud->game, style->message, style->fallback);
    GFRAME(text, 128);
    const int n = (int)strlen(line);
    memcpy(G(text), line, (size_t)n + 1);
    const int large = wheel && hud->game->plain_marks;
    const float size = (large ? 1.1f : wheel ? 0.8f : 0.55f) * hud->scale;
    const float width = (float)hud->game->width((int)text, n, size);
    const float max_w = (large ? 150.0f : 80.0f) * hud->scale;
    const float shadow = wheel ? 2 * hud->scale : 1.0f;
    const uint32_t opacity = (uint32_t)alpha << 24;
    hud->game->print(
        x,
        y,
        width > max_w ? size * max_w / width : size,
        size * 1.0769231f,
        (int)((wheel ? 0x66CCFFu : style->rgb) | opacity),
        (int)text,
        n,
        1,
        1,
        opacity,
        shadow,
        shadow
    );
}

/* What to press, at a size that reads well: a long line goes on two at the space nearest its middle.
 * The letters shrink only when a line is still wider than the place beside the hero. */
static void hint(const PingHud* hud, char* words, float x, float y) {
    const float s = hud->scale, size = 0.95f * s, most = 200 * s;
    const int all = (int)strlen(words);
    int cut = all, begin = 0;

    GFRAME(text, 128);

    for (int i = 0; i < all; i++) {
        if (words[i] == ' ' && abs(2 * i - all) < abs(2 * cut - all)) {
            cut = i;
        }
    }

    for (int row = 0; row < 2 && begin < all; row++) {
        const int n = (row ? all : cut) - begin;

        memcpy(G(text), words + begin, (size_t)n);
        GREF(char, text + (gaddr)n) = 0;

        const float width = (float)hud->game->width((int)text, n, size);

        hud->game->print(
            x,
            y + (float)row * 17 * s,
            width > most ? size * most / width : size,
            size,
            (int)0x80FFFFFFu,
            (int)text,
            n,
            1,
            1,
            0x80000000u,
            2 * s,
            2 * s
        );
        begin = cut + 1;
    }
}

/* The four-way quick-select draw centres the 30-pixel
 * sprites on (129, 208), 43 pixels apart from the centre. Keep its left
 * anchor so the player can still aim. The caption sits at y = 285. */
static void wheel(const PingHud* hud, const PingCamera* camera, int selection, int64_t now) {
    static const int offsets[4][2] = {{0, -1}, {1, 0}, {0, 1}, {-1, 0}};
    const float s = hud->scale;
    /* In a low view it would lie on Deadlocked's list of weapons: there it stands right of that. */
    const float aside = hud->game->plain_marks && camera->height < 300 ? 48 : 0;
    const float cx = 129 * s - camera->side + aside, cy = camera->height / 2 - 16 * s;
    for (int i = 0; i < 4; ++i) {
        const float x = cx + offsets[i][0] * 43 * s, y = cy + offsets[i][1] * 43 * s;
        const PingStyle* style = &hud->styles[i];
        const int focused = selection == i;
        const uint32_t colour =
            focused ? (((now / 267) & 1) ? 0x80FFFFFFu : 0x706EC8FFu) : style->rgb | 0x40000000u;
        mp_hud_icon(hud->game->marker, style->texture, 0x50000000u, x + 2 * s, y + 2 * s, 30 * s);
        mp_hud_icon(hud->game->marker, style->texture, colour, x, y, 30 * s);
    }
    label(hud, selection, cx, cy + 77 * s, 128, 1);
    const char* prompt = openrac_online.input == 5   ? "Swipe and release"
                         : openrac_online.input == 4 ? "Arrows then release"
                                                     : "Right stick then release";
    GFRAME(text, 128);
    mp_text_hud((char*)G(text), 128, openrac_say(prompt), openrac_online.hud.glyphs);

    if (hud->game->plain_marks) {
        hint(hud, G(text), cx, cy + 97 * s);
        return;
    }

    const int n = (int)strlen((const char*)G(text));
    const float size = .59f * s;
    const float width = (float)hud->game->width((int)text, n, size);
    const float sx = width > 168 * s ? size * 168 * s / width : size;
    hud->game
        ->print(cx, cy + 95 * s, sx, size, (int)0x8066CCFFu, (int)text, n, 1, 1, 0x80000000u, 1, 1);
}

/* Project against this player's optical axis. Behind the eye, keep the
 * bearing instead of mirroring it. An exactly rearward point goes below. */
static int project(const PingCamera* c, PingPoint point, float margin, float* x, float* y) {
    float delta[3];
    for (int i = 0; i < 3; i++) {
        delta[i] = point.xyz[i] / (float)PING_SCALE - c->eye[i];
    }
    const float depth = along(c->forward, delta);
    const float half_w = c->width / 2, half_h = c->height / 2;
    const float dx = -along(c->left, delta) * half_w / c->tx;
    float dy = -along(c->up, delta) * half_h / c->ty;
    if (depth <= 0 && fabsf(dx) + fabsf(dy) < 0.001f) {
        dy = 1;
    }
    const float edge = fmaxf(fabsf(dx) / (half_w + c->out - margin), fabsf(dy) / (half_h - margin));
    const float divisor = fmaxf(fmaxf(depth, edge), 0.00001f);
    *x = half_w + dx / divisor;
    *y = half_h + dy / divisor;
    return depth <= edge;
}

void mp_ping_draw(
    const PingCamera* camera,
    const PingMarker* markers,
    int64_t now,
    int selection,
    int touch,
    const PingStyle styles[PING_KINDS],
    const MpHud* game
) {
    const float w = camera->width, h = camera->height;
    const PingHud hud = {game, styles, camera->split ? 0.75f : 1.0f};
    int labels = 0, saved = 0;

    openrac_ui_room(camera->out);

    /* Hiding markers leaves the ping wheel and touch control available. */
    const int count = openrac_game_option("game_ping_markers", 1) ? PING_SLOTS * PING_LIMIT : 0;
    for (int i = 0; i < count; i++) {
        const PingMarker* m = markers + i;
        if (!m->id || m->expires <= now) {
            continue;
        }
        const int64_t left = m->expires - now;
        const int alpha = left >= 750 ? 128 : (int)(left * 128 / 750);
        float x, y;
        const int edge = project(camera, m->point, 16 * hud.scale, &x, &y);
        icon(&hud, m->kind, x, y, edge ? 21 : 28, alpha);
        const struct openrac_online_seat* seat = &openrac_online.seats[i / PING_LIMIT];
        if (!game->plain_marks && seat->session && seat->session == m->session
            && (unsigned)seat->team < MPUI_TEAMS) {
            const float offset = (x < w / 2 ? 17 : -17) * hud.scale;
            /* Games can share a badge shape while using different team colours. */
            const unsigned colour =
                game->team ? (unsigned)game->team(seat->team) : mpui_team_ink(seat->team);
            const unsigned ink = (colour & 0xFFFFFFu) | ((unsigned)alpha << 24);
            openrac_mp_badge(
                mpui_team_badge(seat->team),
                camera->corner_x + x + offset,
                camera->corner_y + y,
                13 * hud.scale,
                ink
            );
        }
        if (!edge && !selection && left > PING_LIFE_MS - 2000) {
            if (!labels++) {
                saved = game->font_now();
                game->font(1);
            }
            x = fminf(w + camera->out - 46 * hud.scale, fmaxf(46 * hud.scale - camera->out, x));
            label(&hud, m->kind, x, y + (y < 40 ? 16 : -26) * hud.scale, alpha, 0);
        }
    }
    if (touch) {
        icon(&hud, 0, w * 0.32f, h * 0.09f, 36, 112);
    }
    if (selection > 0 && selection <= 4) {
        if (!labels++) {
            saved = game->font_now();
            game->font(1);
        }
        wheel(&hud, camera, selection - 1, now);
    }
    if (labels) {
        game->font(saved);
    }
    openrac_ui_room(0);
}
