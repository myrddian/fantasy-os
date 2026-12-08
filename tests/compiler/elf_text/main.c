/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "check.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* elf-text-check OBJECT... (make test-elf-text). Checks the table-driven packed text decoder of
 * compiler/elf_text.c, which the kernel loader, the boot stage and ld share, against independent
 * expectations for every opcode and extension byte, and differentially against the decoder it
 * replaced (reference.c) on hand-made texts, random texts, the .text of each OBJECT and copies of
 * it with one byte changed. Both must accept and refuse the same texts, find the same starts and
 * decode every offset alike. It prints one line and exits 0, or names the first difference. */

#define MAX_TEXT (4u * 1024u * 1024u)
#define MUTATIONS 300u
#define RANDOM_TEXTS 200000u

static uint8_t new_starts[MAX_TEXT / 16u + 1u];
static uint8_t old_starts[MAX_TEXT / 16u + 1u];
static uint8_t targets[MAX_TEXT / 16u + 1u];
static uint32_t compared;
static uint32_t refused;
static uint32_t seed = 12345u;

void fail(const char *what, uint32_t size, uint32_t offset)
{
    fprintf(stderr, "elf-text-check: %s (text of %u bytes, offset %u)\n", what, size, offset);
    exit(1);
}

static uint32_t next_random(void)
{
    seed = seed * 1103515245u + 12345u;
    return seed >> 8;
}

static int same_instruction(const ElfInstruction *a, const ElfInstruction *b)
{
    return a->op == b->op && a->size == b->size && a->operand == b->operand;
}

/* Every offset, a few past the end too, decodes alike. */
static void compare_decode(const ElfText *text)
{
    uint32_t offset;

    for (offset = 0; offset < text->size + 8u; offset++) {
        ElfInstruction a = {OP_HALT, 0, 0};
        ElfInstruction b = {OP_HALT, 0, 0};
        int new_ok = elf_text_decode(text, offset, &a);

        if (new_ok != ref_decode(text, offset, &b) || (new_ok && !same_instruction(&a, &b))) {
            fail("elf_text_decode differs", text->size, offset);
        }
    }
}

/* After both scans accept, the starts and the long operands at every offset agree. The
 * reference long test is the one kernel/elf.c made before elf_text_long. */
static void compare_starts(const ElfText *fresh, const ElfText *old)
{
    uint32_t offset;

    if (memcmp(fresh->starts, old->starts, elf_text_map_bytes(fresh->size)) != 0) {
        fail("the starts maps differ", fresh->size, 0);
    }
    for (offset = 0; offset < fresh->size + 8u; offset++) {
        ElfInstruction a = {OP_HALT, 0, 0};
        ElfInstruction b = {OP_HALT, 0, 0};
        Op op_a = OP_HALT;
        Op op_b = OP_HALT;
        int long_new = elf_text_long(fresh, offset, &a);
        int long_old = offset >= 2u && ref_start(old, offset - 2u) &&
                       ref_decode(old, offset - 2u, &b) && b.size == 6u;
        int operand_new = elf_text_operand(fresh, offset, &op_a);

        if (elf_text_start(fresh, offset) != ref_start(old, offset)) {
            fail("elf_text_start differs", fresh->size, offset);
        }
        if (long_new != long_old || (long_new && !same_instruction(&a, &b))) {
            fail("elf_text_long differs", fresh->size, offset);
        }
        if (operand_new != ref_operand(old, offset, &op_b) || (operand_new && op_a != op_b)) {
            fail("elf_text_operand differs", fresh->size, offset);
        }
    }
}

/* Scans text with both decoders and returns whether they accepted it. */
int compare(const uint8_t *bytes, uint32_t size, int full)
{
    ElfText fresh = {bytes, size, new_starts};
    ElfText old = {bytes, size, old_starts};
    int accepted = elf_text_scan(&fresh, targets);

    if (accepted != ref_scan(&old, targets)) {
        fail(accepted ? "accepted what the reference refuses" : "refused what the reference accepts",
             size, 0);
    }
    if (full) {
        compare_decode(&fresh);
    }
    if (accepted && full) {
        compare_starts(&fresh, &old);
    }
    compared++;
    refused += !accepted;
    return accepted;
}

/* Appends one random instruction at text + at, at most room bytes, and returns its size. Most
 * are legal, and short branches stay near, so many texts are accepted or refused late. */
static uint32_t random_instruction(uint8_t *text, uint32_t at, uint32_t room)
{
    static const uint8_t ops[] = {0x05, 0x01, 0x32, 0x0e, 0x02, 0x10, 0x2d, 0x48,
                                 0x00, 0x43, 0x0f, 0x33, 0x49, 0x4a};
    uint32_t r = next_random();
    uint32_t i;

    text[at] = (r & 0xfc000u) == 0 ? (uint8_t)(r >> 2) : ops[r % sizeof ops];
    text[at + 1u] = (uint8_t)(text[at] >= 0x0eu && text[at] <= 0x10u ? 0xfdu + (r >> 4) % 5u : 0);
    if ((r & 0x3f0000u) == 0) {
        text[at + 1u] = (uint8_t)(r >> 12);
    }
    if ((r & 0x3000u) != 0x1000u || room < 6u) {
        return 2;
    }
    text[at + 1u] = text[at] == 0xffu ? 0xfeu : text[at];
    text[at] = 0xfe;
    for (i = 2; i < 6u; i++) {
        text[at + i] = (uint8_t)(r >> (4u * i));
    }
    return 6;
}

static void check_random_texts(void)
{
    uint8_t text[72];
    uint32_t n;

    for (n = 0; n < RANDOM_TEXTS; n++) {
        uint32_t size = 2u * (next_random() % 33u);
        uint32_t at = 0;

        while (at < size) {
            at += random_instruction(text, at, size - at);
        }
        /* Now and then the last two bytes are cut off, which may truncate a long instruction. */
        compare(text, size - (size != 0 && next_random() % 16u == 0 ? 2u : 0u), 1);
    }
}

/* The .text of an ELF32 object, whose section 1 is .text (spec/abi/packed-native-v6.md). */
static uint8_t *read_text(const char *path, uint32_t *size)
{
    static uint8_t file[MAX_TEXT];
    FILE *f = fopen(path, "rb");
    size_t length = f == NULL ? 0 : fread(file, 1, sizeof file, f);
    uint32_t header;
    uint32_t offset;

    if (f != NULL) {
        fclose(f);
    }
    if (length < 52u) {
        fail(path, 0, 0);
    }
    header = (uint32_t)file[32] | (uint32_t)file[33] << 8 | (uint32_t)file[34] << 16 |
             (uint32_t)file[35] << 24;
    if (header > length || length - header < 80u) {
        fail(path, 0, header);
    }
    header += 40u;
    offset = (uint32_t)file[header + 16u] | (uint32_t)file[header + 17u] << 8 |
             (uint32_t)file[header + 18u] << 16 | (uint32_t)file[header + 19u] << 24;
    *size = (uint32_t)file[header + 20u] | (uint32_t)file[header + 21u] << 8 |
            (uint32_t)file[header + 22u] << 16 | (uint32_t)file[header + 23u] << 24;
    if (offset > length || length - offset < *size || *size > MAX_TEXT) {
        fail(path, *size, offset);
    }
    return file + offset;
}

/* A real program's text must be accepted, then each copy with one byte changed scans alike. */
static void check_object(const char *path)
{
    uint32_t size;
    uint8_t *text = read_text(path, &size);
    uint32_t n;

    if (!compare(text, size, 1)) {
        fail(path, size, 0);
    }
    for (n = 0; n < MUTATIONS && size != 0; n++) {
        uint32_t at = next_random() % size;
        uint8_t keep = text[at];

        text[at] = (uint8_t)next_random();
        if (compare(text, size, 0)) {
            compare(text, size, 1); /* an accepted mutant gets the full compare */
        }
        text[at] = keep;
    }
}

int main(int argc, char **argv)
{
    int i;

    check_every_opcode();
    check_relocation_offsets();
    check_branches();
    check_random_texts();
    for (i = 1; i < argc; i++) {
        check_object(argv[i]);
    }
    printf("elf-text-check: %u texts and %d objects agree with the reference, %u refused\n",
           compared, argc - 1, refused);
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
