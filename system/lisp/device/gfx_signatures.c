/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

#define GFX(name, fn, action, input, output) \
    DEV_ROW("GFX-" name, gfx_##fn, DEVICE_GFX, action, input, output)
#define PURE(name, fn, action, input, output) \
    DEV_ROW("GFX-" name, gfx_##fn, DEVICE_PURE, action, input, output)

const DeviceSignature lisp_device_gfx[] = {
    GFX("OPEN", open_begin, DEVICE_GFX_OPEN, "uu", ""),
    GFX("CLOSE", close_begin, DEVICE_GFX_CLOSE, "", ""),
    GFX("REVEAL", reveal, DEVICE_CALL, "", ""),
    GFX("PRESENT", present_begin, DEVICE_GFX_JOB, "", "u"),
    GFX("WAIT-FRAME", wait_frame_begin, DEVICE_GFX_JOB, "", "u"),
    GFX("CLIP", clip, DEVICE_CALL, "iiuu", ""),
    GFX("PIXEL", pixel, DEVICE_CALL, "iiu", ""),
    GFX("HLINE", fill_begin, DEVICE_GFX_JOB, "iiu1u", ""),
    GFX("VLINE", fill_begin, DEVICE_GFX_JOB, "ii1uu", ""),
    GFX("LINE", line_begin, DEVICE_GFX_JOB, "iiiiu", ""),
    GFX("RECT", rect_begin, DEVICE_GFX_JOB, "iiuuu", ""),
    GFX("FILL", fill_begin, DEVICE_GFX_JOB, "iiuuu", ""),
    GFX("PALETTE-SET", palette_set, DEVICE_CALL, "uu", ""),
    GFX("PALETTE-GET", palette_get, DEVICE_CALL, "u", "u"),
    GFX("BITMAP-ALLOC", bitmap_alloc, DEVICE_CALL, "uu", "m"),
    DEV_RETIRE("GFX-BITMAP-FREE", gfx_bitmap_free, DEVICE_GFX, m),
    GFX("BITMAP-UPLOAD", bitmap_upload_begin, DEVICE_GFX_JOB, "mXu", ""),
    GFX("BLIT", blit_begin, DEVICE_GFX_JOB, "L0", ""),
    GFX("BLIT-KEY", blit_begin, DEVICE_GFX_JOB, "L1", ""),
    GFX("TEXT", text_begin, DEVICE_GFX_JOB, "iiXuu", ""),
    GFX("FONT-RELOAD", font_reload, DEVICE_CALL, "", ""),
    GFX("DAMAGE-ADD", damage_add, DEVICE_CALL, "R", ""),
    GFX("DAMAGE-READ", damage_read, DEVICE_DAMAGE, "o", "uu"),
    GFX("DAMAGE-ACK", damage_ack, DEVICE_CALL, "u", ""),
    GFX("TILE-UPLOAD", tile_upload, DEVICE_CALL, "uB", ""),
    GFX("MAP-UPLOAD", map_upload, DEVICE_CALL, "uuB", ""),
    GFX("SCENE-PALETTE-SET", scene_palette_set, DEVICE_CALL, "uu", ""),
    GFX("SCENE-PALETTE-GET", scene_palette_get, DEVICE_CALL, "u", "u"),
    GFX("SCENE-SIZE", scene_size, DEVICE_CALL, "uuu", ""),
    GFX("SCENE-BACKGROUND", scene_background, DEVICE_CALL, "ub", ""),
    GFX("SCENE-SPRITE", scene_sprite, DEVICE_CALL, "uS", ""),
    GFX("SPRITES-DISABLE", sprites_disable, DEVICE_CALL, "uu", ""),
    GFX("SCENE-COMPOSE", scene_compose, DEVICE_CALL, "G", ""),
    GFX("SCENE-SUBMIT", scene_submit, DEVICE_CALL, "", "u"),
    GFX("SCENE-POLL", scene_poll, DEVICE_POLL, "u", ""),
    GFX("SCENE-WAIT", scene_poll, DEVICE_GFX_FENCE, "u", ""),
    GFX("COPPER-BEGIN", copper_begin, DEVICE_CALL, "u", ""),
    GFX("COPPER-MOVE", copper_move, DEVICE_CALL, "uuu", ""),
    GFX("COPPER-COMMIT", copper_commit_begin, DEVICE_GFX_JOB, "", "u"),
    GFX("COPPER-DISABLE", copper_off_begin, DEVICE_GFX_JOB, "u", "u"),
    PURE("SIN", sin, DEVICE_VALUE, "f", "f"),
    PURE("COS", cos, DEVICE_VALUE, "f", "f"),
    PURE("FIXED-MUL", fixed_mul, DEVICE_CALL, "ff", "f"),
    PURE("MATRIX-MUL", matrix_mul, DEVICE_CALL, "MM", "ffff"),
    PURE("SPRITE-BOX", sprite_box, DEVICE_CALL, "Muuii", "iiuu"),
    {0}
};

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
