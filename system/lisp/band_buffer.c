/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "band.h"

#include <stdlib.h>
#include <string.h>

bool band_bytes(BandBuffer *out, const uint8_t *bytes, uint32_t count)
{
    if (count > BAND_LIMIT - out->size) {
        return false;
    }
    uint32_t needed = out->size + count;
    if (needed > out->capacity) {
        uint32_t capacity = out->capacity == 0 ? 4096u : out->capacity;
        while (capacity < needed) {
            capacity *= 2u;
        }
        uint8_t *grown = realloc(out->bytes, capacity);
        if (grown == NULL) {
            return false;
        }
        out->bytes = grown;
        out->capacity = capacity;
    }
    if (count != 0) {
        memcpy(out->bytes + out->size, bytes, count);
    }
    out->size = needed;
    return true;
}

static void write_word(uint8_t *bytes, uint32_t word)
{
    for (uint32_t i = 0; i < 4u; i++) {
        bytes[i] = (uint8_t)(word >> (8u * i));
    }
}

bool band_word(BandBuffer *out, uint32_t word)
{
    uint8_t bytes[4];
    write_word(bytes, word);
    return band_bytes(out, bytes, sizeof bytes);
}

void band_patch(BandBuffer *out, uint32_t offset, uint32_t word)
{
    write_word(out->bytes + offset, word);
}

uint32_t band_crc(const uint8_t *bytes, uint32_t count)
{
    /* Four shifts with the reflected CRC-32 polynomial 0xedb88320 per entry. */
    static const uint32_t nibble[16] = {
        0x00000000u, 0x1db71064u, 0x3b6e20c8u, 0x26d930acu,
        0x76dc4190u, 0x6b6b51f4u, 0x4db26158u, 0x5005713cu,
        0xedb88320u, 0xf00f9344u, 0xd6d6a3e8u, 0xcb61b38cu,
        0x9b64c2b0u, 0x86d3d2d4u, 0xa00ae278u, 0xbdbdf21cu
    };
    uint32_t crc = 0xffffffffu;
    for (uint32_t i = 0; i < count; i++) {
        LISP_POLL_EVERY(i, 1023u);
        crc ^= bytes[i];
        crc = (crc >> 4u) ^ nibble[crc & 15u];
        crc = (crc >> 4u) ^ nibble[crc & 15u];
    }
    return ~crc;
}

bool band_image(const BandBuffer *file, BandImage *image)
{
    if (file->size < BAND_HEADER + BAND_ROOTS * 8u + BAND_FOOTER ||
        file->size > BAND_LIMIT || (file->size & 3u) != 0) {
        return false;
    }
    const uint8_t *bytes = file->bytes;
    uint32_t checked = file->size - BAND_FOOTER;
    uint32_t payload = checked - BAND_HEADER;
    image->generation = module_word(bytes + 12u);
    image->objects = module_word(bytes + 20u);
    image->modules = module_word(bytes + 24u);
    if (module_word(bytes) != BAND_MAGIC || module_word(bytes + 4u) != BAND_VERSION ||
        module_word(bytes + 8u) != MODULE_ISA || image->generation == 0 ||
        module_word(bytes + 16u) != payload || module_word(bytes + 28u) != 0 ||
        image->objects > payload / 12u || image->modules > payload / 8u ||
        module_word(bytes + checked + 4u) != BAND_END ||
        module_word(bytes + checked) != band_crc(bytes, checked)) {
        return false;
    }
    image->data.bytes = bytes + BAND_HEADER;
    image->data.size = payload;
    image->data.offset = 0;
    return true;
}

bool band_record(ModuleReader *in, uint32_t expect, BandRecord *out)
{
    uint32_t id, size;
    const uint8_t *bytes;
    if (!module_get(in, &id) || id != expect || !module_get(in, &out->kind) ||
        !module_get(in, &size) || (size & 3u) != 0 || !module_chunk(in, &bytes, size)) {
        return false;
    }
    out->data.bytes = bytes;
    out->data.size = size;
    out->data.offset = 0;
    return true;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
