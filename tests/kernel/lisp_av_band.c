/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "lispband_module.h"

#include <cons32.h>
#include <module.h>
#include <stdlib.h>

#define COUNT(array) (sizeof(array) / sizeof((array)[0]))
#define CAPTURE_LITERALS 40u
#define CAPTURE_SLOTS 8u

/* These are the colors and first box from AVDEMO.LSP. The band contains only
 * native code and literals. On warm boot it acquires fresh device sessions and
 * starts the same MOD used by the interactive demo. */
static const char *const capture_calls[] = {
    "(DEVICE-CALL :GFX-OPEN 2 1)",
    "(DEVICE-CALL :GFX-PALETTE-SET 20 1583590)",
    "(DEVICE-CALL :GFX-FILL 24 176 176 64 20)",
    "(DEVICE-CALL :GFX-PRESENT)",
    "(DEVICE-CALL :SND-INIT)",
    "(DEVICE-CALL :SND-MASTER 160 160)",
    "(DEVICE-CALL :SND-MOD-LOAD \"/MUSIC/TEST.MOD\")",
    "(DEVICE-CALL :SND-MOD-PLAY)",
    "(DEVICE-CALL :SND-UPDATE)",
};

static LispWorld world;

typedef struct CaptureCode {
    ModuleBuffer code, entries, relocations;
    LispValue literals[CAPTURE_LITERALS];
    uint32_t literal_count;
} CaptureCode;

static bool put_words(ModuleBuffer *out, const uint32_t *words, uint32_t count)
{
    for (uint32_t i = 0; i < count; i++) {
        if (!module_put(out, words[i])) {
            return false;
        }
    }
    return true;
}

static bool begin_entry(CaptureCode *capture)
{
    const uint8_t prologue[] = {
        MODULE_ENTER, 3, /* Frame size in words. */
        MODULE_STL, 2, MODULE_STL, 1, MODULE_STL, 0, /* Slots -12, -8, -4. */
    };
    return module_put(&capture->entries, capture->code.size) &&
           module_bytes(&capture->code, prologue, sizeof prologue);
}

static bool relocate(CaptureCode *capture, uint32_t kind, uint32_t target)
{
    const uint32_t reloc[] = {capture->code.size + MODULE_SLOT, kind, target};
    const uint8_t literal[] = {MODULE_PREFIX, MODULE_LIT, 0, 0, 0, 0};
    return put_words(&capture->relocations, reloc, COUNT(reloc)) &&
           module_bytes(&capture->code, literal, sizeof literal);
}

static bool put_slot(CaptureCode *capture, uint32_t slot, LispValue value)
{
    if (capture->literal_count >= CAPTURE_LITERALS || slot >= CAPTURE_SLOTS) {
        return false;
    }
    const uint8_t args[] = {MODULE_LDL, 0, MODULE_LDL, 2, MODULE_LIT, (uint8_t)slot};
    const uint8_t call[] = {MODULE_CALLI, 0};
    uint32_t index = capture->literal_count++;
    lisp_store(&world, &capture->literals[index], value);
    return module_bytes(&capture->code, args, sizeof args) &&
           relocate(capture, MODULE_LITERAL, index) && relocate(capture, MODULE_BRIDGE, 1) &&
           module_bytes(&capture->code, call, sizeof call);
}

static bool end_entry(CaptureCode *capture, uint32_t bridge)
{
    const uint8_t return_code[] = {MODULE_CALLI, 0, MODULE_LEAVE, 0, MODULE_RET, 0};
    return relocate(capture, MODULE_BRIDGE, bridge) &&
           module_bytes(&capture->code, return_code, sizeof return_code);
}

static bool emit_call(CaptureCode *capture, const char *text, uint32_t resume)
{
    LispValue form;
    if (!begin_entry(capture) || !lisp_read(&world, text, &form)) {
        return false;
    }
    LispValue value;
    uint32_t count = 0;
    while (lisp_take(&world, &form, &value)) {
        if (!put_slot(capture, count++, value)) {
            return false;
        }
    }
    if (form != LISP_NIL || count == 0) {
        return false;
    }
    const uint8_t args[] = {
        MODULE_LDL, 0, MODULE_LDL, 1, MODULE_LDL, 2, MODULE_LIT, 0,
        MODULE_LIT, 1, MODULE_LIT, (uint8_t)(count - 1u), MODULE_LIT, 0,
        MODULE_LIT, (uint8_t)resume,
    };
    return module_bytes(&capture->code, args, sizeof args) && end_entry(capture, 3);
}

static bool write_module(CaptureCode *capture, ModuleBuffer *image)
{
    for (uint32_t i = 0; i < COUNT(capture_calls); i++) {
        if (!emit_call(capture, capture_calls[i], i + 1u)) {
            return false;
        }
    }
    const uint8_t ret[] = {MODULE_LDL, 0, MODULE_LDL, 2, MODULE_LIT, 0};
    if (!begin_entry(capture) || !module_bytes(&capture->code, ret, sizeof ret) ||
        !end_entry(capture, 4)) {
        return false;
    }
    const uint32_t header[] = {
        MODULE_MAGIC, MODULE_VERSION, MODULE_ISA, capture->code.size, capture->entries.size / 4u,
        capture->relocations.size / 12u, capture->literal_count + 1u, 0
    };
    const uint8_t padding[MODULE_SLOT] = {0};
    if (!put_words(image, header, COUNT(header)) ||
        !module_bytes(image, capture->code.bytes, capture->code.size) ||
        !module_bytes(image, padding, (0u - capture->code.size) & 3u) ||
        !module_bytes(image, capture->entries.bytes, capture->entries.size) ||
        !module_bytes(image, capture->relocations.bytes, capture->relocations.size)) {
        return false;
    }
    const char *definition = "((AV-CAPTURE 0 10 0 8))";
    LispValue declarations;
    uint32_t payload = image->size;
    if (!lisp_read(&world, definition, &declarations) ||
        !module_literals_write(&world, image, capture->literals, capture->literal_count,
                               declarations)) {
        return false;
    }
    module_patch(image, MODULE_PAYLOAD * 4u, image->size - payload);
    return true;
}

static bool install_capture(void)
{
    CaptureCode capture = {0};
    ModuleBuffer image = {0};
    uint32_t mark = lisp_root_mark(&world);
    bool ok = lisp_root_push(&world, capture.literals, CAPTURE_LITERALS) &&
              write_module(&capture, &image) && lisp_module_install(&world, &image) != NULL;
    lisp_root_restore(&world, mark);
    free(capture.code.bytes);
    free(capture.entries.bytes);
    free(capture.relocations.bytes);
    free(image.bytes);
    return ok;
}

int main(void)
{
    /* Real compilation is covered by the bridge's single-function test. This
     * stub keeps a portable capture fixture independent of a cold build. */
    if (!lisp_init(&world) || !install_capture() ||
        lispband_install(&world, "((%cc-compile 0 1 1 2))", 0, 1, BAND_FIXTURE_STUB) == NULL ||
        !lisp_band_save(&world, "AV-CAPTURE")) {
        Print("AV capture could not save its entry: %s\n", world.error);
        return 1;
    }
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
