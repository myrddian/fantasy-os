#include "editor.h"
#include "editor-view.h"
#include "lisp.h"
#include "music.h"
#include <kernel.h>
#include <string.h>

enum Key {
    A = 4,
    ESC = 41,
    TAB = 43,
    F2 = 59,
    F5 = 62,
    HOME = 74,
    DEL = 76,
    END = 77,
    RIGHT = 79,
    LEFT_KEY,
    DOWN,
    UP,
    CTRL_L = 224,
    CTRL_R = 228
};

static EditorBuffer edit;
static int preferred;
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
    preferred = -1;
    edit.selected = false;
    edit.full = false;
    ctrl = 0;
    rm_editor_view_reset();
}

const char *rm_editor_text(void)
{
    return edit.text;
}

static int next_char(int pos)
{
    if (pos < edit.length) {
        pos++;
        while (pos < edit.length && ((uint8_t)edit.text[pos] & 0xc0u) == 0x80u) {
            pos++;
        }
    }
    return pos;
}

static int prev_char(int pos)
{
    if (pos > 0) {
        pos--;
        while (pos > 0 && ((uint8_t)edit.text[pos] & 0xc0u) == 0x80u) {
            pos--;
        }
    }
    return pos;
}

static int start_of_line(int pos)
{
    while (pos > 0 && edit.text[pos - 1] != '\n') {
        pos--;
    }
    return pos;
}

static int end_of_line(int pos)
{
    while (pos < edit.length && edit.text[pos] != '\n') {
        pos++;
    }
    return pos;
}

static int column(int start, int end)
{
    int col = 0;
    for (int p = start; p < end; p = next_char(p)) {
        col++;
    }
    return col;
}

static int at_column(int start, int col)
{
    while (col > 0 && start < edit.length && edit.text[start] != '\n') {
        start = next_char(start);
        col--;
    }
    return start;
}

static void move_to(int key)
{
    int start = start_of_line(edit.cursor);
    if (key == UP || key == DOWN) {
        if (preferred < 0) {
            preferred = column(start, edit.cursor);
        }
        int end = end_of_line(edit.cursor);
        if (key == UP && start > 0) {
            edit.cursor = at_column(start_of_line(start - 1), preferred);
        } else if (key == DOWN && end < edit.length) {
            edit.cursor = at_column(end + 1, preferred);
        }
    } else {
        preferred = -1;
        if (key == HOME || key == END) {
            edit.cursor = key == HOME ? start : end_of_line(edit.cursor);
        } else if (key == LEFT_KEY || key == RIGHT) {
            if (edit.selected) {
                edit.cursor = key == LEFT_KEY ? 0 : edit.length;
            } else {
                edit.cursor = key == LEFT_KEY ? prev_char(edit.cursor) : next_char(edit.cursor);
            }
        }
    }
    edit.selected = false;
}

static void replace(int begin, int end, const char *bytes, int count)
{
    if (edit.selected) {
        begin = 0;
        end = edit.length;
    }
    edit.full = edit.length - (end - begin) + count >= RM_SOURCE_BYTES;
    if (edit.full) {
        return;
    }
    memmove(edit.text + begin + count, edit.text + end, (uint32_t)(edit.length - end + 1));
    memcpy(edit.text + begin, bytes, (uint32_t)count);
    edit.length += count - (end - begin);
    edit.cursor = begin + count;
    edit.selected = false;
    preferred = -1;
}

static int input(uint32_t event)
{
    if (event >> 24 == 1) {
        int key = (int)(event & 0xffffu);
        bool pressed = (event & 0x10000u) != 0;
        if (key == CTRL_L || key == CTRL_R) {
            uint32_t bit = key == CTRL_L ? 1u : 2u;
            ctrl = pressed ? ctrl | bit : ctrl & ~bit;
        } else if (pressed) {
            if (key == ESC || key == F2 || key == F5) {
                return key == ESC ? RM_EDIT_CANCEL : key == F2 ? RM_EDIT_APPLY : RM_EDIT_RUN;
            }
            if (key == A && ctrl) {
                edit.selected = true;
            } else if (key == TAB) {
                replace(edit.cursor, edit.cursor, "  ", 2);
            } else if (key == DEL) {
                replace(edit.cursor, next_char(edit.cursor), "", 0);
            } else if (key == HOME || key == END || (key >= RIGHT && key <= UP)) {
                move_to(key);
            }
        }
    } else if (event >> 24 == 7) {
        uint32_t ch = event & 0x1fffffu;
        if (ch == 27 || ch == 3) {
            return RM_EDIT_CANCEL;
        }
        if (ch == 1) {
            edit.selected = true;
        } else if (ch == 8 || ch == 127) {
            replace(prev_char(edit.cursor), edit.cursor, "", 0);
        } else if (ch == 9) {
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

int rm_editor_edit(const char *message)
{
    for (;;) {
        if (!rm_editor_draw(&edit, message)) {
            return RM_EDIT_CANCEL;
        }
        do {
            while (!EventAvail()) {
                rm_audio_service();
                WaitFrame();
            }
            rm_audio_service();
            int32_t event = GetEvent();
            if (event < 0) {
                return RM_EDIT_CANCEL;
            }
            int result = input((uint32_t)event);
            if (result >= 0) {
                return result;
            }
        } while (EventAvail());
    }
}
