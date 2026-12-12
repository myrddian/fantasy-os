/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

/* Linked into build/libgfx-core.o only, never into /SYS/LIB/LIBGFX.O. The loader exports
 * functions and no data, so the core probe cannot reach gfx_state itself. This takes the
 * kernel's graphics claim and stands in for the V2 session that gfx_open will make: the frame
 * calls need an open hardware session of the caller's, bound to the V2 driver. */
int32_t gfx2_stub_session(void)
{
    int32_t claim = GraphicsAcquire();

    if (claim != 0) {
        return claim;
    }
    gfx_state.owner = TaskId();
    gfx_state.driver = CONS32_GFX_DRIVER_V2;
    /* A buffered session, whose flush with the flip commits an empty batch, on the display as
     * the probe finds it. */
    gfx_state.route = CONS32_BUFFER_1024;
    gfx_state.raster = *CONS32_VIDEO_RASTER;
    gfx_state.mode = *CONS32_MODE;
    gfx_state.opened = true;
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
