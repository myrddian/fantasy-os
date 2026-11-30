// Operand order in step 4's schedule (compiler/ssa_sched.c), checked by run_ssa.sh. In each
// function a leaf (an argument's slot or a constant) comes before a value computed from the other
// argument. That value stays on the stack and the leaf is pushed after it: a commutative operation
// takes the two as they are, a signed < or > becomes the other compare, and anything else, a
// store's value under its address among them, swaps them with one SWAP. None of these PUTs the
// value to a slot to PICK it back, so none has a PUT (the functions return nothing and keep their
// arguments where the caller pushed them).
// ssa-asm-not: commutes PUT
// ssa-asm-not: commutes SWAP
// ssa-asm: flips GT
// ssa-asm-not: flips LT
// ssa-asm-not: flips PUT
// ssa-asm-not: flips SWAP
// ssa-asm: swaps SWAP
// ssa-asm-not: swaps PUT
// ssa-asm: unsigned_swaps SWAP
// ssa-asm-not: unsigned_swaps PUT
// ssa-asm: constant_swaps SWAP
// ssa-asm-not: constant_swaps PUT
// ssa-asm: stores_constant SWAP
// ssa-asm-not: stores_constant PUT

struct node {
    int pad[29];
    int field;
};

int g;
unsigned u;

void commutes(int a, int b)
{
    g = b + (a << 2);
}

void flips(int a, int b)
{
    g = b < (a << 2);
}

void swaps(int a, int b)
{
    g = b - (a << 2);
}

void unsigned_swaps(unsigned a, unsigned b)
{
    u = b < (a << 2);
}

void constant_swaps(int a)
{
    g = 100 - (a << 2);
}

void stores_constant(struct node *p)
{
    p->field = 7;
}
