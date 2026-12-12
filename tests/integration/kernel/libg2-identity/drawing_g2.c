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
#include "drawing.h"

/* identity_drawing, the LIBG2 twin (plan ruling N4): each of drawing.h's frames as one draw
 * list, submitted with the flip and published before its checkpoint. Each raster mode is a child
 * task, the program run again with the mode's index: until kernel ABI v9 the claim stays the
 * task's after g2_close, so one task opens once (spec/abi/libg2-v1.md#before-kernel-abi-v9). */

#define OK(call) do { if ((call) != CONS32_DEVICE_OK) return __LINE__; } while (0)
#define FOREVER 0xffffffffu
#define PROGRAM "/BIN/TST/GFXID2"
#define MAX_COMMANDS 24u

typedef struct {
    int32_t width, height;
    uint32_t sprite, bits;
} Page;

static Cons32G2Cmd commands[MAX_COMMANDS];
static Cons32G2List list;

static void command(Cons32G2Cmd *cmd, const TwinOp *op, const Page *page)
{
    memset(cmd, 0, sizeof(*cmd));
    cmd->op = op->op;
    cmd->mode = op->mode;
    cmd->x = op->x;
    cmd->y = op->y;
    cmd->w = (int16_t)(op->op == TWIN_LINE ? op->w : twin_size(op->w, page->width));
    cmd->h = (int16_t)(op->op == TWIN_LINE ? op->h : twin_size(op->h, page->height));
    cmd->color = op->color;
    cmd->source = op->source == TWIN_SPRITE ? page->sprite :
                  op->source == TWIN_BITS   ? page->bits :
                                              0u;
    cmd->sx = op->sx;
    cmd->sy = op->sy;
}

static int32_t frame(const TwinFrame *f, const Page *page, uint32_t checkpoint)
{
    TwinOp background = {TWIN_FILL, 0, 0, 0, 0, TWIN_PAGE, TWIN_PAGE, f->background, 0, 0};
    uint32_t fence;

    if (f->count + 1u > MAX_COMMANDS) {
        return __LINE__;
    }
    command(&commands[0], &background, page);
    for (uint32_t i = 0; i < f->count; i++) {
        command(&commands[i + 1u], &f->ops[i], page);
        commands[i].next = &commands[i + 1u];
    }
    list.first = &commands[0];
    OK(g2_submit(&list, CONS32_G2_FLIP, &fence));
    OK(g2_frame_wait(fence, CONS32_G2_PUBLISHED, FOREVER));
    (void)gfx_checkpoint(checkpoint);
    return 0;
}

static int32_t asset(const uint8_t *bytes, uint32_t length, uint32_t width, uint32_t height,
                     uint32_t format, uint32_t *handle)
{
    uint32_t stride = format == CONS32_G2_1BPP ? width / 8u : width;
    uint32_t done;

    OK(g2_asset_alloc(length, 0, handle));
    OK(g2_asset_upload(*handle, 0, bytes, length, &done));
    OK(g2_asset_surface(*handle, width, height, stride, format));
    return 0;
}

static int32_t resources(Page *page)
{
    int32_t result;

    OK(g2_list_init(&list));
    OK(g2_palette_set(CONS32_G2_PALETTE_RASTER, 0, twin_palette, 256u));
    result = asset(twin_sprite, sizeof(twin_sprite), TWIN_SPRITE_W, TWIN_SPRITE_H, CONS32_G2_8BPP,
                   &page->sprite);
    if (result == 0) {
        result = asset(twin_bits, sizeof(twin_bits), TWIN_BITS_W, TWIN_BITS_H, CONS32_G2_1BPP,
                       &page->bits);
    }
    return result;
}

static int32_t session(uint32_t index)
{
    Page page = {index == 0 ? 1024 : 640, index == 0 ? 768 : 480, 0, 0};
    int32_t result;

    OK(g2_open(index == 0 ? CONS32_G2_1024 : CONS32_G2_640, 0));
    result = resources(&page);
    for (uint32_t i = 0; result == 0 && i < TWIN_CHECKPOINTS; i++) {
        result = frame(&twin_frames[i], &page, index * TWIN_CHECKPOINTS + i + 1u);
    }
    if (result == 0 && g2_close() != CONS32_DEVICE_OK) {
        result = __LINE__;
    }
    return result;
}

int32_t main(int argc, char **argv)
{
    static const char *const modes[2] = {"0", "1"};

    if (argc > 1) {
        uint32_t index = argv[1][0] == '1' ? 1u : 0u;
        int32_t result;
        twin_data();
        result = session(index);
        if (result != 0) {
            Print("GFXID drawing_g2 stopped at line %d in mode %u\n", result, index);
            return 1;
        }
        return 0;
    }
    for (uint32_t index = 0; index < 2u; index++) {
        int32_t child = TaskRunWith(PROGRAM, modes[index], TASK_INTERACTIVE, 0);
        if (child < 0 || TaskWait(child) != 0) {
            Print("GFXID drawing_g2: mode %u failed\n", index);
            return 1;
        }
    }
    gfx_checkpoints_end();
    Print("GFXID drawing_g2 done\n");
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
