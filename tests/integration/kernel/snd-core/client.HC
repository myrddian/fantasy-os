/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <cons32_snd.h>

I32 main()
{
    U32 frequency = 0;
    if (snd_voice_freq_note(69, &frequency) != CONS32_DEVICE_OK || frequency != 167392) {
        return 3;
    }
    if (snd_init() != CONS32_DEVICE_OK || snd_set_master(100, 150) != CONS32_DEVICE_OK ||
        snd_shutdown() != CONS32_DEVICE_OK) {
        return 4;
    }
    return 79;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
