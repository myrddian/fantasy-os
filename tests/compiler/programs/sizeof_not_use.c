// expect: 0x18
// Names used only inside sizeof need no definition (C99 6.9p5): 4 + 4 + 4 + 12 = 24.
extern int x;
extern int arr[];
int f(void);
static int g(void);

int main(void)
{
    return (int)(sizeof x + sizeof(f()) + sizeof arr[0] + sizeof(int[3]) + sizeof(g()) - 4);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
