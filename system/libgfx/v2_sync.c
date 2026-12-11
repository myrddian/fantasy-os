/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

/* A direct session's page sync (spec/abi/libgfx-v3-frames.md#building-the-owner-part, ruling
 * F6): the device cannot write a visible page, so the session draws the back page, flips at
 * each flush, and begins its next owner part by copying what the new front page has that the
 * back page lacks. */

typedef struct {
    GfxBox drawn; /* what the batch, and frames since the last flip, drew on the raster */
    GfxBox sync; /* what the front page holds that the back page lacks */
} DirectPages;

static DirectPages pages;

void gfx2_sync_reset(void)
{
    GfxBox none = {0, 0, 0, 0};

    /* The two pages hold unrelated pictures when a direct session opens, so its first frame
     * copies the whole front page: one logical raster from then on (ruling G3). */
    pages.drawn = none;
    pages.sync = gfx_state.route == 0 ? gfx_box(0, 0, gfx_state.width, gfx_state.height) : none;
}

void gfx2_sync_drawn(const GfxBox *box)
{
    GfxBox *drawn = &pages.drawn;

    if (gfx_empty(drawn)) {
        *drawn = *box;
        return;
    }
    drawn->left = box->left < drawn->left ? box->left : drawn->left;
    drawn->top = box->top < drawn->top ? box->top : drawn->top;
    drawn->right = box->right > drawn->right ? box->right : drawn->right;
    drawn->bottom = box->bottom > drawn->bottom ? box->bottom : drawn->bottom;
}

bool gfx2_sync_pending(GfxBox *box)
{
    *box = pages.sync;
    return gfx_state.route == 0 && !gfx_empty(box);
}

/* A committed part has applied the pending copy. A frame that flips leaves its drawing on the
 * new front page only. One that does not (ruling F8) keeps drawing the same back page, so its
 * boxes stay for the frame that does flip. */
void gfx2_sync_flushed(bool flipped)
{
    GfxBox none = {0, 0, 0, 0};

    pages.sync = none;
    if (flipped) {
        pages.sync = pages.drawn;
        pages.drawn = none;
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
