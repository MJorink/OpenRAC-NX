/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* Deadlocked's queue of texture uploads, in C: hand-written assembly in the decompilation (ASM_FUNC in
 * src/game/00469968.c). It writes a transfer packet for each picture and each palette of the queue. The textures
 * themselves are drawn natively from the handles noted when they are queued (host/textures.c); the packets are kept
 * because the game reads back where the last one ends. What stands behind the disc's return belongs to no function.
 * Up Your Arsenal's func_003A02E8 is the same work with another entry (hand/frontbin_3A02E8.c). */
#include "common.h"
#include "vu0.h"

#define PACKET_SIZE 0x70

typedef struct {
    u32 palette;     /* 0x0: address, 0 for none */
    u8 paletteWidth; /* 0x4: its buffer's width, in units of 64 */
    u8 format;       /* 0x5: 0x13 for 256 colours or 0x14 for 16; bit 7 for a picture sent at half size, as colours */
    u16 paletteBase; /* 0x6 */
    u32 pixels;      /* 0x8: address, 0 for none */
    u16 shape;       /* 0xC: log2 of the width in the low byte, of the height in the high */
    u16 pixelBase;   /* 0xE */
} Upload;

extern u8 D_0021FDF0[0x50]; /* a packet's five quadwords that are not zero */
extern s32 D_00221204;      /* the number of entries */
extern u8 *D_00221E20;      /* where the next packet goes */
extern u8 D_00237940[];     /* the entries */

/* Lays the template down: its first four quadwords, a zero one, and the fifth. */
static void begin(u8 *packet, u32 base) {
    s32 i;

    for (i = 0; i < 4; i++) {
        *(vu0_q *)(packet + 16 * i) = *(vu0_q *)(D_0021FDF0 + 16 * i);
    }
    qzero(packet + 0x40);
    *(vu0_q *)(packet + 0x50) = *(vu0_q *)(D_0021FDF0 + 0x40);
    *(u32 *)(packet + 0x48) = 0x53;
    *(u16 *)(packet + 0x24) = base;
}

/* The tags around the data of `count` quadwords at `address`. */
static void finish(u8 *packet, u32 address, u32 count) {
    *(u32 *)(packet + 0x50) = count | 0x8000;
    qzero(packet + 0x60);
    *(u32 *)(packet + 0x64) = address;
    *(u32 *)(packet + 0x60) = 0x30000000 + count;
    *(u32 *)(packet + 0x6C) = 0x50000000 + count;
}

void func_00469968(void) {
    u8 *packet = D_00221E20;
    Upload *entry = (Upload *)D_00237940;
    s32 left;

    for (left = D_00221204; left != 0; left--, entry++) {
        u32 format = entry->format & 0x3F;
        u32 half = entry->format >> 7;
        u32 few = format - 0x13; /* 1 for 16 colours */
        u32 shape = entry->shape;

        if (few > 1) {
            continue;
        }

        if (entry->palette != 0) {
            begin(packet, entry->paletteBase);
            packet[0x27] = entry->paletteWidth;
            *(u32 *)(packet + 0x30) = 0x10 >> few;
            *(u32 *)(packet + 0x34) = 0x10 >> (few * 3);
            finish(packet, entry->palette, 0x40 >> (((entry->paletteWidth >> 1) + few * 4) & 31));
            packet += PACKET_SIZE;
        }

        if (entry->pixels != 0 && shape != 0) {
            u32 widthLog = shape & 0xFF;
            u32 width = 1u << (widthLog & 31);
            u32 height = 1u << ((shape >> 8) & 31);
            s32 wide = widthLog - (half ? 7 : 6);
            u32 count = (height << (widthLog & 31)) >> (few + 4);

            begin(packet, entry->pixelBase);
            packet[0x27] = half ? few * 2 : format;
            if (wide > 0) {
                packet[0x26] = 1u << (wide & 31);
            }
            *(u32 *)(packet + 0x30) = width >> half;
            *(u32 *)(packet + 0x34) = height >> half;

            /* With less than a quadword of pixels the packet stays unfinished and the next one is written over it. */
            if (count != 0) {
                finish(packet, entry->pixels, count);
                packet += PACKET_SIZE;
            }
        }
    }

    D_00221E20 = packet;
}
