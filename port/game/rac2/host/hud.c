/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */

/*
 * Going Commando: the level HUD in a picture wider than the game's. The same 13 slots as Ratchet &
 * Clank's (0x00255330), whose update func_0028E458 calls once a frame; func_0028B740 turns a slot's
 * place into a corner by the same flags. game/common/lib/hud_edges.h says how "HUD: Edges" moves them.
 *
 * The weapon, ammunition, health and bolts are not slots here: func_0034E4F8 draws them from a tree of
 * widgets with places of their own. With "HUD: Edges" the frame recorder is told around it
 * (openrac_frame_hud_side) to move what it draws left or right of the middle out to the picture's
 * sides. What overlaps moves as one element; one across the middle stays, and so does the
 * top middle panel (func_0034AD10).
 */
#include "hud.h"

#include <stdint.h>
#include <string.h>

#include "../../common/lib/hud_edges.h"
#include "../../common/lib/ui_quad.h"
#include "game_protos.h"
#include "openrac/game_host.h"
#include "openrac/guest.h"
#include "rac2.h"

/* The game's font routines: its texture lookup, the two fonts' text widths and the glyph
 * builder. */
unsigned long long func_0027C878(int index);
int func_0027F178(gaddr text, int length);
int func_0027F198(gaddr text, int length);
void func_0027F640(
    float x,
    float y,
    unsigned long long colour,
    gaddr text,
    int limit,
    float scale,
    unsigned long long tex0,
    gaddr glyphs
);

/* The mods' lines of text (openrac_game_hud_texts), after the HUD's widgets, in the game's own fonts
 * on its 512 x 416 screen (font.c: the large font is texture 1, the small one texture 2). */
#define FONT_LARGE RAC2_ADDR(0x00263B50u)
#define FONT_SMALL RAC2_ADDR(0x00263EF0u)
#define MOD_LINES 16
#define MOD_LINE_BYTES 64

/* The guest buffer the mods' lines are copied into for the game's font, made on first use. */
static gaddr mod_text;

/* The GS colour (0xAABBGGRR): the colour as it comes, the opacity's 0 to 255 to the GS's 0 to 128. */
static unsigned long long gs_colour(uint32_t rgba) {
    const uint32_t alpha = (((rgba >> 24) & 0xFFu) * 128u + 127u) / 255u;

    return (unsigned long long)(((rgba << 8) >> 8) | (alpha << 24));
}

/* Draws the mod line `line` with guest text `text`, moved by (`dx`, `dy`) on the game's screen,
 * in colour `rgba`. */
static void draw_line(
    const openrac_game_hud_text* line, gaddr text, float dx, float dy, uint32_t rgba
) {
    /* Flag bit 0 picks the small font. */
    const int small = (line->flags & 1u) != 0;

    const float width =
        (float)(small ? func_0027F198(text, -1) : func_0027F178(text, -1)) * line->scale;
    func_0027F640(
        line->x * 512.0f - width / 2.0f + dx,
        line->y * 416.0f - 8.0f * line->scale + dy,
        gs_colour(rgba),
        text,
        -1,
        line->scale,
        func_0027C878(small ? 2 : 1),
        OPENRAC_DATA(small ? FONT_SMALL : FONT_LARGE)
    );
}

/* Draws the mods' lines of text this frame, each with its shadow when it asks for one. */
static void draw_mod_texts(void) {
    openrac_game_hud_text lines[MOD_LINES];
    int n = openrac_game_hud_texts(lines, MOD_LINES);

    /* No more lines are drawn than the buffer has room for. */
    n = n < MOD_LINES ? n : MOD_LINES;

    /* A frame with no mod lines draws nothing. */
    if (n <= 0) {
        return;
    }

    /* The buffer is made on the first frame with a line. */
    if (mod_text == 0) {
        mod_text = openrac_guest_static(MOD_LINES * MOD_LINE_BYTES);
    }

    /* Each line is copied into its own part of the buffer and drawn. */
    for (int i = 0; i < n; i++) {
        /* The printable characters only: the font has no others. */
        char* out = (char*)G(mod_text + (gaddr)i * MOD_LINE_BYTES);
        int k = 0;

        /* The copy stops at the text's end or the buffer line's room. */
        for (const char* c = lines[i].text; *c != '\0' && k < MOD_LINE_BYTES - 1; ++c) {
            /* Characters the font has no glyph for are dropped. */
            if (*c >= 32 && *c <= 126) {
                out[k++] = *c;
            }
        }

        out[k] = '\0';
        const gaddr text = mod_text + (gaddr)i * MOD_LINE_BYTES;

        /* Flag bit 1 asks for a black shadow one pixel down and right, in the line's opacity. */
        if ((lines[i].flags & 2u) != 0) {
            draw_line(&lines[i], text, 1.0f, 1.0f, lines[i].rgba & 0xFF000000u);
        }

        draw_line(&lines[i], text, 0.0f, 0.0f, lines[i].rgba);
    }
}

/* Runs the game's HUD slot update, for openrac_hud_edges. */
static void draw_hud(void) {
    func_0028E458__game();
}

/* Runs the HUD slots' update with the slots moved for "HUD: Edges". */
void func_0028E458(void) {
    openrac_hud_edges(OPENRAC_DATA(RAC2_ADDR(0x00255330u)), draw_hud);
}

/* What follows goes out to `side` (0 ends it), placed where the display list has got to. */
static void hud_side(int side, unsigned how) {
    rac2_anchor();
    openrac_frame_hud_side(side, how);
}

/* Starts sending what follows out to `side`, when there is one. */
static void side_marker(int side) {
    /* Side 0 means the HUD stays where the game puts it. */
    if (side != 0) {
        hud_side(side, 0);
    }
}

/* The side the widgets' draw is sending to, 0 outside it; the game thread only touches it. */
static int widgets_side;

/* Keep the Visibomb signal-loss tiles over the full picture, including its
 * widescreen sides. The normal picture placement resumes after these tiles. */
void func_L00_003A09F8(gaddr actor) {
    rac2_anchor();
    openrac_frame_wide(1);
    func_L00_003A09F8__game(actor);
    rac2_anchor();
    openrac_frame_wide(0);
}

/* The same for Smolg, whose program has its own copy of the tiles' draw. */
void func_L17_003A4740(gaddr actor) {
    rac2_anchor();
    openrac_frame_wide(1);
    func_L17_003A4740__game(actor);
    rac2_anchor();
    openrac_frame_wide(0);
}

/* Opens (`on` 1) or ends the part of the list where an arena's opening door is drawn. The game draws
 * a fill below a black one and, over the edge between them, a glow: one texture across its 4:3
 * screen (seen in game code: gfx_draw_screen_wipe). The fills already cover a wider picture. With
 * fix_wide_arena_glow on the glow does too; off, it ends at the 4:3 sides. */
static void arena_door_wide(int on) {
    static const unsigned char* wide_fix;

    /* The setting is looked up once and read each tick. */
    if (!wide_fix) {
        wide_fix = openrac_game_fix("fix_wide_arena_glow");
    }

    /* Off, the glow keeps the console's shape. */
    if (*wide_fix) {
        rac2_anchor();
        openrac_frame_wide(on);
    }
}

/* gfx_draw_screen_wipe: the door that opens Maktar's arena. */
void func_L02_004002E0(gaddr actor) {
    arena_door_wide(1);
    func_L02_004002E0__game(actor);
    arena_door_wide(0);
}

/* The same for Joba's arena. */
void func_L11_00445B30(gaddr actor) {
    arena_door_wide(1);
    func_L11_00445B30__game(actor);
    arena_door_wide(0);
}

/* Opens (`on` 1) or ends the part of the list where the sun's lens flare is drawn: 2D discs on the
 * line from the sun through the middle of the game's screen (seen in game code: DrawLensFlare). A
 * disc on the far side can land past the game's 4:3 picture. Unclipped, each keeps its place in the
 * picture and is cut at the target's sides, not at the picture's, whatever the HUD setting. */
static void flare_unclipped(int on) {
    rac2_anchor();
    openrac_frame_unclipped(on);
}

/* DrawLensFlare: the executable's flare, for the levels without a routine of their own. */
void func_002725E0(void) {
    flare_unclipped(1);
    func_002725E0__game();
    flare_unclipped(0);
}

/* DrawLevelLensFlare: the sun's flare of Aranos, Siberius and the Aranos prison. */
void func_L00_00382F28(gaddr sun) {
    flare_unclipped(1);
    func_L00_00382F28__game(sun);
    flare_unclipped(0);
}

/* The same for Barlow's sun. */
void func_L04_00422DA8(gaddr sun) {
    flare_unclipped(1);
    func_L04_00422DA8__game(sun);
    flare_unclipped(0);
}

/* The same for Tabora's sun. */
void func_L08_003F7A48(gaddr sun) {
    flare_unclipped(1);
    func_L08_003F7A48__game(sun);
    flare_unclipped(0);
}

/* Draws the HUD's widget tree `object` with what lies off the middle sent to its side, then the
 * mods' lines. */
void func_0034E4F8(gaddr object) {
    const int side = openrac_game_hud_side();

    widgets_side = side;
    side_marker(side);
    func_0034E4F8__game(object);

    /* The sides are ended only when one was started. */
    if (side != 0) {
        hud_side(0, 0);
    }

    widgets_side = 0;
    /* After the widgets, whose textures the fonts' would replace. */
    draw_mod_texts();
}

/*
 * The panel in the top middle, drawn among those widgets: its tip overlaps the health widget's, which
 * would make them one element, left of the middle. It is kept out of what the sides move.
 */
void func_0034AD10(gaddr panel) {
    const int side = widgets_side;

    /* The widgets' side is ended for the panel and started again after it. */
    if (side != 0) {
        hud_side(0, 0);
    }

    func_0034AD10__game(panel);
    side_marker(side);
}

/*
 * The ship levels draw a HUD of their own from a callback (func_0029B758), which is not the widgets
 * above: Feltzin, Hrugis and Gorn. The same sides move it.
 */
/* The side a ship level's HUD, or one like it, is stretched out to; 0 outside it. */
static int stretched_side;
/* Whether that HUD is a ship level's, with a panel of its own in the top middle (the time left). */
static int ship_panel;

/* The game's screen is 512 wide: a ship level's middle panel is on its middle, and the panel's line
 * of text starts in the quarter left of it. */
#define SCREEN_MIDDLE 256
#define PANEL_TEXT_LEFT 128

/* Ends the stretch for what stays in the middle. */
void rac2_hud_leave_stretch(void) {
    /* There is none outside such a HUD, or with "HUD: Edges" off. */
    if (stretched_side != 0) {
        hud_side(0, 0);
    }
}

/* Starts the stretch again after rac2_hud_leave_stretch. */
void rac2_hud_resume_stretch(void) {
    /* Only when there was one. */
    if (stretched_side != 0) {
        hud_side(stretched_side, OPENRAC_HUD_STRETCH);
    }
}

/* Whether text printed at `x` is the line in a ship level's middle panel. */
int rac2_hud_panel_text(int x) {
    return ship_panel && x >= PANEL_TEXT_LEFT && x < SCREEN_MIDDLE;
}

/*
 * A sprite scaled on each axis. The ship levels' timed challenges draw a panel in the top middle with
 * it, which touches the bars beside it: all of them became one element, and were torn apart. It is
 * kept out of the stretch.
 */
void func_00300A00(
    gaddr sprite, int colour, float x, float y, float width, float height, float turn
) {
    const int middle = ship_panel && x > SCREEN_MIDDLE - 16 && x < SCREEN_MIDDLE + 16;

    /* Only the middle panel leaves the stretch. */
    if (middle) {
        rac2_hud_leave_stretch();
    }

    func_00300A00__game(sprite, colour, x, y, width, height, turn);

    /* The rest of the HUD goes on in it. */
    if (middle) {
        rac2_hud_resume_stretch();
    }
}

/* The message box ("Got Raritanium!"), drawn inside such a HUD: its back is one wide quad, which was
 * stretched out past its frame. The box stays in the middle, whole. */
void func_00338F58(gaddr box) {
    const int side = stretched_side;

    rac2_hud_leave_stretch();
    /* Nothing the box draws starts the stretch again. */
    stretched_side = 0;
    func_00338F58__game(box);
    stretched_side = side;
    rac2_hud_resume_stretch();
}

/* The name is expanded first, so that a release's table (rac2_version.h) renames it before ## pastes. */
#define SHIP_HUD(name, panel) SHIP_HUD_(name, panel)
#define SHIP_HUD_(name, panel)                                                                     \
    int name(void) {                                                                               \
        const int side = openrac_game_hud_side();                                                  \
        if (side != 0) {                                                                           \
            hud_side(side, OPENRAC_HUD_STRETCH);                                                   \
        }                                                                                          \
        stretched_side = side;                                                                     \
        ship_panel = (panel);                                                                      \
        const int result = name##__game();                                                         \
        stretched_side = 0;                                                                        \
        ship_panel = 0;                                                                            \
        if (side != 0) {                                                                           \
            hud_side(0, 0);                                                                        \
        }                                                                                          \
        return result;                                                                             \
    }

SHIP_HUD(func_L05_0041DF58, 1)
SHIP_HUD(func_L10_00421790, 1)
SHIP_HUD(func_L15_0042E1B0, 1)
/* Giant Clank's fights draw theirs the same way: his panel and the enemy's go to the sides. */
SHIP_HUD(func_L22_003A5018, 0)
SHIP_HUD(func_L23_0041DA48, 0)

/*
 * The hoverbike races (Barlow, Joba): before the start, during the race and at the end; and the
 * crane on Endako, a callback of func_0029B7C0, whose camera's frame goes round the screen. With
 * OPENRAC_HUD_STRETCH what crosses the middle grows out to the sides with the rest.
 */

/* Takes the game function's own result type: the decomp's matched C may give one (rac2-decomp's
 * func_L04_00411298 is s32) where the assembly's is void. The cleanup restores the plain HUD after
 * the call, whichever it is. */
static inline void openrac_race_hud_end(const int* side) {
    /* The sides are ended only when one was started. */
    if (*side != 0) {
        hud_side(0, 0);
    }
}

/* Defines the race HUD callback `name`, with what crosses the middle stretched out to the sides. */
#define RACE_HUD(name)                                                                             \
    __typeof__(name##__game()) name(void) {                                                        \
        const int side __attribute__((cleanup(openrac_race_hud_end))) = openrac_game_hud_side();   \
        if (side != 0) {                                                                           \
            hud_side(side, OPENRAC_HUD_STRETCH);                                                   \
        }                                                                                          \
        return name##__game();                                                                     \
    }

RACE_HUD(func_L04_0040AD28)
RACE_HUD(func_L04_00417308)
RACE_HUD(func_L03_003C7018)

/* The results panel at a race's end is one framed window, as a menu is: stretched, its frames and
 * banners came apart. It stays in the middle, as on the PS2. */
__typeof__(func_L04_00411298__game()) func_L04_00411298(void) {
    return func_L04_00411298__game();
}

/* Tabora's own HUD while driving the Mining Vehicle, from a callback: its radar, and at the bottom
 * its health bar beside the distance to the raritanium. The two bars are drawn side by side and
 * meet right of the middle (283 of 512): with OPENRAC_HUD_SPLIT what lies left of that line goes left
 * as one block and the rest right, each out to its edge, whole (stretched, or each piece by the middle, the bars grew or came apart). */
#define TABORA_BARS_MEET 283

/* Ends Tabora's split, when one was started, as `side` leaves scope. */
static inline void openrac_tabora_hud_end(const int* side) {
    /* The sides are ended only when one was started. */
    if (*side != 0) {
        hud_side(0, 0);
    }
}

/* Draws Tabora's Mining Vehicle HUD, split at the bars' meeting point out to the two sides. */
int func_L08_0041D808(void) {
    const int side __attribute__((cleanup(openrac_tabora_hud_end))) = openrac_game_hud_side();

    /* Only with "HUD: Edges" on do the bars split out to the sides. */
    if (side != 0) {
        hud_side(side, OPENRAC_HUD_SPLIT(TABORA_BARS_MEET));
    }

    return func_L08_0041D808__game();
}

/* The meter Tabora and Grelbin draw at the bottom, from a callback: its parts go out to their side. */
SHIP_HUD(func_L08_003DB518, 0)

/* The meter func_00290010 shows for a while (the Thermanator's, on what it freezes or thaws), a
 * callback of func_0029B7C0: drawn right of the middle, it goes out to that side. */
SHIP_HUD(func_002900B8, 0)
