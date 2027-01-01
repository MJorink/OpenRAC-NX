// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
/* A weapon's moby with its variables, the player that holds it and a shot, with a target or a direction. */
static uint32_t body_, target_;

static void vector(uint32_t at, float reach) {
    for (int k = 0; k < 4; k++) {
        WF(at + 4 * k, rndf(-reach, reach));
    }
}

static void seed_(uint32_t* a) {
    const uint32_t moby = arena(16), player = arena(16), shot = arena(16), vars = arena(16);
    const uint32_t table = arena(16);

    body_ = rnd(4) ? arena(16) : 0;
    target_ = rnd(4) ? arena(16) : 0;
    if (target_) {
        vector(target_ + 0x10, 50);
    }
    if (body_) {
        W32(body_ + 0x14, table);
    }
    W32(table + 0x10, 0x3B0000);

    vector(moby + 0x10, 50);
    vector(moby + 0xD0, rnd(5) ? 2 : 0);
    W8(moby + 0x54, rnd(4));
    W32(moby + 0xAC, vars);
    vector(vars, 50);
    W32(vars + 0x48, player);
    W32(player + 0x634, arena(16));
    W8(player + 0x266D, rnd(3) == 0);
    W32(player + 0x26E4, arena(16));
    W32(player + 0x2F00, arena(16));
    W32(player + 0x2F10, rnd(8));
    WF(player + 0x2FB0, rndf(0, 100));
    W8(shot + 0x28, rnd(60));
    W32(shot + 0x30, rnd(100));
    W32(0x00220630, rnd(2) ? R32(shot + 0x30) : 100);
    vector(shot + 0x34, 50);
    vector(shot + 0x40, rnd(5) ? 1 : 0);
    vector(0x00242360, 50);
    if (rnd(12) == 0) { /* where the moby is: no way to it */
        memcpy(mem(0x00242360), mem(moby + 0x10), 12);
    }
    W32(0x0021E824, rnd(3) ? 1 : 0);
    if (target_ && rnd(8) == 0) { /* the target at the muzzle: no way to it */
        for (int k = 0; k < 3; k++) {
            W32(shot + 0x34 + 4 * k, 0);
        }
        memcpy(mem(target_ + 0x10), mem(vars), 16);
        W32(0x00220630, 100);
    }
    a[0] = moby;
    a[1] = player;
    a[2] = shot;
}

#define SEED(a) seed_(a)
// func_00511060 finds a body by its number, and the body's own function gives its moby.
#define RETURNS(at, n, r) ((at) == 0x00666A50 ? body_ : (at) == 0x003B0000 ? target_ : (r))
