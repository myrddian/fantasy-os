/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "ld.h"

#include <stdlib.h>

/* The relocations of the output (spec/abi/elf-v1.md#merged-objects). Each input relocation moves
 * to the word's place in the merged section. One that resolves to a symbol some object defines
 * becomes section-relative: it names the section symbol of the target, and the target's offset
 * in the merged section is added to the addend in place. One that names an import keeps naming
 * it, with its addend unchanged. */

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

static void rewrite(Link *l, const Object *o, int section, int rel, const ElfText *text)
{
    uint32_t count = o->len[rel] / REL_SIZE;
    uint32_t r;

    for (r = 0; r < count; r++) {
        const char *entry = o->file + o->off[rel] + REL_SIZE * r;
        uint32_t at = o->base[section] + ld_u32(entry);
        char *word = l->sec[section].data + at;
        uint32_t info = ld_u32(entry + 4);
        uint32_t sym = 0;
        uint32_t addend = ld_u32(word) + target(l, o, info >> 8, &sym);
        Op op;

        if (section == SEC_TEXT && elf_text_operand(text, at, &op) && elf_text_transfer(op) &&
            sym <= SEC_BSS && (sym != SEC_TEXT || !elf_text_start(text, addend))) {
            ld_error(l, o->path, ": control relocation does not name an instruction start", NULL);
            return;
        }
        elf_set_u32(word, addend);
        elf_put_u32(&l->sec[rel], at);
        elf_put_u32(&l->sec[rel], (sym << 8) | (info & 0xffu));
    }
}

void reloc_build(Link *l)
{
    ElfText text = {(const uint8_t *)l->sec[SEC_TEXT].data, (uint32_t)l->sec[SEC_TEXT].len, NULL};
    size_t map = (size_t)elf_text_map_bytes(text.size) + 1u;
    uint8_t *targets = ld_alloc(map, 1);
    int i;

    text.starts = ld_alloc(map, 1);
    if (!elf_text_scan(&text, targets)) {
        ld_error(l, "invalid merged packed text", NULL);
    }
    free(targets);
    for (i = 0; i < l->count && l->errors == 0; i++) {
        rewrite(l, &l->objs[l->order[i]], SEC_TEXT, SEC_REL_TEXT, &text);
        rewrite(l, &l->objs[l->order[i]], SEC_DATA, SEC_REL_DATA, &text);
    }
    free(text.starts);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
