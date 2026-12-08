/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "sound_test.h"

#include <stdio.h>
#include <stdlib.h>

int main(void)
{
    uint8_t *state = calloc(CONS32_DEVICE_BYTES, 1);
    assert(state != NULL);
    test_sound_output(state);
    test_sound_channels(state);
    test_sound_voices(state);
    test_sound_envelopes(state);
    test_sound_filter(state);
    test_sound_irq(state);
    test_sound_validation(state);
    free(state);
    puts("sound tests passed");
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
