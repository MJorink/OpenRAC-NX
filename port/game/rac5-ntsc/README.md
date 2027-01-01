# openrac-rac5-ntsc: Ratchet & Clank: Size Matters, NTSC-U

Size Matters' NTSC-U disc (`SCUS_976.15`), translated by [hostgen](../../trespasser/README.md) from
[games/rac5](../../../games/rac5/decomp): the boot program, the front end and the 20 levels. It plays from the title to the
end of the game and its second round, with one player or two. [rac5-pal](../rac5-pal/README.md) is the same program for
the PAL disc: it reads this folder's C and tables in that disc's names, so a change here is one for both.

| Part | State |
|---|---|
| boot program | every body translates, compiles and links |
| front end, first level | run: menu, new game, load game, Pokitaru, where the hero follows the pad |
| the other 19 levels | run, and the game goes from one to the next by its own ways: the ship and its map, the films, the portals, the two skyboard races, the giant Clank, and after the last planet the title or a second game. A script went through the 15 levels for one player in one run of the program, and took every planet to its end in others: it put the hero where something begins, marked missions as done, weakened the bosses before the last blow and asked for the end of a race or a flight. Nobody has played the game through by hand |
| controller, keyboard and mouse, settings | one or two controllers with both sticks, the triggers and the motors; keyboard, mouse and gyro as in the other games ([KEYBOARD_MOUSE.md](../../../docs/port/KEYBOARD_MOUSE.md)); the game's options, which a console forgets without a save, stay; the disc's texts and voices in French, Spanish, German and Italian, which this release has no menu for, are in the port's menu (Game, Language); Field of View, photo mode and the level menu work |
| pictures | the levels' meshes and particles with their shadows and glow, the menus and their models, the text, the HUD and the films go to the renderer. [DRAWING.md](docs/DRAWING.md) says how, and what is missing |
| wide picture | the view opens to the sides with the window's picture, and the game draws what comes into it (`host/wide_view.c`); the HUD goes to the sides (`host/hud.c`), menus and text stay in the middle; the films are 16:9 |
| frame rate | the game shows 30 pictures a second; the frames between them move the camera and what moves in the world (`host/mesh_motion.cpp`), the particles and the shadows with it. The 2D steps with the game ([DRAWING.md](docs/DRAWING.md#between-two-pictures)) |
| sound | effects, music, speech and the films play. The sound engine knows where the sounds are, the level around them and its water, so they come from their places on headphones and with surround, and [the effects](../../taunter/README.md#effects) a player may turn on work as in the other games. Doors, crates and other objects are no walls for them |
| memory card | new saves in two slots, the save the game makes by itself at every level, a save and a load from inside a level, loads from the title after many levels, a new game over a used slot, and a game without a card. A card that cannot be written gets the game's own message and stays as it was; a file that cannot be read leaves only New Game, which writes a new one; a slot whose bytes do not fit its signature is not loaded, and the game goes back to its title without a word, as its own code does. The game has no way to delete a save |
| two players | from the title menu through the menu before the match into each of the four maps, in co-op, versus and Capture the Flag, with two controllers and two views; a match that ends by its clock, its limit of time or its limit of flags shows its results and goes back to the menu, as leaving it by its pause menu does, and from there to the title. A co-op mission that is finished, and the scene after it, were not tried. Two programs play a match over an OpenRAC server on the same computer, a Linux one with a Windows one too, each with his own view on the whole picture: the port's menu has a page at the title to create a room or to join one by its code. Two computers were not tried. [MULTIPLAYER.md](docs/MULTIPLAYER.md) says more |
| Windows, Linux | both play, and compute the same: a match of two minutes left the same memory at every vertical blank. All of the above was tried on Windows (one computer, scripted buttons), a match and the first level on Linux |
| macOS, Android | not tried |

```sh
python3 tools/build_port.py rac5-ntsc --disc <your NTSC-U disc image>
```

`--level N` makes a new game start in level N: 1 to 10 are the planets, 15 and 21 the giant Clank's, 16 to 19 for two
players and 20 the menu before them, 22 and 23 the skyboard races, 24 the tree house.

Every function of the game is C: the decompilation's, or the port's own (below). A build without the player's disc
has the same C of the game as one with it, and `checks/assembly_allow.tsv` keeps it so: a function without C that the game
reaches stops the build.

## What is next

In this order. The third is open: it is only worth it if the second shows it, or if Enhanced lighting is wanted for this
game.

1. **Play it through by hand,** from the title to the end and into the second round, and fix what is found. It needs a
   disc and a player, no code.
2. **Measure the speed** in full scenes (a big fight, a flight, a match with two views), on a modest computer too: how
   much of a picture's time the processor spends on the meshes ([PROFILING.md](../../../docs/port/PROFILING.md)). One
   scene of the first level is measured, on a fast computer ([DRAWING.md](docs/DRAWING.md#speed)); the numbers belong there.
3. **A renderer of its own,** if the numbers ask for it: a bucket of the renderer that keeps the meshes on the graphics
   card and does the work of [rac5_shading.h](../../assets/geometry/rac5_shading.h) in a shader. Today the port keeps each
   mesh as long as its bytes stay the same, and the processor lights and places it for every frame
   (`host/mesh_strips.cpp`). The comparisons in DRAWING.md ("Checked") have to hold with it.

Unlike the first four games, this one needs no levels read from the disc before the first play, and would not with that
renderer either. It has an engine and a level format of its own, which the other games' level export does not fit, and its
meshes come from the running game. A reader for its levels would be a piece of work of its own, for the baked light of
Enhanced lighting and for editing them.

## Files

| File | |
|---|---|
| `hostgen.json` | `sources`: `src/boot`, and the boot bodies whose C the decompilation keeps with the levels'; `modules`: the 20 levels and the front end, and where the game loads each; `names`: only an address of this executable or a module's own name counts as one (`func_002840` and `func_00119028` are names of other programs' places) |
| `tables/symbols.txt` | the names the boot C uses and their addresses. The decompilation names functions by the executable's symbols, which state no address. Written by `symbols.py`, never by hand |
| `tables/modules/` | which functions the modules share, and where the names in their C go in each ([modules.py](../../trespasser/translator/catalogue/modules.py)). Written by [module_names.py](../../trespasser/translator/match/module_names.py) from the disc and the decompilation's objects, never by hand |
| `host/rac5_version.h` | what the two releases have otherwise for the C in `host/`: the rate, the texts' numbers, and `RAC5_AT`, with which that C states an offset in a module |
| `symbols.py` | writes that table again, checks it (`--check`), prints the `sources` list (`--sources`) |
| `libraries.tsv` | the library calls the port answers, and (`todo`) those that nothing in the game makes |
| `headers/` | the decompilation's helpers for system instructions (`qpack`, `CpuSync`, `CpuGetGp`...) in C |
| `hand/overrides.tsv`, `hand/units.tsv` | the port's C in place of the decompilation's, and where it has none (below) |
| `checks/assembly_allow.tsv` | the functions that may stay without C: one, which is none |
| `host/entry.c` | the start: malloc's semaphores, the 46 static constructors, `main` |
| `host/cxx_runtime.c`, `host/hardware.c` | the C++ runtime; what only the console's hardware and kernel need |
| `host/threads.c` | the game's threads and semaphores, one thread at a time |
| `host/modules.c` | the level modules: which one is loaded, its place, its main function |
| `host/coop.c`, `host/coop_room.c`, `host/coop_start.c`, `host/coop_view.c` | the match for two at two computers: the step, the room it begins in, what the two agree on, and each player's view |
| `host/room_menu.c`, `host/room_page.c`, `host/room_draw.c`, `host/room_code.c`, `host/room_texts.c` | the title menu's pages for that room: create one, join one by its code, wait in it ([MULTIPLAYER.md](docs/MULTIPLAYER.md#starting-a-match)) |
| `host/state_sums.c` | checksums of the memory, to compare two runs |
| `host/pad.c`, `host/print.c`, `host/rad.c` | the older libpad; sprintf and its family; the films' files, sound and time |
| `host/sound.c` | the sound library's calls that the shared set lacks |
| `host/blast_sound.c` | the blasts, told to the effects on the sound |
| `host/kernel.c`, `host/iop.c` | kernel calls and driver requests that the shared replacements lack |
| `host/tools.c`, `host/touch.c` | what the port asks the game: its mode, the hero, the camera, its levels; where the game is for the on-screen pad, and the Quick Select |
| `host/options.c` | the game's options, remembered between runs |
| `host/camera_look.c` | the cameras turned by the mouse, the gyro and a faster stick (`host/look.h`) |
| `host/camera_distance.c` | the follow camera as far from the hero as the player wants it |
| `host/menu_mouse.c`, `host/menu_grids.c`, `host/key_caps.c` | the menus' rows and pictures under the mouse; the buttons in texts drawn as the player's keys |
| `host/draw_*.c`, `host/projection.c`, `host/frame_mix.c`, `host/library_modules.c` | the drawing: what the game sets and draws, taken where it calls its graphics library ([DRAWING.md](docs/DRAWING.md#how-the-meshes-reach-the-window)). Its rows at the end of `libraries.tsv` name the functions it wraps, by the names of the first level that has them |
| `host/mesh_strips.cpp`, `host/mesh_state.cpp`, `host/mesh_motion.cpp`, `host/repeats.h`, `host/shot.cpp` | the meshes: read, lit, joined into strips and given to the window; where each was in the last picture, what stays the same, and whether the camera cut |
| `host/particle_batches.cpp`, `host/particle_motion.cpp`, `host/shadow_motion.cpp` | where each particle and each shadow was in the last picture |
| `host/strips.cpp`, `host/layer.cpp`, `host/shadows.cpp` | a strip and its look; what goes under and over the world; the shadows' pictures |
| `host/wide_view.c`, `host/hud.c` | the view opened for a wide picture; the HUD at its sides |
| `profile.cpp` | the camera, for the window; where the sounds, the level's collision and its water are, for the sound |

## What is the port's own C, and why

- `hand/units.tsv`: functions that the console has written by hand, so that the decompilation has none of their C (the
  vector unit's matrix products, Bink's colours, three string functions), Bink's copy and fill routines, whose C has the
  console's operations on 128 bits, and the end of a heap sort, whose C++ is the standard library's templates.
- `hand/overrides.tsv`: functions and helpers in place of matching C that has the console's instructions or counts on how
  its compiler lays out a frame. The rest of their files is the decompilation's.
- `libraries.tsv`: what a library or the hardware does. new, delete and the exceptions are `host/cxx_runtime.c`: no code of
  the game throws one, and one that comes ends the program with its reason.

The C++ of the modules and of the boot program is C with a little C++, and is read as C
([cxx_c.py](../../trespasser/translator/csource/cxx_c.py)). newlib's and fdlibm's own tables get memory of the port's
(`file_statics`).

The proofs of [LINKS.md](../../trespasser/LINKS.md) work for the boot program and all modules, with the disc:

| Proof | Result |
|---|---|
| run | 13,202 functions, each in one program: 11,733 make the disc's calls and leave its result and memory in every trial, with every instruction reached in 7,061 of them. 1,351 never ran with made-up memory. The other 118 are of a few kinds: exact divisions of made-up addresses, short parameters, records in registers, what the compiler puts in place, doubles in their last bit, a float's last bit where the C does not say which factor the console took first, a negative float made unsigned (0 on the console, and no colour or length is one), a local that only a called function sets, a made-up name longer than its array |
| link | 109,458 copies and 402,338 calls: none goes to another function |
| argument | 34 arguments that the C leaves out: the disc's code sets none of them |
| play | the same buttons in a build without the disc and in the last one that translated 107 functions from it: the title's films, the way from the menu into Pokitaru, and levels 1, 4, 9 and 22. All 220 pictures are the same. So is the game's memory, by 64 KB, at each of 32,000 vertical blanks, but for blocks that also differ between two plays of one build (the sounds' slots, mostly) and those of the draw lists: these were read word by word at six blanks and differ in bits that the GS does not read. The older build needed one word corrected: its `floorf` read another file's `huge` and left negative numbers as they were, which showed in level 22 |

Every float is worked out as the console does it (`ps2_float`), with its software doubles, which round to the nearest.

Records passed or returned by value are C: `records_by_address` for the large ones, which the console passes as an
address, and `records_in_registers` for the small ones.

## Native boundaries

- `__main` runs the game's C here: it is the call that GCC puts at the top of `main`, and it runs the
  constructors. The shared replacement does nothing.
- The modules carry their own copies of the software double routines. They are the same functions in all of them, so
  that one row of `libraries.tsv` answers for every module, by the name of the first level that has it.
- `DelayThread` and `GetTimerSystemTime` use the scheduler's clock (`host/threads.c`), which stands still while the
  game computes. The films' clock (`RADTimerRead`) is the same one, and their player's `BinkWait` waits for the next
  vertical blank when a picture is not due: the player asks in a loop, and here no interrupt would come in between.
- Bink's driver is `host/rad.c`: it reads the films' files, and has the game's own C mix their sound into the port's. The
  picture follows what is heard: it waits or hurries by a field when the two are more than 25 ms apart.
- A level module is an SNR2 file that the game loads at an address from its heap, relocates and links by
  name. The loader also patches two instructions of `MODULE_LoadModule__FPCc` with the address of the
  module's `lib_main__FiPPc`: `host/modules.c` takes it from the module's symbols.
- `dlib_displist_send_dma__FP13DLIB_DISPLISTi` starts the display list by writing the DMA registers,
  which are plain memory in the port: nothing reads the list. The meshes reach the renderer where the game
  draws them ([DRAWING.md](docs/DRAWING.md)).
