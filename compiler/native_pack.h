#ifndef CONS32_COMPILER_NATIVE_PACK_H
#define CONS32_COMPILER_NATIVE_PACK_H

#include "emit.h"

#define PACKED_SHORT_BYTES 2
#define PACKED_LONG_BYTES 6
#define PACKED_ILLEGAL_SLOT 0xffffu

int packed_control(Op op);
int packed_short(Op op, uint32_t operand, uint32_t pc, uint8_t *extension);
uint16_t packed_header(const Insn *in, uint32_t operand, uint32_t pc);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
