# Textures by the game's own data

How the window knows which picture a draw samples, without the console's graphics chip. Part of
the no-emulation plan (P4): no texture is named by where the chip kept it (TBP, CBP), no record
carries a TEX0, ALPHA or TEST word, and nothing models the chip's memory, its CLUT buffer or its
CSM layouts. The only conversion is a data-format one: 4- or 8-bit indices through the game's
palette into RGBA, once per content.

## 1. Identity

A texture is named by the game's own data: the address of its pixels and of its palette in game
memory, its size and depth, and whether the palette is in the game's stored order
(`openrac_game_ui_image`, `openrac/ui_item.h`). Each game's host C finds those from the game's own
tables, the way the game's code does before it builds an upload:

| Game | What | Table | Host C |
|---|---|---|---|
| rac3 | HUD and menu images (by texture number, HudTextureTex0's argument) | entries `*0x001D9EA8` (boot, frontbin) or L01 `*0x001DFD20` (levels): {u16 palette, u16 image}; images and palettes the next two words: {data, u16, u8 log2 w, u8 log2 h} | `rac3_hud_image` (`rac3-pal/host/textures.c`) |
| rac3 | font pages | the font headers at `0x001D55D0` | `rac3_ui_font_page` (`rac3-pal/host/ui_adapter.c`) |
| rac4 | effect textures (by number) | 16-byte records at `0x00237D40` from the address at `0x0022120C`: handle, picture and palette offsets, log2 sides, kind | `rac4-ntsc/host/textures.c` |
| rac4 | HUD and menu images | the HUD bank at `0x0023F430`: number to (palette, picture) at +0x14, pictures +0x18, palettes +0x1C | `rac4-ntsc/host/textures.c` |
| rac4 | font pages, picture files (`PIF2`) | the fonts at `0x001743C0`, `0x0017CF80`, `0x003E5940`; a file's palette is at +0x20 | `rac4-ntsc/host/textures.c` |

The window decodes the image once per content (`frontend/ui_images`) and the texture pool keeps
one GPU texture per content hash (`TexturePool::ui_image`). The content hash is the **content id**:
the same picture is the same texture wherever the game keeps it.

## 2. Images the game sends once

Some images are not kept where the game's tables point after the game has handed them over. rac3's
HUD bank sends its group 0 once, when the bank is loaded (`func_00393548`, frontbin's
`func_00393168`, the levels' `func_L01_0041C648`), from a buffer the boot program decompresses into
and then reuses: after that, the table's pointers hold whatever the buffer holds next (the menus'
corner ornaments at 0x005F1D00 read back as one colour).

For those, host C keeps the bytes at the moment the game hands them over:
`openrac_game_image_keep(data, bytes)` (`openrac/game_host.h`). It is called from the game's own
send routine (rac3: SendImage, `func_00397D60`, `func_00397980__frontbin`, `func_L01_004215C0`; the
multiplayer executable's core `0x00285660`, level 39's `0x0059D6B0` and each map's copy, each called
only by its program's HUD bank's group upload), with the game's source address and the image's size.
From then on an image named by that address reads the kept bytes, not what memory holds now
(`GameImageSources`, `frontend/ui_images.h`): it is what the game sent, as the console shows it.
Bytes kept over (part of) earlier ones replace them. When another executable starts over the game's
memory (rac3's LoadExecPS2 between the boot program and the multiplayer one), everything kept is let
go (`openrac_game_images_forget`; rac3's `rac3_textures_forget` also lets go the texture handles'
images). This is a copy of the game's data, keyed by the game's address; nothing records where the
chip put it.

## 3. Texture packs

- **OpenRAC packs** name a texture by the hash of its size and RGBA texels
  (`texture_pack::image_hash`), which is already a content id: a game image decodes to the same
  texels its upload converted to, so a pack made from the old path replaces the native one too.
  `TexturePool::ui_image` asks the pack before it makes the texture, and dumps under the same name.
- **PCSX2-format packs** name a texture by the hash of its 8-bit indices and its palette in index
  order (and the format: 8-bit, or 8-bit in the top byte of 32-bit words). Those are the game's own
  data too: while such a pack is loaded the image cache keeps the indices and the palette in index
  order (`UiImage::indexed`) and the pool looks both names up (`pcsx2_pack::replace_indexed8`).
  This is the re-keying the user approved: the pack's names are matched against the converted
  texture's source data, not against the chip's memory.

## 4. Materials

An individual world effect quad (sparks, smoke, glints, glows, sky sprites) goes to the window with
`openrac_game_effect_quad(const openrac_game_quad*)` (`openrac/game_host.h`): corners, colours,
texture coordinates, an `openrac_material` (`openrac/material.h`) and the image as section 1 names it.
Host C builds one in `common/lib/world_quad.h`.

`openrac_game_weather(quad, flakes, count)` records one translucent field at the same point in
draw order. The quad supplies its RGB, rectangular texture crop, image, material and fog. Each
flake supplies its alpha and world corners, with the preceding corners when present. The window
copies them during the call. Deadlocked joins visible flakes in unwrapped cell and slot order
per player. New flakes and views after a cut start at the current position. The vertex shader
moves the others between pictures. Colour and World glow share the uploaded field.

- **The material:** a blend in the one linear form the 2D path uses (`renderer::Blend`); the alpha
  test and what a failing pixel still writes; the depth test and the depth write; the channels
  written; the texture function; the filters and the wrap. No field is a GS word.
- **Where the state comes from:** `common/lib/strip_state.h` follows what the game sets up to the
  draw. rac1 and rac2 set it in a few routines, which are wrapped. rac3 also sends packets built
  earlier, so its display list is followed from its root when the game starts one
  (`openrac_ui_state_list`), up to the draw.
- **The image:** read at the call through the 2D layer's cache (`frontend/effect_material`) and
  kept with the tick (`Kept::effect_images`). The render thread never reads game memory. A quad that
  samples the picture drawn so far says so (`OPENRAC_QUAD_FRAME_COPY`). A quad without an image finds
  what the game drew or loaded by its texture word.
- **Refused:** a material with a field out of range is not drawn.
- **Drawing:** `EffectRenderer` draws the quads in call order from `EffectState`
  (`polaris/features/effects/effect_state.h`).
- **Strips:** `openrac_frame_strip` (FRAME_RECORDER.md, section 3.2) carries the same material and
  image on a triangle strip, with the fog line.

## 5. Where each game stands

rac1, rac2, rac3 and rac4 name their fonts, HUD images, pictures, effect quads and strips by the game's
data. What the port made on the chip's side (a texture the game drew or loaded without an image in
its memory) is found by its texture word (section 1).
