/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"
#include "../fixed.h"

#include <string.h>

static LispValue exact_word(LispWorld *world, uint32_t value)
{
    LispValue result = lisp_alloc(world, LISP_BYTES, 2);
    LispValue *bytes = lisp_object(world, result, LISP_BYTES);
    if (bytes != NULL) {
        bytes[0] = 4;
        bytes[1] = value;
    }
    return result;
}

static LispValue scalar_result(LispWorld *world, char type, uint32_t value)
{
    if (type == 'f') {
        return lisp_fixed_box(world, value);
    }
    if (type == 'i') {
        int32_t signed_word = (int32_t)value;
        if (signed_word >= LISP_FIX_MIN && signed_word <= LISP_FIX_MAX) {
            return lisp_fixnum(signed_word);
        }
    } else if (value <= (uint32_t)LISP_FIX_MAX) {
        return lisp_fixnum((int32_t)value);
    }
    return exact_word(world, value);
}

static LispValue record_result(LispWorld *world, const char *types, const uint32_t *words)
{
    uint32_t count = (uint32_t)strlen(types);
    LispValue result = lisp_alloc(world, LISP_VECTOR, 1u + count);
    LispValue *record = lisp_object(world, result, LISP_VECTOR);
    if (record == NULL) {
        return LISP_NIL;
    }
    record[0] = count;
    uint32_t mark = lisp_root_mark(world);
    if (!lisp_root_push(world, &result, 1)) {
        return LISP_NIL;
    }
    for (uint32_t i = 0; i < count && world->error == NULL; i++) {
        lisp_store(world, &record[i + 1u], scalar_result(world, types[i], words[i]));
    }
    lisp_root_restore(world, mark);
    return world->error == NULL ? result : LISP_NIL;
}

LispValue lisp_device_result(LispWorld *world, const DeviceSignature *signature,
                            const DeviceCall *call, LispValue box)
{
    const char *types = signature->output;
    if (types[0] == 0) {
        return LISP_TRUE;
    }
    if (box != LISP_NIL) {
        lisp_device_handle_publish(world, types[0], call->output[0], box);
        return box;
    }
    if (types[1] == 0) {
        return scalar_result(world, types[0], call->output[0]);
    }
    return record_result(world, types, call->output);
}

LispValue lisp_device_damage_result(LispWorld *world, const DeviceCall *call)
{
    if (call->output[0] > call->write.count / 16u) {
        return lisp_error(world, "device-error: invalid native output extent");
    }
    uint32_t bytes = call->output[0] * 16u;
    uint8_t *target = (uint8_t *)lisp_device_slice(world, &call->write, 0, bytes);
    if (target == NULL) {
        return lisp_error(world, "type-error: invalid device output slice");
    }
    LispValue result = record_result(world, "uu", call->output);
    if (world->error == NULL) {
        memcpy(target, call->scratch, bytes);
    }
    return result;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
