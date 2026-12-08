/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "module.h"

#include <stdlib.h>

#define GRAPH_HASH (2u * MODULE_OBJECTS_LIMIT)

static uint32_t graph_id(ModuleGraph *graph, LispValue value)
{
    uint32_t slot = ((value >> 2) * 2654435761u) & (GRAPH_HASH - 1u);
    while (graph->hash[slot] != 0 && graph->keys[graph->hash[slot] - 1u] != value) {
        slot = (slot + 1u) & (GRAPH_HASH - 1u);
    }
    if (graph->hash[slot] == 0 && graph->count < MODULE_OBJECTS_LIMIT) {
        graph->keys[graph->count++] = value;
        graph->hash[slot] = graph->count;
    }
    return graph->hash[slot];
}

static bool emit_reference(ModuleBuffer *out, ModuleGraph *graph, LispValue value)
{
    if ((value & 3u) == 0 || value == LISP_NIL || value == LISP_TRUE || lisp_is_char(value)) {
        return module_put(out, MODULE_IMMEDIATE) && module_put(out, value);
    }
    uint32_t id = graph_id(graph, value);
    return id != 0 && module_put(out, MODULE_OBJECT) && module_put(out, id);
}

static bool emit_sequence(ModuleBuffer *out, ModuleGraph *graph, const LispValue *data,
                          uint32_t kind)
{
    uint32_t size = data[0];
    if (!module_put(out, size)) {
        return false;
    }
    if (kind == LISP_BYTES) {
        return module_bytes(out, (const uint8_t *)(data + 1), (size + 3u) & ~3u);
    }
    for (uint32_t i = 0; i < size; i++) {
        LispValue value = data[i + 1u];
        bool ok = kind == LISP_STRING ? module_scalar(value) && module_put(out, value)
                                      : emit_reference(out, graph, value);
        if (!ok) {
            return false;
        }
    }
    return true;
}

static bool emit_symbol(LispWorld *world, ModuleBuffer *out, const LispValue *data)
{
    uint32_t package = data[LISP_SYM_PACKAGE];
    const LispValue *name = lisp_object(world, data[LISP_SYM_NAME], LISP_STRING);
    char bytes[LISP_LINE];
    uint32_t size;
    if ((package != LISP_USER_PACKAGE && package != LISP_KEYWORD_PACKAGE) || name == NULL ||
        !lisp_utf8_string(name, bytes, sizeof(bytes), &size)) {
        return false;
    }
    uint32_t padded = (size + 3u) & ~3u;
    for (uint32_t i = size; i < padded; i++) {
        bytes[i] = 0;
    }
    return module_put(out, package) && module_put(out, size) && module_bytes(out, (const uint8_t *)bytes, padded);
}

static bool emit_record(LispWorld *world, ModuleBuffer *out, ModuleGraph *graph, uint32_t i)
{
    LispValue value = graph->keys[i];
    uint32_t kind;
    const LispValue *data = lisp_pair(world, value);
    if (data != NULL) {
        kind = MODULE_CONS;
    } else {
        static const uint32_t kinds[] = {LISP_VECTOR, LISP_SYMBOL, LISP_STRING, LISP_BYTES, LISP_FIXED};
        for (uint32_t j = 0; j < sizeof(kinds) / sizeof(kinds[0]); j++) {
            kind = kinds[j];
            data = lisp_object(world, value, kind);
            if (data != NULL) {
                break;
            }
        }
        if (data == NULL) {
            return false;
        }
    }
    uint32_t start = out->size;
    uint32_t encoded_kind = kind == LISP_SYMBOL ? MODULE_SYMBOL_NAME : kind;
    if (!module_put(out, i + 1u) || !module_put(out, encoded_kind) || !module_put(out, 0)) {
        return false;
    }
    bool ok;
    if (kind == MODULE_CONS) {
        ok = emit_reference(out, graph, data[0]) && emit_reference(out, graph, data[1]);
    } else if (kind == LISP_SYMBOL) {
        ok = emit_symbol(world, out, data);
    } else if (kind == LISP_FIXED) {
        ok = module_put(out, data[0]);
    } else {
        ok = emit_sequence(out, graph, data, kind);
    }
    if (ok) {
        module_patch(out, start + 8u, out->size - start - 12u);
    }
    return ok;
}

static bool write_graph(LispWorld *world, ModuleBuffer *out, const LispValue *values, uint32_t count,
                        LispValue metadata, ModuleGraph *graph)
{
    for (uint32_t i = 0; i < count; i++) {
        if (!emit_reference(out, graph, values[i])) {
            return false;
        }
    }
    if (!emit_reference(out, graph, metadata)) {
        return false;
    }
    uint32_t count_offset = out->size;
    if (!module_put(out, 0)) {
        return false;
    }
    for (uint32_t i = 0; i < graph->count; i++) {
        if (!emit_record(world, out, graph, i)) {
            return false;
        }
    }
    module_patch(out, count_offset, graph->count);
    return true;
}

bool module_literals_write(LispWorld *world, ModuleBuffer *out, const LispValue *values,
                           uint32_t count, LispValue metadata)
{
    ModuleGraph graph = {0};
    graph.keys = malloc(MODULE_OBJECTS_LIMIT * sizeof(LispValue));
    graph.hash = calloc(GRAPH_HASH, sizeof(uint32_t));
    bool ok = graph.keys != NULL && graph.hash != NULL &&
              write_graph(world, out, values, count, metadata, &graph);
    free(graph.keys);
    free(graph.hash);
    return ok;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
