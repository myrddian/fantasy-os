/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <kernel.h>
#include <cons32.h>

#include "execution.h"
#include "heap.h"

#define MAX_SLICE_EDGES 16000u
#define LIVE_VECTOR_SIZE 8192u

static LispWorld world;
static LispValue roots[4];
static uint32_t max_slice, max_barrier, slices;
static uint32_t max_phase[4];
static volatile uint32_t frames, peer_steps, missed_frames;
static volatile bool peer_stop;

static void frame_peer(void)
{
    uint32_t previous = *CONS32_VIDEO_FRAME;
    while (!peer_stop) {
        uint32_t now = WaitFrame();
        peer_steps++;
        if (!peer_stop) {
            missed_frames += now - previous - 1u;
            previous = now;
            frames++;
        }
    }
}

static bool measure_slice(void)
{
    LispGCPhase phase = world.heap->gc.phase;
    __builtin_di();
    uint32_t before = __builtin_rdctx(15);
    bool active = lisp_gc_slice(&world);
    uint32_t edges = __builtin_rdctx(15) - before;
    __builtin_ei();
    if (edges > max_slice) {
        max_slice = edges;
    }
    if (edges > max_phase[phase]) {
        max_phase[phase] = edges;
    }
    slices++;
    if (slices % 16u == 0) {
        TaskYield();
    }
    return active;
}

static void measured_store(LispValue *slot, LispValue value)
{
    __builtin_di();
    uint32_t before = __builtin_rdctx(15);
    lisp_store(&world, slot, value);
    uint32_t edges = __builtin_rdctx(15) - before;
    __builtin_ei();
    if (edges > max_barrier) {
        max_barrier = edges;
    }
}

static bool finish_cycle(void)
{
    for (uint32_t i = 0; i < 60000u; i++) {
        if (!measure_slice()) {
            lisp_gc_poll(&world);
            return true;
        }
    }
    return false;
}

static LispValue vector(void)
{
    LispValue value = lisp_alloc(&world, LISP_VECTOR, LIVE_VECTOR_SIZE + 1u);
    LispValue *payload = lisp_object(&world, value, LISP_VECTOR);
    payload[0] = LIVE_VECTOR_SIZE;
    return value;
}

static LispValue cycle(void)
{
    LispValue first = lisp_cons(&world, LISP_NIL, LISP_NIL);
    LispValue second = lisp_cons(&world, LISP_NIL, first);
    lisp_store(&world, &lisp_pair(&world, first)[1], second);
    return first;
}

static LispValue capture(LispValue value)
{
    LispValue closure = lisp_alloc(&world, LISP_CLOSURE, 3);
    LispValue *payload = lisp_object(&world, closure, LISP_CLOSURE);
    payload[0] = LISP_NIL;
    payload[1] = 1;
    lisp_store(&world, &payload[2], value);
    return closure;
}

static bool insert_after_scan(LispValue array, LispValue late, LispValue late_root)
{
    LispCollector *gc = &world.heap->gc;
    for (uint32_t attempt = 0; attempt < 5000; attempt++) {
        if (gc->object == array && gc->field > 16u) {
            /* This vector element and the C shadow span were already scanned. */
            LispValue *payload = lisp_object(&world, array, LISP_VECTOR);
            measured_store(&payload[1], late);
            measured_store(&roots[3], late_root);
            return true;
        }
        if (!measure_slice() || gc->phase == GC_SWEEP) {
            return false;
        }
    }
    return false;
}

static bool graph_and_barrier(void)
{
    LispValue live = cycle();
    LispValue garbage = cycle();
    LispValue late = cycle(), late_root = cycle();
    LispValue late_object = lisp_string(&world, "late", 4);
    LispValue array = vector();
    roots[0] = array;
    roots[1] = capture(live);
    roots[2] = lisp_alloc(&world, LISP_BYTES, 2);
    LispValue *bytes = lisp_object(&world, roots[2], LISP_BYTES);
    bytes[0] = 4;
    bytes[1] = garbage;
    LispValue *payload = lisp_object(&world, array, LISP_VECTOR);
    payload[LIVE_VECTOR_SIZE] = late_object;
    lisp_gc_start(&world);
    if (!insert_after_scan(array, late, late_root) || !finish_cycle() ||
        lisp_pair(&world, live) == NULL || lisp_pair(&world, late) == NULL ||
        lisp_pair(&world, late_root) == NULL ||
        lisp_object(&world, late_object, LISP_STRING) == NULL ||
        lisp_pair(&world, garbage) != NULL) {
        return false;
    }
    for (uint32_t i = 0; i < 4; i++) {
        roots[i] = LISP_NIL;
    }
    lisp_gc_start(&world);
    if (!finish_cycle() || lisp_pair(&world, live) != NULL ||
        lisp_pair(&world, late) != NULL ||
        lisp_object(&world, array, LISP_VECTOR) != NULL) {
        return false;
    }
    uint32_t high_water = world.pairs_used;
    return lisp_cons(&world, LISP_NIL, LISP_NIL) != LISP_NIL &&
           world.pairs_used == high_water;
}

static bool grows_and_releases(void)
{
    KMemInfo before, grown, after;
    if (MemInfo(&before) != 0) {
        return false;
    }
    /* Force a small object into the largest size class's arena. Releasing it must rejoin
     * every buddy order and then return both page runs outside the measured collector slice. */
    LispValue full = lisp_alloc(&world, LISP_BYTES, LISP_OBJECT_PAGES * (LISP_PAGE_BYTES / 4u) - 2u);
    if (full == LISP_NIL || !lisp_header_grow(&world, LISP_HEADER_MAX_PAGES * (LISP_PAGE_BYTES / 4u))) {
        return false;
    }
    LispValue bytes = lisp_alloc(&world, LISP_BYTES, 2);
    if (bytes == LISP_NIL || lisp_header_region(&world, bytes - 2u) == 1u ||
        MemInfo(&grown) != 0 || grown.pool_pages_used <= before.pool_pages_used) {
        return false;
    }
    lisp_gc_start(&world);
    return finish_cycle() && lisp_object(&world, bytes, LISP_BYTES) == NULL &&
           MemInfo(&after) == 0 && after.pool_pages_used == before.pool_pages_used &&
           after.pool_largest_free_run == before.pool_largest_free_run;
}

static bool frame_slots(void)
{
    if (!lisp_execution_init(&world)) {
        return false;
    }
    LispProcess *process = &world.execution->processes[1];
    LispFrame *frame = lisp_push_frame(&world, process, FRAME_NATIVE, LISP_NATIVE_SLOTS);
    if (frame == NULL) {
        return false;
    }
    LispValue item = cycle();
    lisp_native_write_slot(&world, frame, LISP_NATIVE_SLOTS - 1u, item);
    process->state = LISP_WAIT_TIME;
    process->specials = LISP_NIL;
    process->result = LISP_NIL;
    lisp_gc_start(&world);
    if (!finish_cycle() || lisp_pair(&world, item) == NULL) {
        return false;
    }
    LispValue late = cycle();
    lisp_gc_start(&world);
    for (uint32_t i = 0; i < 500u; i++) {
        if (world.heap->gc.root_frame == frame && world.heap->gc.root_slot > 20u) {
            break;
        }
        if (world.heap->gc.phase != GC_ROOTS || !measure_slice()) {
            return false;
        }
    }
    if (world.heap->gc.root_frame != frame) {
        return false;
    }
    lisp_drop_frames(&world, process);
    LispFrame *replacement = lisp_push_frame(&world, process, FRAME_NATIVE, 1);
    if (replacement != frame) {
        return false;
    }
    lisp_native_write_slot(&world, replacement, 0, late);
    if (!finish_cycle() || lisp_pair(&world, late) == NULL) {
        return false;
    }
    lisp_drop_frames(&world, process);
    process->state = LISP_FREE;
    lisp_gc_start(&world);
    return finish_cycle() && lisp_pair(&world, item) == NULL && lisp_pair(&world, late) == NULL;

}

int main(void)
{
    if (!lisp_init(&world)) {
        return 1;
    }
    for (uint32_t i = 0; i < 4; i++) {
        roots[i] = LISP_NIL;
    }
    if (!lisp_root_push(&world, roots, 4)) {
        return 2;
    }
    int32_t peer = TaskSpawnFn(frame_peer, "Lisp GC frame", TASK_INTERACTIVE, 0);
    if (peer < 0) {
        return 3;
    }
    bool graph = graph_and_barrier();
    bool grown = grows_and_releases();
    bool slots = frame_slots();
    peer_stop = true;
    int32_t joined = TaskWait(peer);
    Print("Lisp GC %u slice edges, %u barrier edges, %u slices.\n",
          max_slice, max_barrier, slices);
    Print("Lisp GC root/mark/sweep edges %u/%u/%u.\n",
          max_phase[GC_ROOTS], max_phase[GC_MARK], max_phase[GC_SWEEP]);
    Print("Lisp GC peer %u frames, %u missed, %u dispatches.\n",
          frames, missed_frames, peer_steps);
    if (!graph || !grown || !slots) {
        Print("Lisp GC graph=%u growth=%u slots=%u\n",
              (uint32_t)graph, (uint32_t)grown, (uint32_t)slots);
        return 4;
    }
    if (joined != 0 || max_slice > MAX_SLICE_EDGES || max_barrier > MAX_SLICE_EDGES ||
        frames < 4 || missed_frames != 0 || peer_steps < frames) {
        return 5;
    }
    cons32_puts("Lisp collector reclaimed cycles and preserved live roots.\n");
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
