/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "program.h"

#include <kernel.h>
#include <stdlib.h>

#define PROGRAM_CACHE_DIR "/LISP/RUN"
#define PROGRAM_CACHE_MAGIC 0x50323343u /* C32P */
#define PROGRAM_CACHE_VERSION 1u
#define PROGRAM_CACHE_HEADER 32u

static uint32_t path_hash(const char *path)
{
    uint32_t result = 2166136261u;
    for (; *path != 0; path++) {
        uint8_t c = (uint8_t)*path;
        if (c >= 'a' && c <= 'z') {
            c -= 'a' - 'A';
        }
        result = (result ^ c) * 16777619u;
    }
    return result;
}

static uint32_t checksum(const uint8_t *bytes, uint32_t size)
{
    uint32_t result = 2166136261u;
    for (uint32_t i = 0; i < size; i++) {
        result = (result ^ bytes[i]) * 16777619u;
    }
    return result;
}

void lisp_program_cache_init(LispProgramCache *cache, const char *absolute, uint32_t source_version)
{
    static const char *artifacts[] = {"/LISP/COMP.B2", "/LISP/PRE.B2", "/LISP/COND.B2"};
    uint32_t hash = path_hash(absolute);
    const char *prefix = PROGRAM_CACHE_DIR "/";
    uint32_t size = sizeof(PROGRAM_CACHE_DIR "/") - 1u;
    for (uint32_t i = 0; i < size; i++) {
        cache->path[i] = prefix[i];
    }
    for (uint32_t i = 0; i < 8; i++) {
        cache->path[size++] = "0123456789ABCDEF"[hash >> 28];
        hash <<= 4;
    }
    cache->path[size++] = '.';
    cache->path[size++] = 'P';
    cache->path[size] = 0;
    cache->stamps[0] = source_version;
    cache->enabled = false;
    for (uint32_t i = 0; i < sizeof(artifacts) / sizeof(artifacts[0]); i++) {
        KFileStat stat;
        if (FileStat(artifacts[i], &stat) != 0 || stat.is_dir != 0) {
            return;
        }
        cache->stamps[i + 1u] = stat.stamp;
    }
    cache->enabled = true;
}

static bool cache_matches(const LispProgramCache *cache, const uint8_t *bytes, uint32_t size)
{
    if (module_word(bytes) != PROGRAM_CACHE_MAGIC ||
        module_word(bytes + 4) != PROGRAM_CACHE_VERSION ||
        module_word(bytes + 24) != size - PROGRAM_CACHE_HEADER) {
        return false;
    }
    for (uint32_t i = 0; i < 4; i++) {
        if (module_word(bytes + 8u + 4u * i) != cache->stamps[i]) {
            return false;
        }
    }
    return module_word(bytes + 28) ==
           checksum(bytes + PROGRAM_CACHE_HEADER, size - PROGRAM_CACHE_HEADER);
}

bool lisp_program_cache_load(LispWorld *world, const LispProgramCache *cache)
{
    KFileStat stat;
    if (!cache->enabled || FileStat(cache->path, &stat) != 0 || stat.is_dir != 0 ||
        stat.size <= PROGRAM_CACHE_HEADER || stat.size > MODULE_SIZE_LIMIT) {
        return false;
    }
    uint8_t *bytes = malloc(stat.size);
    if (bytes == NULL) {
        return false;
    }
    bool ok = false;
    if (FileRead(cache->path, bytes, stat.size) == (int32_t)stat.size &&
        cache_matches(cache, bytes, stat.size)) {
        ModuleBuffer module = {.bytes = bytes + PROGRAM_CACHE_HEADER,
                               .size = stat.size - PROGRAM_CACHE_HEADER};
        ok = lisp_module_install(world, &module) != NULL;
        if (!ok) {
            world->error = NULL;
        }
    }
    free(bytes);
    return ok;
}

void lisp_program_cache_save(LispProgramCache *cache, uint32_t source_version,
                             const ModuleBuffer *module)
{
    if (!cache->enabled) {
        return;
    }
    cache->stamps[0] = source_version;
    ModuleBuffer file = {0};
    bool ok = module_put(&file, PROGRAM_CACHE_MAGIC) && module_put(&file, PROGRAM_CACHE_VERSION);
    for (uint32_t i = 0; ok && i < 4; i++) {
        ok = module_put(&file, cache->stamps[i]);
    }
    if (ok && module_put(&file, module->size) &&
        module_put(&file, checksum(module->bytes, module->size)) &&
        module_bytes(&file, module->bytes, module->size)) {
        int32_t status = DirMake(PROGRAM_CACHE_DIR);
        if (status == 0 || status == KERR_EXISTS) {
            FileWrite(cache->path, file.bytes, file.size);
        }
    }
    free(file.bytes);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
