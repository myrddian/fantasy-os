/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <kernel.h>
#include <stddef.h>
#include <stdint.h>

#include "cons32.h"

/* Prints its arguments on one line, `ARGV <argc>` and then each argument after a space, and
 * returns a hash of argc and every argument, each with its NUL, so the load tests can check
 * them. Returns -2 when argv[argc] is not NULL. The hash is 32-bit FNV-1a, seeded with argc and
 * cut to 31 bits so that it never looks like an error code. ARGVQ (argvq.c) is the same program
 * built with ARGV_QUIET, which prints nothing, for runs whose output no one checks. */

#define FNV_OFFSET 2166136261u
#define FNV_PRIME 16777619u

#ifdef ARGV_QUIET
#define SHOW(...)
#else
#define SHOW(...) cons32_print(__VA_ARGS__)
#endif

static uint32_t mix(uint32_t hash, const char *s)
{
    do {
        hash = (hash ^ (uint8_t)*s) * FNV_PRIME;
    } while (*s++ != 0);
    return hash;
}

int main(int argc, char **argv)
{
    uint32_t hash = FNV_OFFSET ^ (uint32_t)argc;
    int i;

    SHOW("ARGV %d", argc);
    for (i = 0; i < argc; i++) {
        SHOW(" %s", argv[i]);
        hash = mix(hash, argv[i]);
    }
    SHOW("\n");
    if (argv[argc] != NULL) {
        return -2;
    }
    return (int)(hash & 0x7FFFFFFFu);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
