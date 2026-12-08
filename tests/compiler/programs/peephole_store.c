/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0x2D23C960
// cc: --no-stack-locals
// asm-seq: LDL -16 | ADD | STOREB | LDL -12
// asm-seq: LIT 1 | ADD | LDL -4 | LIT 1 | ADD | STOREB
// asm-seq: LIT 4 | SHL | LDL -4 | LIT 2 | ADD | STOREH
// asm-seq: LIT 4 | SAR | LDL -8 | LIT 6 | ADD | STOREB
// asm-seq: LDL -12 | LDL -8 | STOREB | LDL -12 | LIT 25 | SHL | LIT 25 | SAR | LDL -8
// asm-seq: LIT 256 | LDL -12 | AND | LIT 0 | EQ | LIT 0 | EQ | LDL -8
// asm-seq: LOADB | LIT 250 | ADD | SWAP | STOREB
// asm-seq-not: DUP | LOAD | LIT 5 | ADD | SWAP | STORE
// asm-seq: LEAL -12 | LOADB | LIT 3 | ADD | LEAL -12 | STOREB
// asm-seq: LEAL -10 | LOADHS | DUP | LIT 1 | ADD | LEAL -10 | STOREH
// asm-seq: CALL __S13_read_once | ADD | DUP | LOADB | LIT 1 | ADD | SWAP | STOREB
#include "check.h"

/* Narrow stores and the value of an update before its address (peephole_store.c and
 * codegen_lvalue.c). */
typedef struct Cell {
    unsigned char ch;
    signed char attr;
    short wide;
    int count;
} Cell;

static Cell cell;
static unsigned char bytes[8];
static int reads;
static volatile unsigned device_word;
static short narrow_half;
static short half_bool;

static int read_once(void)
{
    reads++;
    return reads;
}

/* Conversions and masks that only feed STOREB or STOREH keep the low bits it writes anyway. */
static void store_narrow(Cell *p, unsigned char *b, int c, int i)
{
    b[i] = (unsigned char)c;
    b[i + 1] = c;
    p->attr = (signed char)(c + 1);
    p->wide = (short)(c << 4);
    b[6] = (unsigned char)((c >> 4) & 0xFF);
    *b = (int)((unsigned)c << 24) >> 24;
    /* Narrowing to fewer bits than the store writes, and a _Bool, still need their code. */
    b[2] = (int)((unsigned)c << 25) >> 25;
    narrow_half = (int)((unsigned)(c << 7) << 17) >> 17;
    b[7] = (_Bool)(c & 0x100);
    half_bool = (_Bool)(c << 16);
}

/* Through a pointer the address stays under the value; a static object or a local reloads it. */
static int update_fields(Cell *p)
{
    Cell local;
    int old;

    p->ch += 250;
    cell.count += 5;
    old = cell.count++;
    local.ch = 9;
    local.wide = 40;
    local.ch += 3;
    old += local.wide++;
    return old + ++cell.count + local.ch + local.wide;
}

/* An address with side effects is computed once, and a volatile word is read once, then
 * written once. */
static int side_effects(int *p)
{
    int *start = p;

    *(p++ + read_once()) += 2;
    bytes[read_once()] += 1;
    device_word += 3;
    device_word = device_word * 10u;
    return (int)(p - start);
}

int main(void)
{
    int words[4] = {1, 2, 3, 4};

    store_narrow(&cell, bytes, 0x1FF, 3);
    check(bytes[3] + 1u, 0x100u);
    check(bytes[4] + 1u, 0x100u);
    check((unsigned)(int)cell.attr, 0u);
    check((unsigned)(int)cell.wide, 0x1FF0u);
    store_narrow(&cell, bytes, 0x17F, 4);
    check(bytes[4], 0x7Fu);
    check(bytes[5], 0x7Fu);
    check((unsigned)(int)cell.attr, 0xFFFFFF80u);
    check((unsigned)(int)cell.wide, 0x17F0u);
    check(bytes[6], 0x17u);
    check(bytes[0], 0x7Fu);
    check(bytes[2], 0xFFu);
    check((unsigned)(int)narrow_half, 0x3F80u);
    check(bytes[7], 1u);
    check((unsigned)(int)half_bool, 1u);
    cell.ch = 10;
    cell.count = 1;
    check((unsigned)update_fields(&cell), 6u + 40u + 8u + 12u + 41u);
    check(cell.ch, 4u);
    check((unsigned)cell.count, 8u);
    bytes[2] = 0xFF;
    device_word = 4;
    check((unsigned)side_effects(words), 1u);
    check((unsigned)words[1], 4u);
    check(bytes[2], 0u);
    check((unsigned)reads, 2u);
    check(device_word, 70u);
    return (int)check_result();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
