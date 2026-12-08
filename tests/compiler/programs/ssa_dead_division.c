// trap: 9
// A division by zero whose result nothing uses still runs and traps with reason 9: dead code
// elimination keeps every division (spec/isa/native-v2.md).
int one = 1;

static int dead_division(int c)
{
    int z = 0;
    int q;

    if (c)
        z = 0;
    q = 7 / z;
    return c;
}

int main(void)
{
    return dead_division(one);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
