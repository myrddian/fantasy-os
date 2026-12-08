/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "../../kernel/seq_policy.h"

#if __CONS32_PROFILE__
/* Exercise the existing public calls with the experimental private backends admitted. */
bool seq_disk_preferred(void)
{
    return true;
}

bool seq_console_preferred(void)
{
    return true;
}
#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
