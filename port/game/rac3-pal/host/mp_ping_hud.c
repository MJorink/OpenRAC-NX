/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Team markers in the active map's reticle pass. Draw directly with the
 * game's marker and label routines, leaving its fourteen owner slots alone. */
#include <math.h>
#include <rac3_version.h>
#include <stdlib.h>
#include <string.h>

#include "mp_hud_panel.h"
#include "mp_ping.h"
#include "mp_teams.h"
#include "mp_wide.h"
#include "openrac/ee.h"
#include "openrac/game_host.h"
#include "openrac/guest.h"
#include "openrac/mp_badges.h"
#include "rac3_screen.h"
#include "split_view.h"
#include "ui_adapter.h"

/* The height of the game's own view of two players, which its HUD keeps. */
#define SPLIT_HUD_HEIGHT 224.0f

#define PING_HIT RAC3_LADDR(39, 0x0025F740u)
#define PING_MOBYS RAC3_LADDR(39, 0x0024BF5Cu)
#define PING_ROWS RAC3_LADDR(39, 0x0024DE20u)
#define PING_VIEW RAC3_LADDR(39, 0x0025D6C0u)

/* Location, Enemies, Help and Items are short disc captions. Only the
 * presentation changes. Keep the original four ids and target textures. */
const PingStyle rac3_ping_styles[PING_KINDS] = {
    {0x26, 0x66CCFF, 0x10FC, "Go here"},
    {0x21, 0x0F0FFF, 0x0117, "Enemy here"},
    {0x24, 0xFF0000, 0x0106, "Need help"},
    {0x23, 0x0FFF0F, 0x0105, "Item here"},
};

static float dot(const float a[3], const float b[3]) {
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

static int unit(const float v[3]) {
    const float norm = dot(v, v);

    return norm > 0.98f && norm < 1.02f;
}

/* Even a dead player and a spectator have a scissor. Chat needs neither
 * the ray nor a valid aim, hero, team or ping capability. */
int mp_hud_size(float* w, float* h) {
    Rac3SplitCanvas split;

    /* A split-screen view's 2D has a canvas of its own (split_view.h). */
    if (rac3_split_canvas(&split)) {
        *w = split.width;
        *h = split.height;
        return 1;
    }

    const gaddr view = OPENRAC_LDATA(39, PING_VIEW);

    if (!view || view > GUEST_RAM_SIZE - 0x250u) {
        return 0;
    }

    const gaddr frame = rac3_ui_frame();
    const int width = GREF(int16_t, frame + 0x150), height = GREF(int16_t, frame + 0x152);

    *w = (float)GREF(int, view + 0x244) - (float)GREF(int, view + 0x240) + 1;
    *h = (float)GREF(int, view + 0x24C) - (float)GREF(int, view + 0x248) + 1;

    if (*w < 128 || *w > width || width > 1024 || *h < 96 || *h > height || height > 1024) {
        return 0;
    }

    return 1;
}

float mp_hud_side(float width) {
    Rac3SplitCanvas split;

    /* A split-screen view goes on past its canvas on both sides. */
    if (rac3_split_canvas(&split)) {
        return split.side;
    }

    return width == 512 ? (float)openrac_game_hud_side() : 0;
}

/* The team flag belongs to the current map's settings, as in mp_score_read. */
static int team_hud(void) {
    if (!openrac_online.active || !openrac_online.match || !openrac_online.hud.visible) {
        return 0;
    }

    const gaddr gs = GREF(gaddr, RAC3_MADDR(0x00241640u));

    return rac3_mp_wide_readable(gs, 0x19Eu) && GREF(uint8_t, gs + 0x19Du);
}

/* The current GUI page's table, as in frontbin func_003E66A0. Only read visible elements. */
uint32_t mp_hud_element(uint32_t page, uint32_t id) {
    const unsigned count = 0x400;
    const gaddr table = 0x1CCu;

    if (!page || page > GUEST_RAM_SIZE - table - count * 8u || (page & 3u)) {
        return 0;
    }

    for (unsigned n = 0; n < count; ++n) {
        const unsigned place = (id + (id % (count - 1) + 1) * n) % count;
        const gaddr entry = page + table + 8 * place;
        const gaddr item = GREF(gaddr, entry + 4);

        if (!item) {
            break;
        }

        if (GREF(uint32_t, entry) == id) {
            /* func_003EDC80 skips elements without the visible flag. */
            if (item > GUEST_RAM_SIZE - 0x54u || (item & 3u) || !(GREF(uint32_t, item + 12) & 1u)) {
                return 0;
            }

            return item;
        }
    }

    return 0;
}

/* Returns the number of colours the active map can read, including the disc's eight. */
static int map_colours(void) {
    return rac3_team_count(kRac3Deathmatch, rac3_mp_wide_slots());
}

/* Matches the map's palette regardless of the current fade. */
static int team_tint(const MpHud* hud, int team, uint32_t ink) {
    return (ink >> 24) && (unsigned)team < (unsigned)map_colours()
           && !(((uint32_t)hud->team(team) ^ ink) & 0xFFFFFFu);
}

void mp_hud_radar(int local, const MpHud* hud) {
    float w, h;

    if ((unsigned)local >= 2 || !team_hud() || !mp_hud_size(&w, &h)) {
        return;
    }

    const gaddr page = mp_panel_page(local);

    if (!page) {
        return;
    }

    const int colours = map_colours();
    uint32_t palette[kRac3MaxTeams];
    int ready = 0;
    Rac3SplitCanvas split;
    const int views = rac3_split_canvas(&split) ? 2 : 1;
    const float size = views == 2 ? 11 : 15;

    float corner_x, corner_y;
    rac3_ui_view_corner(&corner_x, &corner_y);
    /* The radar goes out to the right with the rest of the HUD (hud.c). */
    const float side = mp_hud_side(w);

    /* RADAR_LABEL in mp_wide.c advances once for each visible direction, not for every slot. */
    for (unsigned id = 0x30004u; id <= 0x3000Bu; ++id) {
        const gaddr item = mp_hud_element(page, id);

        if (!item) {
            continue;
        }
        /* func_003EDB68 uses fractions of the local view. Keep the arrow tip clear. */
        const float x = GREF(float, item + 0x10u) * w;
        float y = GREF(float, item + 0x14u) * h;

        /* In a split screen the HUD is as high as the game's own view, at the view's bottom. */
        if (views == 2) {
            y = h - (1 - GREF(float, item + 0x14u)) * SPLIT_HUD_HEIGHT;
        }

        if (!(x >= 0 && x <= w && y >= 0 && y <= h)) {
            continue;
        }

        /* Fetch the palette once per view, only when a direction is on screen. */
        if (!ready) {
            for (int i = 0; i < colours; ++i) {
                palette[i] = (uint32_t)hud->team(i) & 0xFFFFFFu;
            }

            ready = 1;
        }
        /* The first sprite corner (func_003EF288) or the model tint (func_003EFF18). */
        const uint32_t sprite = GREF(uint32_t, item + 0x38u);
        const uint32_t model = GREF(uint32_t, item + 0x50u);

        for (int team = 0; team < colours; ++team) {
            const uint32_t ink = (sprite & 0xFFFFFFu) == palette[team] ? sprite : model;

            if ((ink >> 24) && (ink & 0xFFFFFFu) == palette[team]) {
                const float bx = fminf(w - size, fmaxf(size, x + (x < w / 2 ? size : -size)));
                const float by = fminf(h - size, fmaxf(size, y));

                openrac_mp_badge(
                    mpui_team_badge(team), corner_x + bx + side, corner_y + by, size, ink
                );
                break;
            }
        }
    }
}

/* Names are sixteen-byte fields in the map settings. A matching tint disambiguates namesakes. */
static int printed_team(const MpHud* hud, gaddr text, int length, uint32_t ink) {
    const int slots = rac3_mp_wide_slots();

    for (int slot = 0; slot < slots && slot < PING_SLOTS; ++slot) {
        const gaddr name = rac3_mp_wide_settings(0, slot);

        if (!rac3_mp_wide_readable(name, 16) || strnlen(G(name), 16) != (size_t)length
            || memcmp(G(name), G(text), (size_t)length)) {
            continue;
        }

        const gaddr hero = rac3_mp_wide_player(slot);

        if (rac3_mp_wide_readable(hero, 0x254Cu) && !(hero & 3u)) {
            const int team = GREF(int, hero + 0x2548u);

            if (team_tint(hud, team, ink)) {
                return team;
            }
        }
    }

    return -1;
}

void mp_hud_name(
    const MpHud* hud,
    float x,
    float y,
    float scale,
    uint32_t ink,
    uint32_t text,
    int length,
    int align
) {
    float w, h;

    /* The game also prints a copy of the name from a local buffer. */
    const int on_stack = text >= GUEST_STACK_BOTTOM && text <= GUEST_STACK_TOP - 17;

    if (!team_hud() || (!on_stack && !rac3_mp_wide_readable(text, 17)) || !(ink >> 24)
        || !(scale > 0 && scale <= 4) || (unsigned)align > 8 || !mp_hud_size(&w, &h)) {
        return;
    }

    Rac3SplitCanvas split;
    const int views = rac3_split_canvas(&split) ? 2 : 1;
    const int local = views == 2 ? split.player : 0;

    float corner_x, corner_y;
    rac3_ui_view_corner(&corner_x, &corner_y);
    const struct openrac_match_hud* overlay = &openrac_online.hud;

    if (overlay->editor[local].open || overlay->scores[local]
        || openrac_online.ping.selection[local]) {
        return;
    }

    const int n = (int)strnlen(G(text), length >= 0 && length <= 16 ? (size_t)length : 17);

    if (!n || n > 16) {
        return;
    }

    const int team = printed_team(hud, text, n, ink);

    if (team < 0) {
        return;
    }
    /* FontPrint (func_0038E7E8) has three columns of alignment for each vertical anchor. */
    const float width = (float)hud->width((int)text, n, scale);
    const float size = views == 2 ? 11 : 15;
    const float left = x - (align % 3) * width * 0.5f;
    const float cy = y + (1 - align / 3) * size * 0.5f;
    const float cx = left >= size ? left - size * 0.5f : left + width + size * 0.5f;
    /* A line of the HUD may stand out beside a split-screen view's canvas. */
    const float out = views == 2 ? split.side : 0, below = views == 2 ? split.down : 0;

    if (width > 0 && cx >= size / 2 - out && cx <= w - size / 2 + out && cy >= size / 2
        && cy <= h - size / 2 + below) {
        openrac_mp_badge(mpui_team_badge(team), corner_x + cx, corner_y + cy, size, ink);
    }
}

/* BuildViewMatrices and func_L39_005872D8 leave the eye, camera rows and
 * lens read by profile.cpp. The next local view will replace all three. */
int mp_ping_camera(PingCamera* c) {
    const gaddr rows = OPENRAC_LDATA(39, PING_ROWS);
    const gaddr view = OPENRAC_LDATA(39, PING_VIEW);

    if (rows < 0x20u || rows > GUEST_RAM_SIZE - 0x30u || !view || view > GUEST_RAM_SIZE - 0x250u) {
        return 0;
    }

    memcpy(c->eye, G(rows - 0x20u), sizeof c->eye);

    for (int i = 0; i < 3; i++) {
        if (!(c->eye[i] >= 0 && c->eye[i] < 1024)) {
            return 0;
        }

        c->forward[i] = GREF(float, rows + 4u * i);
        c->left[i] = GREF(float, rows + 0x10u + 4u * i);
        c->up[i] = GREF(float, rows + 0x20u + 4u * i);
    }

    rac3_ui_view_corner(&c->corner_x, &c->corner_y);

    if (!mp_hud_size(&c->width, &c->height)) {
        return 0;
    }

    const gaddr frame = rac3_ui_frame();
    const int width = GREF(int16_t, frame + 0x150), height = GREF(int16_t, frame + 0x152);

    /* As in split_views.cpp's view_camera, a split view keeps the vertical
     * tangent. Its horizontal angle follows the view's share of the picture.
     * Widescreen exposes more native pixels either side of the 4:3 centre. */
    c->ty = GREF(float, view + 0xB4);
    Rac3SplitCanvas split;

    c->split = rac3_split_canvas(&split);

    if (c->split) {
        float left, right;
        rac3_view_sides(&left, &right);
        /* The angle across the canvas alone, of a view that goes on beside it. */
        c->tx = c->ty * (4.0f / 3.0f) * (c->width / width)
                / ((c->height / 2 + split.down) * 2 / height);
        c->out = (right - left) / split.scale / 2 - c->width / 2;
    } else if (c->height != height || c->width != width) {
        c->tx = c->ty * (4.0f / 3.0f) * (c->width / width) / (c->height / height);
    } else {
        const float opened = openrac_game_view_opened();

        c->tx = GREF(float, view + 0xB0) * opened;
        c->ty *= opened;
    }

    c->side = mp_hud_side(c->width);

    if (!c->split) {
        c->out = c->side;
    }

    return unit(c->forward) && unit(c->left) && unit(c->up) && c->tx > 0.01f && c->tx < 20
           && c->ty > 0.01f && c->ty < 20;
}

/* The query is the active map's (mp_maps.h). As in func_L39_00635270, no damage record is supplied, so
 * there is no contact publication or write to the moby's damage index. */
int mp_ping_trace(const PingCamera* camera, rac3_coll_line_fn line, int skip, PingPoint* point) {
    const gaddr hit = OPENRAC_LDATA(39, PING_HIT);
    const gaddr pool = OPENRAC_LDATA(39, PING_MOBYS);
    if (!hit || !pool || pool > GUEST_RAM_SIZE - 12) {
        return 0;
    }
    /* The pool's end is its last moby. */
    const gaddr first = GREF(gaddr, pool), last = GREF(gaddr, pool + 8);
    if (!first || first > last || (last - first) % 256) {
        return 0;
    }
    const PingLook look = {line, hit, first, (last - first) / 256 + 1, 0};
    return mp_ping_look(camera, &look, skip, point);
}
