// Stack allocation and lowering (docs/superpowers/specs/2026-11-30-compiler-ssa-design.md, step
// 4), checked by run_ssa.sh, which also refuses a PICK, PUT or XCH past depth 62 in any --ssa code.
// The arguments stay where the caller pushed them and a frameless function keeps no ENTER. A swap
// of two loop-carried values at the back edge is one XCH. Thirteen values live at once take the
// twelve slots and one frame word. In deep_expression the argument is read under 70 pending
// loads of distinct words, past PICK's near reach, so it goes to the frame and is read with LDL.
// ssa-asm: swap_loop XCH
// ssa-asm-not: swap_loop ENTER
// ssa-asm-not: swap_loop LDL
// ssa-asm: thirteen ENTER
// ssa-asm: thirteen STL
// ssa-asm: deep_expression LDL
// ssa-asm-not: deep_expression PICK.long

int g;
int t[13];
int d[70];

int swap_loop(int a, int b, int n)
{
    while (n) {
        int s = a;

        a = b;
        b = s;
        n--;
    }
    return a - b;
}

int thirteen(void)
{
    int a0 = t[0], a1 = t[1], a2 = t[2], a3 = t[3], a4 = t[4], a5 = t[5], a6 = t[6];
    int a7 = t[7], a8 = t[8], a9 = t[9], a10 = t[10], a11 = t[11], a12 = t[12];

    g = a0 + a1 + a2 + a3 + a4 + a5 + a6 + a7 + a8 + a9 + a10 + a11 + a12;
    return a0 * a1 * a2 * a3 * a4 * a5 * a6 * a7 * a8 * a9 * a10 * a11 * a12;
}

int deep_expression(int x)
{
    return d[0] + (d[1] + (d[2] + (d[3] + (d[4] + (d[5] + (d[6] + (d[7] + (d[8] + (d[9] + (
           d[10] + (d[11] + (d[12] + (d[13] + (d[14] + (d[15] + (d[16] + (d[17] + (d[18] + (
           d[19] + (d[20] + (d[21] + (d[22] + (d[23] + (d[24] + (d[25] + (d[26] + (d[27] + (
           d[28] + (d[29] + (d[30] + (d[31] + (d[32] + (d[33] + (d[34] + (d[35] + (d[36] + (
           d[37] + (d[38] + (d[39] + (d[40] + (d[41] + (d[42] + (d[43] + (d[44] + (d[45] + (
           d[46] + (d[47] + (d[48] + (d[49] + (d[50] + (d[51] + (d[52] + (d[53] + (d[54] + (
           d[55] + (d[56] + (d[57] + (d[58] + (d[59] + (d[60] + (d[61] + (d[62] + (d[63] + (
           d[64] + (d[65] + (d[66] + (d[67] + (d[68] + (d[69] + (
           x * x + x))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))));
}
