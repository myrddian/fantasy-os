/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_KERNEL_GFX_DEVICE_H
#define CONS32_KERNEL_GFX_DEVICE_H

/* The kernel's graphics device layer (spec/abi/kernel-v9.md#detection, Stage 8 ruling K1). One
 * kernel image serves both devices: gfx_device_init reads SYSTEM_FEATURES bit 3 once at boot and
 * binds the layer to it for the life of the machine. Apart from the display registers of kernel
 * v1, these are the only kernel routines that name a graphics register; gfx_device.c dispatches,
 * gfx_device_v1.c holds the Blitter's writes and gfx_device_v2.c the Graphics V2 device's
 * (peripherals v14). Callers hold the kernel lock unless a routine says otherwise. */

#include "kernel.h"

/* Vertical blanks the settle waits for a quiet device (ruling K5). After a GRAPHICS_RELEASE a
 * V2 device is quiet within 60, since FRAME_COST_MAX is 60 intervals. */
#define GFX_SETTLE_FRAMES 64u

/* Working-bank words a zero-set step clears with interrupts off, under SPAN_LIMIT. */
#define GFX_ZERO_STEP_WORDS 256u

extern bool gfx_device_v2; /* the machine carries the Graphics V2 device; fixed after boot */

/* Reads SYSTEM_FEATURES behind the sequencer probe (seq_init) and binds the layer. Boot only. */
void gfx_device_init(void);

/* GRAPHICS_RELEASE. On V1 the Blitter queue is cancelled too (BLIT_QUEUE_CONTROL 0); on V2 the
 * release alone sets STOP, clears ONCE, discards an unstarted commit and aborts an upload. */
void gfx_device_release(void);

/* A borrower's start, beyond the region table and the glyph plane its caller resets. V1:
 * BLIT_MODE replace and BLIT_QUEUE_CONTROL clear. V2: nothing, as both are retired. */
void gfx_device_start(void);

/* V1: the Blitter is not busy. V2: the frame state is IDLE, the commit state NONE or REFUSED and
 * the upload state IDLE. */
bool gfx_device_quiet(void);

/* Waits without the lock for the device to settle after a release. V1: the Blitter idle, no
 * graphics sequencer job draining and the buffered modes and scene render over; always true.
 * V2: a vertical blank at a time until quiet, true; false after GFX_SETTLE_FRAMES blanks, when
 * it prints ruling K5's line on the caller's console. The primitive is bounded and logs at every
 * false return, so a caller that must wait on (ruling K5) settles once and then polls without
 * logging, which logs once in total:
 *
 *     if (!gfx_device_settle()) {
 *         while (!gfx_device_quiet()) {
 *             WaitFrame();
 *         }
 *     }
 */
bool gfx_device_settle(void);

/* The pattern above, for a caller that must wait on (ruling K5): the settle, then a vertical
 * blank at a time until quiet, logging once in total. Called with or without the lock. */
void gfx_device_settle_on(void);

/* V2: zeroes the descriptor bank and the list bank in steps of GFX_ZERO_STEP_WORDS, serving
 * interrupts between them. Called with or without the lock, on a quiet device. V1: nothing. */
void gfx_device_zero_set(void);

/* Sleeps until no ended graphics sequencer job drains; logs a drain of a second once. Called
 * with or without the lock. */
void gfx_device_wait_drained(void);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
