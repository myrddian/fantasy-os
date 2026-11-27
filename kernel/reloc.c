#include "reloc.h"

#include <string.h>

/* .text at the block's start, then .data, then .bss. */
uint32_t reloc_section_base(const ElfObject *object, uint32_t block, uint32_t section)
{
    uint32_t base = block;

    if (section > ELF_TEXT) {
        base += object->length[ELF_TEXT];
    }
    if (section > ELF_DATA) {
        base += object->length[ELF_DATA];
    }
    return base;
}

/* Copies .text and .data from the file into the block and clears .bss. */
void reloc_place(const ElfObject *object, uint32_t block)
{
    uint32_t data = reloc_section_base(object, block, ELF_DATA);
    uint32_t bss = reloc_section_base(object, block, ELF_BSS);

    memcpy((void *)block, object->file + object->offset[ELF_TEXT], object->length[ELF_TEXT]);
    memcpy((void *)data, object->file + object->offset[ELF_DATA], object->length[ELF_DATA]);
    memset((void *)bss, 0, object->length[ELF_BSS]);
}

/* Gives every symbol its final address, kept in place of its st_value: a defined one its
 * section's base plus its value, an absolute one its value and an undefined one what resolve
 * gives its name. Returns NULL, or the first undefined name that resolve does not know. */
const char *reloc_resolve(const ElfObject *object, uint32_t block, RelocResolve resolve, void *ctx)
{
    ElfSymbol symbol;
    uint32_t address;
    uint32_t i;

    for (i = 1; i < object->symbol_count; i++) {
        elf_symbol(object, i, &symbol);
        if (symbol.section == ELF_SHN_ABS) {
            continue;
        }
        if (symbol.section != ELF_SHN_UNDEF) {
            address = reloc_section_base(object, block, symbol.section) + symbol.value;
        } else if ((address = resolve(symbol.name, ctx)) == 0) {
            return symbol.name;
        }
        elf_set_value(object, i, address);
    }
    return NULL;
}

/* Adds S, the symbol's final address, to each relocated word of one section, whose addend A is
 * in place. */
static void relocate(const ElfObject *object, uint32_t block, uint32_t rel, uint32_t section)
{
    const uint32_t *r = elf_words(object, rel);
    const uint32_t *symbols = elf_words(object, ELF_SYMTAB);
    uint32_t base = reloc_section_base(object, block, section);
    uint32_t count = object->length[rel] / (ELF_REL_WORDS * 4u);
    uint32_t i;

    for (i = 0; i < count; i++, r += ELF_REL_WORDS) {
        *(uint32_t *)(base + r[0]) += symbols[(r[1] >> 8) * ELF_SYMBOL_WORDS + 1u];
    }
}

/* Applies the relocations of .text and .data, once reloc_resolve has succeeded. */
void reloc_apply(const ElfObject *object, uint32_t block)
{
    relocate(object, block, ELF_REL_TEXT, ELF_TEXT);
    relocate(object, block, ELF_REL_DATA, ELF_DATA);
}
