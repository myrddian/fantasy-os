/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "module.h"

#include <stdlib.h>
#include <string.h>

static bool reserve_bytes(ModuleBuffer *out, uint32_t extra)
{
    if (extra > MODULE_SIZE_LIMIT - out->size) {
        return false;
    }
    uint32_t required = out->size + extra;
    if (required <= out->capacity) {
        return true;
    }
    uint32_t capacity = out->capacity == 0 ? 1024u : out->capacity;
    while (capacity < required) {
        capacity *= 2u;
    }
    uint8_t *bytes = realloc(out->bytes, capacity);
    if (bytes == NULL) {
        return false;
    }
    out->bytes = bytes;
    out->capacity = capacity;
    return true;
}

bool module_bytes(ModuleBuffer *out, const uint8_t *bytes, uint32_t count)
{
    if (!reserve_bytes(out, count)) {
        return false;
    }
    if (count != 0) {
        memcpy(out->bytes + out->size, bytes, count);
    }
    out->size += count;
    return true;
}

static void put_word(uint8_t *p, uint32_t word)
{
    for (uint32_t i = 0; i < 4; i++) {
        p[i] = (uint8_t)(word >> (8u * i));
    }
}

bool module_put(ModuleBuffer *out, uint32_t word)
{
    if (!reserve_bytes(out, 4)) {
        return false;
    }
    put_word(out->bytes + out->size, word);
    out->size += 4;
    return true;
}

void module_patch(ModuleBuffer *out, uint32_t offset, uint32_t word)
{
    put_word(out->bytes + offset, word);
}

uint32_t module_word(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

bool module_chunk(ModuleReader *in, const uint8_t **bytes, uint32_t count)
{
    if (count > in->size - in->offset) {
        return false;
    }
    *bytes = in->bytes + in->offset;
    in->offset += count;
    return true;
}

bool module_get(ModuleReader *in, uint32_t *word)
{
    const uint8_t *p;
    if (!module_chunk(in, &p, 4)) {
        return false;
    }
    *word = module_word(p);
    return true;
}

bool module_natural(LispValue value, uint32_t *word)
{
    if ((value & 3u) != 0 || lisp_number(value) < 0) {
        return false;
    }
    *word = (uint32_t)lisp_number(value);
    return true;
}

bool module_scalar(uint32_t scalar)
{
    return scalar <= 0x10ffffu && (scalar < 0xd800u || scalar > 0xdfffu);
}

static bool code_padding(ModuleReader *reader, uint32_t size)
{
    const uint8_t *bytes;
    return (size & 3u) == 0 ||
           (module_chunk(reader, &bytes, 2u) && bytes[0] == 0 && bytes[1] == 0);
}

bool module_view(const ModuleBuffer *buffer, ModuleView *out)
{
    uint32_t header[MODULE_HEADER_WORDS];
    ModuleReader in = {buffer->bytes, buffer->size, 0};
    for (uint32_t i = 0; i < MODULE_HEADER_WORDS; i++) {
        if (!module_get(&in, &header[i])) {
            return false;
        }
    }
    out->code_bytes = header[MODULE_CODE_BYTES];
    out->entry_count = header[MODULE_ENTRIES];
    out->reloc_count = header[MODULE_RELOCS];
    out->literal_count = header[MODULE_LITERALS];
    out->payload_size = header[MODULE_PAYLOAD];
    return header[MODULE_HEADER_MAGIC] == MODULE_MAGIC &&
           header[MODULE_HEADER_VERSION] == MODULE_VERSION &&
           header[MODULE_HEADER_ISA] == MODULE_ISA &&
           out->code_bytes != 0 && (out->code_bytes & 1u) == 0 &&
           out->code_bytes <= MODULE_SIZE_LIMIT &&
           out->entry_count != 0 && out->entry_count <= MODULE_ENTRIES_LIMIT &&
           out->reloc_count <= out->code_bytes / MODULE_LONG &&
           out->literal_count != 0 && out->literal_count <= MODULE_LITERALS_LIMIT &&
           module_chunk(&in, &out->code, out->code_bytes) && code_padding(&in, out->code_bytes) &&
           module_chunk(&in, &out->entries, out->entry_count * 4u) &&
           module_chunk(&in, &out->relocs, out->reloc_count * 12u) &&
           module_chunk(&in, &out->payload, out->payload_size) && in.offset == in.size;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
