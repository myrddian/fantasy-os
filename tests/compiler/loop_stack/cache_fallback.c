/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <stdint.h>

static unsigned foreign_entry(int enabled)
{
    unsigned i = 2;

    if (enabled) {
        goto inside;
    }
    while (i != 0) {
    inside:
        i--;
    }
    return i;
}

static unsigned unknown_store(uint32_t address)
{
    unsigned i = 2;

    while (i != 0) {
        *(unsigned *)address = i;
        i--;
    }
    return i;
}

static unsigned escaping_word(unsigned *p)
{
    unsigned i = 2;

    p = &i;
    while (i != 0) {
        i--;
    }
    return *p;
}

static unsigned native_observer(void)
{
    unsigned i = 2;

    __builtin_di();
    while (i != 0) {
        i--;
    }
    return i;
}

int main(void)
{
    return (int)foreign_entry(0) + (int)escaping_word(0);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
