// cc: --isa=3
// expect: 0xB
// The v3 twin of heap_v4.c: the heap of a v2 or v3 program ends at 00C00000, so only 11 of the
// 13 pieces of 1 MiB fit (spec/abi/c-calling-v1.md).
#include <stdlib.h>

#if __CONS32_ISA__ != 3
#error "__CONS32_ISA__ is not 3 with --isa=3"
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
