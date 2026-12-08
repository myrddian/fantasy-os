/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "image_pads.h"

#include <string.h>

/*
 * Where loop-head pads go (image_layout.c). A pad on the fall-through into a loop runs once per
 * entry; one after an earlier unconditional jump or return runs never. Either way it moves every
 * instruction after it by a half-word, so the instructions between it and the head change
 * half-word too (image_parity.c), and its size follows from their count.
 */

/* How far back a loop head's pad may move. */
#define PAD_REACH 64

static int ends_flow(Op op)
{
    return op == OP_JMP || op == OP_JMPI || op == OP_RET || op == OP_IRET || op == OP_HALT;
}

/* Where the pad of the aligned label run that starts at run goes: just after the nearest earlier
 * JMP, JMPI, RET, IRET or HALT, where no path runs it, or before the run when there is none near.
 * Sets *between to the instructions between the pad and the run, whose parity sizes the pad. */
static int pad_site(const Image *im, int run, int *between)
{
    int k = 0;
    int i;

    *between = 0;
    for (i = run - 1; i >= 0 && k <= PAD_REACH; i--) {
        const Insn *in = &im->code[i];

        if (in->op == OP_LABEL) {
            if (im->syms[in->ref].align) {
                return run;
            }
            continue;
        }
        if (in->op == OP_WORD || in->fixed || in->pad) {
            return run;
        }
        if (ends_flow(in->op)) {
            *between = k;
            return i + 1;
        }
        k++;
    }
    return run;
}

/* 1 when the run of labels that starts at i holds an aligned label. */
static int aligned_run(const Image *im, int i)
{
    if (i > 0 && im->code[i - 1].op == OP_LABEL) {
        return 0;
    }
    for (; i < im->count && im->code[i].op == OP_LABEL; i++) {
        if (im->syms[im->code[i].ref].align) {
            return 1;
        }
    }
    return 0;
}

int image_pad_sites(const Image *im, char *site)
{
    int pads = 0;
    int i;

    memset(site, 0, (size_t)im->count + 1);
    for (i = 0; i < im->count; i++) {
        if (im->code[i].op == OP_LABEL && aligned_run(im, i)) {
            int between = 0;
            int at = pad_site(im, i, &between);

            site[at] = (char)(1 + (between & 1));
            pads++;
        }
    }
    return pads;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
