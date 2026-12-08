/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "module.h"

/* The Lisp compiler indexes opcode and operand tokens in words. Map those indexes to packed
 * byte offsets before relocating anything. An operand token is never a branch target. */
typedef struct ModuleSlot {
    const uint32_t *reloc;
    uint32_t opcode, size, offset;
} ModuleSlot;

static bool relocation_matches(uint32_t op, const uint32_t *reloc, uint32_t words)
{
    uint32_t kind = reloc[1];
    if (op == MODULE_JZ) {
        return kind == MODULE_ADDRESS && reloc[2] < words;
    }
    if (op == MODULE_JMP) {
        return kind == MODULE_BRIDGE;
    }
    return op == MODULE_LIT && (kind == MODULE_LITERAL || kind == MODULE_BRIDGE);
}

static bool read_slots(ModuleSlot *slots, const uint32_t *code, uint32_t words, uint32_t records)
{
    const uint32_t *reloc = code + words;
    uint32_t at = 0;
    uint32_t done = 0;
    while (at < words) {
        uint32_t op = code[at];
        ModuleSlot *slot = &slots[at++];
        *slot = (ModuleSlot){NULL, op, MODULE_SLOT, 0};
        if (!module_opcode(op)) {
            return false;
        }
        if (!module_operand(op)) {
            continue;
        }
        if (at == words) {
            return false;
        }
        slots[at].size = 0;
        if (done < records && reloc[0] <= at) {
            if (reloc[0] != at || code[at] != 0 || !relocation_matches(op, reloc, words)) {
                return false;
            }
            slot->reloc = reloc;
            slot->size = MODULE_LONG;
            reloc += 3;
            done++;
        } else {
            uint32_t field;
            if (op == MODULE_JZ || op == MODULE_JMP) {
                return false;
            }
            slot->size = module_short(op, code[at], &field) ? MODULE_SLOT : MODULE_LONG;
        }
        at++;
    }
    return done == records;
}

static void assign_offsets(ModuleSlot *slots, uint32_t words)
{
    uint32_t bytes = 0;
    for (uint32_t i = 0; i < words; i++) {
        slots[i].offset = bytes;
        bytes += slots[i].size;
    }
}

static bool relax_branches(ModuleSlot *slots, uint32_t words)
{
    bool changed;
    do {
        assign_offsets(slots, words);
        changed = false;
        for (uint32_t i = 0; i < words; i++) {
            ModuleSlot *slot = &slots[i];
            if (slot->size == 0 || slot->opcode != MODULE_JZ) {
                continue;
            }
            uint32_t target = slot->reloc[2];
            if (slots[target].size == 0) {
                return false;
            }
            uint32_t end = slot->offset + (target > i ? MODULE_LONG : MODULE_SLOT);
            uint32_t field;
            if (slot->size == MODULE_LONG &&
                module_short(MODULE_JZ, slots[target].offset - end, &field)) {
                slot->size = MODULE_SLOT;
                changed = true;
            }
        }
    } while (changed);
    return true;
}

static bool emit_short(ModuleBuffer *out, const ModuleSlot *slots, uint32_t at, uint32_t operand)
{
    const ModuleSlot *slot = &slots[at];
    uint32_t field = 0;
    if (slot->opcode == MODULE_JZ) {
        operand = slots[slot->reloc[2]].offset - (slot->offset + MODULE_SLOT);
    }
    if (module_operand(slot->opcode) && !module_short(slot->opcode, operand, &field)) {
        return false;
    }
    const uint8_t bytes[MODULE_SLOT] = {(uint8_t)slot->opcode, (uint8_t)field};
    return module_bytes(out, bytes, sizeof bytes);
}

static bool emit_long(ModuleBuffer *out, ModuleBuffer *relocs, const ModuleSlot *slots,
                      uint32_t at, uint32_t first, uint32_t operand)
{
    const ModuleSlot *slot = &slots[at];
    const uint8_t bytes[MODULE_SLOT] = {MODULE_PREFIX, (uint8_t)slot->opcode};
    if (slot->reloc != NULL) {
        uint32_t kind = slot->reloc[1];
        uint32_t target = slot->reloc[2];
        if (kind == MODULE_ADDRESS) {
            target = first + slots[target].offset;
        }
        if (!module_put(relocs, first + slot->offset + MODULE_SLOT) ||
            !module_put(relocs, kind) || !module_put(relocs, target)) {
            return false;
        }
    }
    return module_bytes(out, bytes, sizeof bytes) && module_put(out, operand);
}

bool module_emit_block(ModuleBuffer *out, ModuleBuffer *relocs, const uint32_t *code,
                       uint32_t words, uint32_t records)
{
    ModuleSlot slots[MODULE_BLOCK_LIMIT];
    if (words == 0 || words > MODULE_BLOCK_LIMIT ||
        !read_slots(slots, code, words, records) || !relax_branches(slots, words)) {
        return false;
    }
    uint32_t first = out->size - MODULE_HEADER_WORDS * 4u;
    for (uint32_t i = 0; i < words; i++) {
        const ModuleSlot *slot = &slots[i];
        if (slot->size == 0) {
            continue;
        }
        uint32_t operand = module_operand(slot->opcode) ? code[i + 1u] : 0;
        bool ok = slot->size == MODULE_SLOT ? emit_short(out, slots, i, operand) :
                  emit_long(out, relocs, slots, i, first, operand);
        if (!ok) {
            return false;
        }
    }
    return true;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
