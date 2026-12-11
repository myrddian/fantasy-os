/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_TEST_LIBGFX_IDENTITY_H
#define CONS32_TEST_LIBGFX_IDENTITY_H

#include <cons32.h>
#include <cons32_gfx.h>
#include <kernel.h>

#include "../libgfx/checkpoint.h"

/* What the identity programs of Graphics V2 Stage 7, Task 5 share. The calls are the same on a
 * V1 and a V2 machine, and cons32-gfxdiff compares the composed frames at each checkpoint. What
 * only the V2 device has is read under the V2 driver alone, at addresses written out here. */

#define OK(call) do { if ((call) != CONS32_DEVICE_OK) return __LINE__; } while (0)
#define IS(call, status) do { if ((call) != (status)) return __LINE__; } while (0)
#define CHECK(value) do { if (!(value)) return __LINE__; } while (0)

#define V2_COMMIT_SEQ ((const __device uint32_t *)0xF005C310u)
#define V2_FRAME_STARTED ((const __device uint32_t *)0xF005C320u)
#define V2_UPLOAD_REFUSALS ((const __device uint32_t *)0xF005C334u)

static int32_t v2_driver(void)
{
    Cons32GfxCaps caps;

    return gfx_caps(&caps) == CONS32_DEVICE_OK && caps.driver == CONS32_GFX_DRIVER_V2;
}

/* Every index gets its own colour, so the result of a logic mode is told from both operands. */
static int32_t identity_palette(void)
{
    for (uint32_t i = 0; i < 256u; i++) {
        OK(gfx_palette_set(i, ((i * 0x030507u) ^ 0x204060u) & 0xFFFFFFu));
    }
    return 0;
}

/* A present and checkpoint n. Every checkpoint follows a present: a direct session's drawing
 * shows at a flush point under the V2 driver (LIBGFX v3 ruling G3). */
static int32_t identity_show(uint32_t n)
{
    OK(gfx_present(NULL));
    (void)gfx_checkpoint(n);
    return 0;
}

/* Runs the tests in turn and reports the first that stops, with its line. */
static int32_t identity_run(const char *name, int32_t (*const *tests)(void), uint32_t count)
{
    for (uint32_t i = 0; i < count; i++) {
        int32_t result = tests[i]();
        if (result != 0) {
            Print("GFXID %s test %u stopped at line %d\n", name, i, result);
            return 1;
        }
    }
    gfx_checkpoints_end();
    Print("GFXID %s done\n", name);
    return 0;
}

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
