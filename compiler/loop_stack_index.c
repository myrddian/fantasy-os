/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "loop_stack.h"

#include <stdlib.h>

/* Build complete incoming-reference lists before any peephole or layout changes. A later
 * function or static-data word can name an internal label just as an earlier branch can. */
void loop_stack_index_init(LoopStackIndex *index, const Image *image)
{
    size_t symbols = (size_t)(image->sym_count > 0 ? image->sym_count : 1);
    size_t entries = (size_t)(image->count > 0 ? image->count : 1);
    uint32_t address = 0;
    int data = 0;
    int i;

    index->image = image;
    index->positions = malloc(symbols * sizeof *index->positions);
    index->first_use = malloc(symbols * sizeof *index->first_use);
    index->addresses = malloc(symbols * sizeof *index->addresses);
    index->data_label = malloc(symbols * sizeof *index->data_label);
    index->next_use = malloc(entries * sizeof *index->next_use);
    index->next_addend = malloc(entries * sizeof *index->next_addend);
    if (index->positions == NULL || index->first_use == NULL || index->addresses == NULL ||
        index->data_label == NULL || index->next_use == NULL || index->next_addend == NULL) {
        abort();
    }
    index->addend_use = -1;
    for (i = 0; i < image->sym_count; i++) {
        index->positions[i] = -1;
        index->first_use[i] = -1;
        index->addresses[i] = 0;
        index->data_label[i] = 0;
    }
    for (i = 0; i < image->count; i++) {
        const Insn *in = &image->code[i];

        if (in->ref >= 0 && in->ref < image->sym_count) {
            if (in->op == OP_LABEL) {
                index->positions[in->ref] = i;
                index->addresses[in->ref] = address;
            } else if (in->kind == OPND_REF) {
                index->next_use[i] = index->first_use[in->ref];
                index->first_use[in->ref] = i;
                if (in->imm != 0) {
                    index->next_addend[i] = index->addend_use;
                    index->addend_use = i;
                }
            }
        }
        address += (uint32_t)insn_size(in);
    }
    for (i = image->count - 1; i >= 0; i--) {
        const Insn *in = &image->code[i];

        if (in->op != OP_LABEL) {
            data = in->op == OP_WORD;
        } else if (in->ref >= 0 && in->ref < image->sym_count) {
            index->data_label[in->ref] = (unsigned char)data;
        }
    }
}

void loop_stack_index_free(LoopStackIndex *index)
{
    free(index->positions);
    free(index->first_use);
    free(index->addresses);
    free(index->data_label);
    free(index->next_use);
    free(index->next_addend);
}

int loop_stack_symbol_position(const LoopStackIndex *index, int id)
{
    return id >= 0 && id < index->image->sym_count ? index->positions[id] : -1;
}

int loop_stack_direct_branch(const Insn *in)
{
    return (in->op == OP_JMP || in->op == OP_JZ) && in->kind == OPND_REF && in->imm == 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
