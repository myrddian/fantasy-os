#include <kernel.h>
#include <stdlib.h>

/* The buddy cost of a power-of-two request (spec/abi/kernel-v2.md#task-heaps): 128 pieces of
 * exactly 64 KiB, 8 MiB in all, on the 16 MiB board. With its 8-byte header each piece takes a
 * 128 KiB block, so the 16 MiB of blocks do not fit the pool and malloc returns NULL part of the
 * way. The program lives on: it checks the pieces it got, frees them, and the pool must then hold
 * no more pages than before the first malloc. Exits 0, or 1 when MemInfo fails, 2 when every
 * piece fitted, 3 when fewer than MIN_PIECES fitted, 4 when a word differs and 5 when the pool kept
 * pages. */

#define PIECES 128u
#define PIECE_BYTES 65536u
#define PIECE_WORDS (PIECE_BYTES / 4u)
#define MIN_PIECES 64u /* 8 MiB of blocks: the pool of the 16 MiB board holds about 12.8 MiB */

static uint32_t *pieces[PIECES];

static uint32_t seed(uint32_t piece)
{
    return (piece << 16) ^ 0x5A5A5A5Au;
}

int main(void)
{
    KMemInfo before;
    KMemInfo after;
    uint32_t taken;
    uint32_t i;

    if (MemInfo(&before) != 0) {
        return 1;
    }
    for (taken = 0; taken < PIECES; taken++) {
        pieces[taken] = malloc(PIECE_BYTES);
        if (pieces[taken] == NULL) {
            break;
        }
        pieces[taken][0] = seed(taken);
        pieces[taken][PIECE_WORDS - 1u] = ~seed(taken);
    }
    if (taken == PIECES) {
        return 2;
    }
    if (taken < MIN_PIECES) {
        return 3;
    }
    for (i = 0; i < taken; i++) {
        if (pieces[i][0] != seed(i) || pieces[i][PIECE_WORDS - 1u] != ~seed(i)) {
            return 4;
        }
        free(pieces[i]);
    }
    if (MemInfo(&after) != 0) {
        return 1;
    }
    return after.pool_pages_used == before.pool_pages_used ? 0 : 5;
}
