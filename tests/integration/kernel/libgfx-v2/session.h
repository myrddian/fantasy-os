/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_TEST_LIBGFX_V2_SESSION_H
#define CONS32_TEST_LIBGFX_V2_SESSION_H

/* The session probe shares the core probe's view of the device and of LIBGFX's internals. */
#include "core.h"

/* session_calls.c: the calls the V2 driver does not have yet refuse cleanly, and the shared code
 * works. session_batch.c: the batch's costs, surface slots and window surface. session_text.c:
 * what raster text records, its step form and its staging. session_line.c: a stepped line with
 * interrupts off. session_queue.c: what the queue records, and a queue of more than a frame. */
int32_t session_calls(void);
int32_t session_batch(void);
int32_t session_text(void);
int32_t session_line(void);
int32_t session_queue(void);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
