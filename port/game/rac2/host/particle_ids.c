/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The ids of Going Commando's particles (particle_ids.h): the numbers they get when made, and the
 * ones passed on to particles made again each tick.
 */
#include "particle_ids.h"

#include <string.h>

/* The top bit of an id, which keeps it apart from the attached halos' (render.c) and from the ids
 * of other effect quads. */
#define NUMBERED 0x80000000u

/* The bit of a record's byte 1 that marks it free (seen in game code: PartProc). */
#define RECORD_FREE 0x80u

/* The lists the groups are found by: a power of two, twice the pool, so few share one. */
#define LISTS 4096u

/* The end of a list. */
#define NONE (-1)

/* A particle made in one tick. */
typedef struct {
    uint32_t slot;  /* Its record. */
    uint32_t id;    /* Its id. */
    uint32_t type;  /* What it was made as. */
    uint32_t maker; /* The moby updated when it was made, 0 for none. */
    int32_t group;  /* Its group in s_groups, once matched. */
    int32_t next;   /* The next of its group made in the same tick, or NONE. */
} made_particle;

/* The particles made in a tick, in the order they were made. */
typedef struct {
    made_particle made[RAC2_PARTICLES];
    uint32_t count;
} made_tick;

/* The particles one maker made of one type, in the last tick and in this one. */
typedef struct {
    uint32_t type;
    uint32_t maker;
    uint32_t last_count; /* How many it made last tick. */
    uint32_t now_count;  /* How many it made this tick. */
    int32_t first;       /* The first of last tick's not yet matched, or NONE. */
    int32_t next;        /* The next group in its list, or NONE. */
} particle_group;

/* The id of the particle last made in each record; 0 before one is made or drawn there. */
static uint32_t s_ids[RAC2_PARTICLES];
/* The last number given. */
static uint32_t s_numbers;
/* The last tick that made particles and the one under way, in turn. Those past the pool's size are
 * not kept, so they keep their own numbers. */
static made_tick s_ticks[2];
static uint32_t s_now;
/* The groups of those two ticks, and how many. */
static particle_group s_groups[2u * RAC2_PARTICLES];
static int32_t s_group_count;
/* The first group of each list, or NONE. */
static int32_t s_lists[LISTS];

/* Returns the id of the next particle made. */
static uint32_t next_number(void) {
    return NUMBERED | ++s_numbers;
}

/* Returns the group of the particle `made`, a new one for the first of its maker and type. */
static int32_t group_of(const made_particle* made) {
    /* Mobys are 0x100 bytes apart; the odd factor spreads the types over the lists. */
    int32_t* link = &s_lists[((made->maker >> 8) + made->type * 0x9E5u) % LISTS];

    /* A list may hold groups of other makers and types too. */
    while (*link != NONE) {
        particle_group* group = &s_groups[*link];

        if (group->maker == made->maker && group->type == made->type) {
            return *link;
        }

        link = &group->next;
    }

    *link = s_group_count;
    s_groups[s_group_count] = (particle_group){made->type, made->maker, 0, 0, NONE, NONE};

    return s_group_count++;
}

/* Sorts the particles made in the ticks `last` and `now` into groups. */
static void group_particles(made_tick* last, made_tick* now) {
    /* No list holds a group yet: every byte of NONE is 0xFF. */
    memset(s_lists, 0xFF, sizeof s_lists);
    s_group_count = 0;

    /* From the last one made, each going before those made after it. */
    for (uint32_t n = last->count; n-- > 0;) {
        made_particle* made = &last->made[n];

        made->group = group_of(made);
        particle_group* group = &s_groups[made->group];

        made->next = group->first;
        group->first = (int32_t)n;
        ++group->last_count;
    }

    /* This tick's are only counted: they are matched in the order they were made. */
    for (uint32_t n = 0; n < now->count; ++n) {
        now->made[n].group = group_of(&now->made[n]);
        ++s_groups[now->made[n].group].now_count;
    }
}

/* Returns whether the particle `made` in an earlier tick is gone from the pool at `records`. */
static int is_gone(const made_particle* made, const uint8_t* records) {
    return s_ids[made->slot] != made->id
           || (records[made->slot * RAC2_PARTICLE_BYTES + 1u] & RECORD_FREE) != 0;
}

void rac2_particle_made(uint32_t slot, uint32_t type, uint32_t maker) {
    /* No record of the pool. */
    if (slot >= RAC2_PARTICLES) {
        return;
    }

    s_ids[slot] = next_number();
    made_tick* now = &s_ticks[s_now];

    /* One past the pool's size keeps its number. */
    if (now->count < RAC2_PARTICLES) {
        now->made[now->count++] = (made_particle){slot, s_ids[slot], type, maker, NONE, NONE};
    }
}

void rac2_match_remade_particles(const uint8_t* records) {
    made_tick* now = &s_ticks[s_now];
    made_tick* last = &s_ticks[s_now ^ 1u];

    /* A picture drawn again (a pause): the last tick's stay for the next one. */
    if (now->count == 0) {
        return;
    }

    group_particles(last, now);

    /* The first of a group takes the place of its first last tick, and so on. */
    for (uint32_t n = 0; n < now->count; ++n) {
        made_particle* made = &now->made[n];
        particle_group* group = &s_groups[made->group];

        /* One more or one less, and it is not known which: each is a particle of its own. */
        if (group->now_count != group->last_count) {
            continue;
        }

        const made_particle* before = &last->made[group->first];

        group->first = before->next;

        /* One that lives on keeps its number. So does one whose record was used again since. */
        if (s_ids[made->slot] != made->id || !is_gone(before, records)) {
            continue;
        }

        made->id = before->id;
        s_ids[made->slot] = made->id;
    }

    last->count = 0;
    s_now ^= 1u;
}

uint32_t rac2_particle_id(uint32_t slot) {
    /* A loaded state brought it to a record not used before: it was not seen made. */
    if (s_ids[slot] == 0) {
        s_ids[slot] = next_number();
    }

    return s_ids[slot];
}
