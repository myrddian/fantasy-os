/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <stdint.h>

static int values[8];
static int gate;
static int *escaped;

static int declared_array(int iterations)
{
    int i = 0;

    while (i < iterations) {
        i++;
        if (i == 1) {
            continue;
        }
        if (i == 4) {
            break;
        }
        values[i] = i;
    }
    return i;
}

static int parameter(int i)
{
    while (i > 0) {
        i--;
    }
    return i;
}

static int alternate_entry(int enabled)
{
    int i = 3;

    while (i > 0) {
    inside:
        i--;
    }
    if (enabled) {
        goto inside;
    }
    return i;
}

static int bypassed_assignment(int enabled)
{
    int i;

    if (enabled) {
        goto preheader;
    }
    i = 2;
preheader:
    while (gate) {
        if (i == 0) {
            break;
        }
        i--;
    }
    return 0;
}

static int uninitialized(void)
{
    int i;

    while (0) {
        if (i == 0) {
            break;
        }
        i--;
    }
    return 0;
}

static int raw_pointer(int *p)
{
    int i = 2;

    while (i > 0) {
        *p = i;
        i--;
    }
    return i;
}

static int raw_address(uint32_t address)
{
    int i = 2;

    while (i > 0) {
        *(int *)address = i;
        i--;
    }
    return i;
}

static int raw_intrinsic(void)
{
    int i = 2;

    __builtin_di();
    while (i > 0) {
        i--;
    }
    return i;
}

static int address_escape(int select)
{
    int i = 2;

    escaped = select ? &i : &gate;
    while (i > 0) {
        i--;
    }
    return i;
}

static int volatile_word(void)
{
    volatile int i = 2;

    while (i > 0) {
        i--;
    }
    return i;
}

static int shadowed(int i)
{
    while (i > 0) {
        {
            int i = 1;

            gate = i;
        }
        i--;
    }
    return i;
}

static int unreachable(void)
{
    int i;

    goto done;
    i = 2;
    while (i > 0) {
        i--;
    }
done:
    return 0;
}

int main(void)
{
    int result = declared_array(5);

    result += parameter(2) + alternate_entry(0) + bypassed_assignment(0);
    result += uninitialized() + raw_pointer(&values[0]) + address_escape(0);
    return result + volatile_word() + shadowed(3) + unreachable();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
