#include "elflink.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/*
 * elflink -o out.c32n -base ADDR obj... (spec/abi/elf-v1.md#elflink). Lays out every object's
 * .text and .data from ADDR in command-line order, then every .bss, resolves the globals across
 * the objects, applies R_CONS32_32 and writes a C32N v2 image with the stub of stub.c at 0. The
 * entry is the __cc_entry of the one program object among them.
 */

#define IMAGE_LIMIT 0x00C00000u

static int place(Link *l, Section *s, uint32_t *addr, const char *path)
{
    if (s->size > IMAGE_LIMIT - *addr) {
        return link_error(l, "the image does not fit below 00C00000 at", path);
    }
    s->addr = *addr;
    *addr = (*addr + s->size + 3u) & ~3u;
    return 1;
}

/* Each object's .text then .data from base, then the .bss of every object, each aligned to 4,
 * so that BSS lies past the image end. The heap starts at the BSS end rounded up to 8. */
static int lay_out(Link *l, uint32_t base)
{
    uint32_t addr = base;
    int i;

    for (i = 0; i < l->count; i++) {
        if (!place(l, &l->objs[i].sec[SEC_TEXT], &addr, l->objs[i].path) ||
            !place(l, &l->objs[i].sec[SEC_DATA], &addr, l->objs[i].path)) {
            return 0;
        }
    }
    l->image_end = addr;
    l->stub.bss_start = addr;
    for (i = 0; i < l->count; i++) {
        if (!place(l, &l->objs[i].sec[SEC_BSS], &addr, l->objs[i].path)) {
            return 0;
        }
    }
    l->stub.bss_end = addr;
    l->stub.heap_start = (addr + 7u) & ~7u;
    if (l->stub.heap_start > IMAGE_LIMIT) {
        return link_error(l, "the heap starts above 00C00000 after", l->objs[l->count - 1].path);
    }
    return 1;
}

/* Copies one object's .text or .data into the image and adds S to each word that its
 * relocation section names, whose addend A is in place. */
static void relocate(Link *l, uint8_t *image, const Object *o, int target, int rel)
{
    const Section *t = &o->sec[target];
    uint32_t r;

    memcpy(image + t->addr, o->file + t->offset, t->size);
    for (r = 0; r < o->sec[rel].size / 8u; r++) {
        const uint8_t *entry = o->file + o->sec[rel].offset + 8u * r;
        uint32_t offset = get_u32(entry);
        uint32_t info = get_u32(entry + 4);
        uint8_t *at = image + t->addr + offset;

        if ((info & 0xFFu) != R_CONS32_32 || (info >> 8) == 0 || (info >> 8) >= o->sym_count ||
            offset > t->size || t->size - offset < 4u) {
            link_error(l, "bad relocation in", o->path);
            continue;
        }
        put_u32(at, get_u32(at) + o->resolved[info >> 8]);
    }
}

static int write_image(const char *path, const uint8_t *image, uint32_t size)
{
    static const uint8_t header[8] = { 'C', '3', '2', 'N', 2, 0, 0, 0 };
    FILE *f = fopen(path, "wb");
    int ok;

    if (f == NULL) {
        fprintf(stderr, "elflink: cannot write %s\n", path);
        return 0;
    }
    ok = fwrite(header, 1, sizeof header, f) == sizeof header &&
         fwrite(image, 1, size, f) == size;
    ok = fclose(f) == 0 && ok;
    if (!ok) {
        fprintf(stderr, "elflink: cannot write %s\n", path);
    }
    return ok;
}

/* Lays out, resolves and relocates the loaded objects and writes the image. */
static int link_objects(Link *l, uint32_t base, const char *out)
{
    uint32_t defined[STUB_DEFINED];
    uint8_t *image;
    int i;
    int ok;

    if (base < stub_build(NULL, &l->stub, defined) || base % 4u != 0 || !lay_out(l, base)) {
        if (l->errors == 0) {
            fprintf(stderr, "elflink: -base must be a multiple of 4 past the stub\n");
        }
        return 0;
    }
    find_entry(l);
    collect_globals(l, defined);
    resolve(l);
    image = calloc(l->image_end, 1);
    if (image == NULL) {
        return link_error(l, "out of memory for", out);
    }
    for (i = 0; i < l->count; i++) {
        relocate(l, image, &l->objs[i], SEC_TEXT, SEC_REL_TEXT);
        relocate(l, image, &l->objs[i], SEC_DATA, SEC_REL_DATA);
    }
    stub_build(image, &l->stub, defined);
    ok = l->errors == 0 && write_image(out, image, l->image_end);
    free(image);
    return ok;
}

static const char usage[] = "usage: elflink -o out.c32n -base ADDR obj...\n";

int main(int argc, char **argv)
{
    static Link l;
    const char *out = NULL;
    const char *base_text = NULL;
    char *end = NULL;
    unsigned long base = 0;
    int ok = 1;
    int i;

    for (i = 1; i < argc; i++) {
        if ((strcmp(argv[i], "-o") == 0 || strcmp(argv[i], "-base") == 0) && i + 1 < argc) {
            *(argv[i][1] == 'o' ? &out : &base_text) = argv[i + 1];
            i++;
        } else if (argv[i][0] != '-' && l.count < MAX_OBJECTS) {
            ok = object_load(&l.objs[l.count], argv[i]) && ok;
            l.count++;
        } else {
            ok = 0;
        }
    }
    if (base_text != NULL) {
        base = strtoul(base_text, &end, 16);
    }
    if (out == NULL || base_text == NULL || *end != '\0' || base >= IMAGE_LIMIT || l.count == 0) {
        fputs(usage, stderr);
        ok = 0;
    }
    ok = ok && link_objects(&l, (uint32_t)base, out);
    for (i = 0; i < l.count; i++) {
        object_free(&l.objs[i]);
    }
    return ok ? 0 : 1;
}
