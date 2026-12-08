/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "lisp.h"

uint32_t lisp_root_mark(const LispWorld *world)
{
    return world->root_count;
}

/* The dispatcher may enumerate only initialized slots within active spans. The caller keeps
 * them live until it restores its mark and performs no poll between a return and rooting it. */
bool lisp_root_push(LispWorld *world, LispValue *slots, uint32_t count)
{
    if (world->root_count == LISP_ROOT_SPANS) {
        lisp_error(world, "storage-condition: temporary roots exhausted");
        return false;
    }
    LispRootSpan *span = &world->roots[world->root_count++];
    span->slots = slots;
    span->count = count;
    for (uint32_t i = 0; i < count; i++) {
        lisp_gc_shade(world, slots[i]);
    }
    return true;
}

void lisp_root_restore(LispWorld *world, uint32_t mark)
{
    world->root_count = mark;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
