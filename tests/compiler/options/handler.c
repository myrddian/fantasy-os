/* The C twin of handler.HC: run_options.sh requires both to compile to the same assembly. */
volatile int ticks;

__interrupt void tick(void)
{
    int step = 2;

    *(volatile unsigned *)0xF005A008 = 1;
    ticks = ticks + step;
    if (ticks < 9) {
        return;
    }
    ticks = 0;
}

int main(void)
{
    __builtin_setivec(tick);
    return ticks;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
