#include "test.h"

#include <string.h>

#include "../elf.h"

/* elf_parse (kernel/elf.c) on NOLIBC's object from the system disk, read into a word-aligned
 * buffer, and on copies with one or two words damaged. NOLIBC links no C library, so it is small,
 * and its names are fewer than its section names. */

#define OBJECT_WORDS 512u

static uint32_t object[OBJECT_WORDS];
static uint32_t damaged[OBJECT_WORDS];

/* elf_parse of the object after the change of the word at byte offset at to value, and of
 * the word at at2 to value2 (at2 = at for one change). */
static int32_t parse_damaged2(uint32_t size, uint32_t at, uint32_t value, uint32_t at2,
                              uint32_t value2)
{
    ElfObject parsed;

    memcpy(damaged, object, size);
    damaged[at / 4u] = value;
    if (at2 != at) {
        damaged[at2 / 4u] = value2;
    }
    return elf_parse((uint8_t *)damaged, size, &parsed);
}

static int32_t parse_damaged(uint32_t size, uint32_t at, uint32_t value)
{
    return parse_damaged2(size, at, value, at, value);
}

/* .strtab moved onto .shstrtab, which ends in NUL and is longer, so its own checks pass and only
 * the overlap check gives -8. */
static int32_t parse_overlapped(uint32_t size, const ElfObject *parsed)
{
    uint32_t strtab = object[8] + ELF_STRTAB * 40u; /* e_shoff, then the section header */

    return parse_damaged2(size, strtab + 16u, parsed->offset[ELF_SHSTRTAB], strtab + 20u,
                          parsed->length[ELF_SHSTRTAB]);
}

/* elf_parse refuses what breaks elf-v1.md: -9 for no CONS-32 object, -8 for a corrupt one. */
bool test_elf_parse_checks(void)
{
    ElfObject parsed;
    int32_t size = FileRead("/BIN/TST/NOLIBC", (uint8_t *)object, sizeof object);
    uint32_t rel;
    uint32_t symtab;

    CHECK(size > 0 && (uint32_t)size <= sizeof object);
    CHECK(elf_parse((uint8_t *)object, (uint32_t)size, &parsed) == 0);
    rel = parsed.offset[ELF_REL_TEXT];
    symtab = parsed.offset[ELF_SYMTAB];
    CHECK(parsed.length[ELF_REL_TEXT] > 0);
    CHECK(parse_damaged((uint32_t)size, 16, 0xC0330001u) == KERR_NOT_PROGRAM);
    CHECK(parse_damaged((uint32_t)size, 48, 0x0006000Au) == KERR_CORRUPT);
    CHECK(parse_damaged((uint32_t)size, rel, parsed.length[ELF_TEXT]) == KERR_CORRUPT);
    CHECK(parse_damaged((uint32_t)size, rel + 4u, object[rel / 4u + 1u] | 2u) == KERR_CORRUPT);
    CHECK(parse_damaged((uint32_t)size, symtab + 16u, parsed.length[ELF_STRTAB]) == KERR_CORRUPT);
    CHECK(parsed.length[ELF_SHSTRTAB] > parsed.length[ELF_STRTAB]);
    CHECK(parse_overlapped((uint32_t)size, &parsed) == KERR_CORRUPT);
    CHECK(elf_parse((uint8_t *)object, 51, &parsed) == KERR_NOT_PROGRAM);
    return elf_parse((uint8_t *)object, (uint32_t)size - 4u, &parsed) == KERR_CORRUPT;
}
