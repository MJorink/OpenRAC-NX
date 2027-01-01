# Two players in Size Matters

The PS2 game has a mode for two players at one console, which the title menu calls "Multiplayer Game". It has no
network play of its own; the port adds one, [below](#the-same-match-at-two-computers), and shows it in the title menu with
what the disc [still has of the PSP game's](#what-the-disc-has-of-the-psp-games-online-play).

## The game's own mode

| | |
|---|---|
| Menu | module 20, the lobby: type of game, mode, map and both skins, then the weapons |
| Levels | modules 16 to 19: Island Escape (16) and Danger Valley (17) are the first two on the menu |
| Types | co-op: both players against the level's clock and tasks; versus: one against the other |
| Modes | Iron Lombax (co-op or versus) and Capture the Flag (always versus). The game knows a death match too, which its menu passes over |
| Picture | two views, one above the other: each is as wide as the screen and half as high, with the same angle from top to bottom as a view of the whole screen |
| End | the task done or failed, the clock, or a limit of time; then a page of results, and Cross goes back to the menu |

A level has two records of players and no more. A step of a level is a 30th of a second, and it reads both controllers
once, at its start (`UpdateControllers`, LEVEL_16 + 0x078BF8). `UpdateTwoSideMatchRules` (LEVEL_16 + 0x114F00) ends a
match; `D_001B8364` there is the limit of time in seconds, 0 for none.

In the menu, Triangle asks whether to quit, and Square says yes.

After some minutes without a button the game darkens the whole picture by about two thirds, in the results too, until
the next button. That is its protection of the screen (`UpdateDisplayAndMode`, LEVEL_16 + 0x018900).

## The same match at two computers

`host/coop.c` plays such a match from two computers. Each runs the whole game, for both players, from the same two pads,
as one console would; what travels is the pads. It rests on the shared code of a game in step
([game/common/net](../../common/net/README.md)), which comes from Deadlocked's co-op campaign, and on the port computing
the same memory from the same pads.

1. **At the title** the two programs tell each other their build, a checksum of the game's memory before its first step
   (the disc) and the first player's language and date (`host/coop_start.c`). Two unlike ones do not play together. From
   here to the end neither has a memory card, and no options are remembered.
2. **Up to the menu before the match** the port presses the buttons itself, the same way in both: past the films, then
   "Multiplayer Game".
3. **There the two meet**: the first player's program sends the second's what its memory lacks, his options among it.
   From here on the pads count. The first player sets the rules, the second chooses his skin, as with two controllers at
   one console.
4. **A tick** is the first read of the pads after a vertical blank. This player's pad goes out some ticks ahead, and the
   tick waits until the other's is here. The scheduler's clock (`host/threads.c`) stands still in such a wait and in a
   load, so the two games count the same blanks however long either takes. The delay follows the line, from three ticks
   (100 ms) on.
5. **The check**: in 30 ticks each program goes once through the game's memory. When a share of it differs, both stop at
   one tick and the second player gets the first's memory. After six such meetings without a round alike between them the
   two are taken to be unlike, and each goes on by himself.
6. **The end**: whoever loses the other goes on alone, with a pad at rest for him. Back at the title each plays by
   himself, with his own card and options.

Sound moves with the game's blanks instead of the device's (`openrac/in_step.h`), because the game asks whether a sound
still plays and goes by the answer. The device gets it from a queue, about 40 ms later.

Each player sees his own view on the whole picture (`host/coop_view.c`). In memory the game has both views as at a
console: only what the window gets of them differs. Outside the four levels, in the menu and in the scene at the end of a
mission, both see the game's one view, which is drawn for a 4:3 picture.

### Starting a match

Both players need the same build of the port, the same disc and no mods. The title menu is where a match begins. Its row
**Multiplayer Game** opens a page with three rows:

- **Offline**: two players at this computer, the game's own mode as it always was.
- **Create Game**: the staging room, with the code in large letters, which is copied too, and a place for each of the two
  players. The first player sends the code to the other. The disc calls it the password.
- **Join Game**: six places for the code. On a controller up and down change the letter, held they go on by themselves, left
  and right change the place, and Square empties it. A keyboard types the letters, or pastes a message that has the code in
  it; Backspace, Enter and Escape are Delete, Join and Back.

Triangle goes back a page and leaves the room. Once both are there the two programs go to the menu before the match by
themselves. The first player picks the kind of game and the map there and starts it. After the match both are at the
title again, and the next room can be opened.

The port's menu has the same room on its **Multiplayer** page (**Create a room**, **Join the room**): it is one state, and
a room opened in one of the two shows in the other. That page alone says how long one's own buttons take, and has the way
out of a match: **Leave the match**, after which the other plays on alone.

**Server** on that page is where rooms are looked for, from the title menu too: the hub of OpenRAC's online play unless the player types another, a
hub or a game server ([SETTINGS.md](../../../../docs/port/SETTINGS.md)). From a hub the port takes the list of game
servers, opens a room at the one that answers soonest, and looks for a code at each of them
([match_servers.h](../../common/include/openrac/match_servers.h)). Nothing goes to a server before the player has
chosen to create a room or to join one. The server carries a room as a party for two of the family `rac5-60-1` (`rac5-50-1` for the PAL disc, whose game steps at another pace: the two cannot play together), and knows nothing of the game; one
at home does as well.

`host/coop_room.c` is the room ([match_room.h](../../common/include/openrac/match_room.h)). The port's page is shared: a
game that two computers play in step gets it by setting `openrac_game_match_room`. The title menu's pages are this
game's:

| File | |
|---|---|
| `host/room_page.c` | what the player does on the pages and what follows from it, without the game: `rac5_room_page_test` plays it |
| `host/room_code.c` | the code as it is entered |
| `host/room_draw.c` | how the pages look |
| `host/room_menu.c` | the pages in the front end: its step and its drawing give way to them while one is up. With none up both only pass the call on, and the front end's own state stays the title menu's all the time |
| `host/room_texts.c` | which of the disc's texts say what, and the four that it lacks |

For tests, `OPENRAC_COOP_ROOM=SERVER[:PORT]` opens a room before the game's first step, and with `/CODE` enters one.
`OPENRAC_COOP_TEST` lets two programs of one computer play without a server, and can make their line slow and lossy.

### What was tried, and what is missing

| Tried with two programs and pressed buttons | Result |
|---|---|
| title, menu, match, results, menu, title | both end the game for two at the same tick |
| a line of 40 ms each way that loses one packet in twenty, at the game's speed | no difference in some 4,000 ticks |
| over a server on the same computer, encrypted and not | no difference |
| a room by the menu's page, over a hub on the same computer: created, joined by a code half typed and half pressed, played, left | no difference; the one who stayed goes on alone |
| back at the title, a second room in the same two programs with the roles exchanged | no difference |
| a room by the title menu's pages: created, its code typed at the other, a match played; and in two other programs out of the menu before the match and a second room with the roles exchanged | no difference |
| a game for one from the title into the first level, in the program before those pages and in the one with them | the same memory at each of 5,199 blanks |
| a Linux program with a Windows program over that server | no difference |
| one program ends or is killed | the other goes on alone |

Every one of these was on one computer. Two computers over the internet, two people, a co-op mission to its end, a full
room, two unlike builds and processors other than x86-64 were not tried.

On the title menu's pages the controller, the keyboard, a code that no room has, a server that does not answer, and a
room left and made again were tried with pressed buttons, in English and with the disc's French texts, which this disc
does not choose by itself. Pasting, the mouse and the screen's own pad were not.

Missing: coming back after a broken connection, and handing over the sounds that play when a difference is repaired:
both programs begin them anew. When one computer is too slow for the game, the other waits for it, and the delay of the
slow one's own buttons can grow to 20 ticks.

### Whether two programs compute the same

`OPENRAC_MEMORY_SUMS=PREFIX[@BLANK]` writes a checksum of every 64 KB at every vertical blank, and with a blank the whole
memory at it. [memory_sums.py](../../../tools/game_checks/rac5/memory_sums.py) says where two such runs part, and in which
words. `OPENRAC_AUDIO_TICKED=1` takes the one known source of difference out of a game for one player: the films follow
the sound that the device has played, and the game's list of its sounds goes by when they end. The options that the port
remembers must be the same too.

A match for two of 6,999 blanks, played by the same buttons, has the same memory at every blank in two runs, and on
Windows and on Linux.

## What the disc has of the PSP game's online play

The PSP game played over the air (ad hoc) and over the internet (infrastructure). The PS2 disc has no code for either
network. It still has the menus, in part. Places are in the NTSC-U modules; the names of functions are those of the same
ones in Secret Agent Clank's symbols, whose disc kept them.

| What | Where |
|---|---|
| Pages | the modules for two players (16 to 20) have a table of 14 pages, each with its number, step, drawing, start and end: LEVEL_20 + 0x11D398. "Configure Game" (0x33) and "Configure Weapons" (0x34) are the two that the PS2 game opens. The others are profiles (0x27 to 0x2B), "Size Matters - Ad Hoc" (0x2C), "Create Game" (0x2D), its advanced options (0x2E), scores (0x2F, 0x30), settings (0x31) and "Staging Room" (0x32) |
| Join Game | its page is gone, and so is its row on the ad hoc page, which has Create Game, Score and Edit Profile left |
| Parts | the bank of the menus' pictures: 73 layouts of 1,415 numbered parts (rows, boxes, bars, and rectangles that say where a text goes). The file is the same for all modules, the front end too, and the layouts of the online pages are in it: 27 is a page with a title bar, six rows and a bar for buttons, 34 the staging room |
| Title and buttons | one function draws both bars of a page with its texts: LEVEL_16 + 0x11DC90, LEVEL_20 + 0x0EFD90 |
| Texts | `HUD/LOCALDAT.BIN`, in five languages: 0x6C6 to 0x7AB and 0x9CF to 0xA0E are the online play's, from "Create Game" (0x6F2) and "Staging Room" (0x719) to its errors (0x730 to 0x776) |

The port's pages are drawn with those parts and speak with those texts. They are not the disc's pages: those belong to the
modules for two players, count on the network that is gone, and a match in step begins at the title.

## Testing it without players

`OPENRAC_PRESS` and `OPENRAC_PRESS2` press the buttons of the two controllers. Both count the pictures shown, not the
vertical blanks: a level shows one picture in two blanks. `OPENRAC_WRITE` and `OPENRAC_WATCH` count blanks.
