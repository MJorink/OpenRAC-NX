/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* The first frame of moby class 4400: its size over 1024 times the square root of two, kept at +0x10, then state 1. The
 * decompilation holds the doubles in ints and pointers, which on the console keep a register's 64 bits and here do not. */
void func_L19_0041C3D8(void *moby)
{
    char *vars = *(char **)((char *)moby + 0x68);
    double size, across;

    if (*(unsigned char *)((char *)moby + 0x20) != 0)
        return;
    size = ((double (*)(float))func_001234F0)(*(float *)((char *)moby + 0xC));
    across = ((double (*)(double, double))func_00122B00)(((double (*)(double))func_00131430)(2.0), 1024.0);
    *(float *)(vars + 0x10) = ((float (*)(double))func_00123298)(((double (*)(double, double))func_00122DA8)(size, across));
    ref_L19_0041C3D8_00(moby, 1, -1);
}
