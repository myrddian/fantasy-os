/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// Operand order in step 4's schedule (compiler/ssa_sched.c), checked by run_ssa.sh. In each
// function a leaf (an argument's slot or a constant) comes before a value computed from the other
// argument. That value stays on the stack. A commutative operation takes the leaf pushed after it,
// and a signed < or > the same as the other compare. Anything else, a store's value under its
// address among them, has the leaf pushed first, before the value is computed (tree order,
// compiler/ssa_settle.c), so it needs no SWAP. None of these PUTs the value to a slot to PICK it
// back, so none has a PUT (the functions return nothing and keep their arguments where the caller
// pushed them). The function's peephole pass runs before the lift, so
// an unsigned x >= 10 and x <= 10 are tested as 9 < x and x < 11, with no LIT 1; XOR before the JZ.
// That pass keeps a symbol's addends apart (peephole_lift): copy_box adds the offsets of b's words to
// one relocated address, not one relocated address per word. A function the lifter refuses, such as
// install (context), takes the old path from its code as generated, with that path's own peephole
// pass, so its addends are joined as with --no-ssa and no stack-locals pass holds the address.
// refused_values lifts, but has more values that need a home than ssa_alloc takes, so step 4
// refuses it after the lift's peephole pass; it too takes the old path from its code as generated
// and gets the --no-ssa code (its first lines are where the two passes in a row would differ).
// ssa-asm-not: commutes PUT
// ssa-asm-not: commutes SWAP
// ssa-asm: flips GT
// ssa-asm-not: flips LT
// ssa-asm-not: flips PUT
// ssa-asm-not: flips SWAP
// ssa-asm-not: swaps SWAP
// ssa-asm-not: swaps PUT
// ssa-asm-not: unsigned_swaps SWAP
// ssa-asm-not: unsigned_swaps PUT
// ssa-asm-not: constant_swaps SWAP
// ssa-asm-not: constant_swaps PUT
// ssa-asm-not: stores_constant SWAP
// ssa-asm-not: stores_constant PUT
// ssa-asm-not: at_least XOR
// ssa-not: at_least XOR
// ssa-asm: at_least LIT 9
// ssa-asm-not: at_most XOR
// ssa-asm: at_most LIT 11
// ssa-asm: copy_box st+20
// ssa-asm-not: copy_box st+24
// ssa-asm: install frame+52
// ssa-asm-not: install PUT
// ssa-refused: install context
// ssa-refused: stack_room context
// ssa-asm: stack_room ENTER
// ssa-same: refused_values

struct node {
    int pad[29];
    int field;
};

int g;
unsigned u;

unsigned stack_room(void)
{
    return __builtin_stackroom();
}

void commutes(int a, int b)
{
    g = b + (a << 2);
}

void flips(int a, int b)
{
    g = b < (a << 2);
}

void swaps(int a, int b)
{
    g = b - (a << 2);
}

void unsigned_swaps(unsigned a, unsigned b)
{
    u = b < (a << 2);
}

void constant_swaps(int a)
{
    g = 100 - (a << 2);
}

void stores_constant(struct node *p)
{
    p->field = 7;
}

void at_least(unsigned x, unsigned y)
{
    while (x >= 10) {
        x = x - y;
        g++;
    }
}

void at_most(unsigned x)
{
    if (x <= 10) {
        g = 1;
    }
}

struct box {
    int x;
    int y;
    int w;
    int h;
};

struct state {
    int pad;
    struct box areas[4];
    int count;
} st;

void copy_box(struct box b)
{
    st.areas[1] = b;
    st.count = 1;
}

unsigned frame[19];

void handler(void)
{
}

void install(void)
{
    frame[13] = 1;
    frame[14] = 2;
    frame[15] = 3;
    __builtin_settvec(frame, handler);
}

int big[4200];

#define S1(k) { int x = big[k]; big[(k) + 1] = x * x + x; }
#define S4(k) S1(k) S1((k) + 2) S1((k) + 4) S1((k) + 6)
#define S16(k) S4(k) S4((k) + 8) S4((k) + 16) S4((k) + 24)
#define S64(k) S16(k) S16((k) + 32) S16((k) + 64) S16((k) + 96)
#define S256(k) S64(k) S64((k) + 128) S64((k) + 256) S64((k) + 384)
#define S1024(k) S256(k) S256((k) + 512) S256((k) + 1024) S256((k) + 1536)

void *refused_values(void *dst, const void *src, unsigned n)
{
    unsigned char *d = dst;
    const unsigned char *s = src;

    if (d <= s || d >= s + n) {
        return 0;
    }
    S1024(0)
    S1024(2048)
    S64(4096)
    d += n;
    s += n;
    while (n-- > 0) {
        *--d = *--s;
    }
    return dst;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
