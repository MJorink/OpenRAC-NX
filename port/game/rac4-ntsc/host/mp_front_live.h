/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * What the live front end's files share: mp_front.c opens and draws it, mp_front_state.c shows the
 * server and the room, mp_front_drive.c carries out commands, mp_front_servers.c keeps the servers. */
#ifndef OPENRAC_RAC4_MP_FRONT_LIVE_H
#define OPENRAC_RAC4_MP_FRONT_LIVE_H

#include "mp_client.h"
#include "mp_front.h"
#include "mp_front_parts.h"
#include "openrac/mp_front.h"
#include "openrac/mp_listing.h"

/* The version of the rooms' rules this game speaks: the first byte of their packets. */
#define RAC4_FRONT_POLICY 1

/* mp_front.c */

/* Whether the online screens are up, and what closes them: the title menu is under them. */
int rac4_front_is_open(void);
void rac4_front_close(void);
/* They begin with the co-op games the next time they open (title_coop.c). */
void rac4_front_want_coop(void);
/* Redraw the online loading page with the new program in place. */
int rac4_front_waiting(void);

/* The last part of the picture room holds the three-player panel, a 256 by 128 indexed image
 * and its palette (measured in both releases, menu file loaded by func_L00_00593EC8). */
#define RAC4_PANEL_BYTES (256u * 128u + 256u * 4u)

/* mp_front_pictures.c */
int rac4_front_picture(int id, openrac_game_ui_image* out);
/* Forgets the pictures held, when another program came over the one they were read for. */
void rac4_front_pictures_reset(void);
/* Reads the file of the table's entry `entry`, in the group that starts at `start`: NULL when it has
 * not `least` bytes. The caller frees it. */
uint8_t* rac4_front_read_file(uint32_t start, uint32_t entry, uint32_t least);
/* The photo of map `map` as `rgba`, `side` pixels square, a half of its size or less. */
int rac4_front_photo_pixels(int map, int side, uint8_t* rgba);

/* mp_front_servers.c */

/* Lists the servers this player knows, and the one OPENRAC_SERVER names. */
void rac4_front_fill_servers(openrac_front_state* state, const char* here);
/* Asks them all again; at most every five seconds. */
void rac4_front_ask_servers(void);
/* Whether the list identifies this server as one OpenRAC runs. */
int rac4_front_official(const char* host, int port);
/* Asks the server `here` again for its players and games: `at_once`, or once they are old. */
void rac4_front_ask_here(const char* here, int at_once);
/* Writes the address of `key`, "" for none. Returns 1 for an address only the player supplied. */
int rac4_front_server_address(uint64_t key, char out[262]);
/* The first available server from the hub, or the standalone server it found. */
void rac4_front_first_server(char out[262]);
/* Checks an address and fills the optional game port fallback for a bare host. */
int rac4_front_address(const char* text, char out[262], char fallback[262]);
/* Adds one by address. Returns 0 for a bad address or a full list. */
int rac4_front_add_server(const char* text, char out[262]);
void rac4_front_remove_server(uint64_t key);
/* Splits an address of the list. Returns the port, 0 for a bad one. */
int rac4_front_split(const char* text, char host[254]);

/* mp_front_link.c: the server beyond the room, and the hub */

/* An open game and its room's rules, which say nothing on a server without filters. */
struct rac4_front_listed {
    struct mp_game game;
    int campaign; /* it plays the campaign: `plays` and not the game's own advert */
    struct mp_coop_advert plays;
    openrac_listing rules;
};

/* Before a server is opened (rac4_mp_open). */
void rac4_front_link_opening(void);
/* Each frame, before and after the login. */
void rac4_front_link_tick(void);
/* The player leaves online play. */
void rac4_front_link_close(void);
/* Discovers the service at `address`. NULL keeps an open hub or starts the configured one.
 * Returns 0 for an invalid address. A typed host can ask for the game port in `fallback`. */
int rac4_front_hub_open(const char* address, char fallback[262]);
/* The address of the hub once it turned out to be a game server's, "" otherwise. */
const char* rac4_front_hub_direct(void);
/* Whether a screen of the co-op games is up. */
int rac4_front_in_coop(void);
/* Asks for the open games, the co-op ones on their screens, and the last answer. Returns 0 when
 * the server is not asked now. */
int rac4_front_ask_games(void);
const struct rac4_front_listed* rac4_front_listed(int* count);
/* Whether one came since the login. */
int rac4_front_is_listed(void);

/* mp_front_person.c: whoever is on the server */

/* Fills what every list shows of the player with `session`: names, card, flags, powers. */
void rac4_front_person(openrac_front_person* out, int32_t session, const char* name);
/* The flags alone, for a line of chat. */
uint32_t rac4_front_person_flags(int32_t session);
/* Copies a name without the tag a server puts behind it. */
void rac4_front_bare_name(char* out, size_t size, const char* name);
/* Carries out a command about one player. Returns 0 when it is not one, or about somebody only the
 * launcher knows. */
int rac4_front_person_command(const openrac_front_command* command);
/* Tells the staff's acts and reasons to the state. */
void rac4_front_fill_staff(openrac_front_state* state);
/* The services of the port's own Multiplayer tab (mp_front_tab.c). */
void rac4_front_tab_open(void);

/* mp_front_state.c */

/* Fills the state from the client, the room and the launcher. */
void rac4_front_live(openrac_front_state* state);
uint64_t rac4_front_game_key(const char* code);
/* The number an invitation of this server has in a state. */
uint32_t rac4_front_invitation_id(uint64_t id);
/* The team a player goes to when the staff moves them. */
int rac4_front_next_team(int32_t session);
/* The slot of this console's player `seat` (0 or 1), -1 when it has none. */
int rac4_front_own_slot(const struct mp_client* c, int seat);
/* The map FIND GAME shows. */
void rac4_front_show_game(uint64_t key);
/* RESULTS are on show until the player leaves them. */
void rac4_front_results_seen(void);
/* Whether the results of a match online wait to be seen. */
int rac4_front_has_results(void);

/* How many of this player's friends are in the game `code`, and whether one invited there. */
int rac4_front_friends_in(const char* code);
int rac4_front_is_invited(const char* code);

/* mp_front_coop.c: the campaign with others */

/* What the co-op screens show, and the players of a campaign's room. */
void rac4_front_fill_coop(openrac_front_state* state);
/* Returns whether it was one of theirs, or about the campaign's room. */
int rac4_front_coop_command(const openrac_front_command* command);
/* What opens a room of the campaign or enters one: 0 when nothing was asked of the server. */
int rac4_front_coop_enter(const char* code, int route);
/* What a campaign of an invitation is, "" for a broken advert. */
void rac4_front_say_coop(char* out, size_t size, const uint8_t* advert, size_t bytes);

/* mp_front_saves.c: this player's saved campaigns */

/* The card's slots, those without a campaign unused. */
const openrac_front_save* rac4_front_saves(int* count);
/* The planet the one in `slot` goes on on, 0 for none. */
int rac4_front_save_level(int slot);
/* Marks which of that planet's missions are open in it, and how hard they were won. */
void rac4_front_save_missions(int slot, openrac_front_mission* missions, int count);

/* mp_front_drive.c */
/* A room was asked for: its box until the answer, or that it could not be. */
void rac4_front_entering(const char* title, const char* text, int asked);
/* What every room's request ends with: the keys of those this player blocked. */
void rac4_front_put_blocks(uint8_t* out, size_t* at);
/* What this player is called, before a server knows better. */
const char* rac4_front_player_name(void);
/* A box with a trouble, and one with something good to know. */
void rac4_front_tell(const char* title, const char* text);
void rac4_front_say_note(const char* title, const char* text);
/* Takes or refuses an invitation of a player of this server. */
int rac4_front_answer_invitation(uint64_t id, int accept);
/* Into the game of a player here. Returns 0 when the server is not asked. */
int rac4_front_follow(int32_t session);
void rac4_front_command(const openrac_front_command* command);
/* Each frame: what waits for the server. */
void rac4_front_tick(void);
/* Supplies the current notice and any rules waiting for the player's answer. */
void rac4_front_fill_messages(openrac_front_state* state);
/* Returns to a live game or joins the first available server. */
void rac4_front_go_online(void);
/* The last server address, kept for a retry even after the connection ends. */
const char* rac4_front_here(void);

/* Whether the player has passed the server's login, rules and password. */
int rac4_front_connected(void);

#endif
