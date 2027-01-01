/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */

/*
 * Up Your Arsenal's LoadExecPS2 (game/rac3-pal/host/exec.c): from the game to the multiplayer program and
 * back, each with the arguments it is given in crt0's block; another program of the disc is not started and
 * the one that asked goes on. No byte of the game. */
#include "game/rac3-pal/host/exec.h"

#include <setjmp.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "openrac/guest.h"
#include "rac3_version.h"

#if defined(_WIN32)
#include <windows.h>
#else
#include <sys/mman.h>
#endif

#define BLOCK 0x001BD300u
#define PATH 0x00171830u
#define ARGV 0x00200000u
#define STRINGS 0x00200100u
#define OPTIONS (GUEST_STACK_TOP - 0x40u)

uint8_t* openrac_guest_base;

static char loaded[160];

#define CHECK(ok)                                                                                  \
    do {                                                                                           \
        if (!(ok)) {                                                                               \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #ok);                               \
            exit(1);                                                                               \
        }                                                                                          \
    } while (0)

uint32_t openrac_program_load(const char* path, const char* game) {
    CHECK(strcmp(game, "rac3") == 0);
    snprintf(loaded, sizeof loaded, "%s", path);
    return 0x00100008u;
}

static const char* argument(int k) {
    return (const char*)G(GREF(gaddr, BLOCK + 4u + 4u * (gaddr)k));
}

static void ask(const char* path) {
    snprintf((char*)G(PATH), 64, "%s", path);
    rac3_load_exec(PATH, 2, ARGV);
}

/* The console's memory and the port's own, at their places in 4 GB of addresses. */
static uint8_t* reserve(void) {
    const size_t size = (size_t)GUEST_PORT + GUEST_PORT_SIZE;
#if defined(_WIN32)
    uint8_t* const at = VirtualAlloc(NULL, size, MEM_RESERVE, PAGE_READWRITE);

    CHECK(at != NULL && VirtualAlloc(at, GUEST_RAM_SIZE, MEM_COMMIT, PAGE_READWRITE) != NULL);
    CHECK(VirtualAlloc(at + GUEST_PORT, GUEST_PORT_SIZE, MEM_COMMIT, PAGE_READWRITE) != NULL);
    return at;
#else
    void* const at =
        mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON | MAP_NORESERVE, -1, 0);

    CHECK(at != MAP_FAILED);
    return at;
#endif
}

int main(void) {
    static volatile int asked;

    openrac_guest_base = reserve();

    CHECK(rac3_exec_program() == RAC3_EXEC_BOOT);
    rac3_exec_write_arguments(BLOCK);
    CHECK(GREF(int32_t, BLOCK) == 0);

    strcpy((char*)G(STRINGS), "multi");
    /* The game writes its settings in 0x00398128's frame, so on the port's game stack. */
    strcpy((char*)G(OPTIONS), "BOPT=0102");
    GREF(gaddr, ARGV) = STRINGS;
    GREF(gaddr, ARGV + 4u) = OPTIONS;

    if (setjmp(*rac3_exec_jump()) == 0) {
        ask("cdrom0:\\NETGUI\\NTGUI.ELF;1");
        CHECK(rac3_exec_program() == RAC3_EXEC_BOOT);
        asked = 1;
        ask("cdrom0:\\I5BOOTN.ELF;1");
        CHECK(!"the program that asked came back");
    }

    if (asked == 1) {
        CHECK(rac3_exec_program() == RAC3_EXEC_MULTIPLAYER);
        rac3_exec_write_arguments(BLOCK);
        CHECK(GREF(int32_t, BLOCK) == 3);
        CHECK(strcmp(argument(0), "cdrom0:\\I5BOOTN.ELF;1") == 0);
        CHECK(strcmp(argument(1), "multi") == 0 && strcmp(argument(2), "BOPT=0102") == 0);

        asked = 2;
        ask("cdrom0:\\" RAC3_BOOT_FILE ";1");
        CHECK(!"the program that asked came back");
    }

    CHECK(asked == 2 && rac3_exec_program() == RAC3_EXEC_BOOT);
    CHECK(rac3_exec_load_program(RAC3_BOOT_FILE) == 0x00100008u);
    CHECK(strcmp(loaded, "programs/" RAC3_BOOT_FILE ".records") == 0);
    return 0;
}
