/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_TEST_LIBG2_PROBE_H
#define CONS32_TEST_LIBG2_PROBE_H

/* The LIBG2 probes see the library through <cons32_g2.h> and the device through the bus at
 * addresses written out here, so the checks do not depend on the library's own headers. */
#include <cons32_g2.h>
#include <stdbool.h>

#include "../libgfx/checkpoint.h"

#define OK(call) CHECK((call) == CONS32_DEVICE_OK)
#define CHECK(value) do { if (!(value)) return __LINE__; } while (0)

#define SYSTEM_V2 0x8u
#define GFX_REGISTER(offset) ((__device uint32_t *)(0xF005C000u + (offset)))
#define GLYPH_CONTROL GFX_REGISTER(0x0F0u)
#define GFX_CONTROL GFX_REGISTER(0x304u)
#define GFX_STATUS GFX_REGISTER(0x308u)
#define COMMIT_SEQ GFX_REGISTER(0x310u)
#define FRAME_COMMIT GFX_REGISTER(0x31Cu)
#define FRAME_STARTED GFX_REGISTER(0x320u)
#define FRAME_PUBLISHED GFX_REGISTER(0x324u)
#define FRAME_COST GFX_REGISTER(0x328u)
#define GRAPHICS_RELEASE GFX_REGISTER(0x0B0u)
#define SLOT(n) ((volatile uint32_t *)(0xF0260000u + 64u * (uint32_t)(n)))
#define LIST ((volatile uint32_t *)0xF0264000)

#define JUMP_512 0x01000200u
#define FENCE 0x40000000u
#define DISPLAY_WORDS 7u

/* The library's commit, exported for the probes by build/libg2-core.o only: part 0 is the owner
 * part. */
Cons32DeviceStatus g2_commit(uint32_t part, uint32_t flip, uint32_t *stamp);

/* The library's owner part (system/libg2/internal.h), exported for the probes by
 * build/libg2-core.o only, with a transfer laid out as the library's Gfx2Transfer. */
typedef struct {
    uint32_t op, source, destination, src_xy, dst_xy, size, color, mode, end_xy;
} ProbeTransfer;

Cons32DeviceStatus g2_slot_wait(bool sleeps);
void g2_part_open(void);
bool g2_part_fits(uint32_t transfers, uint32_t surfaces, uint32_t cost);
void g2_part_add(const ProbeTransfer *t);
uint32_t g2_part_surface(uint32_t base, uint32_t width, uint32_t height, uint32_t stride,
                         uint32_t word3);
Cons32DeviceStatus g2_part_commit(uint32_t flip, uint32_t *fence);
/* The probe build's switch (system/libg2/probe/hook.c): from the span-th guarded span on, the
 * span's test fails with CONFLICT; 0 only counts the spans. g2_probe_spans is the count since
 * the switch was set, g2_probe_settling the shared commit span's `settling`. */
void g2_probe_fail_from(uint32_t span);
uint32_t g2_probe_spans(void);
bool g2_probe_settling(void);
/* g2_probe_on_wait: `call` runs at the start of each slot wait, NULL for none.
 * g2_probe_before_span: `call` runs with interrupts on just before the span-th guarded span from
 * now tests the device, NULL for none. */
void g2_probe_on_wait(void (*call)(void));
void g2_probe_before_span(uint32_t span, void (*call)(void));
/* The library's shadow of the owner part forgets every word, so the next part writes all: for a
 * probe that wrote the bank behind the library. */
void g2_shadow_invalidate(void);

/* session.c: MODE, RASTER and the five presentation registers, and whether they read as given
 * with the device stopped and idle. */
void probe_display_read(uint32_t *words);
int32_t probe_display_is(const uint32_t *expected);
/* v1.c: the library on a V1 machine. */
int32_t probe_v1(void);
/* display_copper.c: copper_latch, in an open 1024 session. */
int32_t probe_copper(void);
/* raw.c: an asset's VRAM address (0 for none); in raw mode, slot `slot` as a surface, slot `slot`
 * as a fill of surface slot `target` from (0, 0), and list words 0 on as fills of `slots` (at
 * most 3) closed by END. raw_named.c: begin_withdraws and raw_prior. */
uint32_t probe_vram_of(uint32_t asset);
Cons32DeviceStatus probe_raw_surface(uint32_t slot, uint32_t base, uint32_t width,
                                     uint32_t height, uint32_t word3);
Cons32DeviceStatus probe_raw_fill(uint32_t slot, uint32_t target, uint32_t width,
                                  uint32_t height, uint32_t color);
Cons32DeviceStatus probe_raw_list(const uint32_t *slots, uint32_t count);
int32_t probe_raw_begin_withdraws(void);
int32_t probe_raw_prior(void);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
