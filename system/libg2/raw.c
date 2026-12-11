/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

#include <string.h>

/* Raw list mode (spec/abi/libg2-v1.md#raw-list-mode): the program writes raw words of the
 * command-list ISA to all 1,024 list words and to descriptor slots 1 to 254. The library keeps
 * slot 0, the frame descriptor, whose flip bits a commit sets, and slot 255. Every device write is
 * in a guarded span. The commit is the library's own: the shared commit span arms gates in list
 * words that are the program's here. */

#define LIST_WORDS 1024u
#define LAST_SLOT 254u
#define RUN_WORDS 16u
#define NAMING_SLOTS 31u /* slots 1 to 31: the VRAM surfaces a set's upload locks take (U2) */
#define FLIPS (CONS32_G2_RAW_FLIP_RASTER | CONS32_G2_RAW_FLIP_SCENE)
#define WORD3_VALID 0x80000000u
#define WORD3_SPACE_ROLE 0x7070u /* the space, VRAM when 0, and the display role, none when 0 */
#define RESULT_INDEX_SHIFT 16u
#define RESULT_INDEX_MASK 0x3ffu
#define RESULT_CODE_MASK 0xffu

typedef struct {
    uint32_t base, size, stride, word3;
} RawSurface;

/* Words 0 to 3 of slots 1 to 31 as the program wrote them, and as the list in force has them. */
static RawSurface written[NAMING_SLOTS + 1u];
static RawSurface named[NAMING_SLOTS + 1u];
static uint32_t named_stamp;
static bool named_live;

/* The session's test, then raw mode. */
static Cons32DeviceStatus raw_access(void)
{
    Cons32DeviceStatus status = g2_access();

    return status == CONS32_DEVICE_OK && !g2_state.raw ? CONS32_DEVICE_INVALID : status;
}

/* The end of a surface's extent, BASE + (height - 1) x STRIDE + row bytes; 0 when it wraps. */
static uint32_t extent_end(const RawSurface *s)
{
    static const uint8_t bits[8] = {1, 0, 4, 8, 0, 0, 0, 0};
    uint32_t width = s->size & 0xffffu;
    uint32_t height = s->size >> 16;
    uint32_t row = (width * bits[s->word3 & 7u] + 7u) / 8u;
    uint32_t end = s->base + (height != 0 ? height - 1u : 0u) * s->stride + row;

    return end < s->base ? 0u : end;
}

bool g2_raw_names(uint32_t vram, uint32_t bytes)
{
    if (!g2_state.raw || !named_live ||
        (!g2_state.free_running && gfx2_published(named_stamp))) {
        return false;
    }
    for (uint32_t slot = 1; slot <= NAMING_SLOTS; slot++) {
        const RawSurface *s = &named[slot];
        if ((s->word3 & WORD3_VALID) == 0 || (s->word3 & WORD3_SPACE_ROLE) != 0) {
            continue;
        }
        uint32_t end = extent_end(s);
        if (s->base < vram + bytes && (end == 0 || end > vram)) {
            return true;
        }
    }
    return false;
}

/* The list bank zeroed, so an unwritten list is END, a guarded span for each 16 words. */
Cons32DeviceStatus g2_raw_begin(void)
{
    static const uint32_t zero[RUN_WORDS] = {0};
    Cons32DeviceStatus status = g2_access();

    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    if (g2_state.raw || SceneLessee() != 0) {
        return CONS32_DEVICE_BUSY;
    }
    status = g2_wait_published(gfx2_state.issued);
    for (uint32_t first = 0; first < LIST_WORDS && status == CONS32_DEVICE_OK;
         first += RUN_WORDS) {
        status = g2_copy_words(CONS32_GFX2_LIST + first, zero, RUN_WORDS);
    }
    if (status == CONS32_DEVICE_OK) {
        memset(written, 0, sizeof(written));
        named_live = false;
        g2_state.raw = true;
    }
    return status;
}

Cons32DeviceStatus g2_raw_words(uint32_t first, const uint32_t *words, uint32_t count)
{
    Cons32DeviceStatus status = raw_access();

    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    if (count > LIST_WORDS || first > LIST_WORDS - count ||
        (count != 0 && !g2_word_buffer(words, count * 4u))) {
        return CONS32_DEVICE_INVALID;
    }
    return g2_copy_words(CONS32_GFX2_LIST + first, words, count);
}

Cons32DeviceStatus g2_raw_slot(uint32_t slot, const uint32_t *words)
{
    Cons32DeviceStatus status = raw_access();

    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    if (slot == 0 || slot > LAST_SLOT ||
        !g2_word_buffer(words, CONS32_GFX2_SLOT_WORDS * sizeof(uint32_t))) {
        return CONS32_DEVICE_INVALID;
    }
    status = g2_copy_words(CONS32_GFX2_SLOT(slot), words, CONS32_GFX2_SLOT_WORDS);
    if (status == CONS32_DEVICE_OK && slot <= NAMING_SLOTS) {
        RawSurface s = {words[0], words[1], words[2], words[3]};
        written[slot] = s;
    }
    return status;
}

/* The commit's first span: the flip bits of the frame descriptor, STOP and ONCE, COMMIT. Another
 * commit's open copy window is BUSY. `*was_free` is whether a free-running list was in force. */
static Cons32DeviceStatus commit_start(uint32_t flags, bool *was_free)
{
    Cons32DeviceStatus status;
    uint32_t enabled = g2_guard_begin(&status);

    if (status == CONS32_DEVICE_OK &&
        CONS32_GFX2_COMMIT_STATE(*CONS32_GFX2_STATUS) == CONS32_GFX2_COMMIT_VALIDATING) {
        status = CONS32_DEVICE_BUSY;
    }
    if (status == CONS32_DEVICE_OK) {
        status = gfx2_uploads_drained();
    }
    if (status == CONS32_DEVICE_OK) {
        volatile uint32_t *frame = CONS32_GFX2_SLOT(GFX2_SLOT_FRAME);
        uint32_t word = frame[GFX2_FRAME_FLAGS] & ~(GFX2_FRAME_FLIP_RASTER | GFX2_FRAME_FLIP_SCENE);
        if (flags & CONS32_G2_RAW_FLIP_RASTER) {
            word |= GFX2_FRAME_FLIP_RASTER;
        }
        if (flags & CONS32_G2_RAW_FLIP_SCENE) {
            word |= GFX2_FRAME_FLIP_SCENE;
        }
        frame[GFX2_FRAME_FLAGS] = word;
        *was_free = g2_state.free_running;
        *CONS32_GFX2_CONTROL = CONS32_GFX2_STOP | CONS32_GFX2_ONCE;
        *CONS32_GFX2_COMMIT = 1;
        g2_state.free_running = false;
        gfx2_state.commit_seq = *CONS32_GFX2_COMMIT_SEQ;
    }
    g2_guard_end(enabled);
    return status;
}

/* One look at the copy window's end, in a guarded span: PENDING clears STOP, with ONCE unless the
 * list is to run freely; a refusal of this commit puts back the control of the list in force.
 * A failed guard writes nothing: the kernel's release at the handover discarded the commit. */
static Cons32DeviceStatus commit_look(uint32_t flags, bool was_free)
{
    Cons32DeviceStatus status;
    uint32_t enabled = g2_guard_begin(&status);

    if (status == CONS32_DEVICE_OK) {
        uint32_t state = CONS32_GFX2_COMMIT_STATE(*CONS32_GFX2_STATUS);
        bool repeat = (flags & CONS32_G2_RAW_REPEAT) != 0;
        if (state == CONS32_GFX2_COMMIT_VALIDATING) {
            status = CONS32_DEVICE_PENDING;
        } else if (state == CONS32_GFX2_COMMIT_PENDING) {
            *CONS32_GFX2_CONTROL = repeat ? 0u : CONS32_GFX2_ONCE;
            g2_state.free_running = repeat;
        } else if (state == CONS32_GFX2_COMMIT_REFUSED &&
                   *CONS32_GFX2_COMMIT_SEQ == gfx2_state.commit_seq) {
            if (was_free) {
                *CONS32_GFX2_CONTROL = 0;
                g2_state.free_running = true;
            }
            status = CONS32_DEVICE_INVALID;
        } else {
            status = CONS32_DEVICE_CONFLICT;
        }
    }
    g2_guard_end(enabled);
    return status;
}

/* The PENDING span, finished before the commit returns: yielded through, or with interrupts off
 * polled, since the copy window is BANK_COPY_EDGES long. */
static Cons32DeviceStatus commit_settle(uint32_t flags, bool was_free, bool sleeps)
{
    for (;;) {
        Cons32DeviceStatus status = commit_look(flags, was_free);
        if (status != CONS32_DEVICE_PENDING) {
            return status;
        }
        if (sleeps) {
            gfx_wait(CONS32_GFX_WAIT_NONE);
        }
    }
}

/* An accepted commit is the session's newest fence, and its surfaces are the list in force's. */
static void committed(uint32_t stamp)
{
    gfx2_fences_note();
    gfx2_state.prior = gfx2_state.issued;
    gfx2_state.issued = stamp;
    memcpy(named, written, sizeof(named));
    named_stamp = stamp;
    named_live = true;
}

/* The session's last commit must have started first, as for a part, so no list is replaced
 * before it ran. A refused commit is not a fence: *fence is left as it was. */
Cons32DeviceStatus g2_raw_commit(uint32_t flags, uint32_t *fence)
{
    bool sleeps = __builtin_rdctx(7) != 0;
    bool was_free = false;
    Cons32DeviceStatus status = raw_access();

    if (status == CONS32_DEVICE_OK &&
        ((flags & ~(CONS32_G2_RAW_REPEAT | FLIPS)) != 0 || !g2_word_buffer(fence, 4u))) {
        status = CONS32_DEVICE_INVALID;
    }
    if (status == CONS32_DEVICE_OK) {
        status = g2_slot_wait(true);
    }
    while (status == CONS32_DEVICE_OK) {
        status = commit_start(flags, &was_free);
        if (status != CONS32_DEVICE_BUSY || !sleeps) {
            break;
        }
        gfx_wait(CONS32_GFX_WAIT_NONE);
        status = CONS32_DEVICE_OK;
    }
    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    uint32_t stamp = gfx2_state.commit_seq;
    status = commit_settle(flags, was_free, sleeps);
    if (status == CONS32_DEVICE_OK) {
        committed(stamp);
        *fence = stamp;
    }
    return status;
}

/* Each word may be NULL. */
Cons32DeviceStatus g2_raw_result(uint32_t *code, uint32_t *index, uint32_t *cost)
{
    Cons32DeviceStatus status = raw_access();

    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    if ((code != NULL && !g2_word_buffer(code, 4u)) ||
        (index != NULL && !g2_word_buffer(index, 4u)) ||
        (cost != NULL && !g2_word_buffer(cost, 4u))) {
        return CONS32_DEVICE_INVALID;
    }
    uint32_t result = *CONS32_GFX2_COMMIT_RESULT;
    if (code != NULL) {
        *code = result & RESULT_CODE_MASK;
    }
    if (index != NULL) {
        *index = (result >> RESULT_INDEX_SHIFT) & RESULT_INDEX_MASK;
    }
    if (cost != NULL) {
        *cost = *CONS32_GFX2_COMMIT_COST;
    }
    return CONS32_DEVICE_OK;
}

/* STOP is written with ONCE, which marks the screen as the session's (guard.c). With interrupts
 * off a frame that still runs is BUSY, and nothing is written. */
static Cons32DeviceStatus stop_span(bool sleeps)
{
    Cons32DeviceStatus status;
    uint32_t enabled = g2_guard_begin(&status);

    if (status == CONS32_DEVICE_OK && !sleeps &&
        CONS32_GFX2_FRAME_STATE(*CONS32_GFX2_STATUS) != CONS32_GFX2_FRAME_IDLE) {
        status = CONS32_DEVICE_BUSY;
    }
    if (status == CONS32_DEVICE_OK) {
        *CONS32_GFX2_CONTROL = CONS32_GFX2_STOP | CONS32_GFX2_ONCE;
        g2_state.free_running = false;
    }
    g2_guard_end(enabled);
    return status;
}

/* The last commit is waited to its start first, so a pending one is not stranded behind STOP.
 * A frame is published at most G2_SETTLE_FRAMES blanks after it started. */
Cons32DeviceStatus g2_raw_stop(void)
{
    bool sleeps = __builtin_rdctx(7) != 0;
    Cons32DeviceStatus status = raw_access();

    if (status == CONS32_DEVICE_OK) {
        status = g2_slot_wait(true);
    }
    if (status == CONS32_DEVICE_OK) {
        status = stop_span(sleeps);
    }
    for (uint32_t blanks = 0; status == CONS32_DEVICE_OK; blanks++) {
        if (CONS32_GFX2_FRAME_STATE(*CONS32_GFX2_STATUS) == CONS32_GFX2_FRAME_IDLE) {
            return CONS32_DEVICE_OK;
        }
        if (blanks == G2_SETTLE_FRAMES) {
            return CONS32_DEVICE_CONFLICT;
        }
        gfx_wait(CONS32_GFX_WAIT_FRAME);
        status = g2_access();
    }
    return status;
}

/* The working set of the bind frame, with the surface slots the owner part and the scene would
 * use withdrawn, since slots 1 to 31 lock uploads; then the bind frame is committed and waited
 * to its publication, as at the open. Raw mode ends with the span that writes the set. */
Cons32DeviceStatus g2_raw_end(void)
{
    Cons32DeviceStatus status = raw_access();
    uint32_t stamp;

    if (status == CONS32_DEVICE_OK && __builtin_rdctx(7) == 0) {
        status = CONS32_DEVICE_BUSY;
    }
    if (status == CONS32_DEVICE_OK) {
        status = g2_raw_stop();
    }
    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    uint32_t enabled = g2_guard_begin(&status);
    if (status == CONS32_DEVICE_OK) {
        g2_bind_frame();
        for (uint32_t slot = GFX2_SLOT_SCENE_SURFACES; slot < GFX2_SLOT_SPRITES; slot++) {
            CONS32_GFX2_SLOT(slot)[3] = 0;
        }
        g2_state.raw = false;
        named_live = false;
    }
    g2_guard_end(enabled);
    if (status == CONS32_DEVICE_OK) {
        status = g2_commit(GFX2_PART_OWNER, 0, &stamp);
    }
    return status == CONS32_DEVICE_OK ? g2_wait_published(stamp) : status;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
