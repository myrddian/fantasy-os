/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "module.h"
#include "fixed.h"

#include <stdlib.h>
#include <string.h>

typedef struct LiteralTable {
    LispValue *items;
    uint32_t count;
} LiteralTable;

static bool read_reference(ModuleReader *in, const LiteralTable *table, LispValue *out)
{
    uint32_t kind, value;
    if (!module_get(in, &kind) || !module_get(in, &value)) {
        return false;
    }
    if (kind == MODULE_IMMEDIATE &&
        ((value & 3u) == 0 || value == LISP_NIL || value == LISP_TRUE || lisp_is_char(value))) {
        *out = value;
        return true;
    }
    if (kind == MODULE_OBJECT && value != 0 && value <= table->count) {
        *out = table->items == NULL ? LISP_NIL : table->items[value - 1u];
        return true;
    }
    return false;
}

static bool next_record(ModuleReader *in, uint32_t i, uint32_t *kind, ModuleReader *value)
{
    uint32_t id, bytes;
    const uint8_t *data;
    if (!module_get(in, &id) || id != i + 1u || !module_get(in, kind) ||
        !module_get(in, &bytes) || (bytes & 3u) != 0 || !module_chunk(in, &data, bytes)) {
        return false;
    }
    value->bytes = data;
    value->size = bytes;
    value->offset = 0;
    return true;
}

static bool name_bytes(ModuleReader *in, uint32_t *package, const uint8_t **name, uint32_t *size)
{
    if (!module_get(in, package) || (*package != LISP_USER_PACKAGE &&
                                    *package != LISP_KEYWORD_PACKAGE) ||
        !module_get(in, size) || *size > LISP_LINE ||
        !module_chunk(in, name, (*size + 3u) & ~3u) || in->offset != in->size) {
        return false;
    }
    for (uint32_t i = 0; i < ((*size + 3u) & ~3u); i++) {
        if (i < *size ? (*name)[i] == 0 : (*name)[i] != 0) {
            return false;
        }
    }
    for (uint32_t i = 0; i < *size;) {
        uint32_t scalar;
        uint32_t width = lisp_utf8_decode((const char *)*name + i, *size - i, &scalar);
        if (width == 0) {
            return false;
        }
        i += width;
    }
    return *package != LISP_USER_PACKAGE ||
           !((*size == 3u && memcmp(*name, "NIL", 3u) == 0) ||
             (*size == 1u && (*name)[0] == 'T'));
}

static LispValue read_name(LispWorld *world, ModuleReader *in)
{
    const uint8_t *name;
    uint32_t package, size;
    if (!name_bytes(in, &package, &name, &size)) {
        return LISP_NIL;
    }
    return package == LISP_USER_PACKAGE ? lisp_intern(world, (const char *)name, size)
                                        : lisp_keyword(world, (const char *)name, size);
}

static LispValue allocate_record(LispWorld *world, uint32_t kind, ModuleReader *in)
{
    if (kind == MODULE_CONS) {
        return in->size == 16 ? lisp_cons(world, LISP_NIL, LISP_NIL) : LISP_NIL;
    }
    if (kind == MODULE_SYMBOL_NAME) {
        return read_name(world, in);
    }
    uint32_t size;
    if (kind == LISP_FIXED) {
        return in->size == 4u && module_get(in, &size) ? lisp_fixed_box(world, size) : LISP_NIL;
    }
    if ((kind != LISP_VECTOR && kind != LISP_STRING && kind != LISP_BYTES) ||
        !module_get(in, &size) || size > MODULE_SIZE_LIMIT) {
        return LISP_NIL;
    }
    uint32_t words = kind == LISP_BYTES ? (size + 3u) / 4u : size;
    uint32_t bytes = kind == LISP_VECTOR ? words * 8u : words * 4u;
    if (bytes != in->size - in->offset) {
        return LISP_NIL;
    }
    LispValue value = lisp_alloc(world, kind, words + 1u);
    LispValue *payload = lisp_object(world, value, kind);
    if (payload != NULL) {
        payload[0] = size;
        if (kind == LISP_VECTOR) {
            for (uint32_t i = 0; i < size; i++) {
                payload[i + 1u] = LISP_NIL;
            }
        }
    }
    return value;
}

static bool read_literal_bytes(ModuleReader *in, uint32_t count, const uint8_t **bytes)
{
    uint32_t padded = (count + 3u) & ~3u;
    if (!module_chunk(in, bytes, padded) || in->offset != in->size) {
        return false;
    }
    for (uint32_t i = count; i < padded; i++) {
        if ((*bytes)[i] != 0) {
            return false;
        }
    }
    return true;
}

static bool fill_record(LispWorld *world, uint32_t kind, ModuleReader *in, const LiteralTable *table,
                        LispValue value)
{
    if (kind == MODULE_SYMBOL_NAME || kind == LISP_FIXED) {
        return true;
    }
    if (kind == MODULE_CONS) {
        LispValue *pair = lisp_pair(world, value);
        LispValue car, cdr;
        if (!read_reference(in, table, &car) || !read_reference(in, table, &cdr)) {
            return false;
        }
        lisp_store(world, &pair[0], car);
        lisp_store(world, &pair[1], cdr);
        return true;
    }
    LispValue *data = lisp_object(world, value, kind);
    uint32_t length;
    if (!module_get(in, &length)) {
        return false;
    }
    if (kind == LISP_BYTES) {
        const uint8_t *p;
        if (!read_literal_bytes(in, length, &p)) {
            return false;
        }
        memcpy(data + 1, p, (length + 3u) & ~3u);
        return true;
    }
    for (uint32_t i = 0; i < length; i++) {
        LispValue item;
        if (kind == LISP_STRING) {
            if (!module_get(in, &item) || !lisp_scalar_valid(item)) {
                return false;
            }
        } else if (!read_reference(in, table, &item)) {
            return false;
        }
        if (kind == LISP_VECTOR) {
            lisp_store(world, &data[1u + i], item);
        } else {
            data[1u + i] = item;
        }
    }
    return true;
}

static bool read_graph(LispWorld *world, const ModuleView *module, LispValue *out,
                       LiteralTable *table, ModuleReader objects)
{
    ModuleReader records = objects;
    for (uint32_t i = 0; i < table->count; i++) {
        uint32_t kind;
        ModuleReader raw;
        if (!next_record(&records, i, &kind, &raw)) {
            return false;
        }
        lisp_store(world, &table->items[i], allocate_record(world, kind, &raw));
        if (table->items[i] == LISP_NIL) {
            return false;
        }
    }
    if (records.offset != records.size) {
        return false;
    }
    for (uint32_t i = 0; i < table->count; i++) {
        uint32_t kind;
        ModuleReader raw;
        if (!next_record(&objects, i, &kind, &raw) ||
            !fill_record(world, kind, &raw, table, table->items[i])) {
            return false;
        }
    }
    ModuleReader roots = {module->payload, module->literal_count * 8u, 0};
    for (uint32_t i = 0; i < module->literal_count; i++) {
        LispValue item;
        if (!read_reference(&roots, table, &item)) {
            return false;
        }
        lisp_store(world, &out[i], item);
    }
    return true;
}

bool module_literals_read(LispWorld *world, const ModuleView *module, LispValue *values)
{
    ModuleReader in = {module->payload, module->payload_size, module->literal_count * 8u};
    LiteralTable table;
    if (in.offset > in.size || !module_get(&in, &table.count) || table.count > MODULE_OBJECTS_LIMIT) {
        return false;
    }
    table.items = malloc((table.count + 1u) * sizeof(LispValue));
    if (table.items == NULL) {
        return false;
    }
    for (uint32_t i = 0; i < table.count; i++) {
        table.items[i] = LISP_NIL;
    }
    uint32_t mark = lisp_root_mark(world);
    bool ok = lisp_root_push(world, table.items, table.count) &&
              read_graph(world, module, values, &table, in);
    lisp_root_restore(world, mark);
    free(table.items);
    return ok;
}

static bool check_literal(uint32_t kind, ModuleReader in, const LiteralTable *table)
{
    uint32_t count = 2;
    if (kind == MODULE_SYMBOL_NAME) {
        const uint8_t *name;
        uint32_t package;
        return name_bytes(&in, &package, &name, &count);
    }
    if (kind == LISP_FIXED) {
        return in.size == 4u;
    }
    if (kind != MODULE_CONS && (!module_get(&in, &count) || count > MODULE_SIZE_LIMIT)) {
        return false;
    }
    if (kind == LISP_BYTES) {
        const uint8_t *bytes;
        return read_literal_bytes(&in, count, &bytes);
    }
    if (kind != MODULE_CONS && kind != LISP_VECTOR && kind != LISP_STRING) {
        return false;
    }
    if (in.size - in.offset != count * (kind == LISP_STRING ? 4u : 8u)) {
        return false;
    }
    for (uint32_t i = 0; i < count; i++) {
        LispValue value;
        if (kind == LISP_STRING ? (!module_get(&in, &value) || !lisp_scalar_valid(value))
                                : !read_reference(&in, table, &value)) {
            return false;
        }
    }
    return true;
}

bool module_literals_check(const ModuleView *module)
{
    ModuleReader in = {module->payload, module->payload_size, module->literal_count * 8u};
    LiteralTable table = {NULL, 0};
    if (in.offset > in.size || !module_get(&in, &table.count) || table.count > MODULE_OBJECTS_LIMIT) {
        return false;
    }
    ModuleReader roots = {module->payload, module->literal_count * 8u, 0};
    for (uint32_t i = 0; i < module->literal_count; i++) {
        LispValue value;
        if (!read_reference(&roots, &table, &value)) {
            return false;
        }
    }
    for (uint32_t i = 0; i < table.count; i++) {
        uint32_t kind;
        ModuleReader data;
        if (!next_record(&in, i, &kind, &data) || !check_literal(kind, data, &table)) {
            return false;
        }
    }
    return in.offset == in.size;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
