/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

/* This monitor fixture has a single thread in place of the kernel's task owner. */
#include "../../../../system/libsnd/internal.h"
#include "../../../../system/libsnd/backend.c"
#include "../../../../system/libsnd/channels.c"
#include "../../../../system/libsnd/lanes.c"
#include "../../../../system/libsnd/music_channels.c"
#include "../../../../system/libsnd/samples.c"
#include "../../../../system/libsnd/sram.c"

SndSession snd_session;

Cons32DeviceStatus snd_owner(void)
{
    return CONS32_DEVICE_OK;
}

void snd_sample_clip_reassign(void)
{
    /* The interpreter fixture never queues or takes ownership of sample clips. */
}

#if SND_SEQ_MOD
void snd_mod_quiesce(void)
{
    /* The interpreter fixture does not run the MOD transport or any list jobs. */
}
#endif

/* This fixture runs without a kernel task or a sound interrupt subscription. */
int32_t SoundWait(uint32_t mask)
{
    (void)mask;
    return CONS32_DEVICE_FAULT_UNAVAILABLE;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
