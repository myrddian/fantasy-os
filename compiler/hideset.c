/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "preproc_internal.h"

#include <string.h>

/* Hide sets are immutable lists of macro names; operations share tails and never modify one. */

int hs_has(const HideSet *hs, const char *name)
{
    for (; hs != NULL; hs = hs->next) {
        if (strcmp(hs->name, name) == 0) {
            return 1;
        }
    }
    return 0;
}

HideSet *hs_add(Pp *pp, HideSet *hs, const char *name)
{
    HideSet *node;

    if (hs_has(hs, name)) {
        return hs;
    }
    node = arena_alloc(pp->arena, sizeof *node);
    node->name = name;
    node->next = hs;
    return node;
}

HideSet *hs_union(Pp *pp, HideSet *a, HideSet *b)
{
    for (; a != NULL; a = a->next) {
        b = hs_add(pp, b, a->name);
    }
    return b;
}

HideSet *hs_intersect(Pp *pp, const HideSet *a, const HideSet *b)
{
    HideSet *out = NULL;

    for (; a != NULL; a = a->next) {
        if (hs_has(b, a->name)) {
            out = hs_add(pp, out, a->name);
        }
    }
    return out;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
