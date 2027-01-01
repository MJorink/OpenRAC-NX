# Deadlocked and Gladiator campaign saves

The launcher's [editor](../src/components/SaveEditorRac4.svelte) calls
[save_edit_rac4.rs](../core/src/save_edit_rac4.rs) and its
[weapon code](../core/src/save_edit_rac4/weapons.rs). It shares the
[section reader and card write](../core/src/save_sections.rs) and
[dialog](../src/components/SaveEditorDialog.svelte) with [Up Your Arsenal](RAC3_SAVE_FORMAT.md).

Function names below refer to the project's Deadlocked decompilation. For example,
`func_00468A78` is in `src/game/00468A78.c` and `func_L01_00584568` is in
`src/overlays/shared/L01_00584568.c`. Addresses are NTSC-U unless marked PAL.
Field offsets are within a chunk's data. Integers are little-endian.

## Which files the game uses

| Disc        | Folder under the serial's card | Global section | Each level |   File |
| ----------- | ------------------------------ | -------------: | ---------: | -----: |
| SCUS_974.65 | BASCUS-97465RATCHET            |         37,132 |        796 | 49,080 |
| SCES_532.85 | BESCES-53285RATCHET            |         37,144 |        796 | 49,092 |

`func_004CA948` draws four slots through `func_004CAA50`. Only `save0.bin` through
`save3.bin` are offered. The card code can create a fifth file. It stays untouched.
`func_00468D90` reads the level, bolts, Challenge Mode count, play time and clock for
the list. `func_004CAF30` treats level −1 as empty.

A party uses the same folder name with `-coop` appended by
[mc.c](../../port/game/common/lib/mc.c). Party storage and split-screen play are
independent. The level in global chunk 0 identifies one of twelve story levels in
1–15, with 20 added for split-screen. `func_004CAA50` indexes its picture modulo 20,
shows chunk 3 in seconds (ticks divided by 60) and reads the date in chunk 4.
`func_00527050` assigns the same inventory to both campaign players. The editor
keeps the level, play time, clock and party notes.

## Sections and checksums

`func_00468A78` writes two 32-bit section sizes, one global section and fifteen
level sections. `func_004660F8` checks both sizes and unpacks them in this order.
The card loader `func_00466310` also calls `func_00468E58` to check the checksum
and copy each chunk into the table entry at `address + index × size`.

`func_00468B40` sums the aligned sizes. The global table starts at 0x003D80F0
(PAL 0x003D8130). Its 29 entries of 16 bytes each precede a null entry and
the level table at 0x003D82D0 (PAL 0x003D8310). Here are the chunk IDs and
data sizes in bytes, in file order. Only chunk 16 grows on PAL.

```text
0      4     39    60      3     4      4     8   1003     4
7016   4      5    12      7    14     37    14      8    60
7008 4784    16 25044/25056           17   192     18   240
38   196   7015    40     43   256   1005     4   1010  4200
1011   4   7010    20   7011    17   7012     4   7013     9
7014  40   7017  1344   7018     8   7019   240   7020    48

Each level
7009 772
```

`func_00468C78` writes the body size and checksum as two words, then each
`{id, byte count, data, padding to four bytes}` and a final `{-1, 0}`.
`func_00468BE0` bounds the size and calls `func_00468B78` over the entire body
including pads and terminator. Start with 0xEDB88320, XOR each byte shifted
left eight into the accumulator, then shift left eight times, XORing 0x1F45
when bit 15 was set before each shift. Keep the low 16 bits. `func_00468C38`
rejects zero. The editor refuses an edit that would give zero and preserves
even the padding. It requires exact sizes, chunk order, IDs and end markers.

## Progress and skins

Chunk 39 comes from 0x00171B40.

| Offset         | Field                                   | Evidence and edit rule                                                                                                                                                                                                                                                                                             |
| -------------- | --------------------------------------- | ------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------ |
| +0x00          | Bolts (word)                            | `func_L01_0046AE78` adds pickups. `func_L00_00676090` limits the display to 99,999,999.                                                                                                                                                                                                                            |
| +0x08          | XP (word)                               | `func_004729D8` and `func_L01_0064FD68` add XP. Only a change to this value recalculates max nanotech.                                                                                                                                                                                                             |
| +0x0C          | Dread Points (word)                     | `func_L01_00585828` awards points from `func_0046B330`. `func_0054ADC8` checks them. The editor accepts nonnegative signed values.                                                                                                                                                                                 |
| +0x10          | Max nanotech (halfword)                 | `func_L00_006D1C68` computes it and `func_L00_006D1EF8` stores it here and in the player.                                                                                                                                                                                                                          |
| +0x12, +0x34   | Equipped skins (halfwords)              | `func_004E7000` kind 12 equips player 1 or 2. Player 2 is editable in a split-screen slot.                                                                                                                                                                                                                         |
| +0x18          | Owned skins (word)                      | `func_004E7000` sets bit `1 << id`. IDs 1–15 follow `func_004E6048` and 0x003D2D70. Keep bit 0, high bits and spending at +0x1C.                                                                                                                                                                                   |
| +0x21 to +0x25 | Medal counts (bytes)                    | `func_L01_00585828` increments the kind at mission row +0x24 on a first win. `func_004C12F0` and `func_004BFC30` through `func_00498C98` and `func_004FBF90` type 0 give the display order and names. The rows award two blue, zero red, four green, two gold and two black. Leave red and unchanged counts alone. |
| +0x26          | Challenge Mode passes (byte, read only) | `func_0045CB50` tests for nonzero. `func_L15_004EC300` increments it, resets story state, wins and medals and carries best difficulties forward. A pass count alone cannot start a new run.                                                                                                                        |

Max nanotech starts at 10. The first 40 rows at 0x004C4818 in level 0 start
with a zero row followed by 39 XP increments. At indices 40–89 add
`3000 + 40 × (i − 40)` per level. Challenge Mode adds indices 90–989 at
`5000 + 100 × (i − 90)`. The last step reaches 99 or 999. The float at +0x14
feeds a separate meter in `func_L00_006D1D98` and stays as read.

## Weapons and mods

Chunk 7008 comes from 0x001D3F90. `func_0054A8B0` initializes byte 0 to 1
and the 32 item levels to −1. Only guns 2–10 and 15 are offered. Table names,
base ammo and compatibility come from the project's
[weapon and mod catalogues](../../sdk/catalogue/rac4/), derived from
`func_00548D28`, `func_00549AE8` and `func_00549B00`.

| Offset                   | Field                   | Evidence and edit rule                                                                                                                                                                                                                                        |
| ------------------------ | ----------------------- | ------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| Inventory +0x21 to +0x28 | Spare Alpha Mods        | `func_00549BB8` and `func_00549D20` read and give mods 1–8. Fitting uses a spare and removing returns it.                                                                                                                                                     |
| Inventory +0x2A          | Omega Mods unlocked     | `func_00549BD8` and `func_00549DC0` use the low eight bits from 0x003DDAB0. Keep the high byte.                                                                                                                                                               |
| Item +0                  | Level (signed halfword) | At inventory + `0xA30 + 0x44 × item`, `func_00547D58` reads −1 for absent, 0 for V1. `func_00547C10` caps upgrades at V10 or V99.                                                                                                                             |
| Item +2                  | Ammo (halfword)         | `func_00547DC8` writes it. `func_00547E30` uses campaign base ammo at weapon definition +0x42 and adds the increment at 0x003DDAD8 per type 2 mod counted by `func_0054A788`.                                                                                 |
| Item +4                  | Weapon XP (word)        | `func_00547C90` calls `func_00548040` with the previous goal when leveling up. `func_00547BB0` and `func_00548D68` index 0x003DDE48 and 0x003DE2A8. Above V10, `func_005480A8` uses the coefficient and step at 0x003DE168. Leave XP alone at the same level. |
| Item +0x0C               | Equipped Omega Mod      | `func_0054A370` fits one unlocked mod. `func_0054A608` clears its byte.                                                                                                                                                                                       |
| Item +0x14 + 4 × slot    | Equipped Alpha Mods     | `func_0054A290` fits one per version up to ten. Only the first byte of each slot changes.                                                                                                                                                                     |

`func_00548DF8` and `func_00549100` give the first weapon or its next level.
`func_0054A268` looks up each mod reward through V10 at 0x003DDB28. The
first version comes with full ammo. An upgrade tops up a low magazine to 34%.

## Missions and skill points

For either player count use `(level − 1) % 20`. Mission IDs and skill keys come
from the project's [mission](../../sdk/catalogue/rac4/missions.tsv) and
[skill point](../../sdk/catalogue/rac4/skill_points.tsv) tables.

- Each level's chunk 7009 is a 0x304-byte record starting at 0x001F87F0.
  `func_0054AB08` and `func_0054A998` map local mission numbers to definitions.
  Skip unused definitions, including gaps. For the 96 offered missions
  `func_L01_00584568` increments byte `12 × number + 9` up to 255 and raises
  byte +10 to the best difficulty plus one. `func_004C0CD0` tests wins.
  A win count of zero leaves the best intact. Only raise bests on missions
  with wins because `func_004FC518` uses them for skin points.
- Chunk 8 at 0x00171BA8 has one word per level. `func_L01_0064FAF0` sets
  bit `key − 30 × level index` and `func_0054AB40` finds its record. Only
  175 bits are editable, 15 per story planet and ten on the last one.

Direct changes to records do not run the game's scripts for rewards, new
objectives, scenes or purchases. The editor leaves those flags alone.

## Game options

Chunk 38 at 0x00171D38 follows the menu in `func_004BA958` and callback
table 0x003D9528. The toggles are 0 or 1. Volumes run from 0 to 1024.

| Option     | Offset and width | Callback        |
| ---------- | ---------------- | --------------- |
| Help text  | +0x05 byte       | `func_004BA490` |
| Subtitles  | +0x06 byte       | `func_004BA0D0` |
| Stereo     | +0x08 word       | `func_004BA050` |
| Music      | +0x0C word       | `func_004BA148` |
| Effects    | +0x10 word       | `func_004BA240` |
| Dialogue   | +0x14 word       | `func_004BA508` |
| Widescreen | +0xB3 byte       | `func_004BA338` |

## Writing and undoing

The launcher derives paths from the disc, party flag and slot. It checks for
a running game and changes since opening, validates the draft, packs it in
memory and decodes it again. Before replacing a slot it backs up the card
and compares the backed-up and live slot with the input. It writes a new
file beside the game folder, reads it back and renames it over the slot.
Undo also backs up the card and restores only the selected slot. The general
card restore keeps existing party folders, so it cannot undo a party edit.

[Tests](../core/src/save_edit_rac4/tests.rs) build both layouts from scratch
with nonzero padding, reserved bits and opaque data. No disc or card is
needed to run them.
