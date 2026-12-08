/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "band.h"
#include "hash.h"

#include <string.h>

static bool sequence_words(const BandRecord *record, uint32_t extra, uint32_t wire_word,
                           uint32_t *words)
{
    uint32_t size = record->data.size;
    if (size < extra) {
        return false;
    }
    uint32_t count = module_word(record->data.bytes + extra - 4u);
    if ((size - extra) / wire_word != count || (size - extra) % wire_word != 0) {
        return false;
    }
    *words = (extra == 12u ? 2u : 1u) + count;
    return true;
}

static bool byte_words(const BandRecord *record, uint32_t *words)
{
    if (record->data.size < 4u) {
        return false;
    }
    uint32_t size = module_word(record->data.bytes);
    if (size > BAND_LIMIT || record->data.size != 4u + ((size + 3u) & ~3u)) {
        return false;
    }
    *words = 1u + (size + 3u) / 4u;
    return true;
}

static bool hash_words(const BandRecord *record, uint32_t *words)
{
    uint32_t size = record->data.size;
    const uint8_t *bytes = record->data.bytes;
    if (size < 8u || (size - 8u) % 16u != 0 ||
        module_word(bytes + 4u) != (size - 8u) / 16u || module_word(bytes) > LISP_HASH_EQUAL) {
        return false;
    }
    *words = LISP_HASH_FIELDS;
    return true;
}

static bool object_words(const BandRecord *record, uint32_t *words)
{
    uint32_t size = record->data.size;
    switch (record->kind) {
    case LISP_SYMBOL:
        *words = LISP_SYM_FIELDS;
        return size == 48u;
    case LISP_STRING:
        return sequence_words(record, 4, 4, words);
    case LISP_VECTOR:
        return sequence_words(record, 4, 8, words);
    case LISP_BYTES:
        return byte_words(record, words);
    case LISP_CLOSURE:
    case LISP_STRUCT:
        return sequence_words(record, 12, 8, words);
    case LISP_CELL:
    case LISP_METHOD_BODY:
    case LISP_BUILTIN:
        *words = 1;
        return size == 8u;
    case LISP_STRUCT_DESCRIPTOR:
    case LISP_CONDITION:
        *words = 3;
        return size == 24u;
    case LISP_HASH:
        return hash_words(record, words);
    case LISP_FIXED:
        *words = 1;
        return size == 4u;
    case LISP_NATIVE_CODE:
        *words = LISP_CODE_FIELDS;
        return size == 48u;
    default:
        return false;
    }
}

bool band_allocate(BandLoad *load, const BandRecord *record, LispValue *value)
{
    LispWorld *world = load->world;
    if (record->kind == MODULE_CONS) {
        if (record->data.size != 16u) {
            return false;
        }
        *value = lisp_cons(world, LISP_NIL, LISP_NIL);
    } else {
        uint32_t words;
        if (!object_words(record, &words)) {
            return false;
        }
        *value = lisp_alloc(world, record->kind, words);
    }
    return world->error == NULL;
}

static bool read_refs(BandLoad *load, ModuleReader *in, LispValue *dest, uint32_t count)
{
    for (uint32_t i = 0; i < count; i++) {
        if (!band_read_value(load, in, false, &dest[i])) {
            return false;
        }
    }
    return true;
}

static bool read_symbol(BandLoad *load, ModuleReader *in, LispValue *symbol)
{
    return band_read_value(load, in, false, &symbol[LISP_SYM_NAME]) &&
           module_get(in, &symbol[LISP_SYM_PACKAGE]) &&
           symbol[LISP_SYM_PACKAGE] <= LISP_KEYWORD_PACKAGE &&
           band_read_value(load, in, true, &symbol[LISP_SYM_VALUE]) &&
           band_read_value(load, in, true, &symbol[LISP_SYM_FUNCTION]) &&
           band_read_value(load, in, true, &symbol[LISP_SYM_MACRO]) &&
           band_read_value(load, in, false, &symbol[LISP_SYM_PROPERTIES]) &&
           module_get(in, &symbol[LISP_SYM_FLAGS]) &&
           (symbol[LISP_SYM_FLAGS] & ~LISP_SPECIAL) == 0;
}

static bool read_string(ModuleReader *in, LispValue *string)
{
    if (!module_get(in, &string[0])) {
        return false;
    }
    for (uint32_t i = 1; i <= string[0]; i++) {
        if (!module_get(in, &string[i]) || !lisp_scalar_valid(string[i])) {
            return false;
        }
    }
    return true;
}

static bool read_bytes(ModuleReader *in, LispValue *value)
{
    const uint8_t *bytes, *padding;
    if (!module_get(in, &value[0]) || !module_chunk(in, &bytes, value[0])) {
        return false;
    }
    uint32_t pad = (0u - value[0]) & 3u;
    if (!module_chunk(in, &padding, pad)) {
        return false;
    }
    for (uint32_t i = 0; i < pad; i++) {
        if (padding[i] != 0) {
            return false;
        }
    }
    memcpy(value + 1, bytes, value[0]);
    return true;
}

static bool read_code(BandLoad *load, ModuleReader *in, LispValue *code)
{
    for (uint32_t i = LISP_CODE_MODULE; i <= LISP_CODE_CAPTURES; i++) {
        if (!module_get(in, &code[i])) {
            return false;
        }
    }
    return band_read_value(load, in, false, &code[LISP_CODE_CONSTANTS]) &&
           band_read_value(load, in, true, &code[LISP_CODE_PARAMS]) &&
           band_read_value(load, in, false, &code[LISP_CODE_TEMPLATES]);
}

static bool read_header(BandLoad *load, const BandRecord *record, LispValue *value)
{
    ModuleReader in = record->data;
    switch (record->kind) {
    case LISP_SYMBOL:
        return read_symbol(load, &in, value);
    case LISP_STRING:
        return read_string(&in, value);
    case LISP_VECTOR:
        return module_get(&in, &value[0]) && read_refs(load, &in, value + 1u, value[0]);
    case LISP_BYTES:
        return read_bytes(&in, value);
    case LISP_CLOSURE:
    case LISP_STRUCT:
        return band_read_value(load, &in, false, &value[0]) &&
               module_get(&in, &value[1]) && read_refs(load, &in, value + 2u, value[1]);
    case LISP_CELL:
    case LISP_METHOD_BODY:
    case LISP_BUILTIN:
        return read_refs(load, &in, value, 1);
    case LISP_STRUCT_DESCRIPTOR:
    case LISP_CONDITION:
        return read_refs(load, &in, value, 3);
    case LISP_HASH:
        /* All keys must be initialized before the bucket index is rebuilt. */
        return lisp_hash_initialize(load->world, value, module_word(in.bytes));
    case LISP_FIXED:
        return module_get(&in, &value[0]);
    case LISP_NATIVE_CODE:
        return read_code(load, &in, value);
    default:
        return false;
    }
}

bool band_fill(BandLoad *load, const BandRecord *record, LispValue value)
{
    if (record->kind == MODULE_CONS) {
        LispValue *pair = lisp_pair(load->world, value);
        ModuleReader in = record->data;
        return pair != NULL && read_refs(load, &in, pair, 2);
    }
    LispValue *object = lisp_object(load->world, value, record->kind);
    return object != NULL && read_header(load, record, object);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
