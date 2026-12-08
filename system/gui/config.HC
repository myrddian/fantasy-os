/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// /SYS/BOOT.CFG's lines for the GUI (GUI plan G2): USER=, THEME= and BENCH= (bench.HC), read by
// the kernel's line rules.

#define GUI_CONFIG "/SYS/BOOT.CFG"
#define GUI_CONFIG_MAX 512
#define GUI_DEFAULT_USER "USER"
#define GUI_DEFAULT_THEME "WORK"
#define GUI_BENCH_MAX 12

static U8 gui_config[GUI_CONFIG_MAX + 1];

// The value of the first line of /SYS/BOOT.CFG that begins with key, by the kernel's line rules
// (spec/abi/kernel-v1.md#session): only the first 512 bytes, lines split at 0A, each losing 0D and
// spaces at its end. Copies it to out and returns true when it is 1 to max bytes with no / . or
// space in it; otherwise out is left alone.
static Bool ConfigValue(U8 *text, U8 *key, U8 *out, I32 max)
{
    I32 key_length = strlen(key);
    I32 length;
    U8 *end;
    U8 *value;

    while (*text) {
        end = strchr(text, '\n');
        length = end ? end - text : strlen(text);
        while (length > 0 && (text[length - 1] == '\r' || text[length - 1] == ' ')) {
            length--;
        }
        if (length >= key_length && strncmp(text, key, key_length) == 0) {
            value = text + key_length;
            length -= key_length;
            if (length < 1 || length > max || memchr(value, '/', length) ||
                memchr(value, '.', length) || memchr(value, ' ', length)) {
                return false;
            }
            memcpy(out, value, length);
            out[length] = 0;
            return true;
        }
        if (end == NULL) {
            break;
        }
        text = end + 1;
    }
    return false;
}

// Reads USER= and THEME= into user and theme, which keep their defaults when not given, and
// BENCH= (bench.HC) into bench, which is left empty when not given.
static U0 ConfigRead(U8 *user, U8 *theme, U8 *bench)
{
    I32 size = FileRead(GUI_CONFIG, gui_config, GUI_CONFIG_MAX);

    strcpy(user, GUI_DEFAULT_USER);
    strcpy(theme, GUI_DEFAULT_THEME);
    bench[0] = 0;
    if (size < 0) {
        return;
    }
    gui_config[size < GUI_CONFIG_MAX ? size : GUI_CONFIG_MAX] = 0;
    ConfigValue(gui_config, "USER=", user, GUI_NAME_MAX);
    ConfigValue(gui_config, "THEME=", theme, GUI_NAME_MAX - 4);
    ConfigValue(gui_config, "BENCH=", bench, GUI_BENCH_MAX);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
