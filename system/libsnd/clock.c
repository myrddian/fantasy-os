/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "mod_sequence.h"

#include <kernel.h>

#if __CONS32_PROFILE__
void snd_clock_reset(void)
{
    /* The profiled clock uses the kernel epoch. */
}

void snd_clock_sample(SndEdge *out)
{
    TimeEdges64(&out->high, &out->low);
}
#else
#define SCHEDULER_MS 10u
#define SCHEDULER_EDGES 160000u
#define WAIT_CHECKPOINT_TICKS 100u

static SndEdge guest_time;
static uint32_t previous_ms;

void snd_clock_reset(void)
{
    previous_ms = TimeMs();
    guest_time.low = 0;
    guest_time.high = 0;
}

static void add_ticks(uint32_t ticks)
{
    /* Split ticks before multiplying by 160,000 = 2,500 * 64. */
    uint32_t low = (ticks & 0xffffu) * 2500u;
    uint32_t high = (ticks >> 16) * 2500u;

    guest_time.high += (high >> 10) + (low >> 26);
    snd_edge_add_word(&guest_time, (high << 22));
    snd_edge_add_word(&guest_time, (low << 6));
}

void snd_clock_sample(SndEdge *out)
{
    uint32_t current = TimeMs();
    uint32_t elapsed = current - previous_ms;

    previous_ms = current;
    add_ticks(elapsed / SCHEDULER_MS);
    *out = guest_time;
}

#endif

Cons32DeviceStatus snd_time(SndEdge *out)
{
    Cons32DeviceStatus status = snd_owner();

    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    if (!snd_buffer(out, sizeof(*out), 4)) {
        return CONS32_DEVICE_INVALID;
    }
    snd_clock_sample(out);
    return CONS32_DEVICE_OK;
}

Cons32DeviceStatus snd_wait(const SndEdge *deadline)
{
    Cons32DeviceStatus status = snd_owner();
    SndEdge now;
    SndEdge delta;
#if !__CONS32_PROFILE__
    uint32_t target;
    uint32_t ticks;
#endif

    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    if (!snd_buffer(deadline, sizeof(*deadline), 4)) {
        return CONS32_DEVICE_INVALID;
    }
    snd_clock_sample(&now);
    if (snd_edge_compare(deadline, &now) <= 0) {
        return CONS32_DEVICE_OK;
    }
#if __CONS32_PROFILE__
#if SND_SEQ_SAMPLE_CLIP
    if (snd_sample_clip_wait(deadline, &now, &status)) {
        return status;
    }
#endif
    snd_edge_subtract(deadline, &now, &delta);
    if (delta.high != 0 || delta.low > SND_WAIT_CHECKPOINT_EDGES) {
        SleepEdges(SND_WAIT_CHECKPOINT_EDGES);
        return CONS32_DEVICE_PENDING;
    }
#if SND_SEQ_MOD
    if (snd_mod_seq_wait(deadline, &delta)) {
        return CONS32_DEVICE_OK;
    }
#endif
    if (snd_clip_wait_terminal(deadline, &delta)) {
        snd_clock_sample(&now);
        return snd_edge_compare(deadline, &now) <= 0 ? CONS32_DEVICE_OK : CONS32_DEVICE_PENDING;
    }
    return SleepUntil(deadline->low);
#else
    target = WAIT_CHECKPOINT_TICKS * SCHEDULER_EDGES;
    snd_edge_subtract(deadline, &now, &delta);
    if (delta.high != 0 || delta.low > target) {
        TaskSleep(WAIT_CHECKPOINT_TICKS * SCHEDULER_MS);
        return CONS32_DEVICE_PENDING;
    }
    ticks = (delta.low + SCHEDULER_EDGES - 1u) / SCHEDULER_EDGES;
    TaskSleep(ticks * SCHEDULER_MS);
    return CONS32_DEVICE_OK;
#endif
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
