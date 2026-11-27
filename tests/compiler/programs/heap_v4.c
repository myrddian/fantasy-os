// cc: --isa=4
// expect: 0xD
// A v4 program's heap runs from __heap_start to DS_LIMIT, T - 2 MiB (spec/abi/c-calling-v1.md,
// spec/isa/native-v4.md). On 16 MiB that is about 14 MiB, so 13 pieces of 1 MiB fit, where the
// v2 and v3 heap, which ends at 00C00000, holds 11 (heap_v3.c). The first and last byte of each
// piece are written, so every piece is RAM.
#include <stdlib.h>

#if __CONS32_ISA__ != 4
#error "__CONS32_ISA__ is not 4 with --isa=4"
#endif

#define PIECE 0x00100000
#define PIECES 13

int main(void)
{
    int n;

    for (n = 0; n < PIECES; n++) {
        char *p = malloc(PIECE);

        if (p == NULL) {
            break;
        }
        p[0] = 1;
        p[PIECE - 1] = 1;
    }
    return n;
}
