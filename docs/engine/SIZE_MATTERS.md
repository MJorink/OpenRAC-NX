# The engine of Size Matters

Ratchet & Clank: Size Matters is not built on the engine the other pages of this folder describe. High Impact Games made
it for the PSP with an engine of their own and moved it to the PlayStation 2, so nothing here can be carried over from
RAC1, RAC2, RAC3 or RAC4, and nothing there explains this game, but for the sound library, which is the same.

What follows was measured on the NTSC-U disc (`SCUS_976.15`), the version the port is made from, and has the
evidence level **retail** ([README.md](README.md#1-how-to-read-this-page)) unless it says otherwise. The European disc is
another build of the same code, with other addresses: [what it has otherwise](#the-european-disc) is at the end.

| Subject | The other games | Size Matters |
|---|---|---|
| Programs | a boot program and a level program at one fixed address | a boot program and relocatable modules, one a level |
| Threads | one | several: files, loading and the level run beside the main loop |
| The disc | sectors named by a table of contents | a file system with names |
| The world | tfrags, ties, shrubs and mobys, each with its own renderer | meshes of four kinds of packet, drawn through one small layer |
| Objects | mobys, with a class number | objects of classes with names |
| Sound | 989snd | 989snd |
| Films | MPEG-2 (PSS) | Bink, decoded by the main processor |

## Programs and modules

The boot program `SCUS_976.15` stays in memory. The menu and the 20 levels are files of their own, `LVL/FRONTEND.REL`
and `LVL/LEVEL_NN.REL`, in SN Systems' relocatable format (SNR2). `MODULE_LoadModule` (`0x01E8F218`) puts one of them in
the heap, applies its fixups, links the names it uses to the boot program's, runs its constructors and starts its
`lib_main`. Only one is loaded at a time.

- The numbers have a gap: 1 to 10 and 15 to 24. 1 to 10 are the planets, 15 and 21 the giant
  Clank's (the two files are the same), 16 to 19 the maps for two players, 20 the menu before them, 22 and 23 the skyboard
  races, 24 the developers' tree house.
- Each module carries its own copy of the code that the levels share: the same function is at another address in every
  file.
- `g_LevelToLaunch` (`0x01EDDAE4`) is the level that is loaded or being loaded.

The format, the fixups and the loading of a level step by step:
[rel-format.md](../../games/rac5/decomp/docs/build/rel-format.md) and
[level-loading.md](../../games/rac5/decomp/docs/research/level-loading.md).

## Threads and time

The game makes threads with the console's kernel and lets semaphores and the vertical blank wake them. Files are read in
one, a level is loaded in one and runs in one. Time comes from two clocks: the vertical
blank for the pace of the game, and the kernel's timer (`GetTimerSystemTime`, 147.456 MHz) for the length of a frame, which
the updates get.

A port that has one thread of the computer for the whole game has to give each of these a stack and switch between them
([threads.c](../../port/game/rac5-ntsc/host/threads.c)).

## Objects

A level registers its classes by name: a table of pairs, the CRC32 of the name in capitals and the address of a
descriptor. The descriptor gives the class its functions: activate (`+0x04`), deactivate (`+0x08`), update (`+0x0C`, with
the length of the frame), take a hit (`+0x10`, with the damage, its element, its class, the place and the direction) and,
for some, a set-up of the level (`+0x30`). 605 different names are known from the 20 numbered modules.

Secret Agent Clank, by the same studio, has the same descriptor, and its disc kept the names: a class has `Init`, `Term`,
`Update`, `Damage` and `TypeInit` there (`CrateAmmo_Damage(Moby*, float, MobyDamageType, MobyDamageStrength, const VEC4*,
const VEC4*, Moby*)`). Its menus and its HUD are this game's code too, so its names say what many functions here do. Its
drawing (Ape) and its sound (FMOD) are others.

The numbers of the play are in tables that the modules hold as data: 25 gadgets and weapons of 0x58 bytes, each with eight
records for its upgrades, 259 kinds of damage, and the armour's share of the damage it takes.

[level-data-tables.md](../../games/rac5/decomp/docs/research/level-data-tables.md) has the offsets, the evidence and where
each table is.

## Drawing

Everything goes through one layer that sets a material and sends a mesh to one of the vertex programs 0 to 22. There are four kinds
of mesh: static ones, those with bones, shrubs and waves. What stands in the other games' tables of terrain, ties and shrubs
is here a list of such meshes.

- Three of the programs draw a mesh a second time with a picture projected on it, for the shadows.
- Particles are often projected by the main processor and sent as flat pixels with a depth.
- The pictures of the textures are GIM files, the PSP's format.
- Text and the HUD are rectangles of a font's or a sheet's picture.

[DRAWING.md](../../port/game/rac5-ntsc/docs/DRAWING.md) lists the functions and programs, and says how the port draws them
and what was compared.

## Sound

The sound library is 989snd, as in the other games ([AUDIO.md](systems/AUDIO.md)), with a driver of its own on the disc
(`IOP/989SND.IRX`). The game's layer over it is `SND_` in the boot program. What differs from the other games' use:

| Subject | |
|---|---|
| Banks | `SND/NN.BWD`, packed, one for each level, beside those of the whole game (`GLOBAL.BWD`, and `SP`, `MP` and `TR` for one player, two players and the flights). Sounds in them start others: the hero's step is one sound that starts one of twelve by the ground he walks on |
| Registers | the script of a sound can read 32 bytes that belong to all sounds. The game writes the ground under the hero to the first (`snd_SetSFXGlobalReg`), and the steps' sound reads it |
| Music and speech | one file, `VAGS.WAD`, of 3,276 tracks of one side each, most at 44.1 kHz. The game plays two at once, the left side and the right: `snd_PlayVAGStreamByLocEx` takes the left one first |
| Two streams | the game calls them ATRAC, after the PSP's format: one for the music, one for the speech, in groups of their own |
| Places in the world | `SND_Positional`: a sound with a place, 64 at once, whose volume and pan the main processor works out as the game goes on. The table is at `0x01FD1988` in the boot program, 0x58 bytes each: state `+0x00` (2 asked for, 3 playing), the sound's asset `+0x04`, the library's handle `+0x08`, whether it has a place `+0x20`, the place `+0x24`, where it is loudest and where it ends `+0x3C`, `+0x40`. The distance is taken from the hero and the direction from the camera, with two players from the nearer one |
| Mono, stereo, Dolby Pro Logic II | the option's three values are the library's playback modes 1, 2 and 0. In mode 1 a sound has all of its volume on both sides, whatever its pan |
| Pause | the library keeps one pause for each sound. A film pauses all groups at once, and what goes on after it is continued sound by sound |
| Loudness | the driver is of 26 January 2005. It starts a stream with the envelope 0x88FF, 0x9FC6, as RAC4's: at full level. The games before play theirs at half of that. For a sound of a bank it squares each volume by itself: the sound's own, the tone's, the waves' and the one that the game asks for. Its callers' flags leave some out, but the driver's start sets a switch that overrules them (0x819C, read at 0x1EC54), as in RAC3. Its table of the pan is one of constant power (0.707 at each side in the middle), and nothing squares it after |
| Reverb | none: the volume of the effects is set to 0 on both of the console's sound cores at the start |

## Collision

A level's walls and ground are one list of triangles in a grid (seen in game code: LEVEL_01 `0x1118C8`, `0x1161A0`,
`0x111600`), whose address the level keeps in `D_00206D9C` (LEVEL_01's name of it):

| Offset | In the grid |
|---|---|
| `+0x08`, `+0x0C` | the corners, and the faces, 0x4C bytes each |
| `+0x10`, `+0x14` | how many faces each cell has, 16 bits, and the address of its list of their numbers, 16 bits each |
| `+0x1C`, `+0x28`, `+0x34`, `+0x40` | how many cells along x, y and z (y is up), how wide each is (5, 10, 5), the grid's lowest corner and its highest |

A face has the numbers of its corners at `+0x00`, its plane at `+0x08`, the planes of its three edges at `+0x18`, and
at `+0x48` the bits of its kinds, with a material after them. `0x08` is the surface of a water, where the hero swims.
The camera goes through `0x10`. The hero slides off `0x01` and is hurt by `0x02` (inferred from what landing there
does: LEVEL_01 `0x04AD00`); `0x04` and `0x80` are not known. Levels 1 and 16 also have a sea that is no face: all
ground below -4.915 and 0 is under water (`0x015E80`).

## Films

The films are Bink (`VID/*.BIK`), 29.97 pictures a second, with one track of 22,050 Hz stereo each. Bink's decoder is the
game's own code on the main processor: it decodes a picture in eight bands and sends them to the graphics chip. RAD's
driver on the second processor reads the file and plays the sound: whenever it has room, it has the main processor mix the
next samples, 48,000 a second, a block of the left side and then one of the right.

The picture follows a clock of milliseconds (`RADTimerRead`), and not the sound. In the port that clock is corrected by
what is heard ([rad.c](../../port/game/rac5-ntsc/host/rad.c)).

## Files, texts and saves

- Files are opened by name through `ps2fio`, a layer with a driver for each device
  ([ps2fio-contracts.md](../../games/rac5/decomp/docs/research/ps2fio-contracts.md)).
- The data are WAD files, which are not the WADs of the other games: from the names in the boot program (inferred), a header
  and assets with a type and a signature, whose offsets the loading turns into pointers (`WAD_OffsetsToPointers`). Sound banks
  are packed with TJZIP, whose C is in the decompilation (`TJZIP_...`).
- The texts are in `HUD/LOCALDAT.BIN`, in English, Spanish, French, Italian and German. The game asks for one by its number
  (`GetStr` in Secret Agent Clank).
- The menus are drawn from one bank of 73 layouts and 1,415 parts, the same file for every module. The bank, the texts and
  the modules for two players still hold much of the PSP game's online menus
  ([MULTIPLAYER.md](../../port/game/rac5-ntsc/docs/MULTIPLAYER.md#what-the-disc-has-of-the-psp-games-online-play)).
- The game's settings are one block, which a save keeps and a console forgets at power off
  ([options.c](../../port/game/rac5-ntsc/host/options.c)).
- A save is one file of 0x4FEC0 bytes with all four slots, named as its folder is (`BASCUS-97615RC-SM`). Its header has
  each slot's state, its signature (the CRC-32 of its 0x13F60 bytes) and what the game lists of it: bolts, steps played,
  level and day. The slots follow at 0x80, then 0xAC bytes at 0x4FE00 of what the levels for two players keep. The launcher
  reads the header ([saves_rac5.rs](../../launcher/core/src/saves_rac5.rs)).
- The game checks a slot's signature as it loads it (`MEMCARD_Update__Fv`). The page that asked looks only for an error of
  the card (`FRONTEND` 0x018E78), so a slot that fails the check ends at the title, with no message.

## What is not known

- No field of the hero has a name that was proved on this disc: the PSP version's layout does not hold here.
- The names of most functions: they keep one made from their address. Secret Agent Clank's names are a lead for some
  hundreds of them.

## The European disc

`SCES_550.19` has the same engine and the same levels. What was measured there:

- It shows a PAL picture of the same 512 by 416 pixels, and waits for two of its fields as the USA release does: 25 steps
  a second. The numbers that count steps are other ones in some 11,000 functions of its modules, so that the game goes
  as fast.
- The boot program's data is at the same addresses; its functions are 0x300 to 0x258 lower. The modules' code and data
  moved by stretches: the decompilation's `config/versions/pal/levels/addresses.tsv` has them all. The game loads each
  module so that it ends 0x400 lower.
- `HUD/LOCALDAT.BIN` has thirteen languages. The texts have other numbers: 0x1CA to 0x261 are 0x1431 higher, 0x6C6 to 0x77D
  0x123C and 0x9D3 to 0x9F8 0x1046. In Polish and Croatian the texts of the PSP game's online play are not there ("?NDEF").
- Polish and Croatian have a second alphabet in the fonts. A text says so for each letter, with the byte 0x93 before it.
  A letter's record in the fonts has a fifth byte, how much taller it is than the others.
- The front end begins with a page of flags for the language (step 4 of `FRONTEND` 0x019860).
- A save is `BESCES-55019RC-SM`.
