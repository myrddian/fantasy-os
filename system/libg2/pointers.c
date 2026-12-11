/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

/* The checks of a program's buffer that a call makes before it reads or writes it: not NULL,
 * word-aligned and inside RAM. */
bool g2_word_buffer(const void *pointer, uint32_t length)
{
    uint32_t address = (uint32_t)pointer;
    uint32_t limit = *CONS32_RAM_SIZE;

    return address != 0 && (address & 3u) == 0 && address < limit && length <= limit - address;
}

bool g2_byte_buffer(const void *pointer, uint32_t length)
{
    uint32_t address = (uint32_t)pointer;
    uint32_t limit = *CONS32_RAM_SIZE;

    return length == 0 || (address != 0 && address < limit && length <= limit - address);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
