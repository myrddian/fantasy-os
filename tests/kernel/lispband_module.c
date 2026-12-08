/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "lispband_module.h"
#include "fixed.h"

#include <stdlib.h>

/* Native fixture blocks use the same slot and return bridges as compiled C32M code. */
static const uint16_t captured_block[] = {
    0x0330, 0x0233, 0x0133, 0x0033, /* Save world, process and frame. */
    0x0032, 0x0232, 0x0101,         /* Prepare writing slot 1. */
    0x0032, 0x0232, 0x0001, 0x01fe, 0, 0, 0x002e, /* Read lexical slot 0. */
    0x01fe, 0, 0, 0x002e,           /* Write slot 1. */
    0x0032, 0x0232, 0x0101, 0x01fe, 0, 0, 0x002e, /* Return slot 1. */
    0x0031, 0x0011
};

static bool fixture_reloc(ModuleBuffer *image, uint32_t destination, uint32_t kind, uint32_t target)
{
    return module_put(image, destination) && module_put(image, kind) &&
           module_put(image, target);
}

static bool fixture_words(ModuleBuffer *image, const uint32_t *words, uint32_t count)
{
    for (uint32_t i = 0; i < count; i++) {
        if (!module_put(image, words[i])) {
            return false;
        }
    }
    return true;
}

static bool fixture_slots(ModuleBuffer *image, const uint16_t *slots, uint32_t bytes)
{
    for (uint32_t i = 0; i < bytes / 2u; i++) {
        uint8_t slot[] = {(uint8_t)slots[i], (uint8_t)(slots[i] >> 8)};
        if (!module_bytes(image, slot, sizeof slot)) {
            return false;
        }
    }
    return true;
}

static bool native_module(ModuleBuffer *image, LispWorld *world, const char *declarations,
                          LispValue answer, uint32_t count, enum BandFixtureShape shape)
{
    bool capture = shape == BAND_FIXTURE_CAPTURE;
    bool literal = shape == BAND_FIXTURE_LITERAL;
    uint32_t value = literal ? 0 : answer;
    const uint16_t block[] = {
        0x0330, 0x0233, 0x0133, 0x0033, /* Save world, process and frame. */
        0x0032, 0x0232, 0x0001, 0x01fe, (uint16_t)value, (uint16_t)(value >> 16),
        0x01fe, 0, 0, 0x002e, /* Write slot 0. */
        0x0032, 0x0232, 0x0001, 0x01fe, 0, 0, 0x002e, /* Return slot 0. */
        0x0031, 0x0011
    };
    uint32_t block_bytes = sizeof block;
    uint32_t plain = capture ? count - 1u : count;
    uint32_t captured = capture ? sizeof captured_block : 0;
    uint32_t code_bytes = block_bytes * plain + captured;
    uint32_t header[] = {
        MODULE_MAGIC, MODULE_VERSION, MODULE_ISA, code_bytes, count,
        plain * (literal ? 3u : 2u) + (capture ? 3u : 0u), literal ? 2u : 1u, 0
    };
    if (!fixture_words(image, header, sizeof header / sizeof header[0])) {
        return false;
    }
    for (uint32_t i = 0; i < plain; i++) {
        if (!fixture_slots(image, block, block_bytes)) {
            return false;
        }
    }
    const uint16_t zero[] = {0};
    if (!fixture_slots(image, captured_block, captured) ||
        !fixture_slots(image, zero, (0u - code_bytes) & 3u)) {
        return false;
    }
    for (uint32_t i = 0; i < count; i++) {
        if (!module_put(image, i * block_bytes)) {
            return false;
        }
    }
    for (uint32_t i = 0; i < plain; i++) {
        uint32_t offset = i * block_bytes;
        if ((literal && !fixture_reloc(image, offset + 16u, MODULE_LITERAL, 0)) ||
            !fixture_reloc(image, offset + 22u, MODULE_BRIDGE, 1) ||
            !fixture_reloc(image, offset + 36u, MODULE_BRIDGE, 4)) {
            return false;
        }
    }
    uint32_t offset = plain * block_bytes;
    if (capture && (!fixture_reloc(image, offset + 22u, MODULE_BRIDGE, 9) ||
                    !fixture_reloc(image, offset + 30u, MODULE_BRIDGE, 1) ||
                    !fixture_reloc(image, offset + 44u, MODULE_BRIDGE, 4))) {
        return false;
    }
    uint32_t start = image->size;
    LispValue definitions;
    if (literal) {
        LispValue fixed = lisp_fixed_box(world, (uint32_t)lisp_number(answer) << 16);
        answer = lisp_cons(world, fixed, LISP_NIL);
    }
    if (!lisp_read(world, declarations, &definitions) ||
        !module_literals_write(world, image, &answer, literal ? 1u : 0u, definitions)) {
        return false;
    }
    module_patch(image, MODULE_PAYLOAD * 4u, image->size - start);
    return true;
}

LispModule *lispband_install(LispWorld *world, const char *definitions, uint32_t result,
                            uint32_t count, enum BandFixtureShape shape)
{
    ModuleBuffer image = {0};
    LispValue answer = lisp_fixnum((int32_t)result);
    LispModule *module = native_module(&image, world, definitions, answer, count, shape)
                             ? lisp_module_install(world, &image) : NULL;
    free(image.bytes);
    return module;
}

bool lispband_damage_relocation(BandBuffer *file)
{
    BandImage image;
    if (!band_image(file, &image) || image.modules == 0) {
        return false;
    }
    ModuleReader in = image.data;
    in.offset = BAND_ROOTS * 8u;
    for (uint32_t i = 0; i < image.objects; i++) {
        BandRecord record;
        if (!band_record(&in, i + 1u, &record)) {
            return false;
        }
    }
    const uint8_t *bytes;
    uint32_t id, size;
    ModuleView view;
    if (!module_get(&in, &id) || id != 1 || !module_get(&in, &size) ||
        !module_chunk(&in, &bytes, size)) {
        return false;
    }
    ModuleBuffer native = {(uint8_t *)bytes, size, size};
    if (!module_view(&native, &view) || view.reloc_count == 0) {
        return false;
    }
    band_patch(file, (uint32_t)(view.relocs - file->bytes) + 8u, 0xffffffffu);
    return true;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
