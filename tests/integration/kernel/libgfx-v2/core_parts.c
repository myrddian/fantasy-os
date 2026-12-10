/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "core.h"

#define FILL_OPCODE 0x35000000u
#define RASTER_BACK_SURFACE 0x80001003u /* VALID, role 1, VRAM, 8 bpp */
#define OWNER_TRANSFER 192u
#define SCENE_TRANSFER 166u
#define WAIT_LIMIT 600u

/* The claim and the stand-in session, then the raster back page as surface slot 1. */
int32_t core_begin(void)
{
    uint32_t raster[16] = {0, (768u << 16) | 1024u, 1024u, RASTER_BACK_SURFACE};

    CHECK(gfx2_stub_session() == 0);
    gfx2_slot_write(1, raster);
    CHECK(SLOT(1)[3] == RASTER_BACK_SURFACE && SLOT(1)[1] == 0x03000400u);
    return 0;
}

static uint32_t first_word(uint32_t part)
{
    return part == GFX2_PART_SCENE ? 513u : 1u;
}

void core_empty(uint32_t part)
{
    LIST[first_word(part)] = part == GFX2_PART_SCENE ? JUMP_1023 : JUMP_512;
}

/* The part becomes one FILL of 8 pixels at (x, 0) of the raster back page. */
void core_fill(uint32_t part, uint32_t x, uint32_t color, uint32_t mode)
{
    uint32_t slot = part == GFX2_PART_SCENE ? SCENE_TRANSFER : OWNER_TRANSFER;
    uint32_t transfer[16] = {0, 1, 0, 0, 0, 0, 0, 0, 0};
    uint32_t first = first_word(part);

    transfer[3] = x;
    transfer[6] = (1u << 16) | 8u;
    transfer[7] = color;
    transfer[8] = mode;
    gfx2_slot_write(slot, transfer);
    LIST[first + 1u] = part == GFX2_PART_SCENE ? JUMP_1023 : JUMP_512;
    LIST[first] = FILL_OPCODE | slot;
}

/* Runs the PENDING span once the copy window has ended. */
int32_t core_settle(void)
{
    int32_t status = gfx2_commit_settle();

    for (uint32_t i = 0; status == CONS32_DEVICE_PENDING && i < 100000u; i++) {
        TaskYield();
        status = gfx2_commit_settle();
    }
    return status == CONS32_DEVICE_OK ? 0 : __LINE__;
}

int32_t core_started(uint32_t stamp)
{
    for (uint32_t i = 0; i < WAIT_LIMIT; i++) {
        if (gfx2_started(stamp)) {
            return 0;
        }
        WaitFrame();
    }
    return __LINE__;
}

void core_frames(uint32_t count)
{
    for (uint32_t i = 0; i < count; i++) {
        WaitFrame();
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
