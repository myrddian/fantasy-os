/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "module.h"

#include <kernel.h>
#include <stdlib.h>
#include <string.h>

static uint32_t pages[2048];
static uint32_t allocated;

int32_t lisp_number(LispValue value)
{
    return (int32_t)value >> 2;
}

uint32_t PagesTakeCode(uint32_t count)
{
    allocated += count;
    return count == 1 ? ((uint32_t)pages + 4095u) & ~4095u : 0;
}

uint32_t module_bridge(uint32_t ordinal)
{
    return ordinal == 1 ? 0x00123456u : 0;
}

static bool begin(ModuleBuffer *image)
{
    const uint32_t header[] = {MODULE_MAGIC, 2, 6, 0, 1, 0, 1, 0};
    for (uint32_t i = 0; i < MODULE_HEADER_WORDS; i++) {
        if (!module_put(image, header[i])) {
            return false;
        }
    }
    return true;
}

static bool short_module(ModuleBuffer *image, ModuleBuffer *relocs)
{
    const uint32_t tokens[] = {
        48, 12, 51, -12, 51, -8, 51, -4, 1, 0, 15, 0, 1, 300, 1, 0, 46, 49, 17,
        11, MODULE_ADDRESS, 17,
        15, MODULE_BRIDGE, 1,
    };
    const uint8_t expected[] = {
        0x30, 3, 0x33, 2, 0x33, 1, 0x33, 0, 0x01, 0, 0x0f, 7,
        0xfe, 0x01, 0x2c, 1, 0, 0, 0xfe, 0x01, 0, 0, 0, 0, 0x2e, 0, 0x31, 0, 0x11, 0,
    };
    if (!begin(image) || !module_emit_block(image, relocs, tokens, 19, 2) ||
        image->size != 32u + sizeof expected || memcmp(image->bytes + 32, expected, sizeof expected) ||
        relocs->size != 12 || module_word(relocs->bytes) != 20) {
        return false;
    }
    module_patch(image, 12, sizeof expected);
    module_patch(image, 20, 1);
    const uint8_t zero[2] = {0};
    return module_bytes(image, zero, sizeof zero) && module_put(image, 0) &&
           module_bytes(image, relocs->bytes, relocs->size);
}

static bool validate_rejections(ModuleBuffer *image)
{
    ModuleView view;
    module_patch(image, 4, 1);
    bool stale = !module_view(image, &view);
    module_patch(image, 4, 2);
    image->bytes[62] = 1;
    bool padding = !module_view(image, &view);
    image->bytes[62] = 0;
    if (!module_view(image, &view)) {
        return false;
    }
    image->bytes[43] = 1; /* Even branch into the long LIT's operand at byte 14. */
    bool target = !module_code_check(&view);
    image->bytes[43] = 7;
    module_patch(image, 68, 18); /* The relocation names the opcode instead of its operand. */
    return stale && padding && target && !module_code_check(&view);
}

static bool long_branch(void)
{
    uint32_t tokens[94];
    tokens[0] = MODULE_JZ;
    tokens[1] = 0;
    for (uint32_t i = 2; i < 90; i += 2) {
        tokens[i] = MODULE_LIT;
        tokens[i + 1u] = 300;
    }
    tokens[90] = MODULE_RET;
    tokens[91] = 1;
    tokens[92] = MODULE_ADDRESS;
    tokens[93] = 90;
    ModuleBuffer out = {0}, relocs = {0};
    bool ok = begin(&out) && module_emit_block(&out, &relocs, tokens, 91, 1) &&
              out.size == 304u && out.bytes[32] == 0xfe && out.bytes[33] == MODULE_JZ &&
              relocs.size == 12 && module_word(relocs.bytes) == 2 &&
              module_word(relocs.bytes + 8) == 270;
    free(out.bytes);
    free(relocs.bytes);
    return ok;
}

int main(void)
{
    ModuleBuffer image = {0}, relocs = {0};
    ModuleView view;
    LispModule loaded = {0};
    uint32_t constants[] = {0};
    bool ok = short_module(&image, &relocs) && module_view(&image, &view) && module_code_check(&view) &&
              module_code_load(&view, constants, &loaded) && allocated == 1 &&
              loaded.entry_count == 1 && (uint32_t)loaded.entries == loaded.code + 32u &&
              loaded.entries[0] == loaded.code && module_word((const uint8_t *)loaded.code + 20) ==
                  0x00123456u && validate_rejections(&image) && long_branch();
    free(image.bytes);
    free(relocs.bytes);
    return ok ? 42 : 99;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
