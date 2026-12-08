// trap: 9
// cc: --frameless-leaves
// asm-seq: ENTER 0 | LIT 13

static volatile unsigned divisor;

static unsigned divide(void)
{
    return 13u / divisor;
}

int main(void)
{
    return (int)divide();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
