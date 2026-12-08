/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "band.h"
#include "device_bridge.h"
#include "execution.h"
#include "heap.h"

#include <cons32.h>
#include <kernel.h>
#include <stdlib.h>
#include <string.h>

#ifndef BAND_FIRST
#define BAND_FIRST "/SYS/LISP/WORLD.A"
#define BAND_SECOND "/SYS/LISP/WORLD.B"
#endif

typedef struct BandSlot {
    const char *path;
    uint32_t generation;
} BandSlot;

static enum BandState read_slot(const char *path, BandBuffer *file, BandImage *image)
{
    KFileStat stat;
    int32_t status = FileStat(path, &stat);
    if (status == KERR_NOT_FOUND) {
        return BAND_ABSENT;
    }
    if (status != 0) {
        return status == KERR_CORRUPT ? BAND_INVALID : BAND_UNAVAILABLE;
    }
    if (stat.is_dir != 0 || stat.size > BAND_LIMIT ||
        stat.size < BAND_HEADER + BAND_ROOTS * 8u + BAND_FOOTER) {
        return BAND_INVALID;
    }
    file->bytes = malloc(stat.size);
    file->size = stat.size;
    file->capacity = stat.size;
    if (file->bytes == NULL) {
        return BAND_UNAVAILABLE;
    }
    status = FileRead(path, file->bytes, file->size);
    if (status != (int32_t)file->size) {
        return status == KERR_CORRUPT ? BAND_INVALID : BAND_UNAVAILABLE;
    }
    return band_image(file, image) ? BAND_WARM : BAND_INVALID;
}

static enum BandState probe(BandSlot *slot)
{
    BandBuffer file = {0};
    BandImage image;
    enum BandState state = read_slot(slot->path, &file, &image);
    if (state == BAND_WARM) {
        slot->generation = image.generation;
    } else if (state != BAND_ABSENT) {
        Print("Lisp band rejected: %s\n", slot->path);
    }
    free(file.bytes);
    return state;
}

static void discard_world(LispWorld *world, bool pinned)
{
    LispHeap *heap = world->heap;
    if (pinned) {
        PairArenaConfigure(0);
    }
    for (uint32_t i = 0; i < LISP_HEADER_ARENAS; i++) {
        if (heap->headers[i].base != 0) {
            lisp_header_release(heap, i);
        }
    }
    PagesGive(world->pair_base);
    PagesGive((uint32_t)heap);
    memset(world, 0, sizeof(*world));
}

static bool decode_slot(LispWorld *world, uint32_t pages, const BandSlot *slot, LispValue *entry)
{
    BandBuffer file = {0};
    BandImage image;
    bool pinned = entry != NULL;
    bool initialized = read_slot(slot->path, &file, &image) == BAND_WARM &&
                       image.generation == slot->generation &&
                       (pinned ? lisp_init_with_pages(world, pages) : lisp_init_unpinned(world, pages));
    bool ok = initialized && band_decode(world, image, entry);
    if (initialized && (!ok || !pinned)) {
        discard_world(world, pinned);
    }
    free(file.bytes);
    if (!ok) {
        Print("Lisp band rejected: %s\n", slot->path);
    }
    return ok;
}

static uint32_t newest_slot(const BandSlot *slots)
{
    return slots[1].generation > slots[0].generation ? 1u : 0u;
}

enum BandState lisp_band_resume(LispWorld *world, uint32_t pages, LispValue *entry)
{
    BandSlot slots[2] = {{BAND_FIRST, 0}, {BAND_SECOND, 0}};
    enum BandState first = probe(&slots[0]), second = probe(&slots[1]);
    uint32_t pick = newest_slot(slots);
    for (uint32_t i = 0; i < 2u; i++, pick ^= 1u) {
        if (slots[pick].generation != 0 && decode_slot(world, pages, &slots[pick], entry)) {
            world->band_generation = slots[pick].generation;
            world->band_slot = pick;
            Print("Lisp band restored: %s generation %u\n", slots[pick].path, world->band_generation);
            return BAND_WARM;
        }
    }
    return first == BAND_ABSENT && second == BAND_ABSENT ? BAND_ABSENT : BAND_INVALID;
}

static bool verify_file(const char *path, const BandBuffer *file)
{
    uint8_t check[2048];
    for (uint32_t offset = 0; offset < file->size;) {
        LISP_APPLICATION_POLL();
        uint32_t count = file->size - offset;
        if (count > sizeof check) {
            count = sizeof check;
        }
        if (FileReadAt(path, check, count, offset) != (int32_t)file->size ||
            memcmp(check, file->bytes + offset, count) != 0) {
            return false;
        }
        offset += count;
    }
    return true;
}

static bool write_file(const char *path, BandBuffer *file)
{
    int32_t dir = DirMake("/SYS/LISP");
    uint32_t body = file->size - BAND_FOOTER;
    return (dir == 0 || dir == KERR_EXISTS) &&
           FileWrite(path, file->bytes, body) == 0 &&
           FileAppend(path, file->bytes + body, BAND_FOOTER) == 0 &&
           verify_file(path, file);
}

static bool find_published_slot(LispWorld *world, uint32_t *generation, uint32_t *current)
{
    BandSlot slots[2] = {{BAND_FIRST, 0}, {BAND_SECOND, 0}};
    enum BandState first = probe(&slots[0]), second = probe(&slots[1]);
    if (first == BAND_UNAVAILABLE || second == BAND_UNAVAILABLE) {
        lisp_error(world, "file-error: cannot inspect existing bands");
        return false;
    }
    uint32_t pick = newest_slot(slots);
    if (slots[pick].generation == 0) {
        return true;
    }

    /* Do not overwrite another slot until one complete world can boot. */
    LispWorld *candidate = malloc(sizeof(*candidate));
    if (candidate != NULL) {
        uint32_t pages = world->heap->pages < LISP_PAIR_PAGES ? LISP_PAIR_PAGES : world->heap->pages;
        for (uint32_t i = 0; i < 2u; i++, pick ^= 1u) {
            if (slots[pick].generation != 0 && decode_slot(candidate, pages, &slots[pick], NULL)) {
                *current = pick;
                *generation = slots[pick].generation;
                free(candidate);
                return true;
            }
        }
        free(candidate);
    }
    lisp_error(world, "storage-condition: cannot verify a previous Lisp band");
    return false;
}

bool lisp_band_save(LispWorld *world, const char *entry_name)
{
#ifdef LISP_DEVICE_BRIDGE
    if (!lisp_device_saveable(world)) {
        lisp_error(world, "storage-condition: close the device sessions before saving");
        return false;
    }
#endif
    if (lisp_workers_pending(world) || world->root_count != 0 ||
        (world->execution != NULL && world->execution->active != LISP_NO_PROCESS)) {
        lisp_error(world, "storage-condition: save requires a quiescent Lisp world");
        return false;
    }
    LispValue entry, compiler = lisp_intern(world, "%CC-COMPILE", 11);
    if (!lisp_read(world, entry_name, &entry) ||
        !band_entry(world, entry, true) || !band_entry(world, compiler, false)) {
        lisp_error(world, "storage-condition: save needs native session and compiler entries");
        return false;
    }
    uint32_t published = world->band_generation;
    uint32_t current = world->band_slot;
    if (published == 0 && !find_published_slot(world, &published, &current)) {
        return false;
    }
    if (published == 0xffffffffu) {
        lisp_error(world, "storage-condition: band generation limit");
        return false;
    }
    uint32_t slot = published == 0 ? 0 : current ^ 1u;
    const char *path = slot == 0 ? BAND_FIRST : BAND_SECOND;
    uint32_t generation = published + 1u;
    BandBuffer file = {0};
    bool encoded = band_encode(world, &file, generation, entry, compiler);
    bool saved = encoded && write_file(path, &file);
    free(file.bytes);
    if (!saved) {
        lisp_error(world, encoded ? "file-error: band write or readback failed"
                                  : "storage-condition: band could not encode the world");
        return false;
    }
    world->band_slot = slot;
    world->band_generation = generation;
    Print("Lisp band saved: %s generation %u\n", path, generation);
    return true;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
