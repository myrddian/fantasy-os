/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "schedule.h"

#include <kernel.h>
#include <stdlib.h>
#include <string.h>

#define PATH_BYTES 256u
#define LOAD_HEADER 1u
#define LOAD_PATTERNS 2u
#define LOAD_SAMPLE_READ 3u
#define LOAD_SAMPLE_WRITE 4u
#define LOAD_COMMIT 5u

typedef struct ModLoad {
    char path[PATH_BYTES];
    KFileStat source;
    ModSong *song;
    uint8_t *buffer;
    uint32_t phase;
    uint32_t offset;
    uint32_t instrument;
    uint32_t chunk;
    uint32_t omitted;
} ModLoad;

ModSong *snd_loaded_mod;
static ModLoad load;

bool snd_mod_loading(void)
{
    return load.phase != 0;
}

void snd_mod_reset_load(void)
{
    snd_mod_free(load.song);
    free(load.buffer);
    memset(&load, 0, sizeof(load));
}

static Cons32DeviceStatus source_current(void)
{
    KFileStat source;
    int32_t status = FileStat(load.path, &source);

    if (status == KERR_NOT_FOUND || status == KERR_INVALID ||
        (status == 0 && (source.is_dir != 0 || source.size != load.source.size ||
                         source.stamp != load.source.stamp))) {
        return SND_MOD_SOURCE_CHANGED;
    }
    return status;
}

static bool copy_path(const char *path)
{
    for (uint32_t index = 0; index < PATH_BYTES; index++) {
        if (!snd_buffer(path + index, 1, 1)) {
            return false;
        }
        load.path[index] = path[index];
        if (load.path[index] == '\0') {
            return index != 0;
        }
    }
    return false;
}

Cons32DeviceStatus snd_mod_load_begin(const char *path)
{
    Cons32DeviceStatus status = snd_owner();

    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    if (snd_mod_loading() || snd_session.music_count != 0) {
        return CONS32_DEVICE_BUSY;
    }
    if (path == NULL || !copy_path(path)) {
        return CONS32_DEVICE_INVALID;
    }
    status = FileStat(load.path, &load.source);
    if (status != 0) {
        return status;
    }
    if (load.source.is_dir != 0) {
        return CONS32_DEVICE_INVALID;
    }
    load.song = calloc(1, sizeof(*load.song));
    if (load.song == NULL) {
        return CONS32_DEVICE_NO_SPACE;
    }
    load.phase = LOAD_HEADER;
    return CONS32_DEVICE_OK;
}

static Cons32DeviceStatus read_piece(uint8_t *out, uint32_t count, uint32_t offset)
{
    int32_t size = FileReadAt(load.path, out, count, offset);
    Cons32DeviceStatus status = source_current();

    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    if (size < 0) {
        return size;
    }
    return (uint32_t)size == load.source.size ? CONS32_DEVICE_OK : SND_MOD_SOURCE_CHANGED;
}

static Cons32DeviceStatus read_header(void)
{
    uint8_t header[MOD_HEADER_BYTES];
    Cons32DeviceStatus status = read_piece(header, sizeof(header), 0);

    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    if (!mod_parse_header(load.song, header, load.source.size)) {
        status = source_current();
        return status == CONS32_DEVICE_OK ? SND_MOD_CORRUPT : status;
    }
    load.song->patterns = malloc(load.song->pattern_bytes);
    if (load.song->patterns == NULL) {
        return CONS32_DEVICE_NO_SPACE;
    }
    load.phase = LOAD_PATTERNS;
    return CONS32_DEVICE_PENDING;
}

static uint32_t chunk_size(uint32_t available)
{
    return available > SND_UPLOAD_LIMIT ? SND_UPLOAD_LIMIT : available;
}

static Cons32DeviceStatus read_patterns(void)
{
    uint32_t count = chunk_size(load.song->pattern_bytes - load.offset);
    Cons32DeviceStatus status =
        read_piece(load.song->patterns + load.offset, count, MOD_HEADER_BYTES + load.offset);

    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    load.offset += count;
    if (load.offset == load.song->pattern_bytes) {
        load.phase = LOAD_SAMPLE_READ;
        load.instrument = 1;
        load.offset = 0;
    }
    return CONS32_DEVICE_PENDING;
}

static Cons32DeviceStatus begin_instrument(ModInstrument *instrument)
{
    Cons32DeviceStatus status =
        snd_sample_begin(instrument->length, SND_SAMPLE_S8, &instrument->sample);

    if (status == CONS32_DEVICE_NO_SPACE) {
        load.omitted++;
        load.instrument++;
        return CONS32_DEVICE_PENDING;
    }
    if (status == CONS32_DEVICE_OK && load.buffer == NULL) {
        load.buffer = malloc(SND_UPLOAD_LIMIT);
        if (load.buffer == NULL) {
            return CONS32_DEVICE_NO_SPACE;
        }
    }
    return status;
}

static Cons32DeviceStatus read_instrument(void)
{
    ModInstrument *instrument;
    Cons32DeviceStatus status;

    while (load.instrument <= MOD_INSTRUMENTS &&
           load.song->instrument[load.instrument].length == 0) {
        load.instrument++;
    }
    if (load.instrument > MOD_INSTRUMENTS) {
        load.phase = LOAD_COMMIT;
        return CONS32_DEVICE_PENDING;
    }
    instrument = &load.song->instrument[load.instrument];
    if (instrument->sample == 0) {
        status = begin_instrument(instrument);
        if (status != CONS32_DEVICE_OK) {
            return status;
        }
    }

    load.chunk = chunk_size(instrument->length - load.offset);
    status = read_piece(load.buffer, load.chunk, instrument->file_offset + load.offset);
    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    load.phase = LOAD_SAMPLE_WRITE;
    return CONS32_DEVICE_PENDING;
}

static Cons32DeviceStatus write_instrument(void)
{
    ModInstrument *instrument = &load.song->instrument[load.instrument];
    Cons32DeviceStatus status = source_current();

    if (status == CONS32_DEVICE_OK) {
        status = snd_sample_write(instrument->sample, load.offset, load.buffer, load.chunk);
    }
    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    load.offset += load.chunk;
    if (load.offset == instrument->length) {
        load.offset = 0;
        load.instrument++;
    }
    load.phase = LOAD_SAMPLE_READ;
    return CONS32_DEVICE_PENDING;
}

static Cons32DeviceStatus commit_song(uint32_t *omitted)
{
    Cons32DeviceStatus status = source_current();

    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    for (uint32_t index = 1; index <= MOD_INSTRUMENTS; index++) {
        uint32_t sample = load.song->instrument[index].sample;

        if (sample != 0) {
            status = snd_sample_commit(sample);
            if (status != CONS32_DEVICE_OK) {
                return status;
            }
        }
    }
    snd_mod_free(snd_loaded_mod);
    snd_loaded_mod = load.song;
    load.song = NULL;
    mod_reset(snd_loaded_mod, 0);
    snd_mod_state = SND_MOD_STOPPED;
    *omitted = load.omitted;
    return CONS32_DEVICE_OK;
}

static Cons32DeviceStatus load_step(uint32_t *omitted)
{
    switch (load.phase) {
    case LOAD_HEADER:
        return read_header();
    case LOAD_PATTERNS:
        return read_patterns();
    case LOAD_SAMPLE_READ:
        return read_instrument();
    case LOAD_SAMPLE_WRITE:
        return write_instrument();
    default:
        return commit_song(omitted);
    }
}

Cons32DeviceStatus snd_mod_load_step(uint32_t *omitted)
{
    Cons32DeviceStatus status = snd_owner();

    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    if (!snd_mod_loading() || !snd_buffer(omitted, sizeof(*omitted), 4)) {
        return CONS32_DEVICE_INVALID;
    }
    status = load_step(omitted);
    if (status != CONS32_DEVICE_PENDING) {
        snd_mod_reset_load();
    }
    return status;
}

Cons32DeviceStatus snd_mod_load_cancel(void)
{
    Cons32DeviceStatus status = snd_owner();

    if (status == CONS32_DEVICE_OK) {
        snd_mod_reset_load();
    }
    return status;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
