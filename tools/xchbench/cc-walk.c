/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

/* The loader's walk (compiler/elf_text.c) as C, for cons32cc to compile: COUNT short
 * instructions of zero text and the int16 form table with forms[0] = 0x100, as walk-today.s32.
 * The bench builds it with COUNT 20 and 220 and times each image to its halt. */
#include <stdint.h>

static const int16_t forms[256] = {[0] = 0x100};
static uint8_t text[2 * 220];

static const uint8_t *walk(const uint8_t *p, const uint8_t *end)
{
    while (p < end && (int32_t)p[1] < forms[p[0]]) {
        p += 2;
    }
    return p;
}

int _start(void)
{
    return walk(text, text + 2 * COUNT) == text + 2 * COUNT;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
