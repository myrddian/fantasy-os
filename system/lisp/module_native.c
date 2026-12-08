/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "module.h"

bool module_operand(uint32_t opcode)
{
    return opcode == MODULE_LIT || opcode == MODULE_JMP || opcode == MODULE_JZ || opcode == MODULE_ENTER ||
           opcode == MODULE_LDL || opcode == MODULE_STL;
}

bool module_opcode(uint32_t opcode)
{
    return opcode == MODULE_CAR || opcode == MODULE_CDR || module_operand(opcode) ||
           opcode == MODULE_RET || opcode == MODULE_EQ || opcode == MODULE_CALLI ||
           opcode == MODULE_LEAVE || opcode == MODULE_SWAP || opcode == MODULE_DROP;
}

/* The JZ operand passed here is its byte displacement from the prospective short end. */
bool module_short(uint32_t opcode, uint32_t operand, uint32_t *field)
{
    switch (opcode) {
    case MODULE_LIT:
        if (operand <= 127u || operand >= 0xffffff80u) {
            *field = operand & 255u;
            return true;
        }
        break;
    case MODULE_JZ:
        if ((operand & 1u) == 0 && (operand <= 254u || operand >= 0xffffff00u)) {
            *field = (operand >> 1) & 255u;
            return true;
        }
        break;
    case MODULE_ENTER:
        if (operand <= 1020u && (operand & 3u) == 0) {
            *field = operand >> 2;
            return true;
        }
        break;
    case MODULE_LDL:
    case MODULE_STL:
        if (operand >= 0xfffffc00u && operand <= 0xfffffffcu && (operand & 3u) == 0) {
            *field = ((0u - operand) >> 2) - 1u;
            return true;
        }
        break;
    default:
        break;
    }
    return false;
}

static uint32_t short_operand(uint32_t opcode, uint32_t field, uint32_t pc)
{
    uint32_t signed_byte = (field ^ 128u) - 128u;
    switch (opcode) {
    case MODULE_LIT: return signed_byte;
    case MODULE_JZ: return pc + MODULE_SLOT + 2u * signed_byte;
    case MODULE_ENTER: return 4u * field;
    case MODULE_LDL:
    case MODULE_STL: return 0u - 4u * (field + 1u);
    default: return 0;
    }
}

bool module_decode(const ModuleView *module, uint32_t pc, ModuleInstruction *inst)
{
    if ((pc & 1u) != 0 || pc > module->code_bytes || module->code_bytes - pc < MODULE_SLOT) {
        return false;
    }
    const uint8_t *code = module->code + pc;
    uint32_t op = code[0];
    uint32_t field = code[1];
    if (op == MODULE_PREFIX) {
        if (module->code_bytes - pc < MODULE_LONG || !module_operand(field)) {
            return false;
        }
        *inst = (ModuleInstruction){field, MODULE_LONG, module_word(code + MODULE_SLOT)};
        return true;
    }
    if (!module_opcode(op) || op == MODULE_JMP || (!module_operand(op) && field != 0)) {
        return false;
    }
    *inst = (ModuleInstruction){op, MODULE_SLOT, short_operand(op, field, pc)};
    return true;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
