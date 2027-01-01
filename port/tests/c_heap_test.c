/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The C library's heap in a block of its own (rac1/host/c_heap.c, PAL's table): the first sbrk
 * leaves the disc's place for it (0x1FF8000, under Rilgar's effect particles), the heap grows and
 * shrinks inside the block, and past the block, or without one, sbrk fails and moves nothing.
 */
#include <stdio.h>
#include <stdlib.h>

#include "../game/rac1/host/c_heap.c"
#define CHECK(c)                                                                                   \
    do {                                                                                           \
        if (!(c)) {                                                                                \
            fprintf(stderr, "%d: %s\n", __LINE__, #c);                                             \
            exit(1);                                                                               \
        }                                                                                          \
    } while (0)

enum {
    DISC_HEAP = 0x1FF8000, /* where the disc's data starts the heap */
    BLOCK = 0xA0000        /* the block the test hands out */
};

/* Guest memory: the first 2 MB at their addresses. */
static unsigned char ram[0x200000];
uint8_t* openrac_guest_base = ram;

static gaddr block; /* What openrac_guest_block answers; 0 for no room. */

/* The mods' memory: the one block the test set. */
gaddr openrac_guest_block(const char* owner, const char* name, uint32_t size, uint32_t align) {
    CHECK(owner != NULL && name != NULL);
    CHECK(size == C_HEAP_SIZE && align == C_HEAP_ALIGN);
    return block;
}

/* The game's sbrk (func_00119110), with the console's 32 MiB as EndOfHeap. */
int func_00119110__game(int increment) {
    const gaddr old = GREF(gaddr, HEAP_BREAK);
    const gaddr next = old + (gaddr)increment;

    /* The game's C sets errno to ENOMEM here. */
    if (next > GUEST_RAM_SIZE) {
        return -1;
    }

    GREF(gaddr, HEAP_BREAK) = next;
    return (int)old;
}

int main(void) {
    /* No block: refused, and the heap's end stays the disc's. */
    GREF(gaddr, HEAP_BREAK) = DISC_HEAP;
    CHECK(func_00119110(0x1000) == -1);
    CHECK(GREF(gaddr, HEAP_BREAK) == DISC_HEAP);

    /* The first call moves the heap into its block, and the next goes on from there. */
    block = BLOCK;
    CHECK(func_00119110(0x1000) == BLOCK);
    CHECK(func_00119110(0x5000) == BLOCK + 0x1000);
    CHECK(func_00119110(0) == BLOCK + 0x6000);

    /* malloc_trim gives memory back with a negative increment, but not below the block. */
    CHECK(func_00119110(-0x2000) == BLOCK + 0x6000);
    CHECK(func_00119110(-0x5000) == -1);
    CHECK(GREF(gaddr, HEAP_BREAK) == BLOCK + 0x4000);

    /* Up to the block's last byte, and not one more. */
    CHECK(func_00119110(C_HEAP_SIZE - 0x4000) == BLOCK + 0x4000);
    CHECK(func_00119110(1) == -1);
    CHECK(func_00119110(INT_MAX) == -1);
    CHECK(GREF(gaddr, HEAP_BREAK) == BLOCK + C_HEAP_SIZE);

    puts("c_heap: ok");
    return 0;
}
