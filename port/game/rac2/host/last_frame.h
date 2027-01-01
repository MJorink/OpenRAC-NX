/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* World quads that sample the last finished frame (last_frame.c). */
#ifndef OPENRAC_RAC2_LAST_FRAME_H
#define OPENRAC_RAC2_LAST_FRAME_H

#include "game/common/lib/world_quad.h"

/* Draws `quad` when its texture is the last finished frame. 0: it is another texture's. */
int rac2_last_frame_quad(openrac_world_quad* quad);

/* A frame begins: what was kept until now is the last one. */
void rac2_last_frame_begin(void);

/* Something of the frame is drawn, maybe its last: keeps the picture so far for the next frame's
 * quads when this one drew any. */
void rac2_last_frame_drawn(void);

#endif
