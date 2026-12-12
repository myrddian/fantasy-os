/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "../internal.h"
#include "../atlas.h"

/* The debug build, build/libg2-debug.o, LIBG2D.O (spec/abi/libg2-v1.md#release-and-debug-builds,
 * owner decision 2026-12-12): every command that is not hidden is checked before anything is
 * written, and a list that breaks a rule is INVALID with nothing committed
 * (spec/abi/libg2-v1.md#the-draw-list, "What a command may hold"); the node walk runs first, so
 * a cyclic list costs no emits. Only build/libg2-debug.o and build/libg2-core-debug.o link this
 * file. Every check reads the command and the session's own state, never the device. */

#define LOGIC_MASK 3u
#define LINE_MIN (-16384)
#define LINE_MAX 16383
#define COLOR_MAX 255u
#define EXPAND_COLOR_BITS 0x1FFFFu

const bool g2_debug = true;

/* CONS32_G2_FRONT for an 8 bpp source, else a live asset with a surface of `format`. */
static bool source_valid(uint32_t source, uint32_t format)
{
    if (source == CONS32_G2_FRONT && format == CONS32_G2_8BPP) {
        return true;
    }
    const G2Asset *asset = g2_asset_entry(source);
    return asset != NULL && asset->format == format;
}

static bool in_line_range(int32_t value)
{
    return value >= LINE_MIN && value <= LINE_MAX;
}

static bool line_valid(const Cons32G2Cmd *cmd)
{
    return in_line_range(cmd->x) && in_line_range(cmd->y) && in_line_range(cmd->w) &&
           in_line_range(cmd->h) && cmd->color <= COLOR_MAX;
}

/* A capacity of 1 to 128 glyphs, a count of 0 to the capacity, an EXPAND's colour. The bytes are
 * checked in both builds, when the text is emitted. */
static bool text_valid(const Cons32G2Cmd *cmd)
{
    return cmd->sy >= 1 && cmd->sy <= (int16_t)G2_TEXT_CAPACITY && cmd->sx >= 0 &&
           cmd->sx <= cmd->sy && (cmd->color & ~EXPAND_COLOR_BITS) == 0;
}

Cons32DeviceStatus g2_cmd_check(const Cons32G2Cmd *cmd)
{
    bool sized = cmd->op != CONS32_G2_OP_LINE; /* a line's w and h are its end point */
    bool valid;

    if ((cmd->mode & ~LOGIC_MASK) != 0 || cmd->reserved != 0 ||
        (sized && (cmd->w < 0 || cmd->h < 0))) {
        return CONS32_DEVICE_INVALID;
    }
    switch (cmd->op) {
    case CONS32_G2_OP_CLIP:
        valid = true;
        break;
    case CONS32_G2_OP_TEXT:
        valid = text_valid(cmd);
        break;
    case CONS32_G2_OP_FILL:
        valid = cmd->color <= COLOR_MAX;
        break;
    case CONS32_G2_OP_COPY:
        valid = source_valid(cmd->source, CONS32_G2_8BPP);
        break;
    case CONS32_G2_OP_KEY:
        valid = source_valid(cmd->source, CONS32_G2_8BPP) && cmd->color <= COLOR_MAX;
        break;
    case CONS32_G2_OP_EXPAND:
        valid = source_valid(cmd->source, CONS32_G2_1BPP) &&
                (cmd->color & ~EXPAND_COLOR_BITS) == 0;
        break;
    case CONS32_G2_OP_LINE:
        valid = line_valid(cmd);
        break;
    default:
        valid = false;
        break;
    }
    return valid ? CONS32_DEVICE_OK : CONS32_DEVICE_INVALID;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
