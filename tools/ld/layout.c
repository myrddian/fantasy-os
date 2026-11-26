#include "ld.h"

/* The layout of the output (spec/abi/elf-v1.md#merged-objects). The program object comes first,
 * so that its __cc_entry stays at offset 0 of .text, and the others follow in argument order.
 * Each object's .text, .data and .bss start at a multiple of 4 in the merged section. */

static void append(Link *l, Object *o, int k)
{
    Buffer *b = &l->sec[k];

    while (b->len % 4u != 0) {
        buf_putc(b, '\0');
    }
    o->base[k] = (uint32_t)b->len;
    buf_put(b, o->file + o->off[k], o->len[k]);
}

void layout_build(Link *l)
{
    int n = 1;
    int i;

    l->order = ld_alloc((size_t)l->count, sizeof *l->order);
    l->order[0] = l->entry;
    for (i = 0; i < l->count; i++) {
        if (i != l->entry) {
            l->order[n] = i;
            n++;
        }
    }
    for (i = 0; i < l->count; i++) {
        append(l, &l->objs[l->order[i]], SEC_TEXT);
    }
    for (i = 0; i < l->count; i++) {
        append(l, &l->objs[l->order[i]], SEC_DATA);
    }
    for (i = 0; i < l->count; i++) {
        Object *o = &l->objs[l->order[i]];

        o->base[SEC_BSS] = l->bss_size;
        l->bss_size += (o->len[SEC_BSS] + 3u) & ~3u;
    }
}
