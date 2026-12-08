/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "intro.h"
#include "band.h"
#include "heap.h"
#include "music.h"
#include "slots.h"
#include "title-art.h"

#include <cons32.h>
#include <cons32_gfx.h>
#include <kernel.h>
#include <stdarg.h>
#include <string.h>

enum Page { MAIN, NEW_SLOT, RESUME_SLOT, REPLACE };
enum Ink { INK = 32, PANEL, RULE, TYPE, MUTED, MINT, AMBER, CORAL, DEEP };
enum Key { KEY_UP = 256, KEY_DOWN };
enum Layout { COLUMN = 30, WIDTH = 68, FIRST_ROW = 27 };

typedef struct Intro {
    enum Page page;
    int selection;
    RmSlotInfo slots[RM_SLOT_COUNT];
    const char *message;
} Intro;

static char caption[WIDTH + 1];
static uint32_t length;

static void append(const char *text, int count)
{
    uint32_t n = (uint32_t)count;
    if (n > WIDTH - length) {
        n = WIDTH - length;
    }
    memcpy(caption + length, text, n);
    length += n;
    caption[length] = 0;
}

static const char *format(const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    length = 0;
    cons32_vformat(append, 32, fmt, args);
    va_end(args);
    return caption;
}

static bool row(int y, const char *text, int ink, int paper, bool center, char shortcut)
{
    uint32_t cells[WIDTH];
    uint32_t n = (uint32_t)strlen(text);
    uint32_t left = center ? (WIDTH - n) / 2u : 4u;
    for (uint32_t x = 0; x < WIDTH; x++) {
        int c = x >= left && x - left < n ? text[x - left] : ' ';
        if (shortcut && x == WIDTH - 5u) {
            c = shortcut;
        }
        cells[x] = gfx_glyph_cell(c, ink, paper, false);
    }
    return gfx_glyph_cells(COLUMN, y, cells, WIDTH) == CONS32_DEVICE_OK;
}

static const char *slot_label(const Intro *menu, int i)
{
    const RmSlotInfo *slot = &menu->slots[i];
    if (slot->described) {
        return format("SLOT %u     SEED %u   FLOOR %u   TICKS %u", i + 1, slot->seed, slot->floor,
                      slot->turns);
    }
    return format("SLOT %u     %s", i + 1, slot->occupied ? "SAVED RUN" : "EMPTY");
}

static bool draw(const Intro *menu)
{
    static const char *titles[] = {"MAIN MENU", "NEW GAME  /  SELECT SLOT",
                                   "RESUME  /  SELECT SLOT", "NEW GAME  /  OCCUPIED SLOT"};
    static const char *choices[] = {"NEW GAME", "RESUME", "QUIT"};
    if (!row(23, titles[menu->page], MINT, DEEP, true, 0)) {
        return false;
    }
    for (int i = 0; i < RM_SLOT_COUNT; i++) {
        bool main = menu->page == MAIN;
        const char *label = main ? choices[i] : slot_label(menu, i);
        bool selected = menu->selection == i;
        char shortcut = main ? "NRQ"[i] : (char)('1' + i);
        if (!row(FIRST_ROW + 3 * i, label, selected ? INK : TYPE, selected ? MINT : PANEL, false,
                 shortcut)) {
            return false;
        }
    }
    const char *hint = menu->page == MAIN ? "Up / Down   +   Enter"
                       : menu->page == REPLACE
                           ? "Y   Start new run        N / Esc   Back"
                           : "1 - 3   Select        Enter   Open        Esc   Back";
    return row(37, menu->message, AMBER, DEEP, true, 0) && row(39, hint, MUTED, DEEP, true, 0);
}

static void picker(Intro *menu, enum Page page)
{
    menu->page = page;
    menu->selection = 0;
    bool preferred = false;
    for (int i = 0; i < RM_SLOT_COUNT; i++) {
        rm_slot_info(i + 1, &menu->slots[i]);
        if (!preferred && menu->slots[i].occupied == (page == RESUME_SLOT)) {
            menu->selection = i;
            preferred = true;
        }
    }
    menu->message = page == NEW_SLOT ? "Choose where this run will save." : "Choose a saved run.";
}

static int read_key(void)
{
    /* Desktop Return arrives as a key followed by a character. Consume its character once. */
    for (;;) {
        rm_audio_service();
        rm_title_animate(TimeMs());
        if (!EventAvail()) {
            WaitFrame();
            continue;
        }
        uint32_t event = (uint32_t)GetEvent();
        if (event >> 24 == 7) {
            int c = (int)(event & 0x1fffffu);
            return c >= 'A' && c <= 'Z' ? c + 'a' - 'A' : c;
        }
        if ((event >> 16) == 0x101u) {
            switch (event & 0xffffu) {
            case 41:
                return 27;
            case 81:
                return KEY_DOWN;
            case 82:
                return KEY_UP;
            }
        }
    }
}

static bool try_resume(LispWorld *world, Intro *menu)
{
    if (!menu->slots[menu->selection].occupied) {
        menu->message = "This slot is empty.";
        return false;
    }
    LispValue entry;
    row(37, "Restoring pilot and factory...", AMBER, DEEP, true, 0);
    if (lisp_band_resume(world, LISP_PAIR_PAGES, &entry) == BAND_WARM) {
        return true;
    }
    menu->message = "Could not load this save. Choose another slot.";
    return false;
}

static enum IntroChoice operate(LispWorld *world, Intro *menu, int key)
{
    if (menu->page == REPLACE) {
        if (key == 'y') {
            return INTRO_NEW;
        }
        if (key == 'n' || key == 27) {
            menu->page = NEW_SLOT;
            menu->message = "Choose where this run will save.";
        }
    } else if (key == KEY_UP || key == KEY_DOWN) {
        menu->selection = (menu->selection + (key == KEY_UP ? 2 : 1)) % 3;
        menu->message = "";
    } else if (menu->page == MAIN) {
        if (key == '\n' || key == '\r') {
            key = "nrq"[menu->selection];
        }
        if (key == 'q' || key == 3 || key == 27) {
            return INTRO_QUIT;
        }
        if (key == 'n' || key == 'r') {
            picker(menu, key == 'n' ? NEW_SLOT : RESUME_SLOT);
        }
    } else if (key == 27) {
        menu->selection = menu->page == NEW_SLOT ? 0 : 1;
        menu->page = MAIN;
        menu->message = "";
    } else if ((key >= '1' && key <= '3') || key == '\n' || key == '\r') {
        if (key >= '1' && key <= '3') {
            menu->selection = key - '1';
        }
        rm_select_slot(menu->selection + 1);
        if (menu->page == RESUME_SLOT) {
            if (try_resume(world, menu)) {
                return INTRO_RESUME;
            }
        } else if (menu->slots[menu->selection].occupied) {
            menu->page = REPLACE;
            menu->message = "Replace this slot on your next save?";
        } else {
            return INTRO_NEW;
        }
    }
    return INTRO_WAIT;
}

enum IntroChoice rm_intro(LispWorld *world)
{
    Intro menu = {0};
    menu.message = "";
    if (!rm_title_art_open()) {
        return INTRO_ERROR;
    }
    rm_audio_open();
    rm_audio_title();
    enum IntroChoice result = INTRO_WAIT;
    while (result == INTRO_WAIT) {
        if (!draw(&menu)) {
            result = INTRO_ERROR;
            break;
        }
        result = operate(world, &menu, read_key());
    }
    if (result == INTRO_QUIT || result == INTRO_ERROR) {
        rm_audio_close();
    }
    rm_title_art_close();
    return result;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
