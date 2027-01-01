/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Deadlocked: the places of the game's memory that several host files read, and what the host files
 * tell each other. The resident program's words (below 0x0021E180) are one for every program; the
 * front end's and the levels' common ones are named in the main program and found in the program
 * loaded now through OPENRAC_DATA; those only the levels have are level 0's, through OPENRAC_LDATA. */
#ifndef OPENRAC_RAC4_GAME_H
#define OPENRAC_RAC4_GAME_H

#include <stdint.h>

#include "openrac/guest.h"

/* The front end's own program, as an overlay (trespasser/translator/csource/rac4_view.py). */
#define FRONTBIN_OVERLAY 99

/* The maps share the first map's program (seen in game code: func_001579A0). */
#define MATCH_OVERLAY 41

/* The mode the program's loop runs (func_0047EFA8 enters the one asked for; the levels' loop is
 * func_L00_00594458): the values the port tells apart. */
#define GAME_MODE 0x0021DDB4u

enum {
    MODE_PLAY = 0,
    MODE_MOVIE = 1,
    MODE_SCENE = 2,     /* a scene in the level (func_004E5638 loads its chunk) */
    MODE_PAUSE = 3,     /* the pause menu (func_004D3060) */
    MODE_OVERLAY = 4,   /* the overlays (func_004599F8), by OVERLAY_KIND */
    MODE_LOADING = 6,   /* between levels (func_004F3800) */
    MODE_MOBY = 7,      /* a moby's own screen (func_004DCBA8) */
    MODE_UPGRADE = 8,   /* func_L00_0067FB70 */
    MODE_ASSEMBLE = 15, /* a match waits for its players */
};

/* The overlay shown in mode 4 (func_004598E0 reads it). */
#define OVERLAY_KIND 0x0021ED20u

/* The level played or loading, and the way out of it: 1 once a level is asked for, and which
 * (level_change_request, 0x0045CA60). */
#define CURRENT_LEVEL 0x0021DE10u
#define CHANGE_PENDING 0x0021EDBCu
#define CHANGE_TO 0x002212E0u

/* The ten heroes' pointers; the first is this console's first player. */
#define HERO_POINTERS 0x003367B8u
#define HERO_SLOT 0x2F10u /* his place in that list */
/* A hero's record, 0x31xx bytes. */
#define HERO_POSITION 0xA0u /* a quadword */
#define HERO_ROTATION 0xB0u /* a quadword */
#define HERO_STUNNED 0x3BAu /* a short above 0 while he cannot act */
#define HERO_SLOTS 0x22F0u  /* six item slots of 0x50 bytes: +0 the item's moby, +0x28 its number */
#define HERO_HELD 0x2318u   /* the first slot's item */
#define HERO_STATE 0x25CCu
#define HERO_LOCAL 0x266Du /* nonzero for a player of this console */
#define HERO_INVENTORY 0x26E4u
#define HERO_HEALTH 0x2E20u     /* a float */
#define HERO_MAX_HEALTH 0x2F24u /* a float */
#define HERO_CARRIED 0x2EE8u    /* a flag he carries, a moby (0x00417BB8 in the maps) */
#define HERO_MOBY 0x2EF0u
#define HERO_VEHICLE 0x2EF4u
#define HERO_SEAT 0x2EFCu
#define HERO_PAD 0x2F00u
#define HERO_PLAYER 0x2F10u
/* The switch a pick makes (func_00516C30): the item asked back into the first hand, and the word
 * that asks. */
#define HERO_ASKED_ITEM 0x26A4u
#define HERO_ASKED 0x26BCu

/* His states: Up Your Arsenal's numbers (func_005274A0's switch). */
#define STATE_VEHICLE 0x31

/* A vehicle's record: its moby, its driver and its passenger (func_0053D450). */
#define VEHICLE_MOBY 0x2B0u
#define VEHICLE_DRIVER 0x2B8u

/* A moby's class, a short (func_0046BA60). */
#define MOBY_OCLASS 0xBCu
/* The hoverbike's (func_0053F6B0 brings a free one to the hero). */
#define CLASS_HOVERBIKE 0x2054

/* 1 in a match on the network or against another console, 0 in the campaign; with 0, 1 in the
 * other word for the campaign with two players. */
#define MULTIPLAYER 0x0021EDD4u
#define COOPERATIVE 0x0021EDD8u
/* The title's first page unpacks the disc's save of a new game when it opens next. */
#define TITLE_RESETS 0x0021F660u

/* The first player's message box, starting with its open flag (seen in game code:
 * ui_message_box_open). */
#define OPENRAC_PLAYER_MESSAGE 0x00307220u

/* The progress block: +0 the bolts, +0xC the score. */
#define PROGRESS 0x00171B40u
/* The options' block: at +0xA8 each player's camera setting, a byte (0 third person, 1 lock-strafe,
 * 2 first person). */
#define CAMERA_SETTINGS (0x00171D38u + 0xA8u)

/* Reads a word named in the main program from the program loaded now. */
#define RAC4_HERE(T, a) GREF(T, OPENRAC_DATA(a))

/* play.c */
int rac4_level_known(int level);
/* Returns whether the campaign has a co-op program for this room or test destination. */
int rac4_coop_level_known(int level);
int rac4_in_level(void);

/* Whether the movie player runs, with the title's "Press the START button" too (movie.c). */
int rac4_movie_plays(void);
gaddr rac4_hero(void);
/* program.c */
uint32_t rac4_program_loads(void);
int rac4_start_level(int level);

/* Requests a developer or scripted start, via the multiplayer menu between maps (walk.c). */
void rac4_request_level(int level, int mission);

/* sound.c */
/* No answer of the sound library is owed any more: another program starts (exec.c). */
void rac4_sound_reset(void);

#endif
