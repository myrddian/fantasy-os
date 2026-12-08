// expect: 0x46B
// screen: linked 1131
// The program object of a three-object program with count.c and table.c. memset, strlen and
// Print stay undefined in the linked object: they are imports.
#include <cons32.h>
#include <string.h>

int bump(void);
int add(int a, int b);
int table_sum(void);
extern int scratch[8];
extern int *third;

static int counter = 100;

int main(void)
{
    memset(scratch, 0, sizeof scratch);
    *third = 5;
    counter += bump();
    counter += table_sum();
    counter += scratch[3];
    counter = add(counter, (int)strlen("abc"));
    Print("linked %d", counter);
    return counter;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
