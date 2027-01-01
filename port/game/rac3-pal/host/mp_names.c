/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The names over the other players' heads in a room wider than eight.
 *
 * Game: func_L39_00635270 names every player within 35 units and in sight, in the order of their
 * slots and all in one size. With eight they seldom meet; with 24 they lie on top of each other.
 *
 * Here: the game's function still draws them, with its font and colours. While it runs, a player
 * whose name would cover a nearer one stands a little higher, or is taken out of the table it
 * reads. Both are put back before anything else runs. In a room of eight only the room beside a wide
 * picture is new. */
#include "mp_names.h"

#include <math.h>
#include <rac3_version.h>
#include <string.h>

#include "../../common/lib/ui_state.h"
#include "mp_ping.h"
#include "mp_wide.h"

#define HERO_POSITION 0x0A0u
#define HERO_AIM 0x122Cu      /* the moby the free aim is on */
#define HERO_AIM_SURE 0x1250u /* how sure it is, over 0.7 */
#define HERO_LOCK 0x24E8u     /* the moby the lock is on */
#define HERO_VIEW 0x24C9u     /* a byte: the local view that is this hero's */
#define HERO_MOBY 0x2524u
#define MOBY_UP 0x0E0u
#define NAME_ABOVE 1.75f             /* the game's distance from the hero to the name */
#define NAME_RANGE 35.0f             /* and the farthest it names */
#define NAME_LETTER 8.0f             /* the width of a letter in the view's pixels */
#define NAME_LINE 14.0f              /* a line's height */
#define NAME_STEP (NAME_LINE + 0.5f) /* over another name, clear of it */
#define NAME_UP (NAME_LINE * 2.5f)
#define NAME_KEPT 0.85f /* a name on screen gives way only to one this much nearer */
#define NAME_SLACK 5.0f /* and may cover another by this much, so names do not flicker */

/* Nonzero if name `a`, raised by `up`, would cover the placed name `b`. */
static int covers(const MpName* a, float up, const MpName* b) {
    const float slack = a->shown && b->shown ? NAME_SLACK : 0.0f;

    return fabsf(a->x - b->x) < a->half + b->half - slack
           && fabsf(a->y - up - (b->y - b->up)) < NAME_LINE - slack / 2;
}

void mp_names_place(MpName* names, int count) {
    float rank[MP_NAMES_MAX];

    int placed[MP_NAMES_MAX], n = 0;

    if (count > MP_NAMES_MAX) {
        count = MP_NAMES_MAX;
    }

    for (int i = 0; i < count; i++) {
        rank[i] = names[i].aimed ? -1.0f : names[i].depth * (names[i].shown ? NAME_KEPT : 1.0f);
    }

    for (int turn = 0; turn < count; turn++) {
        int next = -1;
        float up = 0.0f;

        for (int i = 0; i < count; i++) {
            if (rank[i] < INFINITY && (next < 0 || rank[i] < rank[next])) {
                next = i;
            }
        }

        if (next < 0) {
            return;
        }

        for (int k = 0; k < n && up <= NAME_UP; k++) {
            const MpName* other = &names[placed[k]];

            /* Over that one, and then checked against all the names there again. */
            if (covers(&names[next], up, other)) {
                up = names[next].y - (other->y - other->up) + NAME_STEP;
                k = -1;
            }
        }

        rank[next] = INFINITY;
        names[next].shown = up <= NAME_UP;
        names[next].up = up <= NAME_UP ? up : 0.0f;

        if (names[next].shown) {
            placed[n++] = next;
        }
    }
}

/* The name's place in the view, 0 if the game would not draw it there. */
static int project(const PingCamera* c, gaddr hero, const uint8_t* name, MpName* out) {
    const gaddr moby = GREF(gaddr, hero + HERO_MOBY);
    float at[3] = {0}, up = 0.0f, depth = 0.0f, left = 0.0f, rise = 0.0f, far = 0.0f;

    if (!rac3_mp_wide_readable(moby, 0x100u)) {
        return 0;
    }

    for (int i = 0; i < 3; i++) {
        const float u = GREF(float, moby + MOBY_UP + 4u * (uint32_t)i);

        up += u * u;
    }

    for (int i = 0; i < 3 && up > 0.0f; i++) {
        at[i] = GREF(float, hero + HERO_POSITION + 4u * (uint32_t)i) - c->eye[i]
                + GREF(float, moby + MOBY_UP + 4u * (uint32_t)i) * NAME_ABOVE / sqrtf(up);
        depth += at[i] * c->forward[i];
        left += at[i] * c->left[i];
        rise += at[i] * c->up[i];
        far += at[i] * at[i];
    }

    if (!(depth > 0.5f * sqrtf(far)) || far > NAME_RANGE * NAME_RANGE || !(c->tx > 0.0f)
        || !(c->ty > 0.0f)) {
        return 0;
    }

    out->x = c->width / 2 * (1.0f - left / (depth * c->tx));
    out->y = c->height / 2 * (1.0f - rise / (depth * c->ty));
    out->half = NAME_LETTER / 2 * (float)strnlen((const char*)name, 16);
    out->depth = depth;

    return 1;
}

/* The game's names. Near a wide picture's sides they may go on past the 4:3 one's. */
static void draw_names(gaddr moby, const PingCamera* camera, void (*game)(gaddr)) {
    openrac_ui_room(camera->out);
    game(moby);
    openrac_ui_room(0);
}

void mp_names_draw(gaddr moby, void (*game)(gaddr)) {
    static uint8_t shown[2][MP_NAMES_MAX];
    const int slots = rac3_mp_wide_slots();
    PingCamera camera;
    gaddr viewer = 0;

    for (int i = 0; i < slots; i++) {
        const gaddr hero = rac3_mp_wide_player(i);

        if (hero != 0 && GREF(gaddr, hero + HERO_MOBY) == moby) {
            viewer = hero;
        }
    }

    if (viewer == 0 || !mp_ping_camera(&camera)) {
        game(moby);
        return;
    }

    if (slots <= 8) {
        draw_names(moby, &camera, game);
        return;
    }

    const int view = GREF(uint8_t, viewer + HERO_VIEW) & 1;
    const gaddr lock = GREF(gaddr, viewer + HERO_LOCK);
    const int sure = GREF(float, viewer + HERO_AIM_SURE) > 0.7f;
    const gaddr aim = sure ? GREF(gaddr, viewer + HERO_AIM) : 0;
    MpName names[MP_NAMES_MAX];

    int slot[MP_NAMES_MAX], count = 0;
    gaddr heroes[MP_NAMES_MAX];

    float before[MP_NAMES_MAX][3];

    for (int i = 0; i < slots && i < MP_NAMES_MAX; i++) {
        const gaddr hero = rac3_mp_wide_player(i), name = rac3_mp_wide_settings(0, i);

        if (!rac3_mp_wide_readable(hero, 0x254Cu) || !rac3_mp_wide_readable(name, 16)
            || hero == viewer || !rac3_mp_wide_in_sight(view, i)
            || !project(&camera, hero, G(name), &names[count])) {
            shown[view][i] = 0;
            continue;
        }

        const gaddr body = GREF(gaddr, hero + HERO_MOBY);

        names[count].aimed = body == lock || body == aim;
        names[count].shown = shown[view][i];
        heroes[count] = hero;
        memcpy(before[count], G(hero + HERO_POSITION), sizeof before[count]);
        slot[count++] = i;
    }

    mp_names_place(names, count);

    for (int i = 0; i < count; i++) {
        shown[view][slot[i]] = (uint8_t)names[i].shown;

        if (!names[i].shown) {
            rac3_mp_wide_set_player(slot[i], 0);
            continue;
        }

        const float lift = names[i].up * 2 / camera.height * names[i].depth * camera.ty;

        for (int k = 0; k < 3; k++) {
            GREF(float, heroes[i] + HERO_POSITION + 4u * (uint32_t)k) += camera.up[k] * lift;
        }
    }

    draw_names(moby, &camera, game);

    for (int i = 0; i < count; i++) {
        memcpy(G(heroes[i] + HERO_POSITION), before[i], sizeof before[i]);
        rac3_mp_wide_set_player(slot[i], heroes[i]);
    }
}
