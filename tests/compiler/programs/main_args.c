// expect: 0x2A
// The startup passes argc 0 and a null argv, and an object's elflink stub argc 0 and an argv of
// one null entry: either way 40 + 0 + 1 * 2 = 42.
int main(int argc, char **argv)
{
    return 40 + argc + (argv == 0 || argv[argc] == 0) * 2;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
