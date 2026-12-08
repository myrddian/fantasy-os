#include <stdint.h>

static uint32_t data[8];

static uint32_t walk(uint32_t i, uint32_t limit, uint32_t stop)
{
    uint32_t total = 0;

    while (i < limit) {
        if (stop == i) {
            break;
        }
        if (i == 0) {
            i++;
            continue;
        }
        data[i] = i + 7;
        total += data[1] + (data[2] + i);
        i++;
    }
    return (total << 8) | i;
}

int main(void)
{
    if (walk(0, 0, 7) != 0 || walk(0, 1, 7) != 1 || walk(1, 4, 3) != 0x1c03u) {
        return 1;
    }
    return 42;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
