/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef COPBLIT_V2_H
#define COPBLIT_V2_H

/* COPBLIT2, the copper-blitter demo on LIBG2 (V2 library plan Task 16). The V1 demo
 * (system/graphics/copblit.c) is unchanged and stays on LIBGFX; this one shares its logo, mesh
 * and display Copper list. The logo, a scene layer on V1, is a bitmap asset here, copied by the
 * draw list with its colour 0 keyed out; its wobble, the scene Copper's BG0 scroll of each logo
 * row on V1, is region 1's scroll once a frame. The octahedron's faces, which V1
 * fills with Blitter bands, are drawn as its twelve edges, since a draw command costs about
 * 8,000 CPU edges and a frame has 266,666. */

#include "../copblit.h"

#include <cons32_g2.h>

#define LOGO_INDEX 5u /* logo colours 1 to 3 are raster indices 5 to 7 */
#define DEMO_EDGES 12u

/* copblit_v2_draw.c: the stage, drawn into both raster pages by the first two frames, and each
 * frame's list: the object's box cleared, the logo keyed in and the edges. */
Cons32DeviceStatus demo2_logo_asset(uint32_t *asset);
void demo2_stage_list(Cons32G2List *list, uint32_t logo);
void demo2_frame_list(Cons32G2List *list, uint32_t logo, uint32_t frame);

/* copblit_v2_copper.c: the display Copper list, committed; the logo's sway for frame `frame`. */
Cons32DeviceStatus demo2_copper(void);
Cons32DeviceStatus demo2_wobble(uint32_t frame);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
