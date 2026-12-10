/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <kernel.h>
#include <stddef.h>
#include <stdint.h>

#include "cons32.h"

/* V2CLAIM, for tests/integration/kernel/graphics_claim_v2.sh: the kernel's graphics claim, its
 * lending and the hold key on a Graphics V2 machine (peripherals v14), without a LIBGFX session.
 * Each claim writes GFX_CONTROL 2, ONCE with STOP clear, so a later reading of 1 shows that a
 * GRAPHICS_RELEASE ran (§Stopping). With no argument the program takes the claim and exits, and
 * its end releases the screen. With "lend" it lends the screen to a thread that borrows and
 * exits, then to one that the test holds with Ctrl+Alt+F12, which on V2 ends it with the
 * no-space flag (spec/abi/kernel-v8.md#graphics-v2-machines-interim). Each step prints one line.
 */

#define GFX_CONTROL ((__device uint32_t *)0xF005C304u)
#define GFX_ONCE 2u
#define EVENT_TYPE(e) ((uint32_t)(e) >> 24)
#define LENT 1u
#define RETURNED 3u
#define NO_SPACE 0x10000u

static int32_t console;

static void returner(void)
{
    TaskExit(GraphicsAcquire() == 0 ? 5 : 90);
}

static void spinner(void)
{
    if (GraphicsAcquire() != 0) {
        TaskExit(90);
    }
    for (;;) {
        TaskSleep(10);
    }
}

/* The next type-9 event. Key events, such as the hold key's Ctrl and Alt, are skipped. */
static uint32_t graphics_event(void)
{
    for (;;) {
        int32_t e = GetEvent();

        if (e < 0 || EVENT_TYPE(e) == CONS32_EVENT_GRAPHICS) {
            return (uint32_t)e;
        }
    }
}

static uint32_t event_word(uint32_t subtype, int32_t task)
{
    return ((uint32_t)CONS32_EVENT_GRAPHICS << 24) | ((uint32_t)task << 8) | subtype;
}

/* A borrower thread on the program's second console, and the lent event. */
static int32_t spawn(void (*fn)(void), const char *name)
{
    int32_t child;

    ConChildren(console);
    child = TaskSpawnFn(fn, name, TASK_BACKGROUND, 0);
    ConChildren(0);
    cons32_print("V2CLAIM lent %d\n", graphics_event() == event_word(LENT, child));
    return child;
}

static void lend(void)
{
    int32_t child;

    cons32_print("V2CLAIM lend %d\n", GraphicsLend(1));
    console = ConCreate(0, 0);
    child = spawn(&returner, "returner");
    cons32_print("V2CLAIM returned %d\n", graphics_event() == event_word(RETURNED, child));
    cons32_print("V2CLAIM child %d control %u\n", TaskWait(child), *GFX_CONTROL);
    *GFX_CONTROL = GFX_ONCE;
    child = spawn(&spinner, "spinner");
    cons32_print("V2CLAIM waiting\n");
    cons32_print("V2CLAIM held %d\n",
                 graphics_event() == event_word(RETURNED | NO_SPACE, child));
    cons32_print("V2CLAIM resume %d control %u\n", GraphicsResume(child), *GFX_CONTROL);
    cons32_print("V2CLAIM ended %d\n", TaskWait(child));
}

int main(int argc, char **argv)
{
    int32_t claimed = GraphicsAcquire();

    *GFX_CONTROL = GFX_ONCE;
    cons32_print("V2CLAIM claim %d control %u\n", claimed, *GFX_CONTROL);
    if (argc > 1 && argv[1][0] == 'l') {
        lend();
    }
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
