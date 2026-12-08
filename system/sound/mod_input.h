#ifndef CONS32_MOD_INPUT_H
#define CONS32_MOD_INPUT_H

#include <cons32_snd.h>

#define MOD_INPUT_POLL_EDGES 320000u

static Cons32DeviceStatus mod_wait_with_input(const SndEdge *deadline)
{
    SndEdge poll;
    Cons32DeviceStatus status = snd_time(&poll);

    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    poll.low += MOD_INPUT_POLL_EDGES;
    poll.high += poll.low < MOD_INPUT_POLL_EDGES;
    if (poll.high < deadline->high || (poll.high == deadline->high && poll.low < deadline->low)) {
        return snd_wait(&poll);
    }
    return snd_wait(deadline);
}

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
