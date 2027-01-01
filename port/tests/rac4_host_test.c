/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Pins Deadlocked's host C (game/rac4-ntsc/host) for its conventions refactor: the VIF0 and VIF1
 * sends of dma.c, the program break of heap.c, the startup of entry.c and the VU0 sine of trig.c.
 * The guest memory is a small array, the game's own functions are stand-ins that record their
 * calls, and no disc is read. The resident VU0 programs (vu0_programs.c) are checked with it. The expected values are the addresses and words the files write,
 * and for trig.c the C library's sine within the series' error.
 */
#include <math.h>
#include <setjmp.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "openrac/ee.h"
#include "openrac/game_lib.h"
#include "openrac/guest.h"

/* The functions under test, by the names hostgen binds them by. */
void func_004E7450(int chain);
int func_00139DA0(gaddr channel, gaddr chain);
gaddr func_00126B80(void);
gaddr func_00127298(int increment);
int func_0012D580(void);
int func_0012DD90(void);
int func_0012DC30(int which);
int func_001275F0(void);
int func_001574E8(void);
float func_00453928(float angle);
float func_00453940(float angle);
void func_0013C518(gaddr out, gaddr in, float angle);
void rac4_vu0_sine_cosine(void);
void rac4_vu0_cosine(void);
void rac4_vu0_sine(void);
void rac4_vu0_quaternion_rows(void);
void rac4_vu0_arc_sine(void);

/* The vector unit's registers, which the runtime holds in a game's program. */
openrac_vu0_state openrac_vu0;

/* Guest memory up to just past the wait word at 0x002206E8. */
static uint8_t memory[0x00220800];
uint8_t* openrac_guest_base = memory;
gaddr openrac_guest_sp = 0x01FF0000u;

/* The guest words the files read and write, as dma.c, heap.c and entry.c name them. */
#define WAIT_MASK 0x002206E8u
#define BREAK 0x0016468Cu
#define REENT 0x00163E74u
#define ERRNO_AT 0x00100000u
#define ARGUMENTS 0x001BD300u

/* The heap's end: SetupHeap(0x01F38000, 0xC6500) in heap.c's file comment. */
#define HEAP_END (0x01F38000u + 0x000C6500u)

/* Fails the program with the line of the check that did not hold. */
static void check(int ok, int line) {
    /* The first failure ends the run, so the line printed is the one to look at. */
    if (!ok) {
        fprintf(stderr, "rac4 host check failed at line %d\n", line);
        exit(1);
    }
}

#define CHECK(value) check((value), __LINE__)

/* Reads the guest word at `address`. */
static uint32_t word(gaddr address) {
    uint32_t value = 0;

    memcpy(&value, memory + address, sizeof value);
    return value;
}

/* Writes `value` to the guest word at `address`. */
static void set_word(gaddr address, uint32_t value) {
    memcpy(memory + address, &value, sizeof value);
}

/* The order entry.c ran the game's startup steps in, one letter a step, and their arguments. */
static char steps[8];
static int step_count;
static int cache_argument = -1, callback_argument = -1;
static int main_count = -1, main_entries = -1;

/* Records a step of the startup in `steps`. */
static void record_step(char step) {
    /* The array keeps the first seven steps and its terminator. */
    if (step_count < (int)sizeof steps - 1) {
        steps[step_count++] = step;
    }
}

/* Stands in for the loader's work, which reads the disc's files. */
void rac4_load_boot_program(void) {
    record_step('l');
}

/* Stands in for the game's first startup step. */
int func_0012D690(void) {
    record_step('a');
    return 0;
}

/* The card library's switch (common/lib/mc.c), which the entry turns on. */
int openrac_lib_card_announced;

/* Another program is never asked for here (exec.c): the entry arms its return and starts. */
jmp_buf* openrac_load_exec_jump(void) {
    static jmp_buf entry;

    return &entry;
}

void rac4_exec_reload(void) {
    CHECK(0);
}

/* Stands in for the game's cache step, recording `cache`. */
void func_00126E20(int cache) {
    record_step('b');
    cache_argument = cache;
}

/* Stands in for the game's callback registration, recording `callback`. */
int func_0011EAD0(int callback) {
    record_step('c');
    callback_argument = callback;
    return 0;
}

static int options_installed;

/* The options' part of the port, started before the main loop. */
void rac4_play_host_install(void) {}

void rac4_play_install(void) {}

void rac4_tools_install(void) {}

void rac4_camera_latch_install(void) {}

void rac4_walk_install(void) {}

void rac4_players_install(void) {}

void rac4_scene_sound_install(void) {}

void rac4_text_check_install(void) {}

void rac4_options_restarted(void) {
    CHECK(0);
}

void rac4_options_install(void) {
    options_installed = 1;
}

/* Stands in for the game's main loop, recording its arguments; returns a value to pass through. */
int func_00157C58(int count, int entries) {
    record_step('d');
    main_count = count;
    main_entries = entries;
    return 0x5A;
}

/* The hardware sends reach nothing: no word of the game's changes. */
static void test_sends(void) {
    set_word(WAIT_MASK, 0x7u);
    func_004E7450(0x00200000);
    CHECK(func_00139DA0(0x10009000u, 0x00300000u) == 0);
    CHECK(word(WAIT_MASK) == 0x7u);
}

/* The break moves by the increment and returns the old break, up to the heap's end and no
 * further; a refused move sets errno to 12 and returns all ones. */
static void test_program_break(void) {
    CHECK(func_00126B80() == HEAP_END);

    set_word(BREAK, 0x01F00000u);
    CHECK(func_00127298(0x100) == 0x01F00000u && word(BREAK) == 0x01F00100u);
    CHECK(func_00127298(-0x100) == 0x01F00100u && word(BREAK) == 0x01F00000u);

    set_word(BREAK, HEAP_END - 0x10u);
    CHECK(func_00127298(0x10) == HEAP_END - 0x10u && word(BREAK) == HEAP_END);

    set_word(REENT, ERRNO_AT);
    set_word(ERRNO_AT, 0);
    CHECK(func_00127298(1) == UINT32_MAX);
    CHECK(word(BREAK) == HEAP_END && word(ERRNO_AT) == 12u);
}

/* The startup runs the game's three steps in order, then its main loop with crt0's argc and argv,
 * and returns what the loop returns; the left-out kernel steps answer 0. */
static void test_startup(void) {
    set_word(ARGUMENTS, 3u);
    CHECK(func_001574E8() == 0x5A);
    CHECK(strcmp(steps, "labcd") == 0);
    CHECK(cache_argument == 0 && callback_argument == 0x00131960);
    CHECK(main_count == 3 && main_entries == 0x001BD304);

    CHECK(func_0012D580() == 0 && func_0012DD90() == 0);
    CHECK(func_0012DC30(5) == 0 && func_001275F0() == 0);
    CHECK(strcmp(steps, "labcd") == 0);
}

/* The VU0 sine and cosine follow the C library's within the series' error over [-pi, pi], the
 * sine of 0 is 0 exactly, and an angle well past pi is not brought back into range. */
static void test_sine(void) {
    /* The angles: both ends, the quarter turns and points between them. */
    static const float angles[] =
        {-3.14159f, -2.5f, -1.5707963f, -0.75f, 0.0f, 0.3f, 1.0f, 1.5707963f, 2.0f, 3.0f};

    CHECK(func_00453940(0.0f) == 0.0f);

    /* Each angle against the C library's sine and cosine. */
    for (size_t i = 0; i < sizeof angles / sizeof angles[0]; ++i) {
        const float angle = angles[i];

        /* 1e-5 is above the error of the four-term series and the PS2's float rounding. */
        CHECK(fabsf(func_00453940(angle) - sinf(angle)) < 1e-5f);

        CHECK(fabsf(func_00453928(angle) - cosf(angle)) < 1e-5f);
    }

    /* Past the range the series is not reduced: the cosine of 7 comes out below -1 (measured). */
    CHECK(func_00453928(7.0f) < -1.0f);
}

/* The resident programs against the C library: the sines, the arc sine, and a quaternion's rows,
 * which turn a quarter about z as the rotation does. */
static void test_vu0_programs(void) {
    static const float angles[] = {-3.0f, -1.2f, 0.0f, 0.4f, 1.5f, 3.0f};
    float* v = openrac_vu0.vf[15];

    /* Each entry that gives sines, at each angle. */
    for (size_t i = 0; i < sizeof angles / sizeof angles[0]; ++i) {
        const float angle = angles[i];

        v[0] = angle;
        rac4_vu0_sine_cosine();
        CHECK(fabsf(v[0] - sinf(angle)) < 1e-5f && fabsf(v[1] - cosf(angle)) < 1e-5f);

        v[0] = angle;
        rac4_vu0_cosine();
        CHECK(fabsf(v[0] - cosf(angle)) < 1e-5f && fabsf(v[1] - sinf(angle)) < 1e-5f);

        v[0] = v[1] = v[2] = v[3] = angle;
        rac4_vu0_sine();
        CHECK(fabsf(v[2] - sinf(angle)) < 1e-5f);
        /* The lane w folds about 1 +- pi, so it is a sine from (1 - pi) / 2 to pi / 2. */
        CHECK(angle < -1.07f || angle > 1.5707963f || fabsf(v[3] - sinf(angle)) < 1e-5f);

        v[0] = sinf(angle);
        rac4_vu0_arc_sine();
        /* The cubic's own error is below 1e-4 (measured). */
        CHECK(fabsf(v[0] - asinf(sinf(angle))) < 1e-3f);
    }

    v[0] = v[1] = 0.0f;
    v[2] = v[3] = sqrtf(0.5f);
    rac4_vu0_quaternion_rows();
    const float (*rows)[4] = (const float (*)[4])openrac_vu0.vf[27];

    CHECK(fabsf(rows[0][0]) < 1e-5f && fabsf(rows[0][1] + 1.0f) < 1e-5f);
    CHECK(fabsf(rows[1][0] - 1.0f) < 1e-5f && fabsf(rows[1][1]) < 1e-5f);
    CHECK(fabsf(rows[2][2] - 1.0f) < 1e-5f && fabsf(rows[2][0]) < 1e-5f);
}

/* Synthetic series at x = 1/2 gives cosine 1/4. The cut root of 15/16 is one
 * float below the nearest, so check the exact rows even for the in-place turn. */
static void test_turn_z(void) {
    const float k[4] = {-32, 8, -2, -1.5f};
    const float angle = 0x1.921fb6p+0f - 0.5f;
    const float s = 0x1.efbdeap-1f;
    const float start[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 2, 3, 1};
    const float right[16] = {0.25f, s, 0, 0, -s, 0.25f, 0, 0, 0, 0, 1, 0, -2 * s, 0.5f, 3, 1};
    const float left[16] = {0.25f, -s, 0, 0, s, 0.25f, 0, 0, 0, 0, 1, 0, 2 * s, 0.5f, 3, 1};
    const gaddr a = 0x00200000u, b = a + sizeof start;
    memcpy(G(0x00167C70u), k, sizeof k);
    memcpy(G(a), start, sizeof start);
    func_0013C518(b, a, angle);
    CHECK(memcmp(G(b), right, sizeof right) == 0);
    CHECK(memcmp(G(a), start, sizeof start) == 0);
    func_0013C518(a, a, -angle);
    CHECK(memcmp(G(a), left, sizeof left) == 0);
}

int main(void) {
    test_sends();
    test_program_break();
    test_startup();
    test_sine();
    test_turn_z();
    test_vu0_programs();

    return 0;
}
