#include <kernel.h>
#include <stddef.h>
#include <stdint.h>

#include "cons32.h"

/* Prints its arguments on one line, `ARGV <argc>` and then each argument after a space, and
 * returns a hash of argc and every argument, each with its NUL, so the load tests can check
 * them. Returns -2 when argv[argc] is not NULL. The hash is 32-bit FNV-1a, seeded with argc and
 * cut to 31 bits so that it never looks like an error code. */

#define FNV_OFFSET 2166136261u
#define FNV_PRIME 16777619u

static uint32_t mix(uint32_t hash, const char *s)
{
    do {
        hash = (hash ^ (uint8_t)*s) * FNV_PRIME;
    } while (*s++ != 0);
    return hash;
}

int main(int argc, char **argv)
{
    uint32_t hash = FNV_OFFSET ^ (uint32_t)argc;
    int i;

    cons32_print("ARGV %d", argc);
    for (i = 0; i < argc; i++) {
        cons32_print(" %s", argv[i]);
        hash = mix(hash, argv[i]);
    }
    cons32_print("\n");
    if (argv[argc] != NULL) {
        return -2;
    }
    return (int)(hash & 0x7FFFFFFFu);
}
