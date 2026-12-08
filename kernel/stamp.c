/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "fs.h"

/* The disk change counter (spec/disk/fat-v2.md#change-stamps), the word at byte 32 of the boot
 * block. A mount keeps a copy of the boot block, and each stamp writes the copy back whole with
 * the new counter, so the boot block's other bytes, the reserved ones included, stay as the
 * medium had them. A call checks stamp_left before its first write, so a stamp taken as its last
 * step cannot fail for want of one. */

#define COUNTER_WORD 8u
#define COUNTER_LAST 0xFFFFFFFFu

static Sector boot;

void stamp_mount(const Sector *sector)
{
    boot = *sector;
}

uint32_t stamp_current(void)
{
    return boot.words[COUNTER_WORD];
}

/* Whether the counter has a stamp left. It does not wrap. */
bool stamp_left(void)
{
    return boot.words[COUNTER_WORD] != COUNTER_LAST;
}

/* Adds 1 to the counter and writes the boot block, the first two stages of a stamp, and sets
 * stamp to the new value for the entry. A failed write leaves the counter as it was. */
int32_t stamp_take(uint32_t *stamp)
{
    int32_t result;

    boot.words[COUNTER_WORD]++;
    result = disk_write(0, &boot);
    if (result != 0) {
        boot.words[COUNTER_WORD]--;
        return result;
    }
    *stamp = boot.words[COUNTER_WORD];
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
