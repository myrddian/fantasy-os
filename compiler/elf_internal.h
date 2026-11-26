#ifndef CONS32_COMPILER_ELF_INTERNAL_H
#define CONS32_COMPILER_ELF_INTERNAL_H

#include "elf_out.h"

/* Shared by elf_out.c, which builds the sections, and elf_file.c, which writes the file. */

/* The section list of spec/abi/elf-v1.md, by index. */
enum {
    SEC_UNDEF, SEC_TEXT, SEC_DATA, SEC_BSS, SEC_SYMTAB, SEC_STRTAB, SEC_SHSTRTAB, SEC_REL_TEXT,
    SEC_REL_DATA, SEC_COUNT
};

/* Encodings of the ELF specification and the values that spec/abi/elf-v1.md chooses. */
#define SHN_ABS 0xFFF1u
#define EHDR_SIZE 52u
#define SHDR_SIZE 40u
#define SYM_SIZE 16u
#define REL_SIZE 8u
#define E_MACHINE_CONS32 0xC032u
#define R_CONS32_32 1u /* S + A, the 32-bit word at the offset holding A */

typedef struct ElfOut {
    const Image *im;
    int *entry_sec;   /* per list entry: SEC_TEXT or SEC_DATA */
    int *sym_sec;     /* per image symbol: a SEC_ value, or SHN_ABS */
    uint32_t *sym_off; /* offset in its section, or the absolute address */
    int *sym_index;   /* index in .symtab, or 0 when the symbol has no entry */
    int first_global;
    Buffer sec[SEC_COUNT];
} ElfOut;

void elf_put_u16(Buffer *b, uint32_t v);
void elf_put_u32(Buffer *b, uint32_t v);
/* The ELF header, the section contents in order, each padded to 4, then the section headers. */
void elf_write_file(ElfOut *e, Buffer *b);

#endif
