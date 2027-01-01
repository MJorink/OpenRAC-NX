# openrac-rac4-pal: Deadlocked, PAL (Ratchet: Gladiator)

Deadlocked's PAL disc (`SCES_532.85`): rac4-ntsc's program at this disc's addresses, read through PAL's
view of [games/rac4](../../../games/rac4/decomp). NTSC-U is the primary release. Players see one game:
the disc's version is never shown to them.

**Not run yet.** The state of each part is in the port's notes; what this folder rests on, and what is
left, is under [What is not proven](#what-is-not-proven).

## One tree for both discs

Nothing of rac4-ntsc's port is copied here by hand. PAL's program is built from:

- **the decompilation's `src/`**, NTSC-U's C in PAL's names (`release/release_names.json`): what both discs
  have, and what PAL has with the numbers of 50 frames a second (`release/release_carry.json`, `at_60`);
- **`src/pal/`**, PAL's own C, for what is left: its texts' numbers, its five languages, its menus' pages and
  the online menus (`release/release.json`, `own_c`, each with the reason), with NTSC-U's times written
  over PAL's where a function has some (`edits`);
- **the shared host C and profile**, rac4-ntsc's [`host/`](../rac4-ntsc/host) and `profile.cpp`, compiled
  again with every `func_` name and every address written `0xXXXXXXXXu` changed to PAL's
  (`host/rac4_names.tsv`, trespasser/translator/match/release_host.py). What else differs is in `host/rac4_version.h`,
  first on the include path;
- **the shared hand C**, rac4-ntsc's `hand/`, by `hand/names.tsv`.

A fix made in rac4-ntsc holds for both discs once the generator has run:

```sh
python3 port/trespasser/translator/match/release_rac4.py --source games/rac4/decomp [--check]
```

It stops at an address or a function of the shared host C that PAL has no known twin of: that is a row in
`release/release.json`, with its evidence.

| File | Written by | Needs |
|---|---|---|
| `headers/`, `hostgen.json`, `libraries.tsv`, `hand/*.tsv`, `host/rac4_names.tsv`, `release/release_names.json`, `skip.txt`, `release_carry.json` | `release_rac4.py` | the decompilation's tables |
| `release/addresses.tsv`, `twins.tsv`, `measured_names.tsv` | `version_relocs_rac4.py` | a built decompilation and both discs' programs |
| `mp/wide.json`, `mp/wide_c.tsv`, `hand/*.tsv`, `tables/unit_data.tsv`, `ps2_float.tsv` | `release_rac4.py` | NTSC-U's tables, `release/variant_calls.tsv` |
| the other `tables/*.tsv`, `release/variant_calls.tsv` | `copy_tables_rac4.py` | PAL's programs |
| `host/pal60_words.h` | `rac4_pal60.py` | both discs' programs and level files |
| `release/release.json`, `host/rac4_version.h`, `pal60.c`, `scene60.c` | by hand | |

## Checking a release

```sh
python3 port/trespasser/translator/match/rac4_pal_check.py --source games/rac4/decomp
```

With both sets of dumped programs, this checks their identities and entries, call sites, folded
call order, level data operands, shared definitions, save and item layouts, shared C addresses
and PAL60 program words. Add `--full` with both disc images and
the decompilation's existing `build/obj` to replay the relocation, copy, release and file tables.
The checks leave the generated files alone. `--evidence <file.tsv>` records the basis of each
rename. Only the full check distinguishes object fields from the address runs they support.
A full check also applies the counted source edits in memory and reads each disc's movie ranges, streamed bank table, level slots and eight text
blocks per level. It reconstructs the card folder name from the executable and sector 1000.
A match by instruction order or interpolation still needs judgment. A marked name has no PAL
address and the release generator checks whether any retained C uses it.

## 60 frames a second

PAL's disc is made for 50 frames a second, and its code differs from NTSC-U's mostly by that: counts of
ticks 5/6 of NTSC-U's, speeds 1.2 times, accelerations 1.44 times. The port runs both discs at NTSC's 59.94, so
PAL's program runs NTSC-U's function wherever that is all there is to it. The same numbers held as data
(the weapons' waits and spreads, the mobys' rates) are set to NTSC-U's as each program comes into memory
(`host/pal60.c`). The front end's scenes, 80 frames a block on PAL and 96 on NTSC-U, are spread over 96
ticks (`host/scene60.c`, with Up Your Arsenal's arithmetic in common/lib/scene_spread.h).
The timing check compares the entire `.lit` and `.data` of each distinct overlay, including
tables outside the address ranges supported by relocations.

PAL's C converts most of the levels' own times from 60 Hz as it reads them. The level files of both discs
were compared (47 gameplay files and every mission's): 29 different ones of PAL's hold 172 numbers 6:5 (0.44 for
0.36667) or, for two missions' vehicles, the handling Up Your Arsenal's PAL has. They are set as a file is unpacked. The
durations of the classes' animations are the same on both discs (755 classes of six levels).

## What is not proven

- The online menus run PAL's C with PAL's times.
- 416 lines: the code that lays out for PAL's 448 runs NTSC-U's numbers. PAL's data for it is PAL's.
- Saves are in `BESCES-53285RATCHET`. One this port wrote, with the console's 50 Hz word set by hand, loads, runs at
  60 and saves again with nothing else changed but its times. A console's own save remains untested.
