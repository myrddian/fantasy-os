/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

#include <string.h>

bool lisp_device_handle_type(char type, DeviceResource *kind)
{
    switch (type) {
    case 'm': *kind = DEVICE_BITMAP; return true;
    case 'a': *kind = DEVICE_SAMPLE; return true;
    case 'c': *kind = DEVICE_CHANNEL; return true;
    case 'v': *kind = DEVICE_VOICE; return true;
    case 'e': *kind = DEVICE_EFFECT; return true;
    case 'k': *kind = DEVICE_SAMPLE_CLIP; return true;
    }
    return false;
}

static uint32_t *resource(LispDevices *devices, DeviceResource kind, uint32_t native)
{
    uint32_t mask = kind == DEVICE_BITMAP ? 31u : DEVICE_SLOTS - 1u;
    return &devices->resources[kind][native & mask];
}

DeviceLease *lisp_device_lease(LispWorld *world, DeviceDomain domain)
{
    if (world->devices == NULL) {
        return NULL;
    }
    return domain == DEVICE_GFX ? &world->devices->gfx : &world->devices->sound;
}

LispValue lisp_device_handle_box(LispWorld *world)
{
    return lisp_alloc(world, LISP_DEVICE_HANDLE, 2);
}

bool lisp_device_handle_read(LispWorld *world, char type, LispValue value, uint32_t *out)
{
    const LispValue *record = lisp_object(world, value, LISP_DEVICE_HANDLE);
    DeviceResource kind;
    if (world->devices == NULL || record == NULL || !lisp_device_handle_type(type, &kind) ||
        (uint32_t)kind != record[0] || record[1] == 0 ||
        *resource(world->devices, kind, record[1]) != record[1]) {
        return false;
    }
    *out = record[1];
    return true;
}

void lisp_device_handle_publish(LispWorld *world, char type, uint32_t native, LispValue box)
{
    DeviceResource kind;
    LispValue *record = lisp_object(world, box, LISP_DEVICE_HANDLE);
    if (record != NULL && lisp_device_handle_type(type, &kind)) {
        *resource(world->devices, kind, native) = native;
        record[0] = (uint32_t)kind;
        record[1] = native;
    }
}

void lisp_device_handle_retire(LispWorld *world, char type, uint32_t native)
{
    DeviceResource kind;
    if (lisp_device_handle_type(type, &kind)) {
        *resource(world->devices, kind, native) = 0;
    }
}

void lisp_device_release(LispWorld *world, DeviceDomain domain)
{
    lisp_device_lease(world, domain)->active = false;
    uint32_t first = domain == DEVICE_GFX ? DEVICE_BITMAP : DEVICE_SAMPLE;
    uint32_t end = domain == DEVICE_GFX ? DEVICE_SAMPLE : DEVICE_RESOURCE_COUNT;
    for (uint32_t i = first; i < end; i++) {
        memset(world->devices->resources[i], 0, sizeof(world->devices->resources[i]));
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
