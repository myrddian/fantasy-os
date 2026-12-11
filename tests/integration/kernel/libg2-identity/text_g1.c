/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <cons32.h>
#include <cons32_gfx.h>
#include <kernel.h>

#include "../libgfx/checkpoint.h"
#include "text.h"

/* identity_text, the LIBGFX twin (plan Task 8): text.h's frames with gfx_text, gfx_fill and
 * gfx_clip in a buffered 1024 session, presented before each checkpoint. */

#define OK(call) do { if ((call) != CONS32_DEVICE_OK) return __LINE__; } while (0)

static int32_t draw(const TextOp *op)
{
    OK(gfx_blit_mode(op->mode));
    if (op->op == TEXT_CLIP) {
        OK(gfx_clip(op->x, op->y, (uint32_t)op->w, (uint32_t)op->h));
    } else if (op->op == TEXT_FILL) {
        OK(gfx_fill(op->x, op->y, (uint32_t)op->w, (uint32_t)op->h, op->color));
    } else {
        uint32_t bg = (op->color & TEXT_OPAQUE) != 0 ? (op->color >> 8) & 255u :
                                                       CONS32_GFX_TRANSPARENT;
        OK(gfx_text(op->x, op->y, text_glyphs + op->first, (uint32_t)op->w, op->color & 255u,
                    bg));
    }
    return 0;
}

static int32_t frame(const TextFrame *f, uint32_t checkpoint)
{
    OK(gfx_blit_mode(CONS32_GFX_REPLACE));
    OK(gfx_fill(0, 0, TEXT_PAGE_W, TEXT_PAGE_H, f->background));
    for (uint32_t i = 0; i < f->count; i++) {
        int32_t result = draw(&f->ops[i]);
        if (result != 0) {
            return result;
        }
    }
    OK(gfx_present(NULL));
    (void)gfx_checkpoint(checkpoint);
    return 0;
}

static int32_t session(void)
{
    OK(gfx_open(CONS32_GFX_BUFFERED_1024, 0));
    for (uint32_t i = 0; i < 256u; i++) {
        OK(gfx_palette_set(i, text_palette[i]));
    }
    for (uint32_t i = 0; i < TEXT_CHECKPOINTS; i++) {
        if (i + 1u == TEXT_CHECKPOINTS) {
            for (uint32_t row = 0; row < 16u; row++) {
                CONS32_FONT_RAM[TEXT_CHANGED * 16u + row] = text_changed_row(row);
            }
            OK(gfx_font_reload());
        }
        int32_t result = frame(&text_frames[i], i + 1u);
        if (result != 0) {
            return result;
        }
    }
    OK(gfx_close());
    return 0;
}

int32_t main(void)
{
    text_data();
    int32_t result = session();
    if (result != 0) {
        Print("GFXID text_g1 stopped at line %d\n", result);
        return 1;
    }
    gfx_checkpoints_end();
    Print("GFXID text_g1 done\n");
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
