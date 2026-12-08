/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* Exercises malloc and the string functions, all the C library's, linked into the program, and a
 * program's .data and .bss: a pointer to a literal and a pointer to a library function are
 * relocated data words, and the BSS words read 0 though an earlier run left them all ones. Returns 77 when
 * every check passes, otherwise the number of the first that failed. */

/* The info block's pool start and end words (spec/abi/kernel-v2.md#info-block). */
#define INFO_POOL_START ((const volatile uint32_t *)0x00001028u)
#define INFO_POOL_END ((const volatile uint32_t *)0x0000102Cu)

static const char *greeting = "hello";
static size_t (*length_of)(const char *) = &strlen;
static uint32_t zeroed[16];

static int check_bss(void)
{
    int i;

    for (i = 0; i < 16; i++) {
        if (zeroed[i] != 0) {
            return 0;
        }
        zeroed[i] = 0xFFFFFFFFu;
    }
    return 1;
}

static int in_pool(const void *p)
{
    return (uint32_t)p >= *INFO_POOL_START && (uint32_t)p < *INFO_POOL_END;
}

static int check_strings(char *a, char *b)
{
    memcpy(a, greeting, 6);
    if (length_of(a) != 5 || strcmp(a, "hello") != 0 || strchr(a, 'l') != a + 2) {
        return 0;
    }
    memmove(a + 1, a, 6);
    if (strncmp(a, "hhel", 4) != 0 || strcmp(a, "hhello") != 0) {
        return 0;
    }
    memset(b, 'x', 31);
    return memcmp(b, "xxx", 3) == 0 && b[31] == 0 && abs(-3) == 3;
}

int main(void)
{
    char *a = malloc(32);
    char *b = calloc(4, 8);

    if (!check_bss()) {
        return 1;
    }
    if (a == NULL || b == NULL || !in_pool(a) || !in_pool(b)) {
        return 2;
    }
    if (!check_strings(a, b)) {
        return 3;
    }
    a = realloc(a, 4096);
    if (a == NULL || !in_pool(a) || strcmp(a, "hhello") != 0) {
        return 4;
    }
    free(a);
    free(b);
    return 77;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
