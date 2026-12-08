/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <cons32.h>

#include "module.h"

static LispWorld world;

static bool read_scalar(uint32_t scalar, bool valid)
{
    const uint32_t payload[] = {
        MODULE_OBJECT, 1u,       /* One root referring to a string. */
        1u,                      /* One record. */
        1u, LISP_STRING, 8u,     /* ID, kind, payload bytes. */
        1u, scalar,              /* One scalar, stored as a raw u32. */
    };
    ModuleView view = {0};
    view.payload = (const uint8_t *)payload;
    view.payload_size = sizeof(payload);
    view.literal_count = 1;

    LispValue value = LISP_NIL;
    bool accepted = module_literals_read(&world, &view, &value);
    if (accepted != valid) {
        return false;
    }
    if (!accepted) {
        return value == LISP_NIL;
    }
    const LispValue *text = lisp_object(&world, value, LISP_STRING);
    return text != NULL && text[0] == 1u && text[1] == scalar;
}

static bool check_tail_entries(void)
{
    uint8_t code[] = {
        MODULE_ENTER, 3, MODULE_STL, 2, MODULE_STL, 1, MODULE_STL, 0,
        MODULE_LIT, 0, MODULE_PREFIX, MODULE_JZ, 0, 0, 0, 0,
        MODULE_LEAVE, 0, MODULE_RET, 0, /* The framed entry can branch to LEAVE. */
        MODULE_SWAP, 0, MODULE_DROP, 0, MODULE_LIT, 0, MODULE_PREFIX, MODULE_JMP, 0, 0, 0, 0,
    };
    const uint32_t entries[] = {0, 20};
    uint32_t relocs[] = {12, MODULE_ADDRESS, 16, 28, MODULE_BRIDGE, MODULE_BRIDGE_NEXT};
    ModuleView view = {0};
    view.code = code;
    view.code_bytes = sizeof code;
    view.entries = (const uint8_t *)entries;
    view.entry_count = 2;
    view.relocs = (const uint8_t *)relocs;
    view.reloc_count = 2;
    view.literal_count = 1;
    if (!module_code_check(&view)) {
        return false;
    }
    relocs[2] = 20;
    if (module_code_check(&view)) {
        return false;
    }
    relocs[2] = 16;
    relocs[5] = MODULE_BRIDGE_CALL;
    if (module_code_check(&view)) {
        return false;
    }
    relocs[5] = 0u;
    if (module_code_check(&view)) {
        return false;
    }
    relocs[5] = MODULE_BRIDGE_NEXT;
    code[22] = MODULE_SWAP;
    if (module_code_check(&view)) {
        return false;
    }
    code[22] = MODULE_DROP;
    /* The short branch must obey the same entry boundary rule. */
    code[10] = MODULE_JZ;
    code[11] = 2;
    code[12] = MODULE_LIT;
    code[14] = MODULE_LIT;
    view.relocs += 12;
    view.reloc_count = 1;
    if (!module_code_check(&view)) {
        return false;
    }
    code[11] = 4;
    return !module_code_check(&view);
}

static bool check_projection(void)
{
    uint8_t code[] = {
        MODULE_LIT, 0, MODULE_LIT, 0, MODULE_LIT, 0, MODULE_LIT, 0, MODULE_LIT, 0, MODULE_LIT, 0,
        MODULE_PREFIX, MODULE_JMP, 0, 0, 0, 0, MODULE_CAR, 0, MODULE_RET, 0,
    };
    uint32_t first = 0;
    uint32_t reloc[] = {14, MODULE_BRIDGE, MODULE_BRIDGE_CAR};
    ModuleView view = {0};
    view.code = code;
    view.code_bytes = sizeof code;
    view.entries = (const uint8_t *)&first;
    view.entry_count = 1;
    view.relocs = (const uint8_t *)reloc;
    view.reloc_count = 1;
    view.literal_count = 1;
    if (!module_code_check(&view)) {
        return false;
    }
    reloc[2] = MODULE_BRIDGE_CDR;
    if (module_code_check(&view)) {
        return false;
    }
    code[18] = MODULE_CDR;
    if (!module_code_check(&view)) {
        return false;
    }
    view.code_bytes -= 4;
    return !module_code_check(&view);
}

int main(void)
{
    const uint32_t bits[] = {1u};
    if (__builtin_livepair(bits, 1, 0xfffffff4u) != 0 || __builtin_livepair(bits, 1, 1) != 1) {
        return 5;
    }
    if (!lisp_init_with_pages(&world, 4u)) {
        return 1;
    }
    if (!read_scalar(0x41u, true) || !read_scalar(0xd7ffu, true) ||
        !read_scalar(0xe000u, true) || !read_scalar(0x10ffffu, true)) {
        return 2;
    }
    if (!read_scalar(0xd800u, false) || !read_scalar(0xdfffu, false) ||
        !read_scalar(0x110000u, false) || !read_scalar(0x04000041u, false)) {
        return 3;
    }
    cons32_puts("C32M string scalar validation passed.\n");
    if (!check_tail_entries() || !check_projection()) {
        return 4;
    }
    cons32_puts("C32M tail entry validation passed.\n");
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
