#include "elflink.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Reads an object and checks it against spec/abi/elf-v1.md: the header values, the exact
 * section list, and that every table and name lies inside the file. */

static const char *const sec_names[SEC_COUNT] = { "",        ".text",   ".data",     ".bss",
                                                  ".symtab", ".strtab", ".shstrtab", ".rel.text",
                                                  ".rel.data" };
static const uint32_t sec_types[SEC_COUNT] = { 0, 1, 1, 8, 2, 3, 3, 9, 9 };

uint32_t get_u16(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8);
}

uint32_t get_u32(const uint8_t *p)
{
    return get_u16(p) | (get_u16(p + 2) << 16);
}

void put_u32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
    p[2] = (uint8_t)((v >> 16) & 0xFFu);
    p[3] = (uint8_t)(v >> 24);
}

static int bad(const Object *o, const char *what)
{
    fprintf(stderr, "elflink: %s: %s\n", o->path, what);
    return 0;
}

static int read_file(Object *o)
{
    FILE *f = fopen(o->path, "rb");
    long size;

    if (f == NULL) {
        return bad(o, "cannot open");
    }
    if (fseek(f, 0, SEEK_END) != 0 || (size = ftell(f)) < 0 || fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return bad(o, "cannot read");
    }
    o->file_size = (size_t)size;
    o->file = malloc(o->file_size + 1u);
    if (o->file == NULL || fread(o->file, 1, o->file_size, f) != o->file_size) {
        fclose(f);
        return bad(o, "cannot read");
    }
    fclose(f);
    return 1;
}

static int check_header(const Object *o)
{
    static const uint8_t ident[7] = { 0x7F, 'E', 'L', 'F', 1, 1, 1 };
    const uint8_t *h = o->file;

    if (o->file_size < 52u || memcmp(h, ident, sizeof ident) != 0) {
        return bad(o, "not an ELF32 little-endian object");
    }
    if (get_u16(h + 16) != 1u || get_u16(h + 18) != 0xC032u || get_u32(h + 20) != 1u) {
        return bad(o, "not an ET_REL object for e_machine 0xC032");
    }
    if (get_u16(h + 46) != 40u || get_u16(h + 48) != SEC_COUNT || get_u16(h + 50) != SEC_SHSTRTAB) {
        return bad(o, "unexpected section header table");
    }
    if (get_u32(h + 32) > o->file_size || o->file_size - get_u32(h + 32) < 40u * SEC_COUNT) {
        return bad(o, "section headers outside the file");
    }
    return 1;
}

/* Reads the headers and checks each section's name, type and extent. */
static int read_sections(Object *o)
{
    const uint8_t *shdrs = o->file + get_u32(o->file + 32);
    const Section *names = &o->sec[SEC_SHSTRTAB];
    int k;

    for (k = 0; k < SEC_COUNT; k++) {
        const uint8_t *sh = shdrs + 40 * k;

        o->sec[k].offset = get_u32(sh + 16);
        o->sec[k].size = get_u32(sh + 20);
        if (get_u32(sh + 4) != sec_types[k]) {
            return bad(o, "unexpected section type");
        }
        if (k != SEC_BSS && (o->sec[k].offset > o->file_size ||
                             o->file_size - o->sec[k].offset < o->sec[k].size)) {
            return bad(o, "section outside the file");
        }
    }
    for (k = 1; k < SEC_COUNT; k++) {
        uint32_t name = get_u32(shdrs + 40 * k);
        size_t len = strlen(sec_names[k]);

        if (name >= names->size || names->size - name <= len ||
            memcmp(o->file + names->offset + name, sec_names[k], len + 1u) != 0) {
            return bad(o, "unexpected section list");
        }
    }
    if (o->sec[SEC_SYMTAB].size % 16u != 0 || o->sec[SEC_REL_TEXT].size % 8u != 0 ||
        o->sec[SEC_REL_DATA].size % 8u != 0) {
        return bad(o, "symbol or relocation table of a partial entry");
    }
    return 1;
}

/* Every name must end inside .strtab and every defined symbol must name one of the sections. */
static int read_symbols(Object *o)
{
    const Section *str = &o->sec[SEC_STRTAB];
    uint32_t i;

    if (str->size == 0 || o->file[str->offset + str->size - 1u] != '\0') {
        return bad(o, ".strtab does not end with NUL");
    }
    o->sym_count = o->sec[SEC_SYMTAB].size / 16u;
    o->syms = calloc(o->sym_count + 1u, sizeof *o->syms);
    o->resolved = calloc(o->sym_count + 1u, sizeof *o->resolved);
    if (o->syms == NULL || o->resolved == NULL) {
        return bad(o, "out of memory");
    }
    for (i = 0; i < o->sym_count; i++) {
        const uint8_t *s = o->file + o->sec[SEC_SYMTAB].offset + 16u * i;
        ElfSym *sym = &o->syms[i];

        if (get_u32(s) >= str->size) {
            return bad(o, "symbol name outside .strtab");
        }
        sym->name = (const char *)o->file + str->offset + get_u32(s);
        sym->value = get_u32(s + 4);
        sym->bind = s[12] >> 4;
        sym->shndx = get_u16(s + 14);
        if (sym->shndx != SHN_UNDEF && sym->shndx != SHN_ABS &&
            (sym->shndx < SEC_TEXT || sym->shndx > SEC_BSS)) {
            return bad(o, "symbol in an unexpected section");
        }
    }
    return 1;
}

int object_load(Object *o, const char *path)
{
    memset(o, 0, sizeof *o);
    o->path = path;
    return read_file(o) && check_header(o) && read_sections(o) && read_symbols(o);
}

void object_free(Object *o)
{
    free(o->file);
    free(o->syms);
    free(o->resolved);
}
