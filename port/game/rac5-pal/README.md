# openrac-rac5-pal: Ratchet & Clank: Size Matters, PAL

Size Matters' PAL disc (`SCES_550.19`): [rac5-ntsc](../rac5-ntsc/README.md)'s program with this disc's code. The
decompilation ([games/rac5](../../../games/rac5/decomp)) has one C for both, with the functions that PAL has otherwise
under `src/pal/`, and tables that say where everything of the USA release is in this one
([versions.md](../../../games/rac5/decomp/docs/build/versions.md)). So the port is rac5-ntsc's at PAL's places, and
nothing of it is copied here.

```sh
python3 tools/build_port.py rac5-pal --disc <your PAL disc image>
```

What rac5-ntsc's README says of the controls, the picture, the sound, the memory card and the match for two is true of
this one as well. The rest of this page is what differs.

## What PAL has of its own

| | |
|---|---|
| pace | 50 fields and 25 steps a second. The game's own numbers are for that, so it is as fast as the USA release, and the frames between two steps are made in the same way |
| languages | thirteen, for the texts: English, Spanish, French, Italian, German, Portuguese, Dutch, Norwegian, Swedish, Finnish, Danish, Polish and Croatian. The front end asks for one before its films, as on the console. The port remembers it and begins there the next time (`game_language_index` in the settings), and the mouse chooses a flag too (`host/language_page.h`) |
| films | other notices and logos, by the language |
| texts of the online pages | the port's pages for a match over a server speak with the PSP game's texts, which this disc lacks in Polish and Croatian: there they are the port's (`host/missing_texts.c`) |
| letters | with accents and of other alphabets; in small texts they stand half a pixel higher or lower (`host/shifted_letters.c`) |
| save | `BESCES-55019RC-SM` on the memory card: neither release sees the other's |
| match for two at two computers | with another PAL disc only: a server keeps the rooms of the two releases apart (`RAC5_COOP_FAMILY`) |

## Files

| File | |
|---|---|
| `release/release.json` | what no table of the decompilation says of this release, each with its evidence: its rate, how much lower the game loads its modules, the page of languages. Written by hand, as are this page and the C in `host/` |
| `host/shifted_letters.c`, `host/missing_texts.c` | what the port does for functions that only PAL has, or that PAL needs more of |
| `release/release_names.json` | the boot program's names that state an address, and this release's ([release.py](../../trespasser/translator/catalogue/release.py)) |
| `hostgen.json` | rac5-ntsc's, with `src/pal/boot`, and the place, the size of the code and the file of each module |
| `libraries.tsv`, `checks/`, `hand/overrides.tsv`, `hand/units.tsv` | rac5-ntsc's rows in this release's names |
| `hand/names.tsv` | the names in rac5-ntsc's `hand/` that are others here |
| `host/rac5_names.tsv`, `host/rac5_version.h` | the same for its `host/`; and the offsets in the modules that this C states as the USA release's: `RAC5_AT(01, 0x0022BB80u)` |
| `tables/symbols.txt`, `tables/modules/` | the names of the boot program and of the modules, with their places |

[release_carry_rac5.py](../../trespasser/translator/match/release_carry_rac5.py) writes the other files, from
rac5-ntsc and the decompilation. Run it again when rac5-ntsc's files or the decompilation's pin change:

```sh
python3 port/trespasser/translator/match/release_carry_rac5.py --game port/game/rac5-pal/release/release.json \
    --source <the decompilation, with the discs' modules> --objects <its PAL gate's objects>
```

`--check` says whether they are up to date. A name or an offset that has no place in the release stops it.
