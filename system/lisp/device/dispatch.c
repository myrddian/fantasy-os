/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"
#include "../condition.h"

#include <kernel.h>
#include <stdlib.h>
#include <string.h>

enum DevicePhase { DEVICE_READY, DEVICE_PROGRESS };

static bool keyword(LispWorld *world, LispValue key, const char *name)
{
    const LispValue *symbol = lisp_object(world, key, LISP_SYMBOL);
    if (symbol == NULL || symbol[LISP_SYM_PACKAGE] != LISP_KEYWORD_PACKAGE) {
        return false;
    }
    const LispValue *text = lisp_object(world, symbol[LISP_SYM_NAME], LISP_STRING);
    uint32_t count = (uint32_t)strlen(name);
    if (text == NULL || text[0] != count) {
        return false;
    }
    for (uint32_t i = 0; i < count; i++) {
        if (text[i + 1u] != (uint8_t)name[i]) {
            return false;
        }
    }
    return true;
}

static const DeviceSignature *find_signature(LispWorld *world, LispValue key)
{
    const DeviceSignature *tables[] = {lisp_device_gfx, lisp_device_sound};
    for (uint32_t table = 0; table < sizeof(tables) / sizeof(tables[0]); table++) {
        for (const DeviceSignature *row = tables[table]; row->name != NULL; row++) {
            if (keyword(world, key, row->name)) {
                return row;
            }
        }
    }
    return NULL;
}

static const DeviceSignature *frame_signature(const LispFrame *frame)
{
    return (const DeviceSignature *)frame->mode;
}

static bool opening(DeviceAction action)
{
    return action == DEVICE_OPEN || action == DEVICE_GFX_OPEN;
}

static bool closing(DeviceAction action)
{
    return action == DEVICE_CLOSE || action == DEVICE_GFX_CLOSE;
}

static bool allowed(LispWorld *world, LispProcess *process, const DeviceSignature *signature)
{
    if (signature->domain == DEVICE_PURE) {
        return true;
    }
#ifdef LISP_APPLICATION_SOUND_BUSY
    if (signature->domain == DEVICE_SND && LISP_APPLICATION_SOUND_BUSY()) {
        return false;
    }
#endif
    if (opening(signature->action) && world->devices == NULL) {
        world->devices = calloc(1, sizeof(*world->devices));
        if (world->devices == NULL) {
            lisp_error(world, "storage-condition: cannot allocate device lease table");
            return false;
        }
    }
    DeviceLease *lease = lisp_device_lease(world, signature->domain);
    if (opening(signature->action)) {
        return !lease->active;
    }
    return lease != NULL && lease->active && lease->owner == process->id &&
           (signature->domain != DEVICE_GFX || !world->devices->close_gfx);
}

void lisp_device_park(LispProcess *process, bool hardware_wait)
{
    process->yield = true;
    if (hardware_wait) {
#if __CONS32_PROFILE__
        lisp_device_wait_hardware(process);
#else
        process->wake = TimeMs() + 1u;
        process->state = LISP_WAIT_TIME;
#endif
    }
}

static bool continued(DeviceAction action)
{
    return action == DEVICE_GFX_JOB || action == DEVICE_GFX_OPEN || action == DEVICE_GFX_CLOSE ||
           action == DEVICE_GFX_FENCE || action == DEVICE_MOD_LOAD;
}

static void continue_call(LispWorld *world, LispProcess *process, LispFrame *frame,
                          const DeviceSignature *signature, const DeviceCall *call)
{
    frame->phase = DEVICE_PROGRESS;
    if (signature->action == DEVICE_GFX_FENCE) {
        frame->index = call->words[0];
    } else {
        lisp_store(world, &frame->slots[2], call->stream.buffer);
        frame->index = call->stream.start;
        frame->limit = call->stream.count;
    }
    lisp_device_park(process, false);
}

void lisp_device_enter(LispWorld *world, LispProcess *process, LispFrame *frame)
{
    LispValue args = frame->slots[1], name;
    if (world->root_count != 0) {
        lisp_error(world, "program-error: device call during exclusive source evaluation");
        return;
    }
    if (!lisp_take(world, &args, &name)) {
        lisp_error(world, "program-error: DEVICE-CALL requires an operation keyword");
        return;
    }
    const DeviceSignature *signature = find_signature(world, name);
    if (signature == NULL) {
        lisp_error(world, "program-error: unknown device operation keyword");
        return;
    }
    lisp_frame_begin(world, frame, FRAME_DEVICE_CALL, name, args);
    frame->mode = (uint32_t)signature;
}

static void claim(LispWorld *world, const DeviceSignature *signature, const LispProcess *process)
{
    DeviceLease *lease = lisp_device_lease(world, signature->domain);
    lease->active = true;
    lease->owner = process->id;
}

static void finish(LispWorld *world, LispProcess *process, LispFrame *frame,
                   const DeviceSignature *signature, const DeviceCall *call, LispValue box)
{
    frame->phase = DEVICE_READY;
    if (closing(signature->action)) {
        lisp_device_release(world, signature->domain);
    }
    if (signature->retire != 0) {
        lisp_device_handle_retire(world, signature->input[0], call->retire);
    }
    LispValue result = signature->action == DEVICE_DAMAGE ? lisp_device_damage_result(world, call)
                       : lisp_device_result(world, signature, call, box);
    lisp_return_frame(world, process, result);
}

static void start_call(LispWorld *world, LispProcess *process, LispFrame *frame,
                       const DeviceSignature *signature, DeviceCall *call)
{
    if (!allowed(world, process, signature)) {
        if (world->error == NULL) {
            lisp_device_status(world, process, frame, CONS32_DEVICE_BUSY);
        }
        return;
    }
    if (!lisp_device_prepare(world, signature, frame->slots[1], call)) {
        return;
    }
    DeviceResource kind;
    LispValue box = LISP_NIL;
    if (lisp_device_handle_type(signature->output[0], &kind)) {
        box = lisp_device_handle_box(world);
        if (world->error != NULL) {
            return;
        }
        lisp_store(world, &frame->slots[2], box);
    }
    int32_t status = lisp_device_invoke(signature->target, call->count, call->words);
#if __CONS32_PROFILE__
    if (signature->action == DEVICE_SOUND_AWAIT && status >= 0) {
        if (status == CONS32_DEVICE_PENDING) {
            lisp_return_frame(world, process, LISP_NIL);
        } else if (lisp_device_wait_sound(process, call->output[0], call->output[1])) {
            frame->index = call->output[0];
            frame->limit = call->output[1];
            frame->phase = DEVICE_PROGRESS;
        } else {
            lisp_return_frame(world, process, LISP_TRUE);
        }
        return;
    }
#endif
    if (signature->action == DEVICE_VALUE) {
        call->output[0] = (uint32_t)status;
        status = CONS32_DEVICE_OK;
    }
    if (status >= 0 && opening(signature->action)) {
        claim(world, signature, process);
    }
    if (status == CONS32_DEVICE_OK) {
        if (signature->action == DEVICE_MOD_LOAD) {
            continue_call(world, process, frame, signature, call);
        } else {
            finish(world, process, frame, signature, call, box);
        }
    } else if (status == CONS32_DEVICE_PENDING && continued(signature->action)) {
        continue_call(world, process, frame, signature, call);
    } else if (status == CONS32_DEVICE_PENDING && signature->action == DEVICE_POLL) {
        lisp_return_frame(world, process, LISP_NIL);
    } else {
        lisp_device_status(world, process, frame, status);
    }
}

static Cons32DeviceStatus gfx_advance(LispWorld *world, LispFrame *frame, uint32_t *result,
                                      uint32_t *wait)
{
    Cons32GfxProgress progress;
    Cons32DeviceStatus status = gfx_progress(&progress);
    if (status != CONS32_DEVICE_PENDING) {
        return status;
    }
    const uint8_t *data = NULL;
    if (progress.length != 0) {
        DeviceSlice slice = {frame->slots[2], frame->index, frame->limit};
        data = lisp_device_slice(world, &slice, progress.offset, progress.length);
        if (data == NULL) {
            world->devices->cancel_gfx = true;
            return CONS32_DEVICE_INVALID;
        }
    }
    status = gfx_step(data, progress.length, result);
    if (status == CONS32_DEVICE_PENDING && gfx_progress(&progress) == CONS32_DEVICE_PENDING) {
        *wait = progress.wait;
    }
    return status;
}

static void advance(LispWorld *world, LispProcess *process, LispFrame *frame,
                    const DeviceSignature *signature, DeviceCall *call)
{
    Cons32DeviceStatus status;
    uint32_t wait = CONS32_GFX_WAIT_NONE;
    if (signature->action == DEVICE_MOD_LOAD) {
        status = snd_mod_load_step(&call->output[0]);
    } else if (signature->action == DEVICE_GFX_FENCE) {
        status = gfx_scene_poll(frame->index);
        wait = CONS32_GFX_WAIT_RENDER;
    } else {
        status = gfx_advance(world, frame, &call->output[0], &wait);
    }
    if (status == CONS32_DEVICE_PENDING) {
        lisp_device_park(process, wait != CONS32_GFX_WAIT_NONE);
    } else if (status == CONS32_DEVICE_OK) {
        finish(world, process, frame, signature, call, LISP_NIL);
    } else {
        if (signature->action == DEVICE_GFX_OPEN) {
            lisp_device_release(world, DEVICE_GFX);
        }
        frame->phase = DEVICE_READY;
        lisp_device_status(world, process, frame, status);
    }
}

void lisp_device_step(LispWorld *world, LispProcess *process, LispFrame *frame)
{
    const DeviceSignature *signature = frame_signature(frame);
    DeviceCall call;
#if __CONS32_PROFILE__
    if (frame->phase == DEVICE_PROGRESS && signature->action == DEVICE_SOUND_AWAIT) {
        if (!lisp_device_wait_sound(process, frame->index, frame->limit)) {
            lisp_return_frame(world, process, LISP_TRUE);
        }
        return;
    }
#endif
    if (frame->phase == DEVICE_READY) {
        call.sample_clip = NULL;
        start_call(world, process, frame, signature, &call);
        if (call.sample_clip != NULL) {
            free(call.sample_clip);
        }
    } else {
        advance(world, process, frame, signature, &call);
    }
}

void lisp_device_frame_drop(LispWorld *world, LispFrame *frame)
{
    if (frame->kind != FRAME_DEVICE_CALL || frame->phase != DEVICE_PROGRESS) {
        return;
    }
    DeviceAction action = frame_signature(frame)->action;
    if (action == DEVICE_MOD_LOAD) {
        snd_mod_load_cancel();
    } else if (action == DEVICE_GFX_OPEN || action == DEVICE_GFX_CLOSE) {
        world->devices->close_gfx = true;
    } else if (action == DEVICE_GFX_JOB) {
        world->devices->cancel_gfx = true;
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
