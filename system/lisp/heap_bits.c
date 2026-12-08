/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "heap.h"

static uint32_t words_for(uint32_t bits)
{
    return (bits + 31u) / 32u;
}

uint32_t lisp_mark_words(uint32_t slots)
{
    uint32_t words = words_for(slots);
    uint32_t total = 3u * words;
    for (uint32_t level = 0; level < LISP_GRAY_LEVELS; level++) {
        words = words_for(words);
        total += words;
    }
    return total;
}

uint32_t *lisp_mark_init(LispMarks *marks, uint32_t *memory, uint32_t slots)
{
    uint32_t words = words_for(slots);
    marks->live = memory;
    marks->epochs = memory + words;
    marks->gray = memory + 2u * words;
    memory += 3u * words;
    for (uint32_t level = 0; level < LISP_GRAY_LEVELS; level++) {
        words = words_for(words);
        marks->summary[level] = memory;
        memory += words;
    }
    return memory;
}

bool lisp_bitmap_has(const uint32_t *words, uint32_t index)
{
    return (words[index / 32u] & (1u << (index % 32u))) != 0;
}

void lisp_bitmap_set(uint32_t *words, uint32_t index, uint32_t bit)
{
    uint32_t mask = 1u << (index % 32u);
    uint32_t *word = &words[index / 32u];
    *word = bit != 0 ? *word | mask : *word & ~mask;
}

uint32_t lisp_first_bit(uint32_t word)
{
    uint32_t bit = 0;
    if ((word & 65535u) == 0) {
        word >>= 16;
        bit += 16;
    }
    if ((word & 255u) == 0) {
        word >>= 8;
        bit += 8;
    }
    if ((word & 15u) == 0) {
        word >>= 4;
        bit += 4;
    }
    if ((word & 3u) == 0) {
        word >>= 2;
        bit += 2;
    }
    return bit + ((word & 1u) == 0);
}

void lisp_gray_add(LispMarks *marks, uint32_t index)
{
    uint32_t *map = marks->gray;
    for (uint32_t level = 0; level <= LISP_GRAY_LEVELS; level++) {
        uint32_t word = index / 32u;
        uint32_t old = map[word];
        map[word] = old | (1u << (index % 32u));
        if (old != 0 || level == LISP_GRAY_LEVELS) {
            break;
        }
        index = word;
        map = marks->summary[level];
    }
}

uint32_t lisp_gray_pop(LispMarks *marks)
{
    uint32_t index = 0;
    for (uint32_t level = LISP_GRAY_LEVELS; level != 0; level--) {
        index = index * 32u + lisp_first_bit(marks->summary[level - 1u][index]);
    }
    index = index * 32u + lisp_first_bit(marks->gray[index]);
    uint32_t result = index;
    uint32_t *map = marks->gray;
    for (uint32_t level = 0; level <= LISP_GRAY_LEVELS; level++) {
        uint32_t word = index / 32u;
        map[word] &= ~(1u << (index % 32u));
        if (map[word] != 0 || level == LISP_GRAY_LEVELS) {
            break;
        }
        index = word;
        map = marks->summary[level];
    }
    return result;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
