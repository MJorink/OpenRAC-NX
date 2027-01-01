/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Deadlocked: the mods' calls that go through the game's own routines (openrac_api's moby_hide,
 * moby_spawn, moby_hit, the sounds, hero_hurt, hero_place, the camera and weapon_record), beside
 * what play.c reads and writes itself. Ratchet & Clank's (rac1/host/play.c, hero_place.c) and Going
 * Commando's (rac2/host/play.c, weapon_shots.c) are the same calls.
 *
 * What differs: a sound is a handle (the voice's index and a running number, func_004DFEC8) and not
 * the voice's index alone, so a handle whose voice went to another sound finds nothing; the hero
 * takes a hit through hero_take_damage, which scales it by the difficulty; and his shakes are three
 * records of his camera (+0x20, +0x30, +0x40: up, forward and a roll, func_0043C838). */
#include "mod_calls.h"

#include <math.h>
#include <string.h>

#include "game/common/lib/ee_number.h"
#include "game/common/lib/hero_place.h"
#include "openrac/ps2float.h"
#include "rac4_game.h"

int func_00441088(gaddr from, gaddr to, int what, gaddr skip, int extra); /* coll_test_line */
int func_00445488(void);                             /* the surface the last line hit */
gaddr func_00453EB0(short handle);                   /* sound_from_handle */
gaddr func_0046B930(int oclass, int pvar_size);      /* moby_spawn */
void func_0046BDD0(gaddr moby);                      /* moby_delete */
void func_00474488(gaddr victim, gaddr record);      /* moby_damage_queue */
void func_004E1AE8(int handle);                      /* sound_stop_handle */
int func_004E1F90(int sound, int flags, gaddr moby); /* sound_play_moby */
void func_005127A8(gaddr hero, float amount);        /* hero_take_damage */
gaddr func_00548D28(int item, int variant);          /* weapon_def_get */
void func_0051FDC0(
    gaddr hero,
    gaddr position,
    gaddr rotation,
    int state,
    int reset_camera,
    int clear_pad,
    int extra,
    int drop
); /* hero_teleport */

enum {
    MOBY_POS = 0x10,
    MOBY_STATE = 0x20,
    MOBY_CLASS_DATA = 0x24, /* 0: the level has not the class */
    MOBY_UPDATE_DIST = 0x30,
    MOBY_DRAWN = 0x31,
    MOBY_DRAW_DIST = 0x32,
    MOBY_FLAGS = 0x34,
    MOBY_ROT = 0xF0
};

#define FLAG_HIDDEN 0x1u

/* A sound's voice: +0x10 its state (0 none), +0x1C the moby it plays on. */
#define VOICE_STATE 0x10u
#define VOICE_OWNER 0x1Cu
#define SOUND_LOOPED 4

/* The hero's six item slots (HERO_SLOTS): the item's moby and its number. */
#define SLOT_COUNT 6
#define SLOT_BYTES 0x50u
#define SLOT_ITEM 0x28u
/* A short above 0 while nothing hurts him; it counts down. */
#define HERO_SAFE 0x420u

/* The world's camera: its place and its forward, left and up rows. */
#define CAMERA_EYE 0x00229BC0u
#define CAMERA_ROWS 0x00229BE0u
/* A shake's record in the hero's camera (+0x2EFC): its strength, its count of ticks and the length
 * the game works out from that. */
#define HERO_CAMERA 0x2EFCu
#define CAMERA_SHAKES 0x20u
#define SHAKE_BYTES 0x10u
#define SHAKE_TIMER 8u
#define SHAKE_LENGTH 12u
#define SHAKE_FRAMES_MAX 600

/* The point the last line hit. */
#define LINE_POINT 0x00239760u
#define LINE_GROUND 2 /* what the hero's ground lines test */

#define WEAPONS 20

/* Room in the game's memory for the vectors its calls read: four of sixteen bytes. */
static gaddr vectors(void) {
    static gaddr room;

    /* Taken on first use and kept. */
    if (room == 0) {
        room = openrac_guest_static(64);
    }

    return room;
}

/* Writes the vector `v` at `at`, its fourth 1. */
static void put_vector(gaddr at, const float v[3]) {
    memcpy(G(at), v, 12);
    GREF(float, at + 12u) = 1.0f;
}

/* Returns nonzero for a live moby of the table. */
static int live(gaddr moby) {
    return rac4_slot_of(moby) >= 0 && GREF(uint8_t, moby + MOBY_STATE) < 0x80;
}

/* ---- Mobys ---- */

/* A moby hidden as the game hides one, or shown again: only that flag changes. */
void rac4_mod_moby_hide(gaddr moby, int hidden) {
    /* A moby outside the table, dead or free, is left alone. */
    if (!live(moby)) {
        return;
    }

    const uint16_t flags = GREF(uint16_t, moby + MOBY_FLAGS);

    GREF(uint16_t, moby + MOBY_FLAGS) =
        (uint16_t)(hidden ? flags | FLAG_HIDDEN : flags & ~FLAG_HIDDEN);
}

/* The class in the moby's own field, for one outside the table too. */
int32_t rac4_mod_moby_class_at(gaddr moby) {
    /* Outside a level, or an address that holds no moby. */
    if (!rac4_in_level() || moby == 0 || moby > openrac_guest_ram_size - 0x100u) {
        return -1;
    }

    return GREF(int16_t, moby + MOBY_OCLASS);
}

/* A moby of a class the level has, where the hero stands until the mod poses it. moby_spawn leaves
 * the distances it is updated and drawn within at 0, never in range: it gets the spawners' own. */
int32_t rac4_mod_moby_spawn(int32_t oclass) {
    /* The place to start from is the hero's. */
    if (oclass < 0 || oclass > 0x7FFF || rac4_hero_moby() == 0) {
        return -1;
    }

    const gaddr m = func_0046B930(oclass, 0);

    /* The pool had no free moby. */
    if (m == 0) {
        return -1;
    }

    /* A class the level has not: the moby is given back. */
    if (GREF(gaddr, m + MOBY_CLASS_DATA) == 0) {
        func_0046BDD0(m);
        return -1;
    }

    GREF(uint8_t, m + MOBY_UPDATE_DIST) = 0xFF;
    GREF(uint8_t, m + MOBY_DRAWN) = 1;
    GREF(int16_t, m + MOBY_DRAW_DIST) = 0xFF;
    memcpy(G(m + MOBY_POS), G(rac4_hero_moby() + MOBY_POS), 16);

    return rac4_slot_of(m);
}

/* A sound of the moby's class on it: its handle, or -1. */
int rac4_mod_moby_sound_play(gaddr moby, int sound, int loop) {
    /* sound_play_moby checks the class and the count of its sounds, but not a number below 0. */
    if (!live(moby) || sound < 0) {
        return -1;
    }

    return func_004E1F90(sound, loop ? SOUND_LOOPED : 0, moby);
}

/* A handle's voice stopped, if it still plays on `moby`. */
void rac4_mod_moby_sound_stop(gaddr moby, int voice) {
    /* No moby, or no handle: a handle is a short from 0. */
    if (moby == 0 || !rac4_in_level() || voice < 0 || voice > 0xFFFF) {
        return;
    }

    const gaddr playing = func_00453EB0((short)voice);

    /* The game's own test before it stops a moby's sound (func_L00_00591608). */
    if (playing != 0 && GREF(gaddr, playing + VOICE_OWNER) == moby
        && GREF(uint8_t, playing + VOICE_STATE) != 0) {
        func_004E1AE8(voice);
    }
}

/* A hit queued for `victim`, as the game's weapons queue theirs: the way it pushes, the attacker,
 * the mask and the damage. */
void rac4_mod_post_hit(
    gaddr victim,
    gaddr attacker,
    uint32_t mask,
    float damage,
    const float position[3],
    const float velocity[3]
) {
    static gaddr record;

    /* No one to hit. */
    if (!live(victim)) {
        return;
    }

    /* The record's room is taken once: the game copies it. */
    if (record == 0) {
        record = openrac_guest_static(0x40);
    }

    /* The push is a unit vector: the hit's own motion, else from where it came to the victim. */
    float push[3] = {velocity[0], velocity[1], velocity[2]};

    /* A hit with no motion of its own. */
    if (push[0] * push[0] + push[1] * push[1] + push[2] * push[2] < 1e-6f) {
        /* Each of x, y and z. */
        for (unsigned i = 0; i < 3; ++i) {
            push[i] = openrac_ee_number(GREF(float, victim + MOBY_POS + 4u * i)) - position[i];
        }
    }

    const float length = sqrtf(push[0] * push[0] + push[1] * push[1] + push[2] * push[2]);

    memset(G(record), 0, 0x40);

    /* Each of x, y and z; a push too short to scale stays 0. */
    for (unsigned i = 0; i < 3; ++i) {
        GREF(float, record + 4u * i) = length > 1e-3f ? push[i] / length : 0.0f;
    }

    GREF(gaddr, record + 0x10u) = attacker;
    GREF(uint32_t, record + 0x14u) = mask;
    GREF(float, record + 0x1Cu) = damage;
    func_00474488(victim, record);
}

/* ---- The hero ---- */

/* The items in the hero's slots, one piece each: the weapon in his hand first. */
int rac4_mod_hero_held(openrac_game_held* out) {
    const gaddr hero = rac4_hero();

    memset(out, 0, sizeof *out);

    /* With no hero nothing is held. */
    if (hero == 0) {
        return 0;
    }

    /* Each slot with a live moby in it. */
    for (int i = 0; i < SLOT_COUNT; ++i) {
        const gaddr slot = hero + HERO_SLOTS + SLOT_BYTES * (gaddr)i;
        const gaddr item = GREF(gaddr, slot);

        /* An empty slot. */
        if (!live(item)) {
            continue;
        }

        openrac_game_held_piece* p = &out->pieces[out->count++];

        p->slot = i;
        p->item = GREF(int32_t, slot + SLOT_ITEM);
        p->oclass = GREF(int16_t, item + MOBY_OCLASS);
        memcpy(p->position, G(item + MOBY_POS), 12);
        memcpy(p->rotation, G(item + MOBY_ROT), 12);
    }

    return 1;
}

int rac4_mod_hero_sound_play(int sound, int loop) {
    return rac4_mod_moby_sound_play(rac4_hero_moby(), sound, loop);
}

void rac4_mod_hero_sound_stop(int voice) {
    rac4_mod_moby_sound_stop(rac4_hero_moby(), voice);
}

/* Takes `damage` from the hero as a hit does, scaled by the difficulty: his health after. */
int rac4_mod_hero_hurt(int damage) {
    const gaddr hero = rac4_hero();

    /* No hero to hurt. */
    if (rac4_hero_moby() == 0) {
        return -1;
    }

    /* Damage of 0 or less only reads his health. */
    if (damage > 0) {
        func_005127A8(hero, (float)damage);
    }

    return openrac_ps2_ftoi(GREF(float, hero + HERO_HEALTH));
}

/* The place a mod asked for, and the level's program it was asked in. */
static struct {
    int wanted;        /* a place is asked for */
    uint32_t load;     /* rac4_program_loads then */
    float position[3]; /* where */
    float yaw;         /* the way he faces there */
    uint32_t flags;    /* OPENRAC_PLACE_* */
} request;

/* openrac_mod.h's OPENRAC_PLACE_*, and how long the first keeps him from harm: three seconds. */
#define PLACE_INVULNERABLE 0x1u
#define PLACE_GROUND 0x2u
#define PLACE_BESIDE 0x4u
#define PLACED_TICKS 180

/* Returns nonzero when the game's line from `from` to `to` hits something that carries the hero. */
static int line(const float from[3], const float to[3]) {
    const gaddr room = vectors();

    put_vector(room, from);
    put_vector(room + 16u, to);

    return func_00441088(room, room + 16u, LINE_GROUND, rac4_hero_moby(), 0);
}

/* place_clear_fn for the game: nonzero when nothing stands between the two points. */
static int clear_between(void* user, const float from[3], const float to[3]) {
    (void)user;
    return !line(from, to);
}

/* place_ground_fn for the game: the ground under `at` into `z`, 0 for none. */
static int ground_under(void* user, const float at[3], float* z) {
    (void)user;
    const float top[3] = {at[0], at[1], at[2] + PLACE_STEP};
    const float bottom[3] = {at[0], at[1], at[2] - PLACE_STEP};

    /* Nothing between the two ends. */
    if (!line(top, bottom)) {
        return 0;
    }

    /* The surfaces the game brings no hero back on (respawn_point_validate, func_0046B6D8). */
    switch (func_00445488()) {
        case 0:
        case 1:
        case 3:
        case 4:
        case 11:
        case 13:
            return 0;
        default:
            break;
    }

    *z = RAC4_HERE(float, LINE_POINT + 8u);

    return 1;
}

int rac4_mod_hero_place(const float position[3], float yaw, uint32_t flags) {
    const gaddr hero = rac4_hero();

    /* No living hero to place. */
    if (rac4_hero_moby() == 0 || GREF(float, hero + HERO_HEALTH) <= 0.0f) {
        return 0;
    }

    request.wanted = 1;
    request.load = rac4_program_loads();
    memcpy(request.position, position, sizeof request.position);
    request.yaw = yaw;
    request.flags = flags;

    return 1;
}

void rac4_mod_hero_place_tick(void) {
    /* Nothing asked for. */
    if (!request.wanted) {
        return;
    }

    /* A level's end drops the place. */
    if (!rac4_in_level() || request.load != rac4_program_loads()) {
        request.wanted = 0;
        return;
    }

    const gaddr hero = rac4_hero();

    /* The place waits for play, a living hero and his feet. */
    if (GREF(int32_t, GAME_MODE) != MODE_PLAY || rac4_hero_moby() == 0
        || GREF(float, hero + HERO_HEALTH) <= 0.0f || GREF(gaddr, hero + HERO_VEHICLE) != 0) {
        return;
    }

    float at[3] = {request.position[0], request.position[1], request.position[2]};
    float yaw = request.yaw;

    request.wanted = 0;

    /* A spot beside the point, or the ground under it. */
    if (request.flags & PLACE_BESIDE) {
        float spot[3];

        /* No ground there gives no place at all. */
        if (!place_beside(at, yaw, clear_between, ground_under, NULL, spot, &yaw)) {
            return;
        }

        memcpy(at, spot, sizeof at);
    } else if (request.flags & PLACE_GROUND) {
        float z;

        /* With no ground there the height asked for stays. */
        if (ground_under(NULL, at, &z)) {
            at[2] = z;
        }
    }

    const gaddr room = vectors();
    const float turn[3] = {0.0f, 0.0f, yaw};

    /* The game's own move, as the window's teleport makes it (tools.c). */
    put_vector(room + 32u, at);
    put_vector(room + 48u, turn);
    func_0051FDC0(hero, room + 32u, room + 48u, 0, 1, 1, 0, 1);

    /* The count that keeps hits from his health. */
    if (request.flags & PLACE_INVULNERABLE) {
        GREF(int16_t, hero + HERO_SAFE) = PLACED_TICKS;
    }
}

/* ---- The camera and the weapons ---- */

int rac4_mod_camera_position(float out[3]) {
    /* Outside a level the camera is a menu's. */
    if (!rac4_in_level()) {
        return 0;
    }

    memcpy(out, G(OPENRAC_DATA(CAMERA_EYE)), 12);

    return 1;
}

int rac4_mod_camera_view(float eye[3], float rows[9]) {
    /* As its place; before the level's first view its rows are 0. */
    if (!rac4_mod_camera_position(eye)) {
        return 0;
    }

    float seen = 0.0f;

    /* The forward, left and up rows, three floats each of sixteen bytes. */
    for (unsigned i = 0; i < 3; ++i) {
        memcpy(rows + 3 * i, G(OPENRAC_DATA(CAMERA_ROWS) + 16u * i), 12);
        seen += fabsf(rows[3 * i]) + fabsf(rows[3 * i + 1]) + fabsf(rows[3 * i + 2]);
    }

    return seen > 0.0f;
}

int rac4_mod_camera_shake(int channel, float amplitude, int frames) {
    const gaddr hero = rac4_hero();
    const gaddr camera = hero != 0 ? GREF(gaddr, hero + HERO_CAMERA) : 0;

    /* Only the channels along the camera's up and forward rows, and counts the mods may ask for. */
    if (camera == 0 || (channel != 0 && channel != 1) || !(amplitude >= 0.0f && amplitude <= 1.0f)
        || frames < 0 || frames > SHAKE_FRAMES_MAX) {
        return 0;
    }

    const gaddr shake = camera + CAMERA_SHAKES + SHAKE_BYTES * (gaddr)channel;

    /* camera_shake_in_range (func_0043D940) writes the same two; the length is worked out anew. */
    GREF(float, shake) = amplitude;
    GREF(int32_t, shake + SHAKE_TIMER) = frames;
    GREF(int32_t, shake + SHAKE_LENGTH) = 0;

    return 1;
}

gaddr rac4_mod_weapon_record(int32_t item) {
    /* Outside a level, or no such item. */
    if (!rac4_in_level() || item <= 0 || item >= WEAPONS) {
        return 0;
    }

    return func_00548D28(item, 0);
}
