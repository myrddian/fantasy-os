/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "probe.h"

/* v2_library_on_v1: on a V1 machine the open fails before it claims or writes anything. */

#define SIBLING_CLAIMED 17

/* Another task of the program: its claim succeeds only when the probe holds none. */
static void sibling(void)
{
    TaskExit(GraphicsAcquire() == 0 ? SIBLING_CLAIMED : 1);
}

int32_t probe_v1(void)
{
    uint32_t before[DISPLAY_WORDS];
    Cons32G2Caps caps;

    probe_display_read(before);
    CHECK(g2_open(CONS32_G2_1024, 0) == CONS32_DEVICE_FAULT_UNAVAILABLE);
    CHECK(g2_open(CONS32_G2_640, CONS32_G2_TEXT_OVERLAY) == CONS32_DEVICE_FAULT_UNAVAILABLE);
    CHECK(probe_display_is(before) == 0);

    int32_t task = TaskSpawnFn(sibling, "g2-sibling", TASK_INTERACTIVE, 0);
    CHECK(task > 0 && TaskWait(task) == SIBLING_CLAIMED);

    CHECK(g2_caps(&caps) == CONS32_DEVICE_INVALID);
    CHECK(g2_close() == CONS32_DEVICE_INVALID);
    CHECK(probe_display_is(before) == 0);
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
