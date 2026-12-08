/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "console_switch.h"

#include "graphics_lend.h"
#include "seq_internal.h"
#include "vcon.h"

/* Console switching (ADR 0028 Amendment 1 §A1, spec/abi/kernel-v6.md#console-switching), from
 * the input routing with the lock held. Ctrl+Alt+F1 to F9 show console 1 to 9 through the text
 * plane, its bottom-left 80 x 30 when it is larger (vcon_show_bottom). With a graphics owner the
 * first such key keeps the owner's MODE, RASTER and palette entries 0 to 15, and sets raster 0,
 * MODE 1 and the text palette. In raster 0 the opaque text plane hides the raster, the scene and
 * the glyph plane, and takes its colours from the working palette, which the display Copper does
 * not override (peripherals v4, v5 and v10), so nothing else of the owner's display needs to
 * change, and its glyph plane, region table, Copper selects and presentation registers stay as
 * they are. The owner runs on. Ctrl+Alt+F12 writes the three back, shows the graphics console,
 * the owner's, and then holds a borrower as before (graphics_hold.c). These are a few register
 * writes, so the keys need no steps. */

#define SCANCODE_F1 58u
#define SCANCODE_F9 66u
#define SCANCODE_F12 69u
#define TEXT_MODE 1u
#define TEXT_RASTER 0u
#define THEME_ENTRIES 16u

typedef struct KeptDisplay {
    bool kept; /* a text console is shown over the owner's display */
    uint32_t mode;
    uint32_t raster;
    uint32_t palette[THEME_ENTRIES];
} KeptDisplay;

static KeptDisplay kept;

/* Whether the display is changing hands: a borrow that has not given the borrower its start, a
 * hold that saves or a resume that restores. The keys leave the display alone meanwhile. */
static bool display_busy(void)
{
    return lend_settling() || hold_pending() != NULL || hold_restoring();
}

/* Writes RASTER with device refusals flagged, not trapping: a graphics sequencer job that draws
 * on a raster page refuses a change of RASTER (peripherals v12). Returns whether it took. */
static bool write_raster(uint32_t raster)
{
    int32_t strict = DeviceFaultStrict(0);

    *CONS32_VIDEO_RASTER = raster;
    DeviceFaultStrict((uint32_t)strict);
    return *CONS32_VIDEO_RASTER == raster;
}

/* Copies the 16 theme entries, in one MOVEW: the raster palette is on the device path, where a
 * loop of single stores costs several times as much with interrupts off. */
static void copy_theme(volatile uint32_t *to, const volatile uint32_t *from)
{
    uint32_t left = THEME_ENTRIES;

#if __CONS32_PROFILE__
    left = __builtin_movew(to, from, THEME_ENTRIES);
#endif
    for (uint32_t i = THEME_ENTRIES - left; i < THEME_ENTRIES; i++) {
        to[i] = from[i];
    }
}

/* Keeps the owner's display and shows text mode. False, changing nothing, when RASTER refused. */
static bool enter_text(void)
{
    uint32_t raster = *CONS32_VIDEO_RASTER;

#if __CONS32_PROFILE__
    vcon_seq_cancel(); /* a console row's claim refuses MODE and RASTER writes */
#endif
    if (!write_raster(TEXT_RASTER)) {
        return false;
    }
    kept.raster = raster;
    kept.mode = *CONS32_MODE;
    copy_theme(kept.palette, CONS32_PALETTE);
    *CONS32_MODE = TEXT_MODE;
    console_palette_init();
    kept.kept = true;
    return true;
}

/* Writes the kept display back. MODE and RASTER only while they still hold text mode: an owner
 * that wrote them itself meanwhile keeps its own. False, still switched, when RASTER refused. */
static bool leave_text(void)
{
    if (*CONS32_MODE == TEXT_MODE && *CONS32_VIDEO_RASTER == TEXT_RASTER) {
        if (!write_raster(kept.raster)) {
            return false;
        }
        *CONS32_MODE = kept.mode;
    }
    copy_theme(CONS32_PALETTE, kept.palette);
    kept.kept = false;
    return true;
}

/* The steps the timer tick takes after a key over graphics, a tick each, so no interrupt does all
 * of a key's work (spec/abi/kernel-v6.md#console-switching): pending is the text console a key
 * asked for, whose entry waits for the owner's ended jobs to drain, and show_id a console to show
 * next, its bottom rows when show_bottom is set. Each belongs to the owner that was the graphics
 * owner at the key, and is dropped if another task owns the screen by then. A key's handler and
 * the tick write them, so they are __shared (docs/adr/0035-value-model.md#the-audit). */
static __shared int32_t pending;
static Task *__shared pending_owner;
static __shared int32_t show_id;
static __shared bool show_bottom;
static Task *__shared show_owner;

static void forget_steps(void)
{
    pending = 0;
    show_id = 0;
}

bool console_switch_leave(void)
{
    forget_steps();
    return !kept.kept || leave_text();
}

void console_switch_end(void)
{
    kept.kept = false;
    forget_steps();
}

bool console_switch_holds_jobs(void)
{
    return kept.kept || pending != 0;
}

bool console_switch_palette(int32_t index, uint32_t rgb)
{
    if (!kept.kept || index < 0 || (uint32_t)index >= THEME_ENTRIES) {
        return false;
    }
    kept.palette[index] = rgb;
    return true;
}

static void show_later(int32_t id, bool bottom, Task *owner)
{
    show_id = id;
    show_bottom = bottom;
    show_owner = owner;
}

/* Shows console id, if it still exists, its bottom rows when bottom is set; a console shown
 * already is left as it is unless its view changes. The console it replaces is finished at the
 * next tick (vcon_show_key). */
static void show_console(int32_t id, bool bottom)
{
    VConsole *c = vcon_get(id);

    if (c != NULL && (bottom || !c->shown)) {
        vcon_show_key(c, bottom);
    }
}

int32_t console_switch_input(void)
{
    if (show_id != 0 && show_owner == NULL && vcon_get(show_id) != NULL) {
        return show_id;
    }
    return vcon_shown();
}

/* Enters text mode for the pending key once nothing the owner started can still refuse RASTER:
 * its graphics jobs, which the key ended, have drained, and the display is not changing hands.
 * The console is shown at the next tick. */
static void enter_pending(void)
{
    if (graphics_owner() != pending_owner) {
        pending = 0;
        return;
    }
#if __CONS32_PROFILE__
    if (seq_graphics_draining()) {
        return;
    }
#endif
    if (!display_busy() && enter_text()) {
        show_later(pending, true, pending_owner);
        pending = 0;
    }
}

/* From the timer tick: one step of a key, the last show's old console first. A bottom view over a
 * graphics owner needs text mode entered; with no owner the screen is in text mode already. */
void console_switch_tick(void)
{
    if (vcon_show_finish()) {
        return;
    }
    if (pending != 0) {
        enter_pending();
    } else if (show_id != 0) {
        int32_t id = show_id;

        show_id = 0;
        if (graphics_owner() == show_owner && (!show_bottom || kept.kept || show_owner == NULL)) {
            show_console(id, show_bottom);
        }
    }
}

/* Ctrl+Alt+F1 to F9: shows console id. Without a graphics owner that is all, at the next tick, as
 * over graphics, so no input interrupt does a show (ruling G1-R28); meanwhile the FIFO's events
 * go to that console (console_switch_input), as when the key showed it at once. With text already
 * shown over the owner the next tick shows it. Over a graphics owner's display the key ends the
 * owner's graphics sequencer jobs, as a borrow does, so none can refuse RASTER, and refuses it
 * new ones until Ctrl+Alt+F12 (ruling G1-R20); the timer tick then enters text mode, as soon as
 * the ended jobs have drained, and the tick after shows the console. A console that does not
 * exist, or a display that is changing hands, leaves everything as it is. */
static void show_text(int32_t id)
{
    Task *owner = graphics_owner();

    if (vcon_get(id) == NULL) {
        return;
    }
    if (owner == NULL) {
        show_later(id, true, NULL);
        return;
    }
    if (kept.kept) {
        show_later(id, true, owner); /* another text console: the tick shows it */
        return;
    }
    if (pending == 0 && display_busy()) {
        return;
    }
#if __CONS32_PROFILE__
    seq_task_hold(owner, SEQ_AUTH_GRAPHICS);
#endif
    pending = id;
    pending_owner = owner;
}

/* Ctrl+Alt+F12: false, so the key goes on as any other, with no graphics owner. Otherwise a
 * pending key is dropped, the owner gets its display back if a text console was shown and may
 * start graphics jobs again, a borrower is held (graphics_hold_key), which gives the lender the
 * screen once the save is made, and the owner's console is shown at the next tick. While text is
 * shown the owner has no graphics job that could refuse RASTER; were it refused, nothing changes
 * and the key may be pressed again. */
static bool show_graphics(void)
{
    Task *owner = graphics_owner();

    if (owner == NULL) {
        return false;
    }
    if (!console_switch_leave()) {
        return true;
    }
    show_later(vcon_of_task(owner)->id, false, owner);
    if (lend_borrower() != NULL) {
        graphics_hold_key();
    }
    return true;
}

bool console_switch_key(uint32_t scancode)
{
    if (scancode == SCANCODE_F12) {
        return show_graphics();
    }
    if (scancode >= SCANCODE_F1 && scancode <= SCANCODE_F9) {
        show_text((int32_t)(scancode - SCANCODE_F1) + 1);
        return true;
    }
    return false; /* F10 and F11 are reserved, and reach the shown console */
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
