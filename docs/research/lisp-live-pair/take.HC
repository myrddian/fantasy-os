/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "heap.h"

/* Four explicit metadata/value operands work for active and unpinned worlds.
 * RDCTX 18 marks the two-byte experimental instruction for the image builder.
 * Our eight declared words are kept in frame slots across the asm boundary. */
bool lisp_take(LispWorld *world, LispValue *list, LispValue *value)
{
    LispValue input = *list;
    LispValue first, rest;
    uint32_t ok;
    uint32_t *live = world->heap->pairs.live;
    asm {
        LDL -4; LOAD
        LDL -4; LIT 4; ADD; LOAD
        LDL -32
        LDL -16
        RDCTX 18
        STL -28; STL -24; STL -20
    }
    if (!ok) {
        return false;
    }
    lisp_store(world, value, first);
    /* Preserve the original sequential reads when value points to the source cdr. */
    lisp_store(world, list, (uint32_t)value == input + 3u ? first : rest);
    return true;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
