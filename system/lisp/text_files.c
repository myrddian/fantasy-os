/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "lisp.h"

#include <kernel.h>
#include <stdlib.h>

/* A successful read fits in one ordinary Lisp string. */
#define TEXT_FILE_BYTES 32768u

static LispValue read_text(LispWorld *world, const char *path)
{
    KFileStat file;
    int32_t status = FileStat(path, &file);
    if (status < 0) {
        return lisp_fixnum(status);
    }
    if (file.is_dir || file.size > TEXT_FILE_BYTES) {
        return lisp_fixnum(KERR_INVALID);
    }
    char *bytes = malloc(file.size + 1u);
    if (bytes == NULL) {
        return lisp_error(world, "storage-condition: file read buffer");
    }
    status = FileRead(path, (uint8_t *)bytes, file.size);
    LispValue value;
    if (status != (int32_t)file.size) {
        value = lisp_fixnum(status < 0 ? status : KERR_BUSY);
    } else {
        uint32_t offset = 0, scalar;
        while (offset < file.size) {
            uint32_t used = lisp_utf8_decode(bytes + offset, file.size - offset, &scalar);
            if (used == 0) {
                break;
            }
            offset += used;
        }
        value =
            offset == file.size ? lisp_string(world, bytes, file.size) : lisp_fixnum(KERR_INVALID);
    }
    free(bytes);
    return value;
}

static LispValue write_text(LispWorld *world, const char *path, const LispValue *str)
{
    if (str[0] > TEXT_FILE_BYTES) {
        return lisp_fixnum(KERR_INVALID);
    }
    char *bytes = malloc(4u * str[0] + 1u);
    if (bytes == NULL) {
        return lisp_error(world, "storage-condition: file write buffer");
    }
    uint32_t used = 0;
    for (uint32_t i = 0; i < str[0]; i++) {
        used += lisp_utf8_encode(str[i + 1u], bytes + used);
    }
    int32_t result =
        used <= TEXT_FILE_BYTES ? FileWrite(path, (uint8_t *)bytes, used) : KERR_INVALID;
    free(bytes);
    return lisp_fixnum(result);
}

LispValue lisp_text_file(LispWorld *world, const char *name, LispValue args)
{
    LispValue path, text = LISP_NIL;
    bool write = name[0] == 'W';
    if (!lisp_take(world, &args, &path) || (write && !lisp_take(world, &args, &text)) ||
        args != LISP_NIL) {
        return lisp_error(world, "program-error: incorrect text file arity");
    }
    const LispValue *str = lisp_object(world, path, LISP_STRING);
    const LispValue *body = lisp_object(world, text, LISP_STRING);
    if (str == NULL || (write && body == NULL)) {
        return lisp_error(world, "type-error: text file arguments must be strings");
    }
    char filename[256];
    uint32_t used;
    if (!lisp_utf8_string(str, filename, sizeof(filename) - 1u, &used) || used == 0) {
        return lisp_fixnum(KERR_INVALID);
    }
    filename[used] = 0;
    return write ? write_text(world, filename, body) : read_text(world, filename);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
