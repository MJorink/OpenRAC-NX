/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* Writes the start of a constructed BER value of unknown length, or an empty one when no element of the template
 * ends it. The matching C drops the writer's result, which its caller stops on (rac3 func_L39_00510A78). */
s32 func_0040E5F8(Ctx *c, s32 tag, MenuToken *e) {
    u32 n;
    u32 i = 0;

    func_0040A9D0(&n, e);
    while (i < n && !(e[i].flags & 0x4000)) {
        i++;
    }
    if (i < n) {
        s8 head[2];

        head[0] = tag;
        head[1] = 0x80;
        return c->sink->vt->fn(c->sink, head, 2);
    }
    return ((s32 (*)(Ctx *, s32, s32, void *, s32))func_0040A810)(c, tag, 0, &D_003CD3E0, 0);
}
