// A library object for main.c and pair.c. Its static counter and step have the same names as
// statics in main.c and table.c, and each object keeps its own.
static int counter = 10;

static int step(void)
{
    return 1;
}

int bump(void)
{
    counter += step();
    return counter;
}

int add(int a, int b)
{
    return a + b;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
