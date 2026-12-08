// A call of a function that no object defines: elflink must fail and name it.
int elf_missing_function(void);

int main(void)
{
    return elf_missing_function();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
