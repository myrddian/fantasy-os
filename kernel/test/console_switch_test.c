/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "switch_fixture.h"

#include "../graphics_lend.h"
#include "../input.h"
#include "../vcon.h"

/* Console switching (spec/abi/kernel-v6.md#console-switching, ADR 0028 Amendment 1 A1):
 * Ctrl+Alt+F1 to F9 show a console in raster 0 text mode over a graphics owner that runs on, and
 * Ctrl+Alt+F12 gives the owner every word of its display back and shows its console. Without an
 * owner the keys only show consoles. A console of more than 30 rows shows its last 30. The tests
 * with a lent screen are in console_switch_lend_test.c. */

#define KEY_PRESS 0x01010000u
#define KEY_RELEASE 0x01000000u
#define SCANCODE_F1 58u
#define SCANCODE_LCTRL 224u
#define SCANCODE_LALT 226u
#define ROW_BYTES (CONS32_TEXT_COLUMNS * VCON_CELL_BYTES)

uint32_t switch_fx_theme(uint32_t i)
{
    return 0x00101010u * i + 0x00010203u;
}

void switch_fx_key(uint32_t scancode)
{
    kernel_lock();
    input_queue_put(KEY_PRESS | SCANCODE_LCTRL);
    input_queue_put(KEY_PRESS | SCANCODE_LALT);
    input_queue_put(KEY_PRESS | scancode);
    input_queue_put(KEY_RELEASE | scancode);
    input_queue_put(KEY_RELEASE | SCANCODE_LALT);
    input_queue_put(KEY_RELEASE | SCANCODE_LCTRL);
    kernel_unlock();
    TaskSleep(30); /* the timer ticks that take a key's later steps over a graphics owner */
}

void switch_fx_function(int32_t n)
{
    switch_fx_key(SCANCODE_F1 + (uint32_t)n - 1u);
}

bool switch_fx_text(void)
{
    return *CONS32_VIDEO_RASTER == 0 && *CONS32_MODE == 1 && CONS32_PALETTE[7] == TEXT_GREY &&
           CONS32_PALETTE[1] == 0x0000AAu;
}

static volatile int32_t owner_ready, owner_go, owner_theme, owner_set;
static volatile uint32_t owner_frames;

void switch_fx_take_display(void)
{
    *CONS32_MODE = 0;
    *CONS32_VIDEO_RASTER = 1;
    for (uint32_t i = 0; i < 16; i++) {
        CONS32_PALETTE[i] = switch_fx_theme(i);
    }
    *CONS32_GLYPH_FONT = 7u;
    *CONS32_GLYPH_ORIGIN = CONS32_PACK_XY(3, 4);
    *CONS32_GLYPH_CONTROL = 1u;
    *CONS32_REGION(3, 0) = CONS32_PACK_XY(10, 20);
    *CONS32_REGION(3, 3) = CONS32_PACK_XY(5, 6);
    *CONS32_PRESENT_KEY = LEND_FX_KEY;
}

bool switch_fx_theme_holds(uint32_t four)
{
    bool same = *CONS32_MODE == 0 && *CONS32_VIDEO_RASTER == 1;

    for (uint32_t i = 0; i < 16; i++) {
        same = same && CONS32_PALETTE[i] == (i == 4 ? four : switch_fx_theme(i));
    }
    return same;
}

/* The owner's display, but for theme entry 4, which it set while a text console was shown. */
static bool display_holds(void)
{
    return switch_fx_theme_holds(0x00445566u) && *CONS32_GLYPH_CONTROL == 1u &&
           *CONS32_GLYPH_FONT == 7u && *CONS32_GLYPH_ORIGIN == CONS32_PACK_XY(3, 4) &&
           *CONS32_REGION(3, 0) == CONS32_PACK_XY(10, 20) &&
           *CONS32_REGION(3, 3) == CONS32_PACK_XY(5, 6) && *CONS32_PRESENT_KEY == LEND_FX_KEY;
}

/* A graphics owner that waits for frames until told to stop, and sets a theme entry on request. */
static void owner(void)
{
    if (GraphicsAcquire() != 0) {
        TaskExit(90);
    }
    switch_fx_take_display();
    owner_ready = 1;
    while (!owner_go) {
        if (owner_set == 1) {
            owner_theme = PaletteSet(4, 0x445566u);
            owner_set = 2;
        }
        WaitFrame();
        owner_frames++;
    }
    TaskExit(0);
}

/* Whether the owner waits for frames while the test sleeps. */
static bool owner_runs(void)
{
    uint32_t before = owner_frames;

    TaskSleep(50);
    return owner_frames > before;
}

static bool switch_back(int32_t id)
{
    switch_fx_key(SCANCODE_F12);
    return display_holds() && vcon_shown() == task_get((uint32_t)id)->vcon->id && owner_runs();
}

/* Ctrl+Alt+F1 over raster 1: text mode and the text palette, console 1 shown, the rest of the
 * owner's display untouched, and the owner runs on. Its theme entry goes to the kept display.
 * Ctrl+Alt+F12 then gives it every word back and shows its console. */
bool test_console_switch_text(void)
{
    int32_t id;
    bool texted;
    bool back;

    owner_ready = owner_go = owner_set = 0;
    owner_theme = -9;
    lend_fx_console_display();
    id = TaskSpawnFn(&owner, "owner", TASK_INTERACTIVE, 1);
    CHECK(id > 0 && lend_fx_wait(&owner_ready, 1000));
    switch_fx_key(SCANCODE_F1);
    texted = switch_fx_text() && vcon_shown() == VCON_SYSTEM && *CONS32_GLYPH_CONTROL == 1u &&
             *CONS32_REGION(3, 0) == CONS32_PACK_XY(10, 20) && *CONS32_PRESENT_KEY == LEND_FX_KEY &&
             owner_runs();
    owner_set = 1;
    while (owner_set != 2) {
        TaskSleep(10);
    }
    texted = texted && owner_theme == 0 && CONS32_PALETTE[4] == 0x00AA0000u;
    switch_fx_function(1); /* again: still text */
    texted = texted && switch_fx_text();
    back = switch_back(id);
    owner_go = 1;
    CHECK(TaskWait(id) == 0);
    lend_fx_tidy();
    return texted && back && graphics_owner() == NULL && *CONS32_MODE == 1;
}

static int32_t ids[9];

static int32_t make_consoles(void)
{
    int32_t n = 0;

    for (n = 0; n < 9; n++) {
        ids[n] = ConCreate(0, 0);
        if (ids[n] <= 0 || ids[n] > 9) {
            break; /* free_consoles frees this one too */
        }
    }
    return n;
}

static void free_consoles(int32_t n)
{
    for (int32_t i = 0; i <= n && i < 9; i++) {
        if (ids[i] > 0) {
            ConFree(ids[i]);
        }
    }
}

/* Without a graphics owner: Ctrl+Alt+F<n> shows console n, which may be a pixel console, whose
 * text grid it shows, and leaves the display mode alone; a key for a console that does not exist
 * changes nothing; Ctrl+Alt+F1 shows console 1. */
bool test_console_switch_consoles(void)
{
    int32_t n = make_consoles();
    int32_t last;
    int32_t pixels;
    bool shown;

    CHECK(n >= 2 && graphics_owner() == NULL);
    last = ids[n - 1];
    switch_fx_function(ids[0]);
    shown = vcon_shown() == ids[0] && *CONS32_MODE == 1 && vcon_test_on_screen(vcon_get(ids[0]));
    ConFree(last);
    ids[n - 1] = 0;
    switch_fx_function(last); /* gone: nothing changes */
    shown = shown && vcon_shown() == ids[0];
    pixels = ConCreatePixels(64, 32); /* in the slot just freed */
    switch_fx_function(pixels);
    shown =
        shown && pixels == last && vcon_shown() == pixels && vcon_test_on_screen(vcon_get(pixels));
    switch_fx_function(1);
    shown = shown && vcon_shown() == VCON_SYSTEM && vcon_test_on_screen(vcon_get(VCON_SYSTEM));
    free_consoles(n);
    ConFree(pixels);
    return shown;
}

/* Marks console c's rows: row y starts with 'A' + y % 26. */
static void mark_rows(VConsole *c)
{
    Task *self = sched_current();
    VConsole *saved = self->vcon;

    self->vcon = c;
    for (int32_t y = 0; y < c->height; y++) {
        ConPutAt(0, y, (uint8_t)('A' + y % 26), VCON_DEFAULT_ATTR);
    }
    ConGoto(5, 40);
    self->vcon = saved;
}

static uint8_t screen_char(int32_t y)
{
    return CONS32_TEXT_RAM[ROW_BYTES * y];
}

/* A 128 x 64 console shown by its key shows rows 34 to 63, with its cursor and its writes there;
 * ConShow shows it from row 0, as before. */
bool test_console_switch_tall(void)
{
    int32_t id = ConCreate(128, 64);
    VConsole *c = vcon_get(id);
    Task *self = sched_current();
    VConsole *saved = self->vcon;
    bool bottom;
    bool top;

    CHECK(id > VCON_SYSTEM && id <= 9 && c != NULL);
    mark_rows(c);
    switch_fx_function(id);
    vcon_settle();
    bottom = screen_char(0) == 'A' + 34 % 26 && screen_char(29) == 'A' + 63 % 26 &&
             *CONS32_CURSOR == (5u | (6u << 8));
    self->vcon = c;
    ConPutAt(0, 63, 'z', VCON_DEFAULT_ATTR);
    ConPutAt(0, 10, 'y', VCON_DEFAULT_ATTR);
    ConGoto(0, 2);
    self->vcon = saved;
    bottom = bottom && screen_char(29) == 'z' && screen_char(0) == 'A' + 34 % 26 &&
             ((*CONS32_CURSOR >> 8) & 0xFFu) >= CONS32_TEXT_ROWS;
    CHECK(ConShow(id) == 0);
    top = screen_char(0) == 'A' && screen_char(10) == 'y' && screen_char(29) == 'A' + 29 % 26;
    CHECK(ConShow(VCON_SYSTEM) == 0 && ConFree(id) == 0);
    return bottom && top && vcon_test_on_screen(saved);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
