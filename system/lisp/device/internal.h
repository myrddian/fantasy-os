/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_LISP_DEVICE_INTERNAL_H
#define CONS32_LISP_DEVICE_INTERNAL_H

#include "../device_bridge.h"

#include <cons32_device.h>
#include <cons32_gfx.h>
#include <cons32_snd.h>

#define DEVICE_WORDS 8u
#define DEVICE_STAGE_WORDS 192u
#define DEVICE_INPUT_LIMIT 512u
#define DEVICE_WRITE_LIMIT 256u
#define DEVICE_SLOTS 64u

typedef enum DeviceDomain { DEVICE_PURE, DEVICE_GFX, DEVICE_SND } DeviceDomain;
typedef enum DeviceAction {
    DEVICE_CALL, DEVICE_OPEN, DEVICE_CLOSE, DEVICE_GFX_JOB, DEVICE_GFX_OPEN,
    DEVICE_GFX_CLOSE, DEVICE_GFX_FENCE, DEVICE_MOD_LOAD, DEVICE_POLL, DEVICE_VALUE,
    DEVICE_DAMAGE
#if __CONS32_PROFILE__
    , DEVICE_SOUND_AWAIT
#endif
} DeviceAction;

typedef enum DeviceResource {
    DEVICE_BITMAP, DEVICE_SAMPLE, DEVICE_CHANNEL, DEVICE_VOICE, DEVICE_EFFECT,
    DEVICE_SAMPLE_CLIP, DEVICE_RESOURCE_COUNT
} DeviceResource;

typedef struct DeviceLease {
    uint32_t owner;
    bool active;
} DeviceLease;

struct LispDevices {
    DeviceLease gfx, sound;
    uint32_t resources[DEVICE_RESOURCE_COUNT][DEVICE_SLOTS];
    bool cancel_gfx, close_gfx, closing_gfx;
};

typedef struct DeviceSignature {
    const char *name;
    const void *target;
    DeviceDomain domain;
    DeviceAction action;
    const char *input, *output;
    bool retire;
} DeviceSignature;

typedef struct DeviceSlice {
    LispValue buffer;
    uint32_t start, count;
} DeviceSlice;

typedef struct DeviceCall {
    uint32_t words[DEVICE_WORDS], output[8], scratch[DEVICE_STAGE_WORDS];
    uint32_t count, used, retire;
    DeviceSlice stream, write;
    SndSampleClip *sample_clip;
} DeviceCall;

/* Tables contain only native word/pointer parameters and one native result. */
#define DEV_ROW(name, fn, domain, action, inputs, output) \
    {name, (const void *)(fn), domain, action, inputs, output, 0}
#define DEV_RETIRE(name, fn, domain, type) \
    {name, (const void *)(fn), domain, DEVICE_CALL, #type, "", true}

extern const DeviceSignature lisp_device_gfx[], lisp_device_sound[];

int32_t lisp_device_invoke(const void *, uint32_t, const uint32_t *);
bool lisp_device_prepare(LispWorld *, const DeviceSignature *, LispValue, DeviceCall *);
const uint8_t *lisp_device_slice(LispWorld *, const DeviceSlice *, uint32_t, uint32_t);
LispValue lisp_device_result(LispWorld *, const DeviceSignature *, const DeviceCall *, LispValue);
LispValue lisp_device_damage_result(LispWorld *, const DeviceCall *);
LispValue lisp_device_handle_box(LispWorld *);
bool lisp_device_handle_type(char, DeviceResource *);
bool lisp_device_handle_read(LispWorld *, char, LispValue, uint32_t *);
void lisp_device_handle_publish(LispWorld *, char, uint32_t, LispValue);
void lisp_device_handle_retire(LispWorld *, char, uint32_t);
DeviceLease *lisp_device_lease(LispWorld *, DeviceDomain);
void lisp_device_release(LispWorld *, DeviceDomain);
void lisp_device_park(LispProcess *, bool);
void lisp_device_status(LispWorld *, LispProcess *, LispFrame *, Cons32DeviceStatus);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
