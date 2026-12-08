/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gen.h"

#include <stdlib.h>
#include <string.h>

typedef struct CacheRun {
    Image proposed;
    int *positions;
    int original;
} CacheRun;

static int *new_positions(int count)
{
    int *positions = malloc(((size_t)count + 1u) * sizeof *positions);

    if (positions == NULL) {
        abort();
    }
    return positions;
}

static void copy_gap(CacheRun *run, const Image *old, int end)
{
    Image *out = &run->proposed;
    int count = end - run->original;
    int i;

    out->code = gen_grow(out->code, &out->cap, out->count + count, sizeof *out->code);
    if (count > 0) {
        memcpy(out->code + out->count, old->code + run->original, (size_t)count * sizeof *out->code);
    }
    for (i = 0; i < count; i++) {
        run->positions[run->original + i] = out->count + i;
    }
    run->original = end;
    out->count += count;
    run->positions[end] = out->count;
}

static int cache_region(CacheRun *run, const Gen *g, const LoopStackIndex *index,
                        const LoopStackRegion *region)
{
    const Image *old = index->image;
    LoopStackFlow flow;
    LoopStackCandidate choice;
    int accepted = 0;

    if (region->nested || loop_stack_flow(index, region, &flow) != NULL) {
        return 0;
    }
    if (run->original <= flow.begin &&
        loop_stack_candidate(old, region, &flow, g->slots, &choice) == NULL) {
        Image *out = &run->proposed;
        int entries = flow.end - flow.begin + 3;
        Insn *slice;
        int written;

        copy_gap(run, old, flow.begin);
        out->code = gen_grow(out->code, &out->cap, out->count + entries, sizeof *out->code);
        slice = out->code + out->count;
        written = loop_stack_rewrite(slice, old, &flow, (uint32_t)choice.slot);
        if (loop_stack_check_rewrite(old, &flow, (uint32_t)choice.slot, slice, written)) {
            out->count += written;
            run->original = flow.end + 1;
            accepted = 1;
        }
    }
    free(flow.depths);
    return accepted;
}

/* Test the global label references and preheader reachability once more in the final
 * stream. None of its original labels have moved from one control-flow edge to another. */
static int check_entries(const CacheRun *run, const LoopStacks *loops, const unsigned char *cached)
{
    const LoopStackRegion *regions = loops->regions;
    LoopStackIndex index;
    int valid = 1;
    int i;

    loop_stack_index_init(&index, &run->proposed);
    for (i = 0; i < loops->count && valid; i++) {
        if (cached[i]) {
            LoopStackRegion region = regions[i];
            LoopStackFlow flow;

            region.function_begin = run->positions[region.function_begin];
            region.function_end = run->positions[region.function_end];
            flow.begin = loop_stack_symbol_position(&index, region.header);
            flow.resume = loop_stack_symbol_position(&index, region.resume);
            flow.end = loop_stack_symbol_position(&index, region.exit);
            valid = flow.begin > region.function_begin && flow.resume > flow.begin &&
                    flow.end > flow.resume && flow.end < region.function_end &&
                    loop_stack_entries(&index, &region, &flow) == NULL;
        }
    }
    loop_stack_index_free(&index);
    return valid;
}

/* Lays out a deep copy, since image_layout writes sizes and may replace the code array (it puts
 * pad NOPs before aligned labels). */
static int fits_layout(const Image *image)
{
    Image preview = *image;
    size_t bytes = (size_t)image->sym_count * sizeof *image->syms;
    size_t code = (size_t)(image->count > 0 ? image->count : 1) * sizeof *image->code;
    int fits;

    preview.syms = malloc(bytes > 0 ? bytes : 1);
    preview.code = malloc(code);
    if (preview.syms == NULL || preview.code == NULL) {
        abort();
    }
    memcpy(preview.syms, image->syms, bytes);
    memcpy(preview.code, image->code, sizeof *image->code * (size_t)image->count);
    preview.cap = image->count;
    fits = image_layout(&preview, 0) == IMAGE_LAID_OUT;
    free(preview.syms);
    free(preview.code);
    return fits;
}

/* Analyze the output of the ordinary peephole pass so composing this mode does not lose
 * an existing rewrite. Prove every candidate against that precise baseline and publish the
 * completed image only after the checks. No peephole rules run on the verified stream. */
void gen_loop_stack_cache(Gen *g)
{
    LoopStacks *loops = g->loop_stack;
    Image *image = g->im;
    int *pre = new_positions(image->count);
    unsigned char *cached = malloc((size_t)loops->count * sizeof *cached);
    LoopStackIndex index;
    CacheRun run;
    int count = 0;
    int i;

    if (cached == NULL) {
        abort();
    }
    peephole(image, pre);
    for (i = 0; i < loops->count; i++) {
        LoopStackRegion *region = &loops->regions[i];

        region->function_begin = pre[region->function_begin];
        region->function_end = pre[region->function_end];
    }
    free(pre);

    run.proposed = *image;
    run.proposed.code = NULL;
    run.proposed.cap = 0;
    run.proposed.count = 0;
    run.positions = new_positions(image->count);
    run.original = 0;
    loop_stack_index_init(&index, image);
    for (i = 0; i < loops->count; i++) {
        cached[i] = (unsigned char)cache_region(&run, g, &index, &loops->regions[i]);
        count += cached[i];
    }
    loop_stack_index_free(&index);
    if (count > 0) {
        copy_gap(&run, image, image->count);
        if (check_entries(&run, loops, cached) && fits_layout(&run.proposed)) {
            free(image->code);
            *image = run.proposed;
            run.proposed.code = NULL;
        }
    }
    free(run.proposed.code);
    free(run.positions);
    free(cached);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
