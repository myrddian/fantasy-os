// Long literals in loops (compiler/ssa_hold.c), checked by run_ssa.sh. A literal that needs a
// LIT.long and is read twice in a loop is made once before the loop and read with PICK, when the
// cost model finds the slot worth it; outside a loop it is written at each use, as before.
// ssa-asm-count: masks 1 LIT 0x12345678
// ssa-asm-count: masks_outside 2 LIT 0x12345678

int masks(const int *p, int n)
{
    int s = 0;
    int i;

    for (i = 0; i < n; i++) {
        s += (p[i] & 0x12345678) ^ (p[i + 1] | 0x12345678);
    }
    return s;
}

int masks_outside(int x)
{
    return (x & 0x12345678) + (x >> 3 | 0x12345678);
}
