/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The marks a player puts on the map for the team (PACKET_PING), and the wheel to choose one with.
 * mp_pings.c keeps them and talks to the server; mp_ping_draw.c draws them with the game's own
 * marker and font. One text for every game with online play. */
#ifndef OPENRAC_MP_PINGS_H
#define OPENRAC_MP_PINGS_H

#include <stddef.h>
#include <stdint.h>

#include "mp_match_hud.h"
#include "openrac/net_frame.h"

enum {
    PING_SLOTS = 24,
    PING_LIMIT = 3,
    PING_LIFE_MS = 6000,
    PING_SCALE = 32,
    PING_KINDS = 4
};

typedef struct {
    uint16_t xyz[3];
} PingPoint;

typedef struct {
    PingPoint point;
    int32_t session;
    int id, kind;
    int64_t expires;
} PingMarker;

typedef struct {
    float eye[3], forward[3], left[3], up[3], tx, ty, width, height;
    float side, out;          /* How far the HUD, and the world, go on past the view's sides. */
    float corner_x, corner_y; /* The view's top left in the picture. */
    int split;                /* One of two players' views. */
} PingCamera;

/* One of the four marks: the game's reticle picture, its colour, and the disc's word for it. */
typedef struct {
    int texture;
    uint32_t rgb;
    int message;
    const char* fallback;
} PingStyle;

/* What the marks ask of a game. */
typedef struct {
    int first_map, last_map; /* the numbers a map's settings have */
    /* The program loaded is the map's, or its split-screen one. */
    int (*shows)(int map);
    int (*program)(void); /* the program loaded: marks end with it */
    /* This console's players may mark now: the match runs and `host` is its host. */
    int (*ready)(int32_t host);
    int32_t (*session)(void);
    int (*locals)(void);
    int64_t (*now)(void);
    /* Sends the body of a PACKET_PING; 0 when the link takes none now. */
    int (*send)(const uint8_t* body, size_t size);
    int (*silenced)(int32_t session); /* may be NULL */
    int (*logging)(void);
    void (*log)(const char* event, int32_t session, int slot, int id, unsigned generation, int map);
} mp_ping_game;

void mp_ping_use(const mp_ping_game* game);

/* Forgets every mark: the room, the host or the seats changed. */
void mp_ping_clear(void);
/* Forgets the marks of one player. */
void mp_ping_forget(int32_t session, int local);
/* Each frame. */
void mp_ping_tick(void);
void mp_ping_take(openrac_net_reader body);

/* The marks now, `PING_LIMIT` for each slot, for local player `local`; NULL while there are none
 * to show. `slot` becomes the player's. */
const PingMarker* mp_ping_marks(int local, int* slot);
/* The kind the player let go of in the wheel, once: 1 to 4, else 0. */
int mp_ping_released(int local);
/* Marks a point, or takes the player's own mark there away. */
void mp_ping_put(int local, int slot, int kind, PingPoint point);
/* The player let go, but nothing stands in the way of the view. */
void mp_ping_missed(int slot);

/* ---- Drawing (mp_ping_draw.c) ---- */

/* The end of a look along the camera, at most 512 units on and inside the collision cube of 1024.
 * 0 when the camera is no camera. */
int mp_ping_ray(const PingCamera* camera, float end[4]);
/* A place of the world as the wire has it; 0 outside the cube. */
int mp_ping_point(const float position[3], PingPoint* point);

/* What a look for a mark reads and must leave as it was: the game's collision query and its record of
 * the hit (the cache's address at +4, its tags' at +8, the count at +0x10, the place at +0x20).
 * Deadlocked's query has no cache, and leaves +4 to +0xC empty. */
typedef struct {
    int (*line)(int from, int to, int flags, int skip, int damage);
    uint32_t hit;   /* the record's address */
    uint32_t first; /* the first moby, of 256 bytes each with its stamp at +0xA0 */
    unsigned mobys;
    int uncached; /* the query has no cache to keep */
} PingLook;

/* The first thing in the camera's way besides the moby `skip`. Everything the query writes is put
 * back. Returns 0 when there is none. */
int mp_ping_look(const PingCamera* camera, const PingLook* look, int skip, PingPoint* point);

void mp_ping_draw(
    const PingCamera* camera,
    const PingMarker* markers,
    int64_t now,
    int selection,
    int touch,
    const PingStyle styles[PING_KINDS],
    const MpHud* hud
);

/* One of the game's reticle pictures at a place of the view. */
void mp_hud_icon(mp_ping_marker draw, int texture, uint32_t colour, float x, float y, float size);

#endif
