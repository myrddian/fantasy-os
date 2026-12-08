/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "elf_file.h"

/* The ELF32 little-endian container of an object (spec/abi/elf-v1.md#file-layout): the header,
 * the contents of sections 1 to 8 in order, each aligned to 4, then the section headers. */

void elf_put_u16(Buffer *b, uint32_t v)
{
    buf_putc(b, (char)(v & 0xFFu));
    buf_putc(b, (char)((v >> 8) & 0xFFu));
}

void elf_put_u32(Buffer *b, uint32_t v)
{
    elf_put_u16(b, v & 0xFFFFu);
    elf_put_u16(b, v >> 16);
}

void elf_set_u32(char *p, uint32_t v)
{
    p[0] = (char)(v & 0xFFu);
    p[1] = (char)((v >> 8) & 0xFFu);
    p[2] = (char)((v >> 16) & 0xFFu);
    p[3] = (char)(v >> 24);
}

void elf_put_symbol(Buffer *b, uint32_t name, uint32_t value, int bind, int type, uint32_t shndx)
{
    elf_put_u32(b, name);
    elf_put_u32(b, value);
    elf_put_u32(b, 0);
    buf_putc(b, (char)((bind << 4) | type));
    buf_putc(b, 0);
    elf_put_u16(b, shndx);
}

static void put_ehdr(Buffer *b, uint32_t shoff)
{
    static const char ident[16] = { 0x7F, 'E', 'L', 'F', 1, 1, 1 };

    buf_put(b, ident, sizeof ident);
    elf_put_u16(b, 1); /* ET_REL */
    elf_put_u16(b, E_MACHINE_CONS32);
    elf_put_u32(b, 1); /* EV_CURRENT */
    elf_put_u32(b, 0); /* e_entry */
    elf_put_u32(b, 0); /* e_phoff */
    elf_put_u32(b, shoff);
    elf_put_u32(b, E_FLAGS_CONS32); /* e_flags */
    elf_put_u16(b, EHDR_SIZE);
    elf_put_u16(b, 0); /* e_phentsize */
    elf_put_u16(b, 0); /* e_phnum */
    elf_put_u16(b, SHDR_SIZE);
    elf_put_u16(b, SEC_COUNT);
    elf_put_u16(b, SEC_SHSTRTAB);
}

/* Per section index: the name, sh_type, sh_flags, sh_link and sh_entsize (sh_info: sec_info). */
const char *const elf_sec_names[SEC_COUNT] = { "",        ".text",     ".data",     ".bss",
                                               ".symtab", ".strtab",   ".shstrtab", ".rel.text",
                                               ".rel.data" };
const uint32_t elf_sec_types[SEC_COUNT] = { 0, 1, 1, 8, 2, 3, 3, 9, 9 };
static const uint32_t sec_flags[SEC_COUNT] = { 0, 6, 3, 3, 0, 0, 0, 0x40, 0x40 };
static const uint32_t sec_links[SEC_COUNT] = { 0, 0, 0, 0, SEC_STRTAB, 0, 0, SEC_SYMTAB,
                                               SEC_SYMTAB };
static const uint32_t sec_entsize[SEC_COUNT] = { 0, 0, 0, 0, SYM_SIZE, 0, 0, REL_SIZE, REL_SIZE };

static uint32_t sec_info(uint32_t first_global, int k)
{
    if (k == SEC_SYMTAB) {
        return first_global;
    }
    if (k == SEC_REL_TEXT || k == SEC_REL_DATA) {
        return k == SEC_REL_TEXT ? SEC_TEXT : SEC_DATA;
    }
    return 0;
}

static void put_shdr(Buffer *b, uint32_t size, uint32_t info, int k, uint32_t name, uint32_t offset)
{
    elf_put_u32(b, name);
    elf_put_u32(b, elf_sec_types[k]);
    elf_put_u32(b, sec_flags[k]);
    elf_put_u32(b, 0); /* sh_addr */
    elf_put_u32(b, k == SEC_UNDEF ? 0 : offset);
    elf_put_u32(b, size);
    elf_put_u32(b, sec_links[k]);
    elf_put_u32(b, info);
    if (k == SEC_TEXT) {
        elf_put_u32(b, 2);
    } else {
        elf_put_u32(b, k == SEC_UNDEF ? 0 : (k == SEC_STRTAB || k == SEC_SHSTRTAB ? 1u : 4u));
    }
    elf_put_u32(b, sec_entsize[k]);
}

/* The size of the file's contents: every section padded to 4. Both copies of them are sized
 * before they are filled, so that neither grows by doubling, which holds it twice as it moves. */
static size_t body_size(const Buffer sec[SEC_COUNT])
{
    size_t total = 0;
    int k;

    for (k = 0; k < SEC_COUNT; k++) {
        total += (sec[k].len + 3u) & ~(size_t)3u;
    }
    return total;
}

void elf_write_file(Buffer sec[SEC_COUNT], uint32_t bss_size, uint32_t first_global, Buffer *b)
{
    Buffer body;
    uint32_t offsets[SEC_COUNT];
    uint32_t names[SEC_COUNT];
    int k;

    for (k = 0; k < SEC_COUNT; k++) {
        names[k] = (uint32_t)sec[SEC_SHSTRTAB].len;
        buf_puts(&sec[SEC_SHSTRTAB], elf_sec_names[k]);
        buf_putc(&sec[SEC_SHSTRTAB], '\0');
    }
    buf_init(&body);
    buf_reserve(&body, body_size(sec));
    buf_reserve(b, EHDR_SIZE + body_size(sec) + SEC_COUNT * SHDR_SIZE);
    for (k = 0; k < SEC_COUNT; k++) {
        offsets[k] = EHDR_SIZE + (uint32_t)body.len;
        buf_put(&body, sec[k].data, sec[k].len);
        while (body.len % 4u != 0) {
            buf_putc(&body, '\0');
        }
    }
    put_ehdr(b, EHDR_SIZE + (uint32_t)body.len);
    buf_put(b, body.data, body.len);
    for (k = 0; k < SEC_COUNT; k++) {
        uint32_t size = k == SEC_BSS ? bss_size : (uint32_t)sec[k].len;

        put_shdr(b, size, sec_info(first_global, k), k, names[k], offsets[k]);
    }
    buf_free(&body);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
