/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors */
#ifndef OPENRAC_RAC4_COOP_STORE_H
#define OPENRAC_RAC4_COOP_STORE_H

#include "openrac/guest.h"

/* The relocated ring used by placement, including after a guest snapshot. */
gaddr rac4_coop_history(int slot);

/* The port's places for the weapons' sound banks beside the disc's three (coop_banks.c), 0x10 bytes each. */
#define COOP_BANKS 4
gaddr rac4_coop_banks(void);

/* Addressless imports in libraries.tsv. The caller supplies the relocated disc address. */
gaddr game_coop_history(gaddr base, int slot);
void game_coop_prepare(void);
void game_coop_level(void);
gaddr game_coop_pad_row(gaddr base, int slot);
gaddr game_coop_bolt_row(gaddr base, int slot);

gaddr game_coop_weapon(gaddr, int);
gaddr game_coop_start(gaddr, int);
int game_coop_limit(int);
int game_coop_forget(gaddr, gaddr, int);
void game_coop_progress(void);

gaddr game_coop_stats(gaddr, int);
int game_coop_stat_slot(int);
void game_coop_compare(void);
int game_coop_changed(int, int);
int game_coop_sum(gaddr);
void game_coop_backup(int);

void game_coop_credit(gaddr, int);
void game_coop_results(gaddr);
void game_coop_clear_kills(void);
int game_coop_winner(gaddr, int);
int game_coop_kill_text(gaddr);

gaddr game_coop_vital(gaddr, int);
void game_coop_sample(gaddr);
int game_coop_damaged(gaddr);

gaddr game_coop_ratio(gaddr, int);
void game_coop_clear_ratios(gaddr);

gaddr game_coop_turrets(gaddr, int);
void game_coop_clear_turrets(gaddr);
void game_coop_release(gaddr, int);
int game_coop_candidate(gaddr, int, int);
int game_coop_lost(gaddr);

int game_coop_bag(gaddr, int, gaddr, int);
gaddr game_coop_held(gaddr, int);
gaddr game_coop_pickup(gaddr, int);
int game_coop_other(gaddr, int, int);

#endif
