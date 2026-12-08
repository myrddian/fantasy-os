/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// ssa-asm-count: observe_counter 1 ; counter
// ssa-asm-count: observe_counter 3 LOAD
// ssa-asm-count: observe_counter 1 STORE
// ssa-asm-count: observe_counter 1 CALL
// ssa-asm-count: read_ports 1 ; port
// ssa-asm-count: read_ports 4 LOAD
// ssa-asm-count: either_arm 4 ; counter
// ssa-asm-count: poll_counter 4 ; counter

__shared int counter;
__device int port;

void change_counter(int n)
{
    counter += n;
}

int observe_counter(void)
{
    int before = counter;

    counter = before + 1;
    change_counter(counter);
    return counter;
}

int read_ports(void)
{
    return port + port + port + port;
}

int either_arm(int take)
{
    counter++;
    if (take) {
        return counter;
    }
    return 1 + counter;
}

int poll_counter(int n)
{
    while (n > 0) {
        counter++;
        change_counter(counter);
        n--;
    }
    return counter;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
