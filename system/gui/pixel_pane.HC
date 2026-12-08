/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// Pixel panes (GUI plan G2 Task 5, ADR 0028 section 2 and Amendment 1 section A2): a pixel console
// the GUI owns, whose program draws on its surface, usually through a LIBGFX pane session, and
// marks what it drew with ConDamage. Each draw takes the damage with ConDamageTake and copies that
// rectangle of the surface to the draw page with gfx_raster_copy, LIBGFX's MOVER in route-checked
// bands (ruling R16), so a borrow that lands mid-draw stops it unwritten, at the pane's body
// under its title strip, clipped to the pane: a surface larger than the pane is cut off at its
// right and bottom, and the body beyond a smaller one is the theme's body colour. The glyph plane
// is transparent over the body, as over the desktop. A buffered page keeps its old contents after
// a flip, so a rectangle copied to one page is copied again to the other at the next draw, and a
// full redraw is drawn on both. Commands: pixels W H COMMAND, and the programs /SYS/PIXELS.TXT
// lists, which always get a pixel pane.

#define PIXELS_LIST "/SYS/PIXELS.TXT"
#define PIXELS_LIST_MAX 2048
#define PIXELS_W_MAX 1024
#define PIXELS_H_MAX 768

static U8 pixels_list[PIXELS_LIST_MAX + 1];

// Whether w x h is a surface ConCreatePixels makes: w a multiple of 4 up to 1024, h up to 768.
static Bool PixelsSize(I32 w, I32 h)
{
    return w >= 4 && w <= PIXELS_W_MAX && w % 4 == 0 && h >= 1 && h <= PIXELS_H_MAX;
}

// rect = the box holding a and b, rectangles x, y, w, h, of which either may be empty.
static U0 PixelsUnion(I32 *a, I32 *b, I32 *rect)
{
    I32 right;
    I32 bottom;

    if (a[2] <= 0 || a[3] <= 0) {
        memcpy(rect, b, 4 * sizeof(I32));
        return;
    }
    if (b[2] <= 0 || b[3] <= 0) {
        memcpy(rect, a, 4 * sizeof(I32));
        return;
    }
    right = a[0] + a[2] > b[0] + b[2] ? a[0] + a[2] : b[0] + b[2];
    bottom = a[1] + a[3] > b[1] + b[3] ? a[1] + a[3] : b[1] + b[3];
    rect[0] = a[0] < b[0] ? a[0] : b[0];
    rect[1] = a[1] < b[1] ? a[1] : b[1];
    rect[2] = right - rect[0];
    rect[3] = bottom - rect[1];
}

// The surface's width and height that show in the pane's body.
static U0 PixelsShown(class Pane *p, I32 *w, I32 *h)
{
    I32 body = p->h - GUI_CELL_H;

    *w = p->surface_w < p->w ? p->surface_w : p->w;
    *h = p->surface_h < body ? p->surface_h : body;
}

// Copies rect of the surface, clipped to what shows, to the draw page (gfx_raster_copy). Returns
// false when LIBGFX refused, after a borrow say, so the caller copies everything again.
static Bool PixelsCopy(class Pane *p, I32 *rect)
{
    I32 w;
    I32 h;
    I32 x = rect[0] > 0 ? rect[0] : 0;
    I32 y = rect[1] > 0 ? rect[1] : 0;

    PixelsShown(p, &w, &h);
    w = (rect[0] + rect[2] < w ? rect[0] + rect[2] : w) - x;
    h = (rect[1] + rect[3] < h ? rect[1] + rect[3] : h) - y;
    if (w <= 0 || h <= 0) {
        return true;
    }
    p->presented = true;
    return gfx_raster_copy(p->x + x, p->y + GUI_CELL_H + y, p->surface + y * p->surface_w + x,
                           p->surface_w, w, h) == CONS32_DEVICE_OK;
}

// The body beyond the surface, right of it and under it, in the theme's body colour.
static U0 PixelsMargin(class Pane *p, class Theme *t)
{
    I32 w;
    I32 h;
    I32 top = p->y + GUI_CELL_H;

    PixelsShown(p, &w, &h);
    if (w < p->w) {
        gfx_fill(p->x + w, top, p->w - w, p->h - GUI_CELL_H, t->body);
    }
    if (h < p->h - GUI_CELL_H) {
        gfx_fill(p->x, top + h, w, p->h - GUI_CELL_H - h, t->body);
    }
    p->presented = true;
}

// Draws the pane's title when it changed, then the surface's damage since the last draw and what
// the other draw page still lacks, or all of it, and the margin, while a full redraw has pages to
// draw. The damage stays in the kernel's box while the pane's frame is not shown.
static U0 PixelPaneDraw(class Pane *p, class Theme *t)
{
    I32 now[4];
    I32 rect[4];
    U32 start = TimeEdges();

    p->presented = false;
    if (p->title_dirty) {
        PaneTitle(p, t);
    }
    if (p->surface == NULL) {
        return;
    }
    if (ConDamageTake(p->console, now) != 1) {
        memset(now, 0, sizeof(now));
    }
    if (p->pages > 0) {
        PixelsMargin(p, t);
        rect[0] = 0;
        rect[1] = 0;
        PixelsShown(p, &rect[2], &rect[3]);
        p->pages--;
    } else {
        PixelsUnion(now, p->last, rect);
    }
    if (!PixelsCopy(p, rect)) {
        p->pages = GUI_RASTER_PAGES;
    }
    memcpy(p->last, now, sizeof(now));
    if (p->presented) {
        BenchPixels(TimeEdges() - start, rect[2] * rect[3]);
    }
}

// The next number of text, a decimal of up to 4 digits followed by a blank or the end, or -1.
static I32 PixelsNumber(U8 **text)
{
    I32 n = 0;
    I32 digits = 0;

    while (**text == ' ') {
        ++*text;
    }
    while (**text >= '0' && **text <= '9' && digits < 5) {
        n = n * 10 + (**text - '0');
        ++*text;
        digits++;
    }
    return digits > 0 && digits < 5 && (**text == ' ' || **text == 0) ? n : -1;
}

// One line of /SYS/PIXELS.TXT, PATH W H, split in place. Returns whether it names path, setting
// kind's size; a line with a bad size is logged with its number.
static Bool PixelsLine(U8 *line, I32 number, U8 *path, class PaneKind *kind)
{
    U8 *rest;
    U8 *name = CommandWords(line, &rest);
    I32 w;
    I32 h;

    if (name == NULL || *name == '#') {
        return false;
    }
    w = PixelsNumber(&rest);
    h = PixelsNumber(&rest);
    if (!PixelsSize(w, h) || *rest) {
        "GUI pixels line %d\n", number;
        return false;
    }
    if (strlen(name) != strlen(path) || !CompleteSame(name, path, strlen(path))) {
        return false;
    }
    kind->kind = PANE_PIXELS;
    kind->w = w;
    kind->h = h;
    return true;
}

// Whether /SYS/PIXELS.TXT lists the program at path, compared without case: then kind becomes a
// pixel pane of the listed size. The file holds one PATH W H line a program, a full path and the
// surface's width and height in pixels; blank lines and lines starting with # are skipped.
static Bool PixelsListed(U8 *path, class PaneKind *kind)
{
    I32 size = FileRead(PIXELS_LIST, pixels_list, PIXELS_LIST_MAX);
    U8 *line = pixels_list;
    U8 *end;
    I32 number = 1;

    if (size <= 0) {
        return false;
    }
    pixels_list[size] = 0;
    while (line != NULL && *line) {
        end = strchr(line, '\n');
        if (end != NULL) {
            *end++ = 0;
        }
        if (*line && line[strlen(line) - 1] == '\r') {
            line[strlen(line) - 1] = 0;
        }
        if (PixelsLine(line, number++, path, kind)) {
            return true;
        }
        line = end;
    }
    return false;
}

// pixels W H COMMAND [ARGS]: runs the program COMMAND names in a new pixel pane, on a surface of
// W x H pixels.
static I32 CommandPixels(class GuiState *g, U8 *args)
{
    U8 path[GUI_PATH_MAX];
    U8 *rest;
    U8 *name;
    I32 w = PixelsNumber(&args);
    I32 h = PixelsNumber(&args);
    I32 pane;

    name = PixelsSize(w, h) ? CommandWords(args, &rest) : NULL;
    if (name == NULL) {
        CmdlineMessage(g, "usage: pixels W H COMMAND, W a multiple of 4 to 1024, H to 768", "");
        return COMMAND_FAILED;
    }
    if (!CommandProgram(g, name, path)) {
        CmdlineMessage(g, "not found: ", name);
        return COMMAND_NOT_FOUND;
    }
    g->opening.kind = PANE_PIXELS;
    g->opening.w = w;
    g->opening.h = h;
    pane = CommandOpen(g, path, rest);
    g->opening.kind = PANE_TEXT;
    return pane;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
