#include "ld.h"

/* The layout of the output (spec/abi/elf-v1.md#merged-objects). The program object comes first,
 * so that its __cc_entry stays at offset 0 of .text, and the others follow in argument order.
 * Each object's .text, .data and .bss start at a multiple of 4 in the merged section. */

#define SIZE_LIMIT 0xFFFFFFFFu

static void too_large(Link *l, const Object *o, int k)
{
    ld_error(l, o->path, ": the merged ", elf_sec_names[k], " does not fit in 32 bits", NULL);
}

/* Sizes are multiples of 4, so a section that fits keeps every base + value inside 32 bits. */
static void append(Link *l, Object *o, int k)
{
    Buffer *b = &l->sec[k];

    if (o->len[k] > SIZE_LIMIT - 3u - (uint32_t)b->len) {
        too_large(l, o, k);
        return;
    }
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

        if (o->len[SEC_BSS] > SIZE_LIMIT - 3u - l->bss_size) {
            too_large(l, o, SEC_BSS);
            return;
        }
        o->base[SEC_BSS] = l->bss_size;
        l->bss_size += (o->len[SEC_BSS] + 3u) & ~3u;
    }
}
