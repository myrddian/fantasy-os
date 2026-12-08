/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"
#include "../condition.h"

#include <string.h>

static const char *message(Cons32DeviceStatus status)
{
    switch (status) {
    case CONS32_DEVICE_NO_SPACE: return "device-error: no space";
    case CONS32_DEVICE_INVALID: return "device-error: invalid argument or retired resource";
    case CONS32_DEVICE_IO: return "device-error: I/O failure";
    case CONS32_DEVICE_BUSY: return "device-error: device or logical lease is busy";
    case CONS32_DEVICE_CONFLICT: return "device-error: device state changed";
    case CONS32_DEVICE_REFUSED: return "device-error: device refused the access";
    case CONS32_DEVICE_FAULT_UNAVAILABLE: return "device-error: exact refusal is unavailable";
    case SND_MOD_SOURCE_CHANGED: return "device-error: MOD file changed";
    case SND_MOD_CORRUPT: return "device-error: invalid MOD file";
    }
    return "device-error: native operation failed";
}

void lisp_device_status(LispWorld *world, LispProcess *process, LispFrame *frame,
                        Cons32DeviceStatus status)
{
    (void)process;
    const char *report = message(status);
    LispValue kind = lisp_intern(world, "DEVICE-ERROR", 12);
    LispValue fields = lisp_alloc(world, LISP_VECTOR, 3);
    LispValue *values = lisp_object(world, fields, LISP_VECTOR);
    if (values == NULL) {
        return;
    }
    values[0] = 2;
    lisp_store(world, &values[1], frame->slots[0]);
    lisp_store(world, &values[2], lisp_fixnum(status));
    lisp_store(world, &frame->slots[3], fields);
    LispValue description = lisp_string(world, report, (uint32_t)strlen(report));
    if (world->error != NULL) {
        return;
    }
    LispValue condition = lisp_condition_new(world, kind, description, fields);
    if (world->error == NULL) {
        lisp_condition_begin(world, frame, condition, SIGNAL_ERROR, report);
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
