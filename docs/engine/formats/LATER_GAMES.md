# Going Commando, Up Your Arsenal and Deadlocked levels

What the three later games' level data shares with Ratchet & Clank's and
what each changes, as the editor reads it ([extractor/games.py](../../../extractor/games.py),
[extractor/wads.py](../../../extractor/wads.py)). The layouts are Wrench's
(https://github.com/chaoticgd/wrench, GPL-3.0-or-later; read and
re-implemented, no code copied); each was checked on the retail disc named
below by reading every level with the editor's readers (2026-10-20).

**Games.** RAC2 = Going Commando `SCUS_972.68` v1.01, RAC3 = Up Your Arsenal
`SCUS_973.53`, RAC4 = Deadlocked `SCUS_974.65`, all NTSC-U (**retail**).
The PAL discs read the same way: Up Your Arsenal's `SCES_524.56`, and Deadlocked's
`SCES_532.85` (Ratchet: Gladiator), whose table of contents and level headers are
NTSC-U's, with the same 47 levels; its six sample levels (0, 1, 4, 41, 42, 61) give
the same meshes, triangles and textures as NTSC-U's (2026-11-20).

Deadlocked's online public beta (`SCUS_974.87`, built 2005-06-30) is not read: it is a
pre-release format. Its table of contents has no level table where retail's is, its
level headers are 0xc70 bytes (retail 0xc68) with the level data at +0x10 instead of
+0x18, its level data WAD lacks retail's art instances, gameplay core and navigation
sections, and its gameplay files are a different WAD revision. Its five levels, the
multiplayer menu and four maps (0, 44, 45, 46 and 48), are on the retail discs too.
RAC1 is in [DISC.md](DISC.md) and [LEVEL.md](LEVEL.md).

## 1. What the four games share

The level core is one format across the four games: the readers written for
RAC1 read the others' with a handful of per-game values (section 3).

| Part | Shared | Per game |
|---|---|---|
| Core index header ([LEVEL.md](LEVEL.md#2-core-index-levelcoreheader-0xbc-bytes)) | every offset: GS RAM table, tfrags, occlusion, sky, collision, the class and texture tables, textures base at +0x60, chrome and glass maps at +0x90..+0x9c, core data size at +0x8c | +0x78 is Ratchet's sequences in RAC1–3, not in RAC4; +0x80 is RAC1's gadget table; +0x84 counts the moby texture stash from RAC2 on; +0xb4 starts a core block in RAC2 and RAC3 |
| Class entries | 32 bytes for mobys and ties, 48 for shrubs: core offset, class, 16 texture slots | |
| Texture entries, palettes | 16-byte entries, 256-colour RGBA32 palettes in the GS RAM lump, the CSM1 index swap, alpha 0x80 = opaque | RAC4's pixels are swizzled (section 2.4); RAC2–4 stash some moby textures in GS RAM |
| WAD compression ([WAD.md](WAD.md)) | the same stream, 0x2000-byte blocks | |
| Terrain ([TFRAG.md](TFRAG.md)) | the same fragments and VIF programs | RAC2–4 stream extra terrain in chunks (section 2.5) |
| Shrubs ([SHRUB_SKY.md](SHRUB_SKY.md)) | class blocks and 0x70-byte instance records | |
| Ties ([TIE.md](TIE.md)) | packets, strips and vertices | the class header (section 2.6); instance records 0xe0 in RAC1, 0x60 after |
| Mobys ([MOBY.md](MOBY.md)) | the 0x48-byte class header, packet table, VIF lists, index streams, vertex records, skins | the vertex table header (section 2.7), RAC4's skeleton (section 2.8), the instance record (section 2.9) |
| Sky | header, texture definitions, clusters, faces | the shell header (section 2.10) |
| Collision ([COLLISION.md](COLLISION.md)) | the same grid | RAC2–4 stream extra collision in chunks |

## 2. What differs

### 2.1 The disc

RAC1 keeps its table of contents at sector 1500 ([DISC.md](DISC.md)). The
three later discs keep theirs at sector 1001 (RAC2 also names it `RC2.HDR`):

1. Global WAD headers, each starting with its own size and its file's
   sector: 9 on RAC2's disc, 8 on RAC3's (the last padded with zeros, so the
   level table starts at +0x7418), 8 on RAC4's.
2. The level table: three (sector, sector count) pairs per level, each
   pointing at a header inside the table of contents. Which pair is which
   kind differs (RAC2: level, audio, scene; RAC3 and RAC4: audio, level,
   scene), so a header's kind is told by its size: level 0x60 (RAC2, RAC3)
   or 0xC68 (RAC4); audio 0x1018, 0x1818 or 0x2A0; scene 0x137C or 0x26F0.
   The table starts at +0x4FF8 (RAC2), +0x7418 (RAC3), +0xC430 (RAC4).
3. A header's word +4 is its file's first sector; its sector ranges are
   relative to it. On RAC2's disc the level files are also named
   (`G/LEVELn.WAD`, at the same sectors).

| | RAC2 | RAC3 | RAC4 |
|---|---|---|---|
| Table entries | 27 | 52 (one, the multiplayer menu's audio, without a level) | 47 |
| Levels | 27: 0–20, 22–26, 30 | 51: 1–14, 16–24, 26–36, 39–55 | 47: 0–2, 4–8, 10–11, 13–15, 21–22, 24–28, 30–31, 33–35, 41–42, 44–48, 50–51, 53–54, 61–62, 64–68, 70–71, 73–74 |

A level is numbered by its level header's word +8, as the games load it and
as Wrench names it: the table slot on RAC4's disc, the slot plus one on
RAC3's, and the slot on RAC2's but for the Insomniac Museum (slot 21,
level 30).

### 2.2 The level header

| Offset | RAC2, RAC3 (0x60) | RAC4 (0xC68) |
|---|---|---|
| +0x00 | header size | header size |
| +0x04 | the file's sector | the file's sector |
| +0x08 | level number | level number |
| +0x0C | reverb | reverb |
| | +0x10 level data, +0x18 sound bank, +0x20 gameplay, +0x28 occlusion | +0x10 the largest mission sizes, +0x18 level data, +0x20 sound bank |
| | +0x30 chunks (six ranges: three chunks, three sound banks) | +0x28 chunks; +0x58 gameplay; +0x60 128 mission ranges each for instances, data and sound banks (section 2.11); +0xC60 art instances |

Ranges are (sector, sector count). No RAC2 header on the retail disc has
the 0x68-byte form Wrench also knows (with separate NTSC and PAL gameplay
copies).

### 2.3 The level data

| | RAC1 | RAC2, RAC3 | RAC4 |
|---|---|---|---|
| Slots | 11 | 11 | 14 |
| Order | overlay, sound bank, core index, GS RAM, HUD header, 5 HUD banks, core data | overlay, core index, GS RAM, HUD header, 5 HUD banks, core data, transition textures | moby 8355's pvars, overlay, core index, GS RAM, HUD header, 5 HUD banks, core data, art instances, gameplay, global nav data |

In RAC4 the instances live in the level data: its gameplay file (mobys,
paths, shapes...) and its art instances (directional lights, ties, shrubs,
their groups and occlusion), both WAD-compressed. The editor reads those
two from the level data and does not use the level header's gameplay
range (+0x58).

### 2.4 Textures

- **Stash (RAC2–4).** The GS RAM table goes on past its count (+0x00) with
  index +0x84 more entries; the moby classes listed at +0xAC (s16, ending
  at a negative one) keep their texture pixels in the GS RAM lump from the
  first such entry's address, not in the core data.
- **Swizzle (RAC4).** An 8-bit texture's pixels (not the stash's, section 2.12) are stored in the GS's
  PSMT8 block order. Wrench's `map_pixel_index_rac4` turns them back
  (written out in [level.py](../../../extractor/level.py) `unswizzle`) for both
  level textures and sky textures (`inverse=False`, verified on all 12 campaign
  skies of `SCUS_974.65`).
- **Chrome map.** RAC4's is in the stash (section 2.12). None of the three games' levels has a chrome map in the
  core (+0x90 is 0), though their metal packets use one: those faces are
  drawn grey. The glass map (+0x98) is there.

### 2.5 Chunks

A large level keeps part of its terrain and collision in up to three
chunks, which the game swaps in as the player moves (Wrench's
`ChunkWadHeader`). Each is a sector range of the level file starting with
`{s32 tfrags, s32 collision}`, offsets of a WAD stream each. The editor
reads chunks 1 and 2
into the same terrain and collision meshes (chunk 0, as Wrench reads it,
is the core's). Levels with chunks: RAC2 1, 2,
4, 7, 8, 11, 19, 20; RAC3 4, 7, 8, 9, 10, 19, 24; RAC4 1, 5, 14, 15 and
their copies (21, 25, 34, 35, 41, 45, 54, 61, 65, 74).

### 2.6 Tie class header

| Field | RAC1 | RAC2–4 |
|---|---|---|
| packet table offsets (3 LODs) | +0x00 | +0x00 |
| packet counts (3 bytes) | +0x20 | +0x0C |
| texture count | +0x23 | +0x0F |
| AD GIF records | +0x2C | +0x1C |
| light-slot normals | +0x0C | +0x34 |
| scale | +0x40 | +0x40 |

From RAC3 on, a strip's last byte is a flag (any non-zero value turns the
strip's winding; Wrench's `rc34_winding_order`), where RAC1 and RAC2 store
0 or 1. The per-vertex light slots RAC1 keeps at packet bytes 0xA and 0xB
mean something else after it (`rgba_count`, `multipass_ofs`) and are not
read. RAC2–4 keep each tie instance's ambient colours in a block of their
own (gameplay +0x94, RAC4 art instances +0x20), one entry an instance, ended
by instance -1: `{s16 instance, u16 n, n u16}`. How an entry becomes the
colours of the instance's vertices is in `extractor/gc_tie_colours.py`, and
is the same in the three games (RAC2 0x002F3E78, RAC3's 0x004B6ED0, RAC4's
func_L00_00674160). What differs is the block of light slots at +0x34, whose
number is the u16 at +0x38:

| | RAC2, RAC3 | RAC4 |
|---|---|---|
| before the records | nothing | f32 scale of the positions, u32 flags, 8 bytes unused |
| a record (8 bytes) | s16 x, y, z; u16 normal | s8 x, y, z; 2 bytes 0; u8 brightness; u16 normal |
| a position's scale | class scale / 1024 | the block's (always 257.21 / 1024 of the class scale) |

With flag 1 the lit colour is multiplied by brightness / 128 (375 of the 423
classes of every sixth level have it; no brightness is above 128). RAC4's
point-light pass reads the first three slots of a class at 256 times their
place and the others right: a fault of the game's, which the export leaves
out. Its point lights are the port's at run time, as in RAC3.

The directional light sets (gameplay +0x04, RAC4 art instances +0x00: s32
count, 12 bytes, 64 bytes a set) go into a bank of 16. RAC4 copies twelve sets
even when the level has fewer (func_L00_005D4570), and set 15 stays black.
Every tie of its 47 levels names a set the level has, or 15. The terrain and
the shrubs are lit as RAC3's (func_004E4000, func_L00_00668B80), with the
(cos, sin) table in the level's own program. A few ties have no entry
(class 8791 in levels 1 and 21, class 9291 in level 67) and go out without
colours.

### 2.7 Moby packets

The vertex table header is eight u16 in RAC2–4 (Wrench's
`GcUyaDlVertexTableHeader`), eight u32 in RAC1; after the vertices there is
no block of per-vertex colour multipliers, so the epilogue's length comes
from the packet's data size. In RAC2 a class whose header byte 0xB is set
keeps RAC1's tables (Wrench's `force_rac1_format`); in RAC3 and RAC4 that
byte is the team textures. RAC1's byte 0xA (the first glow packet) is not
read for the later games. Some classes leave texture slots empty that their
faces use (their pictures come from elsewhere at run time, not traced):
those faces are drawn untextured.

**Levels of detail and bangles in RAC4** (**retail**; `func_00470BF0`, the
hand-written routine that builds the draw packets). A class has up to three
packet lists: the high one, the low one (from the distance at the moby's +0x64,
the class's +0x0E), and a third one, header byte +0x0A packets behind the metal
ones, from twice that distance (+0x65, `func_0046BA60`). The bangles come after
those, in RAC2's table (header byte 0x2C in quadwords): a word, then the first packet and count in
the high and in the low list for 15 of them. The moby's word that picks
them is an s16 at **+0x74** (RAC2 and RAC3: +0x7C): bit 15 clear, the class's mesh and
the bangles of the bits set; bit 15 set, those bangles alone, bangle 0 if none
is. A new moby's word is 0, its update function sets it. Class 8373, the
walking tank, has its waist, arms and armour in its 15 bangles. All bangles
decode: 11,390 on NTSC-U and 11,388 on PAL over all levels, mission classes included. A bangle goes out as
the class 100000 + 16 × class + bangle, as RAC2's and RAC3's do; with a mission's
number in front for a mission's own model (section 2.11).

### 2.8 Skeletons and animation

- RAC1–3: 4×4 bind matrices, the parent named by its matrix's scratchpad
  address (0x70000000 + 0x40 × parent).
- RAC4: 3×4 matrices, the transpose of the others' (three rows of four floats:
  the x, y and z of the three axes' images, the translation in the fourth
  column), and the parent named by its number in the word after the rest
  translation: 0x7F for none, bit 7 set when the joint's scale reaches its
  children.
- Animations: RAC2's and RAC3's sequences are read with RAC1's frame
  reader; frames flagged in their top nibble (Wrench's "special data") are
  not, and their class keeps its skeleton without animations. RAC4's
  sequences have a format of their own, below.

**RAC4's sequences** (**retail**; read from `SCUS_974.65`'s own evaluator:
`func_0046E9E8` finds the two frames, `func_0046DC80` with the VU0 program
at 0x160 decodes and blends them, `func_0046E470` moves the time on;
[moby_anim.py](../../../extractor/moby_anim.py) `packed_keys`). A class lists
them at +0x48 as the others do. Offsets are from the sequence:

| Offset | Type | Field |
|---|---|---|
| 0x00 | 4 × f32 | bounding sphere, packed units |
| 0x10 | u8 | frames |
| 0x11 | u8 | 0xFF on most; copied to the moby's +0x6D (the loop sound in RAC1's place) |
| 0x12 | u8 | triggers |
| 0x14 | u32 | offset of the triggers: u16 what, u16 when (frames × 16) |
| 0x18 | u32 | offset of a block not traced |
| 0x1C | u32 | offset of the channel data |
| 0x20 | | per frame: u16 ticks it lasts, u16 its start in 1/8 ticks |

Every frame lasts its own ticks; there is no rate. The last frame leads back
to the first; whether a sequence loops or is held at its end is the moby's
(+0x55 bit 0x10), not the data's.

**Channel data** is a head that all frames share, then the same number of
quadwords for each frame:

| Offset | Field |
|---|---|
| 0x0 | 2 on every sequence |
| 0x1 | head size in quadwords, this header included |
| 0x2 | quadwords per frame |
| 0x3 | constant rows in the head |
| 0x4 | orders: the sum of 0x8, 0x9 and 0xA |
| 0x5 | whole rows per frame |
| 0x6, 0x7 | first joint and joint count |
| 0x8, 0x9, 0xA | orders that make rotations, scales, translations |
| 0x10 | the constant rows (8 × s16), the orders (8 bytes each), the kinds (a byte per order, and 2 more) |

A frame is its whole rows (8 × s16), then its step rows (8 × s8). The values
come as a stream of rows of eight, whose kinds are listed at the end of the
head (each is the offset of the piece of code that reads such a row):

| Kind | Row |
|---|---|
| 0x00 | the next constant row, the same in every frame |
| 0x18 | the frame's next whole row |
| 0x30 | the next constant row plus 4 × the frame's next step row |

An **order** makes two joints' worth of one channel: two halves of four
bytes. A byte naming a value has bit 7 set. Bits 5 to 6 give the row's number (modulo 4)
among those of its kind, bits 2 to 4 the column and bits 0 to 1 the kind (0 constant,
1 steps, 2 whole). The evaluator keeps the last four rows of each kind, and
has read row *k* + 2 when it makes order *k*. The rotation orders take the
joints in turn from the first (an odd count leaves the last half unused). In
a scale or translation order the fourth byte is the joint. The same joint
can come twice in one order, first the constant and then the moving one:
the later one holds.

- Rotations: s16 x, y, z, w, the largest always ±0x5A82 (0.7071), so not
  of unit length; the game divides by the squared length. The convention is
  RAC1's (the matrix of the conjugate).
- Scales: s16 / 4096, translations: s16 in packed units. A joint without
  one keeps scale 1 and its rest translation. A scale reaches the children
  when the parent byte's bit 7 is set, else it is applied after the chain.
- Between frames all of it is lerped, without turning the second
  quaternion to the first's side.

Measured on both discs, all 47 levels of each (2026-12-25), the same on
both: 13,338 sequences of 2,395 class copies, all decoded, no order naming a
row that is not there; quaternion lengths from 0.7070 to 1.4142; the middle
turn between two frames 0.0 degrees, 1 % over 36; the farthest joint at
0.86 of the sequence's sphere in the middle, 1 % beyond 1.25, one sequence
beyond 2 (9210's 16, one frame with a sphere of radius 1). In about 110 of
1.8 million pairs of frames the quaternions are on opposite sides: there the
exporter goes the short way where the game passes through nothing for a tick.
The bind matrices agree with the rest translations (1.2e-7 in the middle).

Class 4232, in 23 levels, was left in RAC3's format throughout (4×4
matrices, parents as scratchpad addresses, RAC1's frames); it is read so.

### 2.9 Instances

| | RAC1 | RAC2, RAC3 | RAC4 |
|---|---|---|---|
| Ties | gameplay +0x34, 0xE0 bytes | gameplay +0x34, 0x60 bytes | art instances +0x08, 0x60 bytes |
| Shrubs | +0x3C, 0x70 bytes | +0x40, 0x70 bytes | art instances +0x14, 0x70 bytes |
| Mobys | +0x44, 0x78 bytes | +0x4C, 0x88 bytes | gameplay +0x30, 0x70 bytes |

Each table is a count, 12 bytes of padding, then the records. The moby
records ([games.py](../../../extractor/games.py) has every field):

| Field | RAC1 | RAC2, RAC3 | RAC4 |
|---|---|---|---|
| size | +0x00 | +0x00 | +0x00 |
| mission | | +0x04 | +0x04 |
| uid (spawn id) | +0x0C | +0x10 | +0x08 |
| bolts | | +0x14 | +0x0C |
| class | +0x18 | +0x28 | +0x10 |
| scale | +0x1C | +0x2C | +0x14 |
| position, rotation | +0x30, +0x3C | +0x40, +0x4C | +0x28, +0x34 |
| group | +0x48 | +0x58 | +0x40 |
| pvar index | +0x58 | +0x68 | +0x50 |
| colour, light | +0x64, +0x70 | +0x74, +0x80 | +0x5C, +0x68 |

The usual values the editor leaves out of a moby's metadata were measured
on every level: 17,422 RAC2 instances, 23,221 RAC3, 9,740 RAC4. Some RAC2
instances store an infinite rooted distance.

**Liquid surfaces.** RAC3's and RAC4's pools and rivers are mobys of class
6576, each a triangle strip through the points of one path of the gameplay
file. RAC4's pvar has the path's number at +0x00 and the first layer's colour
at +0x08 (func_L01_00482648), where RAC3's has +0x3C and +0x00, and RAC4's do
not rise and fall. The export lists a level's own in
`bake-inputs/liquids.json` (`extractor/enhanced/liquids.py`); levels 1, 5, 8 and
their copies have more in their missions, which stay in the missions' files.

### 2.10 Sky

A shell starts with its cluster count and flags: two s32 in RAC1 and RAC2,
two s16 in RAC3 and RAC4, followed there by the shell's rotation and
angular velocity (three s16 each; not read).

### 2.11 Missions (RAC4)

A campaign level's own gameplay file holds what is always there; each mission
lays its mobys and moby classes over it (**retail**, NTSC-U's code). The level
header has room for 128 of them, a (sector, sector count) each, relative to
the level file:

| Header | Range |
|---|---|
| +0x10, +0x14 | the largest instances and classes, unpacked: the sizes of the two buffers |
| +0x60 | the instances unpacked; the game only tests that the range is there, and reads the packed copy below |
| +0x460 | the mission's data |
| +0x860 | its sound bank |

The data starts with two (offset, size) pairs in bytes, **from the start of the
level file**: the instances and the classes, each a WAD stream (size 0: none).

**Classes**: a count in 16 bytes, then 16 bytes each: the class, its blob's
offset, its pictures' offset, and a number. Offsets are from the lump's start.
Pictures are a count and each one's offset from there, PIFs as in RAC3's
scenes (palette +0x20, pixels +0x420) with the pixels in row order, not
swizzled. A class without pictures uses the ready-made ones the number names
(1 to 3; 0 for none). A class that is registered already is left as it is, so
the level's own wins; at most 40 can be added. Some entries have no blob.

**Instances**: eight offsets.

| Offset | Block |
|---|---|
| +0x00 | not read by the code below (a list of classes, by its look); 0x20, right after the header |
| +0x04 | moby instances: the count in 16 bytes, then the level's 0x70-byte records |
| +0x08 | groups: count, data size, 8 bytes, an offset per group (-1: none), the data: s16 instance numbers, bit 15 on the last |
| +0x0C | shared data: size, count, 8 bytes, the data, then (u16 pvar, s16 offset in it; offset in the data) pairs to point there |
| +0x10 | (pvar, offset) pairs up to a negative one: words in pvars that hold an instance number, turned into the moby's |
| +0x14 | pvar table: (offset, size) each |
| +0x18 | pvar data |
| +0x1C | (pvar, offset) pairs up to a negative one: words in pvars made absolute |

**Loading.** `func_L00_00696490` asks for a mission; `func_004FE9A0` then runs a
step per frame: 1 reads the data to the end of the buffer, 2 the sound bank,
4 unpacks the instances, 5 the classes (over the packed data they come from),
6 and 7 wait and finish. `func_L00_006965E0` swaps it in: the last mission's
classes go, the new ones are registered (`func_L00_005D5CE0`,
`func_004640A0`), the mobys that do not persist (state bit 0x80) are removed,
and the new ones built behind the level's own (`func_L00_005D2BE8`), with
their pvars, links and groups. There are two class buffers, swapped at each
load, so the next mission can be read while one runs. The loader's state is at
0x001711A8 (+0 the mission in place, or -1; +4 the one being loaded; +0x24 the
step). The mission controller is `func_L01_003CB160`; its missions'
descriptions (the data to load, where they start and end, their music) come
from a function of the level's (`func_L01_00584068`), so the number the player
sees and the number here can differ.

Measured: 327 missions with data on NTSC-U and 326 on PAL over all levels
(split-screen copies included), 4,608 classes (553 without a blob). In the 14
one-player and multiplayer levels looked at closer the range at +0x60 is the
unpacked instances byte for byte. All 11,881 sequences of the missions'
classes decode.

An instance number in a group or a link counts the level's own mobys first:
below the level's count it is one of those, from there on the mission's
(`func_L00_005D2BE8` appends the mission's to the list of the level's). A
group the level has too stays the level's (`func_L00_005D33D8`, `D_004C8F48`).

**The export** ([missions.py](../../../extractor/missions.py)). A level's
`manifest.json` lists its missions, each with a file
`missions/mission_NN.json`: `mobys`, records like those of `placements.json`;
`first_instance`, the level's own moby count; `groups`; `pvars` (hex) with
`instance_links`, `own_links` and `shared_links`, what the game writes into
them at load; and `classes`, from the class numbers it brings to their entries
in the manifest's class table. The level with a mission is the level's placements
and the mission's together.

A class number can be another model in another mission: 21 in level 1 (missions
37 to 43 against the rest; 10, 8484 and 8486 even with other joint counts) and
6 in level 6 (mission 8). The first mission's model keeps the number; any other is
the class 1000000 × (mission + 1) + number (its bangles likewise), by the first mission that has it.
A mission's placement names the model in `class` and, where that is not the
number the game uses, the game's in `game_class`.

Measured on both discs (2026-12-25), the same on both: 323 missions with
instances or classes, 43,461 mobys, each with its own mission's number in its record;
all 104,795 self links inside their pvars; no instance link and no shared data is
used by any. 24 numbers in groups name the level's own mobys and 39 none at all
(six groups, in levels 6, 8, 15, 48 and copies). 22,611 mobys are of the level's own classes, 16,340 of
the mission's, 4,510 of classes with no model there. Four files (level 4's 44, 13's 24 and 44, and
level 41's 0 on NTSC-U only) are whole gameplay files with a header of 0x90 bytes, which the game's
loader would misread; they are left out and listed in `stats.problems`.

### 2.12 What RAC4 loads beside a level

A class table entry's word +8 (a mission class's last word) says where a class without
textures of its own gets them: 1 to 3, a set of ready-made pictures (**retail**,
`func_L00_005CFDA0`, `func_004640A0`). They and the hero's classes are in the global header at +0x9A8 of the
table of contents: its base sector at +0x9AC, then (sector, sector count) pairs.
A pictures file is a count, an offset each, and PIFs in row order
([deadlocked.py](../../../extractor/deadlocked.py)):

| Table | What | Which one |
|---|---|---|
| +0x9B0 | 17 × (class, pictures): the hero, whole classes (`func_00461990`) | the skin in the save (+0x12 of 0x00171B40; the second player's +0x34) |
| +0xAF0 | set 1: 12 × 2 pictures (class 9867) | the byte at 0x00171BA4 |
| +0xB50 | set 2: 5 × 2 (classes 10038, 10039) | by level (`func_004F24A8`): 6, 8 → 1; 7, 10 → 2; 11, 13 → 3; 14, 15 → 4; else 0; the split-screen copies likewise |
| +0xB90 | set 3: 5 × 3 (class 8284) | the same (`func_004F2430`) |

The level's own class 9207, the hero, has animations and no mesh; the game puts the skin's class in its
place and hands it the animations (`func_00461CD8`). The export's 9207 is skin 0 with them, 6000 + n is
skin n without. `paints` in the manifest lists every choice of set 1.

**Online skins** (`func_L00_00707778`, `func_L00_00707A98`): the first file of the global header at +0xC3C8 has 44
records of 20 bytes at +0x250: the class, then (offset, size) of its blob and of its pictures, both WADs.
Two per skin: 9501 up as its own player sees it, 9601 up as the others do. Skin 0 is the
levels' own class 9500, whose animations all of them play. The export adds them to level 0 and
the levels from 41 on.

**Palettes** (`func_0046CEA0`): as RAC3's (class header byte 0xB), 11 for each online skin, the team colours.
The moby's s16 at +0x36 picks one: bit 15 set, the palette in bits 11 to 14.

**Glow** (`func_00470BF0`): a moby with mode bit 0x10 (+0x34) has its glow colour at +0x60; the last vertices of
a packet, counted by the vertex table's last u16, wear it. Only classes with a glow colour in the header have
such vertices.

**Chrome, glass and the stash.** As in RAC2 the maps are the first two pictures of the stash (offsets 0
and 0x4000), one pair on the whole disc: a nearly even colour with the highlights in alpha. The stash goes to the GS as 8-bit
pictures (`func_00462A78`), so its pixels are in row order, not swizzled; the nine weapon classes in it were scrambled before.

### 2.13 RAC4's pictures

`python3 extractor/extract.py pictures DISC.iso OUT` writes the 637 pictures
that no level holds, with a list (`pictures.json`), from either disc
(`extractor/pictures.py`).

**PIF.** "2FIP", s32 size, width, height and GS format, 12 bytes, the palette
at +0x20 and the pixels (`func_00464778`). Format 0x13 is 8 bits with 256
colours, 0x14 is 4 bits with 16; with 0x80 the pixels are swizzled. An 8-bit
picture is swizzled as the level textures are (section 2.4); a 4-bit one goes
to the GS as a 16-bit picture of half its width and height
(`func_00449120`), which `unswizzle4` undoes.

**The menus' pictures** are the global header at +0xB444 of the table of
contents: a base sector and (sector, sectors) pairs up to +0xC3C8. All but one
(+0xB860, sound) are PIFs, some in a WAD. Its tables, by who reads them:

| From | Read by | Pictures |
|---|---|---|
| +0xB448 | `func_L00_007310A0` | the multiplayer menu's |
| +0xB8C8, +0xC330 | `func_004AD448` | the maps, 20 offline and 15 online, by level number modulo 20 (4 bits) |
| +0xB968 | `func_004C2490` | weapons and their mods |
| +0xB9E8, +0xBC90, +0xC3A8 | `func_004BFC30`, `func_004C04F8` | planets and destinations |
| +0xBA68 | `func_L00_00593EC8` | the split screen's |
| +0xBA60, +0xBA78 to +0xBB08 | the `init` functions of the menus | backgrounds: options, star map, vendor, help, results |
| +0xBB10 | `func_004C8C70` | the vendor's |
| +0xBD08, +0xBDB0 | `func_004CDF08`, `func_004CBFB0` | tips, items |
| +0xBE98 | `func_004D1C00` | the picture list's |
| +0xBF10 | `func_004CAA50` | save slots, by planet |
| +0xC080, +0xC098 | `func_004B4348`, `func_004B26F0` | results, unlocks |
| +0xC170, +0xC1A8 | `func_004D9A48`, `func_004D8A18` | the galleries |
| +0xC2B8, +0xC2E8 | `func_004D9408`, `func_004DC5F8` | info, the model viewer |

**Loading screens.** Online: eleven 512 x 512 pictures at +0xC3D8 (base
+0xC3CC), s32 width and height, 8 bytes and RGBA rows, for levels 41, 42, 44
to 48, 50, 51, 53 and 54 (`func_0054B378`). Offline the game shows a scene
instead: ten WADs with models and textures of their own at +0x948 (base
+0x944, `func_004F2728`). The trips name three of them (kinds at 0x003DB820,
trips at 0x003DB8B0): 1 for the story's, 2 to level 15, 3 to and from the menus
and the matches. Those are exported as levels 95 to 97; nothing asks for 0 and
4 to 9.

**HUD.** The level data's HUD header and banks are the same bytes in all 47
levels of both discs: 141 icons. The header has its counts, then at +0x04
where the ids, the pairs, the palettes and the pictures are, and per bank the
end of its palettes (+0x14) and pictures (+0x34). An id is (number, pair), a
pair u16 (palette, picture), a palette (offset, 0), a picture (offset, u16, u8
log2 width and height); the pixels are 8 bits in row order
(`func_0045E860`, `func_0045E9C8`).

**Fonts.** Three, in the boot program, which is a WAD in the executable
(`func_00454298`; the addresses are in `pictures.py`). A glyph is two words:

| Word | Bits | |
|---|---|---|
| 0 | 0 to 3, 4 to 15 | page, kerning list (in records) |
| 0 | 16 to 24, 25 to 31 | x, left bearing (quarters of a pixel) |
| 1 | 0 to 8, 9 to 16 | y, signed top (quarters) |
| 1 | 17 to 22, 23 to 28, 29 to 31 | height, width, right bearing (quarters) |

The bearings are rounded to whole pixels when drawn (`func_004553D8`). A
kerning record is s16 the next character, s8 quarters, u8 last. A font is 16
pages, each a picture and a palette of it: page 0 the letters (4 bits), 1 to 15
the buttons' symbols (8 bits).

### 2.14 Navigation (RAC4)

The last section of the level data, `global_nav_data`, is the graph by which
walking and flying mobys find their way (`func_0047F8A0` and `func_00486E68`,
through `func_0048DCC8`). The 24 levels played offline have one, all of version
2; the online levels have none. A vehicle that flies a route follows a path
of the gameplay file and has no data here. The export writes it as
`navigation.json` (`extractor/navigation.py`), with the shape of every node.

The header is 19 words: the version, three zeros, then the offsets of the
sections below, each an s32 count and its records (`func_0048C5C0`).

| Word | Section | Record |
|---|---|---|
| 4 | groups | u16 first node, count, first entry in the node pairs, 0, area, 0 (version 1: 8 bytes, no area) |
| 5 | nodes | u16 kind, flags (1: enabled), first link; s16 links; u16 group, mask; s32 place in its kind's list; f32 x, y, z, 1 |
| 6 | links | u16 node, gate, cost, mask |
| 7 | gates | u16 kind; u8 flags (1: open), u8 0; u16 path, 0. Gate 0 is no gate |
| 8 | group routes | u16 from node, to node, next node, next gate, cost, mask |
| 9 | node routes | u16 next node, next gate, cost, mask |
| 10 | group pairs | u16 first group route, s16 count; [from group x groups + to group] |
| 11 | node pairs | u16 first node route, s16 count; a group's [from x nodes + to] at its first entry |
| 12 to 15 | cuboids, spheres, cylinders, paths | s32 number in the gameplay file |
| 16 | empty, not loaded | |
| 17 | area exits | u16 node, node of the other area (version 2) |
| 18 | areas | u16 first group, count, first exit, count, 0, 0 (version 2) |

A node's kind is 1 cuboid, 2 sphere, 3 cylinder, 4 path or 5 a path whose
points are walked one after the other; it stands at its shape's middle. A route
search asks for a mask, and a route counts when all its bits are in it
(`func_0048D228`): 0x8000 is a plain link, and the links with 0x100, 0x200
and 0x400 go with gates. A gate of kind 0x100 names the path to take. The
costs run to 0xFFFF at most.

Between two nodes of a group the first step is in the node routes; between
groups of an area, in the group routes with a leg at each end
(`func_0048D330`); between areas, by a search through the exits
(`func_0048D758`). In all 24 levels on both discs every node is on its shape,
and every node route's step is one of its node's links.

The gameplay file's shapes: cuboids at the header word +0x4C, spheres +0x50,
cylinders +0x54 (s32 count, 12 bytes, 128 bytes each, a 4 x 4 matrix first),
paths +0x5C (count, offset and size of the data, 4 bytes, an offset a path).

## 3. What the editor reads, per game

Counts are from reading every level of each disc (`extractor/extract.py port`,
2026-10-20): RAC2 27 levels, 9,442 textures, 4,444 moby models of 5,796
classes, 1,864 tie and 358 shrub classes, 17,422 mobys, 42,671 ties and
28,901 shrubs placed; RAC3 51 levels, 17,534 textures, 6,996 moby models of
9,630 classes, 2,743 tie and 688 shrub classes, 23,221 mobys, 59,067 ties,
57,061 shrubs; RAC4 47 levels, 13,693 textures, 5,685 moby models of 8,376
classes, 3,184 tie and 919 shrub classes, 9,740 mobys, 59,606 ties, 66,668
shrubs (each level counted on its own: a class or texture in several
levels counts once per level). With the missions' classes (2026-12-25) RAC4
has 45,572 textures (45,566 on PAL), counted by level, and 25,968 moby models
of 28,815 classes (25,966 of 28,813), its missions', skins and bangles among them.

| | RAC2 | RAC3 | RAC4 |
|---|---|---|---|
| Levels read | 27 of 27 | 51 of 51 | 47 of 47 |
| Terrain (core and chunks) | yes | yes; one fragment of level 23 left out | yes |
| Ties, shrubs, their placements | yes | yes | yes |
| Moby class meshes and placements | yes | yes | yes |
| Moby bangles | yes | yes | yes |
| Moby skeletons | yes; one class left out | yes | yes |
| Moby animations | yes (7,289) | yes (13,910), but 8 class copies with flagged frames | yes (13,751, 3,067 of them of mission classes; classes with a mesh and joints that move) |
| Textures | yes; the chrome map is missing | yes; the same | yes (swizzled); the same |
| Sky | yes | yes | yes |
| Collision (core and chunks) | yes | yes | yes |
| Lighting at load, tie ambient colours | yes | yes | yes |
| Moby class names | no | no | no |
| Missions (RAC4's per-mission instances and classes) | | | yes |
| Navigation graph | | | yes, in the 24 offline levels |
| Packing back | no | no | no |

What a level could not read is listed in its `level.json` (OpenRAC Editor) or
`manifest.json` (`stats.problems`).

## Open

- RAC2's and RAC3's flagged moby frames; the block at +0x18 of RAC4's sequences.
- Where the later games' chrome map is, and the pictures of the moby classes whose
  texture slots are empty.
- The level packer for RAC4: its gameplay records, the level header's ranges
  and its two instance files. OpenRAC Editor packs RAC2 and RAC3 levels.
