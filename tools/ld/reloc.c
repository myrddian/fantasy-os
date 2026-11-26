#include "ld.h"

/* The relocations of the output (spec/abi/elf-v1.md#merged-objects). Each input relocation moves
 * to the word's place in the merged section. One that resolves to a symbol some object defines
 * becomes section-relative: it names the section symbol of the target, and the target's offset
 * in the merged section is added to the addend in place. One that names an import keeps naming
 * it, with its addend unchanged. */

static void put_word(char *p, uint32_t v)
{
    p[0] = (char)(v & 0xFFu);
    p[1] = (char)((v >> 8) & 0xFFu);
    p[2] = (char)((v >> 16) & 0xFFu);
    p[3] = (char)(v >> 24);
}

/* Sets *sym to the output symbol a relocation of o against symbol s names, and returns what
 * the addend gains. */
static uint32_t target(Link *l, const Object *o, uint32_t s, uint32_t *sym)
{
    const Sym *y = &o->syms[s];
    const Entry *e;

    if (y->shndx == SHN_UNDEF) {
        e = table_slot(&l->names, y->name);
        if (e->object < 0) {
            *sym = o->import[s];
            return 0;
        }
        o = &l->objs[e->object];
        y = &o->syms[e->index];
    }
    *sym = y->shndx;
    return o->base[y->shndx] + y->value;
}

static void rewrite(Link *l, const Object *o, int section, int rel)
{
    uint32_t count = o->len[rel] / REL_SIZE;
    uint32_t r;

    for (r = 0; r < count; r++) {
        const char *entry = o->file + o->off[rel] + REL_SIZE * r;
        uint32_t at = o->base[section] + ld_u32(entry);
        char *word = l->sec[section].data + at;
        uint32_t sym = 0;
        uint32_t addend = target(l, o, ld_u32(entry + 4) >> 8, &sym);

        put_word(word, ld_u32(word) + addend);
        elf_put_u32(&l->sec[rel], at);
        elf_put_u32(&l->sec[rel], (sym << 8) | R_CONS32_32);
    }
}

void reloc_build(Link *l)
{
    int i;

    for (i = 0; i < l->count; i++) {
        rewrite(l, &l->objs[l->order[i]], SEC_TEXT, SEC_REL_TEXT);
        rewrite(l, &l->objs[l->order[i]], SEC_DATA, SEC_REL_DATA);
    }
}
