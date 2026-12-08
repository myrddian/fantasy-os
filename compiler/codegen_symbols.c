/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gen.h"

#include <string.h>

/* Image symbols for objects, labels and the internal helpers
 * (spec/abi/c-calling-v1.md#symbols). */

static Arena names;

static void append_number(char *out, int *len, unsigned v)
{
    char digits[12];
    int n = 0;

    do {
        digits[n++] = (char)('0' + v % 10u);
        v /= 10u;
    } while (v != 0);
    while (n > 0) {
        out[(*len)++] = digits[--n];
    }
}

/* External names are their C names; everything else is __S<id>_name or __D<id>. */
static const char *obj_label_name(const Obj *obj)
{
    size_t name_len = obj->name != NULL ? strlen(obj->name) : 0;
    char *out;
    int len = 0;

    if (obj->linkage == LINK_EXTERNAL && obj->name != NULL) {
        return obj->name;
    }
    out = arena_alloc(&names, name_len + 20);
    memcpy(out, obj->name != NULL ? "__S" : "__D", 3);
    len = 3;
    append_number(out, &len, (unsigned)obj->id);
    if (obj->name != NULL) {
        out[len++] = '_';
        memcpy(out + len, obj->name, name_len);
        len += (int)name_len;
    }
    out[len] = '\0';
    return out;
}

int gen_obj_ref(Gen *g, Obj *obj)
{
    if (g->ids[obj->id] < 0) {
        g->ids[obj->id] = image_new_id(g->im);
        image_set_name(g->im, g->ids[obj->id], obj_label_name(obj));
        g->im->syms[g->ids[obj->id]].is_local = obj->linkage != LINK_EXTERNAL;
        g->im->syms[g->ids[obj->id]].unknown_extent = !obj->is_defined || obj->type->size <= 0;
        if (obj->is_device) {
            image_place(g->im, g->ids[obj->id], obj->device_addr); /* outside the image */
        }
    }
    return g->ids[obj->id];
}

int gen_label_ref(Gen *g, int prog_id)
{
    if (g->ids[prog_id] < 0) {
        g->ids[prog_id] = image_new_id(g->im);
    }
    return g->ids[prog_id];
}

int gen_helper(Gen *g, Helper h)
{
    static const char *const helper_names[HELPER_COUNT] = { "__cc_copy4", "__cc_copy1",
                                                            "__cc_zero4" };

    if (g->helpers[h] < 0) {
        g->helpers[h] = image_new_id(g->im);
        image_set_name(g->im, g->helpers[h], helper_names[h]);
        g->im->syms[g->helpers[h]].is_local = 1; /* every object has its own copy */
    }
    return g->helpers[h];
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
