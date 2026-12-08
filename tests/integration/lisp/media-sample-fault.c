/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <cons32.h>
#include <kernel.h>

#define CHANNELS 4u
#define FIRST_VOLUME 201u
#define SAMPLE_AUTH_LANE_ZERO 0x10001u
#define SEQ_BANK(channel) ((volatile uint32_t *)(0xf005e100u + 0x80u * (channel)))

enum { SQ_AUTHORITY = 6, SQ_CONTROL = 9, SQ_STATUS = 10, SQ_PROGRESS = 15 };
enum { SQ_STOP = 2, SQ_ARMED = 4 };

static bool stop_after_prefix(void)
{
    if (*CONS32_CHANNEL_VOLUME(0) != FIRST_VOLUME) {
        return false;
    }
    for (uint32_t channel = 0; channel < CHANNELS; channel++) {
        volatile uint32_t *bank = SEQ_BANK(channel);
        if (bank[SQ_AUTHORITY] == SAMPLE_AUTH_LANE_ZERO &&
            (bank[SQ_STATUS] & 0xffu) == SQ_ARMED && bank[SQ_PROGRESS] == 1u) {
            /* End the hardware job early while leaving the native lane and sample valid. */
            return __builtin_mmio_write32(&bank[SQ_CONTROL], SQ_STOP) == 0;
        }
    }
    return false;
}

static void stop_fixture(void)
{
    /* Cold native Lisp compilation can cross a full low-word clock epoch. */
    for (uint32_t attempts = 0; attempts < 10000u; attempts++) {
        if (stop_after_prefix()) {
            return;
        }
        SleepEdges(1600000u);
    }
    TaskExit(1);
}

int main(void)
{
    /* Match the foreground native Lisp task's priority so it cannot starve the probe. */
    int32_t worker = TaskSpawnFn(stop_fixture, "SNDSTOP", TASK_INTERACTIVE, 0);
    return worker < 0 ? 1 : TaskWait(worker);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
