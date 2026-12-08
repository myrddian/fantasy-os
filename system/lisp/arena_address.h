/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_LISP_ARENA_ADDRESS_H
#define CONS32_LISP_ARENA_ADDRESS_H

#include <stdint.h>

#ifdef LISP_HOST_COMPILER
/* Hosted seed evaluation stores the same 32-bit arena offsets as the guest. */
extern uint8_t *lisp_host_arena;
#define LISP_ARENA_ADDRESS(address) ((void *)(lisp_host_arena + (address)))
#else
#define LISP_ARENA_ADDRESS(address) ((void *)(address))
#endif

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
