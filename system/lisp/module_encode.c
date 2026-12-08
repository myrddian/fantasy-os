/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "module.h"

#include <stdlib.h>

static bool unpack_fixup(LispWorld *world, LispValue token, uint32_t *out, uint32_t where)
{
    LispValue item;
    uint32_t kind, target;
    if (!lisp_take(world, &token, &item) || !module_natural(item, &kind) || kind > MODULE_BRIDGE ||
        !lisp_take(world, &token, &item) || !module_natural(item, &target) || token != LISP_NIL) {
        return false;
    }
    out[0] = where;
    out[1] = kind;
    out[2] = target;
    return true;
}

LispValue lisp_pack_block(LispWorld *world, const char *name, LispValue arguments)
{
    (void)name;
    LispValue words;
    uint32_t count;
    if (!lisp_take(world, &arguments, &words) || arguments != LISP_NIL ||
        !lisp_list_length(world, words, &count) || count == 0 || count > MODULE_BLOCK_LIMIT) {
        return lisp_error(world, "program-error: invalid native block words");
    }
    LispValue cursor = words, token;
    uint32_t records = 0;
    while (lisp_take(world, &cursor, &token)) {
        records += (token & 3u) != 0;
    }
    uint32_t capacity = 2u + count + 3u * records;
    LispValue packed = lisp_alloc(world, LISP_BYTES, capacity + 1u);
    LispValue *raw = lisp_object(world, packed, LISP_BYTES);
    if (raw == NULL) {
        return LISP_NIL;
    }
    raw[0] = capacity * 4u;
    raw[1] = count;
    raw[2] = records;
    uint32_t *fixup = raw + 3 + count;
    for (uint32_t i = 0; i < count; i++) {
        lisp_take(world, &words, &token);
        if ((token & 3u) == 0) {
            raw[3 + i] = (uint32_t)lisp_number(token);
        } else {
            if (!unpack_fixup(world, token, fixup, i)) {
                return lisp_error(world, "program-error: invalid native block operand");
            }
            raw[3 + i] = 0;
            fixup += 3;
        }
    }
    return packed;
}

static bool emit_block(LispWorld *world, ModuleBuffer *out, ModuleBuffer *relocs, LispValue block)
{
    const LispValue *data = lisp_object(world, block, LISP_BYTES);
    if (data == NULL || data[0] < 12) {
        return false;
    }
    uint32_t words = data[1], records = data[2];
    if (words == 0 || words > MODULE_BLOCK_LIMIT || records > words ||
        data[0] != (2u + words + 3u * records) * 4u) {
        return false;
    }
    return module_emit_block(out, relocs, data + 3, words, records);
}

static bool records(LispWorld *world, const LispValue *blocks, uint32_t count, ModuleBuffer *out)
{
    ModuleBuffer entries = {0};
    ModuleBuffer relocs = {0};
    bool ok = true;
    for (uint32_t i = 0; i < count; i++) {
        uint32_t offset = out->size - MODULE_HEADER_WORDS * 4u;
        if (!module_put(&entries, offset) || !emit_block(world, out, &relocs, blocks[i])) {
            ok = false;
            break;
        }
    }
    if (ok) {
        uint32_t code_bytes = out->size - MODULE_HEADER_WORDS * 4u;
        const uint8_t zero[2] = {0};
        module_patch(out, 4u * MODULE_CODE_BYTES, code_bytes);
        module_patch(out, 4u * MODULE_RELOCS, relocs.size / 12u);
        ok = module_bytes(out, zero, (0u - code_bytes) & 3u) &&
             module_bytes(out, entries.bytes, entries.size) &&
             module_bytes(out, relocs.bytes, relocs.size);
    }
    free(entries.bytes);
    free(relocs.bytes);
    return ok;
}

bool module_encode(LispWorld *world, LispValue value, ModuleBuffer *out)
{
    const LispValue *emission = lisp_object(world, value, LISP_VECTOR);
    if (emission == NULL || (emission[0] != 7 && emission[0] != 9)) {
        return false;
    }
    const LispValue *blocks = lisp_object(world, emission[1], LISP_VECTOR);
    const LispValue *literals = lisp_object(world, emission[3], LISP_VECTOR);
    uint32_t count, constants;
    if (blocks == NULL || literals == NULL || !module_natural(emission[2], &count) || count == 0 ||
        count > blocks[0] || count > MODULE_ENTRIES_LIMIT ||
        !module_natural(emission[4], &constants) || constants > literals[0] ||
        constants >= MODULE_LITERALS_LIMIT) {
        return false;
    }
    const uint32_t header[MODULE_HEADER_WORDS] = {
        MODULE_MAGIC, MODULE_VERSION, MODULE_ISA, 0, count, 0, constants + 1u, 0};
    for (uint32_t i = 0; i < MODULE_HEADER_WORDS; i++) {
        if (!module_put(out, header[i])) {
            return false;
        }
    }
    if (!records(world, blocks + 1, count, out)) {
        return false;
    }
    uint32_t payload_start = out->size;
    if (!module_literals_write(world, out, literals + 1, constants, emission[6])) {
        return false;
    }
    module_patch(out, 4u * MODULE_PAYLOAD, out->size - payload_start);
    return true;
}

/* The compiler passes the enclosing form only for diagnostics. Older compiled
 * compilers call these primitives without that optional argument. */
static LispValue form_error(LispWorld *world, LispValue context, const char *fallback)
{
    static const struct {
        const char *form, *message;
    } hints[] = {
        {"IF", "program-error: Write (if test yes no). You can leave out the no choice."},
        {"QUOTE", "program-error: QUOTE takes one value, as in (quote red)"},
        {"SETQ", "program-error: SETQ needs a value after each name"},
        {"LET", "program-error: Put LET bindings in a list, like ((x 1) (y 2))"},
        {"BINDING", "program-error: Give a binding a name and at most one starting value"},
        {"DUPLICATE-LET", "program-error: Each name in one LET must be different"},
        {"COND", "program-error: Each COND choice needs its own list, like (test result)"},
        {"PARAMETER", "program-error: Each function input needs a different name"},
    };
    for (uint32_t i = 0; i < sizeof(hints) / sizeof(hints[0]); i++) {
        if (lisp_named(world, context, hints[i].form)) {
            return lisp_error(world, hints[i].message);
        }
    }
    return lisp_error(world, fallback);
}

LispValue lisp_compiler_error(LispWorld *world, const char *name, LispValue arguments)
{
    (void)name;
    LispValue context = LISP_NIL;
    if (arguments != LISP_NIL) {
        lisp_take(world, &arguments, &context);
    }
    return form_error(world, context, "program-error: outside the native compiler seed subset");
}

LispValue lisp_compiler_arity(LispWorld *world, const char *name, LispValue arguments)
{
    (void)name;
    LispValue forms, low, high, context = LISP_NIL;
    LispValue site;
    uint32_t count, minimum, maximum;
    if (!lisp_take(world, &arguments, &forms) || !lisp_take(world, &arguments, &low) ||
        !lisp_take(world, &arguments, &high) ||
        (arguments != LISP_NIL && !lisp_take(world, &arguments, &context)) ||
        (arguments != LISP_NIL && !lisp_take(world, &arguments, &site)) ||
        arguments != LISP_NIL || !module_natural(low, &minimum) ||
        !lisp_list_length(world, forms, &count) || count < minimum ||
        (high != LISP_NIL && (!module_natural(high, &maximum) || count > maximum))) {
        return form_error(world, context, "program-error: malformed native compiler form");
    }
    return lisp_fixnum((int32_t)count);
}

LispValue lisp_compiler_binding_name(LispWorld *world, const char *name, LispValue arguments)
{
    (void)name;
    LispValue symbol, site;
    if (!lisp_take(world, &arguments, &symbol) ||
        (arguments != LISP_NIL && !lisp_take(world, &arguments, &site)) || arguments != LISP_NIL ||
        !lisp_bindable(world, symbol)) {
        return lisp_error(world, "program-error: Use a variable name such as TILE here");
    }
    return symbol;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
