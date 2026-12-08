/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_COMPILER_ISA_H
#define CONS32_COMPILER_ISA_H

#include <stdint.h>

/* C32N v6 has no profile selector. All v5.1 facilities remain enabled. */
#define CONS32_ISA_V6 6

int isa_context_code_valid(int isa, int is_read, uint32_t code);
const char *isa_context_code_range(int isa, int is_read);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
