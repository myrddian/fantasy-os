/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <cons32.h>
#include <cons32_gfx.h>
#include <kernel.h>

#define REQUIRE(x) do { if (!(x)) { Print("gq fail %d\n", __LINE__); return 1; } } while (0)
#define SEQ_PC(i) (*(const volatile uint32_t *)(0xf005e138u + (i) * 0x80u))
#define SEQ_GENERATION(i) (*(const volatile uint32_t *)(0xf005e12cu + (i) * 0x80u))
#define WORKER_OFF 0u
#define WORKER_ACTIVE 1u
#define WORKER_END 2u

static volatile uint32_t worker_state;
static volatile uint32_t work;

static void worker(void)
{
    while (worker_state != WORKER_END) {
        if (worker_state == WORKER_ACTIVE) {
            work++;
        } else {
            TaskYield();
        }
    }
}

static uint32_t byte_offset(uint32_t index)
{
    return (index / 16u) * 640u * 24u + (index % 16u) * 32u;
}

static bool enqueue(uint32_t n)
{
    if (gfx_queue_begin() != 0) {
        return false;
    }
    for (uint32_t i = 0; i < n; i++) {
        Cons32GfxBlit r = {0, CONS32_GFX_RASTER, 0, 0, (i % 16u) * 32u,
                         (i / 16u) * 24u, 16u, 16u, 5u};
        if (gfx_queue_add(&r, CONS32_GFX_QUEUE_FILL) != 0) {
            return false;
        }
    }
    return true;
}

static int32_t measure(uint32_t n, uint32_t repeat, bool seq, bool peer)
{
    uint32_t generations[4];
    for (uint32_t i = 0; i < 4; i++) {
        generations[i] = SEQ_GENERATION(i);
    }
    REQUIRE(enqueue(n));
    uint8_t color = CONS32_FRAMEBUFFER[0];
    uint32_t w0 = work;
    if (peer) {
        worker_state = WORKER_ACTIVE;
    }
    uint32_t t0 = TimeEdges();
    REQUIRE(gfx_queue_submit(0) == 0);
    uint32_t t1 = TimeEdges();
    uint32_t w1 = work;
    REQUIRE(BlitWait() == 0);
    uint32_t t2 = TimeEdges();
    uint32_t w2 = work;
    worker_state = WORKER_OFF;

    uint32_t changed = 0;
    for (uint32_t i = 0; i < 4; i++) {
        if (SEQ_GENERATION(i) != generations[i]) {
            REQUIRE(SEQ_PC(i) >= 1); /* The guarded MOVE was actually issued. */
            changed++;
        }
    }
    REQUIRE(changed == (seq ? 1u : 0u));
    REQUIRE(CONS32_QUEUE_COUNT(*CONS32_BLIT_QUEUE_STATUS) == n);
    REQUIRE(CONS32_QUEUE_RESULT(*CONS32_BLIT_QUEUE_STATUS) == 0);
    uint8_t dst = color ^ 5u;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t first = byte_offset(i);
        for (uint32_t row = 0; row < 16; row++) {
            for (uint32_t col = 0; col < 16; col++) {
                REQUIRE(CONS32_FRAMEBUFFER[first + row * 640u + col] == dst);
            }
            REQUIRE(CONS32_FRAMEBUFFER[first + row * 640u + 16] == 0);
        }
    }
    if (repeat != 0) {
        Print("gq %d %d %d %d %d %d %d %d\n", peer, n, t1-t0, t2-t0,
              w1-w0, w2-w0, changed, dst);
    }
    return 0;
}

static int32_t sweep(bool seq, bool peer)
{
    uint32_t sizes[] = {1, 8, 64};
    REQUIRE(gfx_blit_mode(CONS32_GFX_REPLACE) == 0);
    REQUIRE(gfx_fill(0, 0, 640, 128, 0) == 0);
    REQUIRE(gfx_blit_mode(CONS32_GFX_XOR) == 0);
    REQUIRE(measure(1, 0, seq, peer) == 0);
    for (uint32_t i = 0; i < 3; i++) {
        for (uint32_t repeat = 1; repeat <= 3; repeat++) {
            REQUIRE(measure(sizes[i], repeat, seq, peer) == 0);
        }
        REQUIRE(gfx_blit_mode(CONS32_GFX_REPLACE) == 0);
        REQUIRE(gfx_fill(0, 0, 640, 128, 0) == 0);
        REQUIRE(gfx_blit_mode(CONS32_GFX_XOR) == 0);
    }
    return 0;
}

int main(int argc, char **argv)
{
    bool seq = argc > 1 && argv[1][0] == 's';
    REQUIRE((*CONS32_IRQ_ENABLE & (1u << 8)) != 0);
    REQUIRE(gfx_open(CONS32_GFX_BUFFERED_640, 0) == 0);
    REQUIRE(sweep(seq, false) == 0);
    int32_t peer = TaskSpawnFn(worker, "queue-work", TASK_INTERACTIVE, 1);
    REQUIRE(peer > 0);
    REQUIRE(sweep(seq, true) == 0);
    worker_state = WORKER_END;
    REQUIRE(TaskWait(peer) == 0);
    REQUIRE(gfx_close() == 0);
    return 84;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
