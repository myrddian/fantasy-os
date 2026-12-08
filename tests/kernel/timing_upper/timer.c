/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

/* kernel/timing/timer.c one halfword later, so timer_arm enters from the other fetch slot. The
 * timing test runs a kernel built with this object in place of the ordinary one. */
void timing_slot_pad(void)
{
}

#include "../../../kernel/timing/timer.c"

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
