/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "source.h"

#include <kernel.h>
#include <stdlib.h>
#include <string.h>

#define SEED_SOURCE_BYTES 65536u

static void advance_location(LispSourceLocation *location, const char *from, const char *to)
{
    for (; from < to; from++) {
        if (*from == '\n') {
            location->line++;
            location->column = 1;
        } else if (((uint8_t)*from & 0xc0u) != 0x80u) {
            location->column++;
        }
    }
}

static bool evaluate_source(LispWorld *world, const char *source, const char *path, LispSourceRun *run)
{
    uint32_t mark = lisp_root_mark(world);
    LispValue form = LISP_NIL;
    run->stage = "eval";
    if (!lisp_root_push(world, &form, 1)) {
        return false;
    }
    const LispSourceLocation *previous = world->source_location;
    LispSourceLocation location = {path, run->version, 1, 1, LISP_NIL};
    const char *cursor = source;
    while (world->error == NULL && !world->debugger_aborted) {
        const char *start;
        run->stage = "read";
        bool read = lisp_read_located(world, &source, &form, &start);
        advance_location(&location, cursor, start);
        run->line = location.line;
        run->column = location.column;
        if (!read) {
            break;
        }
        run->stage = "eval";
        location.form = form;
        world->source_location = &location;
        run->result = lisp_eval(world, form, LISP_NIL, 0);
        world->source_location = previous;
        if (world->error == NULL && !world->debugger_aborted) {
            run->forms++;
        }
        cursor = start;
    }
    lisp_root_restore(world, mark);
    return world->error == NULL && !world->debugger_aborted;
}

char *lisp_read_source_bytes(LispWorld *world, const char *path, uint32_t *version)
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
    KFileStat after;
    if (FileRead(path, (uint8_t *)buffer, file.size) != (int32_t)file.size ||
        (version != NULL && (FileStat(path, &after) != 0 || after.is_dir != 0 ||
                             after.stamp != file.stamp || after.size != file.size)) ||
        memchr(buffer, 0, file.size) != NULL) {
        free(buffer);
        lisp_error(world, "file-error: unreadable, changed or invalid source file");
        return NULL;
    }
    if (version != NULL) {
        *version = file.stamp;
    }
    buffer[file.size] = 0;
    return buffer;
}

char *lisp_source_bytes(LispWorld *world, const char *path)
{
    return lisp_read_source_bytes(world, path, NULL);
}

bool lisp_source_run(LispWorld *world, const char *path, bool seed, LispSourceRun *run)
{
    *run = (LispSourceRun){.result = LISP_NIL, .stage = "file"};
    char *buffer = lisp_read_source_bytes(world, path, &run->version);
    if (buffer == NULL) {
        return false;
    }
    bool previous = world->loading_seed;
    world->loading_seed = seed;
    bool ok = evaluate_source(world, buffer, path, run);
    world->loading_seed = previous;
    free(buffer);
    return ok;
}

bool lisp_load_source(LispWorld *world, const char *path)
{
    LispSourceRun run;
    return lisp_source_run(world, path, true, &run);
}

bool lisp_eval_source(LispWorld *world, const char *path)
{
    LispSourceRun run;
    return lisp_source_run(world, path, false, &run);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
