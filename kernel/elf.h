#ifndef CONS32_KERNEL_ELF_H
#define CONS32_KERNEL_ELF_H

/* The loader's view of an ELF relocatable object v1 (spec/abi/elf-v1.md). elf.c checks an object
 * read into memory against the spec, and load.c places, links and starts it. */

#include "kernel.h"

/* The nine sections, by index. */
enum {
    ELF_NULL,
    ELF_TEXT,
    ELF_DATA,
    ELF_BSS,
    ELF_SYMTAB,
    ELF_STRTAB,
    ELF_SHSTRTAB,
    ELF_REL_TEXT,
    ELF_REL_DATA,
    ELF_SECTIONS
};

#define ELF_SHN_UNDEF 0u
#define ELF_SHN_ABS 0xFFF1u
#define ELF_STB_GLOBAL 1u
#define ELF_STT_FUNC 2u
#define ELF_SYMBOL_WORDS 4u
#define ELF_REL_WORDS 2u

/* An object that elf_parse accepted. Every table lies in the file, word aligned. */
typedef struct ElfObject {
    uint8_t *file;
    uint32_t offset[ELF_SECTIONS];
    uint32_t length[ELF_SECTIONS];
    uint32_t symbol_count;
    uint32_t first_global;
} ElfObject;

typedef struct ElfSymbol {
    const char *name;
    uint32_t value;
    uint32_t section; /* st_shndx */
    uint32_t bind;
    uint32_t type;
} ElfSymbol;

/* elf.c */
int32_t elf_parse(uint8_t *file, uint32_t size, ElfObject *object);
void elf_symbol(const ElfObject *object, uint32_t index, ElfSymbol *out);
void elf_set_value(const ElfObject *object, uint32_t index, uint32_t value);
const uint32_t *elf_words(const ElfObject *object, uint32_t section);

#endif
