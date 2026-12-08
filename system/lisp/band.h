/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_LISP_BAND_H
#define CONS32_LISP_BAND_H

#include "module.h"

#define BAND_MAGIC 0x4c323343u
#define BAND_END 0x4c444e45u
#define BAND_VERSION 2u
#define BAND_HEADER 32u
#define BAND_FOOTER 8u
#define BAND_LIMIT (8u * 1024u * 1024u)
#define BAND_ROOTS 4u

enum BandRoot { BAND_USERS, BAND_KEYWORDS, BAND_SESSION, BAND_COMPILER };
enum BandState { BAND_ABSENT, BAND_INVALID, BAND_UNAVAILABLE, BAND_WARM };

typedef struct BandBuffer {
    uint8_t *bytes;
    uint32_t size, capacity;
} BandBuffer;

typedef struct BandGraph {
    LispValue *values;
    uint32_t *ids;
    uint32_t count, capacity;
    const LispModule **modules;
    uint32_t module_count, module_capacity;
} BandGraph;

typedef struct BandRecord {
    uint32_t kind;
    ModuleReader data;
} BandRecord;

typedef struct BandImage {
    ModuleReader data;
    uint32_t generation, objects, modules;
} BandImage;

typedef struct BandModule {
    ModuleView view;
    const uint8_t *bytes;
    uint32_t size;
    LispModule *native;
    LispValue constants, templates;
} BandModule;

typedef struct BandLoad {
    LispWorld *world;
    LispValue *values;
    BandRecord *records;
    BandModule *modules;
    uint32_t object_count, module_count;
} BandLoad;

bool band_bytes(BandBuffer *, const uint8_t *, uint32_t);
bool band_word(BandBuffer *, uint32_t);
void band_patch(BandBuffer *, uint32_t, uint32_t);
uint32_t band_crc(const uint8_t *, uint32_t);
bool band_image(const BandBuffer *, BandImage *);
bool band_record(ModuleReader *, uint32_t, BandRecord *);

void band_graph_free(BandGraph *);
uint32_t band_graph_id(BandGraph *, LispValue);
uint32_t band_module_id(BandGraph *, const LispModule *);
bool band_reference(BandGraph *, BandBuffer *, LispValue, bool);
bool band_write_object(LispWorld *, BandGraph *, BandBuffer *, uint32_t);
bool band_intern_vectors(LispWorld *, LispValue *);
bool band_restore_interns(BandLoad *, const LispValue *);
bool band_encode(LispWorld *, BandBuffer *, uint32_t, LispValue, LispValue);

bool band_read_value(BandLoad *, ModuleReader *, bool, LispValue *);
bool band_allocate(BandLoad *, const BandRecord *, LispValue *);
bool band_fill(BandLoad *, const BandRecord *, LispValue);
bool band_validate_object(BandLoad *, const BandRecord *, LispValue);
bool band_read_modules(BandLoad *, ModuleReader *);
bool band_relocate(BandLoad *);
void band_discard_modules(BandLoad *);
/* A NULL entry validates all records and relocations, then releases staged modules. */
bool band_decode(LispWorld *, BandImage, LispValue *entry);
bool band_entry(LispWorld *, LispValue, bool session);

bool lisp_band_save(LispWorld *, const char *entry);
enum BandState lisp_band_resume(LispWorld *, uint32_t pages, LispValue *entry);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
