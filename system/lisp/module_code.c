/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "module.h"

#include <kernel.h>
#include <stdlib.h>
#include <string.h>

enum CodeFlag {
    CODE_START = 1, CODE_TARGET = 2, CODE_BRIDGE_LITERAL = 4, CODE_TAIL_ONLY = 8,
    CODE_SIGNATURE_SHIFT = 4
};
enum TailSignature { TAIL_PROCESS = 8, TAIL_ARGUMENTS = 7, TAIL_CAR = 7, TAIL_CDR = 15 };

/* A tail jump's bridge determines the number of literals and incoming pointers. */
static uint8_t tail_signature(uint32_t target)
{
    switch (target) {
    case MODULE_BRIDGE_NEXT:
    case MODULE_BRIDGE_RETURN:
        return 1;
    case MODULE_BRIDGE_STORE_NEXT:
    case MODULE_BRIDGE_COPY_LEXICAL_NEXT:
        return 3;
    case MODULE_BRIDGE_CALL:
        return TAIL_PROCESS | 5u;
    case MODULE_BRIDGE_PREDICATE:
    case MODULE_BRIDGE_ARGUMENT_PAIR:
        return 5;
    case MODULE_BRIDGE_CAR:
        return TAIL_CAR;
    case MODULE_BRIDGE_CDR:
        return TAIL_CDR;
    case MODULE_BRIDGE_CALL_NAMED:
        return TAIL_PROCESS | 6u;
    default:
        return 0;
    }
}

static bool mark_target(const ModuleView *module, uint8_t *flags, uint32_t offset)
{
    if (offset >= module->code_bytes || (offset & 1u) != 0) {
        return false;
    }
    flags[offset / MODULE_SLOT] |= CODE_TARGET;
    return true;
}

static bool valid_reloc(const ModuleView *module, uint8_t *flags, const ModuleInstruction *inst,
                        const uint8_t *reloc, uint8_t *instruction)
{
    if (inst->size != MODULE_LONG || inst->operand != 0) {
        return false;
    }
    uint32_t kind = module_word(reloc + 4);
    uint32_t target = module_word(reloc + 8);
    if (inst->opcode == MODULE_JZ) {
        return kind == MODULE_ADDRESS && mark_target(module, flags, target);
    }
    if (inst->opcode == MODULE_JMP) {
        uint8_t signature = tail_signature(target);
        if (kind != MODULE_BRIDGE || signature == 0 || module_bridge(target) == 0) {
            return false;
        }
        *instruction |= signature << CODE_SIGNATURE_SHIFT;
        return true;
    }
    if (inst->opcode != MODULE_LIT) {
        return false;
    }
    if (kind == MODULE_BRIDGE && target < MODULE_BRIDGE_STORE_NEXT && module_bridge(target) != 0) {
        *instruction |= CODE_BRIDGE_LITERAL;
        return true;
    }
    return kind == MODULE_LITERAL && target < module->literal_count - 1u;
}

static bool plain_operand(const ModuleView *module, uint8_t *flags, const ModuleInstruction *inst)
{
    uint32_t word = inst->operand;
    switch (inst->opcode) {
    case MODULE_JZ:
        return inst->size == MODULE_SLOT && mark_target(module, flags, word);
    case MODULE_JMP:
        return false;
    case MODULE_ENTER:
        return word == 12;
    case MODULE_LDL:
    case MODULE_STL:
        return word == 0xfffffff4u || word == 0xfffffff8u || word == 0xfffffffcu;
    default:
        return true;
    }
}

static bool validate_code(const ModuleView *module, uint8_t *flags)
{
    uint32_t pc = 0;
    uint32_t r = 0;
    bool bridge = false;
    while (pc < module->code_bytes) {
        LISP_POLL_EVERY(pc, 255u);
        ModuleInstruction inst;
        if (!module_decode(module, pc, &inst) || (inst.opcode == MODULE_CALLI && !bridge)) {
            return false;
        }
        uint8_t *instruction = &flags[pc / MODULE_SLOT];
        *instruction |= CODE_START;
        if (inst.opcode == MODULE_CAR || inst.opcode == MODULE_CDR || inst.opcode == MODULE_SWAP ||
            inst.opcode == MODULE_DROP || inst.opcode == MODULE_JMP) {
            *instruction |= CODE_TAIL_ONLY;
        }
        const uint8_t *reloc = module->relocs + 12u * r;
        uint32_t where = r < module->reloc_count ? module_word(reloc) : module->code_bytes;
        if (where < pc + inst.size) {
            if (where != pc + MODULE_SLOT || !valid_reloc(module, flags, &inst, reloc, instruction)) {
                return false;
            }
            r++;
        } else if (!plain_operand(module, flags, &inst)) {
            return false;
        }
        bridge = (*instruction & CODE_BRIDGE_LITERAL) != 0;
        pc += inst.size;
    }
    return r == module->reloc_count;
}

static bool block_prologue(const ModuleView *module, uint32_t pc, uint32_t end)
{
    const uint32_t operand[] = {12, 0xfffffff4u, 0xfffffff8u, 0xfffffffcu};
    for (uint32_t i = 0; i < 4; i++) {
        ModuleInstruction inst;
        if (pc >= end || !module_decode(module, pc, &inst) ||
            inst.opcode != (i == 0 ? MODULE_ENTER : MODULE_STL) || inst.operand != operand[i]) {
            return false;
        }
        pc += inst.size;
    }
    return true;
}

static bool ends_with(const ModuleView *module, const uint8_t *flags, uint32_t end, uint32_t opcode)
{
    uint32_t pc = end - MODULE_SLOT;
    return (flags[pc / MODULE_SLOT] & CODE_START) != 0 && module->code[pc] == opcode;
}

static bool framed_block(const ModuleView *module, const uint8_t *flags, uint32_t first, uint32_t end)
{
    if (end - first < 6u * MODULE_SLOT || !block_prologue(module, first, end) ||
        !ends_with(module, flags, end - MODULE_SLOT, MODULE_LEAVE) ||
        !ends_with(module, flags, end, MODULE_RET)) {
        return false;
    }
    for (uint32_t i = first / MODULE_SLOT; i < end / MODULE_SLOT; i++) {
        if ((flags[i] & CODE_TAIL_ONLY) != 0) {
            return false;
        }
    }
    return true;
}

static bool tail_block(const ModuleView *module, uint8_t *flags, uint32_t first, uint32_t end)
{
    if (end - first < MODULE_LONG) {
        return false;
    }
    uint32_t block_end = end;
    bool field = end - first >= MODULE_LONG + 4 && module->code[end - 2] == MODULE_RET &&
                 (module->code[end - 4] == MODULE_CAR || module->code[end - 4] == MODULE_CDR);
    if (field) {
        end -= 4;
    }
    uint32_t jump = end - MODULE_LONG;
    if (module->code[jump] != MODULE_PREFIX || module->code[jump + 1] != MODULE_JMP) {
        return false;
    }
    uint32_t signature = flags[jump / MODULE_SLOT] >> CODE_SIGNATURE_SHIFT;
    if (signature == TAIL_CAR || signature == TAIL_CDR) {
        if (!field || module->code[end] != (signature == TAIL_CAR ? MODULE_CAR : MODULE_CDR) ||
            !ends_with(module, flags, end + MODULE_SLOT, module->code[end]) ||
            !ends_with(module, flags, block_end, MODULE_RET)) {
            return false;
        }
        signature = TAIL_PROCESS | 6u;
    } else if (field) {
        return false;
    }
    if (signature == 0) {
        return false;
    }
    uint32_t pc = first;
    if ((signature & TAIL_PROCESS) == 0) {
        if (jump - pc < 2u * MODULE_SLOT || module->code[pc] != MODULE_SWAP ||
            module->code[pc + MODULE_SLOT] != MODULE_DROP) {
            return false;
        }
        pc += 2u * MODULE_SLOT;
    }
    for (uint32_t i = 0; i < (signature & TAIL_ARGUMENTS); i++) {
        ModuleInstruction inst;
        if (pc >= jump || !module_decode(module, pc, &inst) || inst.opcode != MODULE_LIT ||
            (flags[pc / MODULE_SLOT] & CODE_BRIDGE_LITERAL) != 0) {
            return false;
        }
        pc += inst.size;
    }
    if (pc != jump) {
        return false;
    }
    end = block_end;
    /* A branch cannot enter a tail block or its read subroutine. */
    for (uint32_t i = first / MODULE_SLOT; i < end / MODULE_SLOT; i++) {
        flags[i] &= ~CODE_START;
    }
    return true;
}

static bool validate_blocks(const ModuleView *module, uint8_t *flags)
{
    uint32_t first = 0;
    if (module_word(module->entries) != 0) {
        return false;
    }
    for (uint32_t i = 0; i < module->entry_count; i++) {
        LISP_POLL_EVERY(i, 31u);
        uint32_t end = i + 1u == module->entry_count ? module->code_bytes
                        : module_word(module->entries + (i + 1u) * 4u);
        if ((end & 1u) != 0 || end <= first || end > module->code_bytes ||
            (end < module->code_bytes && (flags[end / MODULE_SLOT] & CODE_START) == 0)) {
            return false;
        }
        bool framed = module->code[first] == MODULE_ENTER ||
                      (module->code[first] == MODULE_PREFIX && module->code[first + 1u] == MODULE_ENTER);
        if (framed ? !framed_block(module, flags, first, end) : !tail_block(module, flags, first, end)) {
            return false;
        }
        first = end;
    }
    for (uint32_t i = 0; i < module->code_bytes / MODULE_SLOT; i++) {
        if ((flags[i] & (CODE_START | CODE_TARGET)) == CODE_TARGET) {
            return false;
        }
    }
    return true;
}

bool module_code_check(const ModuleView *module)
{
    uint8_t *flags = calloc(module->code_bytes / MODULE_SLOT, 1);
    bool ok = flags != NULL && validate_code(module, flags) && validate_blocks(module, flags);
    free(flags);
    return ok;
}

static void write_operand(uint8_t *out, uint32_t value)
{
    for (uint32_t i = 0; i < 4; i++) {
        out[i] = (uint8_t)(value >> (8u * i));
    }
}

bool module_code_load(const ModuleView *module, const LispValue *constants, LispModule *loaded)
{
    uint32_t code_bytes = (module->code_bytes + 3u) & ~3u;
    uint32_t bytes = code_bytes + module->entry_count * 4u;
    uint32_t code = PagesTakeCode((bytes + 4095u) / 4096u);
    if (code == 0) {
        return false;
    }
    uint8_t *raw = (uint8_t *)code;
    uint32_t *entries = (uint32_t *)(raw + code_bytes);
    memcpy(raw, module->code, code_bytes);
    for (uint32_t i = 0; i < module->entry_count; i++) {
        LISP_POLL_EVERY(i, 31u);
        entries[i] = code + module_word(module->entries + 4u * i);
    }
    for (uint32_t i = 0; i < module->reloc_count; i++) {
        const uint8_t *reloc = module->relocs + 12u * i;
        uint32_t operand = module_word(reloc);
        uint32_t kind = module_word(reloc + 4);
        uint32_t target = module_word(reloc + 8);
        uint32_t value = kind == MODULE_ADDRESS ? code + target
                        : kind == MODULE_LITERAL ? constants[target]
                                                 : module_bridge(target);
        write_operand(raw + operand, value);
    }
    loaded->code = code;
    loaded->entries = entries;
    loaded->entry_count = module->entry_count;
    return true;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
