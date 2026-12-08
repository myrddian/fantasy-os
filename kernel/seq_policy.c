/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "seq_policy.h"

#if __CONS32_PROFILE__
/* Pinned synchronous reads use MOVEW because one list submission per sector costs
 * more than its transfer saves. */
bool seq_disk_preferred(void)
{
    return false;
}

/* Repaint retains the CPU copy. A separate wait for each text row dominates the copy. */
bool seq_console_preferred(void)
{
    return false;
}
#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
