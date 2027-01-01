# Deadlocked: what every disc shares

The files of Ratchet: Deadlocked that are not one disc's: the mods' script binding, the list of what
the port does differently from the PS2 game and the built-in mods. The game's host C, its profile
and its tables are in [rac4-ntsc](../rac4-ntsc).

| File | |
|---|---|
| `script_binding.c` | the mods' script binding, generated from `sdk/bindings/rac4.json` by `sdk/tools/gen_binding.py`; never edited by hand |
| `differences.json` | what the port does differently from the PS2 game ([SETTINGS.md](../../../docs/port/SETTINGS.md)) |
| `built_in_mods.cpp` | the port's built-in mods for this game: the keyboard and mouse |
| `keyboard_mouse/` | the built-in keyboard and mouse ([KEYBOARD_MOUSE.md](../../../docs/port/KEYBOARD_MOUSE.md)) |

## Interface

No header. `script_binding.c` defines `openrac_game_script_binding` of `openrac/script_binding.h`,
the binding the mod runtime asks for (`port/cmake/Games.cmake` builds it into the disc's program).
What a mod's calls reach in the game is `openrac_game_play`, in
[rac4-ntsc/host/play.c](../rac4-ntsc/host/play.c) and
[mod_calls.c](../rac4-ntsc/host/mod_calls.c).

A disc added later (PAL) gets its key in the binding table's `discs`, its symbol in each hook point
and its address in each field, and `hook` rows in its own `libraries.tsv`.
