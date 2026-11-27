#include "lisp.h"

#include <kernel.h>
#include <stdlib.h>
#include <string.h>

#define SEED_SOURCE_BYTES 65536u

static bool evaluate_source(LispWorld *world, const char *source)
{
    uint32_t mark = lisp_root_mark(world);
    LispValue form = LISP_NIL;
    if (!lisp_root_push(world, &form, 1)) {
        return false;
    }
    while (lisp_read_next(world, &source, &form)) {
        lisp_eval(world, form, LISP_NIL, 0);
        if (world->error != NULL) {
            break;
        }
    }
    lisp_root_restore(world, mark);
    return world->error == NULL;
}

char *lisp_source_bytes(LispWorld *world, const char *path)
{
    KFileStat file;
    if (FileStat(path, &file) != 0 || file.is_dir != 0 || file.size > SEED_SOURCE_BYTES) {
        lisp_error(world, "file-error: expected a Lisp source file up to 64 KiB");
        return NULL;
    }
    char *buffer = malloc(file.size + 1u);
    if (buffer == NULL) {
        lisp_error(world, "storage-condition: cannot allocate source buffer");
        return NULL;
    }
    if (FileRead(path, (uint8_t *)buffer, file.size) != (int32_t)file.size ||
        memchr(buffer, 0, file.size) != NULL) {
        free(buffer);
        lisp_error(world, "file-error: unreadable, changed or invalid source file");
        return NULL;
    }
    buffer[file.size] = 0;
    return buffer;
}

static bool load_source(LispWorld *world, const char *path, bool seed)
{
    char *buffer = lisp_source_bytes(world, path);
    if (buffer == NULL) {
        return false;
    }
    bool previous = world->loading_seed;
    world->loading_seed = seed;
    bool ok = evaluate_source(world, buffer);
    world->loading_seed = previous;
    free(buffer);
    return ok;
}


bool lisp_load_source(LispWorld *world, const char *path)
{
    return load_source(world, path, true);
}

bool lisp_eval_source(LispWorld *world, const char *path)
{
    return load_source(world, path, false);
}
