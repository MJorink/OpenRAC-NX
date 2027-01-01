/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The files, the sound and the time of Size Matters' films (NTSC-U). The films are Bink, whose
 * decoder is the game's own C. It asks RAD's driver on the console's second processor for the file
 * and its bytes, and waits until the request says that it is done. The port has no such processor:
 * a request is done at once, through the game's own file calls (ps2fio), as every other file of the
 * disc is read.
 *
 * The same driver plays the sound: whenever it has room it has the game's own C mix the next
 * block. Here the block goes to the port's mix (openrac_movie_sound_push), and the picture
 * follows what is heard. */
#include "rad.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "game_protos.h"
#include "openrac/game_host.h"
#include "openrac/guest.h"
#include "openrac/host_env.h"
#include "openrac/sound_engine.h"

/* A request's state: 1 and 2 are waiting and running. */
enum {
    REQUEST_FAILED = 4,
    REQUEST_DONE = 5
};

/* What both requests begin with: the state, then the result. */
#define REQUEST_STATE 0x00u
#define REQUEST_RESULT 0x04u
/* An open request: the file's size, its name and the function to call at the end. */
#define OPEN_SIZE 0x08u
#define OPEN_NAME 0x0Cu
#define OPEN_COMPLETE 0x14u
/* A read request: where in the file, how much, where to, which file, and the function to call. */
#define READ_OFFSET 0x08u
#define READ_SIZE 0x0Cu
#define READ_TO 0x10u
#define READ_FILE 0x18u
#define READ_COMPLETE 0x1Cu

/* Reads asked for while one is under way: the function called at the end of a read asks for the
 * next. */
#define MAX_WAITING 8
static gaddr waiting[MAX_WAITING];
static int waiting_count, reading;

/* A sector of the disc, and how much is read at a time. */
#define SECTOR_BYTES 2048
#define PIECE_BYTES (8 * SECTOR_BYTES)

/* The longest file name. */
#define NAME_BYTES 256u

/* What Bink gives the driver to have its sound mixed: a request (over what is in the buffer or
 * into it, where to, how many bytes), whether it runs, and the function that answers one. */
#define MIXER_REPLACES 0x00u
#define MIXER_TO 0x04u
#define MIXER_BYTES 0x08u
#define MIXER_STATE 0x0Cu
#define MIXER_FUNCTION 0x14u

/* The number of the picture a film shows, from 1. */
#define FILM_PICTURE 0x0Cu

/* The first of the films' open sounds, and the bytes that wait in one to be mixed. */
#define RAC5_FILM_SOUNDS 0x01EFC1D0u
#define SOUND_WAITING 0x40u

/* The mixer's block: 256 samples of the left side, then 256 of the right, of 16 bits at 48 kHz. */
#define BLOCK_FRAMES 256
#define BLOCK_BYTES (BLOCK_FRAMES * 2 * 2)

/* The sound kept ahead of the mix, in frames: 150 ms, as the port's own movie player keeps. */
#define AHEAD_FRAMES 7200

/* How far picture and sound may part before the picture waits or hurries, in microseconds, and
 * by how much it then does: a field, so that each picture but that one lasts two. */
#define FILM_TOLERANCE 25000
#define FILM_STEP 16683

/* The bus clock's ticks in a millisecond. */
#define TICKS_A_MILLISECOND 147456u

/* The films' files that are open. */
static int open_files;

/* The films' sound: Bink's mixer (0: no film with sound is open), whether its sound has begun,
 * and when by the films' time. */
static gaddr mixer;
static int sounding;
static int64_t sound_start;
/* How far the films' time is behind the game's, in microseconds. */
static int64_t film_lag;
/* Their time when it was read last. */
static int64_t film_seen;

/* The original (libraries.tsv). */
int game_BinkWait__game(gaddr film);

int rac5_film_open(void) {
    return open_files > 0;
}

/* The films' time, in microseconds. Retail counts the processor's cycles. Here it is the
 * scheduler's clock, as for the rest of the game, so that a film goes as fast as the game does;
 * less what the picture had to wait for its sound. */
static int64_t film_time(void) {
    film_seen = (int64_t)(game_GetTimerSystemTime() * 1000 / TICKS_A_MILLISECOND) - film_lag;

    return film_seen;
}

/* RADTimerRead (0x01EAF868): the time in milliseconds, which the films are shown by. */
unsigned int game_RADTimerRead(void) {
    return (unsigned int)(film_time() / 1000);
}

/* Has Bink mix its next block and gives it to the port. 0: no film has sound. */
static int mix_block(void) {
    static gaddr block;
    int16_t frames[BLOCK_FRAMES * 2];

    /* The first film. */
    if (block == 0) {
        block = openrac_guest_static(BLOCK_BYTES);
    }

    GREF(int, mixer + MIXER_REPLACES) = 1;
    GREF(gaddr, mixer + MIXER_TO) = block;
    GREF(int, mixer + MIXER_BYTES) = BLOCK_BYTES;

    /* It has no sound to mix. */
    if (GFN(int (*)(gaddr), GREF(gaddr, mixer + MIXER_FUNCTION))(mixer) == 0) {
        return 0;
    }

    /* Side by side, as the port takes them. */
    for (gaddr i = 0; i < BLOCK_FRAMES; i++) {
        frames[i * 2] = GREF(int16_t, block + i * 2);
        frames[i * 2 + 1] = GREF(int16_t, block + (BLOCK_FRAMES + i) * 2);
    }

    openrac_movie_sound_push(frames, BLOCK_FRAMES);

    return 1;
}

/* Keeps the port's mix supplied with the film's sound, from the first of it that is decoded. */
static void feed_sound(void) {
    /* The mixer gives silence as long as the film has decoded nothing, which would come first. */
    if (!sounding) {
        const gaddr first = GREF(gaddr, RAC5_FILM_SOUNDS);

        /* Nothing yet. */
        if (first == 0 || GREF(int, first + SOUND_WAITING) == 0) {
            return;
        }

        openrac_movie_sound_begin();
        sound_start = film_time();
        sounding = 1;
    }

    /* Block by block up to what is kept ahead. */
    while (openrac_movie_sound_queued() < AHEAD_FRAMES && mix_block()) {
    }
}

/* Moves the films' time by whole fields when the picture has left what is heard: the sound begins a
 * device's delay late, and the device's clock is not the game's. */
static void follow_sound(void) {
    const double heard = openrac_movie_sound_heard(openrac_game_picture_delay_ns());

    /* A run that does not keep the game's pace has no sound to follow. */
    if (heard < 0.0) {
        return;
    }

    const int64_t early = film_time() - sound_start - (int64_t)(heard * 1e6);

    /* Apart by more than the eye forgives. */
    if (early > FILM_TOLERANCE || early < -FILM_TOLERANCE) {
        film_lag += early / FILM_STEP * FILM_STEP;
    }
}

/* OPENRAC_SOUND_LOG: each picture of a film, and where its sound is when it is due. It does not
 * read the clock, which goes on by each reading in a run that repeats. */
static void log_picture(gaddr film) {
    static int on = -1;

    /* Read once. */
    if (on < 0) {
        on = openrac_env_string("OPENRAC_SOUND_LOG") != NULL;
    }

    /* A film without sound has nothing to compare. */
    if (on && sounding) {
        fprintf(
            stderr,
            "[film] picture %d due at %.3f s, sound at %.3f s, %d fields waited\n",
            GREF(int, film + FILM_PICTURE),
            (double)(film_seen - sound_start) / 1e6,
            openrac_movie_sound_heard(openrac_game_picture_delay_ns()),
            (int)(film_lag / FILM_STEP)
        );
    }
}

/* BinkWait (0x01EA6C68): nonzero as long as the next picture is not due. The game's player asks
 * again and again. On the console the vertical blanks go on meanwhile; here they come only while
 * the thread waits. */
int game_BinkWait(gaddr film) {
    /* The film has sound. */
    if (mixer != 0) {
        feed_sound();

        /* Until it begins there is nothing to follow. */
        if (sounding) {
            follow_sound();
        }
    }

    const int early = game_BinkWait__game(film);

    /* The next picture is not due. */
    if (early) {
        game_sceGsSyncV(0);
    } else {
        log_picture(film);
    }

    return early;
}

/* RAD_IOPStartUp (0x01EAEBB0): starts the driver. 1: it runs. Retail sends it to the second
 * processor's memory at `memory`, which nothing here uses. */
int game_RAD_IOPStartUp(
    unsigned int buffers, int command, unsigned int memory, unsigned int flags
) {
    (void)buffers;
    (void)command;
    (void)memory;
    (void)flags;
    return 1;
}

/* RAD_IOPHardwareVolumes (0x01EAF750): the sound hardware's output volumes, which the game sets
 * to full at its start. 1: they are set. */
int game_RAD_IOPHardwareVolumes(
    int enable, int left, int right, int left_effect, int right_effect
) {
    (void)enable;
    (void)left;
    (void)right;
    (void)left_effect;
    (void)right_effect;
    return 1;
}

/* RAD_IOPRegisterSoundCallback (0x01EAF230): Bink opened the first sound of a film, and `record`
 * says how to have it mixed. 1: taken. */
int game_RAD_IOPRegisterSoundCallback(gaddr record) {
    GREF(int, record + MIXER_STATE) = 1;
    mixer = record;
    sounding = 0;
    film_lag = 0;

    return 1;
}

/* RAD_IOPUnregisterSoundCallback (0x01EAF3F0): the last sound of a film is closed, at its end or
 * when the player skips it. 1: it was there. */
int game_RAD_IOPUnregisterSoundCallback(gaddr record) {
    GREF(int, record + MIXER_STATE) = 0;

    /* Nothing of it is heard over what follows. */
    if (sounding) {
        openrac_movie_sound_stop();
    }

    mixer = 0;
    sounding = 0;
    film_lag = 0;

    return 1;
}

/* RAD_IOPQueueAsyncOpenFile (0x01EAF5C8): opens the file of `request`. 1: the request was taken. */
int game_RAD_IOPQueueAsyncOpenFile(gaddr request) {
    GFRAME(name, NAME_BYTES);
    char* path = (char*)G(name);
    int file;

    /* The disc library's form "cdrom0:\VID\X.BIK;1" in the game's own: "cdrom0:/VID/X.BIK". */
    strncpy(path, (const char*)G(GREF(gaddr, request + OPEN_NAME)), NAME_BYTES - 1);
    path[NAME_BYTES - 1] = '\0';
    path[strcspn(path, ";")] = '\0';

    for (char* c = path; *c != '\0'; c++) {
        /* The separator. */
        if (*c == '\\') {
            *c = '/';
        }
    }

    file = game_ps2fioOpen(name, 1, 0);
    GREF(int, request + REQUEST_RESULT) = file;

    /* The size, from the end of the file. */
    if (file >= 0) {
        open_files++;
        GREF(int, request + OPEN_SIZE) = (int)game_ps2fioLseek(file, 0, 2);
        game_ps2fioLseek(file, 0, 0);
    }

    GREF(int, request + REQUEST_STATE) = file >= 0 ? REQUEST_DONE : REQUEST_FAILED;

    /* The caller may want a call at the end. */
    if (GREF(gaddr, request + OPEN_COMPLETE) != 0) {
        GFN(void (*)(gaddr), GREF(gaddr, request + OPEN_COMPLETE))(request);
    }

    return 1;
}

/* Reads `size` bytes of `file` to `to`. How many, or -1. The game's disc driver reads the last
 * sector whole (0x01EBF2D8) and so writes past the bytes asked for, which here would be film
 * that is not shown yet: the bytes go through a buffer with room for that. */
static int read_bytes(int file, gaddr to, int size) {
    static gaddr buffer;
    int done = 0;

    /* The first read. */
    if (buffer == 0) {
        buffer = openrac_guest_static(PIECE_BYTES + SECTOR_BYTES);
    }

    while (done < size) {
        const int wanted = size - done < PIECE_BYTES ? size - done : PIECE_BYTES;
        const int count = game_ps2fioRead(file, buffer, wanted);

        /* An error. */
        if (count < 0) {
            return -1;
        }

        memcpy(G(to + (gaddr)done), G(buffer), (size_t)count);
        done += count;

        /* The end of the file. */
        if (count < wanted) {
            break;
        }
    }

    return done;
}

/* Reads what `request` asks for and tells the caller. */
static void read_now(gaddr request) {
    const int file = GREF(int, request + READ_FILE);
    const int offset = GREF(int, request + READ_OFFSET);
    int count = -1;

    /* The place first: requests may come in any order. */
    if (game_ps2fioLseek(file, offset, 0) == offset) {
        count = read_bytes(file, GREF(gaddr, request + READ_TO), GREF(int, request + READ_SIZE));
    }

    GREF(int, request + REQUEST_RESULT) = count > 0 ? count : 0;
    GREF(int, request + REQUEST_STATE) = count >= 0 ? REQUEST_DONE : REQUEST_FAILED;

    /* The reader of the background buffer asks for the next piece in here. */
    if (GREF(gaddr, request + READ_COMPLETE) != 0) {
        GFN(void (*)(gaddr), GREF(gaddr, request + READ_COMPLETE))(request);
    }
}

/* RAD_IOPQueueAsyncReadAtTop (0x01EAF658): reads for `request`, before any other. 1: it was
 * taken. */
int game_RAD_IOPQueueAsyncReadAtTop(gaddr request) {
    /* No room: the caller tries again. */
    if (waiting_count == MAX_WAITING) {
        return 0;
    }

    GREF(int, request + REQUEST_STATE) = 1;
    waiting[waiting_count++] = request;

    /* From the function at the end of a read: the loop below takes it. */
    if (reading) {
        return 1;
    }

    reading = 1;

    while (waiting_count > 0) {
        read_now(waiting[--waiting_count]);
    }

    reading = 0;

    return 1;
}

/* RAD_IOPGetIOStatus (0x01EAF5B8): 0, no error of the drive. */
int game_RAD_IOPGetIOStatus(void) {
    return 0;
}

/* RAD_IOPCancelFileAsyncs (0x01EAEF80): how many requests of `file` were taken back. None waits. */
int game_RAD_IOPCancelFileAsyncs(int file) {
    (void)file;
    return 0;
}

/* RAD_IOPCloseFile (0x01EAF100): closes `file`. How many of its requests were taken back. */
int game_RAD_IOPCloseFile(int file) {
    /* The film may not have been opened. */
    if (file >= 0) {
        open_files--;
        game_ps2fioClose(file);
    }

    return 0;
}
