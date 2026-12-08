// expect: 0x4BC
// The program object of a two-object program with count.c.
int bump(void);
int add(int a, int b);

static int counter = 1;

int main(void)
{
    counter = add(counter, bump());
    return counter * 100 + bump();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
