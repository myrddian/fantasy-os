/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "band.h"
#include "heap.h"
#include "hash.h"

static bool references(BandGraph *graph, BandBuffer *out, const LispValue *values, uint32_t count)
{
    for (uint32_t i = 0; i < count; i++) {
        if (!band_reference(graph, out, values[i], false)) {
            return false;
        }
    }
    return true;
}

static bool words(BandBuffer *out, const uint32_t *values, uint32_t count)
{
    for (uint32_t i = 0; i < count; i++) {
        if (!band_word(out, values[i])) {
            return false;
        }
    }
    return true;
}

static bool symbol_record(BandGraph *graph, BandBuffer *out, const LispValue *symbol)
{
    return band_reference(graph, out, symbol[LISP_SYM_NAME], false) &&
           band_word(out, symbol[LISP_SYM_PACKAGE]) &&
           band_reference(graph, out, symbol[LISP_SYM_VALUE], true) &&
           band_reference(graph, out, symbol[LISP_SYM_FUNCTION], true) &&
           band_reference(graph, out, symbol[LISP_SYM_MACRO], true) &&
           band_reference(graph, out, symbol[LISP_SYM_PROPERTIES], false) &&
           band_word(out, symbol[LISP_SYM_FLAGS] & LISP_SPECIAL);
}

static bool hash_record(LispWorld *world, BandGraph *graph, BandBuffer *out, const LispValue *table)
{
    uint32_t count = table[LISP_HASH_COUNT];
    LispValue node = table[LISP_HASH_HEAD], entry;
    if (!band_word(out, table[LISP_HASH_TEST]) || !band_word(out, count)) {
        return false;
    }
    for (uint32_t i = 0; i < count; i++) {
        if (!lisp_take(world, &node, &entry)) {
            return false;
        }
        const LispValue *pair = lisp_pair(world, entry);
        if (pair == NULL || !references(graph, out, pair, 2)) {
            return false;
        }
    }
    return node == LISP_NIL;
}

static bool code_record(BandGraph *graph, BandBuffer *out, const LispValue *code)
{
    uint32_t module = band_module_id(graph, (const LispModule *)code[LISP_CODE_MODULE]);
    return module != 0 && band_word(out, module) &&
           words(out, code + LISP_CODE_FIRST, LISP_CODE_CAPTURES - LISP_CODE_FIRST + 1u) &&
           band_reference(graph, out, code[LISP_CODE_CONSTANTS], false) &&
           band_reference(graph, out, code[LISP_CODE_PARAMS], true) &&
           band_reference(graph, out, code[LISP_CODE_TEMPLATES], false);
}

static bool bytes_record(BandBuffer *out, const LispValue *value)
{
    uint32_t size = value[0];
    static const uint8_t zero[3] = {0, 0, 0};
    return band_word(out, size) && band_bytes(out, (const uint8_t *)(value + 1), size) &&
           band_bytes(out, zero, (0u - size) & 3u);
}

static bool payload(LispWorld *world, BandGraph *graph, BandBuffer *out,
                    uint32_t kind, const LispValue *value)
{
    switch (kind) {
    case LISP_SYMBOL:
        return symbol_record(graph, out, value);
    case LISP_STRING:
        return words(out, value, 1u + value[0]);
    case LISP_VECTOR:
        return band_word(out, value[0]) && references(graph, out, value + 1u, value[0]);
    case LISP_BYTES:
        return bytes_record(out, value);
    case LISP_CLOSURE:
    case LISP_STRUCT:
        return band_reference(graph, out, value[0], false) && band_word(out, value[1]) &&
               references(graph, out, value + 2u, value[1]);
    case LISP_CELL:
    case LISP_BUILTIN:
    case LISP_METHOD_BODY:
        return references(graph, out, value, 1);
    case LISP_STRUCT_DESCRIPTOR:
    case LISP_CONDITION:
        return references(graph, out, value, 3);
    case LISP_HASH:
        return hash_record(world, graph, out, value);
    case LISP_FIXED:
        return band_word(out, value[0]);
    case LISP_NATIVE_CODE:
        return code_record(graph, out, value);
#ifdef LISP_DEVICE_BRIDGE
    case LISP_DEVICE_HANDLE:
        lisp_error(world, "storage-condition: world reaches an unsaveable device handle");
        return false;
#endif
    default:
        lisp_error(world, "storage-condition: world reaches an unsaveable object");
        return false;
    }
}

bool band_write_object(LispWorld *world, BandGraph *graph, BandBuffer *out, uint32_t index)
{
    LispValue value = graph->values[index];
    const LispValue *pair = lisp_pair(world, value);
    const LispValue *record = pair == NULL ? lisp_object_record(world, value) : NULL;
    if (record == NULL && pair == NULL) {
        return false;
    }
    uint32_t kind = record == NULL ? MODULE_CONS : record[0] & 255u;
    if (!band_word(out, index + 1u) || !band_word(out, kind) || !band_word(out, 0)) {
        return false;
    }
    uint32_t start = out->size;
    bool ok = pair != NULL ? references(graph, out, pair, 2)
                           : payload(world, graph, out, kind, record + 2);
    if (ok) {
        band_patch(out, start - 4u, out->size - start);
    }
    return ok;
}

static bool write_graph(LispWorld *world, BandGraph *graph, BandBuffer *out, const LispValue *roots)
{
    if (!references(graph, out, roots, BAND_ROOTS)) {
        return false;
    }
    for (uint32_t i = 0; i < graph->count; i++) {
        LISP_POLL_EVERY(i, 15u);
        if (!band_write_object(world, graph, out, i)) {
            return false;
        }
    }
    for (uint32_t i = 0; i < graph->module_count; i++) {
        const LispModule *module = graph->modules[i];
        if (!band_word(out, i + 1u) || !band_word(out, module->length) ||
            !band_bytes(out, module->bytes, module->length)) {
            return false;
        }
    }
    return true;
}

bool band_encode(LispWorld *world, BandBuffer *out, uint32_t generation, LispValue entry,
                 LispValue compiler)
{
    uint32_t header[8] = {BAND_MAGIC, BAND_VERSION, MODULE_ISA, generation, 0, 0, 0, 0};
    LispValue roots[BAND_ROOTS] = {LISP_NIL, LISP_NIL, entry, compiler};
    BandGraph graph = {0};
    uint32_t mark = lisp_root_mark(world);
    bool ok = lisp_root_push(world, roots, BAND_ROOTS) && band_intern_vectors(world, roots) &&
              words(out, header, 8) && write_graph(world, &graph, out, roots);
    lisp_root_restore(world, mark);
    if (ok) {
        band_patch(out, 16, out->size - BAND_HEADER);
        band_patch(out, 20, graph.count);
        band_patch(out, 24, graph.module_count);
        uint32_t crc = band_crc(out->bytes, out->size);
        ok = band_word(out, crc) && band_word(out, BAND_END);
    }
    band_graph_free(&graph);
    return ok;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
