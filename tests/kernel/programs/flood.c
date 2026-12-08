/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <kernel.h>
#include <stdint.h>

#include "cons32.h"

/* FLOOD, for the GUI's text pane tests and make bench-gui (GUI plan G2 Task 2, Review Focus 1):
 * it prints numbered lines, 1, 2, 3 and so on, in attribute 01, blue on black. The Workstation
 * theme maps both of those colours to white, so its lines also show the pane's contrast rule.
 *
 * FLOOD [FRAMES] prints as fast as it can for FRAMES frames, 300 by default, timed with TimeMs as
 * FRAMES * 50 / 3 ms (60 frames a second). FLOOD FRAMES 1 prints one line a frame instead, waiting
 * for each frame with WaitFrame. It sets attribute 07 back and exits 0 after its last line. */

#define FLOOD_ATTR 0x01u
#define FLOOD_PLAIN 0x07u
#define FLOOD_FRAMES 300u

/* A decimal argument, or fallback when it is missing or not all digits. */
static uint32_t decimal(char *text, uint32_t fallback)
{
    uint32_t n = 0;

    if (text == NULL || *text == '\0') {
        return fallback;
    }
    for (; *text != '\0'; text++) {
        if (*text < '0' || *text > '9') {
            return fallback;
        }
        n = n * 10u + (uint32_t)(*text - '0');
    }
    return n;
}

static void flood(uint32_t frames)
{
    uint32_t start = TimeMs();
    uint32_t span = frames * 50u / 3u;
    uint32_t n = 0;

    while (TimeMs() - start < span) {
        cons32_print("%u\n", ++n);
    }
}

static void paced(uint32_t frames)
{
    uint32_t n;

    for (n = 1; n <= frames; n++) {
        WaitFrame();
        cons32_print("%u\n", n);
    }
}

int main(void)
{
    int32_t argc = 0;
    char **argv = TaskArgv(&argc);
    uint32_t frames = decimal(argc > 1 ? argv[1] : NULL, FLOOD_FRAMES);

    cons32_set_attr(FLOOD_ATTR);
    if (argc > 2 && decimal(argv[2], 0) == 1u) {
        paced(frames);
    } else {
        flood(frames);
    }
    cons32_set_attr(FLOOD_PLAIN);
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
