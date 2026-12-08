/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/*
 * ld-symbols OBJECT: test tooling for tests/ld. Prints the sh_info of .symtab as
 * "first_global N", then one line per symbol after the null symbol:
 *     INDEX BIND SECTION VALUE NAME
 * BIND is L or G, SECTION is UND, ABS or the section index, VALUE is hex and NAME is "-" for a
 * symbol without a name. It trusts the section list of spec/abi/elf-v1.md and checks only that
 * what it reads lies inside the file.
 *
 * ld-symbols --loops OBJECT prints instead, as "loop OFFSET" in hex, the .text offset of each
 * loop head that a short JMP or JZ jumps back to (a short transfer's extension byte is a signed
 * count of half-words from the next instruction; a long one starts with byte FE and takes 6).
 */

static unsigned long u16(const unsigned char *p)
{
    return (unsigned long)p[0] | ((unsigned long)p[1] << 8);
}

static unsigned long u32(const unsigned char *p)
{
    return u16(p) | (u16(p + 2) << 16);
}

static unsigned char *read_all(const char *path, unsigned long *size)
{
    FILE *f = fopen(path, "rb");
    unsigned char *data;
    long length;

    if (f == NULL || fseek(f, 0, SEEK_END) != 0 || (length = ftell(f)) < 0 ||
        fseek(f, 0, SEEK_SET) != 0) {
        return NULL;
    }
    data = malloc((size_t)length + 1u);
    if (data == NULL || fread(data, 1, (size_t)length, f) != (size_t)length) {
        return NULL;
    }
    fclose(f);
    *size = (unsigned long)length;
    return data;
}

static void print_symbol(const unsigned char *s, unsigned long index, const char *strings)
{
    unsigned long shndx = u16(s + 14);
    const char *name = strings + u32(s);

    printf("%lu %c ", index, (s[12] >> 4) == 0 ? 'L' : 'G');
    if (shndx == 0) {
        printf("UND");
    } else if (shndx == 0xFFF1u) {
        printf("ABS");
    } else {
        printf("%lu", shndx);
    }
    printf(" %lx %s\n", u32(s + 4), name[0] == '\0' ? "-" : name);
}

/* The short opcodes JMP and JZ (compiler/opcode.h). */
#define OP_JMP 14u
#define OP_JZ 15u

static int print_loops(const unsigned char *f, unsigned long size)
{
    const unsigned char *text = f + u32(f + 32) + 40u;
    unsigned long at = u32(text + 16);
    unsigned long length = u32(text + 20);
    unsigned long pc = 0;

    if (at > size || size - at < length) {
        return 1;
    }
    while (pc + 2u <= length) {
        const unsigned char *in = f + at + pc;

        if (in[0] == 0xFEu) {
            pc += 6u;
            continue;
        }
        if ((in[0] == OP_JMP || in[0] == OP_JZ) && in[1] >= 0x80u) {
            printf("loop %lx\n", pc + 2u - 2u * (0x100u - (unsigned long)in[1]));
        }
        pc += 2u;
    }
    return 0;
}

int main(int argc, char **argv)
{
    unsigned long size = 0;
    int loops = argc == 3 && strcmp(argv[1], "--loops") == 0;
    unsigned char *f = argc == 2 || loops ? read_all(argv[loops ? 2 : 1], &size) : NULL;
    const unsigned char *symtab;
    const unsigned char *strtab;
    unsigned long count;
    unsigned long i;

    if (f == NULL || size < 52u || u32(f + 32) > size || size - u32(f + 32) < 9u * 40u) {
        fprintf(stderr, "usage: ld-symbols [--loops] OBJECT (an ELF v1 object)\n");
        return 1;
    }
    if (loops) {
        return print_loops(f, size);
    }
    symtab = f + u32(f + 32) + 4u * 40u;
    strtab = f + u32(f + 32) + 5u * 40u;
    if (u32(symtab + 16) > size || size - u32(symtab + 16) < u32(symtab + 20) ||
        u32(strtab + 16) > size || size - u32(strtab + 16) < u32(strtab + 20) ||
        u32(strtab + 20) == 0 || f[u32(strtab + 16) + u32(strtab + 20) - 1u] != 0) {
        fprintf(stderr, "ld-symbols: %s: tables outside the file\n", argv[1]);
        return 1;
    }
    printf("first_global %lu\n", u32(symtab + 28));
    count = u32(symtab + 20) / 16u;
    for (i = 1; i < count; i++) {
        const unsigned char *s = f + u32(symtab + 16) + 16u * i;

        if (u32(s) >= u32(strtab + 20)) {
            fprintf(stderr, "ld-symbols: %s: name outside .strtab\n", argv[1]);
            return 1;
        }
        print_symbol(s, i, (const char *)f + u32(strtab + 16));
    }
    free(f);
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
