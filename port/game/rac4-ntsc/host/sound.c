/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Native boundary for Deadlocked's 989snd command submission.
 * The IOP is not present in the native port, so commands supported by the
 * native sound engine run on submission, with callbacks delivered at flush.
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "coop.h"
#include "openrac/game_host.h"
#include "openrac/game_lib.h"
#include "openrac/guest.h"
#include "openrac/sound_engine.h"
#include "rac4_game.h"

/* The 989snd command numbers this file answers itself (assumed: from the game's calls). */
#define RAC4_SND_SET_MASTER_VOLUME 0x9u
#define RAC4_SND_SET_PLAYBACK_MODE 0xBu
#define RAC4_SND_STOP_ALL_SOUNDS 0x18u
#define RAC4_SND_CUSTOM_USER_CMD 0x4Cu
#define RAC4_SND_SET_GROUP_VOICE_RANGE 0x4Eu
/* A ducker's number, then its source group (-1: none), the mask of the groups it turns down, the level,
 * the time down and the time back; the last word is not read (0x00158630). Read from the disc's own
 * library module, as the meaning of 0x61 and 0x64. */
#define RAC4_SND_SET_DUCKER 0x60u
#define RAC4_SND_STOP_GROUPS                                                                       \
    0x61u /* a mask of groups; a won mission sends 9, its effects (0x003CB160) */
#define RAC4_SND_DIGITAL_OUT 0x64u /* the console's digital output, which the port has not */
/* Sent with no data around a level's sound bank, after the old one is unloaded and once the new one is loaded
 * (0x001596D8, from 0x00163A28 and 0x00163AE0), its reply not read: assumed to be for the sound chip's
 * memory, which the port has not. */
#define RAC4_SND_AROUND_BANK 0x4Au

/* The first word of an Astrm request: its IOP handler's id (seen in game code). */
#define RAC4_ASTRM_HANDLER_ID 0xBFE87362u
/* The callbacks held until a flush; a full queue is delivered early. */
#define RAC4_CALLBACK_CAPACITY 256u

/* The commands of 989snd's callback forms, answered here from the batch (the library's numbers). */
#define RAC4_SND_UNLOAD_BANK 0x6u
#define RAC4_SND_RESOLVE_XREFS 0x8u
#define RAC4_SND_STILL_PLAYING 0x19u
#define RAC4_SND_STREAM_TRACKS 0x30u
#define RAC4_SND_CLOSE_STREAMS 0x35u
#define RAC4_SND_CUSTOM_USER_DATA 0x68u

/* The bank file (0x00439810): two words, the table's size first, then 48 rows of a weapon's class, its
 * bank's place in the file and the bank's size; the banks follow. */
#define RAC4_BANK_ROWS 48u
#define RAC4_BANK_TABLE_HEAD 8u
#define RAC4_BANK_TABLE_BYTES 0x248u
#define RAC4_SECTOR_BYTES 2048u

/* The low 16 bits hold the command or Astrm subcommand number. */
#define RAC4_WARN_SYNC_ASTRM_REJECTED 0x4C0000u
#define RAC4_WARN_ASYNC_ASTRM_REJECTED 0x4C20000u
#define RAC4_WARN_SYNC_COMMAND_REJECTED 0x10000000u
#define RAC4_WARN_ASYNC_COMMAND_REJECTED 0x20000000u
#define RAC4_WARN_COMMAND_MASK 0xFFFFu

/* A command's callback, waiting for the next flush. */
typedef struct Rac4PendingCallback {
    gaddr callback;     /* The game's function to call. */
    int reply;          /* The command's reply, its first argument. */
    long long userdata; /* The caller's value, its second argument. */
} Rac4PendingCallback;

/* The callbacks queued since the last flush, and how many. Only the game's thread touches them. */
static Rac4PendingCallback rac4_callbacks[RAC4_CALLBACK_CAPACITY];
static unsigned int rac4_callback_count;

/* Log each command and warning kind once. */
static void rac4_warn_once_key(uint32_t key, const char* fmt, unsigned int val) {
    /* The keys warned about so far. Past 64 keys a new one is printed each time. */
    static uint32_t warned[64];
    static unsigned int warned_count;

    /* Look for the key among those already warned about. */
    for (unsigned int i = 0; i < warned_count; ++i) {
        /* A key warned about before prints nothing. */
        if (warned[i] == key) {
            return;
        }
    }

    /* A full table keeps its keys and still prints the new one. */
    if (warned_count < (sizeof warned / sizeof warned[0])) {
        warned[warned_count++] = key;
    }

    fprintf(stderr, fmt, val);
}

/* Clear each batch before invoking it so a callback can enqueue more replies. */
static void rac4_drain_callbacks(void) {
    /* Ends when a batch's callbacks queue nothing new. */
    while (rac4_callback_count != 0) {
        Rac4PendingCallback batch[RAC4_CALLBACK_CAPACITY];
        const unsigned int count = rac4_callback_count;

        memcpy(batch, rac4_callbacks, count * sizeof batch[0]);
        rac4_callback_count = 0;

        /* Each callback in the order it was queued. */
        for (unsigned int i = 0; i < count; ++i) {
            /* A null callback is passed over. */
            if (batch[i].callback != 0) {
                GFN(void (*)(int, long long), batch[i].callback)(batch[i].reply, batch[i].userdata);
            }
        }
    }
}

/* Keep the retail argument pair until the next flush. */
static void rac4_queue_callback(gaddr callback, int reply, long long userdata) {
    /* A command sent with no callback has nothing to deliver. */
    if (callback == 0) {
        return;
    }

    /* A full queue is delivered before the new callback joins it. */
    if (rac4_callback_count >= RAC4_CALLBACK_CAPACITY) {
        /* Retail can flush a full command ring during submission. Only drain
         * previous requests here, so the new request still completes later. */
        rac4_drain_callbacks();
    }

    rac4_callbacks[rac4_callback_count++] = (Rac4PendingCallback){
        .callback = callback,
        .reply = reply,
        .userdata = userdata,
    };
}

/* One row of the bank file's table. */
typedef struct Rac4BankRow {
    int32_t number;  /* The class its sounds are for; -1 for no bank. */
    uint32_t offset; /* From the file's start, in bytes. */
    uint32_t bytes;  /* The bank's own header has it too. */
} Rac4BankRow;

/* The bank file the game opened: its first sector (0: none) and its table. */
static uint32_t rac4_bank_sector;
static Rac4BankRow rac4_bank_rows[RAC4_BANK_ROWS];

/* Opens the bank file `request` names (0x00439810 fills it: the first sector at +0x10, the game's
 * copy of the table at +0x6C) and hands the game its table. 1, or 0 when it cannot be read. */
static int rac4_open_banks(gaddr request) {
    uint8_t table[RAC4_BANK_TABLE_BYTES];
    const uint32_t sector = GREF(uint32_t, request + 0x10u);
    const gaddr copy = GREF(gaddr, request + 0x6Cu);

    rac4_bank_sector = 0;

    if (sector == 0 || copy == 0
        || !openrac_disc_read((uint64_t)sector * RAC4_SECTOR_BYTES, table, sizeof table)) {
        return 0;
    }

    memcpy(rac4_bank_rows, table + RAC4_BANK_TABLE_HEAD, sizeof rac4_bank_rows);
    memcpy(G(copy), table, sizeof table);
    rac4_bank_sector = sector;

    return 1;
}

/* Loads bank `number` of the open file straight from the disc: its handle, 0 when there is none. */
static uint32_t rac4_load_streamed_bank(int32_t number) {
    for (unsigned int i = 0; rac4_bank_sector != 0 && number != -1 && i < RAC4_BANK_ROWS; ++i) {
        const Rac4BankRow* row = &rac4_bank_rows[i];

        /* The class the slot waits for. */
        if (row->number == number) {
            return openrac_sound_load_bank_from_disc(
                rac4_bank_sector + row->offset / RAC4_SECTOR_BYTES, row->offset % RAC4_SECTOR_BYTES
            );
        }
    }

    return 0;
}

/* The engine's own plug-in to the sound library, "Astrm" (IDENTIFIED.tsv): it brings sound banks in
 * while the game runs. The music and the speech are not its business: they are the library's
 * streams (snd_PlayVAGStreamTwoParts_CB). 1 with the answer in `reply_out`, 0 for a request that is
 * not one of its own. */
static int rac4_handle_astrm(int bytes, const void* host_data, int is_sync, uint32_t* reply_out) {
    /* The plug-in's id, the request's number, then its five arguments. */
    uint32_t words[7];

    /* A request shorter than the seven words is not an Astrm one. */
    if (bytes < (int)(sizeof words) || host_data == NULL) {
        return 0;
    }

    memcpy(words, host_data, sizeof words);

    /* A custom command for another handler is not answered. */
    if (words[0] != RAC4_ASTRM_HANDLER_ID) {
        return 0;
    }

    const unsigned int request = (unsigned int)words[1];

    *reply_out = 0;

    switch (request) {
        case 5u: /* Whether the last stop is still under way (0x004394A8): it never is. */
        case 7u: /* Stop its transfers: each has ended by the time the game goes on. */
        case 9u: /* The state of its two channels (0x00439410): idle. */
            return 1;
        case 8u: /* A bank in the game's memory (0x004F2530, the levels' own): its handle. */
            *reply_out =
                words[2] != 0
                    ? openrac_sound_load_bank(G(words[2]), 0x02000000u - (words[2] & 0x01FFFFFFu))
                    : 0;
            return 1;
        case 0xBu: /* The bank file closed (0x00439930). */
            rac4_bank_sector = 0;
            return 1;
        case 0xCu: /* A class's bank for a free slot (0x00439B28): its handle. */
            *reply_out = rac4_load_streamed_bank((int32_t)words[2]);
            return 1;
        default:
            rac4_warn_once_key(
                (is_sync ? RAC4_WARN_SYNC_ASTRM_REJECTED : RAC4_WARN_ASYNC_ASTRM_REJECTED)
                    | (request & RAC4_WARN_COMMAND_MASK),
                "[warning] RAC4 Astrm request %#x is unknown; not answered\n",
                request
            );
            return 0;
    }
}

/* What a command of one word asks about: that word, or 0. */
static uint32_t rac4_first_word(int bytes, const void* host_data) {
    uint32_t word = 0;

    if (bytes >= (int)sizeof word && host_data != NULL) {
        memcpy(&word, host_data, sizeof word);
    }

    return word;
}

/* Validate the guest payload and report whether the command has a native reply. */
static int rac4_dispatch_command(
    unsigned int command, int bytes, gaddr data, int is_sync, uint32_t* reply_out
) {
    /* A size past the command buffer's 0xFFC bytes, or a payload with no address, is refused. */
    if (bytes < 0 || bytes > 0xFFC || (bytes != 0 && data == 0)) {
        return 0;
    }

    const void* host_data = data != 0 ? G(data) : NULL;

    /* Command 0 sent synchronously starts the sound system. */
    if (is_sync && command == 0u) { /* sound-system startup; host audio owns the device */
        *reply_out = (uint32_t)openrac_lib_snd_StartSoundSystem();
        return 1;
    }

    /* The commands the native sound engine answers; any other is refused. */
    switch (command) {
        case RAC4_SND_SET_MASTER_VOLUME: {
            /* Deadlocked sends two signed words: the group index and its volume. */
            int32_t volume[2];

            /* A shorter payload is answered and changes nothing. */
            if (bytes >= (int)sizeof volume) {
                memcpy(volume, host_data, sizeof volume);
                openrac_sound_set_master_volume(volume[0], volume[1]);
            }

            *reply_out = 0;
            return 1;
        }
        case RAC4_SND_STOP_ALL_SOUNDS:
            openrac_sound_stop_all();
            *reply_out = 0;
            return 1;
        case OPENRAC_SND_PLAY_VOL_PAN_PMPB:
        case OPENRAC_SND_SET_SOUND_PARAMS:
        case OPENRAC_SND_SET_REVERB_EX:
            *reply_out = openrac_sound_command(command, host_data, (uint32_t)bytes);
            return 1;
        case RAC4_SND_SET_DUCKER: {
            int32_t ducker[6];

            /* A removal needs only the index and -1. A partial setting changes nothing. */
            if (bytes < 8) {
                return 0;
            }

            memset(ducker, 0, sizeof ducker);
            memcpy(ducker, host_data, bytes >= (int)sizeof ducker ? sizeof ducker : 8);

            if (ducker[1] == -1 || bytes >= (int)sizeof ducker) {
                openrac_sound_set_ducker(
                    (uint32_t)ducker[0],
                    ducker[1],
                    (uint32_t)ducker[2],
                    ducker[3],
                    ducker[4],
                    ducker[5]
                );
            }

            *reply_out = 0;
            return 1;
        }
        case RAC4_SND_STOP_GROUPS:
            openrac_sound_stop_groups(rac4_first_word(bytes, host_data));
            *reply_out = 0;
            return 1;
        case RAC4_SND_SET_PLAYBACK_MODE:
            if (bytes < 4) {
                return 0;
            }

            openrac_sound_set_playback_mode((int32_t)rac4_first_word(bytes, host_data));
            *reply_out = 0;
            return 1;
        case RAC4_SND_DIGITAL_OUT:
            /* One word at least; the port has nothing to set for it. */
            if (bytes < 4) {
                return 0;
            }

            *reply_out = 0;
            return 1;
        case RAC4_SND_AROUND_BANK:
            *reply_out = 0;
            return 1;
        case RAC4_SND_SET_GROUP_VOICE_RANGE:
            /* Three words at least: group and voice range (assumed); nothing to set either. */
            if (bytes < 12) {
                return 0;
            }

            *reply_out = 0;
            return 1;
        case RAC4_SND_CUSTOM_USER_CMD:
            return rac4_handle_astrm(bytes, host_data, is_sync, reply_out);
        case RAC4_SND_CUSTOM_USER_DATA: {
            /* The plug-in's id, the request (0xA: open the bank file), and at the fourth word the
             * request's data (0x00159948). */
            uint32_t words[4];

            if (bytes < (int)sizeof words) {
                return 0;
            }

            memcpy(words, host_data, sizeof words);

            if (words[0] != RAC4_ASTRM_HANDLER_ID || words[1] != 0xAu || words[3] == 0) {
                return 0;
            }

            *reply_out = (uint32_t)rac4_open_banks(words[3]);
            return 1;
        }
        case RAC4_SND_UNLOAD_BANK:
            openrac_sound_unload_bank(rac4_first_word(bytes, host_data));
            *reply_out = 0;
            return 1;
        case RAC4_SND_RESOLVE_XREFS:
            *reply_out = 0;
            return 1;
        case RAC4_SND_STILL_PLAYING: {
            /* The handle while the sound or the stream plays, then 0. */
            const uint32_t handle = rac4_first_word(bytes, host_data);

            *reply_out = openrac_stream_live(handle) || openrac_sound_playing(handle) ? handle : 0;
            return 1;
        }
        case RAC4_SND_STREAM_TRACKS:
            /* The music's tick (0x004894D8) asks how many tracks its stream still has. */
            *reply_out = (uint32_t)openrac_stream_track_count(rac4_first_word(bytes, host_data));
            return 1;
        case RAC4_SND_CLOSE_STREAMS:
            openrac_stream_stop(0);
            *reply_out = 0;
            return 1;
        default:
            return 0;
    }
}

/* The retail snd_BankLoadFromEE copies the bank through an IOP RPC (function
 * 0x57) and waits for the IOP to return a handle. There is no IOP in the native
 * port, so load the same EE bank through OpenRAC's sound engine. The bank's
 * own header determines its size, as in the shared BankLoadFromEE_CB path. */
int func_00158400(int bank_arg) {
    const gaddr bank = (gaddr)bank_arg;

    /* A null bank loads nothing. */
    if (bank == 0) {
        return 0;
    }

    /* The bank may run to the end of the 32 MiB of EE RAM; its header gives its real size. */
    return (int)openrac_sound_load_bank(G(bank), 0x02000000u - (bank & 0x01FFFFFFu));
}

/* 0x001582A8, snd_BankLoadByLoc_CB: (sector, offset, callback, argument), the bank at that place of the
 * disc, loaded at once; the callback is told its handle. The level loader's step 9 (0x004636C8) waits
 * for the level's bank this way, its request (0x00163A28) polling the word the callback fills. */
void func_001582A8(int sector, int offset, int callback, long long argument) {
    const unsigned int handle = openrac_lib_snd_BankLoadByLoc(sector, offset);

    if (callback != 0) {
        GFN(void (*)(int, long long), (gaddr)callback)((int)handle, argument);
    }
}

/* The synchronous command returns the reply's value (receive buffer +4).
 * Its retail implementation waits for the IOP even after a failed request.
 * Keep the caller's EE-side initialization and answer at the native API. */
int func_00158A30(int command_arg, int bytes, int data_arg) {
    const unsigned int command = (unsigned int)command_arg;
    const gaddr data = (gaddr)data_arg;
    uint32_t reply = 0;

    /* An answered command returns its reply; a refused one warns once and returns 0. */
    if (rac4_dispatch_command(command, bytes, data, 1, &reply)) {
        return (int)reply;
    }

    rac4_warn_once_key(
        RAC4_WARN_SYNC_COMMAND_REJECTED | (command & RAC4_WARN_COMMAND_MASK),
        "[warning] RAC4 synchronous sound command %#x is unsupported; rejected without IOP\n",
        command
    );

    return 0;
}

/* --- What each player of a co-op game online hears --- */

/* The game's table of sounds (0x001D2200): 52 of 0x80 bytes. Each: +0x4 what it is (there +0x19 the
 * flag for the sounds a dim level leaves alone), +0xC its volume, +0x20 its place, +0x54 flags. */
#define SOUND_SLOTS (0x001D2200u + 0x2C0u)
#define SOUND_SLOT_BYTES 0x80u
#define SOUND_COUNT 52u
/* A sound heard the same everywhere. */
#define SOUND_EVERYWHERE 0x10u
/* Each view's camera, its place first. */
#define VIEW_CAMERAS 0x0022CA80u
#define VIEW_CAMERA_BYTES 0x470u
/* A level that dims the sounds above the ground, to half. */
#define SOUNDS_DIM 0x0022CEE0u

int func_004E0248(gaddr slot, gaddr place, gaddr listener, int a3);

/* The game adds up what all its views hear. Each computer plays that sum's part of its own view; the
 * sum itself stays the game's, as it is the same everywhere. */
static void rac4_hear_own(uint32_t sound, gaddr slot) {
    if (!rac4_coop_on() || sound == 0 || slot < SOUND_SLOTS
        || slot >= SOUND_SLOTS + SOUND_COUNT * SOUND_SLOT_BYTES
        || (slot - SOUND_SLOTS) % SOUND_SLOT_BYTES != 0 || GREF(gaddr, slot + 4u) == 0) {
        return;
    }

    int volume = GREF(int16_t, slot + 0xCu);

    if ((GREF(uint32_t, slot + 0x54u) & SOUND_EVERYWHERE) == 0) {
        const gaddr camera =
            OPENRAC_LDATA(0, VIEW_CAMERAS) + (gaddr)rac4_coop_own() * VIEW_CAMERA_BYTES;

        volume = volume * func_004E0248(slot, slot + 0x20u, camera, 1) / 1024;
    }
    if (GREF(int32_t, OPENRAC_LDATA(0, SOUNDS_DIM)) != 0
        && (GREF(uint8_t, GREF(gaddr, slot + 4u) + 0x19u) & 4u) == 0
        && GREF(float, slot + 0x28u) > 0) {
        volume /= 2;
    }

    openrac_sound_heard(sound, volume);
}

/* Submit a sound command and queue its callback with the original userdata. */
int func_00158C60(
    int command_arg, int bytes, int data_arg, int callback_arg, long long callback_userdata
) {
    const unsigned int command = (unsigned int)command_arg;
    const gaddr data = (gaddr)data_arg;
    const gaddr callback = (gaddr)callback_arg;
    uint32_t reply = 0;

    /* An answered command queues its callback and returns 1; a refused one warns once and returns
     * 0. */
    if (rac4_dispatch_command(command, bytes, data, 0, &reply)) {
        if (command == OPENRAC_SND_PLAY_VOL_PAN_PMPB || command == OPENRAC_SND_SET_SOUND_PARAMS) {
            rac4_hear_own(reply, (gaddr)callback_userdata);
        }

        rac4_queue_callback(callback, (int)reply, callback_userdata);
        return 1;
    }

    rac4_warn_once_key(
        RAC4_WARN_ASYNC_COMMAND_REJECTED | (command & RAC4_WARN_COMMAND_MASK),
        "[warning] RAC4 sound command %#x is unsupported; rejected without IOP\n",
        command
    );

    return 0;
}

/* 0x00159258, snd_PlayVAGStreamTwoParts_CB: a stream of one or two mono files. Music is started with
 * its left file first (the disc's names end in _l, then _r), but queued behind itself with the right
 * one first (0x00489130), so the library must take a queued pair the other way round (inferred: the
 * sides would change places at every loop otherwise). The shared call wants the right one first. */
int func_00159258(
    int first,
    int second,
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
    const int left_first = second != 0 && queue_on == 0;

    return openrac_lib_snd_PlayVAGStreamTwoParts_CB(
        left_first ? second : first,
        left_first ? first : second,
        a2,
        a3,
        volume,
        pan,
        group,
        queue_on,
        a8,
        flags,
        callback,
        argument
    );
}

/* LoadExecPS2 (exec.c): no answer is owed to the program that ended. */
void rac4_sound_reset(void) {
    rac4_callback_count = 0;
    openrac_snd_client_reset();
}

/* Deliver Deadlocked command replies and the shared deferred disc completions. */
int func_00157F98(void) {
    rac4_drain_callbacks();
    /* The answers of the calls taken at the library's own interface. */
    openrac_lib_snd_Pump();
    return openrac_lib_snd_FlushSoundCommands();
}
