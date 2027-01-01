/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* A node, once a frame.
 * A Conquest node keeps each player's vote for its next upgrade, one byte a player for each of the three kinds, ten
 * players a kind. A room has 24: the votes of all of them are at 0x50700000 (GUEST_PORT_LOW, behind the skins of
 * overlay_707A98.c), 32 bytes a kind, 0x60 a node, by the node's place in the level's memory. */
void func_L41_004109B8(Moby *obj)
{
    MatchControllerVars *d;
    s32 saved;
    s32 i;
    s32 j;
    s32 k;
    s32 n;

    obj->collision = 0;
    obj->mode_flags = (obj->mode_flags | 0x41) & 0xEFFF;
    d = obj->pvar;
    func_004E1A58(obj, 1);
    saved = func_00505B20();
    func_00505AD8(0);

    switch (obj->state) {
    case 0:
        if (D_0021DFE8->f1A9) {
            func_00505AD8(saved);
            func_0046BDD0(obj);
            return;
        }
        if (D_0021DFF0->f2A == 1) {
            D_L41_00381520[0] = 0x758D;
        } else {
            D_L41_00381520[0] = 0x758C;
        }
        obj->update_dist = 0xFF;
        for (j = 0; j < 10; j++) {
            ((u8 *)0x50700000)[(((s32)obj >> 8) & 0xFFF) * 0x60 + 0 + (j & 31)] = 0;
            ((u8 *)0x50700000)[(((s32)obj >> 8) & 0xFFF) * 0x60 + 32 + (j & 31)] = 0;
            ((u8 *)0x50700000)[(((s32)obj >> 8) & 0xFFF) * 0x60 + 64 + (j & 31)] = 0;
        }
        for (j = 0; j < 2; j++) {
            d->a[j] = 0;
            d->b[j] = 0;
            d->c[j] = 0;
        }
        for (k = 0; k < D_00172160.count; k++) {
            func_L41_0040E2C0(k);
        }
        if (d->f4 <= 0) {
            d->f4 = D_0021DFF0->f29;
        }
        d->f4 *= 1000;
        func_L01_006B3D48(obj, -1, 1);
        func_00473A88(obj, 1, -1);
        break;
    case 1:
        if (first_time(obj) && D_0021DFF0->f9) {
            func_L00_0061E840(D_L41_0036D600.f68);
        }
        if ((D_0021DDB8 & 3) == (((s32)obj >> 8) & 3)) {
            for (n = 0; n < D_L41_0036D600.count; n++) {
                if (D_0021DFF0->f23) {
                    func_L00_0061E7D8(n, D_L41_0036D600.f5F0[n]);
                } else {
                    func_L00_0061E7D8(n, D_L41_0036D600.f580[n]);
                }
                if (D_0021DFF0->f9) {
                    func_L00_0061E868(n, D_L41_0036D600.f5F0[n]);
                }
            }
        }
        if (D_0021DFF0->f9 && D_0021DFF0->fE && !D_0021DFF0->fA) {
            Hero *p;

            for (i = 0; p = &D_L41_00347AA0[i], i < *D_0021DDA4; i++) {
                s32 team = D_L41_0036D600.team[p->team];
                s32 mine = 1;

                if (D_0021DFF0->f27 == 1 && p->id != team) {
                    mine = 0;
                }
                if (mine) {
                    f32 t = D_L41_0036D600.time[p->team];
                    s32 side = p->team;

                    if (t < 60.0f) {
                        f32 left = 60.0f - t;

                        if (t == 0.0f) left = 0.0f;
                        t = left;
                        func_L00_00621588(side, t);
                    } else {
                        if (D_0021DFF0->f28) {
                            if (60.0f <= t && d->held[p->team] > 0) {
                                s32 gone = D_00172160.now - d->held[p->team];
                                s32 total = D_0021DFF0->f26 * 1000;
                                f32 r;

                                total = (f32)total * func_L41_0040F390(obj, p->team);
                                r = (f32)(total - gone) / 1000.0f;
                                r += 1.0f;
                                if (r < 0.0f) r = 0.0f;
                                func_L00_00621588(p->team, r);
                            }
                        }
                        if (D_0021DFF0->f27 != 3 && func_L41_0040E0E0(p->net_slot)) {
                            f32 r = (f32)(d->f4 - (D_00172160.now - d->next[p->team])) / 1000.0f;
                            s32 kind;
                            s32 secs;
                            char buf[0x80];

                            r += 1.0f;
                            if (r < 0.0f) r = 0.0f;
                            if (d->last[p->team] && D_00172160.now >= d->last[p->team]) {
                                func_00497980(0x1C);
                                d->last[p->team] += 1000;
                            }
                            kind = 1;
                            if (D_L41_0036DB94[p->team]) kind = 2;
                            if (D_L41_0036DB9E[p->team]) kind = 3;
                            secs = r;
                            func_0011A9EC(buf, func_0045E038(0x25F7));
                            func_0011A5D0(buf, ": %2d");
                            func_0011D920(D_L41_00375750[p->net_slot], buf, kind, secs);
                            if (D_00171D38.f5) {
                                if (func_0045D888(0x2E9D)) {
                                    func_L01_0056FC88(0x2E9D, 1);
                                    D_001F1400.f48B0 |= 1 << ((D_0021DE10 - 1) % 20);
                                }
                                if (func_0045D888(0x2E9F)) {
                                    func_L01_0056FC88(0x2E9F, 1);
                                    D_001F1400.f48C8 |= 1 << ((D_0021DE10 - 1) % 20);
                                }
                            }
                            if (!func_L00_0061E658(p->net_slot)) {
                                func_L00_0061E420(p->net_slot, D_L41_00375750[p->net_slot], 2);
                            }
                        }
                    }
                }
                if (D_0021DFF0->f27 != 3) {
                    if (60.0f <= D_L41_0036D600.time[p->team] && d->held[p->team] == 0
                        && !func_L41_0040F778(obj, p->team) && !func_L41_0040F578(obj, p->team)
                        && !func_L41_0040DE98(p->net_slot)) {
                        s32 kind = 1;
                        s32 have;

                        if (D_L41_0036DB94[p->team]) kind = 2;
                        if (D_L41_0036DB9E[p->team]) kind = 3;
                        have = 0;
                        switch (kind) {
                        case 1:
                            if (((u8 *)0x50700000)[(((s32)obj >> 8) & 0xFFF) * 0x60 + 0 + (p->player_index & 31)]) {
                                have = 1;
                            } else {
                                have = 0;
                            }
                            break;
                        case 2:
                            if (((u8 *)0x50700000)[(((s32)obj >> 8) & 0xFFF) * 0x60 + 32 + (p->player_index & 31)]) {
                                have = 1;
                            } else {
                                have = 0;
                            }
                            break;
                        case 3:
                            if (((u8 *)0x50700000)[(((s32)obj >> 8) & 0xFFF) * 0x60 + 64 + (p->player_index & 31)]) {
                                have = 1;
                            } else {
                                have = 0;
                            }
                            break;
                        }
                        if (!func_L41_0040E0E0(p->net_slot) && !have) {
                            u8 id;

                            func_00496CB0(p->net_slot, 0x2320);
                            func_004A52C0(p->net_slot, 2.0f);
                            id = p->net_slot;
                            func_L41_0040E548(id);
                            func_L41_0040E680(id, kind);
                            func_L41_0040EA88(id);
                            func_L41_0040EB60(id);
                            func_L41_0040DF30(id);
                            func_004E1F90(0, 0x10, obj);
                            func_0045D950(0x2F5B, 0x63C, 2);
                        } else if (func_L41_0040E0E0(p->net_slot) && !have) {
                            s32 idx;

                            func_00496CB0(p->net_slot, 0x2320);
                            func_004A52C0(p->net_slot, 2.0f);
                            func_0045D950(0x2F5B, 0x63C, 2);
                            idx = func_L41_0040F128(p);
                            if (idx >= 0) {
                                func_004E1F90(1, 0x10, obj);
                                func_L41_0040F4E0(obj, p->player_index, kind, D_L41_00375B50[p->net_slot][idx].item);
                                switch (kind) {
                                case 1:
                                    ((u8 *)0x50700000)[(((s32)obj >> 8) & 0xFFF) * 0x60 + 0 + (p->player_index & 31)] = D_L41_00375B50[p->net_slot][idx].item;
                                    break;
                                case 2:
                                    ((u8 *)0x50700000)[(((s32)obj >> 8) & 0xFFF) * 0x60 + 32 + (p->player_index & 31)] = D_L41_00375B50[p->net_slot][idx].item;
                                    break;
                                case 3:
                                    ((u8 *)0x50700000)[(((s32)obj >> 8) & 0xFFF) * 0x60 + 64 + (p->player_index & 31)] = D_L41_00375B50[p->net_slot][idx].item;
                                    break;
                                }
                            }
                        } else if (func_L41_0040E0E0(p->net_slot) && have) {
                            u8 id = p->net_slot;

                            if (func_L41_0040ED70(id)) {
                                func_L41_0040E548(id);
                                func_L41_0040E010(id);
                            }
                        }
                        func_L41_0040EDE0(p->net_slot);
                        func_L41_0040EBC8(p->net_slot);
                        func_L41_0040DD68(p->net_slot);
                    } else if (func_L41_0040E0E0(p->net_slot)) {
                        if (func_L41_0040ED70(p->net_slot)) {
                            u8 id = p->net_slot;

                            func_L41_0040E548(id);
                            func_L41_0040E010(id);
                        }
                        func_L41_0040EDE0(p->net_slot);
                        func_L41_0040EBC8(p->net_slot);
                        func_L41_0040DD68(p->net_slot);
                    }
                }
            }
        }
        break;
    }
    func_00505AD8(saved);
}
