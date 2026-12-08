/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "editor-tools.h"
#include "board-ui.h"
#include "button.h"
#include "manual.h"

enum { INK = 32, TEXT = 35 };
enum Shortcut { ESC = 41, F2 = 59, F4 = 61, F5 = 62 };
static const struct {
    RmButton button;
    int key;
} tools[] = {
    {{7, 41, 18, "F2 Apply + pause"}, F2},
    {{26, 41, 16, "F5 Apply + run"}, F5},
    {{43, 41, 12, "Esc Cancel"}, ESC},
    {{56, 41, 12, "F4 Manual"}, F4},
    {{69, 41, 9, "Paste"}, -1},
};

enum EditorTool rm_tool_key(int key)
{
    for (int i = 0; i < TOOL_NONE; i++) {
        if (tools[i].key == key) {
            return i;
        }
    }
    return TOOL_NONE;
}

bool rm_tools_draw(void)
{
    if (!rm_glyph_row(7, 41, 72, TEXT, INK, true, "")) {
        return false;
    }
    for (int i = 0; i < TOOL_NONE; i++) {
        bool disabled = i == TOOL_PASTE && !rm_manual_clipboard();
        if (!rm_button_draw(&tools[i].button, disabled ? BUTTON_DISABLED : BUTTON_READY)) {
            return false;
        }
    }
    return true;
}

void rm_tool_press(enum EditorTool tool)
{
    if (tool != TOOL_PASTE || rm_manual_clipboard()) {
        rm_button_press(&tools[tool].button);
    }
}

enum EditorTool rm_tool_at(int col, int row)
{
    for (int i = 0; i < TOOL_NONE; i++) {
        if (rm_button_hit(&tools[i].button, col, row)) {
            return i;
        }
    }
    return TOOL_NONE;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
