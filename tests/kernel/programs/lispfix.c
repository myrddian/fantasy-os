/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "fixed.h"

#include <cons32.h>

static LispWorld world;

struct Case {
    const char *name;
    uint32_t left, right, result;
    bool binary;
};

static const struct Case values[] = {
    {"FX+", 0x80000000u, 0x7fffffffu, 0xffffffffu, true},
    {"FX-", 0xffffffffu, 0x7fffffffu, 0x80000000u, true},
    {"FX*", 0x80000000u, 0x10000u, 0x80000000u, true},
    {"FX*", 0xfffe8000u, 0x8000u, 0xffff4000u, true},
    {"FX*", 0x00018000u, 1u, 1u, true},
    {"FX*", 0xfffe8000u, 1u, 0xffffffffu, true},
    {"FX/", 0x00010000u, 0x00030000u, 21845u, true},
    {"FX/", 0xffff0000u, 0x00030000u, 0u - 21845u, true},
    {"FX/", 0x00010000u, 0x80000000u, 0xfffffffeu, true},
    {"FX/", 0x80000000u, 0x00010000u, 0x80000000u, true},
    {"FX-SIN", 0, 0, 0, false},
    {"FX-SIN", 0x2000u, 0, 46341u, false},
    {"FX-SIN", 0x2001u, 0, 46341u, false},
    {"FX-SIN", 0x4000u, 0, 65536u, false},
    {"FX-SIN", 0x8000u, 0, 0, false},
    {"FX-SIN", 0xffffc000u, 0, 0xffff0000u, false},
    {"FX-COS", 0, 0, 65536u, false},
    {"FX-COS", 0x8000u, 0, 0xffff0000u, false},
    {"FX-COS", 0x40ff8000u, 0, 0xffff0000u, false}
};

static LispValue run(const char *name, uint32_t left, uint32_t right, bool binary)
{
    LispValue tail = binary ? lisp_cons(&world, lisp_fixed_box(&world, right), LISP_NIL) : LISP_NIL;
    LispValue args = lisp_cons(&world, lisp_fixed_box(&world, left), tail);
    return lisp_fixed_op(&world, name, args);
}

static bool invalid(const char *name, uint32_t left, uint32_t right)
{
    world.error = NULL;
    return run(name, left, right, true) == LISP_NIL && world.error != NULL;
}

int main(void)
{
    if (!lisp_init_with_pages(&world, 8)) {
        return 1;
    }
    for (uint32_t i = 0; i < sizeof(values) / sizeof(values[0]); i++) {
        const struct Case *test = &values[i];
        uint32_t result = 0;
        LispValue value = run(test->name, test->left, test->right, test->binary);
        if (!lisp_fixed_read(&world, value, &result) || result != test->result || world.error != NULL) {
            Print("Fixed case %u mismatch %08x, expected %08x.\n", i, result, test->result);
            return 2;
        }
    }
    if (!invalid("FX+", 0x7fffffffu, 1u) || !invalid("FX-", 0x80000000u, 1u) ||
        !invalid("FX*", 0x80000000u, 0xffff0000u) || !invalid("FX/", 0x80000000u, 0xffff0000u) ||
        !invalid("FX/", 1u, 0)) {
        return 3;
    }
    world.error = NULL;
    LispValue integer = lisp_cons(&world, lisp_fixnum(-32768), LISP_NIL);
    LispValue fixed = lisp_fixed_op(&world, "FX", integer);
    uint32_t raw;
    if (!lisp_fixed_read(&world, fixed, &raw) || raw != 0x80000000u ||
        lisp_fixed_op(&world, "FX-TRUNCATE", lisp_cons(&world, fixed, LISP_NIL)) !=
        lisp_fixnum(-32768) || world.error != NULL) {
        return 4;
    }
    cons32_puts("Lisp fixed-point boundaries and sine samples passed.\n");
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
