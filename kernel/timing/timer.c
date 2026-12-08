/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "../timing.h"

#define ARM_CORRECTION_BASE 19u
#ifdef __CONS32_FRAMES__
#define ARM_FETCH_SLOT(slot) ((slot) ^ 1u)
#else
#define ARM_FETCH_SLOT(slot) (slot)
#endif

/* With IE off, the far store is accepted 20 or 21 clocks after the sample. Ordinary
 * code takes 20 at an even entry slot. A preserved frame reverses the two entry slots.
 * Subtract the interval less one: the accepting edge also decrements the timer. */
void timer_arm(uint32_t deadline)
{
    uint32_t correction = ARM_CORRECTION_BASE + ARM_FETCH_SLOT(((uint32_t)&timer_arm & 2u) >> 1);
    uint32_t saved = __builtin_rdctx(17);
    uint32_t delay = deadline - __builtin_rdctx(15);

    if ((int32_t)delay > (int32_t)correction) {
        *CONS32_TIMER_PERIOD(1) = delay - correction;
    } else {
        *CONS32_TIMER_PERIOD(1) = 1;
    }

    __builtin_wrctx(17, saved);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
