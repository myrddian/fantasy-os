/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "../../kernel/elf.h"

/* The loader benchmark's guest (make bench-loader, tools/loaderbench). KernelMain checks two
 * program objects that the build embeds, Robo-Soccer's DUEL and the HELLO test program, with
 * elf_parse, the check that every program load pays. Before each check it writes the phase's
 * number to PHASE, and the host times the phase in clocks. After the checks it leaves each
 * object's .text size and result in RESULTS, which the host reads after the halt. */

#define PHASE ((volatile uint32_t *)0x1100u)
#define RESULTS ((volatile uint32_t *)0x1110u)
#define PASSED 0x600Du
#define SCRATCH_BYTES 65536u

extern uint32_t duel_object_words[];
extern const uint32_t duel_object_bytes;
extern uint32_t hello_object_words[];
extern const uint32_t hello_object_bytes;

static uint8_t scratch[SCRATCH_BYTES];

static void phase(uint32_t id)
{
    *PHASE = id;
}

/* Checks one object in phase id and records its .text size and result in slot id. */
static void check(uint32_t id, uint32_t *words, uint32_t bytes)
{
    ElfObject object;
    int32_t result;

    if (elf_scratch_bytes(bytes) > SCRATCH_BYTES) {
        kernel_halt(0xBAD1u);
    }
    phase(id);
    result = elf_parse((uint8_t *)(void *)words, bytes, &object, scratch, SCRATCH_BYTES);
    phase(0);
    RESULTS[2u * id] = object.length[ELF_TEXT];
    RESULTS[2u * id + 1u] = (uint32_t)result;
}

void KernelMain(void)
{
    phase(0);
    check(1, duel_object_words, duel_object_bytes);
    check(2, hello_object_words, hello_object_bytes);
    kernel_halt(PASSED);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
