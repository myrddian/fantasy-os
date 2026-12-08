/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "band.h"

#include <stdlib.h>

static uint32_t lookup(const BandGraph *graph, LispValue value)
{
    uint32_t mask = graph->capacity - 1u;
    uint32_t position = ((value >> 3u) * 2654435761u) & mask;
    while (graph->ids[position] != 0 &&
           graph->values[graph->ids[position] - 1u] != value) {
        position = (position + 1u) & mask;
    }
    return position;
}

static bool grow_ids(BandGraph *graph)
{
    uint32_t capacity = graph->capacity == 0 ? 256u : graph->capacity * 2u;
    if (capacity > BAND_LIMIT / 4u) {
        return false;
    }
    uint32_t *ids = calloc(capacity, sizeof(*ids));
    if (ids == NULL) {
        return false;
    }
    LispValue *values = realloc(graph->values, capacity / 2u * sizeof(*values));
    if (values == NULL) {
        free(ids);
        return false;
    }
    free(graph->ids);
    graph->ids = ids;
    graph->values = values;
    graph->capacity = capacity;
    for (uint32_t i = 0; i < graph->count; i++) {
        graph->ids[lookup(graph, values[i])] = i + 1u;
    }
    return true;
}

uint32_t band_graph_id(BandGraph *graph, LispValue value)
{
    if (graph->capacity != 0) {
        uint32_t id = graph->ids[lookup(graph, value)];
        if (id != 0) {
            return id;
        }
    }
    if (graph->count == graph->capacity / 2u && !grow_ids(graph)) {
        return 0;
    }
    uint32_t position = lookup(graph, value);
    graph->values[graph->count++] = value;
    graph->ids[position] = graph->count;
    return graph->count;
}

uint32_t band_module_id(BandGraph *graph, const LispModule *module)
{
    if (module == NULL) {
        return 0;
    }
    for (uint32_t i = 0; i < graph->module_count; i++) {
        if (graph->modules[i] == module) {
            return i + 1u;
        }
    }
    if (graph->module_count == graph->module_capacity) {
        uint32_t capacity = graph->module_capacity == 0 ? 16u : graph->module_capacity * 2u;
        const LispModule **modules = realloc(graph->modules, capacity * sizeof(*modules));
        if (modules == NULL) {
            return 0;
        }
        graph->modules = modules;
        graph->module_capacity = capacity;
    }
    graph->modules[graph->module_count++] = module;
    return graph->module_count;
}

void band_graph_free(BandGraph *graph)
{
    free(graph->values);
    free(graph->ids);
    free(graph->modules);
}

static bool immediate(LispValue value, bool binding)
{
    return (value & 3u) == 0 || value == LISP_NIL || value == LISP_TRUE ||
           (binding && value == LISP_UNBOUND) || lisp_is_char(value);
}

bool band_reference(BandGraph *graph, BandBuffer *out, LispValue value, bool binding)
{
    uint32_t tag = value & 3u;
    if (tag == 1u || tag == 2u) {
        uint32_t id = band_graph_id(graph, value);
        return id != 0 && band_word(out, MODULE_OBJECT) && band_word(out, id);
    }
    return immediate(value, binding) && band_word(out, MODULE_IMMEDIATE) && band_word(out, value);
}

bool band_read_value(BandLoad *load, ModuleReader *in, bool binding, LispValue *value)
{
    uint32_t kind, raw;
    if (!module_get(in, &kind) || !module_get(in, &raw)) {
        return false;
    }
    if (kind == MODULE_OBJECT && raw != 0 && raw <= load->object_count) {
        *value = load->values[raw - 1u];
        return true;
    }
    if (kind == MODULE_IMMEDIATE && immediate(raw, binding)) {
        *value = raw;
        return true;
    }
    return false;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
