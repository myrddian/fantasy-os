/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "native_pack.h"

#include "elf_file.h"

/* Packed flat image. The linker and flat writer share instruction headers and the little-endian
 * scalar writers. A data word is still naturally aligned after preceding text. */
void image_write_c32n(const Image *im, Buffer *b)
{
    static const char header[8] = { 'C', '3', '2', 'N', 6, 0, 0, 0 };
    int i;

    buf_put(b, header, sizeof header);
    for (i = 0; i < im->count; i++) {
        const Insn *in = &im->code[i];
        uint32_t operand;
        uint32_t pc = (uint32_t)(b->len - sizeof header);

        if (in->op == OP_LABEL) {
            continue;
        }
        operand = image_operand(im, i);
        if (in->op == OP_WORD) {
            if (pc % 4u != 0) {
                elf_put_u16(b, PACKED_ILLEGAL_SLOT);
            }
            elf_put_u32(b, operand);
            continue;
        }
        elf_put_u16(b, packed_header(in, operand, pc));
        if (in->size == PACKED_LONG_BYTES) {
            elf_put_u32(b, operand);
        }
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
