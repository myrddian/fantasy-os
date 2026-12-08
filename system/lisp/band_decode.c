/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "band.h"

#include <stdlib.h>

static bool validate_graph(BandLoad *load)
{
    /* Parameter validation can inspect a symbol name before its record appears in file order. */
    for (uint32_t i = 0; i < load->object_count; i++) {
        LISP_POLL_EVERY(i, 15u);
        const BandRecord *record = &load->records[i];
        if (record->kind == LISP_SYMBOL && !band_validate_object(load, record, load->values[i])) {
            return false;
        }
    }
    for (uint32_t i = 0; i < load->object_count; i++) {
        LISP_POLL_EVERY(i, 15u);
        const BandRecord *record = &load->records[i];
        if (record->kind != LISP_SYMBOL && !band_validate_object(load, record, load->values[i])) {
            return false;
        }
    }
    return true;
}

/* No evaluator or collector runs before all objects and intern roots have been installed. */
static bool decode_graph(BandLoad *load, ModuleReader in, LispValue *roots)
{
    ModuleReader root_bytes = in;
    in.offset = BAND_ROOTS * 8u;
    for (uint32_t i = 0; i < load->object_count; i++) {
        LISP_POLL_EVERY(i, 15u);
        if (!band_record(&in, i + 1u, &load->records[i]) ||
            !band_allocate(load, &load->records[i], &load->values[i])) {
            return false;
        }
    }
    for (uint32_t i = 0; i < BAND_ROOTS; i++) {
        if (!band_read_value(load, &root_bytes, false, &roots[i])) {
            return false;
        }
    }
    if (!band_read_modules(load, &in)) {
        return false;
    }
    for (uint32_t i = 0; i < load->object_count; i++) {
        LISP_POLL_EVERY(i, 15u);
        if (!band_fill(load, &load->records[i], load->values[i])) {
            return false;
        }
    }
    return validate_graph(load) && band_restore_interns(load, roots);
}

bool band_entry(LispWorld *world, LispValue value, bool session)
{
    const LispValue *symbol = lisp_object(world, value, LISP_SYMBOL);
    if (symbol == NULL || symbol[LISP_SYM_PACKAGE] != LISP_USER_PACKAGE) {
        return false;
    }
    const LispValue *closure = lisp_object(world, symbol[LISP_SYM_FUNCTION], LISP_CLOSURE);
    const LispValue *code = closure == NULL ? NULL : lisp_object(world, closure[0], LISP_NATIVE_CODE);
    if (code == NULL || !session) {
        return code != NULL;
    }
    LispValue params = code[LISP_CODE_PARAMS];
    if (params == LISP_UNBOUND) {
        return code[LISP_CODE_ARGS] == 0;
    }
    const LispValue *first = lisp_pair(world, params);
    return params == LISP_NIL ||
           (first != NULL && (lisp_named(world, first[0], "&OPTIONAL") ||
                              lisp_named(world, first[0], "&REST") ||
                              lisp_named(world, first[0], "&BODY") ||
                              lisp_named(world, first[0], "&KEY")));
}

bool band_decode(LispWorld *world, BandImage image, LispValue *entry)
{
    BandLoad load = {0};
    load.world = world;
    load.object_count = image.objects;
    load.module_count = image.modules;
    load.values = calloc(image.objects + 1u, sizeof(*load.values));
    load.records = calloc(image.objects + 1u, sizeof(*load.records));
    load.modules = calloc(image.modules + 1u, sizeof(*load.modules));
    LispValue roots[BAND_ROOTS];
    bool ok = load.values != NULL && load.records != NULL && load.modules != NULL &&
              decode_graph(&load, image.data, roots) &&
              band_entry(world, roots[BAND_SESSION], true) &&
              band_entry(world, roots[BAND_COMPILER], false) &&
              lisp_named(world, roots[BAND_COMPILER], "%CC-COMPILE") &&
              band_relocate(&load);
    if (ok && entry != NULL) {
        *entry = roots[BAND_SESSION];
    } else {
        band_discard_modules(&load);
    }
    free(load.modules);
    free(load.records);
    free(load.values);
    return ok;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
