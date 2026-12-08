// trap: 9
// A division by a divisor that constant propagation finds to be 0 (z meets 0 on both paths) keeps
// its DIV and traps with reason 9 (spec/isa/native-v2.md), with --ssa as without.
int one = 1;

static int div_by_zero_const(int c)
{
    int z = 0;

    if (c)
        z = 0;
    return 7 / z;
}

int main(void)
{
    return div_by_zero_const(one);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
