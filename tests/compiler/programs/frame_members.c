/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0x2a
// cc: --no-stack-locals
// asm-seq: STL -24 | LDL -8 | LDL -12 | ADD
// asm-seq: LDL -12 | LDL -8 | LIT 4
// asm-seq: LEAL -8 | LOAD | LEAL -4 | LOAD
// asm-seq: DUP | LIT 0 | LT
typedef struct Pair {
    int x;
    int y;
} Pair;

typedef struct Record {
    int tag;
    Pair point;
    short tail;
} Record;

static Pair advance(Pair source, int amount)
{
    Pair step = {source.x + amount, source.y - amount};
    return step;
}

static int record_probe(Record value)
{
    Pair copy = value.point;
    int old = value.point.y++;
    value.point.x += copy.y;
    *(&value.point.y) += 2;
    copy = advance(value.point, 4);
    return value.tag + old + copy.x + copy.y + value.tail;
}

static int volatile_probe(void)
{
    volatile Pair live = {1, 2};
    live.y += 5;
    return live.x + live.y;
}

static Pair partial(int value)
{
    Pair result = {value};
    return result;
}

static int magnitude(int n)
{
    return n < 0 ? -n : n;
}

int main(void)
{
    Record value = {3, {7, 4}, 1};
    Pair rest = partial(10);
    if (record_probe(value) != 26 || value.point.x != 7 || value.point.y != 4 ||
        volatile_probe() != 8 || rest.x != 10 || rest.y != 0 ||
        magnitude(-12) != 12 || magnitude(9) != 9) {
        return 1;
    }
    return 42;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
