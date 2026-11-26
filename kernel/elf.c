#include "elf.h"

#include <string.h>

/* Checks an object read into memory against spec/abi/elf-v1.md before load.c trusts any of it. A
 * file that is not an ELF32 ET_REL object for e_machine C032, or is a library object without
 * __cc_entry at offset 0 of .text, is not a program (-9). An object whose headers, tables, names,
 * symbols or relocations break the spec, or whose header, section header table and sections
 * overlap in the file, is corrupt (-8). An accepted object's every table, name and relocated
 * word lies inside the file or its section, so linking it cannot stray.
 *
 * The file is word aligned, as the system heap gives it, and the spec starts every section and
 * the section header table at a multiple of 4, which is checked, so the tables are read as
 * little-endian words. */

#define HEADER_BYTES 52u
#define SECTION_HEADER_WORDS 10u
#define TYPE_AND_MACHINE 0xC0320001u /* e_type 1 (ET_REL), e_machine C032 */
#define SHENTSIZE_AND_PHNUM 0x00280000u
#define SHNUM_AND_SHSTRNDX 0x00060009u
#define R_CONS32_32 1u

enum { SH_NAME, SH_TYPE, SH_FLAGS, SH_ADDR, SH_OFFSET, SH_SIZE, SH_LINK, SH_INFO };

static const char *const section_names[ELF_SECTIONS] = {
    "", ".text", ".data", ".bss", ".symtab", ".strtab", ".shstrtab", ".rel.text", ".rel.data",
};
static const uint32_t section_types[ELF_SECTIONS] = { 0, 1, 1, 8, 2, 3, 3, 9, 9 };
static const uint8_t ident[7] = { 0x7F, 'E', 'L', 'F', 1, 1, 1 };

static const uint32_t *words_at(const uint8_t *file, uint32_t offset)
{
    return (const uint32_t *)(const void *)(file + offset);
}

/* The header and the section header table's place: -9 for a file that is no CONS-32 object. */
static int32_t check_header(const uint8_t *file, uint32_t size, uint32_t *shoff)
{
    const uint32_t *h = words_at(file, 0);

    if (size < HEADER_BYTES || memcmp(file, ident, sizeof ident) != 0 || h[4] != TYPE_AND_MACHINE ||
        h[5] != 1u) {
        return KERR_NOT_PROGRAM;
    }
    *shoff = h[8];
    if (h[11] != SHENTSIZE_AND_PHNUM || h[12] != SHNUM_AND_SHSTRNDX || *shoff % 4u != 0 ||
        *shoff > size || size - *shoff < ELF_SECTIONS * SECTION_HEADER_WORDS * 4u) {
        return KERR_CORRUPT;
    }
    return 0;
}

/* Whether the NUL-terminated string at offset of table is want. */
static bool names(const ElfObject *object, uint32_t table, uint32_t offset, const char *want)
{
    uint32_t length = (uint32_t)strlen(want);

    return offset < object->length[table] && object->length[table] - offset > length &&
           memcmp(object->file + object->offset[table] + offset, want, length + 1u) == 0;
}

/* Each section's type, extent and name, and the sizes of its entries. */
static int32_t check_sections(ElfObject *object, uint32_t size, uint32_t shoff)
{
    const uint32_t *headers = words_at(object->file, shoff);
    uint32_t k;

    for (k = 0; k < ELF_SECTIONS; k++) {
        const uint32_t *sh = headers + k * SECTION_HEADER_WORDS;

        object->offset[k] = sh[SH_OFFSET];
        object->length[k] = sh[SH_SIZE];
        if (sh[SH_TYPE] != section_types[k]) {
            return KERR_CORRUPT;
        }
        if (k == ELF_NULL || k == ELF_BSS) {
            continue;
        }
        if (object->offset[k] % 4u != 0 || object->offset[k] > size ||
            size - object->offset[k] < object->length[k]) {
            return KERR_CORRUPT;
        }
    }
    for (k = 1; k < ELF_SECTIONS; k++) {
        uint32_t name = headers[k * SECTION_HEADER_WORDS + SH_NAME];

        if (!names(object, ELF_SHSTRTAB, name, section_names[k])) {
            return KERR_CORRUPT;
        }
    }
    object->symbol_count = object->length[ELF_SYMTAB] / (ELF_SYMBOL_WORDS * 4u);
    object->first_global = headers[ELF_SYMTAB * SECTION_HEADER_WORDS + SH_INFO];
    if (object->length[ELF_TEXT] % 4u != 0 || object->length[ELF_DATA] % 4u != 0 ||
        object->length[ELF_BSS] % 4u != 0 ||
        object->length[ELF_SYMTAB] % (ELF_SYMBOL_WORDS * 4u) != 0 ||
        object->length[ELF_REL_TEXT] % (ELF_REL_WORDS * 4u) != 0 ||
        object->length[ELF_REL_DATA] % (ELF_REL_WORDS * 4u) != 0 ||
        object->first_global > object->symbol_count) {
        return KERR_CORRUPT;
    }
    return 0;
}

/* The header, the section header table and the file extents of every section but .bss must be
 * disjoint, so writing the final addresses into .symtab (elf_set_value) cannot change a checked
 * name, relocation or table. Empty extents overlap nothing. The slots of the null section and
 * .bss, which have no file extent, hold the header and the section header table. */
static int32_t check_disjoint(const ElfObject *object, uint32_t shoff)
{
    uint32_t start[ELF_SECTIONS];
    uint32_t end[ELF_SECTIONS];
    uint32_t i;
    uint32_t j;

    start[ELF_NULL] = 0;
    end[ELF_NULL] = HEADER_BYTES;
    start[ELF_BSS] = shoff;
    end[ELF_BSS] = shoff + ELF_SECTIONS * SECTION_HEADER_WORDS * 4u;
    for (i = 1; i < ELF_SECTIONS; i++) {
        if (i != ELF_BSS) {
            start[i] = object->offset[i];
            end[i] = object->offset[i] + object->length[i];
        }
    }
    for (i = 0; i < ELF_SECTIONS; i++) {
        for (j = i + 1; j < ELF_SECTIONS; j++) {
            if (start[i] < end[i] && start[j] < end[j] && start[i] < end[j] && start[j] < end[i]) {
                return KERR_CORRUPT;
            }
        }
    }
    return 0;
}

/* Every name ends inside .strtab, and every defined symbol lies in its section. */
static int32_t check_symbols(const ElfObject *object)
{
    uint32_t strings = object->length[ELF_STRTAB];
    uint32_t i;

    if (strings == 0 || object->file[object->offset[ELF_STRTAB] + strings - 1u] != 0) {
        return KERR_CORRUPT;
    }
    for (i = 0; i < object->symbol_count; i++) {
        const uint32_t *s = elf_words(object, ELF_SYMTAB) + i * ELF_SYMBOL_WORDS;
        uint32_t section = s[3] >> 16;

        if (s[0] >= strings) {
            return KERR_CORRUPT;
        }
        if (section >= ELF_TEXT && section <= ELF_BSS && s[1] <= object->length[section]) {
            continue;
        }
        if (section != ELF_SHN_UNDEF && section != ELF_SHN_ABS) {
            return KERR_CORRUPT;
        }
    }
    return 0;
}

/* Every relocation is R_CONS32_32 on a whole word of its section and names a real symbol. */
static int32_t check_relocations(const ElfObject *object, uint32_t rel, uint32_t target)
{
    const uint32_t *r = elf_words(object, rel);
    uint32_t count = object->length[rel] / (ELF_REL_WORDS * 4u);
    uint32_t i;

    for (i = 0; i < count; i++, r += ELF_REL_WORDS) {
        uint32_t symbol = r[1] >> 8;

        if ((r[1] & 0xFFu) != R_CONS32_32 || symbol == 0 || symbol >= object->symbol_count ||
            r[0] % 4u != 0 || r[0] >= object->length[target]) {
            return KERR_CORRUPT;
        }
    }
    return 0;
}

/* A program object defines the global __cc_entry at offset 0 of .text. */
static bool is_program(const ElfObject *object)
{
    ElfSymbol symbol;
    uint32_t i;

    for (i = object->first_global; i < object->symbol_count; i++) {
        elf_symbol(object, i, &symbol);
        if (strcmp(symbol.name, "__cc_entry") == 0) {
            return symbol.section == ELF_TEXT && symbol.value == 0;
        }
    }
    return false;
}

/* Checks the size bytes at file. Returns 0 and fills object, -9 or -8. */
int32_t elf_parse(uint8_t *file, uint32_t size, ElfObject *object)
{
    uint32_t shoff;
    int32_t result = check_header(file, size, &shoff);

    memset(object, 0, sizeof *object);
    object->file = file;
    if (result == 0) {
        result = check_sections(object, size, shoff);
    }
    if (result == 0) {
        result = check_disjoint(object, shoff);
    }
    if (result == 0) {
        result = check_symbols(object);
    }
    if (result == 0) {
        result = check_relocations(object, ELF_REL_TEXT, ELF_TEXT);
    }
    if (result == 0) {
        result = check_relocations(object, ELF_REL_DATA, ELF_DATA);
    }
    if (result == 0 && !is_program(object)) {
        result = KERR_NOT_PROGRAM;
    }
    return result;
}

/* The words of a section that elf_parse accepted. */
const uint32_t *elf_words(const ElfObject *object, uint32_t section)
{
    return words_at(object->file, object->offset[section]);
}

void elf_symbol(const ElfObject *object, uint32_t index, ElfSymbol *out)
{
    const uint32_t *s = elf_words(object, ELF_SYMTAB) + index * ELF_SYMBOL_WORDS;

    out->name = (const char *)object->file + object->offset[ELF_STRTAB] + s[0];
    out->value = s[1];
    out->bind = (s[3] >> 4) & 0xFu;
    out->type = s[3] & 0xFu;
    out->section = s[3] >> 16;
}

/* Overwrites a symbol's st_value in the file, so load.c keeps each final address in place. */
void elf_set_value(const ElfObject *object, uint32_t index, uint32_t value)
{
    uint32_t *s = (uint32_t *)(void *)(object->file + object->offset[ELF_SYMTAB]);

    s[index * ELF_SYMBOL_WORDS + 1u] = value;
}
