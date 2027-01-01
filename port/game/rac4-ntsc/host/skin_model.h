/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * A multiplayer skin in 3D on a menu's page, as EDIT PROFILE shows one, for the port's own pages in
 * level 0. */
#ifndef OPENRAC_RAC4_SKIN_MODEL_H
#define OPENRAC_RAC4_SKIN_MODEL_H

/* The skins one page can show at once. */
#define RAC4_SKIN_MODELS 4

/* Draws a skin into the 2D picture here: over all that was drawn before, under all that comes after.
 * Call it in every frame that shows it, between the panel's art and its text.
 *
 * `slot`, 0 to 3, says which of the page's models it is. A slot's skin and team may change at any
 * frame; more than one slot's skin changing in one frame shows the later ones a frame late.
 * `skin` is the disc's number (func_00460BD8 has 0 to 19, 0 is Ratchet), `team` the colour's.
 * `area` is left, top, right, bottom in the game's 512 x 416 screen, which is the 4:3 picture in the
 * middle of a wider one: it may reach past 0 and 512 there. The whole figure is fitted into it.
 * Returns 0 if the page needs a stand-in for the model. */
int rac4_skin_draw(int slot, int skin, int team, const float area[4]);

/* Lets the models go. Call it when the pages close. */
void rac4_skin_close(void);

/* The same as level 0 asks for another level, and none is drawn until its program is read. The pages
 * may stay up through the loading, but the change begins the pool of the models' joints anew, and the
 * loading screen, which throws the window's models away, would look for theirs in it for good. */
void rac4_skin_leave(void);

#endif
