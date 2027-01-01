/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * find_fde (0x01E98D60): the record of the frame that has the code at `pc`. The matching C names the
 * lock that libgcc takes on systems with threads, which has no place in the executable: the lock is empty
 * here. The rest, with the declarations above, is the matching C. */
fde* func_01E98D60(void* pc) {
    struct object* ob;
    unsigned int lo, hi;

    for (ob = __frame_info_list; ob; ob = ob->next) {
        if (ob->pc_begin == 0) {
            func_01E98C20(ob);
        }

        if (pc >= ob->pc_begin && pc < ob->pc_end) {
            break;
        }
    }

    if (ob == 0) {
        return 0;
    }

    /* A binary search. */
    for (lo = 0, hi = ob->count; lo < hi;) {
        unsigned int i = (lo + hi) / 2;
        fde* f = ob->fde_array[i];

        if (pc < f->pc_begin) {
            hi = i;
        } else if (pc >= f->pc_begin + f->pc_range) {
            lo = i + 1;
        } else {
            return f;
        }
    }

    return 0;
}
