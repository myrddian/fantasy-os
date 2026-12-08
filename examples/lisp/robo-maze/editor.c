/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "editor.h"
#include "board-ui.h"
#include "button.h"
#include "editor-tools.h"
#include "editor-view.h"
#include "field-guide.h"
#include "lisp.h"
#include "manual.h"
#include "music.h"
#include <kernel.h>
#include <string.h>

enum Key { A = 4, V = 25, TAB = 43, F1 = 58, DEL = 76, CTRL_L = 224, CTRL_R = 228 };

static EditorBuffer edit;
static int pointer_x, pointer_y;
static uint32_t ctrl;

void rm_editor_begin(const char *source)
{
    edit.length = (int)strlen(source);
    if (edit.length >= RM_SOURCE_BYTES) {
        edit.length = RM_SOURCE_BYTES - 1;
        while (((uint8_t)source[edit.length] & 0xc0u) == 0x80u) {
            edit.length--;
        }
    }
    memcpy(edit.text, source, (uint32_t)edit.length);
    edit.text[edit.length] = 0;
    edit.cursor = 0;
    edit.preferred_column = -1;
    edit.selected = false;
    edit.full = false;
    ctrl = 0;
    pointer_x = -1;
    ConPointer(1, 1);
    rm_guide_begin();
    rm_board_keys(true);
    rm_editor_view_reset();
}

const char *rm_editor_text(void)
{
    return edit.text;
}

static void replace(int begin, int end, const char *bytes, int count)
{
    rm_guide_leave();
    if (edit.selected) {
        begin = 0;
        end = edit.length;
    }
    edit.full = edit.length - (end - begin) + count >= RM_SOURCE_BYTES;
    if (edit.full || (begin == end && count == 0)) {
        return;
    }
    if (edit.diagnostic) {
        edit.diagnostic = false;
        edit.error_line = 0;
        rm_notice("Press F2 to check your changes.");
    }
    memmove(edit.text + begin + count, edit.text + end, (uint32_t)(edit.length - end + 1));
    memcpy(edit.text + begin, bytes, (uint32_t)count);
    edit.length += count - (end - begin);
    edit.cursor = begin + count;
    edit.selected = false;
    edit.preferred_column = -1;
}

static int open_manual(void)
{
    rm_button_release();
    bool ok = rm_manual_show(true);
    rm_editor_view_invalidate();
    rm_guide_invalidate();
    ctrl = 0;
    pointer_x = -1;
    return ok ? -1 : RM_EDIT_CANCEL;
}

static void paste_example(void)
{
    const char *source = rm_manual_clipboard();
    if (source) {
        replace(edit.cursor, edit.cursor, source, (int)strlen(source));
    } else {
        rm_notice("Open the F4 manual and copy an example robot first.");
    }
}

static int use_tool(enum EditorTool tool)
{
    rm_tool_press(tool);
    switch (tool) {
    case TOOL_PAUSE:
        return RM_EDIT_APPLY;
    case TOOL_RUN:
        return RM_EDIT_RUN;
    case TOOL_CANCEL:
        return RM_EDIT_CANCEL;
    case TOOL_MANUAL:
        return open_manual();
    case TOOL_PASTE:
        paste_example();
        break;
    default:
        break;
    }
    return -1;
}

static int click_editor(void)
{
    enum EditorTool tool = rm_tool_at(pointer_x / 8, pointer_y / 16);
    if (tool == TOOL_PASTE && !rm_manual_clipboard()) {
        return -1;
    }
    if (tool != TOOL_NONE) {
        return use_tool(tool);
    }
    rm_editor_click(&edit, pointer_x, pointer_y);
    rm_guide_click(pointer_x, pointer_y);
    edit.preferred_column = -1;
    return -1;
}

static int raw_key(uint32_t event)
{
    int key = (int)(event & 0xffffu);
    bool pressed = (event & 0x10000u) != 0;
    if (key == CTRL_L || key == CTRL_R) {
        uint32_t bit = key == CTRL_L ? 1u : 2u;
        ctrl = pressed ? ctrl | bit : ctrl & ~bit;
    } else if (pressed) {
        enum EditorTool tool = rm_tool_key(key);
        if (tool != TOOL_NONE) {
            return use_tool(tool);
        }
        if (key == F1) {
            rm_guide_next_topic();
        } else if (rm_guide_arrow(key)) {
            return -1;
        } else if (key == A && ctrl) {
            rm_guide_leave();
            edit.selected = true;
        } else if (key == V && ctrl) {
            return use_tool(TOOL_PASTE);
        } else if (key == TAB && !rm_guide_leave()) {
            replace(edit.cursor, edit.cursor, "  ", 2);
        } else if (key == DEL) {
            replace(edit.cursor, rm_next_char(&edit, edit.cursor), "", 0);
        } else if (key == RM_HOME || key == RM_END || (key >= RM_RIGHT && key <= RM_UP)) {
            rm_guide_leave();
            rm_move_cursor(&edit, key);
        }
    }
    return -1;
}

static int input(uint32_t event)
{
    if (event >> 24 == 1) {
        return raw_key(event);
    }
    if (event == 0x03010001u && pointer_x >= 0) {
        return click_editor();
    }
    if (event >> 24 == 7) {
        uint32_t ch = event & 0x1fffffu;
        if (ch == 27 || ch == 3) {
            return RM_EDIT_CANCEL;
        }
        if (ch == 1) {
            rm_guide_leave();
            edit.selected = true;
        } else if (ch == 22 && !ctrl) {
            return use_tool(TOOL_PASTE);
        } else if (ch == 8 || ch == 127) {
            replace(rm_prev_char(&edit, edit.cursor), edit.cursor, "", 0);
        } else if (ch == 9 && !rm_guide_leave()) {
            replace(edit.cursor, edit.cursor, "  ", 2);
        } else if (ch == '\n' || ch == '\r') {
            replace(edit.cursor, edit.cursor, "\n", 1);
        } else if (ch >= 32 && !ctrl) {
            char bytes[4];
            int n = (int)lisp_utf8_encode(ch, bytes);
            if (n) {
                replace(edit.cursor, edit.cursor, bytes, n);
            }
        }
    }
    return -1;
}

void rm_editor_hide(void)
{
    rm_button_release();
    ConPointer(1, 0);
    rm_panel_hide();
    rm_guide_hide();
    rm_board_keys(false);
}

int rm_editor_edit(const char *message, int fault)
{
    edit.diagnostic = message && *message;
    if (edit.diagnostic) {
        rm_guide_leave();
    }
    edit.error_line = 0;
    if (edit.diagnostic && fault >= 0 && fault <= edit.length) {
        edit.error_line = 1;
        for (int i = 0; i < fault; i++) {
            if (edit.text[i] == '\n') {
                edit.error_line++;
            }
        }
        edit.cursor = fault;
        edit.selected = false;
        edit.preferred_column = -1;
    }
    for (;;) {
        if (!rm_editor_draw(&edit, edit.diagnostic ? message : NULL)) {
            return RM_EDIT_CANCEL;
        }
        bool redraw = false;
        do {
            while (!EventAvail()) {
                rm_audio_service();
                rm_button_tick();
                if (!rm_guide_tick()) {
                    return RM_EDIT_CANCEL;
                }
                WaitFrame();
            }
            rm_audio_service();
            int32_t event = GetEvent();
            if (event < 0) {
                return RM_EDIT_CANCEL;
            }
            if ((uint32_t)event >> 24 == 2) {
                pointer_x = event & 1023;
                pointer_y = (event >> 10) & 1023;
                continue;
            }
            redraw = true;
            int result = input((uint32_t)event);
            if (result >= 0) {
                return result;
            }
        } while (!redraw || EventAvail());
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
