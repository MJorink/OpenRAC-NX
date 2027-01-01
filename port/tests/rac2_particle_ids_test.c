/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The ids of Going Commando's particles (rac2/host/particle_ids.c): one id for a particle's life, a
 * new one when its slot is used again, and the ids of those made again each tick passed on to the
 * ones that take their place. The records are made up here.
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "particle_ids.h"

/* Two types of particle, and two mobys that make them. */
#define STAR 10
#define SPARK 21
#define GAME 0x00901000u
#define SHOT 0x00901100u

/* The value of a record's byte 1 when it is free. */
#define FREE 0x80

/* How many checks failed. */
static int failures = 0;

/* Prints the line and the condition when the condition is false, counts it, and goes on. */
#define CHECK(c)                                                                                   \
    do {                                                                                           \
        if (!(c)) {                                                                                \
            fprintf(stderr, "%s:%d: CHECK(%s)\n", __FILE__, __LINE__, #c);                         \
            ++failures;                                                                            \
        }                                                                                          \
    } while (0)

/* The pool's records, of which only the free mark is read. */
static uint8_t records[RAC2_PARTICLES * RAC2_PARTICLE_BYTES];

/* Makes a particle of `type` in `slot` for the moby at `maker`. */
static void make(uint32_t slot, uint32_t type, uint32_t maker) {
    records[slot * RAC2_PARTICLE_BYTES + 1] = 0;
    rac2_particle_made(slot, type, maker);
}

/* Frees the particle in `slot`. */
static void kill(uint32_t slot) {
    records[slot * RAC2_PARTICLE_BYTES + 1] = FREE;
}

/* Draws a tick's particles: what was made since the last call is matched to the last tick's. */
static void draw(void) {
    rac2_match_remade_particles(records);
}

/* Empties the pool and lets a tick with one other particle pass, so no check sees another's. */
static void clear(void) {
    memset(records, FREE, sizeof records);
    make(2047, 1, 0x00FFFF00u);
    draw();
    kill(2047);
}

/* A particle keeps its id while it lives, and has another than the one beside it. */
static void test_a_particle_keeps_its_id(void) {
    clear();
    make(5, SPARK, SHOT);
    make(6, SPARK, SHOT);
    draw();

    const uint32_t id = rac2_particle_id(5);

    CHECK(id != 0);
    CHECK(id != rac2_particle_id(6));
    /* The next tick makes two more, while the first two live on. */
    make(7, SPARK, SHOT);
    make(8, SPARK, SHOT);
    draw();
    CHECK(rac2_particle_id(5) == id);
    CHECK(rac2_particle_id(7) != id);
}

/* A slot used again by another maker or for another type holds another particle. */
static void test_a_reused_slot_gets_a_new_id(void) {
    clear();
    make(5, SPARK, SHOT);
    draw();

    const uint32_t first = rac2_particle_id(5);

    make(5, SPARK, GAME);
    draw();

    const uint32_t second = rac2_particle_id(5);

    CHECK(second != first);
    make(5, STAR, GAME);
    draw();
    CHECK(rac2_particle_id(5) != first);
    CHECK(rac2_particle_id(5) != second);
}

/* Space-ish Wars' stars: made again each tick in one order, whatever slots they land in. */
static void test_remade_stars_keep_their_ids(void) {
    clear();
    make(10, STAR, GAME);
    make(11, STAR, GAME);
    make(12, STAR, GAME);
    draw();

    const uint32_t first = rac2_particle_id(10);
    const uint32_t second = rac2_particle_id(11);
    const uint32_t third = rac2_particle_id(12);

    /* The freed slots are handed out in another order, with another type's in between. */
    kill(10);
    kill(11);
    kill(12);
    make(12, STAR, GAME);
    make(20, SPARK, GAME);
    make(10, STAR, GAME);
    make(11, STAR, GAME);
    draw();
    CHECK(rac2_particle_id(12) == first);
    CHECK(rac2_particle_id(10) == second);
    CHECK(rac2_particle_id(11) == third);
}

/* Stars drawn for two ticks: the new ones are others while the old ones live. */
static void test_a_living_particle_keeps_its_id_to_itself(void) {
    clear();
    make(10, STAR, GAME);
    draw();

    const uint32_t old = rac2_particle_id(10);

    make(11, STAR, GAME);
    draw();
    CHECK(rac2_particle_id(10) == old);
    CHECK(rac2_particle_id(11) != old);
}

/* With one more made this tick it is not known which is new, so none takes another's id. */
static void test_another_count_matches_none(void) {
    clear();
    make(10, STAR, GAME);
    make(11, STAR, GAME);
    draw();

    const uint32_t first = rac2_particle_id(10);
    const uint32_t second = rac2_particle_id(11);

    make(10, STAR, GAME);
    make(11, STAR, GAME);
    make(12, STAR, GAME);
    draw();

    /* None of the three. */
    for (uint32_t slot = 10; slot <= 12; ++slot) {
        CHECK(rac2_particle_id(slot) != first);
        CHECK(rac2_particle_id(slot) != second);
    }
}

/* A picture drawn again while the game waits changes nothing, and the next tick still matches. */
static void test_a_repeated_picture_changes_nothing(void) {
    clear();
    make(10, STAR, GAME);
    draw();

    const uint32_t id = rac2_particle_id(10);

    draw();
    draw();
    CHECK(rac2_particle_id(10) == id);
    make(10, STAR, GAME);
    draw();
    CHECK(rac2_particle_id(10) == id);
}

/* A tick that makes the whole pool twice over, and a slot past it, stay inside the lists. */
static void test_a_full_pool(void) {
    clear();

    /* Two ticks' worth, each particle of a maker of its own. */
    for (uint32_t n = 0; n < 2 * RAC2_PARTICLES; ++n) {
        make(n % RAC2_PARTICLES, n % 100, GAME + 0x100u * n);
    }

    rac2_particle_made(RAC2_PARTICLES, STAR, GAME);
    draw();
    CHECK(rac2_particle_id(0) != rac2_particle_id(RAC2_PARTICLES - 1));
}

/* A record the port never saw used gets an id when it is first drawn, and keeps it. */
static void test_a_record_not_seen_made(void) {
    const uint32_t id = rac2_particle_id(1500);

    CHECK(id != 0);
    draw();
    CHECK(rac2_particle_id(1500) == id);
}

/* Runs every check; returns 1 when one failed. */
int main(void) {
    test_a_record_not_seen_made();
    test_a_particle_keeps_its_id();
    test_a_reused_slot_gets_a_new_id();
    test_remade_stars_keep_their_ids();
    test_a_living_particle_keeps_its_id_to_itself();
    test_another_count_matches_none();
    test_a_repeated_picture_changes_nothing();
    test_a_full_pool();

    return failures != 0;
}
