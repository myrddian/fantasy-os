/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONFORMANCE_CHECK_H
#define CONFORMANCE_CHECK_H

/*
 * Conformance checks. check(got, want) compares a computed value with its expected C99 result,
 * which each test derives by hand and writes as want. Each check folds (got ^ want) + 1 into a
 * positional hash, so the hash depends on every value and on the number of checks, never on
 * the compiler's comparisons:
 *
 *     h(0) = 0, h(k) = h(k - 1) * 31 + 1 when every check matched,
 *     h(N) = 1 + 31 + ... + 31^(N - 1) = (31^N - 1) / 30, modulo 2^32.
 *
 * A mismatch changes the hash. check_result returns 0xBAD00000 | k when check k (1-based) was
 * the first mismatch, so a failing run names the check, and the hash otherwise.
 */
static unsigned check_hash;
static int check_count;
static int check_first_fail;

static void check(unsigned got, unsigned want)
{
    check_count++;
    check_hash = check_hash * 31u + (got ^ want) + 1u;
    if (got != want && check_first_fail == 0) {
        check_first_fail = check_count;
    }
}

static unsigned check_result(void)
{
    if (check_first_fail != 0) {
        return 0xBAD00000u | (unsigned)check_first_fail;
    }
    return check_hash;
}

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
