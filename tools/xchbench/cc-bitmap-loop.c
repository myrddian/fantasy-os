/* cc-bitmap.c's loop without the call, so the bench can subtract it. */
#include <stdint.h>

int _start(void)
{
    uint32_t i;

    for (i = COUNT; i != 0; i--) {
    }
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
