/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "native_pack.h"

#define LONG_PREFIX 0xfeu

int packed_control(Op op)
{
    return op == OP_JMP || op == OP_JZ || op == OP_CALL;
}

static int relative_short(uint32_t target, uint32_t pc, uint8_t *extension)
{
    uint32_t next = pc + PACKED_SHORT_BYTES;
    uint32_t distance = target >= next ? target - next : next - target;

    if ((distance & 1u) || (target >= next ? distance > 254u : distance > 256u)) {
        return 0;
    }
    *extension = (uint8_t)(target >= next ? distance / 2u : 0u - distance / 2u);
    return 1;
}

int packed_short(Op op, uint32_t operand, uint32_t pc, uint8_t *extension)
{
    switch (op) {
    case OP_LIT:
        if (operand > 127u && operand < 0xffffff80u) {
            return 0;
        }
        break;
    case OP_JMP:
    case OP_JZ:
    case OP_CALL:
        return relative_short(operand, pc, extension);
    case OP_ENTER:
        if (operand > 1020u || (operand & 3u)) {
            return 0;
        }
        operand /= 4u;
        break;
    case OP_LDL:
    case OP_STL:
    case OP_LEAL:
        if (operand < 0xfffffc00u || operand > 0xfffffffcu || (operand & 3u)) {
            return 0;
        }
        operand = (0u - operand) / 4u - 1u;
        break;
    case OP_PICK:
    case OP_XCH:
    case OP_PUT:
    case OP_RDCTX:
    case OP_WRCTX:
        if (operand > 255u) {
            return 0;
        }
        break;
    default:
        return 0;
    }
    *extension = (uint8_t)operand;
    return 1;
}

uint16_t packed_header(const Insn *in, uint32_t operand, uint32_t pc)
{
    uint8_t extension = 0;

    if (in->size == PACKED_LONG_BYTES) {
        return (uint16_t)((uint32_t)in->op << 8) | LONG_PREFIX;
    }
    if (in->kind != OPND_NONE) {
        packed_short(in->op, operand, pc, &extension);
    }
    return (uint16_t)((uint32_t)extension << 8) | (uint16_t)in->op;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
