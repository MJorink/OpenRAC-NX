/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Deadlocked's pad and sound wrappers against fakes of the host's calls: the pad packets they
 * write and the sound commands they pass on. Native API contracts only; no disc, SDK files,
 * window or IOP. The expected packets follow the pad protocol as the wrappers write it. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../game/rac4-ntsc/host/mp_probe.h"
#include "openrac/game_host.h"
#include "openrac/game_lib.h"
#include "openrac/guest.h"
#include "openrac/sound_engine.h"

/* The host's pad and sound wrappers for Deadlocked, at the game's function addresses. */
int func_0013B1D0(int);
int func_0013B460(void);
int func_0013B628(int, int, int);
int func_0013B810(int, int);
int func_0013BA20(int, int, int);
int func_0013BA98(int, int);
int func_0013BBD0(int, int);
int func_0013BC30(int, int, int, int);
int func_0013BD50(int, int, int, int);
int func_0013BE88(int, int, int, int);
int func_0013BF40(int, int, int);
int func_0013C008(int, int, int);
int func_0013C210(int, int);
int func_00158A30(int, int, int);
int func_00158C60(int, int, int, int, long long);
int func_00157F98(void);
int func_00159258(int, int, int, int, int, int, int, int, int, int, int, long long);

/* Guest memory the packets and sound commands are written in, up to the views' cameras. */
static uint8_t memory[0x230000];
uint8_t* openrac_guest_base = memory;
/* The fake pad's state: buttons (active low), the four stick bytes and whether port 0 is in. */
static uint16_t sample_buttons = 0xFFFF;
static const uint8_t sample_sticks[4] = {17, 34, 51, 68};
static int sample_connected = 1;
static int press_cross;

/* Deadlocked's own sound command numbers the host handles in place. */
enum {
    RAC4_SND_SET_MASTER_VOLUME = 0x9,
    RAC4_SND_STOP_ALL_SOUNDS = 0x18
};

/* What the fakes saw: calls, the last command and its arguments, the last callback, the motors. */
static int sound_starts, sound_commands, shared_flushes;
static int volume_calls, stop_all_calls;
static int32_t last_volume_group, last_volume;
static int ducker_calls;
static int32_t last_ducker[6];
static uint32_t last_sound_command, last_sound_size;
static const void* last_sound_data;
static int callback_calls, callback_last_reply;
static long long callback_last_userdata;
static int motor_port = -1, motor_small = -1, motor_large = -1;

/* No bank is loaded here. */
unsigned int openrac_lib_snd_BankLoadByLoc(int sector, int offset) {
    (void)sector;
    (void)offset;

    return 0;
}

/* The shared client's start over (common/lib/snd.c), which LoadExecPS2 alone asks for. */
void openrac_snd_client_reset(void) {}

/* Stops the test with `line` when `ok` is false. */
static void check(int ok, int line) {
    /* A failure ends the test at once. */
    if (!ok) {
        fprintf(stderr, "RAC4 native I/O contract failed at line %d\n", line);
        exit(1);
    }
}

/* Checks `value` at the line it is written on. */
#define CHECK(value) check((value), __LINE__)

/* Fills in the pad's state; returns whether `port` is the connected port 0. */
int openrac_game_pad(int port, uint16_t* buttons, uint8_t analog[4]) {
    *buttons = sample_buttons;
    memcpy(analog, sample_sticks, sizeof sample_sticks);
    return port == 0 && sample_connected;
}

/* The probe's Cross press: active low, with its pressure before the mode clears it. */
void rac4_mp_probe_pad(uint8_t packet[32]) {
    CHECK(packet[2] == (uint8_t)sample_buttons && packet[3] == (uint8_t)(sample_buttons >> 8));

    if (press_cross) {
        packet[3] &= 0xBF;
        packet[14] = 0xFF;
    }
}

/* Records the motor speeds the game set for `port`. */
void openrac_game_set_motors(int port, int small, int large) {
    motor_port = port;
    motor_small = small;
    motor_large = large;
}

/* Takes the report after the mods with no change. */
void openrac_game_pad_after_mods(int port, uint8_t* report, int size) {
    (void)port;
    (void)report;
    (void)size;
}

/* Counts a start of the sound system. */
int openrac_lib_snd_StartSoundSystem(void) {
    sound_starts++;
    return 0;
}

/* The library's own answers: none are waiting here. */
int openrac_lib_snd_Pump(void) {
    return 0;
}

/* Counts a flush of the shared sound commands. */
int openrac_lib_snd_FlushSoundCommands(void) {
    shared_flushes++;
    return 0;
}

/* Record the last guest callback arguments for the flush assertions. */
static void test_sound_callback(int reply, long long userdata) {
    callback_calls++;
    callback_last_reply = reply;
    callback_last_userdata = userdata;
}

/* Returns the test's sound callback, the only guest function the test hands out (at 0x200). */
openrac_host_fn openrac_guest_function(gaddr address) {
    CHECK(address == 0x200u);
    return (openrac_host_fn)test_sound_callback;
}

/* A campaign online, for test_own_hearing alone (rac4_coop_offline.c), and what it was asked. */
extern int rac4_test_coop_on;
static int heard_calls, measured;
static int32_t heard_volume, heard_share;
static uint32_t heard_sound;
static gaddr heard_slot, heard_place, heard_from;

/* The second player sits here. A local game has no hero of its own computer. */
int rac4_coop_own(void) {
    CHECK(rac4_test_coop_on);
    return 1;
}

/* No level lies elsewhere here. */
gaddr openrac_relocate_level_data(int from, gaddr a) {
    CHECK(from == 0);
    return a;
}

/* A sound's volume for this computer's hero. */
void openrac_sound_heard(uint32_t sound, int32_t volume) {
    CHECK(rac4_test_coop_on);
    heard_calls++;
    heard_sound = sound;
    heard_volume = volume;
}

/* How loud a listener hears a sound, in 1024ths. */
int func_004E0248(gaddr slot, gaddr place, gaddr listener, int a3) {
    CHECK(rac4_test_coop_on && a3 == 1);
    measured++;
    heard_slot = slot;
    heard_place = place;
    heard_from = listener;
    return heard_share;
}

/* Records a ducker. */
void openrac_sound_set_ducker(
    uint32_t index, int32_t source, uint32_t targets, int32_t level, int32_t down, int32_t up
) {
    const int32_t set[6] = {(int32_t)index, source, (int32_t)targets, level, down, up};

    memcpy(last_ducker, set, sizeof set);
    ducker_calls++;
}

/* Records a sound command and returns a handle for the two commands that give one. */
uint32_t openrac_sound_command(uint32_t command, const void* data, uint32_t size) {
    CHECK(
        command == OPENRAC_SND_PLAY_VOL_PAN_PMPB || command == OPENRAC_SND_SET_SOUND_PARAMS
        || command == OPENRAC_SND_SET_REVERB_EX
    );
    last_sound_command = command;
    last_sound_data = data;
    last_sound_size = size;
    sound_commands++;
    /* The play and parameter commands answer with a handle; the reverb command with 0. */
    return (command == OPENRAC_SND_PLAY_VOL_PAN_PMPB || command == OPENRAC_SND_SET_SOUND_PARAMS)
               ? 0x12345678u
               : 0u;
}

/* Capture Deadlocked's direct calls to the mixer. */
void openrac_sound_set_master_volume(int32_t group, int32_t volume) {
    volume_calls++;
    last_volume_group = group;
    last_volume = volume;
}

/* Counts a stop of every sound. */
void openrac_sound_stop_all(void) {
    stop_all_calls++;
}

/* The stopped groups and the playback mode. */
static uint32_t last_stopped_groups;
static int32_t last_playback_mode;

void openrac_sound_stop_groups(uint32_t groups) {
    last_stopped_groups = groups;
}

void openrac_sound_set_playback_mode(int32_t mode) {
    last_playback_mode = mode;
}

/* Takes a sound bank and loads nothing. */
uint32_t openrac_sound_load_bank(const void* data, size_t size) {
    (void)size;
    return data == memory + 256 ? 0x51u : 0u;
}

/* A stream's handle, and what the fakes of the disc, the banks and the streams were given last. */
#define STREAM 0x40000001
static uint32_t disc_sector, disc_offset, unloaded;
static int stream_right, stream_left;

/* The bank file at sector 9: its two words, then the rows of two classes, their banks 0x248 and 0x1014
 * bytes in, and no more. */
int openrac_disc_read(uint64_t offset, void* dst, uint64_t size) {
    static const uint32_t rows[8] =
        {0x248u, 0u, 0x1094u, 0x248u, 0xDC0u, 0x1087u, 0x1000u + 0x14u, 0x800u};

    CHECK(offset == 9u * 2048u && size == 0x248u);
    memset(dst, 0xFF, (size_t)size);
    memcpy(dst, rows, sizeof rows);

    return 1;
}

uint32_t openrac_sound_load_bank_from_disc(uint32_t sector, uint32_t offset) {
    disc_sector = sector;
    disc_offset = offset;
    return 0x52u;
}

void openrac_sound_unload_bank(uint32_t bank) {
    unloaded = bank;
}

int openrac_sound_playing(uint32_t sound) {
    return sound == 3u;
}

/* How many tracks the stream still has, the one playing with them. */
static int32_t stream_tracks = 1;

int openrac_stream_live(uint32_t stream) {
    return stream == STREAM && stream_tracks > 0;
}

int32_t openrac_stream_track_count(uint32_t stream) {
    return stream == STREAM ? stream_tracks : 0;
}

void openrac_stream_stop(uint32_t stream) {
    (void)stream;
}

int openrac_lib_snd_PlayVAGStreamTwoParts_CB(
    int right,
    int left,
    int a2,
    int a3,
    int volume,
    int pan,
    int group,
    int queue_on,
    int a8,
    int flags,
    int callback,
    long long argument
) {
    (void)a2, (void)a3, (void)volume, (void)pan, (void)group, (void)queue_on, (void)a8;
    (void)flags, (void)callback, (void)argument;
    stream_right = right;
    stream_left = left;

    return 1;
}

/* In a campaign online a sound goes out as the own hero hears it, and only the game's own sounds do. */
static void test_own_hearing(void) {
    enum {
        SLOT = 0x1D2200 + 0x2C0 + 3 * 0x80,
        KIND = 0x1000,
        DIM = 0x22CEE0,
        OWN_CAMERA = 0x22CA80 + 0x470
    };

    const int play = OPENRAC_SND_PLAY_VOL_PAN_PMPB, change = OPENRAC_SND_SET_SOUND_PARAMS;

    GREF(uint32_t, SLOT + 4) = KIND;
    GREF(int16_t, SLOT + 0xC) = 800;
    GREF(float, SLOT + 0x28) = 5.0f;
    heard_share = 256;

    /* A local game's stay as the game sets them: the fakes above stop the test. */
    CHECK(func_00158C60(play, 8, 16, 0, SLOT) == 1 && heard_calls == 0);

    rac4_test_coop_on = 1;
    /* A quarter as loud from where the second player's camera is. */
    CHECK(func_00158C60(play, 8, 16, 0, SLOT) == 1 && heard_calls == 1 && measured == 1);
    CHECK(heard_sound == 0x12345678u && heard_volume == 200);
    CHECK(heard_slot == SLOT && heard_place == SLOT + 0x20 && heard_from == OWN_CAMERA);
    /* The same when the game changes it, and silent out of his hearing. */
    heard_share = 0;
    CHECK(func_00158C60(change, 8, 16, 0, SLOT) == 1 && heard_calls == 2 && heard_volume == 0);
    /* One heard everywhere has its whole volume. */
    GREF(uint32_t, SLOT + 0x54) = 0x10u;
    CHECK(func_00158C60(play, 8, 16, 0, SLOT) == 1 && heard_volume == 800 && measured == 2);
    /* A level that dims halves it, but not below the ground, nor a sound that is left alone. */
    GREF(int32_t, DIM) = 1;
    CHECK(func_00158C60(play, 8, 16, 0, SLOT) == 1 && heard_volume == 400);
    GREF(float, SLOT + 0x28) = -5.0f;
    CHECK(func_00158C60(play, 8, 16, 0, SLOT) == 1 && heard_volume == 800);
    GREF(float, SLOT + 0x28) = 5.0f;
    memory[KIND + 0x19] = 4;
    CHECK(func_00158C60(play, 8, 16, 0, SLOT) == 1 && heard_volume == 800);
    /* Between two slots, past the table, a slot without a sound, another command: not asked. */
    heard_calls = 0;
    CHECK(func_00158C60(play, 8, 16, 0, SLOT + 4) == 1);
    CHECK(func_00158C60(play, 8, 16, 0, 0x1D2200 + 0x2C0 + 52 * 0x80) == 1);
    CHECK(func_00158C60(play, 8, 16, 0, SLOT + 0x80) == 1);
    CHECK(func_00158C60(OPENRAC_SND_SET_REVERB_EX, 20, 16, 0, SLOT) == 1 && heard_calls == 0);
    rac4_test_coop_on = 0;
}

/* Checks the pad calls, the pressure and motor packets, the sound transport and Astrm requests. */
int main(void) {
    uint8_t* packet = memory + 16;

    CHECK(func_0013B1D0(0) == 1);
    CHECK(func_0013BA98(0, 0) == 99);
    CHECK(func_0013B628(-1, 0, 0) == 0);
    CHECK(func_0013B628(0, 1, 0) == 0);
    CHECK(func_0013B628(0, 0, 0) == 1);
    CHECK(func_0013BA98(0, 0) == 6);
    CHECK(func_0013BA98(0, 1) == 99);
    CHECK(func_0013BD50(0, 0, 4, -1) == 2);
    CHECK(func_0013BD50(0, 0, 4, 0) == 4);
    CHECK(func_0013BD50(0, 0, 4, 1) == 7);
    memset(memory, 0xA5, 2048);
    CHECK(func_0013BA20(0, 0, 16) == 32);
    CHECK(packet[0] == 0 && packet[1] == 0x41);
    CHECK(packet[2] == 0xFF && packet[3] == 0xFF);
    CHECK(memory[15] == 0xA5 && memory[48] == 0xA5);
    press_cross = 1;
    CHECK(func_0013BA20(0, 0, 16) == 32 && packet[3] == 0xBF && packet[14] == 0);
    press_cross = 0;
    CHECK(func_0013BE88(0, 0, 1, 3) == 1);
    CHECK(func_0013BBD0(0, 0) == 0);
    CHECK(func_0013BA20(0, 0, 16) == 32 && packet[1] == 0x73);
    CHECK(memcmp(packet + 4, sample_sticks, 4) == 0);

    /* The rest of the packet stays clear. */
    for (int i = 8; i < 32; i++) {
        CHECK(packet[i] == 0);
    }

    CHECK(func_0013C210(0, 0) == 1);
    /* Protocol pressure order: right, left, up, down, triangle, circle,
     * cross, square, L1, R1, L2, R2. Each pad bit is active low. */
    static const int pressure_bits[12] = {5, 7, 4, 6, 12, 13, 14, 15, 10, 11, 8, 9};

    /* Each button pressed alone. */
    for (int bit = 0; bit < 16; bit++) {
        sample_buttons = (uint16_t)(0xFFFFu ^ (1u << bit));
        CHECK(func_0013BA20(0, 0, 16) == 32 && packet[1] == 0x79);
        CHECK(packet[2] == (uint8_t)sample_buttons);
        CHECK(packet[3] == (uint8_t)(sample_buttons >> 8));

        /* Only the pressed button's pressure is full. */
        for (int i = 0; i < 12; i++) {
            CHECK(packet[8 + i] == (pressure_bits[i] == bit ? 0xFF : 0));
        }

        CHECK(memory[15] == 0xA5 && memory[48] == 0xA5);
    }
    /* The motors: two, aligned by the game, sent through the window. */
    CHECK(func_0013BC30(0, 0, -1, 0) == 2);
    CHECK(func_0013BC30(0, 0, 2, 0) == 0);
    static const uint8_t align[6] = {0, 1, 0xFF, 0xFF, 0xFF, 0xFF};

    memcpy(memory, align, sizeof align);
    CHECK(func_0013C008(0, 0, 0) == 0); /* no table */
    memcpy(memory + 8, align, sizeof align);
    CHECK(func_0013C008(0, 0, 8) == 1);
    static const uint8_t act[6] = {1, 200, 0, 0, 0, 0};

    memcpy(memory + 8, act, sizeof act);
    CHECK(func_0013BF40(0, 0, 8) == 1);
    CHECK(motor_port == 0 && motor_small == 1 && motor_large == 200);
    memset(memory + 8, 0, 6);
    CHECK(func_0013BF40(0, 0, 8) == 1);
    CHECK(motor_small == 0 && motor_large == 0);
    sample_connected = 0;
    memset(packet, 0xA5, 32);
    CHECK(func_0013BA98(0, 0) == 0 && func_0013BBD0(0, 0) == 1);
    CHECK(func_0013BA20(0, 0, 16) == 0 && packet[0] == 0xA5);
    CHECK(func_0013B810(0, 0) == 1 && func_0013BA98(0, 0) == 99);
    CHECK(func_0013B460() == 1);

    CHECK(func_00158A30(0, 8, 16) == 0 && sound_starts == 1);
    CHECK(func_00158A30(OPENRAC_SND_PLAY_VOL_PAN_PMPB, 8, 16) == 0x12345678);
    CHECK(last_sound_data == memory + 16 && last_sound_size == 8);
    CHECK(func_00158C60(OPENRAC_SND_SET_SOUND_PARAMS, 8, 16, 0x200, 0x1122334455667788LL) == 1);
    CHECK(sound_commands == 2 && callback_calls == 0);
    CHECK(func_00157F98() == 0 && callback_calls == 1 && callback_last_reply == 0x12345678);
    CHECK(callback_last_userdata == 0x1122334455667788LL && shared_flushes == 1);
    const int32_t volume[2] = {3, 725};

    memcpy(memory + 17, volume, sizeof volume);
    CHECK(func_00158C60(RAC4_SND_SET_MASTER_VOLUME, 4, 17, 0, 0) == 1 && volume_calls == 0);
    CHECK(func_00158C60(RAC4_SND_SET_MASTER_VOLUME, 8, 17, 0, 0) == 1 && volume_calls == 1);
    CHECK(last_volume_group == volume[0] && last_volume == volume[1]);
    CHECK(func_00158C60(RAC4_SND_STOP_ALL_SOUNDS, 0, 0, 0, 0) == 1 && stop_all_calls == 1);
    CHECK(sound_commands == 2);
    CHECK(func_00158C60(OPENRAC_SND_SET_REVERB_EX, 20, 16, 0, 0) == 1 && sound_commands == 3);
    CHECK(last_sound_command == OPENRAC_SND_SET_REVERB_EX);
    /* The playback mode, a ducker (speech in group 6 turning five groups down) and a won mission's stop. */
    static const int32_t ducker[7] = {1, 6, 0x3B, 0x6666, 30, 60, 0};

    GREF(int32_t, 16u) = 1;
    CHECK(func_00158C60(0xB, 4, 16, 0, 0) == 1 && last_playback_mode == 1);
    CHECK(func_00158C60(0x4E, 12, 16, 0, 0) == 1);
    memcpy(memory + 16, ducker, sizeof ducker);
    CHECK(func_00158C60(0x60, 28, 16, 0, 0) == 1 && ducker_calls == 1);
    CHECK(memcmp(last_ducker, ducker, sizeof last_ducker) == 0);
    GREF(int32_t, 16u) = 2;
    CHECK(func_00158C60(0x60, 20, 16, 0, 0) == 1 && ducker_calls == 1); /* too short */
    memcpy(memory + 16, ducker, sizeof ducker);
    memcpy(memory + 20, (const int32_t[1]){-1}, 4);
    CHECK(func_00158C60(0x60, 8, 16, 0, 0) == 1 && ducker_calls == 2);
    CHECK(last_ducker[0] == 1 && last_ducker[1] == -1 && last_ducker[2] == 0);
    CHECK(func_00158C60(0x60, 4, 16, 0, 0) == 0 && ducker_calls == 2);
    GREF(uint32_t, 16u) = 9u;
    CHECK(func_00158C60(0x61, 4, 16, 0, 0) == 1 && last_stopped_groups == 9u);
    CHECK(func_00158C60(0x64, 4, 16, 0, 0) == 1);
    CHECK(sound_commands == 3);
    /* Astrm requests of each kind, by their second word, and the waits that need a callback. */
    {
        uint32_t astrm[7] = {0xBFE87362u, 5u, 0u, 0u, 0u, 0u, 0u};
        memcpy(memory + 32, astrm, sizeof astrm);
        CHECK(func_00158A30(0x4C, 28, 32) == 0);
        astrm[1] = 0xBu;
        memcpy(memory + 32, astrm, sizeof astrm);
        CHECK(func_00158A30(0x4C, 28, 32) == 0);
        astrm[1] = 7u;
        memcpy(memory + 32, astrm, sizeof astrm);
        CHECK(func_00158C60(0x4C, 28, 32, 0, 0) == 1);
        astrm[1] = 9u;
        memcpy(memory + 32, astrm, sizeof astrm);
        CHECK(func_00158C60(0x4C, 28, 32, 0x200, 99LL) == 1);
        CHECK(
            func_00157F98() == 0 && callback_calls == 2 && callback_last_reply == 0
            && callback_last_userdata == 99LL
        );
        /* A bank in the game's memory, and a class's bank from the open file: each handle goes to
         * the callback at the next flush, not at once. */
        const uint32_t opening[4] = {0xBFE87362u, 0xAu, 0x80u, 128u};

        GREF(uint32_t, 128u + 0x10u) = 9u;
        GREF(uint32_t, 128u + 0x6Cu) = 512u;
        memcpy(memory + 32, opening, sizeof opening);
        CHECK(func_00158A30(0x68, 0x8C, 32) == 1);
        CHECK(GREF(uint32_t, 512u + 8u) == 0x1094u && GREF(uint32_t, 512u + 24u) == 0x1014u);

        /* The request, its argument, the reply, then the disc place it reads the bank from (0: not from
         * the disc). */
        const uint32_t requests[][5] = {
            {8u, 256u, 0x51u, 0u, 0u},
            {0xCu, 0x1087u, 0x52u, 11u, 0x14u},
            {0xCu, 0x1094u, 0x52u, 9u, 0x248u},
            {0xCu, 7u, 0u, 0u, 0u},
        };

        for (unsigned int i = 0; i < sizeof requests / sizeof requests[0]; ++i) {
            const uint32_t words[7] = {0xBFE87362u, requests[i][0], requests[i][1]};
            const int before = callback_calls;

            disc_sector = disc_offset = 0;
            memcpy(memory + 32, words, sizeof words);
            CHECK(func_00158C60(0x4C, 28, 32, 0x200, i) == 1 && callback_calls == before);
            CHECK(func_00157F98() == 0 && callback_calls == before + 1);
            CHECK(callback_last_reply == (int)requests[i][2] && callback_last_userdata == i);
            CHECK(disc_sector == requests[i][3] && disc_offset == requests[i][4]);
        }

        /* The file closed: no bank comes from it. */
        astrm[1] = 0xBu;
        memcpy(memory + 32, astrm, sizeof astrm);
        CHECK(func_00158A30(0x4C, 28, 32) == 0);
        astrm[1] = 0xCu;
        astrm[2] = 0x1087u;
        memcpy(memory + 32, astrm, sizeof astrm);
        CHECK(func_00158C60(0x4C, 28, 32, 0x200, 0) == 1 && func_00157F98() == 0);
        CHECK(callback_last_reply == 0);

        /* What the game asks of a stream it plays: whether it goes on, and how many tracks it
         * still has. A song that has ended answers 0 to both, and the game starts another. */
        GREF(uint32_t, 32u) = STREAM;
        CHECK(func_00158C60(0x19, 4, 32, 0x200, 0) == 1 && func_00157F98() == 0);
        CHECK(callback_last_reply == STREAM);

        for (stream_tracks = 2; stream_tracks >= 0; stream_tracks--) {
            CHECK(func_00158C60(0x30, 4, 32, 0x200, 0) == 1 && func_00157F98() == 0);
            CHECK(callback_last_reply == stream_tracks);
        }

        stream_tracks = 0;
        CHECK(func_00158C60(0x19, 4, 32, 0x200, 0) == 1 && func_00157F98() == 0);
        CHECK(callback_last_reply == 0);
        stream_tracks = 1;
        GREF(uint32_t, 32u) = 5u;
        CHECK(func_00158A30(0x19, 4, 32) == 0);
        CHECK(func_00158C60(6, 4, 32, 0, 0) == 1 && unloaded == 5u);

        /* Music: the left file first, but a queued pair the other way round; speech is one file. */
        func_00159258(100, 200, 0, 0, 0x400, 0, 1, 0, 0, 1, 0, 0);
        CHECK(stream_right == 200 && stream_left == 100);
        func_00159258(400, 300, 0, 0, 0x400, 0, 1, STREAM, 0, 4, 0, 0);
        CHECK(stream_right == 400 && stream_left == 300);
        func_00159258(500, 0, 0, 0, 0x400, 0, 6, 0, 0, 1, 0, 0);
        CHECK(stream_right == 500 && stream_left == 0);

        astrm[0] = 0x12345678u;
        memcpy(memory + 32, astrm, sizeof astrm);
        CHECK(func_00158C60(0x4C, 28, 32, 0, 0) == 0);
    }
    CHECK(func_00158A30(0x7F, 0, 0) == 0);
    CHECK(func_00158A30(0, -1, 16) == 0 && sound_starts == 1);
    CHECK(func_00158A30(OPENRAC_SND_PLAY_VOL_PAN_PMPB, 8, 0) == 0 && sound_commands == 3);
    test_own_hearing();
    puts("RAC4 native input packets and sound transport contracts passed");

    return 0;
}
