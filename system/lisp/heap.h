/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_LISP_HEAP_H
#define CONS32_LISP_HEAP_H

#include "lisp.h"

#define LISP_PAGE_BYTES 4096u
#define LISP_PAIR_PAGES 256u
#define LISP_MAX_PAIR_PAGES 1024u
#define LISP_HEADER_ARENAS 12u
#define LISP_HEADER_MAX_PAGES 512u
#define LISP_HEADER_CLASSES 19u
#define LISP_GRAY_LEVELS 3u
#define LISP_NO_INDEX 0xffffffffu
#define LISP_GC_QUOTA 2u

typedef struct LispMarks {
    uint32_t *live, *epochs, *gray;
    uint32_t *summary[LISP_GRAY_LEVELS];
} LispMarks;

typedef struct LispArena {
    uint32_t base, pages, metadata, live_count;
    LispMarks marks;
    uint32_t free_lists[LISP_HEADER_CLASSES];
    uint8_t *orders;
} LispArena;

typedef enum LispGCPhase { GC_IDLE, GC_ROOTS, GC_MARK, GC_SWEEP } LispGCPhase;

typedef enum LispTraceShape { TRACE_LINEAR, TRACE_SYMBOL, TRACE_GAP } LispTraceShape;

typedef struct LispCollector {
    LispGCPhase phase;
    uint32_t epoch, debt, cycles, gray_regions;
    uint32_t root_kind, root_index, root_slot;
    const LispFrame *root_frame;
    uint32_t sweep_region, sweep_word;
    uint32_t releases;
    LispValue object;
    uint32_t field, fields;
    const LispValue *trace;
    LispTraceShape shape;
} LispCollector;

struct LispHeap {
    uint32_t pages, pair_free, free_pairs, owner_count, debt_limit;
    uint8_t *owners;
    LispMarks pairs;
    LispArena headers[LISP_HEADER_ARENAS];
    LispCollector gc;
};

bool lisp_init_unpinned(LispWorld *, uint32_t pages);

uint32_t lisp_mark_words(uint32_t slots);
uint32_t *lisp_mark_init(LispMarks *, uint32_t *, uint32_t slots);
bool lisp_bitmap_has(const uint32_t *, uint32_t index);
void lisp_bitmap_set(uint32_t *, uint32_t index, uint32_t bit);
uint32_t lisp_first_bit(uint32_t word);
void lisp_gray_add(LispMarks *, uint32_t index);
uint32_t lisp_gray_pop(LispMarks *);

bool lisp_header_grow(LispWorld *, uint32_t minimum_words);
bool lisp_header_reserve(LispWorld *, uint32_t words);
uint32_t lisp_header_take(LispWorld *, uint32_t words);
void lisp_header_free(LispWorld *, LispArena *, uint32_t slot);
LispArena *lisp_header_find(const LispWorld *, uint32_t address);
uint32_t lisp_header_region(const LispWorld *, uint32_t address);
void lisp_header_release(LispHeap *, uint32_t index);
LispValue *lisp_object_record(LispWorld *, LispValue value);
uint32_t lisp_object_words(uint32_t payload_words);
uint32_t lisp_header_order(uint32_t words);

void lisp_gc_allocated(LispWorld *, LispMarks *, uint32_t slot, uint32_t debt);
bool lisp_gc_root_step(LispWorld *);
void lisp_gc_trace_start(LispWorld *, LispCollector *);
bool lisp_gc_trace_step(LispWorld *, LispCollector *);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
