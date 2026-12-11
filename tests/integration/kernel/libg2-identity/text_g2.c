/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <cons32.h>
#include <cons32_g2.h>
#include <kernel.h>
#include <string.h>

#include "../libgfx/checkpoint.h"
#include "text.h"

/* identity_text, the LIBG2 twin (plan Task 8): each of text.h's frames as one draw list with TEXT
 * commands, submitted with the flip and published before its checkpoint. Each operation keeps
 * its own command, so a table drawn again (frames 4 and 5) is the same commands, whose places
 * are kept. */

#define OK(call) do { if ((call) != CONS32_DEVICE_OK) return __LINE__; } while (0)
#define FOREVER 0xffffffffu
#define ATLAS_LINES 8u

static Cons32G2Cmd background;
static Cons32G2Cmd commands[TEXT_OPS];
static Cons32G2List list;

/* The fields of the operation's command; its library words stay. */
static Cons32G2Cmd *command(const TextOp *op)
{
    Cons32G2Cmd *cmd = &commands[op->id];

    cmd->op = op->op == TEXT_CLIP ? CONS32_G2_OP_CLIP :
              op->op == TEXT_FILL ? CONS32_G2_OP_FILL :
                                    CONS32_G2_OP_TEXT;
    cmd->mode = op->mode;
    cmd->x = op->x;
    cmd->y = op->y;
    cmd->w = op->w;
    cmd->h = op->h;
    cmd->color = op->color;
    if (op->op == TEXT_TEXT) {
        cmd->source = (uint32_t)(text_glyphs + op->first);
        cmd->sx = op->w;
        cmd->sy = op->w;
    }
    return cmd;
}

static int32_t frame(const TextFrame *f, uint32_t checkpoint)
{
    Cons32G2Cmd *last = &background;
    uint32_t fence;

    background.op = CONS32_G2_OP_FILL;
    background.w = TEXT_PAGE_W;
    background.h = TEXT_PAGE_H;
    background.color = f->background;
    for (uint32_t i = 0; i < f->count; i++) {
        last->next = command(&f->ops[i]);
        last = last->next;
    }
    last->next = NULL;
    list.first = &background;
    OK(g2_submit(&list, CONS32_G2_FLIP, &fence));
    OK(g2_frame_wait(fence, CONS32_G2_PUBLISHED, FOREVER));
    (void)gfx_checkpoint(checkpoint);
    return 0;
}

static int32_t session(void)
{
    OK(g2_open(CONS32_G2_1024, 0));
    OK(g2_list_init(&list));
    OK(g2_palette_set(CONS32_G2_PALETTE_RASTER, 0, text_palette, 256u));
    OK(g2_text_atlas(ATLAS_LINES));
    for (uint32_t i = 0; i < TEXT_CHECKPOINTS; i++) {
        if (i + 1u == TEXT_CHECKPOINTS) {
            for (uint32_t row = 0; row < 16u; row++) {
                CONS32_FONT_RAM[TEXT_CHANGED * 16u + row] = text_changed_row(row);
            }
            OK(g2_font_reload());
        }
        int32_t result = frame(&text_frames[i], i + 1u);
        if (result != 0) {
            return result;
        }
    }
    OK(g2_close());
    return 0;
}

int32_t main(void)
{
    text_data();
    memset(commands, 0, sizeof(commands));
    int32_t result = session();
    if (result != 0) {
        Print("GFXID text_g2 stopped at line %d\n", result);
        return 1;
    }
    gfx_checkpoints_end();
    Print("GFXID text_g2 done\n");
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
