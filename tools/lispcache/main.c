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
    if (argc != 3) {
        fputs("Usage: cons32-lispcache compiler|/LISP/SOURCE.LSP OUTPUT\n", stderr);
        return 2;
    }
    lisp_host_arena = calloc(1, HOST_RAM_BYTES);
    LispWorld world;
    ModuleBuffer module = {0};
    const char *input = strcmp(argv[1], "compiler") == 0 ? NULL : argv[1];
    bool ready = lisp_host_arena != NULL && lisp_init_unpinned(&world, LISP_PAIR_PAGES);
    bool built = ready && lisp_host_compile_module(&world, input, &module);
    bool written = built && write_cache(argv[2], &module);
    if (!written) {
        fprintf(stderr, "cons32-lispcache: %s\n", !ready ? "cannot allocate seed arenas" :
                !built && world.error != NULL ? world.error : "cannot write compiler module");
    }
    free(module.bytes);
    free(lisp_host_arena);
    return written ? 0 : 1;
}
