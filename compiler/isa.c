/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "isa.h"

int isa_context_code_valid(int isa, int is_read, uint32_t code)
{
    if (isa != CONS32_ISA_V6) {
        return 0;
    }
    if (is_read) {
        return code <= 18;
    }
    return code <= 7 || (11 <= code && code <= 14) || code == 17;
}

const char *isa_context_code_range(int isa, int is_read)
{
    if (isa != CONS32_ISA_V6) {
        return "unavailable";
    }
    return is_read ? "0 to 18" : "0 to 7, 11 to 14 or 17";
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
