# Icon glyphs

Mods add new weapons and items, and other mods show them: a weapon wheel, a HUD, a menu. **Icon glyphs**
is a common place and format for their pictures, so that neither mod has to know the other.

A glyph is a picture of an item in one colour. The mod that shows it picks the colour.

The full format, a reader, examples and glyphs for the first three games are in
[Promises/icon-glyphs](https://github.com/Promises/icon-glyphs).

**It is a draft.** No released mod reads it yet, and the format can still change. Say so in an
[issue there](https://github.com/Promises/icon-glyphs/issues) if something does not fit your mod.

## Your mod adds an item

Ship a pack: a folder `icon-glyphs/` in your mod's assets folder. `"assets": "assets"` in `openrac-mod.json`
names that folder, and the [packaging](packaging-and-releases.md) tool then puts it in the archive.

```
my-mod/
├── openrac-mod.json          "assets": "assets"
└── assets/
    └── icon-glyphs/
        ├── icons.json
        └── laser-pistol.svg
```

`icons.json` says which item each drawing is for:

```json
{
  "format": 2,
  "name": "Laser Pistol",
  "author": "A. Modder",
  "license": "CC BY 4.0",
  "glyphs": [
    {"game": "rac1", "item": "0x24", "only_if_name": ["Laser Pistol"],
     "glyph": "laser-pistol.svg", "name": "Laser Pistol", "category": "weapon"}
  ]
}
```

- **The drawing** is an SVG of `<path>` elements with `fill="currentColor"`, or a PNG in white on
  transparent. It should be clear at 24 pixels.
- **`only_if_name`** ties it to your weapon. A game has few free item numbers, so two mods can use the same
  one.
- **Ship only drawings you may share**, and no picture from a game's disc.

This takes no code, so script mods can do it too.

## Your mod shows items

Look for a glyph in the other mods' packs before you use a picture of your own. The
[format's page](https://github.com/Promises/icon-glyphs/blob/main/ICON_GLYPHS.md#which-glyph-counts) says
which one counts when several packs have the same item, so that every mod shows the same picture. In short:
a later mod in the player's list goes over an earlier one, and the player's own packs in
`<data>/icon-glyphs/` go over all mods.

The repository has a [reader](https://github.com/Promises/icon-glyphs/tree/main/reader) in C++ with a C
interface that does this. It is under the GPL, version 2 or later, and so is a mod that copies it in. The
format itself is free for anyone to read with code of their own.
