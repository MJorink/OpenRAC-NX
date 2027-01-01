/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* A node's messages from the other consoles.
 * A Conquest node keeps each player's vote for its next upgrade, one byte a player for each of the three kinds, ten
 * players a kind. A room has 24: the votes of all of them are at 0x50700000 (GUEST_PORT_LOW, behind the skins of
 * overlay_707A98.c), 32 bytes a kind, 0x60 a node, by the node's place in the level's memory. */
void func_L41_00410110(Moby *obj, u32 *msg)
{
    Data *d = obj->pvar;
    s32 snd;

    switch (*msg & 0xF) {
    case 0: {
        s32 slot;
        s32 val;

        func_0053CB20(msg, &slot, 4);
        func_0053CB20(msg, &val, 4);
        d->vote_start[slot] = val;
        d->last[slot] = val;
        if (val == 0) {
            u8 u = D_L41_0036D600.f594[0][slot];
            u8 w = D_L41_0036D600.f594[1][slot];
            s32 kind = 1;

            if (u) kind = 2;
            if (w) kind = 3;
            func_L41_0040F438(obj, slot, kind);
        }
        break;
    }
    case 1: {
        s32 slot;
        u8 kind;
        u8 val;

        func_0053CB20(msg, &slot, 4);
        func_0053CB20(msg, &kind, 1);
        func_0053CB20(msg, &val, 1);
        switch (kind) {
        case 1:
            ((u8 *)0x50700000)[(((s32)obj >> 8) & 0xFFF) * 0x60 + 0 + (slot & 31)] = val < 5 ? val : 0;
            break;
        case 2:
            ((u8 *)0x50700000)[(((s32)obj >> 8) & 0xFFF) * 0x60 + 32 + (slot & 31)] = val < 5 ? val : 0;
            break;
        case 3:
            ((u8 *)0x50700000)[(((s32)obj >> 8) & 0xFFF) * 0x60 + 64 + (slot & 31)] = val < 5 ? val : 0;
            break;
        }
        break;
    }
    case 2: {
        s32 slot;
        u8 kind;
        u8 item;
        s32 v;
        s32 name;
        s32 i;

        func_0053CB20(msg, &slot, 4);
        name = -1;
        snd = -1;
        func_0053CB20(msg, &kind, 1);
        func_0053CB20(msg, &item, 1);
        func_0053CB20(msg, &v, 4);
        switch (kind) {
        case 1:
            if (item) {
                d->a[slot] = item;
                name = D_L41_003814C0[item - 1];
                snd = D_L41_00381510[item - 1];
            }
            break;
        case 2:
            if (item) {
                d->b[slot] = item;
                name = D_L41_003814C0[item + 1];
                snd = D_L41_00381510[item + 1];
            }
            break;
        case 3:
            if (item) {
                d->c[slot] = item;
                name = D_L41_003814C0[item + 5];
                snd = D_L41_00381510[item + 5];
            }
            break;
        }
        d->active_since[slot] = v;
        if (kind == 0 && v == 0) {
            kind = 1;
            if (D_L41_0036D600.f594[0][slot]) kind = 2;
            if (D_L41_0036D600.f594[1][slot]) kind = 3;
            func_L41_0040F438(obj, slot, kind);
            func_L00_0061E8C8(slot);
        }
        if (snd != -1) {
            func_L00_0061E888(slot, kind - 1, snd);
        }
        {
        Hero *p;

        for (i = 0; p = &D_L41_00347AA0[i], i < *D_0021DDA4; i++) {
            if (p->team == slot && name != -1 && v > 0) {
                s32 amt = D_0021DFF0->f26;

                amt = (f32)amt * func_L41_0040F390(obj, p->team) + 0.5f;

                if (amt > 0) {
                    if (func_0011A700(func_0045E038(0x3267), 0x25)) {
                        char buf[0x80];
                        char *q;

                        func_0011D920(buf, "%s ", func_0045E038(name));
                        func_0011A5D0(buf, func_0045E038(0x3267));
                        q = func_00122160(buf, "%s");
                        if (q) q[1] = 'd';
                        func_0011D920(D_L41_00375950[p->net_slot], buf, amt);
                        func_L01_004C6030(p->net_slot, D_L41_00375950[p->net_slot]);
                    } else {
                        func_L01_004C6030(p->net_slot, func_0045E038(name));
                    }
                    func_0045D950(0x2F5D, 0x63E, 2);
                }
            }
        }
        }
        break;
    }
    case 3: {
        s32 slot;
        u8 kind;
        u8 item;
        s32 i;
        s32 enable;

        func_0053CB20(msg, &slot, 4);
        func_0053CB20(msg, &kind, 1);
        func_0053CB20(msg, &item, 1);
        if (slot != 10 && item != 0) {
            s32 other;

            snd = -1;
            enable = 1;
            other = -1;

            switch (kind) {
            case 1:
                D_L41_0036D600.f594[0][slot] = item;
                D_L41_0036D600.time[slot] = 0;
                d->active_since[slot] = 0;
                snd = D_L41_003814E8[item - 1];
                other = D_L41_00381510[item - 1];
                break;
            case 2:
                D_L41_0036D600.f594[1][slot] = item;
                D_L41_0036D600.time[slot] = 0;
                d->active_since[slot] = 0;
                snd = D_L41_003814E8[item + 1];
                other = D_L41_00381510[item + 1];
                break;
            case 3:
                D_L41_0036D600.f594[2][slot] = item;
                D_L41_0036D600.time[slot] = 0;
                d->active_since[slot] = 0;
                snd = D_L41_003814E8[item + 5];
                other = D_L41_00381510[item + 5];
                break;
            }
            if (other != -1) {
                func_L00_0061E888(slot, kind - 1, other);
            }
            func_L00_0061E8A8(slot, kind - 1);
            if (snd == -1) {
                enable = 0;
                goto done;
            }
                for (i = 0; i < *D_0021DDA4; i++) {
                    Hero *p = func_00510BE8(i);

                    if (p && p->team == slot) {
                        if (snd != -1) {
                            func_00496CB0(p->net_slot, snd);
                        }
                        switch (kind) {
                        case 1:
                            switch (item) {
                            case 1: func_0045D950(0x2F62, 0x643, 2); break;
                            case 2: func_0045D950(0x2F63, 0x644, 2); break;
                            }
                            break;
                        case 2:
                            switch (item) {
                            case 1: func_0045D950(0x2F64, 0x645, 2); break;
                            case 2: func_0045D950(0x2F66, 0x647, 2); break;
                            case 3:
                                if (D_0021DFF0->f2A == 1) {
                                    func_0045D950(0x3351, 0x79C, 2);
                                } else {
                                    func_0045D950(0x3352, 0x79D, 2);
                                }
                                break;
                            case 4: func_0045D950(0x2F65, 0x646, 2); break;
                            }
                            break;
                        case 3:
                            switch (item) {
                            case 1: func_0045D950(0x2F6A, 0x64B, 2); break;
                            case 2: func_0045D950(0x2F68, 0x649, 2); break;
                            case 3: func_0045D950(0x2F69, 0x64A, 2); break;
                            case 4: func_0045D950(0x2F67, 0x648, 2); break;
                            }
                            break;
                        }
                        D_L41_002212E8[p->net_slot] = D_00172160.time;
                        func_0045D950(0x2F5C, 0x63D, 2);
                    }
                }
                func_004E1F90(2, 0x10, obj);
        done:
            D_L41_002212F8[slot] = D_00172160.time;
            func_00473A88(obj, 1, -1);
        }
        break;
    }
    }
}
