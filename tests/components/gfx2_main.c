/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <stdio.h>

void test_gfx2_config(void);
void test_gfx2_bus(void);
void test_gfx2_reset(void);

int main(void)
{
    test_gfx2_config();
    test_gfx2_reset();
    test_gfx2_bus();
    puts("gfx2 tests passed");
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
