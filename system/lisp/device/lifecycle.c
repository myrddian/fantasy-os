/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

void lisp_device_process_done(LispWorld *world, const LispProcess *process)
{
    LispDevices *devices = world->devices;
    /* Process zero is the REPL and has one identity across separate top-level forms. */
    if (devices == NULL || process->id == 0) {
        return;
    }
    if (devices->sound.active && devices->sound.owner == process->id) {
        snd_shutdown();
        lisp_device_release(world, DEVICE_SND);
    }
    if (devices->gfx.active && devices->gfx.owner == process->id) {
        devices->close_gfx = true;
    }
}

bool lisp_device_pending(const LispWorld *world)
{
    return world->devices != NULL && (world->devices->cancel_gfx || world->devices->close_gfx);
}

bool lisp_device_saveable(const LispWorld *world)
{
    const LispDevices *devices = world->devices;
    return devices == NULL || (!devices->gfx.active && !devices->sound.active &&
                               !lisp_device_pending(world));
}

void lisp_device_service(LispWorld *world)
{
    LispDevices *devices = world->devices;
    if (!lisp_device_pending(world)) {
        return;
    }
    if (devices->cancel_gfx) {
        if (gfx_cancel() == CONS32_DEVICE_PENDING &&
            gfx_step(NULL, 0, NULL) == CONS32_DEVICE_PENDING) {
            return;
        }
        devices->cancel_gfx = false;
    }
    if (devices->close_gfx) {
        if (!devices->closing_gfx) {
            Cons32DeviceStatus status = gfx_close_begin();
            devices->closing_gfx = status == CONS32_DEVICE_PENDING || status == CONS32_DEVICE_BUSY;
        }
        if (devices->closing_gfx && gfx_step(NULL, 0, NULL) == CONS32_DEVICE_PENDING) {
            return;
        }
        devices->close_gfx = false;
        devices->closing_gfx = false;
        lisp_device_release(world, DEVICE_GFX);
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
