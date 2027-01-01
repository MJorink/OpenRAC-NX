# Deadlocked: online play

What the disc's net code does (NTSC-U, SCUS-974.65), what answers it in the port, and what is
missing. **C**: read in the matched C or the disc's data. **I**: inferred, with the reason. Nothing
here has been seen in a running game. Up Your Arsenal's study is
[MP_PROTOCOL.md](../../rac3-pal/docs/MP_PROTOCOL.md); its layers are the same, so only what differs is
written out.

Deadlocked shares [player login](../../rac3-pal/docs/MP_PROTOCOL.md#l1-account) and the
[in-game PROFILE box](../../../../launcher/docs/PLAYER_KEYS.md) with Up Your Arsenal.
In `host/mp_front_drive.c`, `follow_profile` waits for the player's choice before opening
the hub. A name or profile change closes the current links and opens the hub again.

## 1. The stack, against Up Your Arsenal's

| | Deadlocked | Up Your Arsenal | Port |
|---|---|---|---|
| Program | the net library is resident (`net.text` 0x01E9A000), the lobby is level 0, maps 41 to 54 **C** | an executable of its own, lobby level 39 | no second program to load |
| Libraries | SCE-RT 2.10 (build paths `scert_2.10_insomniac_branch`), DME, Medius client, rt_msg, rt_udp and rt_p2p, rt_crypt, plus rt_ssl and an HTTP, XML and web page client (SVO 2.11.0561) **C** | SCE-RT 2.7, no web client | answered above the libraries: no socket, cipher or DNAS |
| Servers | `ratchetdl-prod.pdonline.scea.com`, DNAS in both menus **C** | `randc3-master.online.scee.com` | the OpenRAC hub and game servers |
| Topology | client and server through a DME world; one console is host and owns the settings and the match **C** (0x0015A170 connects, 0x0015AA58 joins). Peer paths are in the library; whether the game takes them is not settled **I** | the same | every message is a relay of the game server |
| Players | ten slots, ten heroes, ten DME clients, two on one console **C** | eight | meant for 24 (section 9); ten until the game's tables are widened |
| Voice | the same Nellymoser codec for a USB headset, its transforms VU0 programs **C** | the same | the port's own voice; `host/voice.c` |
| Clans, buddies, ladders, news, files | Medius requests in `src/net/lobby`, one function per request (`net_send_request_CLASS_TYPE`) **C** | the same requests | Medius is never started (`host/mp_medius.c`); the port's own screens will ask the server |
| New requests | class 4: 0x1F, 0x23, 0x25, 0x28, 0x2A, 0x2D, 0x2F, 0x31, 0x33, 0x35, 0x37 **C**: 0x1F channel list, 0x23 chat text, 0x25 chat filter, 0x28 about clans, 0x2F create game, 0x31 clear and 0x33 set the game list's filter, 0x35 game information, 0x37 game list, from their callers; 0x2A has no caller, 0x2D (level 0, 0x0077CCD8) is not known | not there | nothing |

## 2. A room

`online_session_state` (0x00172160) is the net state block. Its +0 is the state: 5 library up, 6
connecting, 7 connected, 8 failed, 9 joining, 10 in the session **C**. +8 is the connection, +0x10 this
console's client, +0x14 and +0x18 its players and guests, +0x1C the clients present, +0x218 the
room's clock in ms, +0x250 set on the host, +0x254 the host's client, +0x258 set offline, +0x6C9
client to slot, +0x7F8 the send flags **C**. The time of a wait is 15 s (0x0015A170) **C**.

Joining **C**: connect, join DME's session, then channel 19 to the host (0x00160068). The host
answers on 21: 1 accepted, 2 full, 3 already in or not known to DME, 5 started, 7 refused account
(0x0015F368). It fills free slots and sends the whole settings object. Then channel 20 carries each
change of a slot. The state byte 7 and up is a match under way.

Rates **C** (0x0015ADA8): `dme_update` every frame; a game report every 15 s; the host counts as silent
after 1,200 ms; a keep-alive request once this client's stream is 1 s old. Up Your Arsenal's 1.5 s
is Deadlocked's 1 s. The movement stream goes out from 0x006E8DC8 as in Up Your Arsenal, four pad
samples to a message.

## 3. Net objects

Two types, as in Up Your Arsenal **C** (0x0015E848):

| Object | Bytes | Owner | Fields |
|---|---|---|---|
| `OBJECT_PLAYER_DATA` | 0xC0 | each player | 17 replicated fields (`rac4_mp_player_fields`); the slot at +0x54; +0xB4 the mask of changed fields, local |
| `OBJECT_GAME_SETTINGS` | 0x1C4 | the host | ten names (16) and clans (8), skins +0xF0, teams +0xFA, clients +0x104, states +0x10E, ranks +0x124 and +0x14C, accounts +0x174, start +0x19C, players +0x1A6, mode +0x1A9, talkers +0x1AC, seed +0x1BC; the handle at +0x1C0 is each console's own |

The rules of the match are a third block, `match_rules` (0x58 bytes), sent on channel 23.

## 4. Channels

All are DME class 2. 0x0015DDF0 registers 0 to 18 and 0x0015E848 the rest right after it (0x0015DD78),
so the numbers follow the order **C** (0x01E9E138 hands out the next number of the class, from 0).
Sizes are what each handler returns **C**.

| Id | Name | Bytes | Against Up Your Arsenal |
|---|---|---|---|
| 0 | `CHANNEL_PLAYER_STATE_CHANGE` | 0x1C | same |
| 1 | `CHANNEL_DAMAGE_EVENT` | 0x1C | 0x20 there; the aim is packed in three shorts |
| 2 | `CHANNEL_PROXIMITY_TRIGGER` | 3 | same |
| 3 | `CHANNEL_VEHICLE_UPDATE` | 0x18, 0x12 with bit 2 of byte 0 | 0x24 |
| 4 | `CHANNEL_PLAYER_KILLED` | 0x18 | 0xC |
| 5 | `CHANNEL_MATCH_STATE` | 0x4E8 | 0x68: here the state and every score table go together |
| 9 | `CHANNEL_PLAYER_STATE_STREAM` | 0x18 + 8 + packed bits, 0x11 more with bit 24 of word 0x14 | the same packing |
| 10 | `CHANNEL_PLAYER_SPAWN` | 0x20 | same |
| 11 | `CHANNEL_OBJECT_LINK` | 8 | same; no sender found |
| 12 | `CHANNEL_GUBER_EVENT` | 12 + bits 4 to 9 of word 0 | replaces channel 7's unit messages too |
| 14 | `CHANNEL_WEAPON_FIRE` | 0x28 | 0x24 |
| 15 | `CHANNEL_KNOCKBACK` | 0x10 | same |
| 16 | `CHANNEL_JUGGERNAUT` | 1 | new |
| 17 | `CHANNEL_PLAY_ON_ALONE` | 1 | new: the client named plays on offline with copies of its objects (0x00703588) |
| 18 | `CHANNEL_UNUSED_18` | 0x100 | new; no sender found |
| 19 to 22 | join request, slot update, join answer, talking flag | 0x58, 0x20, 0xF8, 4 | the answer is 4 bytes there; here it brings every name |
| 23 | `CHANNEL_MATCH_RULES` | 0x58 | new |

6, 7, 8 and 13 have receivers with no handler. The port uses 13 for its own hit claims, 52 bytes, as Up
Your Arsenal's does (`common/net/hits.c`): the OmniWrench (1), the Dual Vipers (2) and the Magma Cannon
(3) are decided by the shooter's console, checked by the target's for time, place, rate and damage.
Byte 0 is the target's slot, 1 the shooter's, 2 the weapon, 3 whether it pushes (1) or hits a vehicle (2);
then the record's four bytes, a count, the flags, damage, power, four floats of push and three of the
place the shooter saw. The Fusion Rifle names its target in the disc's own message.

## 5. Modes and maps

Eleven maps, 41 to 54, each with a split-screen program 20 higher (22 programs) **C**; the table is in
`host/mp_validate.c`. The mode is a number at settings +0x1A9: Conquest 0, Capture the Flag 1,
Deathmatch 2, King of the Hill 3, Juggernaut 4 **C** (the create screen's texts, in the order that
`mp_game_options_apply` turns into the number). The lobby packs a game's options into words by a table of 70 rows of 16 bytes at
0x004B7210 of level 0 **C**; its columns are the word and the bits.

## 6. What stands

Nothing here has run in the game or against a server.

| Piece | File | State |
|---|---|---|
| The server's wire, frames, clock, keep-alive; movement's repeats, playback; resends | `common/net` | tested; rac3 has its own copies until a later step |
| Link, login, list, create, join, seats, host change, kick, resume, movement over UDP | `host/mp_client.c` | tested against a server in memory with a third of the datagrams lost |
| Checks of every message and object, against the loaded map's own counts | `host/mp_validate.c`, `mp_ids.c` | tested with broken and random input |
| Net objects | `host/mp_objects.c`, `mp_netobj.c` | tested with three consoles, and through the game's calls |
| DME | `host/mp_dme.c`, `mp_net.c` | tested through the game's calls, on a room written in the test |
| Medius, the network adaptor | `host/mp_medius.c` | never started |
| No headset codec | `host/voice.c` | compiles |
| A game from its room to its map and back, the results | `host/mp_match.c`, `mp_results.c` | tested on memory written in the test |
| Hub, ladders, friends, clans | the menus' lane | in work |
| Chat, voices, marks | `host/mp_chat.c`, `mp_ping.c` over `common/lib` | chat and marks tested with ten consoles over a real server, without the game |
| Scoreboard, names, who left, spectating | `host/mp_hud.c`, `mp_spectate.c` | tested on memory written in the test, and in pictures |
| Look and camera options | `host/mp_controls.c` | tested on memory written in the test |
| Online screens (`openrac/mp_front.h`), the game's message box | none | to do |

The server drops a client that said it resumes after 5 s of silence. So the keep-alive worker starts
with the login, before any load, and not with the room.

## 7. Where the binding cuts

`libraries.tsv` names each function, at the end of the file. Until `rac4_mp_open` they answer that
there is no network, and a match with no network runs as on the disc.

- **Order.** The port's screens log in and enter the room. Then the game's own 0x0015D818 (start),
  0x0015A170 (connect) and 0x0015AA58 (join) run and find it done. `dme_update` calls the game back:
  joined, each client, the host. On the host 0x0015B498 then makes the settings object.
- **After a match** the game leaves (0x0015B370) and joins again. The server's room stays, so the
  players do not part. What another console sends in between waits, and objects are asked for again.
- **A lost link** sets the byte `online_session_state` + 0x1681 once the seat cannot be had back. In
  play, the game ends the match with its own message. Before play, the console leaves as described
  below. The settings stay readable until it leaves.
- **Callbacks of objects** look their object up with `net_object_get_data` and some leave the id out
  (0x0015F110, 0x0015F1D0, 0x0015F228), so the port gives them the object the callback is about.
- **The host gives the settings up** when a match starts (0x0015F0D0). The port keeps them the host's
  and passes them on when he leaves.
- **Starting a match** closes the room to new players. The [host can start alone](MP_ROOMS.md)
  or with all guests ready. State 7 in slot 0 and the room clock plus 4 s at `settings` + 0x1A0
  start the countdown. At map load the port copies the player count at +0x1A6 to +0x1A8 as
  `mp_lobby_menu_start_game` does. The map loads through 0x0015F0D0 and 0x0045CA60.

### Waiting for other players

On the disc, mode 15 (`GAME_STATE_MATCH_WAIT` in `level_main_loop`) spawns remote heroes. A guest
reports state 8 for its local slots on channel 20 once it counts a network record for every hero
including bots. The host checks the reports and the heroes. Each console also ticks a local
1500-tick timer, about 25 s at 60 updates per second. Expiry sets slot 0 to 8 even with missing
heroes or reports. The wide room changes the loop bounds, leaving the timer in place. This takes
two passes through the fade and depends on the console still running the loop.

For NTSC-U and PAL, `mp_match.c` uses the time `net_create_player` puts at +0x1C of each player
object as the load time. The local record distinguishes the wait from earlier network updates
during loading. The host publishes the earliest load time plus `kMapWaitMs` (10 s) at `settings`
+0x19C while slot 0 is still 7. It starts sooner if all occupied slots have heroes and every
guest has reported. A split screen has a slot per player. A change of host, a departure or a
replay does not restart the wait. Load reports clear the unused text so older builds accept them.

State 8 in slot 0 starts the fade. If a hero is missing at the deadline, the host still sends
state 7 with the deadline until all occupied slots have heroes. This gives older guests their
usual time to spawn those heroes. The host restores state 8 locally after each network update.
A guest missing the start uses the deadline it saw in the settings or calculated from player
objects. Even without either message it waits at most 10 s on its own monotonic clock after
loading. With a silent host or a broken link, consoles can start on different frames. The host's
channel 5 message supplies the match clock when it arrives.

### When this console cannot start

On a single-player console in an online match, the local wait starts with the local player record
or, if it is missing, the first completed level frame. Each network update counts at most 250 ms
of monotonic time. A reconnect pauses the count while the server holds the seat.

- After 30 s of that wait, leave if the host announced state 8, its start time has passed or the
  match clock is running. Closing the room at countdown and a guest's own 10 s release do not
  establish that the match has started.
- Leave as soon as the room ends, the player loses the seat or the server rejects the game data.
  During loading, wait for the first safe map update. A stopped loop cannot return to the menu
  until it runs again.
- Without a start, leave after 150 s. This allows older servers their full 120 s wait.

Play mode with a local hero on the network and a started match clock ends the check for this map.
Death, spectating and respawning cannot restart it. Split screens, bots, local matches and campaign
co-op do not use it.

The console logs the reason and sends the usual leave if it still has a seat, so the server can
hand the room to another host. The game quits to level 0 before the session releases its settings.
There are no results or automatic rematch. With a live connection the player returns to the online
main menu. The error shows the server's reason when available. Otherwise it reads "The match
could not start on your side. Please try again." No new packet is needed.

### A room member who loads late

The disc calls `net_player_record_spawn` in the wait. During play the port also calls it for a
new remote record in its assigned slot. The map's `hero_net_spawn_remote` uses the slot's skin,
the player's team, position, health and equipment. The game recounts heroes and teams after a
late spawn. Messages that need the sender's hero can then leave the queue. The host sends the
late console the running match on channel 5, including the start time, scores and node owners.

The relay can replay the settings and player objects. The match's other messages that arrive during
the load wait in the client's queue (`mp_client_deliver`) and reach the map in its first frames, so
a late player gets the captured nodes, the flags and the vehicles as the others have them. Two
things would undo a part of that, so the map's events (channel 12) wait for both, at most 3 seconds
(`events_wait` in `mp_net.c`):

- The map's objects set themselves up in its first frame, and a node is nobody's then.
- A player's spawn takes him out of any vehicle. The game applies a spawn only with his next
  movement, so that goes past the waiting events.

Events that never reached this console, as while its link was lost, are still missing. Older builds
have no spawn pass during play and can miss a late hero. A silent host cannot send current scores or
settle the match until it returns or another host takes over.

`rac4_mp_net` exercises the wait, deferred messages, failed starts and joining again.
`rac4_mp_match` checks the score columns. Both use in-memory rooms of 2, 10 and 24 players.
`rac4_mp_front` checks the return to the online menu and the error notice.

## 8. What the server needs (OpenRAC/Server)

No server was changed or asked. Each point is what this client sends or expects.

1. HELLO version `rac4-online-1`, and the family `rac4-60-1` with its own list.
2. Extensions in HELLO: `EXT_SECURE_UDP`, `EXT_RELAY_STATE`, `EXT_FILTERS`, `EXT_ROOMS` and
   `EXT_STATE_REPEAT`, with their meaning for Up Your Arsenal: packet 20's grant, movement in
   `PACKET_RELAY_STATE` over UDP or TCP, bundles with acknowledgements, a new generation with each
   change of the roster.
3. HELLO's width byte: the players this build can show, 10 now and 24 once section 9 is done. The
   ids have Up Your Arsenal's form (`mp_ids.h`): a room of 16 or fewer has the game's own bytes.
4. Relay checks for the table in section 4 in place of rac3's: 19 and 20 are the join and slot
   channels, 5, 17, 21 and 23 are the host's alone, class 0 is nobody's. Channel 13 is the port's
   hit claim, 52 bytes.
5. Relay kinds 1, 2, 3, 8, 9 and 10, and 4 and 5 in rooms wider than ten (section 11). A settings record has 16 + 452 bytes
   and no trailer, a player's 16 + 192.
6. Samples: channel 9 without a bit of 0x50, whole or its first ticks (bits 0x0C of body byte 0x17 are
   0x08), and copies of channels 0, 1, 3, 13, 14 and 15, which also go over TCP.
7. The advert: 126 bytes, version 1 (`mp_advert_write`). `PARTY_CREATE` and `PARTY_JOIN` keep working
   in their first form after the filters are negotiated. CREATE2, JOIN2 and LIST2 are for passwords,
   private rooms and filters, with Up Your Arsenal's rows, policy version 1.
8. `PARTY_RESUME` with the room's code, held session and token, and the count of frames that came; its
   answer ends with the server's count, and each side sends the rest again.
9. The hub: servers that list the family, and ladders and career bytes of Deadlocked's sizes.
10. Signed results: a schema for 0x4E8 byte tables of ten players and five modes, wider with 24.

## 9. Past ten players

Rooms are for 24. Rows 0 to 9 of each table stay in the game's memory, 10 to 23 are the port's
(`host/mp_wide.c`). hostgen writes the game's C through it (`mp/wide.json`, `trespasser/translator/csource/wide_c.py`):

- each access of a table goes through `rac4_mp_wide_address`, which changes an address past the tenth row
  and gives every other one back as it came;
- each count of ten players becomes `rac4_mp_wide_bound(10)`: the room's width, 10 without a wide room;
- the rows of `mp/wide_c.tsv` say what the rule cannot tell, and `hand/` has the functions with lists of
  ten on their stack.

After a translation, this fails on every count of ten, table or array reached by a player's slot that has neither
such a row nor a reason in `checks/player_rows_allow.tsv`:

    python3 port/trespasser/translator/checks/player_rows.py GEN --allow port/game/rac4-ntsc/checks/player_rows_allow.tsv

It does not follow a slot that was kept in an object or came in a message.

`MP_ROOM_LIMIT` is 24: every room is made for 24 players unless its host chooses fewer. Played so far, each
console a real game: 12 in all five modes, 16 in Team Deathmatch and Conquest, 24 in Team Deathmatch.

Ids of 4 bits **C**:

| Where | What | Past 16 |
|---|---|---|
| 0x00511318 `guber_make_id` | creator << 28, category << 24, a use count in bits 12 to 23, the slot | bit 23 is the creator's fifth bit, the count 11 bits |
| 0x0015C6E8 | a shot's or a player's id: client << 28, type << 24, a count from 1 | the same bit |
| 0x0043BB28, 0x00446848 (level 41) | `id >> 28` against this client | `mp_uid_creator` |
| `guber_type7_elect_client` | `id >> 28` in a hash, the same on every console | stays |
| 0x0053C920 | an event's sender, bits 10 to 13 of its head | the relay's sender; `guber_type7_handle_control_event` takes the owner from it |
| 0x00703320, channel 14 | byte 2, `& 0xF` | bit 0x10 is free; the sender writes the whole number |
| 0x006EA9C8, 0x005198B8, 0x007034B8, channel 15 | byte 13, the high half is the kick | byte 15 has the whole slot; the game leaves it unset |
| 0x0054AFB8, 0x00703588, channels 16 and 17 | a byte cut to 4 bits | the whole byte |
| 0x00512748 | a moby's team, bits 11 to 14 | its colour only: `WIDE_TINT` picks one of the ten |
| settings +0x1AC | who talks, 16 bits | the port's own voice does not use it |

An id made by nobody (-1) has 15 there, and 31 with the fifth bit, which no client of 24 has.

Tables of ten rows **C**:

| Table | Rows |
|---|---|
| Settings object (0x1C4) | names, clans, skins, teams, clients, states, ranks, accounts |
| Join answer (channel 21, 0xF8) | names and clans |
| Match state (channel 5, 0x4E8) | every mode's score columns |
| `online_session_state` | clients present, client to slot, last heard, kept names, teams and values |
| 0x01F31380 | the players' network records, 0xAD0 each |
| `hero_list` and the heroes | ten of 0x31F0 bytes |
| 0x002121A0, `match_results` | copies for going on alone, results |

| 0x01F0C850, 0x001D3F90 | the other consoles' heroes (0x3AB8 each) and inventories |
| `MP_WIDE_HERO`, `MP_WIDE_COLORS` in `host/mp_wide.h` | what each hero has beside them, and the colours by team |

About 150 functions run to ten over them. The ids inside channel 12's events are whole words, so bit 23
serves them. Two more places hold ten and are the port's now, in `GUEST_PORT_LOW`:

- the menu unpacks the players' skins behind its data, where ten fit (0x00707A98): those of slots 10 to
  23 go to 0x50000000 (`hand/overlay_707A98.c`);
- a Conquest node keeps its players' votes in 3 x 10 bytes: 3 x 32 at 0x50700000, by the node
  (`hand/overlay_40F880.c` and the three beside it).

A jump pad (0x004B04F8) and a teleporter (0x003DF978) have two more copies of their variables there.
The first 7 MiB are available for skins. Votes use 4096 × 96 bytes and end just before 0x50760000.
The 640 pairs of 512-byte pad records fill the rest through 0x507FFFFF.

The HUD sorts up to 24 scores using `HUD_ROWS` and `HUD_ORDER`. The port draws the full scoreboard
separately from the game's limited set of visible rows.

## 10. For the port's screens

A screen reads `struct mp_client` (`rac4_mp_client()`, NULL while closed) and never writes it. All of
it is the game thread's. Constants of a room's size are `MP_ROOM_LIMIT` (rooms this build makes, 24) and `MP_DISC_SLOTS` (rows of the game's own tables).

**The link** (`mp_net.h`)

| Call | Does |
|---|---|
| `rac4_mp_part(&part)` | once at start: the extension bits a part speaks and its packet handler |
| `rac4_mp_rules(ask, user)` | who shows a server's rules; without one a server with rules is not entered |
| `rac4_mp_open(address, name, locals)` | connects; 0 when it cannot. `locals` 1 or 2 |
| `rac4_mp_pump()` | reads and sends; every frame a screen is up (in a map the game's `net_update` does it) |
| `rac4_mp_ended()` | why the link ended: `enum openrac_net_error`, -1 lost, 0 none |
| `rac4_mp_close()` | leaves and closes |

`client->phase` goes GREETING, OFFER, CHALLENGE, PROOF, READY. RESUMING, or `resume.until` set, is a
link that broke while its seat is asked back: show "reconnecting", up to two minutes. `client->features`
and `client->offer` are the server's `FEATURE_` and `OFFER_` bits.

**The browser.** `mp_client_list(c)` at most every 2 s; then `games[game_count]`: code, host, players,
capacity, and `advert` (mode, level, name, started, the 0x58 bytes of rules). `mp_client_list2` answers
through the packet handler as `PACKET_PARTY` with the opcode `PARTY_LIST2` first.

**A room** (`mp_match.h`; the staging room and what follows)

| Call | Does |
|---|---|
| `rac4_mp_match_rules(mode, rules)` | the disc's rules for a mode, to change and put in the advert |
| `rac4_mp_match_create(&advert, &player)`, `_create2(…, rest, size)` | makes a room |
| `rac4_mp_match_join(code, &player)`, `_join2(&player, rest, size)` | joins one |
| `rac4_mp_match_change(slot, team, skin, ready)` | this console's own slots, while staging |
| `rac4_mp_match_can_start()`, `_start()` | the host alone or with every guest seated and ready |
| `rac4_mp_match_countdown()` | seconds to the map, -1 before the start |
| `rac4_mp_match_leave()` | leaves the room, the link stays |
| `rac4_mp_match_update()` | called by `net_update` in level 0 and on the map |
| `rac4_mp_match_phase()` | NONE, ENTERING, SETTINGS, ASKING, STAGING, STARTING, PLAYING |
| `rac4_mp_match_trouble()` | why a room was refused or lost, told once; `_reason()` has the server's |
| `mp_client_kick(c, client)` | the host, with `FEATURE_KICK` |

The players of a room are in the settings object, `RAC4_HERE(gaddr, NET_SETTINGS)`: a slot is taken
when its byte at `SETTINGS_CLIENTS` is not 0xFF; its name, clan, skin, team, state (`SLOT_READY` is 6) and
rank are at the offsets in `mp_protocol.h`. `room.member[]` has the consoles: name, `client` (what the
slot's byte names), `away`. The host is `mp_client_host(c)`.

**After a match** the game is back in level 0 with the room still there. `rac4_mp_match_played(0)` says
there are results nobody has seen, `(1)` marks them seen. `rac4_mp_results(&r)` (`mp_results.h`) has the
mode, the winner, the teams' scores and each player's row, best first.

**Rules**, `net_game_settings` (0x001737E8), what `mp_game_options_apply` writes **C**:

| Byte | Rule |
|---|---|
| 0x00 to 0x05 | vehicles |
| 0x0A, 0x16, 0x23 | Conquest's kind |
| 0x18 | time limit |
| 0x19 | frag limit (Deathmatch, Juggernaut) |
| 0x1A | captures (Capture the Flag) |
| 0x1B | Conquest's score / 10 |
| 0x1D | time on the hill / 30 |
| 0x1E | last one alive |
| 0x22 | teams |
| 0x24 | respawn time |
| 0x37, 0x39, 0x3A | Capture the Flag's options |
| 0x3C | weapons, a bit each |

**The way in** (level 0). `mp_menu_change_page` (func_L00_00719430) opens a page: 0xE is the network
setup, the disc's own way online, and 0x1A the page before it. The menu's manager has the page at
+0x108 and the next at +0x118. A wrap that sees 0xE opens the port's screens instead.
`mp_menu_manager_update` is func_L00_00718910, `mp_menu_draw_frame` func_L00_00707F28,
`mp_menu_pad_event` func_L00_00718768, a menu's sound func_L00_007647B0 (3 move, 0x1C select, 0x1A and
0x1B back).

**Fonts.** Three: headers at 0x0021DE98, glyphs at 0x0021DEA8, kerning at 0x0021DEB8. A header has the
palettes' count at 0, the pages' at 4, the palettes' format at +0x30, the pages' at +0x40, sizes as powers
of two at +0x50, palette offsets at +0x90, page offsets at +0xD0. Pages are swizzled. A glyph's record is
Up Your Arsenal's.

## 11. The wire

Frames and packets are `net_wire.h`'s; numbers are big-endian outside the game's own bytes, which are
little-endian. Text has a u16 length.

**HELLO**: `rac4-online-1`, player name, flags u8 (`CLIENT_RESUMES`, `SLOTS`, `KEEPS_ALIVE`, `KEYS`, `POLICY`,
`CHAT`, `EXTENDED`), relay protocol u16 = 1, build text, region u8 = 2, width u8 = `MP_ROOM_LIMIT`, mods text
`none`, extensions u32: `EXT_SECURE_UDP`, `EXT_RELAY_STATE`, `EXT_FILTERS`, `EXT_ROOMS`, `EXT_STATE_REPEAT`
and those of the parts. A resume sends the same bits. Width 24 also means the ids of section 9.

**A room** is `PARTY_CREATE` (title, `rac4-60-1`, locals u8, capacity u8) followed by `PARTY_ADVERT`; or
CREATE2 followed by the same advert. Every member needs `PARTY_INFO` and `PARTY_SLOTS`, whose seat is
the DME client on every console. The host sends `PARTY_STATE` with started 1 and open 0 at START.

**The advert**, 126 bytes: version u8 = 1, mode u8 (section 5), level u8 (41 to 54), players u8, capacity
u8, started u8, name 32 bytes, then the 0x58 bytes of rules at 38.

**A relay**: target session i32 (0 everybody), kind u8, then:

| Kind | Body |
|---|---|
| 2 object | id, type, owner, creator as i32; then 0x1C4 bytes (settings, type 1, the host's) or 0xC0 (player, type 0, the slot at +0x54). An id is (creator's client + 1) << 16 and a count |
| 3 object gone | id i32 |
| 4 wide settings | before every settings object in a room wider than ten: id i32, then slots 10 to 23, always 14 rows, a column at a time: names 14 x 16, clans 14 x 8, skins, teams, clients, states 14 each (client 0xFF is free), ranks f32 (+0x124), ranks f32 (+0x14C), accounts i32. 564 bytes |
| 5 wide match state | before every channel 5 message in a room wider than ten: width u8, then for slots 10 to width - 1 a column at a time in the order below: four tables of 9 s16, s32, twelve s16, six u8, f32, f32, three s16. 1 + 120 a slot |
| 8 replay | nothing: send your objects again |
| 9 kinds | nothing: the sender reads kind 10 |
| 10 game message | flags u8 (with a bit of 0x50 reliable, 0x80 may be replaced), class u8 = 2, channel u8, the message (section 4) |
| 1 | the same without the flags, to a member that has not said 9 |

Kinds 4 and 5 are not sent before rooms are wider than ten.

**Who may send**: 5, 17, 21 and 23 the host; 19 and 20 anybody, to the host; the rest a player for a slot
of its own. 5 is the match's state while byte 0xC is not 0x82, and its result when it is.

**Channel 5**, 0x4E8 bytes. Rows are the slots, ten of them:

| At | What |
|---|---|
| 0x000 | u8 why it ended |
| 0x004, 0x008 | s32 time limit, start |
| 0x00C | u8 0x82 final, else the match's state |
| 0x00D | u8 teams |
| 0x00E | s16[10] a team's score (Conquest: nodes' points) |
| 0x02C, 0x030 | s32 winning team, winning slot, -1 for none |
| 0x034 | s32 clock |
| 0x038 | four tables of s16[10][9] by weapon |
| 0x308 | s32[10] |
| 0x330 | twelve s16[10]: 2 at 0x358, 6 kills at 0x3A8, 7 deaths at 0x3BC, 8 suicides at 0x3D0 |
| 0x420 | six u8[10]: 4 captures at 0x448 |
| 0x45C | f32[10] seconds on the hill |
| 0x484 | f32[10] |
| 0x4AC | three s16[10]: the last, 0x4D4, a player's Conquest score |

The host marks a running state sent to one late console with `R4LS` at +0x00 and state 1 at +0x0C.
The disc's `net_apply_score_message` reads only the clock, team count, state and eight node owners
for a running match. The port also reads all ten rows at +0x38, team points at +0x0E and ten
team flag counts at +0x2C. Extra rows wait in the same order as their channel 5 messages. As for
the final result, the receiver counts queued kills before replacing the scores. The ordinary
start broadcast and the final result keep their disc layouts.

A player's score is his Conquest score in that mode; in the others kills less suicides (not on the hill),
ten for each capture and his seconds on the hill **C**.

**The host's report for signed results** (`EXT_RESULTS`, `host/mp_report.c`). A solo start sends
neither checkpoints nor final reports. The server needs two starting sessions to track a match.
The host checks the saved starting count even if the current player count changes.

After `RESULTS_START`, a report carries the operation u8, match id (16 bytes), epoch i32, sequence
i32, width u8 (at least 10), reason u8, winner i32, u16[10] team scores, then for each slot u16
kills, deaths, suicides, u8 captures, u8 saves, u16 objective.

## 12. Movement in rooms of 24

`EXT_STATE_COMPACT` = 0x80000, asked for in HELLO with `EXT_STATE_REPEAT` and granted in the extensions of
`PACKET_SECURE_UDP`. It is the same for both games (`common/net/compact.c`). Without the grant every byte
is as before. With it each end writes the form below on UDP and still reads the older one. TCP
(`PACKET_RELAY_STATE`) keeps full stamps.

A player is named by his seat, the DME client of `PARTY_SLOTS`, 0 to 23. A seat can pass to another
player only with a new roster, and that begins a new generation, so a generation and a seat name one
player. Numbers are big-endian. A u8 generation and a u16 sequence are the low bits: the reader takes
the nearest to the generation it knows, and to the highest sequence it has of that player in that
generation (0 when it has none).

| Bytes | Client to server | Server to client |
|---|---|---|
| 4 | 0 | 0 |
| 1 | 0x81 | 0x82 |
| 1 | generation of the acks | generation of the ack |
| | u32 wanted: a bit for each seat whose movement is to come at the full rate | u8 1 with an ack, else 0 |
| | u32 acked: a bit for each seat with an ack | u16 the client's own sequence that came, with that ack |
| | u16 for each bit of `acked`, the lowest seat first | |
| | samples to the end | samples to the end |

A sample: length u16 of what follows, seat u8 (to the server the target or 0xFF for everybody, to the
client the source), generation u8, sequence u16, DME's flags u8, channel u8, the message. It stands for the
full stamp with relay kind 10 and class 2. At least one sample follows. One datagram holds samples of any
number of players and at most 1,162 bytes.

- **Acks** say, as before, that this packet and all before it came. The client puts one into the two
  uploads after a player's sequence moved, not into every upload.
- **Joined datagrams.** The server may gather what came for one member for up to 4 ms. The older form's
  reader takes samples of several players in one bundle too, so that needs no grant.
- **Wanted.** For a player whose bit is clear the server forwards only movement that is whole (bits 0x0C
  of body byte 0x17 are not 0x08), 15 packets a second, and no partial one but those that end with a full state (bit 0x01 of that byte):
  no other packet repeats that state. Copies of events always go.
  The last list counts for 1 s, then everybody is wanted. With eight players or fewer, a console's second
  one counted, the client sets every bit. In a larger room it sets at least eight: everybody who hit or
  pushed one of its players or came into the match in the last 2 s, then the nearest, where one in view
  counts as half as far (`common/net/wanted.c`). Flag carriers and spectated players are to follow.
- **Partial packets.** A client with the grant sends them in a room of any size, as the server holds them
  back for whom they are not wanted. Without it a client stops them with more than eight players, not
  with a room made for more.
