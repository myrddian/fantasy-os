// expect: 0x9E8AD080
// Step 4 of the SSA plan (docs/superpowers/specs/2026-11-30-compiler-ssa-design.md, stack
// allocation) against host cc, on every path: run_ssa.sh repeats it under --ssa. Five checks
// cover the allocation (a swap at a loop's back edge, thirteen values live at once, an argument
// read under 70 pending words) and three the copies into block parameters across a JMPI or a JZ
// whose other successor still needs the old value. Wants from host cc.
// There are 8 checks, all matching: (31^8 - 1) / 30 mod 2^32 = 0x9E8AD080 (check.h).
#include "check.h"

int one = 1;

/* Step 4's allocation: two loop-carried values swapped at the back edge, thirteen values live at
 * once (twelve slots and a frame word), and an argument read under 70 pending loads of distinct
 * words, past PICK's near reach. */
int tv[13] = { 3, 5, 7, 11, 13, 17, 19, 23, 29, 31, 37, 41, 43 };
int dg = 2;
int dd[70];

static int swap_loop(int a, int b, int n)
{
    while (n) {
        int s = a;

        a = b;
        b = s;
        n--;
    }
    return a - b;
}

static int thirteen(void)
{
    int a0 = tv[0], a1 = tv[1], a2 = tv[2], a3 = tv[3], a4 = tv[4], a5 = tv[5], a6 = tv[6];
    int a7 = tv[7], a8 = tv[8], a9 = tv[9], a10 = tv[10], a11 = tv[11], a12 = tv[12];

    dg = a0 + a1 + a2 + a3 + a4 + a5 + a6 + a7 + a8 + a9 + a10 + a11 + a12;
    return a0 * a1 * a2 * a3 * a4 * a5 * a6 * a7 * a8 * a9 * a10 * a11 * a12;
}

static int deep_expression(int x)
{
    return dd[0] + (dd[1] + (dd[2] + (dd[3] + (dd[4] + (dd[5] + (dd[6] + (dd[7] + (dd[8] + (
           dd[9] + (dd[10] + (dd[11] + (dd[12] + (dd[13] + (dd[14] + (dd[15] + (dd[16] + (
           dd[17] + (dd[18] + (dd[19] + (dd[20] + (dd[21] + (dd[22] + (dd[23] + (dd[24] + (
           dd[25] + (dd[26] + (dd[27] + (dd[28] + (dd[29] + (dd[30] + (dd[31] + (dd[32] + (
           dd[33] + (dd[34] + (dd[35] + (dd[36] + (dd[37] + (dd[38] + (dd[39] + (dd[40] + (
           dd[41] + (dd[42] + (dd[43] + (dd[44] + (dd[45] + (dd[46] + (dd[47] + (dd[48] + (
           dd[49] + (dd[50] + (dd[51] + (dd[52] + (dd[53] + (dd[54] + (dd[55] + (dd[56] + (
           dd[57] + (dd[58] + (dd[59] + (dd[60] + (dd[61] + (dd[62] + (dd[63] + (dd[64] + (
           dd[65] + (dd[66] + (dd[67] + (dd[68] + (dd[69] + (
           x * x + x))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))));
}

static void alloc_checks(void)
{
    int i;

    for (i = 0; i < 70; i++) {
        dd[i] = i * 3;
    }
    check((unsigned)swap_loop(1, 10, 3), 9u);
    check((unsigned)swap_loop(1, 10, 4), 0xFFFFFFF7u);
    check((unsigned)thirteen(), 0xDEED7E07u);
    check((unsigned)dg, 0x117u);
    check((unsigned)deep_expression(one + 6), 0x1C85u);
}

/* Copies into block parameters across a branch with two or more targets. Each goto makes a loop
 * whose header H is also reached from the dispatch, while the exit reads the header's old i: a
 * JMPI must not write H's parameters before it jumps (jt), and a JZ writes them in a stub on the
 * edge to H or just after the JZ (jzs, jzs2). */
static int jt(int i, int n)
{
    int old = 0;
    int k;

    goto H;
back:
    k = i > n;
    switch (k) {
    case 0:
    H:
        old = i;
        i = i + 3;
        goto back;
    case 1:
        return old * 100 + i;
    case 2:
        return -1;
    case 3:
        return -2;
    case 4:
        return -4;
    }
    return -3;
}

static int jzs(int i, int n)
{
    int old = 0;

    goto H;
back:
    if (i > n) {
        return old * 100 + i;
    }
H:
    old = i;
    i = i + 3;
    goto back;
}

static int jzs2(int i, int n, int m)
{
    int old = 0;
    int k = 0;

    goto H;
back:
    if (i > n) {
        k = old;
        goto E;
    }
H:
    old = i;
    i = i + 3;
    goto back;
E:
    return k * 100 + i + m;
}

static void edge_checks(void)
{
    check((unsigned)jt(one, 10 * one), 0x3F5u);
    check((unsigned)jzs(one, 10 * one), 0x3F5u);
    check((unsigned)jzs2(one, 10 * one, 5), 0x3FAu);
}

int main(void)
{
    alloc_checks();
    edge_checks();
    return (int)check_result();
}
