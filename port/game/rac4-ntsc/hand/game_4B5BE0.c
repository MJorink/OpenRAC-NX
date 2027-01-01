/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* A row of the controller options in the pause menu. Its option is read by mode and slot, not by an offset,
 * which the port's rows past ten do not have (mp/wide.json). */
void func_004B5BE0(s32 context)
{
    u32 state = (u32)D_003098F0 + (u32)context * 0x1F8u;
    Hero *player = func_00510BE8(context);
    char *text = (char *)(state + 0xD4);
    u32 slot = (u32)player->player_index * 4u;
    const char *format = D_0021F838;
    s32 item = *(s32 *)((u32)D_001711D0 + slot);
    const char *label = func_0045E038(0x3162);
    s32 percent = (s32)((u32)((s32 (*)[10])D_00171EF0)[item][slot / 4] * 100u) / 64;

    func_0011D920(text, format, label, percent);
}
