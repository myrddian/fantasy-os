// expect: 0x0
// screen: Hello, CONS-32!
// asm-not: cons32_affine_
// asm-not: cons32_sprite_affine_box
#include <cons32.h>

int main(void)
{
    Print("Hello, CONS-32!");
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
