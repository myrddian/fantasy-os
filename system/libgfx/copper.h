/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_LIBGFX_COPPER_H
#define CONS32_LIBGFX_COPPER_H

#include "internal.h"

#define COPPER_WORDS 2048u
#define COPPER_SELECTED 3u

typedef struct GfxCopperDraft {
    uint32_t words[COPPER_WORDS];
    uint32_t count;
    uint32_t line;
    uint32_t on_line;
    uint32_t domain;
    bool open;
} GfxCopperDraft;

extern GfxCopperDraft gfx_copper_draft;
volatile uint32_t *gfx_copper_selector(uint32_t domain);
Cons32DeviceStatus gfx_copper_emit_guard(uint32_t domain);
uint32_t gfx_copper_choose_bank(uint32_t requested, uint32_t effective);
Cons32DeviceStatus gfx_copper_check_bank(uint32_t domain, uint32_t requested, uint32_t next);
Cons32DeviceStatus gfx_copper_poll_display(uint32_t selection, uint32_t before, uint32_t *result);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
