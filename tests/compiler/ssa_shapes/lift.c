// Lifting shapes (docs/superpowers/specs/2026-11-30-compiler-ssa-design.md, step 2), checked by
// run_ssa.sh: each `// ssa-has: FUNC TEXT` line needs TEXT in FUNC's --ssa-dump output.
// ssa-has: add2 = ADD v
// ssa-has: add2 = RET v
// ssa-has: add2 = LDL
// ssa-has: choose params v
// ssa-has: choose = JZ B
// ssa-has: count = JMP B
// ssa-has: count depth 1
// ssa-has: twice = CALL add2, v
// ssa-has: first refused variadic
// ssa-has: handler refused interrupt

int add2(int a, int b)
{
    return a + b;
}

int choose(int c, int a, int b)
{
    return c ? a : b;
}

int count(int n)
{
    int i = 0;

    while (i < n) {
        i++;
    }
    return i;
}

int twice(int a)
{
    return add2(a, a);
}

int first(int n, ...)
{
    return n;
}

__interrupt void handler(void)
{
}
