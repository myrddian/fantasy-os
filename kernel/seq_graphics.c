/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "seq_internal.h"

#if __CONS32_PROFILE__
bool seq_graphics_draining(void)
{
    seq_reap();
    for (uint32_t i = 0; i < SEQ_CHANNELS; i++) {
        const SeqJob *job = &seq_jobs[i];

        if (job->owner == NULL && job->pages != 0 && (job->authority & SEQ_AUTH_GRAPHICS)) {
            return true;
        }
    }
    return false;
}

/* Staged reservations have no hardware generation. Count any live prepared generation until
 * it is terminal, including one that still drains after its handle has been revoked. */
bool seq_prepared_graphics_active(void)
{
    for (uint32_t i = 0; i < SEQ_CHANNELS; i++) {
        const SeqJob *job = &seq_jobs[i];
        if (job->immutable_data && job->generation != 0) {
            volatile uint32_t *bank = seq_job_bank(job);
            if (bank[SQ_GENERATION] == job->generation && !seq_terminal(bank[SQ_STATUS] & 0xffu)) {
                return true;
            }
        }
    }
    return false;
}
#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
