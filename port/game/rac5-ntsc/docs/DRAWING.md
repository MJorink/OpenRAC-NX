# How Size Matters draws, and how the port does

As of 26 December 2026. The host C gives the levels' meshes and particles, their 2D and the
menus', and the films, to Polaris, the renderer ([below](#what-the-renderer-does-for-it)). Pictures of it exist only
from one computer.

Size Matters has an engine of its own, made for the PSP and moved to the PS2. Its levels are not the
tfrag, tie and shrub tables of the first three games, so the renderer's level export does not fit it.
What it does have is one small layer that everything is drawn through.

## The functions that draw

These 19 functions are the ones that select a vertex program in the C of LEVEL_01.REL. The boot program has
copies of some, and the other levels have the same ones at other addresses. Three more are not in the first level:
`LEVEL_04:0x1B1558` (wavy surfaces, program 22; also in LEVEL_08 and LEVEL_10), `LEVEL_08:0x03A3A8` (many copies of one
model, programs 8 to 10; also in LEVEL_15 and LEVEL_21) and `LEVEL_16:0x17DDB0` (the sea, programs 18 and 20).

| What | Functions (LEVEL_01.REL) | Programs |
|---|---|---|
| the level and its fixed parts | `0x086530`, `0x085F08` | 4, 5, 6 |
| ties and light models, in sorted queues | `0x034A18`, `0x090568`, `0x085AF0`, `0x085580`, `0x1C6690` | 17, 18, 20, 21 |
| crates | `0x1CC810` | 17, 20 |
| shrubs | `0x082DA8` | 14, 15, 16 |
| characters | `0x088350` (`SKIN_DrawMesh`) | 8, 9, 10 |
| particles and transparent sprites | `0x0999B0`, `0x08F498` | 11, 12, 13 |
| wavy surfaces | `0x1A9108` | 22 |
| a textured quad in the world: a mark on the ground, a flight's planet | `0x0A2630` | 3 |
| 2D: rectangles, text, lines | `0x0A4080`, `0x0A45B0`, `0x0A4B30`, `0x0A4F98`, `0x0A53C0` | 0 |

`LEVEL_08:0x03A3A8` keeps one tag for each draw command of the model. The tag calls a list that has one tag for each
mesh, so a command can have several. The larger ships of a Giant Clank flight and its boss are drawn by it.

`MATERIAL_Activate` sets the texture, blend and alpha test before a mesh. `DRAW_AllocNextMesh` and
`DRAW_Render` sort particles by layer. The programs of one family read the same packets: they differ in
how they cut triangles at the edges of the view, which a graphics card does by itself. Programs 6, 16 and
21 draw a mesh a second time with a texture projected on it. Nothing in the level selects 1, 2, 7 and 19.

Many particles (fire, smoke, shots) are flat for the chip but not in the picture: the game projects their corners itself
and sends 2D pixels with a real depth, as strips or as two opposite corners of an upright rectangle.

Program 3 has fog at each corner and divides nothing: the third texture coordinate is always 1. It adds a constant to
the corner's place on the chip's picture, with which a mark on the ground is 20,000 steps of depth before the ground.

Program 22 takes the place in the texture from the normal as the camera sees it, so that the surface seems to mirror
something, and darkens what is turned away: `4 z` of the normal, from 0 to 1, times the colour.

Textures are GIM pictures of 4 or 8 bits with a palette, or of 16 or 32 bits.

## What is ready

[rac5_mesh.h](../../../assets/geometry/rac5_mesh.h) reads the packets of the four kinds of mesh as vertices, and
[rac5_shading.h](../../../assets/geometry/rac5_shading.h) says where each vertex lands and in which colour.

Checked on 24 December 2026 with the lists of a fight, a pause menu and a flight, recorded from the
translated game: 303,296 packets, none refused. Of 2,943,083 vertices, 2,594,846 are in front of the camera
and inside the graphics chip's drawing area. For all of these the texture coordinates agree to 0.0001, the
colours and the fog to one step of 255, and the place on the screen to 1.1/16 of a pixel. The other side of
the comparison is the repository's software model running the game's own vertex programs, not a console.
Program 16 did not run in these scenes, so projected shrubs are unchecked.

The first version of that comparison passed over colours that were not numbers. Static meshes without a point
light had such colours (0 divided by 0, where the console gets 0), which drew the skies black. The shading is
corrected, a test covers it, and the comparison now counts them: none in the three scenes.

One picture of the fight has about 57,000 vertices.

## How the meshes reach the window

Nothing reads the lists that the game writes for the console's graphics chip. The host C wraps the game's own
functions (`libraries.tsv`) and takes each mesh where the game draws it:

| File | What it does |
|---|---|
| `host/draw_state.c` | listens to the graphics library: matrices, lights, fog, material, texture, tests, which picture is drawn to |
| `host/draw_meshes.c` | takes a mesh's data where the game names it. Characters, models of which there are many, and the queues of light models and props are written again, as their loops write to the list themselves |
| `host/draw_particles.c` | the particles' batches and the sorted sprites, written again for the same reason |
| `host/draw_projected.c` | textured quads in the world, and the particles that the game has projected itself: both go back to the world (`host/projection.c`), where they have depth and any width of picture |
| `host/draw_waves.c` | wavy surfaces, both forms of their vertices |
| `host/shadows.cpp` | the shadows' pictures: the game draws a body in one shade into a square of 128 pixels, the hero in `gRT_ShadowBuffer` and one enemy after the other in `gRT_AuxBuffer`. The same triangles are filled here ([rac5_silhouette.h](../../../assets/geometry/rac5_silhouette.h)), 256 pixels a side with soft edges |
| `host/draw_2d.c` | the 2D as quads (`openrac_frame_ui_item`): rectangles with and without a texture, strips, lines, and particles in 2D pixels that test no depth. Every letter is a rectangle of the font's picture |
| `host/draw_glow.c`, `frame_mix.c` | what is done with the whole picture: the glow, the trail of a flight, the dream border, and a colour over everything |
| `host/draw_film.c` | the films: the game's own player decodes a picture in eight bands and sends them to the chip. They are put together and handed over as a port picture (`openrac_frame_picture_set`), with the black above and below it on a 4:3 screen, the text over it and the fade |
| `host/strips.cpp`, `layer.cpp` | a strip and its look; what goes under and over the world, in the order of drawing: quads, models with a camera of their own (a weapon in a menu, `OPENRAC_STRIP_SCREEN`), and the depth that the game clears for them |
| `host/mesh_strips.cpp` | reads each mesh once, places and lights its vertices, joins packets of the same look into strips, and hands the frame over when the game sends it (`openrac_frame_strip`), with the 2D under the world and over it. In the levels for two players each has a view (`openrac_frame_view_begin`): the matrix onto the chip's pixels says which part of the screen |
| `host/mesh_motion.cpp`, `particle_batches.cpp`, `particle_motion.cpp`, `shadow_motion.cpp` | where what is drawn was in the last picture ([below](#between-two-pictures)) |

The executable has the library and draws the flights between levels with it, and every module has a copy of its own,
which `host/library_modules.c` wraps. The modules' copies are one function each, named after the first level
that has it, so nothing here is written for one level: what differs is where a level keeps its data
(`RAC5_LEVEL_DATA`).

A level without fog has it begin and end at one depth. The game divides by the difference, so its numbers for the fog are the
largest that the console has; they mean none, and no fog is asked for.

The hero's shadow is projected with a matrix of its own (slot 3, `0x08EF60`) and drawn over the ground (program 6), its
props (21) and its plants (16) with the blend 0x44, as strong as the level data at `0x1F629C` says; it needs the third
texture coordinate (`OPENRAC_STRIP_PROJECTED`). An enemy's lies on a quad that is taken away from the ground (0x62).
Its square has 16 bits a pixel, so each step of the drawing keeps five bits of a colour: with eight the shadow is much too
dark. Near by it takes 28 of 255 from each colour of the ground, and the software model of the chip 24 to 28 in a like picture.

What glows is drawn while `SYSTEM_SetBloomWrite` is on, which sets a bit in the picture's alpha that nothing else sets.
`host/draw_glow.c` keeps that for each strip. The strips that glow are drawn once more into the alpha alone, where
they are seen, and the window's glow takes them from there.

In a flight the game shows only a part of each frame, and what was on the screen for the rest (the alpha of
`g_MCP_FrameSwapColor`), so that everything that moves leaves a trail. `host/frame_mix.c` draws the last frame over the
new one and keeps the result. The dream border of a level (`RENDEREFFECT_SwirlyEdgeBlur`) is the last frame too, in waves
around the edges. After a fade from black, dark parts stay at the edges for three to six seconds, the last of them often at the
middle of one side: there the effect copies the last frame at full strength. That is the game's: its formulas and numbers,
computed alone from a black picture, leave the same.

### Between two pictures

The game shows 30 pictures a second. The window draws more, and moves what is in the world from its place in the last
picture to its place in the new one. The host C sees corners without a name, so each thing is looked for in the last picture:

| What | How it is known again |
|---|---|
| meshes, wavy surfaces, sorted sprites, an enemy's shadow, a planet in a flight | by the place of their data, and of several copies the nearest |
| particles of a batch | the game packs its list after every step, so a particle's place in it says little. Among those drawn with the same state it is the one that is where its last movement takes it, that moves as most of the others do, or that moves as those beside it in the list, with about the same size and colour |
| the hero's shadow | the ground under it stands still and is drawn again with the shadow as its texture; the window moves the texture (`openrac_frame_strip_desc::previous_st`), by the matrix that the shadow was projected with in both pictures |

A particle that is not found stays where it is until the next picture. On 29 December 2026, with a script that walks and
strikes for 3,000 frames, 78 of 100 particles were found in the first flight of the giant Clank, 86 on Ryllus and 87 on
the Dayni Moon. The rest are the new ones, which were nowhere before, and those that are missed; the two were not counted
apart. A flame that gets another angle in every picture moves with the shape it has now.

What still changes 30 times a second: the 2D, the shape of a shadow (its place moves), the texture and the colour of a
particle, and what is drawn with a camera of its own in a menu.

### Checked

A program that is not here read the game's finished list of each frame as well, and compared the two triangle by
triangle: place, texture coordinates, colour, picture, material and fog, for what is drawn to the main picture by the
programs that are taken here.

| | Frames | Triangles | |
|---|---|---|---|
| meshes and particles: a flight, a fight on Pokitaru, the pages of the pause menu | 1,682 | 39,681,821 | none missing or too many; 1,681 frames the same in everything |
| 2D: from the first message to the pages of the pause menu | 3,000 | 795,906 | none missing, and no difference in place, texel, colour, picture or blend |

In the one other frame, the level's first, 3,703 triangles repeat their texture where the list still had it clamped.

The other 19 levels on 25 December 2026, each started from the menu with `--level N` and played by a script for 7,000
frames in all (walking, jumps, blows, fights, two flights with the giant Clank, the skyboards, the levels for two
players), from the first frame of the level on, meshes and particles:

| | Frames | Triangles | |
|---|---|---|---|
| 14 levels for one player | 22,716 | 346,785,349 | none missing or too many; 33 of sprites come at another point in the order. 22,677 frames the same in everything |
| LEVEL_16 to LEVEL_20, the first player's view | 8,683 | 157,879,331 | none missing, but for one frame of LEVEL_20 where the views change (1,040); 13 of sprites at another point in the order |

What differs in the other frames is the first frame of each level, as in LEVEL_01, and the order of those sprites. The
second player's view was only looked at.

Not compared: the quad in the world that draws a planet in the flight (316 triangles in 158 frames), the 2D of the very
first frame (10 triangles, for a picture of another width), lines, and meshes with a camera of their own.
That reader shares `rac5_mesh.h` and `rac5_shading.h` with the host C, so it checks what is drawn and with which state; the
vertices themselves are checked [above](#what-is-ready).

The pictures, drawn by Polaris (`cff10fb5a`) with a first form of the options below: against the picture that the
software model makes of the same view, 94.9 % of the pixels of the level are within 8 of 255 and 98.7 % within 32; characters had
moved between the two, and what is not drawn yet is part of the difference. Of the main menu 91.9 % and 98.2 %: the
rest is along the edges of letters and frames, which are finer in a larger picture. Of two pictures of the title's film 92.8 % and 99.1 %: the rest is
along edges, as the console squeezes the film's 448 lines into 320 on a 4:3 screen. Nothing was compared with a
console, and no film was looked at on a wide screen.

On 24 December 2026, with Polaris merged (develop `b724f4a27`) and the same options, the comparisons above gave the same
numbers, and 73 pictures of the level, the fight and the pause menu were byte for byte those of `cff10fb5a`. With all levels in
the program, 72 of them still are; the other, of the flight, differs by at most 2 of 255, as no fog is asked for any more
where the game has none.

A film's picture lasts two vertical blanks, as it should: 877 pictures in the front end, 2,634 of the level's.

### Speed

The game's step runs 30 times a second, on the window's thread. While it runs the window shows no picture between two of
the game's, so a long step is seen as a drop of the frame rate.

Measured on 28 December 2026 in one scene, the first level from a save: the hero walks and strikes for 2,000 frames, by a
script, without a visible window. Windows 10, RTX 3090, 16 threads; four runs of each version in turn, their averages:

| | Before the shadows and the light were made faster | After |
|---|---|---|
| pictures a second | 167 | 209 |
| the game's step: half of them within | 11.7 ms | 7.1 ms |
| nine of ten within | 15.2 ms | 8.5 ms |
| between two pictures: 99 of 100 within | 19.9 ms | 12.4 ms |

In this scene the shadows' pictures were the heaviest part, about a third of the step: each was worked on whole, though a
body covers little of it. No other level, no match with two views and no modest computer was measured.

## What the renderer does for it

The first three games have an extracted level and send a display list. This one has neither: its world is the strips it
hands over, as its profile says (`world_in_commands`, [profile.h](../../common/profile.h)).

| Where | What it does for Size Matters |
|---|---|
| `frontend/world.cpp` | adds the renderer of the strips where a level has no scenery |
| `frontend/tick_2d.cpp`, `display_list.cpp` | takes the strips of a frame that came in commands alone, each with the player's view it belongs to |
| `frontend/tick_picture.h` | takes a world without a 2D list for a finished picture |
| `OPENRAC_STRIP_ALPHA_TEST` | leaves out the clear parts of leaves, which hid what is behind them |
| `OPENRAC_STRIP_FOG_INVERSE` | fog as `base + slope / depth` |
| `OPENRAC_UI_ADD` | light added in 2D, for the flames of a ship's engines |
| `OPENRAC_STRIP_PROJECTED` | an image projected on a strip, for the shadows |
| `OPENRAC_STRIP_SCREEN` | a strip among the quads of the 2D, for the models in the menus |
| `openrac_frame_previous` | the frame before as a picture, once for each of the game's pictures however often the window draws one, for the trail of a flight |

The game keeps its pictures in the order of the chip's memory, which
`openrac_game_ui_image` can now say (`OPENRAC_UI_SWIZZLED_PIXELS`).

## What is next

**A renderer of its own**, perhaps: a bucket that keeps the meshes on the graphics card and does the work of
`rac5_shading.h` in a shader. Better for speed and for Enhanced lighting; it needs a place in the renderer's
interface.

What comes before it, and when it is worth it: [the README](../README.md#what-is-next).
