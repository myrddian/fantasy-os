/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "arena_address.h"
#include "heap.h"
#include "module.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define HOST_RAM_BYTES (16u * 1024u * 1024u)

uint8_t *lisp_host_arena;
uint32_t lisp_host_ram_size = HOST_RAM_BYTES;

static bool write_cache(const char *path, const ModuleBuffer *module)
{
    FILE *file = fopen(path, "wb");
    if (file == NULL) {
        return false;
    }
    bool written = fwrite(module->bytes, 1, module->size, file) == module->size;
    return fclose(file) == 0 && written;
}

int main(int argc, char **argv)
{
    bool application = argc == 4 && strcmp(argv[1], "--demo") == 0;
    if (argc != 3 && !application) {
        fputs("Usage: cons32-lispcache compiler|/LISP/SOURCE.LSP OUTPUT\n"
              "       cons32-lispcache --demo SOURCE OUTPUT\n", stderr);
        return 2;
    }
    lisp_host_arena = calloc(1, HOST_RAM_BYTES);
    LispWorld world;
    ModuleBuffer module = {0};
    const char *input = application ? argv[2] : argv[1];
    const char *output = argv[application ? 3 : 2];
    if (!application && strcmp(input, "compiler") == 0) {
        input = NULL;
    }
    bool ready = lisp_host_arena != NULL && lisp_init_unpinned(&world, LISP_PAIR_PAGES);
    bool built = ready && lisp_host_compile_module(&world, input, application, &module);
    bool written = built && write_cache(output, &module);
    if (!written) {
        fprintf(stderr, "cons32-lispcache: %s\n", !ready ? "cannot allocate seed arenas" :
                !built && world.error != NULL ? world.error : "cannot write compiler module");
    }
    free(module.bytes);
    free(lisp_host_arena);
    return written ? 0 : 1;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
