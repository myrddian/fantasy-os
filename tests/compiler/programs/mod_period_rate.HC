/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0x301B
// with: ../../../system/libsnd/mod_period.c
#include "../../../system/libsnd/mod.h"

I32 main()
{
    if (mod_note_period(428, 15) != 431 || mod_rate(431) != 12229 ||
        mod_note_period(113, 7) != 108 || mod_arpeggio(428, 0, 7) != 285 ||
        mod_arpeggio(120, 0, 7) != 113) {
        return 0;
    }
    return mod_rate(mod_note_period(428, 0));
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
