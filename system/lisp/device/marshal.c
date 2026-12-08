/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"
#include "../fixed.h"

#include <stdlib.h>
#include <string.h>

static bool fixnum(LispValue value, int32_t *out)
{
    if ((value & 3u) != 0) {
        return false;
    }
    *out = lisp_number(value);
    return true;
}

static bool number(LispWorld *world, char type, LispValue value, uint32_t *out)
{
    int32_t signed_word;
    if (type == 'f') {
        return lisp_fixed_read(world, value, out);
    }
    if (fixnum(value, &signed_word)) {
        if (type == 'u' && signed_word < 0) {
            return false;
        }
        *out = (uint32_t)signed_word;
        return true;
    }
    const LispValue *bytes = lisp_object(world, value, LISP_BYTES);
    if (type == 'u' && bytes != NULL && bytes[0] == 4) {
        *out = bytes[1];
        return true;
    }
    return false;
}

static bool scalar(LispWorld *world, char type, LispValue value, uint32_t *out)
{
    if (type == 'r' && value == LISP_NIL) {
        *out = CONS32_GFX_RASTER;
        return true;
    }
    DeviceResource kind;
    if (type == 'r' || lisp_device_handle_type(type, &kind)) {
        return lisp_device_handle_read(world, type == 'r' ? 'm' : type, value, out);
    }
    return number(world, type, value, out);
}

static const char *record_type(char type)
{
    switch (type) {
    case 'R': return "iiuu";
    case 'L': return "rriiiiuuu";
    case 'M': return "ffff";
    case 'b': return "uuuffffff";
    case 'G': return "uiiiiuuu";
    case 'S': return "iiiiuuuuuuffffiiuu";
    case 'p': return "auuuuuuuu";
    case 'y': return "uuuuuuuu";
    case 'd': return "uu";
    }
    return NULL;
}

static bool record(LispWorld *world, LispValue value, const char *types, uint32_t *out)
{
    const LispValue *vector = lisp_object(world, value, LISP_VECTOR);
    uint32_t count = (uint32_t)strlen(types);
    if (vector == NULL || vector[0] != count) {
        return false;
    }
    for (uint32_t i = 0; i < count; i++) {
        if (!scalar(world, types[i], vector[i + 1u], &out[i])) {
            return false;
        }
    }
    return true;
}

static bool word(DeviceCall *call, uint32_t value)
{
    if (call->count == DEVICE_WORDS) {
        return false;
    }
    call->words[call->count++] = value;
    return true;
}

static uint32_t *stage(DeviceCall *call, uint32_t count)
{
    if (count > DEVICE_STAGE_WORDS - call->used) {
        return NULL;
    }
    uint32_t *base = call->scratch + call->used;
    if (!word(call, (uint32_t)base)) {
        return NULL;
    }
    call->used += count;
    return base;
}

const uint8_t *lisp_device_slice(LispWorld *world, const DeviceSlice *slice,
                                uint32_t offset, uint32_t count)
{
    const LispValue *source = lisp_object(world, slice->buffer, LISP_BYTES);
    if (source == NULL || slice->start > source[0] ||
        slice->count > source[0] - slice->start ||
        offset > slice->count || count > slice->count - offset) {
        return NULL;
    }
    return (const uint8_t *)(source + 1) + slice->start + offset;
}

static bool slice_argument(LispWorld *world, LispValue value, DeviceSlice *out)
{
    const LispValue *slice = lisp_object(world, value, LISP_VECTOR);
    int32_t start, count;
    if (slice == NULL || slice[0] != 3 || !fixnum(slice[2], &start) || start < 0 ||
        !fixnum(slice[3], &count) || count < 0) {
        return false;
    }
    out->buffer = slice[1];
    out->start = (uint32_t)start;
    out->count = (uint32_t)count;
    return lisp_device_slice(world, out, 0, out->count) != NULL;
}

static bool bytes_argument(LispWorld *world, DeviceCall *call, char type, LispValue value)
{
    DeviceSlice slice;
    if (!slice_argument(world, value, &slice)) {
        return false;
    }
    if (type == 'X') {
        call->stream = slice;
        return word(call, slice.count);
    }
    uint32_t limit = type == 's' ? DEVICE_WRITE_LIMIT : DEVICE_INPUT_LIMIT;
    if (slice.count > limit) {
        return false;
    }
    uint32_t *buffer = stage(call, (slice.count + 3u) / 4u);
    if (buffer == NULL) {
        return false;
    }
    if (type == 'o') {
        call->write = slice;
        return slice.count % 16u == 0 && word(call, slice.count / 16u);
    }
    memcpy(buffer, lisp_device_slice(world, &slice, 0, slice.count), slice.count);
    return word(call, slice.count);
}

static bool path_argument(LispWorld *world, DeviceCall *call, LispValue value)
{
    const LispValue *text = lisp_object(world, value, LISP_STRING);
    char *path = (char *)stage(call, 64);
    uint32_t used = 0;
    if (path == NULL || text == NULL || !lisp_utf8_string(text, path, 255, &used) ||
        used == 0 || memchr(path, 0, used) != NULL) {
        return false;
    }
    path[used] = 0;
    return true;
}

static bool steps_argument(LispWorld *world, DeviceCall *call, LispValue value)
{
    const LispValue *steps = lisp_object(world, value, LISP_VECTOR);
    if (steps == NULL || steps[0] < 2 || steps[0] > SND_EFFECT_MAX_STEPS) {
        return false;
    }
    uint32_t *buffer = stage(call, steps[0] * 4u);
    if (buffer == NULL) {
        return false;
    }
    for (uint32_t i = 0; i < steps[0]; i++) {
        if (!record(world, steps[i + 1u], "uuuu", buffer + i * 4u)) {
            return false;
        }
    }
    return word(call, steps[0]);
}

static bool sample_clip_argument(LispWorld *world, DeviceCall *call, LispValue value)
{
    const LispValue *descriptor = lisp_object(world, value, LISP_VECTOR);
    if (descriptor == NULL || descriptor[0] != 2) {
        return false;
    }
    const LispValue *events = lisp_object(world, descriptor[2], LISP_VECTOR);
    if (events == NULL || events[0] == 0 || events[0] > SND_SAMPLE_CLIP_MAX_EVENTS) {
        return false;
    }
    uint32_t playback[sizeof(SndSamplePlay) / sizeof(uint32_t)];
    if (!record(world, descriptor[1], record_type('p'), playback)) {
        return false;
    }
    uint32_t count = events[0];
    SndSampleClip *clip = malloc(sizeof(*clip) + count * sizeof(SndSampleEvent));
    if (clip == NULL) {
        lisp_error(world, "storage-condition: cannot stage sample clip events");
        return false;
    }
    call->sample_clip = clip;
    SndSampleEvent *writes = (SndSampleEvent *)(clip + 1);
    for (uint32_t i = 0; i < count; i++) {
        uint32_t fields[3];
        if (!record(world, events[i + 1u], "uuu", fields)) {
            return false;
        }
        writes[i] = (SndSampleEvent){fields[0], fields[1], fields[2]};
    }
    memcpy(&clip->play, playback, sizeof(clip->play));
    clip->events = writes;
    clip->capacity = count;
    clip->count = count;
    return word(call, (uint32_t)clip);
}

static bool argument(LispWorld *world, DeviceCall *call, char type, LispValue value)
{
    switch (type) {
    case 'B': case 'X': case 'o': case 's':
        return bytes_argument(world, call, type, value);
    case 'z':
        return path_argument(world, call, value);
    case 'E':
        return steps_argument(world, call, value);
    case 'P':
        return sample_clip_argument(world, call, value);
    }
    const char *shape = record_type(type);
    if (shape != NULL) {
        uint32_t *out = stage(call, (uint32_t)strlen(shape));
        return out != NULL && record(world, value, shape, out);
    }
    uint32_t raw;
    return scalar(world, type, value, &raw) && word(call, raw);
}

static bool prepare_arguments(LispWorld *world, const DeviceSignature *signature,
                              LispValue args, DeviceCall *call)
{
    for (const char *type = signature->input; *type != 0; type++) {
        if (*type == '0' || *type == '1') {
            if (!word(call, (uint32_t)(*type - '0'))) {
                return false;
            }
            continue;
        }
        LispValue value;
        if (!lisp_take(world, &args, &value)) {
            lisp_error(world, "program-error: incorrect device call arity");
            return false;
        }
        if (!argument(world, call, *type, value)) {
            lisp_error(world, "type-error: invalid device argument, slice, or handle");
            return false;
        }
    }
    if (args != LISP_NIL) {
        lisp_error(world, "program-error: incorrect device call arity");
        return false;
    }
    return true;
}

bool lisp_device_prepare(LispWorld *world, const DeviceSignature *signature,
                         LispValue args, DeviceCall *call)
{
    call->count = 0;
    call->used = 0;
    call->stream = (DeviceSlice){LISP_NIL, 0, 0};
    if (!prepare_arguments(world, signature, args, call)) {
        return false;
    }
    if (signature->retire != 0) {
        call->retire = call->words[0];
    }
    if (signature->action == DEVICE_DAMAGE) {
        return word(call, (uint32_t)&call->output[0]) && word(call, (uint32_t)&call->output[1]);
    }
    bool output_pointer = signature->action == DEVICE_CALL || signature->action == DEVICE_POLL;
#if __CONS32_PROFILE__
    output_pointer = output_pointer || signature->action == DEVICE_SOUND_AWAIT;
#endif
    if (signature->output[0] != 0 && output_pointer) {
        return word(call, (uint32_t)call->output);
    }
    return true;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
