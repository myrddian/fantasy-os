/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// Icons (GUI plan G2 Task 6, the GUI shell design section 2): a theme's icon.NAME pictures, 8 x 8
// pixels drawn at 2x, so 16 x 16, in one theme colour on another. Each is a 1-bit bitmap in
// graphics scratch with its rows and columns doubled, which an expand entry of look.HC's Blitter
// queue draws onto the raster, under glyph cells left transparent for it. A frame's icon is the
// one named for the frame, else shell. A pane's is the one named for its program, else lisp for a
// program whose name holds LISP, paint for a pixel or scene pane, and shell for the rest. A theme
// without that icon shows none. The icons for file types wait for a program that lists files.

#define ICON_SIZE 16    // pixels, at 2x
#define ICON_BITMAPS 16 // the icons a theme can show: later ones are never drawn
#define ICON_STRIDE 4   // bytes a bitmap row: 2 are used, and the allocator rounds to 4

static U32 icon_handles[ICON_BITMAPS]; // each icon's bitmap, or 0 for none yet
static Bool icon_ready[ICON_BITMAPS];  // the bitmap holds the current theme's icon

// The icon called name, ignoring case, or -1.
static I32 IconFind(class Theme *t, U8 *name)
{
    I32 length = strlen(name);
    I32 i;

    for (i = 0; i < t->icon_count && i < ICON_BITMAPS; i++) {
        if (strlen(t->icons[i].name) == length && CompleteSame(t->icons[i].name, name, length)) {
            return i;
        }
    }
    return -1;
}

// Whether text holds word, ignoring case.
static Bool IconHolds(U8 *text, U8 *word)
{
    I32 length = strlen(word);

    for (; strlen(text) >= length; text++) {
        if (CompleteSame(text, word, length)) {
            return true;
        }
    }
    return false;
}

// The frame's icon, or -1.
static I32 IconOfFrame(class Theme *t, class GuiFrame *f)
{
    I32 i = IconFind(t, f->name);

    return i >= 0 ? i : IconFind(t, "shell");
}

// The pane's icon, by the program's name, the part of its path after the last /, or -1.
static I32 IconOfPane(class Theme *t, class Pane *p)
{
    U8 *name = strrchr(p->title, '/');
    I32 i;

    name = name ? name + 1 : p->title;
    i = IconFind(t, name);
    if (i < 0 && IconHolds(name, "LISP")) {
        i = IconFind(t, "lisp");
    }
    if (i < 0 && p->kind != PANE_TEXT) {
        i = IconFind(t, "paint");
    }
    return i >= 0 ? i : IconFind(t, "shell");
}

// An 8-pixel row doubled to 16 bits, bit 7 becoming bits 15 and 14.
static U32 IconWide(U8 row)
{
    U32 wide = 0;
    I32 bit;

    for (bit = 7; bit >= 0; bit--) {
        wide = wide << 2 | ((row >> bit & 1) ? 3 : 0);
    }
    return wide;
}

// Puts the theme's icons into graphics scratch as 1-bit 16 x 16 bitmaps, allocating each slot's
// bitmap once a session. fresh: the session is new, so the old handles are gone. Returns 0, or the
// first failure's status. Only icons uploaded by this call are drawn: one that failed, or came
// after a failure, is left undrawn, never shown with an earlier theme's bitmap.
static I32 IconsUpload(class Theme *t, Bool fresh)
{
    U8 bits[ICON_SIZE * ICON_STRIDE];
    U32 wide;
    I32 status;
    I32 i;
    I32 r;

    if (fresh) {
        memset(icon_handles, 0, sizeof(icon_handles));
    }
    memset(icon_ready, 0, sizeof(icon_ready));
    for (i = 0; i < t->icon_count && i < ICON_BITMAPS; i++) {
        memset(bits, 0, sizeof(bits));
        for (r = 0; r < ICON_SIZE; r++) {
            wide = IconWide(t->icons[i].rows[r / 2]);
            bits[r * ICON_STRIDE] = wide >> 8;
            bits[r * ICON_STRIDE + 1] = wide & 0xFF;
        }
        if (icon_handles[i] == 0) {
            status = gfx_bitmap_alloc(2, ICON_SIZE, &icon_handles[i]);
            if (status != CONS32_DEVICE_OK) {
                icon_handles[i] = 0;
                return status;
            }
        }
        status = gfx_bitmap_upload(icon_handles[i], bits, sizeof(bits), ICON_STRIDE);
        if (status != CONS32_DEVICE_OK) {
            return status;
        }
        icon_ready[i] = true;
    }
    return 0;
}

// Queues icon i at x, y, set pixels in fg and the rest in bg, unless there is no such icon.
static U0 IconQueue(I32 i, I32 x, I32 y, U32 fg, U32 bg)
{
    Cons32GfxBlit blit;

    if (i < 0 || i >= ICON_BITMAPS || !icon_ready[i]) {
        return;
    }
    memset(&blit, 0, sizeof(blit));
    blit.source = icon_handles[i];
    blit.destination = CONS32_GFX_RASTER;
    blit.destination_x = x;
    blit.destination_y = y;
    blit.width = ICON_SIZE;
    blit.height = ICON_SIZE;
    blit.key = fg | bg << 8;
    LookAdd(&blit, CONS32_GFX_QUEUE_EXPAND);
}

// The pane's title icon, at the right end of its title strip, in the title's colours, inverse
// while focused, as PaneTitle draws the strip.
static U0 IconTitle(class Pane *p, class Theme *t)
{
    U32 fg = p->focused ? t->title : t->title_text;
    U32 bg = p->focused ? t->title_text : t->title;

    IconQueue(IconOfPane(t, p), p->x + p->w - ICON_SIZE, p->y, fg, bg);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
