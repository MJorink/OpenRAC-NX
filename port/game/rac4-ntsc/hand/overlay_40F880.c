/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* Counts the votes and gives a team its upgrade.
 * A Conquest node keeps each player's vote for its next upgrade, one byte a player for each of the three kinds, ten
 * players a kind. A room has 24: the votes of all of them are at 0x50700000 (GUEST_PORT_LOW, behind the skins of
 * overlay_707A98.c), 32 bytes a kind, 0x60 a node, by the node's place in the level's memory. */
s32 func_L41_0040F880(Moby *obj, s32 mode)
{
    Data *d = obj->pvar;
    s32 i;

    if (mode != 0) return 0;
    if (D_0021DFF0->f32_ != 0) return 0;
    if (D_0021DFF0->fA != 0) return 0;
    if (D_0021DFF0->f9 == 0) return 0;
    if (D_0021DFF0->fE != 0) {
        if (D_0021DFF0->f27 == 3) {
            for (i = 0; i < 2; i++) {
                f32 need = 60.0f;
                s32 *h = &d->active_since[i];

                if (need <= D_L41_0036D600.time[i] && *h == 0) {
                    u8 *q = &D_L41_0036D600.f59E[i];
                    u8 u = q[-10];
                    u8 w = q[0];
                    s32 kind = 1;
                    s32 item;

                    if (u) kind = 2;
                    if (w) kind = 3;
                    item = func_L41_0040F218(kind);
                    if (D_0021DFF0->f28 == 0) {
                        if (!func_L41_0040F578(obj, i) && item) {
                            func_L41_0040F5C0(obj, i, kind, item);
                        }
                    } else {
                        if (!func_L41_0040F778(obj, i) && item) {
                            func_L41_0040F7C0(obj, i, kind, item, D_00172160.time);
                        }
                    }
                }
            }
        } else if ((D_0021DDB8 & 3) == (((s32)obj >> 8) & 3)) {
            Cand cand[2];
            s32 m;

            s32 list[5];
            s32 j;
            s32 k;
            Hero *pl;

            for (m = 0; m < 2; m++) {
                u8 u = D_L41_0036D600.f594[m];
                u8 w = D_L41_0036D600.f59E[m];
                s32 kind = 1;

                if (u) kind = 2;
                if (w) kind = 3;
                cand[m].kind = kind;
                cand[m].voters = 0;
                cand[m].votes = 0;
                {
                    s32 q;

                    for (q = 0; q < 5; q++) {
                        cand[m].per_item[q] = 0;
                    }
                }
                if (D_L41_0036D600.time[m] >= 60.0f && d->active_since[m] == 0) {
                    if (d->vote_start[m] == 0 && !func_L41_0040F6B8(obj, m)) {
                        s32 t = func_L41_0040DED8(m);

                        d->vote_start[m] = D_00172160.time + t;
                        d->last[m] = D_00172160.time + t;
                        func_L41_0040F700(obj, m, d->vote_start[m]);
                    }
                } else {
                    if (d->vote_start[m] != 0 && !func_L41_0040F6B8(obj, m)) {
                        d->vote_start[m] = 0;
                        d->last[m] = 0;
                        func_L41_0040F700(obj, m, d->vote_start[m]);
                    }
                }
            }
            for (k = 0, pl = D_L41_00344C38[0]; k < 10; k++, pl = D_L41_00344C38[k]) {
                if (pl != 0) {
                    s32 slot;

                    m = pl->team;
                    slot = pl->player_index;

                    if (D_L41_0036D600.time[m] >= 60.0f && d->active_since[m] == 0) {
                        cand[m].voters++;
                        switch (cand[m].kind) {
                        case 1: {
                            u8 *p = &((u8 *)0x50700000)[(((s32)obj >> 8) & 0xFFF) * 0x60 + 0 + (slot & 31)];
                            if (*p != 0) {
                                cand[m].votes++;
                                cand[m].per_item[*p < 5 ? *p : 0]++;
                            }
                            break;
                        }
                        case 2: {
                            u8 *p = &((u8 *)0x50700000)[(((s32)obj >> 8) & 0xFFF) * 0x60 + 32 + (slot & 31)];
                            if (*p != 0) {
                                cand[m].votes++;
                                cand[m].per_item[*p < 5 ? *p : 0]++;
                            }
                            break;
                        }
                        case 3: {
                            u8 *p = &((u8 *)0x50700000)[(((s32)obj >> 8) & 0xFFF) * 0x60 + 64 + (slot & 31)];
                            if (*p != 0) {
                                cand[m].votes++;
                                cand[m].per_item[*p < 5 ? *p : 0]++;
                            }
                            break;
                        }
                        default: continue;
                        }
                    }
                }
            }
            for (m = 0; m < 2; m++) {
                s32 go = 0;

                if (D_0021DFF0->f28 == 0) {
                    if (D_L41_0036D600.time[m] >= 60.0f) {
                        if (!func_L41_0040F578(obj, m)) go = 1;
                    }
                } else {
                    if (D_L41_0036D600.time[m] >= 60.0f && d->active_since[m] == 0) {
                        if (!func_L41_0040F778(obj, m)) go = 1;
                    }
                }
                if (go) {
                    s32 best = 0;
                    s32 max = 0;
                    s32 tie = 0;

                    for (j = 0; j < 5; j++) {
                        s32 v = cand[m].per_item[j];

                        if (v != 0) {
                            if (max < v) {
                                max = v;
                                best = j;
                                tie = 0;
                            } else if (v == max) {
                                tie = 1;
                            }
                        }
                    }
                    if (tie == 1) {
                        s32 num = 0;

                        for (j = 0; j < 5; j++) {
                            if (cand[m].per_item[j] == max) {
                                list[num++] = j;
                            }
                        }
                        best = list[func_00472560(num)];
                    }
                    if (cand[m].voters == cand[m].votes) {
                        if (D_0021DFF0->f28 == 0) {
                            if (!func_L41_0040F578(obj, m) && best) {
                                func_L41_0040F5C0(obj, m, cand[m].kind, best);
                            }
                        } else {
                            if (!func_L41_0040F778(obj, m) && best) {
                                func_L41_0040F7C0(obj, m, cand[m].kind, best, D_00172160.time);
                            }
                        }
                    } else if (d->f4 > 0 && d->f4 < D_00172160.time - d->vote_start[m]) {
                        if (best == 0) {
                            best = func_L41_0040F218(cand[m].kind);
                        }
                        if (D_0021DFF0->f28 == 0) {
                            if (!func_L41_0040F578(obj, m) && best) {
                                func_L41_0040F5C0(obj, m, cand[m].kind, best);
                            }
                        } else {
                            if (!func_L41_0040F778(obj, m) && best) {
                                func_L41_0040F7C0(obj, m, cand[m].kind, best, D_00172160.time);
                            }
                        }
                    }
                }
            }
        }
        if ((s8)D_0021DFF0->f28 != 0) {
            s32 *h;

            for (i = 0, h = d->active_since; i < 2; i++, h++) {
                f32 need = 60.0f;
                s32 unit = 1000;

                if (*h > 0) {
                    if (need <= D_L41_0036D600.time[i]) {
                        s32 elapsed = D_00172160.time - *h;
                        s32 limit = D_0021DFF0->f26 * unit;

                        limit = (f32)limit * func_L41_0040F390(obj, i);
                        if (limit < elapsed) {
                            s32 kind = 0;
                            s32 item = 0;

                            if (d->a[i]) { item = d->a[i]; kind = 1; }
                            if (d->b[i]) { item = d->b[i]; kind = 2; }
                            if (d->c[i]) { item = d->c[i]; kind = 3; }
                            if (!func_L41_0040F578(obj, i) && item) {
                                func_L41_0040F5C0(obj, i, kind, item);
                            }
                        }
                    } else {
                        if (!func_L41_0040F778(obj, i)) {
                            func_L41_0040F7C0(obj, i, 0, 0, 0);
                            *h = 0;
                        }
                    }
                }
            }
        }
    }
    return 0;
}
