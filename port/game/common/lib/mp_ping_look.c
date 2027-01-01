/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Where a player looks when he marks a place: the game's own collision query, asked between two
 * views without leaving a trace of it. */
#include <stdlib.h>
#include <string.h>

#include "mp_pings.h"
#include "openrac/ee.h"
#include "openrac/guest.h"

#define MOBY_STRIDE 256u
#define MOBY_STAMP 0xA0u

/* The query installs the eight 2 KiB collision entries and their tags at hit+4 and +8. Even a miss
 * advances hit+0x10 and stamps moby+0xA0. Save every write made by it and its animated collision
 * helper. */
int mp_ping_look(const PingCamera* camera, const PingLook* look, int skip, PingPoint* point) {
    float end[4];
    const gaddr hit = look->hit;
    if (!mp_ping_ray(camera, end) || !hit || hit > GUEST_RAM_SIZE - 0x80 || !look->first
        || !look->mobys || look->first > GUEST_RAM_SIZE - MOBY_STRIDE
        || look->mobys > (GUEST_RAM_SIZE - look->first) / MOBY_STRIDE) {
        return 0;
    }
    const gaddr cache = GREF(gaddr, hit + 4), tags = GREF(gaddr, hit + 8);
    if (!GREF(gaddr, hit)) {
        return 0;
    }
    if (!look->uncached
        && (!cache || cache > GUEST_RAM_SIZE - 0x4000 || !tags || tags > GUEST_RAM_SIZE - 64
            || GREF(unsigned, hit + 12) >= 8)) {
        return 0;
    }

    /* Only the game thread runs a view. Keep the large save off the thread stack. */
    static struct {
        uint8_t scratch[GUEST_SCRATCHPAD_SIZE], result[128], cache[0x4000], tags[64];
        openrac_vu0_state vu;
    } saved;

    uint32_t* stamps = malloc(look->mobys * sizeof *stamps);
    if (!stamps) {
        return 0;
    }
    GFRAME(ray, 32);
    uint8_t arguments[32];
    memcpy(arguments, G(ray), sizeof arguments);
    memcpy(G(ray), camera->eye, 12);
    GREF(float, ray + 12) = 1;
    memcpy(G(ray + 16), end, sizeof end);
    memcpy(saved.scratch, G(GUEST_SCRATCHPAD), sizeof saved.scratch);
    memcpy(saved.result, G(hit), sizeof saved.result);
    if (!look->uncached) {
        memcpy(saved.cache, G(cache), sizeof saved.cache);
        memcpy(saved.tags, G(tags), sizeof saved.tags);
    }
    saved.vu = openrac_vu0;
    for (unsigned i = 0; i < look->mobys; i++) {
        stamps[i] = GREF(uint32_t, look->first + MOBY_STRIDE * i + MOBY_STAMP);
    }

    const int found = look->line((int)ray, (int)(ray + 16), 0x82, skip, 0);
    float position[3];
    memcpy(position, G(hit + 0x20), sizeof position);

    for (unsigned i = 0; i < look->mobys; i++) {
        GREF(uint32_t, look->first + MOBY_STRIDE * i + MOBY_STAMP) = stamps[i];
    }
    free(stamps);
    openrac_vu0 = saved.vu;
    if (!look->uncached) {
        memcpy(G(tags), saved.tags, sizeof saved.tags);
        memcpy(G(cache), saved.cache, sizeof saved.cache);
    }
    memcpy(G(hit), saved.result, sizeof saved.result);
    memcpy(G(GUEST_SCRATCHPAD), saved.scratch, sizeof saved.scratch);
    memcpy(G(ray), arguments, sizeof arguments);
    return found && mp_ping_point(position, point);
}
