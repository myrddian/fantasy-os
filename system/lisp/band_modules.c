/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "band.h"

#include <kernel.h>
#include <stdlib.h>
#include <string.h>

bool band_read_modules(BandLoad *load, ModuleReader *in)
{
    for (uint32_t i = 0; i < load->module_count; i++) {
        BandModule *module = &load->modules[i];
        uint32_t id;
        if (!module_get(in, &id) || id != i + 1u || !module_get(in, &module->size) ||
            module->size > MODULE_SIZE_LIMIT ||
            !module_chunk(in, &module->bytes, module->size)) {
            return false;
        }
        ModuleBuffer image = {(uint8_t *)module->bytes, module->size, module->size};
        if (!module_view(&image, &module->view) || !module_code_check(&module->view) ||
            !module_literals_check(&module->view)) {
            return false;
        }
        module->constants = LISP_NIL;
        module->templates = LISP_NIL;
    }
    return in->offset == in->size;
}

static bool load_native(BandLoad *load, BandModule *module)
{
    const LispValue *constants = lisp_object(load->world, module->constants, LISP_VECTOR);
    if (constants == NULL) {
        return false;
    }
    LispModule *native = calloc(1, sizeof(*native));
    if (native == NULL) {
        return false;
    }
    module->native = native;
    native->bytes = malloc(module->size);
    native->length = module->size;
    native->anonymous = LISP_NIL;
    if (native->bytes == NULL || !module_code_load(&module->view, constants + 1, native)) {
        return false;
    }
    memcpy(native->bytes, module->bytes, module->size);
    return true;
}

bool band_relocate(BandLoad *load)
{
    for (uint32_t i = 0; i < load->module_count; i++) {
        if (!load_native(load, &load->modules[i])) {
            return false;
        }
    }
    for (uint32_t i = 0; i < load->object_count; i++) {
        if (load->records[i].kind == LISP_NATIVE_CODE) {
            LispValue *code = lisp_object(load->world, load->values[i], LISP_NATIVE_CODE);
            LispModule *native = load->modules[code[LISP_CODE_MODULE] - 1u].native;
            code[LISP_CODE_MODULE] = (uint32_t)native;
            native->live_descriptors++;
        }
    }
    return true;
}

void band_discard_modules(BandLoad *load)
{
    if (load->modules == NULL) {
        return;
    }
    for (uint32_t i = 0; i < load->module_count; i++) {
        LispModule *module = load->modules[i].native;
        if (module != NULL) {
            if (module->code != 0) {
                PagesGive(module->code);
            }
            free(module->bytes);
            free(module);
        }
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
