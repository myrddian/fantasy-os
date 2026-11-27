#include "ld.h"

#include "sys.h"

#include <stdlib.h>
#include <string.h>

/*
 * ld [--export NAME]... -o OUT OBJ... (spec/abi/elf-v1.md#merged-objects). Reads and checks every
 * object, resolves the globals across them, lays out the merged sections, builds the symbol
 * table and the relocations and writes one program object. Any error writes nothing and exits
 * with status 1.
 */

static const char usage[] = "usage: ld [--export NAME]... -o OUT OBJ...\n";

/* Fills l's paths and exports from the arguments and sets *out. Returns 0 on a usage error. */
static int parse_args(Link *l, int argc, char **argv, const char **out)
{
    int i;

    l->objs = ld_alloc((size_t)argc, sizeof *l->objs);
    l->exports = ld_alloc((size_t)argc, sizeof *l->exports);
    for (i = 1; i < argc; i++) {
        int has_value = i + 1 < argc;

        if (strcmp(argv[i], "-o") == 0 && has_value && *out == NULL) {
            i++;
            *out = argv[i];
        } else if (strcmp(argv[i], "--export") == 0 && has_value) {
            i++;
            l->exports[l->export_count] = argv[i];
            l->export_count++;
        } else if (argv[i][0] == '-') {
            return 0;
        } else {
            l->objs[l->count].path = argv[i];
            l->count++;
        }
    }
    return *out != NULL && l->count > 0;
}

static int write_output(Link *l, const char *out)
{
    Buffer file;
    int failed;

    buf_init(&file);
    elf_write_file(l->sec, l->bss_size, l->first_global, &file);
    failed = sys_write_file(out, file.data, file.len);
    buf_free(&file);
    if (failed) {
        ld_error(l, "cannot write ", out, NULL);
    }
    return !failed;
}

/* Every step runs only when the ones before it found no error, so that nothing is written. */
static int link_objects(Link *l, const char *out)
{
    int i;

    for (i = 0; i < l->count; i++) {
        const char *path = l->objs[i].path;

        object_load(l, &l->objs[i], path);
    }
    if (l->errors == 0) {
        names_collect(l);
    }
    if (l->errors == 0) {
        layout_build(l);
    }
    if (l->errors != 0) {
        return 0;
    }
    symtab_build(l);
    reloc_build(l);
    return write_output(l, out);
}

static void link_free(Link *l)
{
    int i;
    int k;

    for (i = 0; i < l->count; i++) {
        object_free(&l->objs[i]);
    }
    for (k = 0; k < SEC_COUNT; k++) {
        buf_free(&l->sec[k]);
    }
    free(l->objs);
    free(l->exports);
    free(l->order);
    free(l->names.slots);
}

int main(int argc, char **argv)
{
    static Link l;
    const char *out = NULL;
    int ok;
    int k;

    buf_tool_name = "ld";
    memset(&l, 0, sizeof l);
    for (k = 0; k < SEC_COUNT; k++) {
        buf_init(&l.sec[k]);
    }
    if (argc < 2 || !parse_args(&l, argc, argv, &out)) {
        sys_diag(usage);
        link_free(&l);
        return 1;
    }
    ok = link_objects(&l, out);
    link_free(&l);
    return ok ? 0 : 1;
}
