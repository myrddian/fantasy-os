/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "../../../../system/libsnd/schedule.h"

#include <kernel.h>

static uint32_t now_ms;
static uint32_t slept_ms;

uint32_t TimeMs(void)
{
    return now_ms;
}

void TaskSleep(uint32_t ms)
{
    slept_ms = ms;
    now_ms += ms;
}

Cons32DeviceStatus snd_owner(void)
{
    return CONS32_DEVICE_OK;
}

bool snd_buffer(const void *data, uint32_t length, uint32_t alignment)
{
    return data != 0 && length == sizeof(SndEdge) && alignment == 4;
}

int main(void)
{
    SndEdge now;
    SndEdge deadline;

    now_ms = 0xfffffffau;
    snd_clock_reset();
    now_ms += 10;
    snd_clock_sample(&now);
    if (now.high != 0 || now.low != 160000u || now_ms != 4) {
        return 1;
    }
    now_ms += 300000u;
    snd_clock_sample(&now);
    if (now.high != 1 || now.low != 505192704u) {
        return 2;
    }

    deadline = now;
    if (snd_wait(&deadline) != CONS32_DEVICE_OK || slept_ms != 0) {
        return 3;
    }
    snd_edge_add_word(&deadline, 1);
    if (snd_wait(&deadline) != CONS32_DEVICE_OK || slept_ms != 10) {
        return 4;
    }
    snd_clock_sample(&deadline);
    snd_edge_add_word(&deadline, 160001u);
    if (snd_wait(&deadline) != CONS32_DEVICE_OK || slept_ms != 20) {
        return 5;
    }
    deadline.high++;
    if (snd_wait(&deadline) != CONS32_DEVICE_PENDING || slept_ms != 1000) {
        return 6;
    }
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
